// SPDX-License-Identifier: GPL-3.0-or-later
#include "XtreamProvider.h"
#include "M3uHttpTransfer.h"
#include "OsdJsonCursor.h"
#include <charconv>
#include <algorithm>
#include <memory>
#include <set>

namespace vdrsuite::iptv {
namespace {
using Cursor = agent::osd_json::Cursor;
using State = XtreamAccount::State;

template<class Read>
bool object(Cursor& c, Read read) {
    if (!c.consume('{')) return false;
    if (c.consumeIf('}')) return true;
    std::set<std::string> seen;
    do {
        std::string key;
        if (seen.size() >= 256 || !c.string(key,256) || !seen.insert(key).second ||
            !c.consume(':') || !read(key)) return false;
    } while (c.consumeIf(','));
    return c.consume('}');
}

template<class Read>
bool array(Cursor& c, Read read) {
    if (!c.consume('[')) return false;
    if (c.consumeIf(']')) return true;
    do {
        if (!read()) return false;
    } while (c.consumeIf(','));
    return c.consume(']');
}

bool skip(Cursor& c, unsigned depth=0) {
    if (depth >= 12) return false;
    auto probe = c;
    if (probe.consumeIf('{'))
        return object(c,[&](const auto&){ return skip(c,depth+1); });
    if (probe.consumeIf('['))
        return array(c,[&]{ return skip(c,depth+1); });
    if (c.consumeNullIf()) return true;
    std::string s;
    bool b;
    double n;
    if (probe.consumeIf('"')) return c.string(s,65536);
    if (probe.consumeIf('t') || probe.consumeIf('f')) return c.boolean(b);
    return c.number(n);
}

bool integer(Cursor& c, std::optional<std::uint64_t>& out) {
    if (c.consumeNullIf()) return true;
    std::uint64_t value = 0;
    auto probe = c;
    if (probe.consumeIf('"')) {
        std::string s;
        if (!c.string(s,20)) return false;
        if (s.empty()) return true;
        const auto end = s.data()+s.size();
        const auto result = std::from_chars(s.data(),end,value);
        if (result.ec != std::errc{} || result.ptr != end) return false;
    } else if (!c.unsignedInteger(value)) return false;
    out = value;
    return true;
}

std::optional<XtreamAccount> account(const std::string& body) {
    Cursor c(body);
    XtreamAccount result;
    std::optional<std::uint64_t> auth;
    const bool valid = object(c,[&](const auto& key) {
        if (key != "user_info") return skip(c);
        return object(c,[&](const auto& field) {
            if (field == "auth") return integer(c,auth);
            if (field == "exp_date") return integer(c,result.expiresAt);
            if (field == "active_cons") return integer(c,result.activeConnections);
            if (field == "max_connections") return integer(c,result.maxConnections);
            if (field == "status") {
                std::string s;
                if (!c.string(s,64)) return false;
                if (s=="Active") result.state=State::Active;
                if (s=="Expired") result.state=State::Expired;
                if (s=="Banned") result.state=State::Banned;
                if (s=="Disabled") result.state=State::Disabled;
                return true;
            }
            if (field == "allowed_output_formats") return array(c,[&] {
                std::string s;
                if (!c.string(s,32)) return false;
                if (s=="ts") result.ts=true;
                if (s=="m3u8") result.hls=true;
                return true;
            });
            return skip(c);
        });
    });
    if (!valid || !c.finished() || !auth || *auth>1) return {};
    if (!*auth) {
        result = {};
        result.state = State::Denied;
    }
    return result;
}

std::optional<std::vector<XtreamCategory>> categories(const std::string& body) {
    Cursor c(body);
    std::vector<XtreamCategory> rows;
    std::set<std::uint64_t> seen;
    const bool valid = array(c,[&] {
        std::optional<std::uint64_t> id;
        std::string name;
        if (rows.size()>=4096 || !object(c,[&](const auto& field) {
            if (field=="category_id") return integer(c,id);
            if (field=="category_name") return c.string(name,512);
            return skip(c);
        }) || !id || name.empty() || !seen.insert(*id).second) return false;
        rows.push_back({*id,std::move(name)});
        return true;
    });
    if (!valid || !c.finished()) return {};
    return rows;
}

struct Buffer {
    std::string body;
    size_t limit;
};
size_t append(char* bytes, size_t size, size_t count, void* data) noexcept {
    auto& buffer=*static_cast<Buffer*>(data);
    if (!size || count>(buffer.limit-buffer.body.size())/size) return 0;
    try { buffer.body.append(bytes,size*count); } catch (...) { return 0; }
    return size*count;
}
using Cancel = std::function<bool()>;
int progress(void* opaque, curl_off_t, curl_off_t, curl_off_t, curl_off_t) noexcept {
    const auto& stop=*static_cast<const Cancel*>(opaque);
    try { return stop && stop(); } catch (...) { return 1; }
}
std::string get(const std::string& url, size_t limit, const Cancel& stop) {
    std::unique_ptr<CURL,decltype(&curl_easy_cleanup)> handle(curl_easy_init(),curl_easy_cleanup);
    auto h=handle.get();
    Buffer buffer{{},limit};
    long status=0;
    if (!h || !http_detail::configure(h,url) ||
        curl_easy_setopt(h,CURLOPT_FOLLOWLOCATION,0L) ||
        curl_easy_setopt(h,CURLOPT_NOPROGRESS,0L) ||
        curl_easy_setopt(h,CURLOPT_XFERINFOFUNCTION,progress) ||
        curl_easy_setopt(h,CURLOPT_XFERINFODATA,&stop) ||
        curl_easy_setopt(h,CURLOPT_TIMEOUT_MS,12000L) ||
        curl_easy_setopt(h,CURLOPT_WRITEFUNCTION,append) ||
        curl_easy_setopt(h,CURLOPT_WRITEDATA,&buffer) || curl_easy_perform(h) ||
        curl_easy_getinfo(h,CURLINFO_RESPONSE_CODE,&status) || status!=200) return {};
    return std::move(buffer.body);
}
// Panels mix strings, numbers and null. Containers are skipped as absent.
bool scalar(Cursor& c, std::string& out) {
    out.clear();
    if (c.consumeNullIf()) return true;
    auto probe = c;
    if (probe.consumeIf('"')) return c.string(out,65536) && out.find('\0')==out.npos;
    if (probe.consumeIf('{') || probe.consumeIf('[')) return skip(c);
    if (probe.consumeIf('t') || probe.consumeIf('f')) return skip(c);
    double n=0;
    if (!c.number(n)) return false;
    if (n>=0 && n<=9007199254740991.0 && n==static_cast<double>(static_cast<std::uint64_t>(n)))
        out=std::to_string(static_cast<std::uint64_t>(n));
    else out=std::to_string(n);
    return true;
}
std::uint64_t number(const std::string& s) {
    std::uint64_t value=0;
    const auto result=std::from_chars(s.data(),s.data()+s.size(),value);
    return result.ec==std::errc{} && result.ptr==s.data()+s.size() ? value : 0;
}
std::string bounded(std::string s, std::size_t max) {
    if (s.size()<=max) return s;
    while (max && (static_cast<unsigned char>(s[max])&0xc0)==0x80) --max;
    s.resize(max);
    return s;
}
// Shared metadata keys of VOD lists and episode "info" objects.
bool metadata(Cursor& c, const std::string& key, VodItem& item) {
    std::string value;
    if (key=="plot") {
        if (!scalar(c,value)) return false;
        item.plot=bounded(std::move(value),4096);
    } else if (key=="rating") {
        if (!scalar(c,value)) return false;
        double rating=-1;
        const auto r=std::from_chars(value.data(),value.data()+value.size(),rating);
        if (r.ec==std::errc{} && rating>0 && rating<=10) item.rating=static_cast<int>(rating*10+0.5);
    } else if (key=="releaseDate" || key=="release_date" || key=="releasedate" || key=="year") {
        if (!scalar(c,value)) return false;
        if (const int year=vod_detail::yearOf(value)) item.year=year;
    } else if (key=="container_extension") {
        if (!scalar(c,value)) return false;
        if (value.size()<=8 && std::all_of(value.begin(),value.end(),[](unsigned char ch){return std::isalnum(ch);}))
            item.container=vod_detail::lower(value);
    } else return skip(c);
    return true;
}
// One VOD list: rows with a unique provider ID. Duplicates reject the reply.
bool vodList(const std::string& body, const char* idKey, const std::string& prefix,
    const std::map<std::uint64_t,std::string>& groups, std::size_t max,
    std::vector<VodItem>& out, std::size_t& skipped, const M3uCancellationCheck& stop) {
    Cursor c(body);
    std::set<std::uint64_t> ids;
    return array(c,[&] {
        if ((stop && stop()) || out.size()+skipped>=max) return false;
        VodItem item;
        std::string id,category,name;
        if (!object(c,[&](const auto& key) {
            if (key==idKey) return scalar(c,id);
            if (key=="category_id") return scalar(c,category);
            if (key=="name") return scalar(c,name);
            return metadata(c,key,item);
        })) return false;
        item.providerId=number(id);
        const auto title=normalizeVodTitle(bounded(name,4096));
        if (!item.providerId || title.title.empty()) { ++skipped; return true; }
        if (!ids.insert(item.providerId).second) return false;
        item.id=prefix+std::to_string(item.providerId);
        item.title=title.title;
        item.language=title.language;
        item.quality=title.quality;
        if (title.year) item.year=title.year;
        const auto group=groups.find(number(category));
        if (group!=groups.end()) item.category=group->second;
        out.push_back(std::move(item));
        return true;
    }) && c.finished();
}
bool vodSourceId(const std::string& id) {
    return id.size()==32 && id.find_first_not_of("0123456789abcdef")==id.npos;
}
}

static std::string accountEndpoint(const std::string& url) {
    const std::string path="/get.php", suffix="&type=m3u_plus&output=";
    const auto authority=url.rfind("https://",0)==0 ? 8u : 7u;
    const auto query=url.find('?'), end=url.find(suffix);
    if (url.size()>65536 || url.find_first_of("\r\n#@ \\\t")!=std::string::npos ||
        url.find('\0')!=std::string::npos ||
        (url.rfind("https://",0)!=0 && url.rfind("http://",0)!=0) ||
        query==std::string::npos || query<=authority+path.size() || url[authority]=='/' || url.compare(query-path.size(),path.size(),path) ||
        end==std::string::npos || end<=query || url.find('?',query+1)!=std::string::npos) return {};
    const auto params=url.substr(query,end-query);
    const auto pass=params.find('&');
    const auto output=url.substr(end+suffix.size());
    if (params.rfind("?username=",0)!=0 || pass==std::string::npos || pass<=10 ||
        params.compare(pass,10,"&password=") || params.size()<=pass+10 ||
        params.find('&',pass+1)!=std::string::npos || (output!="ts" && output!="m3u8")) return {};
    return url.substr(0,query-path.size())+"/player_api.php"+params;
}

// Native live rows go directly into the catalog. Never interpret provider names
// as playlist directives or follow a provider-supplied direct_source URL.
std::optional<M3uCatalog> fetchXtreamLive(const std::string& url,const XtreamAccount& info,
    const M3uLimits& limits,const M3uCancellationCheck& stop) {
    const auto endpoint=accountEndpoint(url);
    if(endpoint.empty() || info.state!=State::Active || !info.liveCategories ||
        (stop&&stop()) || !http_detail::initializeCurl())return {};
    const auto user=endpoint.find("?username=")+10;
    const auto pass=endpoint.find("&password=",user);
    const auto username=endpoint.substr(user,pass-user),password=endpoint.substr(pass+10);
    auto safe=[](const std::string& segment) {
        return segment!="." && segment!=".." &&
            segment.find_first_of("/\\?#&;")==std::string::npos;
    };
    if(!safe(username)||!safe(password))return {};
    const auto prefix=url.substr(0,url.find("/get.php?"))+"/live/"+username+"/"+password+"/";
    const auto extension=url.substr(url.rfind('=')+1);
    std::map<std::uint64_t,std::string> groups;
    for(const auto& item:*info.liveCategories)groups.emplace(item.id,item.name);
    const auto maxBytes=std::min<std::size_t>(limits.maxBytes,64*1024*1024);
    const auto body=get(endpoint+"&action=get_live_streams",maxBytes,stop);
    Cursor c(body);
    M3uCatalog result;
    result.header=true;
    std::set<std::uint64_t> ids;
    size_t remaining=maxBytes;
    const bool valid=array(c,[&] {
        if((stop&&stop())||result.entries.size()>=limits.maxEntries)return false;
        std::optional<std::uint64_t> id,category;
        M3uEntry entry;
        std::string type;
        if(!object(c,[&](const auto& key) {
            if(key=="stream_id")return integer(c,id);
            if(key=="category_id")return integer(c,category);
            if(key=="name")return c.string(entry.name,4096);
            if(key=="stream_type")return c.string(type,32);
            if(key=="tvg-language"||key=="tvg-country"||key=="language"||key=="country") {
                if(c.consumeNullIf())return true;
                std::string value;
                if(!c.string(value,256))return false;
                entry.attributes[key=="language"?"tvg-language":key=="country"?"tvg-country":key]=value;
                return true;
            }
            return skip(c);
        }))return false;
        if(!type.empty()&&type!="live")return true;
        if(!id||!*id||!ids.insert(*id).second||entry.name.empty()||entry.name.find('\0')!=entry.name.npos)return false;
        if(category&&groups.count(*category))entry.group=groups.at(*category);
        if(entry.group.find('\0')!=entry.group.npos)return false;
        const auto number=std::to_string(*id);
        entry.url=prefix+number+"."+extension;
        entry.attributes["media"]="false";
        entry.attributes["tvg-id"]="xtream-live-"+number;
        const auto bytes=entry.name.size()+entry.group.size()+entry.url.size()+number.size()+16;
        if(bytes>remaining||bytes>limits.maxLineBytes)return false;
        remaining-=bytes;
        result.entries.push_back(std::move(entry));
        return true;
    });
    if(!valid||!c.finished()||result.entries.empty()||(stop&&stop()))return {};
    return result;
}

std::optional<VodCatalog> fetchXtreamVod(const std::string& url,const std::string& sourceId,
    const XtreamAccount& info,const M3uLimits& limits,const M3uCancellationCheck& stop) {
    const auto endpoint=accountEndpoint(url);
    if(endpoint.empty() || !vodSourceId(sourceId) || info.state!=State::Active ||
        (stop&&stop()) || !http_detail::initializeCurl())return {};
    const auto maxBytes=std::min<std::size_t>(limits.maxBytes,64*1024*1024);
    VodCatalog result;
    const auto read=[&](const char* categoryAction,const char* listAction,const char* idKey,
                        const char* kind,std::vector<VodItem>& out) {
        const auto names=categories(get(endpoint+"&action="+categoryAction,2*1024*1024,stop));
        if(!names)return false;
        std::map<std::uint64_t,std::string> groups;
        for(const auto& item:*names)groups.emplace(item.id,item.name);
        return vodList(get(endpoint+"&action="+listAction,maxBytes,stop),idKey,
            "vod_"+sourceId+"_"+kind+"_p",groups,limits.maxEntries,out,result.skipped,stop);
    };
    // All or nothing: a partial reply never replaces an earlier catalog.
    if(!read("get_vod_categories","get_vod_streams","stream_id","m",result.movies) ||
       !read("get_series_categories","get_series","series_id","s",result.series) ||
       (stop&&stop()))return {};
    return result;
}

std::optional<std::vector<VodEpisode>> fetchXtreamEpisodes(const std::string& url,
    const std::string& sourceId,const XtreamAccount& info,std::uint64_t seriesId,
    const M3uCancellationCheck& stop) {
    const auto endpoint=accountEndpoint(url);
    if(endpoint.empty() || !vodSourceId(sourceId) || !seriesId || info.state!=State::Active ||
        (stop&&stop()) || !http_detail::initializeCurl())return {};
    const auto body=get(endpoint+"&action=get_series_info&series_id="+std::to_string(seriesId),
        8*1024*1024,stop);
    const auto prefix="vod_"+sourceId+"_";
    std::vector<VodEpisode> rows;
    std::set<std::uint64_t> ids;
    bool found=false;
    Cursor c(body);
    // Season number comes from the map key or the row; rows without are dropped.
    const auto season=[&](const std::string& key) {
        return array(c,[&] {
            if((stop&&stop())||rows.size()>=10000)return false;
            VodEpisode e;
            std::string id,num,own,title;
            if(!object(c,[&](const auto& field) {
                if(field=="id")return scalar(c,id);
                if(field=="episode_num")return scalar(c,num);
                if(field=="season")return scalar(c,own);
                if(field=="title")return scalar(c,title);
                if(field=="info") {
                    auto probe=c;
                    if(probe.consumeIf('{'))
                        return object(c,[&](const auto& k){return metadata(c,k,e);});
                    return skip(c);
                }
                return metadata(c,field,e);
            }))return false;
            const auto s=key.empty()?own:key;
            e.providerId=number(id);
            if(!e.providerId||s.empty()||s.size()>4||s.find_first_not_of("0123456789")!=s.npos||
                !number(num)||number(num)>100000)return true;
            if(!ids.insert(e.providerId).second)return false;
            e.id=prefix+"e_p"+std::to_string(e.providerId);
            e.seriesId=prefix+"s_p"+std::to_string(seriesId);
            e.season=static_cast<int>(number(s));
            e.episode=static_cast<int>(number(num));
            e.title=vod_detail::squeeze(bounded(title,4096));
            rows.push_back(std::move(e));
            return true;
        });
    };
    const bool valid=object(c,[&](const auto& key) {
        if(key!="episodes")return skip(c);
        found=true;
        auto probe=c;
        if(probe.consumeIf('{'))return object(c,[&](const auto& number){return season(number);});
        return array(c,[&]{
            auto nested=c;
            return nested.consumeIf('[')?season({}):false;
        });
    });
    if(!valid||!found||!c.finished()||(stop&&stop()))return {};
    return rows;
}

std::optional<std::string> xtreamVodLocator(const std::string& url,
    const std::string& type,const VodItem& item) {
    const auto endpoint=accountEndpoint(url);
    if(endpoint.empty()||!item.providerId||(type!="movie"&&type!="episode"))return {};
    // Never infer an extension from the live export format or accept a
    // provider-supplied path. Unknown containers are intentionally unavailable.
    static const std::set<std::string> containers{"mp4","mkv","ts","webm","m4v","mov","avi","mpg","mpeg","flv","wmv"};
    if(!containers.count(item.container))return {};
    const auto user=endpoint.find("?username=")+10;
    const auto pass=endpoint.find("&password=",user);
    const auto username=endpoint.substr(user,pass-user),password=endpoint.substr(pass+10);
    // Query credentials become path segments. Preserve valid encoded
    // credentials (e.g. %2B or %26), but never permit a path separator,
    // a dot segment or a double escape to change the requested resource.
    const auto safe=[](const std::string& segment) {
        const auto hex=[](unsigned char c)->int {
            if(c>='0'&&c<='9')return c-'0';
            if(c>='A'&&c<='F')return c-'A'+10;
            if(c>='a'&&c<='f')return c-'a'+10;
            return -1;
        };
        std::string decoded;
        for(std::size_t i=0;i<segment.size();++i) {
            unsigned char c=segment[i];
            if(c=='%') {
                if(i+2>=segment.size())return false;
                const int hi=hex(segment[i+1]),lo=hex(segment[i+2]);
                if(hi<0||lo<0)return false;
                c=static_cast<unsigned char>(hi*16+lo);i+=2;
            } else if(std::string("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~").find(c)==std::string::npos) {
                return false;
            }
            if(c<32||c==127||c=='/'||c=='\\'||c=='%'||c=='?'||c=='#')return false;
            decoded+=static_cast<char>(c);
        }
        return !decoded.empty()&&decoded!="."&&decoded!="..";
    };
    if(!safe(username)||!safe(password))return {};
    const auto base=url.substr(0,url.find('?')-std::string("/get.php").size());
    return base+(type=="movie"?"/movie/":"/series/")+username+"/"+password+"/"+
        std::to_string(item.providerId)+"."+item.container;
}
bool validXtreamExport(const std::string& url) { return !accountEndpoint(url).empty(); }

std::optional<XtreamAccount> inspectXtream(const std::string& url,const Cancel& stop) {
    const auto endpoint=accountEndpoint(url);
    if (endpoint.empty() || (stop && stop()) || !http_detail::initializeCurl()) return {};
    auto result=account(get(endpoint,65536,stop));
    if (result && result->state==State::Active && !(stop && stop()))
        result->liveCategories=categories(get(endpoint+"&action=get_live_categories",2*1024*1024,stop));
    return result;
}
}
