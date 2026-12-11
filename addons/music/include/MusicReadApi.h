// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "MusicRuntime.h"
#include "MusicNativeMatch.h"
#include "DashboardController.h"
#include <functional>
#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <vector>
#include <utility>

namespace vdrsuite::musicaddon {
enum class ReadEndpoint { Capabilities,Playback,Catalog,Artwork,History };
struct ReadRequest {
    ReadEndpoint endpoint=ReadEndpoint::Capabilities;
    std::string backendId;
    native::Query query;
    std::int64_t artworkTrackId=0;
    std::int64_t nativeMatchTrackId=0; // optional exact source read for a selected history item
};
inline bool validBackendId(const std::string &id)
{
    if(id.empty() || id.size()>128 || id=="." || id=="..") return false;
    for(unsigned char c:id)
        if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||
             (c>='0'&&c<='9')||c=='_'||c=='-'||c=='.')) return false;
    return true;
}
inline bool decodeQueryText(const std::string &wire,std::string &out)
{
    auto hex=[](char c) {
        if(c>='0'&&c<='9') return c-'0';
        if(c>='a'&&c<='f') return c-'a'+10;
        if(c>='A'&&c<='F') return c-'A'+10;
        return -1;
    };
    out.clear();
    for(std::size_t i=0;i<wire.size();++i) {
        char c=wire[i];
        if(c=='%') {
            if(i+2>=wire.size()) return false;
            const int a=hex(wire[i+1]),b=hex(wire[i+2]);
            if(a<0||b<0) return false;
            c=static_cast<char>(a*16+b); i+=2;
        } else if(c=='+') c=' ';
        if(c=='\0') return false;
        out+=c;
        if(out.size()>native::TextMax) return false;
    }
    return agent::osd_json::validUtf8(out);
}
inline bool decimal(const std::string &s,std::uint64_t max,std::uint64_t &out)
{
    if(s.empty() || (s.size()>1&&s.front()=='0')) return false;
    std::uint64_t n=0;
    for(char c:s) {
        if(c<'0'||c>'9') return false;
        const auto digit=static_cast<unsigned>(c-'0');
        if(digit>max || n>(max-digit)/10) return false;
        n=n*10+digit;
    }
    out=n; return true;
}
// Backend-scoped exact native album identity. Only the provider's source
// alias and lossless display metadata enter the public token; never a path,
// a cover track ID or an in-memory album lookup table.
inline std::string albumHex(const std::string &value)
{
    constexpr char hex[]="0123456789abcdef";
    std::string out; out.reserve(value.size()*2);
    for(unsigned char c:value) { out+=hex[c>>4]; out+=hex[c&15]; }
    return out;
}
inline bool decodeAlbumHex(const std::string &value,std::string &out)
{
    if(value.size()>native::TextMax*2 || value.size()%2) return false;
    auto digit=[](char c) {
        if(c>='0'&&c<='9') return c-'0';
        if(c>='a'&&c<='f') return c-'a'+10;
        return -1;
    };
    out.clear();
    for(std::size_t i=0;i<value.size();i+=2) {
        const int hi=digit(value[i]),lo=digit(value[i+1]);
        if(hi<0||lo<0||(!hi&&!lo)) return false;
        out+=static_cast<char>((hi<<4)|lo);
    }
    return true;
}
inline std::string albumIdentity(const native::Row &row)
{
    if(!(row.flags&native::AlbumSourceAlias)||!native::validAlbumSourceAlias(row.source)||
       row.title.empty()||!native::validText(row.title,native::TextMax)||
       !native::validText(row.albumArtist,native::TextMax)) return {};
    return "a1."+row.source+"."+albumHex(row.title)+"."+albumHex(row.albumArtist);
}
inline bool decodeAlbumIdentity(const std::string &id,native::Query &q)
{
    if(id.rfind("a1.",0)!=0||id.size()<38||id.size()>37+4*native::TextMax||
       id[35]!='.') return false;
    const auto end=id.find('.',36);
    if(end==std::string::npos) return false;
    auto source=id.substr(3,32);
    std::string album,artist;
    if(!native::validAlbumSourceAlias(source)||
       !decodeAlbumHex(id.substr(36,end-36),album)||album.empty()||
       !decodeAlbumHex(id.substr(end+1),artist)) return false;
    q.source=std::move(source); q.album=std::move(album); q.albumArtist=std::move(artist);
    q.flags|=1U|native::AlbumSourceAlias;
    return true;
}
inline bool parseReadRequest(const std::string &uri,ReadRequest &out)
{
    if(uri.size()>16384) return false;
    const std::string base="/api/v1/addons/music/";
    const auto at=uri.find('?');
    if(at==std::string::npos || uri.rfind(base,0)!=0 || at<base.size()) return false;
    const auto name=uri.substr(base.size(),at-base.size());
    ReadRequest r;
    if(name=="capabilities") r.endpoint=ReadEndpoint::Capabilities;
    else if(name=="playback") r.endpoint=ReadEndpoint::Playback;
    else if(name=="artwork") r.endpoint=ReadEndpoint::Artwork;
    else if(name=="history") r.endpoint=ReadEndpoint::History;
    else {
        r.endpoint=ReadEndpoint::Catalog;
        if(name=="tracks") r.query.kind=native::Tracks;
        else if(name=="artists") r.query.kind=native::Artists;
        else if(name=="albums") r.query.kind=native::Albums;
        else if(name=="genres") r.query.kind=native::Genres;
        else if(name=="playlists") r.query.kind=native::Playlists;
        else if(name=="queue") r.query.kind=native::Queue;
        else if(name=="lyrics") r.query.kind=native::Lyrics;
        else return false;
    }
    std::map<std::string,std::string> args;
    for(std::size_t pos=at+1;;) {
        const auto end=uri.find('&',pos);
        const auto part=uri.substr(pos,end==std::string::npos?end:end-pos);
        const auto eq=part.find('=');
        if(eq==std::string::npos || eq==0 ||
           !args.emplace(part.substr(0,eq),part.substr(eq+1)).second) return false;
        if(end==std::string::npos) break;
        pos=end+1;
    }
    auto take=[&](const char *k,std::string &v) {
        auto it=args.find(k);
        if(it==args.end()) return false;
        v=std::move(it->second); args.erase(it); return true;
    };
    if(!take("backendId",r.backendId)||!validBackendId(r.backendId)) return false;
    if(r.endpoint==ReadEndpoint::Artwork) {
        std::string id;
        std::uint64_t n=0;
        if(!take("trackId",id)||!decimal(id,std::numeric_limits<std::int64_t>::max(),n)||
           !n||!args.empty()) return false;
        r.artworkTrackId=static_cast<std::int64_t>(n);
        out=std::move(r); return true;
    }
    if(r.endpoint==ReadEndpoint::History) {
        std::string limit;std::uint64_t n=0;
        if(take("limit",limit)) {
            if(!decimal(limit,native::MaxRows,n)||!n) return false;
            r.query.limit=static_cast<std::uint32_t>(n);
        }
        std::string match;
        if(take("nativeMatchTrackId",match)){
            if(!decimal(match,std::numeric_limits<std::int64_t>::max(),n)||!n)return false;
            r.nativeMatchTrackId=static_cast<std::int64_t>(n);
        }
        if(!args.empty()) return false;
        out=std::move(r);return true;
    }
    if(r.endpoint!=ReadEndpoint::Catalog) {
        if(!args.empty()) return false;
        out=std::move(r); return true;
    }
    std::string v;
    std::uint64_t n=0;
    if(take("limit",v)) {
        if(!decimal(v,native::MaxRows,n)||!n) return false;
        r.query.limit=static_cast<std::uint32_t>(n);
    }
    if(take("offset",v)) {
        if(!decimal(v,static_cast<std::uint64_t>(std::numeric_limits<int>::max()-128),n)) return false;
        r.query.offset=static_cast<std::uint32_t>(n);
    }
    if(take("trackId",v)) {
        if(r.query.kind!=native::Lyrics||!decimal(v,std::numeric_limits<std::int64_t>::max(),n)||!n) return false;
        r.query.lyricsTrackId=static_cast<std::int64_t>(n);
    }
    if(take("albumId",v)) {
        if(r.query.kind!=native::Tracks||!decodeAlbumIdentity(v,r.query)) return false;
    }
    if(take("artist",v)) {
        if(!decodeQueryText(v,r.query.artist)||r.query.artist.empty()) return false;
    }
    if(take("genre",v)) {
        if(!decodeQueryText(v,r.query.genre)||r.query.genre.empty()) return false;
    }
    if(take("search",v)) {
        if(!decodeQueryText(v,r.query.search)||r.query.search.empty()) return false;
    }
    if(take("playlistId",v)) {
        if(!decimal(v,std::numeric_limits<std::int64_t>::max(),n)||!n) return false;
        r.query.playlistId=static_cast<std::int64_t>(n);
    }
    if(take("sample",v)) {
        if(r.query.kind!=native::Albums||v!="1") return false;
        r.query.flags|=native::RandomAlbums;
    }
    if(take("favorites",v)) {
        if(r.query.kind!=native::Tracks||v!="1") return false;
        r.query.flags|=2U;
    }
    // Never accept source paths or unqualified album titles as identity.
    if(!args.empty()||!native::validQuery(r.query)) return false;
    out=std::move(r); return true;
}
namespace read_detail {
inline std::string quote(const std::string &s)
{
    std::string out="\"";
    constexpr char hex[]="0123456789abcdef";
    for(unsigned char c:s) {
        if(c=='"' || c=='\\') { out+='\\'; out+=static_cast<char>(c); }
        else if(c<32) { out+="\\u00"; out+=hex[c>>4]; out+=hex[c&15]; }
        else out+=static_cast<char>(c);
    }
    return out+'"';
}
inline ApiResponse json(int code,std::string body)
{
    return {code,"application/json",std::move(body),
            {{"Cache-Control","no-store"},{"X-Content-Type-Options","nosniff"}}};
}
inline ApiResponse error(int code,const char *reason)
{
    return json(code,std::string("{\"error\":{\"code\":\"")+reason+"\"}}");
}
inline const char *boolean(bool v) { return v?"true":"false"; }
inline std::string capabilities(const Snapshot &s)
{
    std::string out="{";
    auto add=[&](const char *name,bool v) {
        if(out.size()>1) out+=',';
        out+=quote(name)+":"+boolean(v);
    };
    add("playbackState",s.supports(PlaybackState));
    add("nativeControl",s.supports(PlaybackControl));
    add("changeHints",s.supports(Events));
    add("library",s.supports(LibraryEnabled));
    add("catalog",s.supports(LibraryEnabled|CatalogQuery));
    add("catalogPlay",s.supports(LibraryEnabled|CatalogPlay));
    add("catalogEdit",s.supports(LibraryEnabled|CatalogEdit));
    add("artwork",s.supports(LibraryEnabled|Artwork));
    add("scan",s.supports(LibraryEnabled|ScanControl));
    add("filteredAlbums",s.supports(LibraryEnabled|CatalogQuery|FilteredAlbums));
    add("albumArtworkId",s.supports(LibraryEnabled|CatalogQuery|AlbumArtworkId));
    add("groupGenre",s.supports(LibraryEnabled|CatalogQuery|GroupGenre));
    add("randomAlbums",s.supports(LibraryEnabled|CatalogQuery|RandomAlbumSample));
    add("albumIdentity",s.supports(LibraryEnabled|CatalogQuery|AlbumSourceAlias));
    add("albumPlay",s.supports(LibraryEnabled|CatalogPlay|AlbumSourceAlias|AlbumAliasPlay));
    add("queue",s.supports(LibraryEnabled|QueuePage));
    add("lyrics",s.supports(LibraryEnabled|LyricsPage));
    add("independentAudio",s.supports(LibraryEnabled|CatalogQuery|ExactTrackQuery));
    add("replayGain",s.supports(LibraryEnabled|CatalogQuery|TrackAudioQuery));
    add("recentlyListened",s.supports(LibraryEnabled|CatalogQuery|ExactTrackQuery));
    add("historyAlbumIdentity",s.supports(LibraryEnabled|CatalogQuery|TrackHistoryQuery|AlbumSourceAlias));
    // Provider capabilities; the production Core owns session admission and
    // byte delivery. Each source can still be unavailable or unsupported.
    return out+'}';
}
inline std::string playback(const Playback &p)
{
    const char *modes[]={"stopped","starting","playing","paused"};
    const char *scans[]={"idle","running","complete","cancelled","failed"};
    // Decimal strings preserve native uint64/positive int64 identities in JS.
    // The local provider position is a last-change anchor, not a live clock.
    return std::string("{\"mode\":")+quote(modes[p.mode])+
        ",\"sequence\":"+quote(std::to_string(p.sequence))+
        ",\"queueRevision\":"+quote(std::to_string(p.queueRevision))+
        ",\"libraryRevision\":"+quote(std::to_string(p.libraryRevision))+
        ",\"trackId\":"+(p.trackId>0?quote(std::to_string(p.trackId)):"null")+
        ",\"positionAnchorMs\":"+std::to_string(p.positionMs)+
        ",\"durationMs\":"+std::to_string(p.durationMs)+
        ",\"selected\":"+std::to_string(p.selected)+
        ",\"count\":"+std::to_string(p.count)+
        ",\"repeat\":"+boolean(p.loop)+
        ",\"shuffle\":"+boolean(p.shuffle)+
        ",\"stream\":"+boolean(p.stream)+
        ",\"scan\":"+quote(scans[p.scan])+
        ",\"title\":"+quote(p.title)+",\"artist\":"+quote(p.artist)+"}";
}
inline std::string display(const std::string &value)
{
    std::string clean;
    for(std::size_t i=0;i<value.size();) {
        const auto c=static_cast<unsigned char>(value[i]);
        const std::size_t n=c<128?1:c>=0xc2&&c<=0xdf?2:
            c>=0xe0&&c<=0xef?3:c>=0xf0&&c<=0xf4?4:0;
        if(n && n<=value.size()-i && agent::osd_json::validUtf8(value.substr(i,n))) {
            clean.append(value,i,n); i+=n;
        } else { clean+="\xef\xbf\xbd"; ++i; }
    }
    return quote(clean);
}
inline std::string catalogJson(const ReadRequest &request,const native::Page &page)
{
    const auto kind=request.query.kind;
    if(kind==native::Lyrics) {
        const char *states[]={"notCurrent","pending","ready"};
        const char *kinds[]={"missing","plain","timed","invalid","instrumental"};
        const char *origins[]={"none","lrc","embedded","txt","online"};
        std::string out="{\"backendId\":"+quote(request.backendId)+
            ",\"trackId\":"+quote(std::to_string(page.lyricsTrackId))+
            ",\"revision\":"+quote(std::to_string(page.lyricsRevision))+
            ",\"state\":"+quote(states[page.lyricsState])+
            ",\"kind\":"+quote(kinds[page.lyricsKind])+
            ",\"origin\":"+quote(origins[page.lyricsOrigin])+
            ",\"offset\":"+std::to_string(request.query.offset)+
            ",\"limit\":"+std::to_string(request.query.limit)+
            ",\"count\":"+std::to_string(page.total)+
            ",\"more\":"+boolean(page.flags&16U)+",\"lines\":[";
        bool first=true;
        for(const auto &line:page.lines) {
            if(!first) out+=',';
            first=false;
            out+="{\"timeMs\":"+(line.timeMs<0?std::string("null"):std::to_string(line.timeMs))+
                ",\"text\":"+display(line.text)+"}";
        }
        return out+"]}";
    }
    std::string out="{\"backendId\":"+quote(request.backendId)+
        ",\"offset\":"+std::to_string(request.query.offset)+
        ",\"limit\":"+std::to_string(request.query.limit)+
        ",\"more\":"+boolean(page.flags&16U)+
        ",\"truncated\":"+boolean(page.flags&32U);
    if(kind==native::Queue) out+=",\"queueRevision\":"+quote(std::to_string(page.queueRevision))+
        ",\"selected\":"+std::to_string(page.selected)+",\"count\":"+std::to_string(page.total);
    out+=",\"items\":[";
    bool first=true;
    for(const auto &row:page.rows) {
        if(!first) out+=',';
        first=false;
        out+="{\"title\":"+display(row.title)+
            ",\"truncated\":"+boolean(row.flags&32U);
        if(kind==native::Queue) {
            out+=",\"trackId\":"+(row.id>0?quote(std::to_string(row.id)):"null")+
                ",\"position\":"+std::to_string(row.number)+
                ",\"artist\":"+display(row.artist)+",\"album\":"+display(row.album);
        } else if(kind==native::Tracks) {
            out+=",\"trackId\":"+(row.id>0?quote(std::to_string(row.id)):"null")+
                ",\"artist\":"+display(row.artist)+",\"album\":"+display(row.album)+
                ",\"albumArtist\":"+display(row.albumArtist)+",\"genre\":"+display(row.genre)+
                ",\"durationMs\":"+std::to_string(row.durationMs)+
                ",\"disc\":"+std::to_string(row.disc)+",\"number\":"+std::to_string(row.number)+
                ",\"year\":"+std::to_string(row.year)+",\"favorite\":"+boolean(row.favorite!=0);
        } else {
            out+=",\"trackCount\":"+std::to_string(row.count);
            if(kind==native::Albums) {
                const auto albumId=albumIdentity(row);
                out+=",\"albumArtist\":"+display(row.albumArtist)+
                    ",\"albumId\":"+(albumId.empty()?"null":quote(albumId))+
                    ",\"artworkTrackId\":"+((row.flags&native::ArtworkId)&&row.id>0?
                        quote(std::to_string(row.id)):"null");
            } else if(kind==native::Playlists)
                out+=",\"playlistId\":"+(row.id>0?quote(std::to_string(row.id)):"null");
        }
        out+='}';
    }
    return out+"]}";
}
} // namespace read_detail

