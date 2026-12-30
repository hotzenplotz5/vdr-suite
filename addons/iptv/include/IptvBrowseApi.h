// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "DashboardController.h"
#include "IptvCatalogRepository.h"
#include "IptvCatalogSuggestions.h"
#include "OsdJsonCursor.h"
#include "XtreamStatus.h"
#include <algorithm>
#include <limits>
#include <map>
#include <set>
#include <string_view>
#include <utility>

namespace vdrsuite::iptv {
enum class BrowseEndpoint { Sources, Library, Groups, Channels, Logo };
struct BrowseRequest {
    BrowseEndpoint endpoint = BrowseEndpoint::Library;
    std::string backendId, sourceId, generation, search;
    std::vector<std::string> entryIds;
    std::optional<std::string> group, afterGroup;
    std::int64_t after = -1, limit = 50;
    bool matches = false, catalogBrowse = false, nativeOnly = false;
    bool guidePreview=false,guideDiscovery=false,publicationPreview=false;
    std::int64_t previewRevision=0,guideVersion=0;
    std::string providerVersion;
    std::vector<std::string> nativeIds;
    CatalogBrowseQuery catalogFilter;
    std::string catalogQuery, logoName;
    std::string vodType, vodSeries;
    int vodSeason=0;
    bool loadVodEpisodes=false;
};
using CatalogSuggest = std::function<CatalogView(
    const SourceMetadata&, const std::vector<CatalogRow>&, const std::string&, bool details)>;
using CatalogBrowse = std::function<CatalogBrowseView(const std::string&,const CatalogBrowseQuery&)>;
using CatalogStatus = std::function<std::string(const std::string& backend)>;
namespace browse_detail {
inline bool token(const std::string& value, std::size_t maximum) {
    return !value.empty() && value.size()<=maximum && value!="." && value!=".." &&
        std::all_of(value.begin(),value.end(),[](unsigned char c){
            return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.';
        });
}
inline bool logoName(const std::string& value) {
    return value.size()>4 && value.size()<=24 &&
        value.compare(value.size()-4,4,".png")==0 &&
        std::all_of(value.begin(),value.end()-4,[](char c){return c>='0'&&c<='9';});
}
inline bool opaque(const std::string& value) {
    return value.size()==32 && std::all_of(value.begin(),value.end(),[](char c){
        return (c>='a'&&c<='f')||(c>='0'&&c<='9');
    });
}
inline bool decode(const std::string& wire,std::string& out,std::size_t maximum) {
    const auto hex=[](char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:-1;};
    out.clear();
    for(std::size_t i=0;i<wire.size();++i) {
        char c=wire[i];
        if(c=='%') {
            if(i+2>=wire.size())return false;
            const int a=hex(wire[i+1]),b=hex(wire[i+2]);
            if(a<0||b<0)return false;
            c=static_cast<char>(a*16+b);i+=2;
        } else if(c=='+')c=' ';
        if(c=='\0'||out.size()==maximum)return false;
        out+=c;
    }
    return agent::osd_json::validUtf8(out);
}
inline bool decimal(const std::string& value,std::int64_t max,std::int64_t& result) {
    if(value.empty()||(value.size()>1&&value.front()=='0'))return false;
    std::int64_t n=0;
    for(char c:value) {
        if(c<'0'||c>'9'||n>(max-(c-'0'))/10)return false;
        n=n*10+(c-'0');
    }
    result=n;return true;
}
inline std::string quote(const std::string& value) {
    constexpr char hex[]="0123456789abcdef";
    // Provider labels are untrusted bytes. Invalid UTF-8 is not forwarded as JSON.
    if(!agent::osd_json::validUtf8(value))return "\"[invalid text]\"";
    std::string out="\"";
    for(unsigned char c:value) {
        if(c=='"'||c=='\\'){out+='\\';out+=static_cast<char>(c);}
        else if(c<32){out+="\\u00";out+=hex[c>>4];out+=hex[c&15];}
        else out+=static_cast<char>(c);
    }
    return out+'"';
}
inline ApiResponse json(int status,std::string body) {
    return {status,"application/json",std::move(body),{{"Cache-Control","no-store"},{"X-Content-Type-Options","nosniff"}}};
}
inline ApiResponse error(int status,const char* code) {return json(status,std::string("{\"error\":{\"code\":\"")+code+"\"}}");}
}
inline bool validPreviewNativeId(const std::string& id) {
    if(id.size()!=11||id.rfind("I-1-",0)!=0||id.substr(9)!="-1")return false;
    const auto tid=id.substr(4,5);
    return tid.find_first_not_of("0123456789")==tid.npos&&tid>="10000"&&tid<="65535";
}
// The discovery helper emits ordered JSON with a fixed, redacted schema.
inline bool validGuideDiscoveryResult(const std::string& body) {
    if(body.size()>2048)return false;
    agent::osd_json::Cursor c(body);
    std::string state,plugin,publication,backend,ext,sourcePublication;
    bool flag=false;
    const auto oneOf=[](const std::string& value,std::initializer_list<std::string_view> values) {
        return std::find(values.begin(),values.end(),value)!=values.end();
    };
    return c.consume('{')&&c.key("automaticSwitch")&&c.boolean(flag)&&!flag&&
        c.consume(',')&&c.key("epgd")&&c.consume('{')&&
        c.key("importVerified")&&c.boolean(flag)&&!flag&&
        c.consume(',')&&c.key("publication")&&c.string(publication,40)&&publication=="owner_integration_required"&&
        c.consume(',')&&c.key("state")&&c.string(state,32)&&oneOf(state,{"not_observed","running_observed","ambiguous","not_verified"})&&
        c.consume(',')&&c.key("xmltvPlugin")&&c.string(plugin,32)&&oneOf(plugin,{"observed","not_observed","not_verified"})&&c.consume('}')&&
        c.consume(',')&&c.key("existingPublicationBackend")&&c.string(backend,8)&&backend=="extepg"&&
        c.consume(',')&&c.key("extepg")&&c.consume('{')&&
        c.key("importVerified")&&c.boolean(flag)&&!flag&&c.consume(',')&&
        c.key("state")&&c.string(ext,32)&&oneOf(ext,{"not_verified","api_detected","api_ready","api_not_ready"})&&
        c.consume('}')&&c.consume(',')&&c.key("sourcePublication")&&c.string(sourcePublication,32)&&
        oneOf(sourcePublication,{"extepg_pending","epgd_pending","extepg_checkpoint","epgd_checkpoint","no_checkpoint","not_verified"})&&
        c.consume('}')&&c.finished();
}
inline bool validPublicationPreviewResult(const BrowseRequest& q,const std::string& body) {
    if(!q.publicationPreview||body.size()>2048)return false;
    agent::osd_json::Cursor c(body);
    std::string source,generation,backend,previous,digest;
    std::int64_t revision=0,version=0,mapped=0,total=0;
    return c.consume('{')&&c.key("source")&&c.string(source,32)&&source==q.sourceId&&
        c.consume(',')&&c.key("generation")&&c.string(generation,32)&&generation==q.generation&&
        c.consume(',')&&c.key("revision")&&c.signedInteger(revision)&&revision==q.previewRevision&&
        c.consume(',')&&c.key("guideVersion")&&c.signedInteger(version)&&version==q.guideVersion&&
        c.consume(',')&&c.key("backend")&&c.string(backend,8)&&(backend=="extepg"||backend=="epgd")&&
        c.consume(',')&&c.key("previousBackend")&&c.string(previous,8)&&(previous=="none"||previous=="extepg"||previous=="epgd")&&
        c.consume(',')&&c.key("mapped")&&c.signedInteger(mapped)&&mapped>=0&&
        c.consume(',')&&c.key("total")&&c.signedInteger(total)&&total>0&&mapped<=total&&
        c.consume(',')&&c.key("digest")&&c.string(digest,64)&&
        (mapped==total?(digest.size()==64&&digest.find_first_not_of("0123456789abcdef")==digest.npos):digest.empty())&&
        c.consume('}')&&c.finished();
}
// Accept only the helper's exact bounded read-only result schema and scope.
// Never relay arbitrary child stdout (or stderr) to an administrator.
inline bool validGuidePreviewResult(const BrowseRequest& q,const std::string& body) {
    if(!q.guidePreview||q.nativeIds.empty()||body.size()>65536)return false;
    agent::osd_json::Cursor c(body);
    std::string source,generation,provider;
    std::int64_t revision=0,version=0;
    if(!c.consume('{')||!c.key("source")||!c.string(source,32)||source!=q.sourceId||
        !c.consume(',')||!c.key("generation")||!c.string(generation,32)||generation!=q.generation||
        !c.consume(',')||!c.key("revision")||!c.signedInteger(revision)||revision!=q.previewRevision||
        !c.consume(',')||!c.key("guideVersion")||!c.signedInteger(version)||version!=q.guideVersion||
        !c.consume(',')||!c.key("provider")||!c.string(provider,8)||provider!="https"||
        !c.consume(',')||!c.key("rows")||!c.consume('['))return false;
    std::set<std::string> remaining(q.nativeIds.begin(),q.nativeIds.end());
    const auto optionalKey=[&](std::string& out,bool catalog){
        // A current ID may name one exact feed, never more.
        return c.consumeNullIf()||(c.string(out,catalog?256:128)&&!out.empty()&&
            out.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-@")==out.npos&&
            (catalog||validXmltvGuideId(out)));
    };
    const auto state=[](const std::string& value,bool catalog){
        return value=="none"||value=="missing"||value=="ambiguous"||value=="incomplete"||
            value=="invalid-programme"||value=="unsupported-id"||
            (catalog?(value=="confirmed"||value=="suggested"):value=="valid");
    };
    if(c.consumeIf(']'))return false;
    do {
        std::string native,current,currentState,origin,catalog,catalogState;
        bool conflict=false;
        if(!c.consume('{')||!c.key("nativeId")||!c.string(native,11)||!remaining.erase(native)||
            !c.consume(',')||!c.key("currentId")||!optionalKey(current,false)||
            !c.consume(',')||!c.key("currentState")||!c.string(currentState,24)||!state(currentState,false)||
            !c.consume(',')||!c.key("currentOrigin")||
                !(c.consumeNullIf()||(c.string(origin,8)&&(origin=="manual"||origin=="playlist")))||
            !c.consume(',')||!c.key("catalogId")||!optionalKey(catalog,true)||
            !c.consume(',')||!c.key("catalogState")||!c.string(catalogState,24)||!state(catalogState,true)||
            !c.consume(',')||!c.key("conflict")||!c.boolean(conflict)||!c.consume('}')||
            (currentState=="valid")!=!current.empty()||
            ((catalogState=="confirmed"||catalogState=="suggested")&&catalog.empty()))return false;
    } while(c.consumeIf(','));
    return remaining.empty()&&c.consume(']')&&c.consume('}')&&c.finished();
}
inline bool parseBrowseRequest(const std::string& uri,BrowseRequest& out) {
    using namespace browse_detail;
    constexpr std::string_view base="/api/v1/addons/iptv/";
    const auto at=uri.find('?');
    if(uri.size()>16384||at==std::string::npos||uri.rfind(base,0)!=0||at<base.size())return false;
    BrowseRequest q;
    const auto endpoint=uri.substr(base.size(),at-base.size());
    if(endpoint=="sources")q.endpoint=BrowseEndpoint::Sources;
    else if(endpoint=="library")q.endpoint=BrowseEndpoint::Library;
    else if(endpoint=="groups")q.endpoint=BrowseEndpoint::Groups;
    else if(endpoint=="channels")q.endpoint=BrowseEndpoint::Channels;
    else if(endpoint=="catalog-logo")q.endpoint=BrowseEndpoint::Logo;
    else return false;
    std::map<std::string,std::string> args;
    for(auto pos=at+1;;) {
        const auto end=uri.find('&',pos);
        const auto part=uri.substr(pos,end==std::string::npos?end:end-pos);
        const auto eq=part.find('=');
        if(eq==std::string::npos||eq==0||!args.emplace(part.substr(0,eq),part.substr(eq+1)).second)return false;
        if(end==std::string::npos)break;
        pos=end+1;
    }
    auto take=[&](const char* name,std::string& value){
        const auto it=args.find(name);if(it==args.end())return false;
        value=std::move(it->second);args.erase(it);return true;
    };
    // Raw backend ID matches the exact canonical SecurityHttpGate scope.
    if(!take("backendId",q.backendId)||!token(q.backendId,128))return false;
    if(q.endpoint==BrowseEndpoint::Logo) {
        if(!take("name",q.logoName)||!logoName(q.logoName)||!args.empty())return false;
        out=std::move(q);return true;
    }
    if(q.endpoint==BrowseEndpoint::Library||(q.endpoint==BrowseEndpoint::Sources&&args.empty())) {
        if(!args.empty())return false;
        out=std::move(q);return true;
    }
    if(!take("sourceId",q.sourceId)||!opaque(q.sourceId)||!take("generation",q.generation)||!opaque(q.generation))return false;
    if(q.endpoint==BrowseEndpoint::Sources) {
        std::string value;
        if(take("guideDiscovery",value)) {
            if(value!="1"||!take("expectedRevision",value)||
                !decimal(value,std::numeric_limits<std::int64_t>::max(),q.previewRevision)||q.previewRevision<=0)return false;
            q.guideDiscovery=true;
        } else if(take("publicationPreview",value)) {
            if(value!="1"||!take("expectedRevision",value)||
                !decimal(value,std::numeric_limits<std::int64_t>::max(),q.previewRevision)||q.previewRevision<=0||
                !take("guideVersion",value)||!decimal(value,std::numeric_limits<std::int64_t>::max(),q.guideVersion)||
                !take("providerVersion",value)||!decode(value,q.providerVersion,128)||
                q.providerVersion.rfind("configured:",0)!=0||q.providerVersion.size()<=11||
                q.providerVersion.find_first_not_of("0123456789:-",11)!=q.providerVersion.npos)return false;
            q.publicationPreview=true;
        } else if(take("guidePreview",value)) {
            if(value!="1"||!take("expectedRevision",value)||
                !decimal(value,std::numeric_limits<std::int64_t>::max(),q.previewRevision)||q.previewRevision<=0||
                !take("guideVersion",value)||!decimal(value,std::numeric_limits<std::int64_t>::max(),q.guideVersion)||
                !take("providerVersion",value)||!decode(value,q.providerVersion,128)||
                q.providerVersion.rfind("configured:",0)!=0||q.providerVersion.size()<=11||
                q.providerVersion.find_first_not_of("0123456789:-",11)!=q.providerVersion.npos||
                !take("nativeIds",value))return false;
            std::string ids;
            if(!decode(value,ids,1199)||ids.empty())return false;
            std::set<std::string> unique;
            for(std::size_t offset=0;;offset+=12) {
                const auto id=ids.substr(offset,11);
                if(!validPreviewNativeId(id)||!unique.insert(id).second)return false;
                q.nativeIds.push_back(id);
                if(offset+11==ids.size())break;
                if(offset+11>=ids.size()||ids[offset+11]!=',')return false;
            }
            q.guidePreview=true;
        }
        if(!args.empty())return false;
        out=std::move(q);return true;
    }
    std::string value;
    if(take("limit",value)&&(!decimal(value,100,q.limit)||q.limit==0))return false;
    if(take("search",value)&&!decode(value,q.search,256))return false;
    if(take("vod",q.vodType)) {
        if(q.endpoint!=BrowseEndpoint::Channels||
            (q.vodType!="movie"&&q.vodType!="series"&&q.vodType!="seasons"&&q.vodType!="episode"))return false;
        if(q.vodType=="episode"||q.vodType=="seasons") {
            if(!take("seriesId",q.vodSeries)||!token(q.vodSeries,128)||q.vodSeries.rfind("vod_"+q.sourceId+"_s_",0)!=0)return false;
            if(q.vodType=="episode") {
                std::int64_t season=0;
                if(!take("season",value)||!decimal(value,9999,season))return false;
                q.vodSeason=static_cast<int>(season);
            }
            if(take("loadEpisodes",value)) {if(value!="1")return false;q.loadVodEpisodes=true;}
        }
        if(take("offset",value)&&!decimal(value,500000,q.after))return false;
        if(take("group",value)) {std::string group;if(!decode(value,group,4096))return false;q.group=std::move(group);}
        if(!args.empty())return false;
        out=std::move(q);return true;
    }
    if(take("entries",value)){
        std::string ids;
        if(q.endpoint!=BrowseEndpoint::Channels||!decode(value,ids,3299))return false;
        for(std::size_t offset=0;;offset+=33){
            const auto id=ids.substr(offset,32);
            if(!opaque(id))return false;
            q.entryIds.push_back("iptv_"+id);
            if(offset+32==ids.size())break;
            if(ids[offset+32]!=',')return false;
        }
    }
    if(take("group",value)) {
        if(q.endpoint!=BrowseEndpoint::Channels)return false;
        std::string group;if(!decode(value,group,4096))return false;q.group=std::move(group);
    }
    if(take("after",value)) {
        if(q.endpoint==BrowseEndpoint::Groups) {
            std::string group;if(!decode(value,group,4096))return false;q.afterGroup=std::move(group);
        } else if(!decimal(value,std::numeric_limits<std::int64_t>::max(),q.after))return false;
    }
    if(take("matches",value)) {
        if(q.endpoint!=BrowseEndpoint::Channels||value!="1")return false;
        q.matches=true;
    }
    if(take("nativeOnly",value)) {
        if(q.endpoint!=BrowseEndpoint::Channels||value!="1")return false;
        q.nativeOnly=true;
    }
    if(take("catalogBrowse",value)) {
        if(q.endpoint!=BrowseEndpoint::Channels||value!="1"||q.matches||q.nativeOnly)return false;
        q.catalogBrowse=true;
    }
    if(take("catalogQuery",value)) {
        if((!q.matches&&!q.catalogBrowse)||!decode(value,q.catalogQuery,128)||q.catalogQuery.empty())return false;
        q.catalogFilter.text=q.catalogQuery;
    }
    if(q.catalogBrowse) {
        const auto facet=[&](const char* name,std::string& field,std::size_t min,std::size_t max,
                             bool upper,bool slug=false) {
            std::string wire;
            if(!take(name,wire))return true;
            if(!decode(wire,field,max)||field.size()<min)return false;
            return std::all_of(field.begin(),field.end(),[=](char c){
                return (upper?c>='A'&&c<='Z':c>='a'&&c<='z')||
                    (slug&&(c=='-'||c=='_'||(c>='0'&&c<='9')));
            });
        };
        if(!facet("catalogCountry",q.catalogFilter.country,2,2,true)||
           !facet("catalogLanguage",q.catalogFilter.language,2,3,false)||
           !facet("catalogCategory",q.catalogFilter.category,1,32,false,true))return false;
        std::int64_t offset=0;
        if(take("catalogOffset",value)&&!decimal(value,500000,offset))return false;
        q.catalogFilter.offset=static_cast<std::size_t>(offset);
    }
    if(!args.empty())return false;
    out=std::move(q);return true;
}
// Only reached after exact-backend channel-view authorization and activation.
inline ApiResponse catalogLogoApi(bool enabled,const std::optional<std::string>& image) {
    if(!enabled||!image)return browse_detail::error(404,"iptv_logo_unavailable");
    return {200,"image/png",*image,{{"Cache-Control","private, no-store"},
        {"X-Content-Type-Options","nosniff"},{"Vary","Cookie, Authorization"}}};
}
// Caller supplies the authorized backend, actual installed/runtime state and
// persisted activation. This projection never resolves private stream locators.
inline ApiResponse browseApi(const BrowseRequest& q,bool enabled,IptvCatalogRepository* repository,
    const XtreamStatus* accounts=nullptr,
    const std::function<std::string(const std::string&,std::int64_t)>& guideStatus={},
    const CatalogSuggest& suggest={},const CatalogStatus& catalogStatus={},const CatalogBrowse& catalogBrowse={},
    const std::function<std::string(const SourceMetadata&)>& guideProviderVersion={}) {
    using namespace browse_detail;
    if(q.guideDiscovery)return error(503,"iptv_guide_discovery_unavailable");
    if(q.guidePreview||q.publicationPreview)return error(503,"iptv_guide_preview_unavailable");
    const bool inventory=q.endpoint==BrowseEndpoint::Sources;
    if(!enabled&&!inventory) {
        if(q.endpoint!=BrowseEndpoint::Library)return error(404,"iptv_disabled");
        return json(200,"{\"backendId\":"+quote(q.backendId)+",\"enabled\":false,\"sources\":[]}");
    }
    if(!repository)return error(503,"iptv_runtime_unavailable");
    if(q.endpoint==BrowseEndpoint::Logo)return error(404,"iptv_logo_unavailable");
    if(inventory&&!q.sourceId.empty()) {
        const auto source=repository->read(q.backendId,q.sourceId);
        if(!source||source->activeGeneration!=q.generation)return error(409,"iptv_catalog_changed");
        const auto view=repository->selection(*source);
        if(!view)return error(422,"iptv_selection_unavailable");
        std::string body="{\"sourceId\":"+quote(q.sourceId)+",\"generation\":"+quote(q.generation)+
            ",\"refreshHours\":"+std::to_string(view->schedule.hours)+",\"refreshDue\":"+std::to_string(view->schedule.due)+
            ",\"refreshVersion\":"+std::to_string(view->schedule.version)+
            ",\"guideStatus\":"+quote(enabled&&guideStatus?guideStatus(q.sourceId,source->revision):"")+
            ",\"guideProviderVersion\":"+quote(enabled&&guideProviderVersion?guideProviderVersion(*source):"")+
            ",\"guide\":"+quote(view->guide)+",\"guideVersion\":"+std::to_string(view->guideVersion)+
            ",\"version\":"+std::to_string(view->version)+",\"choices\":"+quote(view->choices)+",\"items\":[";
        bool first=true;
        for(const auto& item:view->facets) {
            if(!first)body+=',';
            first=false;
            body+="{\"tag\":"+quote(item.tag)+",\"group\":"+quote(item.group)+",\"correction\":"+
                quote(item.correction)+",\"count\":"+std::to_string(item.count)+"}";
        }
        return json(200,body+"]}");
    }
    if(inventory||q.endpoint==BrowseEndpoint::Library) {
        const auto sources=repository->list(q.backendId);
        if(!sources)return error(503,"iptv_sources_unavailable");
        std::string body="{\"backendId\":"+quote(q.backendId)+",\"enabled\":"+(enabled?"true":"false")+",\"sources\":[";
        bool first=true;
        for(const auto& source:*sources) {
            if(!first)body+=',';
            first=false;
            body+="{\"sourceId\":"+quote(source.sourceId)+",\"name\":"+quote(source.name)+",\"kind\":"+quote(source.kind)+
                ",\"generation\":"+quote(source.activeGeneration)+",\"catalogCurrent\":"+
                (!source.activeGeneration.empty()&&source.revision==source.activeRevision?"true":"false");
            if(enabled) {
                const auto vod=repository->vodState(source);
                body+=",\"vodGeneration\":"+quote(vod?vod->generation:std::string{})+
                    ",\"vodCurrent\":"+(vod&&!vod->generation.empty()&&vod->revision==source.revision?"true":"false");
            }
            if(inventory)body+=",\"revision\":"+std::to_string(source.revision);
            if(inventory && enabled && accounts && (source.kind=="xtream"||source.kind=="xtream-live"))
                body+=",\"account\":"+accounts->json(source);
            body+='}';
        }
        body+=']';
        if(inventory&&catalogStatus)body+=",\"catalog\":"+catalogStatus(q.backendId);
        return json(200,body+"}");
    }
    const auto source=repository->read(q.backendId,q.sourceId);
    if(!source)return error(404,"iptv_source_unavailable");
    if(!q.vodType.empty()) {
        const auto state=repository->vodState(*source);
        if(!state||state->generation!=q.generation)return error(409,"iptv_catalog_changed");
        std::string response="{\"sourceId\":"+quote(q.sourceId)+",\"generation\":"+quote(q.generation)+
            ",\"current\":"+(state->revision==source->revision?"true":"false")+",\"items\":[";
        bool first=true;
        if(q.vodType=="seasons") {
            const auto seasons=repository->vodSeasons(*source,*state,q.vodSeries);
            if(!seasons)return error(409,"iptv_catalog_read_failed");
            for(const auto season:*seasons){if(!first)response+=',';first=false;response+=std::to_string(season);}
            return json(200,response+"]}");
        }
        const VodQuery query{q.search,q.group.value_or(""),static_cast<std::size_t>(std::max<std::int64_t>(0,q.after)),static_cast<std::size_t>(q.limit)};
        const auto append=[&](const VodItem& item,const std::string& extra) {
            if(!first)response+=',';
            first=false;
            response+="{\"id\":"+quote(item.id)+",\"title\":"+quote(item.title)+",\"category\":"+quote(item.category)+
                ",\"year\":"+std::to_string(item.year)+",\"rating\":"+std::to_string(item.rating)+
                ",\"language\":"+quote(item.language)+",\"quality\":"+quote(item.quality)+",\"plot\":"+quote(item.plot)+
                ",\"container\":"+quote(item.container)+extra+'}';
        };
        std::string tail;
        const auto paging=[&](const auto& page){tail="],\"total\":"+std::to_string(page.total)+",\"nextOffset\":"+(page.nextOffset?std::to_string(*page.nextOffset):"null")+'}';};
        if(q.vodType=="episode") {
            const auto page=repository->vodEpisodes(*source,*state,q.vodSeries,q.vodSeason,query);
            if(!page)return error(409,"iptv_catalog_read_failed");
            for(const auto& item:page->items)append(item,",\"seriesId\":"+quote(item.seriesId)+",\"season\":"+std::to_string(item.season)+",\"episode\":"+std::to_string(item.episode));
            paging(*page);
        } else {
            const auto page=repository->vodPage(*source,*state,q.vodType,query);
            if(!page)return error(409,"iptv_catalog_read_failed");
            for(const auto& item:page->items)append(item,{});
            paging(*page);
        }
        return json(200,response+tail);
    }
    if(source->activeGeneration!=q.generation)return error(409,"iptv_catalog_changed");
    if(q.catalogBrowse) {
        const auto view=catalogBrowse?catalogBrowse(q.backendId,q.catalogFilter):CatalogBrowseView{};
        return json(200,"{\"sourceId\":"+quote(q.sourceId)+",\"generation\":"+quote(q.generation)+
            ",\"items\":[],\"nextAfter\":null,\"catalogState\":"+quote(view.state)+
            ",\"catalogResults\":"+view.results+",\"catalogFacets\":"+view.facets+
            ",\"catalogNextOffset\":"+(view.nextOffset?std::to_string(*view.nextOffset):"null")+"}");
    }
    std::string body="{\"sourceId\":"+quote(q.sourceId)+",\"generation\":"+quote(q.generation)+",\"items\":[";
    bool first=true;
    std::string next="null", totals;
    if(q.endpoint==BrowseEndpoint::Groups) {
        const auto rows=repository->groups(*source,q.afterGroup,q.limit,q.search,true);
        if(!rows)return error(409,"iptv_catalog_read_failed");
        for(const auto& row:*rows) {
            // Group is also the exact filter/cursor, not merely display text.
            if(row.name.size()>4096||row.name.find('\0')!=row.name.npos||!agent::osd_json::validUtf8(row.name))
                return error(422,"iptv_group_unsupported");
            if(!first)body+=',';
            first=false;
            body+="{\"name\":"+quote(row.name)+",\"count\":"+std::to_string(row.count)+'}';
        }
        if(rows->size()==static_cast<std::size_t>(q.limit))next=quote(rows->back().name);
    } else {
        std::int64_t total=0;
        const auto rows=repository->page(*source,q.group,q.after,q.limit,q.search,true,
            q.entryIds,q.after<0?&total:nullptr,q.nativeOnly);
        if(q.after<0)totals=",\"total\":"+std::to_string(total);
        if(!rows)return error(409,"iptv_catalog_read_failed");
        CatalogView view;
        if(suggest)view=suggest(*source,*rows,q.catalogQuery,q.matches);
        if(q.matches) {
            totals+=",\"catalogState\":"+quote(view.state);
            if(!q.catalogQuery.empty())totals+=",\"catalogResults\":"+view.results;
        }
        std::size_t index=0;
        for(const auto& row:*rows) {
            if(!first)body+=',';
            first=false;
            body+="{\"entryId\":"+quote(row.entryId)+",\"name\":"+quote(row.name)+",\"group\":"+quote(row.group)+
                ",\"kind\":"+quote(row.kind)+",\"position\":"+std::to_string(row.position);
            if(row.verifiedTid)body+=",\"nativeChannelId\":"+quote("I-1-"+std::to_string(row.verifiedTid)+"-1");
            if(q.matches&&index<view.rows.size()&&!view.rows[index].empty())body+=",\"catalog\":"+view.rows[index];
            if(index<view.logos.size()&&logoName(view.logos[index]))
                body+=",\"logoUrl\":"+quote("/api/v1/addons/iptv/catalog-logo?backendId="+q.backendId+"&name="+view.logos[index]);
            ++index;
            body+='}';
        }
        if((q.after>=0||total>q.limit)&&rows->size()==static_cast<std::size_t>(q.limit))next=std::to_string(rows->back().position);
    }
    return json(200,body+"],\"nextAfter\":"+next+totals+'}');
}
}
