// SPDX-License-Identifier: GPL-3.0-or-later
#include "IptvVodHttpSource.h"
#include "M3uHttpTransfer.h"

#include <algorithm>
#include <charconv>
#include <limits>
#include <optional>
#include <string_view>

namespace vdrsuite::iptv {
namespace {
bool number(std::string_view text,std::uint64_t& value) {
    const auto parsed=std::from_chars(text.data(),text.data()+text.size(),value);
    return !text.empty()&&parsed.ec==std::errc{}&&parsed.ptr==text.data()+text.size();
}
std::string_view trim(std::string_view text) {
    while(!text.empty()&&(text.front()==' '||text.front()=='\t'))text.remove_prefix(1);
    while(!text.empty()&&(text.back()==' '||text.back()=='\t'||text.back()=='\r'||text.back()=='\n'))text.remove_suffix(1);
    return text;
}
struct Range {
    std::uint64_t first=0,last=0,total=0;
};
std::optional<Range> contentRange(std::string_view value) {
    if(value.rfind("bytes ",0)!=0)return {};
    value.remove_prefix(6);
    const auto dash=value.find('-'),slash=value.find('/');
    Range range;
    if(dash==value.npos||slash==value.npos||dash>=slash||
        !number(value.substr(0,dash),range.first)||
        !number(value.substr(dash+1,slash-dash-1),range.last)||
        !number(value.substr(slash+1),range.total)||
        range.first>range.last||range.last>=range.total)return {};
    return range;
}

// EBML IDs retain the length marker; element sizes remove it. Parse the
// bounded header rather than trusting a URL extension, origin MIME or a
// substring that could occur inside another EBML element.
bool ebmlVint(std::string_view& data,std::uint64_t& value,bool size) {
    if(data.empty())return false;
    const auto first=static_cast<unsigned char>(data.front());
    unsigned width=1,marker=0x80;
    while(marker&&!(first&marker)){marker>>=1;++width;}
    if(!marker||width>(size?8U:4U)||width>data.size())return false;
    value=size?first&(marker-1):first;
    for(unsigned i=1;i<width;++i)value=(value<<8)|static_cast<unsigned char>(data[i]);
    if(size&&value==((std::uint64_t{1}<<(7*width))-1))return false;
    data.remove_prefix(width);
    return true;
}
std::string videoType(std::string_view prefix) {
    if(prefix.size()>=12&&prefix.substr(4,4)=="ftyp")return "video/mp4";
    std::uint64_t id=0,length=0;
    if(!ebmlVint(prefix,id,false)||id!=0x1a45dfa3||
        !ebmlVint(prefix,length,true)||length>prefix.size())return {};
    auto header=prefix.substr(0,static_cast<std::size_t>(length));
    std::string type;
    while(!header.empty()){
        if(!ebmlVint(header,id,false)||!ebmlVint(header,length,true)||length>header.size())return {};
        const auto value=header.substr(0,static_cast<std::size_t>(length));
        if(id==0x4282){ // EBML DocType
            if(!type.empty())return {};
            if(value=="webm")type="video/webm";
            else if(value=="matroska")type="video/x-matroska";
            else return {};
        }
        header.remove_prefix(static_cast<std::size_t>(length));
    }
    return type;
}

// One curl transfer per browser range. The existing HTTP response reader
// pulls bounded chunks; pause/resume supplies backpressure without a new
// thread, file cache, per-chunk origin request or polling service.
class RangeTransfer {
public:
    RangeTransfer(const std::string& locator,std::uint64_t first,std::uint64_t last,
        std::uint64_t expectedTotal,std::string expectedValidator,std::function<bool()> allowed)
        :first_(first),last_(last),expectedTotal_(expectedTotal),
         expectedValidator_(std::move(expectedValidator)),allowed_(std::move(allowed)) {
        if(!http_detail::initializeCurl()||locator.empty()||locator.find('\0')!=locator.npos)return;
        easy_=curl_easy_init();multi_=curl_multi_init();
        const auto range=std::to_string(first)+"-"+std::to_string(last);
        if(!easy_||!multi_||!http_detail::configure(easy_,locator)||
            curl_easy_setopt(easy_,CURLOPT_RANGE,range.c_str())||
            curl_easy_setopt(easy_,CURLOPT_ACCEPT_ENCODING,"identity")||
            curl_easy_setopt(easy_,CURLOPT_HTTP_CONTENT_DECODING,0L)||
            curl_easy_setopt(easy_,CURLOPT_LOW_SPEED_LIMIT,1L)||
            curl_easy_setopt(easy_,CURLOPT_LOW_SPEED_TIME,10L)||
            curl_easy_setopt(easy_,CURLOPT_HEADERFUNCTION,header)||
            curl_easy_setopt(easy_,CURLOPT_HEADERDATA,this)||
            curl_easy_setopt(easy_,CURLOPT_WRITEFUNCTION,body)||
            curl_easy_setopt(easy_,CURLOPT_WRITEDATA,this)||
            curl_easy_setopt(easy_,CURLOPT_NOPROGRESS,0L)||
            curl_easy_setopt(easy_,CURLOPT_XFERINFOFUNCTION,progress)||
            curl_easy_setopt(easy_,CURLOPT_XFERINFODATA,this))return;
        if(!expectedTotal_&&curl_easy_setopt(easy_,CURLOPT_TIMEOUT_MS,12000L))return;
        added_=curl_multi_add_handle(multi_,easy_)==CURLM_OK;
    }
    ~RangeTransfer(){
        if(added_)curl_multi_remove_handle(multi_,easy_);
        if(easy_)curl_easy_cleanup(easy_);
        if(multi_)curl_multi_cleanup(multi_);
    }
    RangeTransfer(const RangeTransfer&)=delete;
    std::uint64_t total() const {return range_?range_->total:0;}
    std::string validator() const {return etag_;}
    std::string read(){
        if(!pump())return {};
        std::string out;out.swap(buffer_);
        return out;
    }
    bool complete() const {return done_&&!failed_&&validated_&&buffer_.empty();}
private:
    static size_t header(char* ptr,size_t size,size_t n,void* opaque) noexcept {
        if(size&&n>std::numeric_limits<size_t>::max()/size)return 0;
        auto& self=*static_cast<RangeTransfer*>(opaque);
        const auto bytes=size*n;
        try {
            std::string_view line(ptr,bytes);
            if(line.rfind("HTTP/",0)==0) {
                const auto space=line.find(' ');
                std::uint64_t code=0;
                if(space==line.npos||space+4>line.size()||!number(line.substr(space+1,3),code))return 0;
                self.status_=code;self.range_.reset();self.etag_.clear();self.encoding_.clear();
                self.validated_=false;self.invalidHeader_=false;
                return bytes;
            }
            if(line=="\r\n"||line=="\n") {
                if(self.status_!=206)return bytes;
                const auto& r=self.range_;
                self.validated_=!self.invalidHeader_&&r&&r->first==self.first_&&
                    r->last==std::min(self.last_,r->total-1)&&
                    (!self.expectedTotal_||r->total==self.expectedTotal_)&&
                    (self.expectedValidator_.empty()||self.etag_==self.expectedValidator_)&&
                    (self.encoding_.empty()||self.encoding_=="identity");
                return self.validated_?bytes:0;
            }
            const auto colon=line.find(':');
            if(colon==line.npos||self.status_!=206)return bytes;
            std::string name(line.substr(0,colon));
            for(auto& c:name)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            const auto value=trim(line.substr(colon+1));
            if(name=="content-range") {
                if(self.range_)self.invalidHeader_=true;
                self.range_=contentRange(value);
                if(!self.range_)self.invalidHeader_=true;
            } else if(name=="content-encoding") {
                if(!self.encoding_.empty())self.invalidHeader_=true;
                self.encoding_=value;
                for(auto& c:self.encoding_)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            } else if(name=="etag") {
                if(!self.etag_.empty())self.invalidHeader_=true;
                if(value.size()>1024)self.invalidHeader_=true;
                else self.etag_=value;
            }
            return bytes;
        }catch(...){return 0;}
    }
    static size_t body(char* ptr,size_t size,size_t n,void* opaque) noexcept {
        if(size&&n>std::numeric_limits<size_t>::max()/size)return 0;
        auto& self=*static_cast<RangeTransfer*>(opaque);
        const auto bytes=size*n;
        if(self.status_>=300&&self.status_<400)return bytes;
        if(!self.validated_||!self.range_||bytes>MediaByteSource::ChunkBytes||
            bytes>self.range_->last-self.range_->first+1-self.received_)return 0;
        if(bytes>MediaByteSource::ChunkBytes-self.buffer_.size()) {
            self.paused_=true;return CURL_WRITEFUNC_PAUSE;
        }
        try {self.buffer_.append(ptr,bytes);self.received_+=bytes;return bytes;}
        catch(...){return 0;}
    }
    static int progress(void* opaque,curl_off_t,curl_off_t,curl_off_t,curl_off_t) noexcept {
        auto& self=*static_cast<RangeTransfer*>(opaque);
        try{return self.allowed_()?0:1;}catch(...){return 1;}
    }
    bool pump(){
        if(!added_||failed_||!allowed_())return false;
        if(!buffer_.empty())return true;
        if(done_)return false;
        if(paused_) {
            paused_=false;
            if(curl_easy_pause(easy_,CURLPAUSE_CONT)!=CURLE_OK){failed_=true;return false;}
        }
        while(!done_&&buffer_.empty()&&allowed_()) {
            int running=0;
            if(curl_multi_perform(multi_,&running)!=CURLM_OK){failed_=true;return false;}
            int pending=0;
            while(auto* msg=curl_multi_info_read(multi_,&pending)) {
                if(msg->msg==CURLMSG_DONE&&msg->easy_handle==easy_) {
                    done_=true;
                    failed_=msg->data.result!=CURLE_OK||!validated_||!range_||
                        received_!=range_->last-range_->first+1;
                }
            }
            if(!done_&&buffer_.empty()) {
                if(!running||curl_multi_poll(multi_,nullptr,0,100,nullptr)!=CURLM_OK){failed_=true;return false;}
            }
        }
        return !failed_&&allowed_()&&!buffer_.empty();
    }
    const std::uint64_t first_,last_,expectedTotal_;
    const std::string expectedValidator_;
    std::function<bool()> allowed_;
    CURL* easy_=nullptr;CURLM* multi_=nullptr;
    bool added_=false,paused_=false,done_=false,failed_=false,validated_=false,invalidHeader_=false;
    std::uint64_t status_=0,received_=0;
    std::optional<Range> range_;
    std::string etag_,encoding_,buffer_;
};
}

std::shared_ptr<IptvVodHttpSource> IptvVodHttpSource::open(const std::string& locator,Clock::time_point deadline,
    const std::function<bool()>& allowed) {
    // One bounded range proves a finite, byte-seekable origin and identifies
    // MP4 or the EBML DocType (WebM/Matroska). No codec claim is made.
    // Unknown/non-range formats remain for the existing adaptation pipeline.
    RangeTransfer probe(locator,0,511,0,{},[&]{
        try{return Clock::now()<deadline&&(!allowed||allowed());}catch(...){return false;}
    });
    std::string prefix;
    for(;;) {
        auto bytes=probe.read();
        if(bytes.empty())break;
        prefix+=bytes;
    }
    if(!probe.complete()||!probe.total())return {};
    auto type=videoType(prefix);
    if(type.empty())return {};
    return std::shared_ptr<IptvVodHttpSource>(new IptvVodHttpSource(locator,probe.total(),probe.validator(),std::move(type),deadline));
}
bool IptvVodHttpSource::recentlyRead(Clock::duration interval) const {
    const auto last=lastRead_.load();
    return last!=0&&Clock::now()-Clock::time_point(Clock::duration(last))<interval;
}
std::string IptvVodHttpSource::readProbePrefix() const {
    if(!available())return {};
    const auto deadline=Clock::now()+std::chrono::seconds(5);
    const auto count=std::min<std::uint64_t>(size_,1048576);
    RangeTransfer transfer(locator_,0,count-1,size_,validator_,
        [this,deadline]{return available()&&Clock::now()<deadline;});
    std::string prefix;
    for(;;) {
        auto bytes=transfer.read();
        if(bytes.empty())break;
        if(bytes.size()>count-prefix.size())return {};
        prefix+=bytes;
    }
    return transfer.complete()&&prefix.size()==count ? prefix : std::string{};
}
MediaByteSource::Reader IptvVodHttpSource::openReader(std::uint64_t offset,std::uint64_t count) const {
    if(!available()||!count||offset>=size_||count>size_-offset)return {};
    auto transfer=std::make_shared<RangeTransfer>(locator_,offset,offset+count-1,size_,validator_,[this]{return available();});
    // Actual range acquisition runs in the existing authenticated media
    // body writer; never wait for the origin on the serial Core listener.
    return [this,transfer] {
        auto bytes=transfer->read();
        if(!bytes.empty())lastRead_.store(Clock::now().time_since_epoch().count());
        return bytes;
    };
}
VodAcquisitionResult IptvVodHttpSource::acquireTo(int fd,const std::function<bool()>& allowed,
    const std::function<void(std::uint64_t,std::uint64_t)>& progress) const {
    // Reuse the finite private origin and its range/header/validator and
    // terminal CURL validation, not the playback HTTP response reader.
    const auto current=[&] {
        try{return available()&&allowed&&allowed();}catch(...){return false;}
    };
    VodAcquisitionResult result;
    const auto fail=[&](VodAcquisitionState state){result.state=state;return result;};
    if(!current())return fail(VodAcquisitionState::interrupted);
    struct stat initial{};
    const int flags=::fcntl(fd,F_GETFL);
    if(flags<0||(flags&O_ACCMODE)==O_RDONLY||(flags&O_APPEND)||
        ::fstat(fd,&initial)!=0||!S_ISREG(initial.st_mode)||initial.st_size!=0||
        size_>static_cast<std::uint64_t>(std::numeric_limits<off_t>::max()))
        return fail(VodAcquisitionState::stagingFailed);
    RangeTransfer transfer(locator_,0,size_-1,size_,validator_,current);
    std::string prefix;
    for(;;) {
        auto bytes=transfer.read();
        if(!current())return fail(VodAcquisitionState::interrupted);
        if(bytes.empty())break;
        if(bytes.size()>size_-result.bytes)return fail(VodAcquisitionState::originFailed);
        if(prefix.size()<512)
            prefix.append(bytes,0,std::min<std::size_t>(bytes.size(),512-prefix.size()));
        std::size_t done=0;
        while(done<bytes.size()) {
            if(!current())return fail(VodAcquisitionState::interrupted);
            ssize_t n=::pwrite(fd,bytes.data()+done,bytes.size()-done,static_cast<off_t>(result.bytes));
            if(n<0&&errno==EINTR)continue;
            if(n<=0)return fail(VodAcquisitionState::stagingFailed);
            done+=static_cast<std::size_t>(n);
            result.bytes+=static_cast<std::uint64_t>(n);
        }
        try{if(progress)progress(result.bytes,size_);}catch(...){return fail(VodAcquisitionState::interrupted);}
    }
    if(!transfer.complete()||result.bytes!=size_||videoType(prefix)!=type_)
        return fail(VodAcquisitionState::originFailed);
    if(!current())return fail(VodAcquisitionState::interrupted);
    int synced;
    do{synced=::fsync(fd);}while(synced<0&&errno==EINTR&&current());
    struct stat staged{};
    if(synced!=0||::fstat(fd,&staged)!=0||staged.st_dev!=initial.st_dev||
        staged.st_ino!=initial.st_ino||staged.st_size!=static_cast<off_t>(size_))
        return fail(VodAcquisitionState::stagingFailed);
    if(!current())return fail(VodAcquisitionState::interrupted);
    return fail(VodAcquisitionState::complete);
}

}