// Core has already authenticated the actor and resolved a single backend
// through the existing SecurityHttpGate. The caller supplies authoritative
// effective add-on state, not a client-provided switch.
inline ApiResponse readMusicApi(const ReadRequest &request,bool enabled,
                                const std::function<SnapshotRead()> &read,
                                const std::function<agent::SuiteBridgeCommandReply(const native::Query&,native::Page&)> &catalog={},
                                const std::function<agent::SuiteBridgeCommandReply(std::int64_t,native::ArtworkResult&)> &artwork={},
                                const std::function<std::optional<std::vector<std::string>>(unsigned)> &history={})
{
    using namespace read_detail;
    const std::string prefix="{\"backendId\":"+quote(request.backendId)+
        ",\"enabled\":"+boolean(enabled);
    if(!enabled) {
        if(request.endpoint!=ReadEndpoint::Capabilities) return error(404,"music_disabled");
        return json(200,prefix+",\"providerAvailable\":false,\"providerFeatures\":{}}");
    }
    if(!read) return error(503,"music_provider_unavailable");
    const auto current=read();
    if(current.status!=SnapshotStatus::Ready || !current.snapshot)
        return error(503,current.status==SnapshotStatus::Unavailable?
            "music_provider_unavailable":"music_snapshot_unavailable");
    const auto &s=*current.snapshot;
    if(request.endpoint==ReadEndpoint::Capabilities) {
        auto response=json(200,prefix+",\"providerAvailable\":true,\"providerFeatures\":"+capabilities(s)+"}");
        // Internal evidence only. The HTTP owner admits the browser scope
        // after checking the actual authorized backend and actor.
        if(s.supports(LibraryEnabled|Artwork))
            response.headers["X-VDR-Suite-Music-Artwork-Eligible"]="1";
        return response;
    }
    if(request.endpoint==ReadEndpoint::History) {
        if(!s.supports(LibraryEnabled|CatalogQuery|ExactTrackQuery)||!history||!catalog)
            return error(503,"music_history_unavailable");
        const auto ids=history(request.query.limit);
        if(!ids || ids->size()>request.query.limit) return error(503,"music_history_unavailable");
        std::vector<std::int64_t> parsedIds;
        for(const auto &id:*ids) {
            std::uint64_t parsed=0;
            if(!decimal(id,std::numeric_limits<std::int64_t>::max(),parsed)||!parsed)
                return error(503,"music_history_invalid");
            parsedIds.push_back(static_cast<std::int64_t>(parsed));
        }
        // One optional bounded native read, preserving exact identities.
        // Old providers/bridges keep the original per-track route.
        bool batchReady=false;
        native::Page batchPage;
        if(!parsedIds.empty()&&s.supports(TrackHistoryQuery|TrackHistoryBatchQuery)) {
            native::Query batch;batch.kind=native::TrackHistoryBatch;
            for(auto id:parsedIds)
                if(std::find(batch.trackIds.begin(),batch.trackIds.end(),id)==batch.trackIds.end())
                    batch.trackIds.push_back(id);
            batch.limit=static_cast<std::uint32_t>(batch.trackIds.size());
            const auto reply=catalog(batch,batchPage);
            if(reply.transportSucceeded()&&reply.replyCode==900&&!batchPage.status&&
               batchPage.kind==batch.kind&&batchPage.rows.size()<=batch.limit) {
                auto next=batch.trackIds.begin();
                for(const auto &row:batchPage.rows) {
                    next=std::find(next,batch.trackIds.end(),row.id);
                    if(next==batch.trackIds.end()||!native::validHistoryTrack(row))
                        return error(503,"music_history_invalid");
                    ++next;
                }
                batchReady=true;
            } else if(!(reply.transportSucceeded()&&(reply.replyCode==501||
                       (reply.replyCode==451&&batchPage.status==2))))
                return error(503,"music_history_catalog_unavailable");
        }
        std::string body=prefix+",\"playbackMode\":\"local\",\"items\":[";
        bool first=true;
        for(std::size_t i=0;i<parsedIds.size();++i) {
            native::Query q;q.trackId=parsedIds[i];q.limit=1;
            q.kind=s.supports(TrackHistoryQuery)?native::TrackHistory:native::TrackSource;
            native::Page page;
            const native::Row *found=nullptr;
            if(batchReady) {
                const auto row=std::find_if(batchPage.rows.begin(),batchPage.rows.end(),
                    [&](const native::Row &value){return value.id==q.trackId;});
                if(row!=batchPage.rows.end())found=&*row;
            } else {
                const auto reply=catalog(q,page);
                if(!reply.transportSucceeded()||reply.replyCode!=900||page.status||page.kind!=q.kind||page.rows.size()>1)
                    return error(503,"music_history_catalog_unavailable");
                if(!page.rows.empty())found=&page.rows[0];
            }
            if(!found)continue;
            const auto &row=*found;
            if(row.id!=q.trackId) return error(503,"music_history_invalid");
            std::string albumId;
            if(q.kind==native::TrackHistory && s.supports(AlbumSourceAlias)) {
                if(!native::validHistoryTrack(row))return error(503,"music_history_invalid");
                auto album=row;album.title=row.album;albumId=albumIdentity(album);
            }
            std::string proof;
            if(request.nativeMatchTrackId==row.id){
                // Only an actual item from the authenticated actor's current
                // history may request this extra native source lookup.
                native::Query sourceQuery;sourceQuery.kind=native::TrackSource;sourceQuery.trackId=row.id;sourceQuery.limit=1;
                native::Page sourcePage;
                const native::Row *source=nullptr;
                if(q.kind==native::TrackSource)source=&row;
                else{
                    const auto reply=catalog(sourceQuery,sourcePage);
                    if(reply.transportSucceeded()&&reply.replyCode==900&&!sourcePage.status&&
                       sourcePage.kind==sourceQuery.kind&&sourcePage.rows.size()==1)
                        source=&sourcePage.rows.front();
                }
                if(source&&source->id==row.id&&(source->flags&native::LocalSource)&&native::validTrackSource(*source))
                    proof=MusicNativeMatch(source->id,source->source,source->relativePath,source->title,source->artist,source->album,source->albumArtist);
            }
            if (!first) {
                body += ',';
            }
            first = false;
            body+="{\"trackId\":"+quote((*ids)[i])+",\"title\":"+display(row.title)+
                ",\"artist\":"+display(row.artist)+",\"album\":"+display(row.album)+
                ",\"albumArtist\":"+display(row.albumArtist)+",\"albumId\":"+
                (albumId.empty()?"null":quote(albumId))+
                (proof.empty()?std::string{}:",\"nativeMatchProof\":"+quote(proof))+"}";
        }
        return json(200,body+"]}");
    }
    if(request.endpoint==ReadEndpoint::Artwork) {
        if(!s.supports(LibraryEnabled|Artwork)||!artwork)
            return error(503,"music_artwork_unavailable");
        native::ArtworkResult image;
        const auto reply=artwork(request.artworkTrackId,image);
        if(!reply.transportSucceeded() || image.trackId!=request.artworkTrackId)
            return error(503,"music_artwork_unavailable");
        if(reply.replyCode!=900||image.status!=0) {
            if(reply.replyCode==451 && image.status==3)
                return error(503,"music_artwork_busy");
            return error(503,"music_artwork_unavailable");
        }
        if(image.png.empty()) return error(404,"music_artwork_not_found");
        if(!native::validArtworkHeader(image.png.data(),image.png.size()))
            return error(503,"music_artwork_invalid_result");
        return {200,"image/png",std::move(image.png),
                {{"Cache-Control","no-store"},{"X-Content-Type-Options","nosniff"}}};
    }
    if(request.endpoint==ReadEndpoint::Catalog) {
        if(request.query.kind==native::Queue) {
            if(!s.supports(LibraryEnabled|QueuePage)) return error(503,"music_queue_unavailable");
        } else if(request.query.kind==native::Lyrics) {
            if(!s.supports(LibraryEnabled|LyricsPage)) return error(503,"music_lyrics_unavailable");
        } else if(!s.supports(LibraryEnabled|CatalogQuery)) return error(503,"music_library_unavailable");
        if(!catalog) return error(503,"music_catalog_unavailable");
        auto q=request.query;
        if((q.flags&native::AlbumSourceAlias)&&!s.supports(AlbumSourceAlias))
            return error(409,"music_album_identity_unavailable");
        if((q.kind==native::Artists||q.kind==native::Albums)&&!q.genre.empty()&&!s.supports(GroupGenre))
            return error(409,"music_group_genre_unavailable");
        if((q.flags&native::RandomAlbums)&&!s.supports(RandomAlbumSample))
            return error(409,"music_album_sample_unavailable");
        if(q.kind==native::Albums) {
            if(!q.artist.empty()&&!s.supports(FilteredAlbums))
                return error(409,"music_filtered_albums_unavailable");
            if(s.supports(AlbumArtworkId)) q.flags|=native::ArtworkId;
            if(s.supports(AlbumSourceAlias)) q.flags|=native::AlbumSourceAlias;
        }
        native::Page page;
        const auto reply=catalog(q,page);
        if(!reply.transportSucceeded()) return error(503,"music_catalog_unavailable");
        if(reply.replyCode!=900||page.status!=0) {
            if(page.status==2) return error(400,"music_catalog_invalid");
            if(page.status==3) return error(503,"music_catalog_busy");
            return error(503,"music_catalog_unavailable");
        }
        if(page.kind!=q.kind||page.rows.size()>q.limit||page.lines.size()>q.limit||
           (q.kind==native::Lyrics&&(!native::validLyrics(page)||page.lyricsTrackId!=q.lyricsTrackId)))
            return error(503,"music_catalog_invalid_result");
        return json(200,catalogJson(request,page));
    }
    if(!s.playback) return error(503,"music_playback_unavailable");
    return json(200,prefix+",\"playback\":"+playback(*s.playback)+"}");
}
}
