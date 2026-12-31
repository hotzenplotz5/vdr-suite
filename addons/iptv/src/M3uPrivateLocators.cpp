#include "M3uPrivateLocators.h"
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace vdrsuite::iptv {
namespace {
constexpr std::uint64_t MaxEntries = 250000, MaxPayload = 64 * 1024 * 1024;
constexpr std::uint64_t HeaderSize = 16, IndexSize = 16;
constexpr std::uint64_t MaxField = 64 * 1024;
using Bytes = std::array<unsigned char, 16>;
struct Fd {
    int value;
    explicit Fd(int fd) : value(fd) {}
    ~Fd() { if (value >= 0) ::close(value); }
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
};
bool id(const std::string& value) {
    return value.size()==32 && std::all_of(value.begin(),value.end(),[](char c) {
        return (c>='0'&&c<='9')||(c>='a'&&c<='f');
    });
}
std::string filename(const std::string& source, const std::string& generation,bool vod=false) {
    return id(source)&&id(generation) ? source+"."+generation+(vod?".vod-locators":".locators") : std::string{};
}
bool vodKey(const std::string& source,const std::string& key) {
    return id(source)&&key.size()<=128&&key.rfind("vod_"+source+"_",0)==0&&
        key.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")==key.npos;
}
bool privateType(int fd, bool directory, struct stat& st) {
    return fd>=0 && ::fstat(fd,&st)==0 && st.st_uid==::geteuid() &&
        (directory ? S_ISDIR(st.st_mode) && (st.st_mode&07777)==0700 :
            S_ISREG(st.st_mode) && (st.st_mode&07777)==0600);
}
bool writeAll(int fd, const void* data, std::size_t size) {
    auto* p=static_cast<const unsigned char*>(data);
    while(size) {
        const auto n=::write(fd,p,size);
        if(n<0&&errno==EINTR) continue;
        if(n<=0) return false;
        p+=n; size-=static_cast<std::size_t>(n);
    }
    return true;
}
bool readAt(int fd, void* data, std::size_t size, std::uint64_t offset) {
    auto* p=static_cast<unsigned char*>(data);
    while(size) {
        const auto n=::pread(fd,p,size,static_cast<off_t>(offset));
        if(n<0&&errno==EINTR) continue;
        if(n<=0) return false;
        p+=n; size-=static_cast<std::size_t>(n); offset+=n;
    }
    return true;
}
void encode(Bytes& bytes, std::size_t start, std::uint64_t n) {
    for(std::size_t i=0;i<8;++i) bytes[start+i]=static_cast<unsigned char>(n>>(i*8));
}
std::uint64_t decode(const Bytes& bytes, std::size_t start) {
    std::uint64_t n=0;
    for(std::size_t i=0;i<8;++i) n|=static_cast<std::uint64_t>(bytes[start+i])<<(i*8);
    return n;
}
constexpr std::uint64_t Magic=0x31534c5054564956ULL;
bool field(const std::string& s) { return s.size()<=MaxField&&s.find('\0')==s.npos; }
struct Reader {
    Fd directory, file;
    std::uint64_t count=0, size=0;
    bool valid=false;
    Reader(const std::string& path, const std::string& name)
      : directory(::open(path.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC)),
        file(openFile(directory.value,name)) {
        struct stat st{};
        Bytes h{};
        if(!privateType(file.value,false,st)||st.st_size<0||!readAt(file.value,h.data(),h.size(),0)) return;
        size=static_cast<std::uint64_t>(st.st_size); count=decode(h,8);
        valid=decode(h,0)==Magic&&count>0&&count<=MaxEntries&&size>=HeaderSize+count*IndexSize&&
            size<=HeaderSize+count*IndexSize+MaxPayload;
    }
    static int openFile(int fd,const std::string& name) {
        struct stat st{};
        if(name.empty()||!privateType(fd,true,st)) return -1;
        return ::openat(fd,name.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    }
    std::optional<PrivateLocator> get(std::size_t pos) const {
        if(!valid||pos>=count) return {};
        Bytes idx{};
        if(!readAt(file.value,idx.data(),idx.size(),HeaderSize+pos*IndexSize)) return {};
        const auto offset=decode(idx,0), total=decode(idx,8);
        if(offset<HeaderSize+count*IndexSize||offset>size||total>size-offset||total<2||total>2*MaxField+1) return {};
        std::string data(static_cast<std::size_t>(total),'\0');
        if(!readAt(file.value,data.data(),data.size(),offset)) return {};
        const auto split=data.find('\0');
        if(split==0||split==data.npos||data.find('\0',split+1)!=data.npos||split>MaxField||data.size()-split-1>MaxField) return {};
        return PrivateLocator{data.substr(0,split),data.substr(split+1)};
    }
};
}
void M3uPrivateLocators::retire(const std::string& source,const std::string& generation) const {
    retireFile(filename(source,generation));
}
void M3uPrivateLocators::retireVod(const std::string& source,const std::string& generation) const {
    retireFile(filename(source,generation,true));
}
void M3uPrivateLocators::retireFile(const std::string& name) const {
    if(name.empty())return;
    Fd dir(::open(directory_.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));
    struct stat st{};
    if(privateType(dir.value,true,st))::unlinkat(dir.value,name.c_str(),0);
}
bool M3uPrivateLocators::prepare(const std::string& source,const std::string& generation,
                                const std::vector<PrivateLocator>& entries) const {
    return prepareFile(filename(source,generation),entries);
}
bool M3uPrivateLocators::prepareVod(const std::string& source,const std::string& generation,
    std::vector<PrivateLocator> entries) const {
    const auto name=filename(source,generation,true);
    if(name.empty()||entries.size()>MaxEntries)return false;
    // An empty VOD projection has no resolvable rows and needs no file.
    if(entries.empty())return true;
    std::sort(entries.begin(),entries.end(),[](const auto& a,const auto& b){return a.hint<b.hint;});
    for(std::size_t i=0;i<entries.size();++i)
        if(!vodKey(source,entries[i].hint)||(i&&entries[i-1].hint==entries[i].hint))return false;
    return prepareFile(name,entries);
}
bool M3uPrivateLocators::prepareFile(const std::string& name,
    const std::vector<PrivateLocator>& entries) const {
    if(name.empty()||entries.empty()||entries.size()>MaxEntries) return false;
    std::uint64_t payload=0;
    for(const auto& e:entries) {
        if(e.url.empty()||!field(e.url)||!field(e.hint)) return false;
        payload+=e.url.size()+1+e.hint.size();
        if(payload>MaxPayload) return false;
    }
    Fd dir(::open(directory_.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));
    struct stat st{};
    if(!privateType(dir.value,true,st)) return false;
    const auto temp=name+".tmp";
    Fd file(::openat(dir.value,temp.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));
    if(file.value<0) return false;
    bool ok=::fchmod(file.value,0600)==0;
    Bytes header{}; encode(header,0,Magic); encode(header,8,entries.size());
    ok=ok&&writeAll(file.value,header.data(),header.size());
    std::uint64_t offset=HeaderSize+entries.size()*IndexSize;
    for(const auto& e:entries) {
        Bytes idx{}; const auto size=e.url.size()+1+e.hint.size();
        encode(idx,0,offset); encode(idx,8,size); offset+=size;
        ok=ok&&writeAll(file.value,idx.data(),idx.size());
    }
    for(const auto& e:entries) {
        ok=ok&&writeAll(file.value,e.url.c_str(),e.url.size()+1)&&writeAll(file.value,e.hint.data(),e.hint.size());
    }
    ok=ok&&::fsync(file.value)==0&&::linkat(dir.value,temp.c_str(),dir.value,name.c_str(),0)==0;
    // Never overwrite an existing immutable generation. A failed fsync after
    // linking can leave an orphan, but the caller must not publish metadata.
    const bool removed=::unlinkat(dir.value,temp.c_str(),0)==0;
    const bool synced=::fsync(dir.value)==0;
    return ok&&removed&&synced;
}
std::optional<PrivateLocator> M3uPrivateLocators::read(const std::string& source,const std::string& generation,
                                                     std::size_t position) const {
    return Reader(directory_,filename(source,generation)).get(position);
}
std::optional<std::string> M3uPrivateLocators::readVod(const std::string& source,const std::string& generation,
    const std::string& key) const {
    if(!vodKey(source,key))return {};
    Reader reader(directory_,filename(source,generation,true));
    if(!reader.valid)return {};
    std::uint64_t first=0,last=reader.count;
    while(first<last) {
        const auto middle=first+(last-first)/2;
        auto row=reader.get(static_cast<std::size_t>(middle));
        if(!row||!vodKey(source,row->hint))return {};
        if(row->hint==key)return std::move(row->url);
        if(row->hint<key)first=middle+1;
        else last=middle;
    }
    return {};
}
std::optional<std::vector<PrivateLocator>> M3uPrivateLocators::readAll(const std::string& source,
                                                                      const std::string& generation) const {
    Reader reader(directory_,filename(source,generation));
    if(!reader.valid) return {};
    std::vector<PrivateLocator> result;
    result.reserve(reader.count);
    std::uint64_t total=0;
    for(std::size_t pos=0;pos<reader.count;++pos) {
        auto item=reader.get(pos);
        if(!item) return {};
        total+=item->url.size()+1+item->hint.size();
        if(total>MaxPayload) return {};
        result.push_back(std::move(*item));
    }
    return result;
}
}
