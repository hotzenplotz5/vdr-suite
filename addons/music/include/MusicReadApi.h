// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "MusicRuntime.h"
#include "DashboardController.h"
#include <functional>
#include <string>
#include <utility>

namespace vdrsuite::musicaddon {
enum class ReadEndpoint { Capabilities,Playback };
struct ReadRequest {
    ReadEndpoint endpoint=ReadEndpoint::Capabilities;
    std::string backendId;
};
inline bool parseReadRequest(const std::string &uri,ReadRequest &out)
{
    const std::string cap="/api/v1/addons/music/capabilities?backendId=";
    const std::string play="/api/v1/addons/music/playback?backendId=";
    ReadRequest r;
    if(uri.rfind(cap,0)==0) r.backendId=uri.substr(cap.size());
    else if(uri.rfind(play,0)==0) {
        r.endpoint=ReadEndpoint::Playback;
        r.backendId=uri.substr(play.size());
    } else return false;
    if(r.backendId.empty() || r.backendId.size()>128 ||
       r.backendId=="." || r.backendId=="..") return false;
    for(const unsigned char c:r.backendId)
        if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||
             (c>='0'&&c<='9')||c=='_'||c=='-'||c=='.')) return false;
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
    // Provider features only; do not imply that public mutation routes,
    // a public event stream or independent audio transport already exist.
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
} // namespace read_detail

// Core has already authenticated the actor and resolved a single backend
// through the existing SecurityHttpGate. The caller supplies authoritative
// effective add-on state, not a client-provided switch.
inline ApiResponse readMusicApi(const ReadRequest &request,bool enabled,
                                const std::function<SnapshotRead()> &read)
{
    using namespace read_detail;
    const std::string prefix="{\"backendId\":"+quote(request.backendId)+
        ",\"enabled\":"+boolean(enabled);
    if(!enabled) {
        if(request.endpoint==ReadEndpoint::Playback) return error(404,"music_disabled");
        return json(200,prefix+",\"providerAvailable\":false,\"providerFeatures\":{}}");
    }
    if(!read) return error(503,"music_provider_unavailable");
    const auto current=read();
    if(current.status!=SnapshotStatus::Ready || !current.snapshot)
        return error(503,current.status==SnapshotStatus::Unavailable?
            "music_provider_unavailable":"music_snapshot_unavailable");
    const auto &s=*current.snapshot;
    if(request.endpoint==ReadEndpoint::Capabilities)
        return json(200,prefix+",\"providerAvailable\":true,\"providerFeatures\":"+capabilities(s)+"}");
    if(!s.playback) return error(503,"music_playback_unavailable");
    return json(200,prefix+",\"playback\":"+playback(*s.playback)+"}");
}
}
