#include "M3uPersistentCatalog.h"
#include "IptvClassification.h"
#include "IptvVodCatalog.h"
#include <algorithm>
#include <array>
#include <cerrno>
#include <curl/curl.h>
#include <sys/random.h>
#include <unordered_map>

namespace vdrsuite::iptv {
namespace {
struct Pending {
    IptvCatalogRepository& repository;
    const SourceMetadata& source;
    const std::string& generation;
    const M3uPrivateLocators& locators;
    bool published=false;
    ~Pending() {
        try {
            if(!published&&!repository.abandon(source,generation))return;
            const auto& retired=published?source.activeGeneration:generation;
            if(retired.empty()||(published&&retired==generation))return;
            // begin() allocates a fresh generation. Retired IDs cannot be reactivated.
            locators.retire(source.sourceId,retired);
            for(;;) {
                const auto removed=repository.pruneInactive(source,retired);
                if(!removed||*removed<1000)break;
            }
        } catch(...) { /* Cleanup cannot roll back a completed publication. */ }
    }
};
std::string randomEntryId() {
    std::array<unsigned char,16> bytes{};
    std::size_t offset=0;
    while(offset<bytes.size()) {
        const auto n=::getrandom(bytes.data()+offset,bytes.size()-offset,0);
        if(n<0&&errno==EINTR) continue;
        if(n<=0) return {};
        offset+=static_cast<std::size_t>(n);
    }
    const char* hex="0123456789abcdef";
    std::string result="iptv_";
    for(auto byte:bytes) { result+=hex[byte>>4]; result+=hex[byte&15]; }
    return result;
}
std::string kindName(const M3uEntry& entry) {
    switch(classifyM3uEntry(entry)) {
        case M3uContentKind::live: return "live";
        case M3uContentKind::radio: return "radio";
        case M3uContentKind::vod: return "vod";
        default: return "unknown";
    }
}
std::string hint(const M3uEntry& entry) {
    const auto it=entry.attributes.find("tvg-id");
    if(it==entry.attributes.end()) return {};
    const auto first=it->second.find_first_not_of(" \t\r\n");
    if(first==std::string::npos) return {};
    return it->second.substr(first,it->second.find_last_not_of(" \t\r\n")-first+1);
}
struct Occurrence { std::size_t count=0, position=0; };
using HintIndex=std::unordered_map<std::string,Occurrence>;
HintIndex index(const std::vector<PrivateLocator>& entries) {
    HintIndex out;
    for(std::size_t i=0;i<entries.size();++i) if(!entries[i].hint.empty()) {
        auto& e=out[entries[i].hint]; ++e.count; e.position=i;
    }
    return out;
}
bool httpLocator(const std::string& url) {
    if(url.empty()||std::any_of(url.begin(),url.end(),[](unsigned char c){return c<0x20||c==0x7f;})) return false;
    auto* parsed=curl_url();
    if(!parsed) return false;
    char *scheme=nullptr,*host=nullptr;
    const bool valid=curl_url_set(parsed,CURLUPART_URL,url.c_str(),0)==CURLUE_OK &&
        curl_url_get(parsed,CURLUPART_SCHEME,&scheme,0)==CURLUE_OK &&
        (std::string_view(scheme)=="http"||std::string_view(scheme)=="https") &&
        curl_url_get(parsed,CURLUPART_HOST,&host,0)==CURLUE_OK && host && *host;
    curl_free(scheme); curl_free(host); curl_url_cleanup(parsed);
    return valid;
}
}
PersistentRefreshResult M3uPersistentCatalog::publishLive(const SourceMetadata& source,const M3uCatalog& catalog,
    const M3uCancellationCheck& cancellation,const std::function<bool()>& mayPublish) {
    if(source.kind!="xtream-live"||catalog.entries.empty()||(cancellation&&cancellation()))
        return {PersistentRefreshState::acquisitionFailed};
    const auto generation=repository_.begin(source);
    if(!generation)return {PersistentRefreshState::stale};
    Pending pending{repository_,source,*generation,locators_};
    const auto result=persist(source,*generation,catalog,cancellation,mayPublish);
    pending.published=result==PersistentRefreshState::published;
    return {result,M3uRefreshResult::published,200,pending.published?*generation:std::string{}};
}
PersistentRefreshResult M3uPersistentCatalog::refreshStream(const SourceMetadata& source,std::istream& input,
                                                              const M3uLimits& limits, const M3uCancellationCheck& cancellation,
                                                              const std::function<bool()>& mayPublish) {
    if(cancellation&&cancellation()) return {PersistentRefreshState::acquisitionFailed,M3uRefreshResult::cancelled};
    const auto generation=repository_.begin(source);
    if(!generation) return {PersistentRefreshState::stale};
    Pending pending{repository_,source,*generation,locators_};
    M3uSourceCatalog candidate;
    const auto acquired=refreshM3uStream(candidate,candidate.beginRefresh(cancellation),input,limits);
    if(acquired!=M3uRefreshResult::published) return {PersistentRefreshState::acquisitionFailed,acquired};
    const auto snapshot=candidate.snapshot();
    if(!snapshot) return {PersistentRefreshState::repositoryFailed,acquired};
    const auto result=persist(source,*generation,*snapshot,cancellation,mayPublish);
    pending.published=result==PersistentRefreshState::published;
    return {result,acquired,0,pending.published?*generation:std::string{}};
}
PersistentRefreshResult M3uPersistentCatalog::refreshHttp(const SourceMetadata& source,const std::string& url,
                                                            const M3uLimits& limits, const M3uCancellationCheck& cancellation,
                                                              const std::function<bool()>& mayPublish) {
    if(cancellation&&cancellation()) return {PersistentRefreshState::acquisitionFailed,M3uRefreshResult::cancelled};
    const auto generation=repository_.begin(source);
    if(!generation) return {PersistentRefreshState::stale};
    Pending pending{repository_,source,*generation,locators_};
    M3uSourceCatalog candidate;
    const auto acquired=refreshM3uHttp(candidate,candidate.beginRefresh(cancellation),url,limits);
    if(acquired.catalog!=M3uRefreshResult::published)
        return {PersistentRefreshState::acquisitionFailed,acquired.catalog,acquired.httpStatus};
    const auto snapshot=candidate.snapshot();
    if(!snapshot) return {PersistentRefreshState::repositoryFailed,acquired.catalog,acquired.httpStatus};
    const auto result=persist(source,*generation,*snapshot,cancellation,mayPublish);
    pending.published=result==PersistentRefreshState::published;
    return {result,acquired.catalog,acquired.httpStatus,pending.published?*generation:std::string{}};
}
PersistentRefreshState M3uPersistentCatalog::persist(const SourceMetadata& source,const std::string& generation,
                                                       const M3uCatalog& catalog, const M3uCancellationCheck& cancellation,
                                                       const std::function<bool()>& mayPublish) {
    const auto stopped=[&]{return cancellation&&cancellation();};
    if(stopped()) return PersistentRefreshState::stale;
    std::vector<PrivateLocator> privateRows;
    privateRows.reserve(catalog.entries.size());
    for(const auto& entry:catalog.entries) {
        if(stopped()) return PersistentRefreshState::stale;
        privateRows.push_back({entry.url,hint(entry)});
    }
    const auto newHints=index(privateRows);
    std::vector<CatalogRow> previous;
    HintIndex oldHints;
    // A changed source definition can denote a different provider. Never
    // carry bindings across revisions implicitly. Within one revision only
    // unique provider hints corroborated by unchanged display metadata match.
    if(!source.activeGeneration.empty()&&source.revision==source.activeRevision) {
        const auto old=locators_.readAll(source.sourceId,source.activeGeneration);
        if(!old) return PersistentRefreshState::privateStorageFailed;
        oldHints=index(*old);
        std::int64_t after=-1;
        for(;;) {
            if(stopped()) return PersistentRefreshState::stale;
            const auto page=repository_.page(source,{},after,100);
            if(!page) return PersistentRefreshState::stale;
            if(page->empty()) break;
            if(previous.size()+page->size()>old->size()) return PersistentRefreshState::repositoryFailed;
            for(const auto& row:*page) {
                if(row.position!=static_cast<std::int64_t>(previous.size())) return PersistentRefreshState::repositoryFailed;
                previous.push_back(row);
            }
            after=page->back().position;
        }
        if(previous.size()!=old->size()) return PersistentRefreshState::repositoryFailed;
    }
    if(stopped()) return PersistentRefreshState::stale;
    if(!locators_.prepare(source.sourceId,generation,privateRows)) return PersistentRefreshState::privateStorageFailed;
    std::vector<CatalogRow> batch;
    batch.reserve(1000);
    for(std::size_t i=0;i<catalog.entries.size();++i) {
        if(stopped()) return PersistentRefreshState::stale;
        const auto& entry=catalog.entries[i];
        const auto kind=kindName(entry);
        std::string identity;
        const auto now=newHints.find(privateRows[i].hint);
        const auto old=oldHints.find(privateRows[i].hint);
        if(now!=newHints.end()&&old!=oldHints.end()&&now->second.count==1&&old->second.count==1) {
            const auto& before=previous[old->second.position];
            if(before.name==entry.name&&before.group==entry.group&&before.kind==kind) identity=before.entryId;
        }
        if(identity.empty()) identity=randomEntryId();
        if(identity.empty()) return PersistentRefreshState::repositoryFailed;
        // Raw hints and URLs stay in protected generation files, not SQL.
        batch.push_back({identity,entry.name,entry.group,kind,{},static_cast<std::int64_t>(i),classifyIptv(entry)});
        if(batch.size()==1000||i+1==catalog.entries.size()) {
            if(!repository_.append(source,generation,batch)) return PersistentRefreshState::repositoryFailed;
            batch.clear();
        }
    }
    const auto allowed=[&]{return !stopped()&&(!mayPublish||mayPublish());};
    if(!repository_.publish(source,generation,static_cast<std::int64_t>(catalog.entries.size()),allowed))
        return PersistentRefreshState::repositoryFailed;
    // M3U shares the original acquisition; never fetch the playlist a second time.
    // Xtream uses the provider VOD lists in M3uSourceRuntime instead.
    if(source.kind=="m3u-file"||source.kind=="m3u-url")try {
        const auto state=repository_.vodState(source);
        if(state&&allowed()) {
            const auto vod=vodFromM3u(source.sourceId,catalog);
            std::string staged;
            const auto prepare=[&](const std::string& id) {
                std::vector<PrivateLocator> bindings;
                bindings.reserve(vod.movies.size()+vod.episodes.size());
                const auto add=[&](const VodItem& item) {
                    if(stopped()||item.sourceIndex<0||static_cast<std::size_t>(item.sourceIndex)>=catalog.entries.size())return false;
                    bindings.push_back({catalog.entries[static_cast<std::size_t>(item.sourceIndex)].url,item.id});
                    return true;
                };
                for(const auto& item:vod.movies)if(!add(item))return false;
                for(const auto& item:vod.episodes)if(!add(item))return false;
                if(!allowed()||!locators_.prepareVod(source.sourceId,id,std::move(bindings)))return false;
                staged=id;
                return true;
            };
            if(repository_.publishVod(source,*state,vod,false,allowed,prepare))
                locators_.retireVod(source.sourceId,state->generation);
            else if(!staged.empty())
                locators_.retireVod(source.sourceId,staged);
        }
    } catch(...) { /* VOD failure must not change the published live result. */ }
    return PersistentRefreshState::published;
}
std::optional<std::string> M3uPersistentCatalog::resolveVod(const SourceMetadata& source,const VodState& state,
    const std::string& type,const std::string& id) {
    if(source.kind!="m3u-file"&&source.kind!="m3u-url")return {};
    if(!repository_.vodPlayable(source,state,type,id))return {};
    auto locator=locators_.readVod(source.sourceId,state.generation,id);
    if(!locator||!httpLocator(*locator)||!repository_.vodPlayable(source,state,type,id))return {};
    return locator;
}
std::optional<std::string> M3uPersistentCatalog::resolve(const SourceMetadata& source,const std::string& entryId) {
    const auto row=repository_.resolveActive(source,entryId);
    if(!row||row->position<0) return {};
    auto locator=locators_.read(source.sourceId,source.activeGeneration,static_cast<std::size_t>(row->position));
    if(!locator||!httpLocator(locator->url)||!repository_.resolveActive(source,entryId)) return {};
    return std::move(locator->url);
}
}
