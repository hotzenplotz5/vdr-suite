#include <tuple>
#include "M3uSourceRuntime.h"
#include <algorithm>
#include <cerrno>
#include <curl/curl.h>
#include <fcntl.h>
#include <limits>
#include <sstream>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace vdrsuite::iptv {
namespace {
constexpr std::size_t MaxFile=64*1024*1024, MaxUrl=64*1024;
struct Fd {
    int value;
    explicit Fd(int fd):value(fd){}
    ~Fd(){if(value>=0)::close(value);}
    Fd(const Fd&)=delete;
    Fd& operator=(const Fd&)=delete;
};
bool privateType(int fd,bool dir,struct stat& st) {
    return fd>=0&&::fstat(fd,&st)==0&&st.st_uid==::geteuid()&&
        (dir?S_ISDIR(st.st_mode)&&(st.st_mode&07777)==0700:
             S_ISREG(st.st_mode)&&(st.st_mode&07777)==0600&&st.st_nlink==1);
}
bool privateDirectory(int fd) {struct stat st{}; return privateType(fd,true,st);}
int openDirectory(const std::string& path) {return ::open(path.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);}
bool safeId(const std::string& id) {
    return id.size()==32&&std::all_of(id.begin(),id.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});
}
std::string definitionName(const std::string& id,std::int64_t revision) {
    return safeId(id)&&revision>0?id+"."+std::to_string(revision)+".source":std::string{};
}
bool validUrl(std::string_view input) {
    if(input.empty()||input.size()>MaxUrl||std::any_of(input.begin(),input.end(),[](unsigned char c){return c<=0x20||c==0x7f;}))return false;
    const std::string url(input);
    auto* parsed=curl_url(); if(!parsed)return false;
    char *scheme=nullptr,*host=nullptr;
    const bool valid=curl_url_set(parsed,CURLUPART_URL,url.c_str(),0)==CURLUE_OK&&
        curl_url_get(parsed,CURLUPART_SCHEME,&scheme,0)==CURLUE_OK&&
        (std::string_view(scheme)=="http"||std::string_view(scheme)=="https")&&
        curl_url_get(parsed,CURLUPART_HOST,&host,0)==CURLUE_OK&&host&&*host;
    curl_free(scheme);curl_free(host);curl_url_cleanup(parsed);return valid;
}
// Match the existing Python provider policy, without resolving or fetching.
bool validGuideUrl(std::string_view input) {
    if(input.size()>8192||input.rfind("https://",0)!=0||
        input.find_first_of("#\\")!=input.npos||
        std::any_of(input.begin(),input.end(),[](unsigned char c){return c<=32||c>=127;}))return false;
    const auto rest=input.substr(8);
    const auto split=rest.find_first_of("/?");
    auto authority=rest.substr(0,split);
    if(split!=rest.npos && rest.substr(split).rfind("//",0)==0)return false;
    const auto port=authority.find(':');
    if(port!=authority.npos) {
        if(authority.substr(port+1)!="443")return false;
        authority=authority.substr(0,port);
    }
    return !authority.empty() && authority.find_first_not_of(
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-")==authority.npos;
}
std::string guideUrlName(const SourceMetadata& source) {
    return safeId(source.sourceId)&&source.revision>0?
        source.sourceId+"."+std::to_string(source.revision)+".guide-url":std::string{};
}
std::string guideVersionAt(int dir,const std::string& name) {
    if(name.empty())return {};
    Fd file(::openat(dir,name.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC));
    if(file.value<0)return errno==ENOENT?"none":std::string{};
    struct stat st{};
    if(!privateType(file.value,false,st)||st.st_size>8192)return {};
    // File identity and timestamps, not a credential hash. Replacements use
    // atomic rename so the old version cannot authorize a different file.
    return "configured:"+std::to_string(st.st_dev)+":"+std::to_string(st.st_ino)+":"+
        std::to_string(st.st_mtim.tv_sec)+":"+std::to_string(st.st_mtim.tv_nsec)+":"+
        std::to_string(st.st_ctim.tv_sec)+":"+std::to_string(st.st_ctim.tv_nsec);
}
bool validInput(const std::string& kind,std::string_view input) {
    if(kind=="xtream"||kind=="xtream-live")return validUrl(input)&&validXtreamExport(std::string(input));
    if(kind=="m3u-url")return validUrl(input);
    return kind=="m3u-file"&&!input.empty()&&input.size()<=MaxFile&&input.find('\0')==input.npos;
}
bool validName(const std::string& name) {
    return !name.empty()&&name.size()<=256&&std::none_of(name.begin(),name.end(),[](unsigned char c){return c<0x20||c==0x7f;});
}
bool writeAll(int fd,std::string_view input) {
    while(!input.empty()){
        const auto n=::write(fd,input.data(),input.size());
        if(n<0&&errno==EINTR)continue;
        if(n<=0)return false;
        input.remove_prefix(static_cast<std::size_t>(n));
    }
    return true;
}
// Caller holds the directory's exclusive flock. For playlist definitions,
// source revisions are immutable and only an unpublished next revision may
// be replaced. The separate guide URL may be atomically replaced under its
// existing publication lock after the file-version check. Recover only the
// well-known incomplete temp file; never edit a published file in place.
bool prepare(int dir,const std::string& name,std::string_view input,bool replaceExisting) {
    if(name.empty())return false;
    const auto temp=name+".tmp";
    if(::unlinkat(dir,temp.c_str(),0)!=0&&errno!=ENOENT)return false;
    Fd file(::openat(dir,temp.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));
    if(file.value<0)return false;
    bool ok=::fchmod(file.value,0600)==0&&writeAll(file.value,input)&&::fsync(file.value)==0;
    if(ok) {
        if(replaceExisting)ok=::renameat(dir,temp.c_str(),dir,name.c_str())==0;
        else ok=::linkat(dir,temp.c_str(),dir,name.c_str(),0)==0;
    }
    const bool removed=::unlinkat(dir,temp.c_str(),0)==0||errno==ENOENT;
    const bool synced=::fsync(dir)==0;
    return ok&&removed&&synced;
}
std::optional<std::string> readDefinition(int dir,const SourceMetadata& source,std::size_t budget) {
    const auto name=definitionName(source.sourceId,source.revision);
    if(name.empty())return {};
    Fd file(::openat(dir,name.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC));
    struct stat st{};
    const auto limit=source.kind!="m3u-file"?MaxUrl:std::min(MaxFile,budget);
    if(!privateType(file.value,false,st)||st.st_size<=0||static_cast<std::uint64_t>(st.st_size)>limit)return {};
    std::string input(static_cast<std::size_t>(st.st_size),'\0');
    std::size_t offset=0;
    while(offset<input.size()){
        const auto n=::read(file.value,input.data()+offset,input.size()-offset);
        if(n<0&&errno==EINTR)continue;
        if(n<=0)return {};
        offset+=static_cast<std::size_t>(n);
    }
    return validInput(source.kind,input)?std::optional<std::string>{std::move(input)}:std::nullopt;
}
}
std::string M3uSourceRuntime::guideStatus(const std::string& source,std::int64_t revision) const {
    if(!safeId(source)||revision<=0)return {};
    Fd dir(::open(directory_.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));
    struct stat st{};
    if(!privateType(dir.value,true,st))return {};
    Fd file(::openat(dir.value,(source+".guide-status").c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC));
    if(!privateType(file.value,false,st)||st.st_size<1||st.st_size>80)return {};
    std::string data(st.st_size,'\0');
    if(::read(file.value,data.data(),data.size())!=st.st_size||data.back()!='"')return {};
    const auto prefix="\""+std::to_string(revision)+"|";
    if(data.compare(0,prefix.size(),prefix)!=0)return {};
    const auto value=data.substr(prefix.size(),data.size()-prefix.size()-1);
    const auto split=value.find('|');
    const auto code=value.substr(0,split);
    if(code!="sent"&&code!="unchanged"&&code!="failed"&&code!="pending")return {};
    if(split==value.npos||value.size()!=split+11||value.find_first_not_of("0123456789",split+1)!=value.npos)return {};
    return value;
}
std::string M3uSourceRuntime::guideProviderVersion(const SourceMetadata& source) const {
    Fd dir(openDirectory(directory_));
    if(!privateDirectory(dir.value)||source.activeRevision!=source.revision||source.activeGeneration.empty())return {};
    return guideVersionAt(dir.value,guideUrlName(source));
}
M3uSourceRuntime::GuideProviderResult M3uSourceRuntime::saveGuideProvider(const SourceMetadata& expected,
    const std::string& expectedVersion,std::string_view input,std::string* savedVersion) {
    using R=GuideProviderResult;
    if(input!="off"&&!validGuideUrl(input))return R::invalid;
    Fd dir(openDirectory(directory_));
    if(!privateDirectory(dir.value))return R::unavailable;
    // Reuse the source owner's existing directory lock and existing per-source
    // guide publication lock. Never race an in-flight publish or wait on HTTP.
    if(::flock(dir.value,LOCK_EX|LOCK_NB)!=0)return R::conflict;
    const auto current=repository_.read(expected.backendId,expected.sourceId);
    if(!current||current->revision!=expected.revision||current->activeRevision!=current->revision||
        current->activeGeneration.empty()||current->activeGeneration!=expected.activeGeneration)return R::conflict;
    const auto name=guideUrlName(*current);
    if(name.empty())return R::invalid;
    Fd guideLock(::openat(dir.value,(current->sourceId+".guide-lock").c_str(),
        O_RDWR|O_CREAT|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC,0600));
    struct stat st{};
    if(!privateType(guideLock.value,false,st))return R::unavailable;
    if(::flock(guideLock.value,LOCK_EX|LOCK_NB)!=0)return R::conflict;
    const auto version=guideVersionAt(dir.value,name);
    if(version.empty())return R::unavailable;
    if(version!=expectedVersion)return R::conflict;
    if(input=="off") {
        if(version!="none" && (::unlinkat(dir.value,name.c_str(),0)!=0||::fsync(dir.value)!=0))
            return R::unavailable;
        if(savedVersion)*savedVersion="none";
        return R::saved;
    }
    // Same private storage contract as the helper; no URL in SQL or response.
    // Keep publication checkpoints (including pending) untouched. The helper
    // detects a changed provider and requires explicit initial approval.
    if(!prepare(dir.value,name,input,true))return R::unavailable;
    const auto next=guideVersionAt(dir.value,name);
    if(next.empty()||next=="none")return R::unavailable;
    if(savedVersion)*savedVersion=next;
    return R::saved;
}
bool M3uSourceRuntime::initialize() {
    Fd dir(openDirectory(directory_));
    return privateDirectory(dir.value)&&repository_.ensureSchema();
}
std::optional<SourceMetadata> M3uSourceRuntime::create(const std::string& backend,const std::string& name,
    const std::string& kind,std::string_view input) {
    if(backend.empty()||!validName(name)||!validInput(kind,input))return {};
    Fd dir(openDirectory(directory_));
    if(!privateDirectory(dir.value)||::flock(dir.value,LOCK_EX|LOCK_NB)!=0)return {};
    const auto id=repository_.allocateSourceId();
    if(!id||!prepare(dir.value,definitionName(*id,1),input,false))return {};
    return repository_.createPrepared(backend,*id,name,kind);
}
bool M3uSourceRuntime::update(const SourceMetadata& expected,const std::string& name,
    const std::string& kind,std::string_view input) {
    if(!validName(name)||!validInput(kind,input)||expected.revision<=0||
        expected.revision==std::numeric_limits<std::int64_t>::max())return false;
    Fd dir(openDirectory(directory_));
    if(!privateDirectory(dir.value)||::flock(dir.value,LOCK_EX|LOCK_NB)!=0)return false;
    const auto current=repository_.read(expected.backendId,expected.sourceId);
    if(!current||current->revision!=expected.revision)return false;
    if(!prepare(dir.value,definitionName(current->sourceId,current->revision+1),input,true))return false;
    return repository_.update(*current,name,kind);
}
PersistentRefreshResult M3uSourceRuntime::refresh(const SourceMetadata& expected,const M3uLimits& limits,
    const M3uCancellationCheck& cancellation,const std::function<bool()>& mayPublish) {
    if(cancellation&&cancellation())return {PersistentRefreshState::acquisitionFailed,M3uRefreshResult::cancelled};
    const auto current=repository_.read(expected.backendId,expected.sourceId);
    if(!current||current->revision!=expected.revision||current->activeGeneration!=expected.activeGeneration)
        return {PersistentRefreshState::stale};
    Fd dir(openDirectory(directory_));
    if(!privateDirectory(dir.value))return {PersistentRefreshState::privateStorageFailed};
    auto input=readDefinition(dir.value,*current,limits.maxBytes);
    if(!input)return {PersistentRefreshState::privateStorageFailed};
    if(current->kind=="xtream"||current->kind=="xtream-live") {
        const auto allowed=[&]{return !(cancellation&&cancellation())&&(!mayPublish||mayPublish());};
        if(!allowed())return {PersistentRefreshState::stale};
        auto info=inspectXtream(*input,cancellation);
        if(!allowed())return {PersistentRefreshState::stale};
        const auto latest=repository_.read(current->backendId,current->sourceId);
        if(!latest||latest->revision!=current->revision||latest->activeGeneration!=current->activeGeneration)
            return {PersistentRefreshState::stale};
        accounts_.record(*current,info);
        PersistentRefreshResult liveResult{PersistentRefreshState::acquisitionFailed};
        if(current->kind=="xtream-live") {
            if(info) {
                const auto live=fetchXtreamLive(*input,*info,limits,cancellation);
                if(live&&allowed())liveResult=catalog_.publishLive(*current,*live,cancellation,mayPublish);
            }
        } else {
            // Playlist-only providers can still publish when player_api.php is absent.
            liveResult=catalog_.refreshHttp(*current,*input,limits,cancellation,mayPublish);
        }
        // A provider VOD failure cannot roll back a live result. Both use the
        // same admitted worker and private export; no second scheduler.
        if(info&&info->state==XtreamAccount::State::Active&&allowed())try {
            const auto state=repository_.vodState(*current);
            const auto vod=state?fetchXtreamVod(*input,current->sourceId,*info,limits,cancellation):std::nullopt;
            if(vod&&allowed()) {
                liveResult.vodPublished=repository_.publishVod(*current,*state,*vod,true,allowed);
                if(liveResult.vodPublished)locators_.retireVod(current->sourceId,state->generation);
            }
        } catch(...) { /* Preserve independent live and last-good VOD results. */ }
        return liveResult;
    }
    if(current->kind=="m3u-url")return catalog_.refreshHttp(*current,*input,limits,cancellation,mayPublish);
    std::istringstream stream(std::move(*input));
    return catalog_.refreshStream(*current,stream,limits,cancellation,mayPublish);
}
bool M3uSourceRuntime::refreshVodEpisodes(const SourceMetadata& source,const VodState& state,const std::string& series,
    const M3uCancellationCheck& cancellation,const std::function<bool()>& mayPublish) {
    const auto allowed=[&]{return !(cancellation&&cancellation())&&(!mayPublish||mayPublish());};
    if(!allowed()||(source.kind!="xtream"&&source.kind!="xtream-live")||state.revision!=source.revision)return false;
    const auto parent=repository_.vodSeries(source,state,series);
    if(!parent||!parent->providerId)return false;
    Fd dir(openDirectory(directory_));
    if(!privateDirectory(dir.value))return false;
    const auto input=readDefinition(dir.value,source,MaxFile);
    if(!input||!allowed())return false;
    const auto info=inspectXtream(*input,cancellation);
    if(!info||!allowed())return false;
    const auto episodes=fetchXtreamEpisodes(*input,source.sourceId,*info,parent->providerId,cancellation);
    return episodes&&allowed()&&repository_.saveVodEpisodes(source,state,series,*episodes,allowed);
}
namespace {
std::string hintKey(const std::string& hint) {  // FNV-1a; identity, not secrecy
    std::uint64_t value=1469598103934665603ULL;
    for(const unsigned char c:hint) { value^=c; value*=1099511628211ULL; }
    return std::to_string(value);
}
std::string jsonText(const std::string& value) {
    std::string out="\"";
    for(const unsigned char c:value) {
        if(c=='"'||c=='\\') { out+='\\'; out+=static_cast<char>(c); }
        else if(c>=32)out+=static_cast<char>(c);
    }
    return out+'"';
}
}
void M3uSourceRuntime::syncCatalog(const std::string& backend) {
    if(!suggestions_)return;
    std::lock_guard<std::mutex> lock(catalogConfigMutex_);
    const auto config=repository_.catalogConfig(backend);
    suggestions_->configure(config.enabled,config.countries,config.logos);
    if(logos_)logos_->allow(config.enabled&&config.logos);
}
std::optional<std::string> M3uSourceRuntime::catalogLogo(
    const std::string& backend,const std::string& name) {
    syncCatalog(backend);
    return logos_?logos_->read(name):std::nullopt;
}
CatalogBrowseView M3uSourceRuntime::browseCatalog(
    const std::string& backend,const CatalogBrowseQuery& query) {
    syncCatalog(backend);
    return suggestions_?suggestions_->browse(query):CatalogBrowseView{};
}
std::string M3uSourceRuntime::catalogStatus(const std::string& backend) {
    syncCatalog(backend);
    const auto config=repository_.catalogConfig(backend);
    return std::string("{\"enabled\":")+(config.enabled?"true":"false")+",\"logos\":"+(config.logos?"true":"false")+",\"countries\":"+
        jsonText(config.countries)+",\"version\":"+std::to_string(config.version)+",\"state\":"+
        jsonText(suggestions_?suggestions_->state():"disabled")+'}';
}
CatalogView M3uSourceRuntime::suggest(const SourceMetadata& source,
    const std::vector<CatalogRow>& rows,const std::string& query,bool details) {
    CatalogView view;
    syncCatalog(source.backendId);
    if(suggestions_)view.state=suggestions_->state();
    // The plain channel list only adds logos, and only with a loaded catalog.
    if(!details&&(!logos_||view.state!="ready"))return view;
    view.pending=logos_&&suggestions_&&suggestions_->logosDue();
    if(!details&&!repository_.catalogConfig(source.backendId).logos)return view;
    view.logos.resize(rows.size());
    const auto logo=[&](std::size_t row,const CatalogMatchInput& input) {
        if(!logos_||view.state!="ready")return;
        if(const auto url=suggestions_->logo(input))view.logos[row]=logos_->served(*url);
    };
    std::map<std::tuple<std::string,std::string,std::string,std::string>,IptvCatalogMapping> mappings;
    for(auto& m:repository_.catalogMappings(source))
        mappings[{m.name,m.group,m.kind,m.hintKey}]=m;
    // selection() also aggregates the whole catalog, so ask only when a row can
    // actually carry a manual guide mapping ("hours|minutes|channelId=key,...").
    std::map<std::string,std::string> guide;
    const bool verified=std::any_of(rows.begin(),rows.end(),[](const CatalogRow& r){return r.verifiedTid!=0;});
    if(const auto selection=verified?repository_.selection(source):std::nullopt) {
        const auto at=selection->guide.find('|',selection->guide.find('|')+1);
        if(at!=std::string::npos) {
            std::istringstream pairs(selection->guide.substr(at+1));
            for(std::string pair;std::getline(pairs,pair,',');) {
                const auto eq=pair.find('=');
                if(eq!=std::string::npos)guide[pair.substr(0,eq)]=pair.substr(eq+1);
            }
        }
    }
    view.rows.resize(rows.size());
    std::vector<CatalogMatchInput> inputs;
    std::vector<std::size_t> open;
    for(std::size_t i=0;i<rows.size();++i) {
        const auto& row=rows[i];
        std::string hint;
        if(row.position>=0) {
            const auto locator=locators_.read(source.sourceId,source.activeGeneration,
                static_cast<std::size_t>(row.position));
            if(locator)hint=locator->hint;
        }
        const auto own=mappings.find({row.name,row.group,row.kind,hintKey(hint)});
        if(own!=mappings.end()) {
            const auto& m=own->second;
            view.rows[i]="{\"match\":\"manual\",\"mapped\":true,\"total\":1,\"candidates\":[{\"channelId\":"+
                jsonText(m.channelId)+",\"name\":"+jsonText(m.channelName)+",\"feedId\":"+jsonText(m.feedId)+
                ",\"feedName\":"+jsonText(m.feedId)+"}]}";
            logo(i,{row.name,{},{},m.feedId.empty()?m.channelId:m.channelId+'@'+m.feedId});
            continue;
        }
        CatalogMatchInput input{row.name,hint,row.classification.substr(0,2),{}};
        if(row.verifiedTid) {
            const auto it=guide.find("I-1-"+std::to_string(row.verifiedTid)+"-1");
            if(it!=guide.end())input.explicitKey=it->second;
        }
        logo(i,input);
        inputs.push_back(std::move(input));
        open.push_back(i);
    }
    if(suggestions_) {
        if(const auto found=suggestions_->suggest(inputs))
            for(std::size_t i=0;i<open.size()&&i<found->size();++i)view.rows[open[i]]=(*found)[i];
        if(!query.empty())view.results=suggestions_->search(query);
    }
    view.pending=logos_&&(logos_->pending()||(suggestions_&&suggestions_->logosDue()));
    return view;
}
M3uSourceRuntime::MappingResult M3uSourceRuntime::saveMapping(const SourceMetadata& source,
    const std::string& entryId,const std::string& target) {
    const auto row=repository_.resolveActive(source,entryId);
    if(!row||row->position<0)return MappingResult::unknownEntry;
    const auto locator=locators_.read(source.sourceId,source.activeGeneration,
        static_cast<std::size_t>(row->position));
    if(!locator)return MappingResult::unknownEntry;
    IptvCatalogMapping mapping{row->name,row->group,row->kind,hintKey(locator->hint),{},{},{}};
    if(target!="-") {
        // Only channels of the loaded catalog can be chosen.
        syncCatalog(source.backendId);
        const auto name=suggestions_?suggestions_->lookup(target):std::nullopt;
        if(!name)return MappingResult::unknownChannel;
        const auto at=target.find('@');
        mapping.channelId=target.substr(0,at);
        if(at!=std::string::npos)mapping.feedId=target.substr(at+1);
        mapping.channelName=name->channel;
    }
    return repository_.saveCatalogMapping(source,mapping)?MappingResult::saved:MappingResult::conflict;
}
std::optional<std::string> M3uSourceRuntime::resolveVod(const SourceMetadata& source,
    const VodState& state,const std::string& type,const std::string& id) {
    const auto current=repository_.read(source.backendId,source.sourceId);
    if(!current||current->revision!=source.revision)return {};
    if(current->kind=="m3u-file"||current->kind=="m3u-url")
        return catalog_.resolveVod(*current,state,type,id);
    if(current->kind!="xtream"&&current->kind!="xtream-live")return {};
    const auto item=repository_.vodPlayable(*current,state,type,id);
    if(!item||!item->providerId)return {};
    Fd dir(openDirectory(directory_));
    if(!privateDirectory(dir.value))return {};
    const auto input=readDefinition(dir.value,*current,MaxFile);
    if(!input)return {};
    const auto locator=xtreamVodLocator(*input,type,*item);
    // Configuration or lazy episode refresh may have raced the private read.
    const auto latest=repository_.vodPlayable(*current,state,type,id);
    if(!latest||latest->providerId!=item->providerId||latest->container!=item->container)return {};
    return locator;
}
std::optional<std::string> M3uSourceRuntime::resolve(const SourceMetadata& expected,const std::string& entryId) {
    return catalog_.resolve(expected,entryId);
}
}
