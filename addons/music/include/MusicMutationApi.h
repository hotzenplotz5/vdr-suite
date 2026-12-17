// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "MusicReadApi.h"
#include <set>

namespace vdrsuite::musicaddon {
enum class MutationEndpoint { Control,Play,Edit,Scan,SessionCreate,SessionStop,SessionHeard };
struct MutationRequest {
    MutationEndpoint endpoint=MutationEndpoint::Control;
    std::string backendId;
    native::Control control;
    native::Play play;
    native::Edit edit;
    native::ScanAction scan=native::ScanAction::Incremental;
    std::int64_t sessionTrackId=0;
    std::string sessionId;
};
namespace mutation_detail {
// Existing bounded JSON cursor, typed unordered unique public fields.
struct Fields {
    std::map<std::string,std::string> strings;
    std::map<std::string,bool> booleans;
    std::map<std::string,std::int64_t> integers;
    bool empty() const { return strings.empty()&&booleans.empty()&&integers.empty(); }
    template<class T> static bool take(std::map<std::string,T> &m,const char *key,T &out) {
        auto it=m.find(key); if(it==m.end()) return false;
        out=std::move(it->second); m.erase(it); return true;
    }
    bool string(const char *key,std::string &out) { return take(strings,key,out); }
    bool boolean(const char *key,bool &out) { return take(booleans,key,out); }
    bool integer(const char *key,std::int64_t &out) { return take(integers,key,out); }
    bool id(const char *key,std::int64_t &out) {
        std::string value; std::uint64_t parsed=0;
        if(!string(key,value)||!decimal(value,std::numeric_limits<std::int64_t>::max(),parsed)||!parsed) return false;
        out=static_cast<std::int64_t>(parsed); return true;
    }
};
inline bool parseFields(const std::string &body,Fields &fields)
{
    if(body.size()>16384) return false;
    agent::osd_json::Cursor c(body);
    if(!c.consume('{')) return false;
    if(c.consumeIf('}')) return c.finished();
    std::set<std::string> seen;
    for(;;) {
        std::string key;
        if(!c.string(key,32)||!c.consume(':')||!seen.insert(key).second) return false;
        if(key=="enqueue"||key=="favorite"||key=="enabled") {
            bool value=false; if(!c.boolean(value)) return false;
            fields.booleans.emplace(key,value);
        } else if(key=="seconds") {
            std::int64_t value=0; if(!c.signedInteger(value)) return false;
            fields.integers.emplace(key,value);
        } else if(key=="action"||key=="kind"||key=="trackId"||key=="playlistId"||
                  key=="albumId"||key=="name"||key=="sessionId") {
            std::string value; if(!c.string(value,key=="albumId"?8192:255)||
                value.find('\0')!=std::string::npos) return false;
            fields.strings.emplace(key,std::move(value));
        } else return false;
        if(c.consumeIf('}')) return c.finished();
        if(!c.consume(',')) return false;
    }
}
inline bool control(Fields &f,native::Control &out)
{
    std::string action;
    if(!f.string("action",action)) return false;
    using A=native::Action;
    if(action=="play") out.action=A::Play;
    else if(action=="pause") out.action=A::Pause;
    else if(action=="stop") out.action=A::Stop;
    else if(action=="next") out.action=A::Next;
    else if(action=="previous") out.action=A::Previous;
    else if(action=="seekRelative") {
        std::int64_t seconds=0;
        if(!f.integer("seconds",seconds)||seconds<-3600||seconds>3600) return false;
        out={A::SeekRelative,static_cast<std::int32_t>(seconds)};
    } else if(action=="setRepeat"||action=="setShuffle") {
        bool enabled=false; if(!f.boolean("enabled",enabled)) return false;
        out={action=="setRepeat"?A::SetLoop:A::SetShuffle,enabled?1:0};
    } else return false;
    return f.empty()&&native::validControl(out);
}
inline bool play(Fields &f,native::Play &out)
{
    std::string kind;
    if(!f.string("kind",kind)||!f.boolean("enqueue",out.enqueue)) return false;
    using K=native::PlayKind;
    if(kind=="track") { out.kind=K::Track; if(!f.id("trackId",out.id)) return false; }
    else if(kind=="playlist") { out.kind=K::Playlist; if(!f.id("playlistId",out.id)) return false; }
    else if(kind=="album") {
        std::string id; native::Query q;
        if(!f.string("albumId",id)||!decodeAlbumIdentity(id,q)) return false;
        out.kind=K::AlbumAlias; out.source=std::move(q.source);
        out.album=std::move(q.album); out.albumArtist=std::move(q.albumArtist);
    } else return false;
    return f.empty()&&native::validPlay(out);
}
inline bool edit(Fields &f,native::Edit &out)
{
    std::string action;
    if(!f.string("action",action)) return false;
    using K=native::EditKind;
    if(action=="setFavorite") {
        out.kind=K::Favorite;
        if(!f.id("trackId",out.trackId)||!f.boolean("favorite",out.favorite)) return false;
    } else if(action=="createPlaylist") {
        out.kind=K::CreatePlaylist; if(!f.string("name",out.name)) return false;
    } else if(action=="appendTrack") {
        out.kind=K::AppendByName;
        if(!f.id("trackId",out.trackId)||!f.string("name",out.name)) return false;
    } else if(action=="renamePlaylist") {
        out.kind=K::RenamePlaylist;
        if(!f.id("playlistId",out.playlistId)||!f.string("name",out.name)) return false;
    } else if(action=="deletePlaylist") {
        out.kind=K::DeletePlaylist; if(!f.id("playlistId",out.playlistId)) return false;
    } else if(action=="removeTrack"||action=="moveUp"||action=="moveDown") {
        out.kind=action=="removeTrack"?K::RemoveTrack:action=="moveUp"?K::MoveUp:K::MoveDown;
        if(!f.id("trackId",out.trackId)||!f.id("playlistId",out.playlistId)) return false;
    } else return false;
    return f.empty()&&native::validEdit(out);
}
inline bool scan(Fields &f,native::ScanAction &out)
{
    std::string action;
    if(!f.string("action",action)||!f.empty()) return false;
    if(action=="incremental") out=native::ScanAction::Incremental;
    else if(action=="full") out=native::ScanAction::Full;
    else if(action=="cancel") out=native::ScanAction::Cancel;
    else return false;
    return true;
}
inline ApiResponse unknown()
{
    return read_detail::json(503,R"({"error":{"code":"music_outcome_unknown"},"outcome":"unknown"})");
}
inline ApiResponse catalogFailure(std::uint32_t status)
{
    using read_detail::error;
    if(status==2) return error(400,"music_native_invalid");
    if(status==3) return error(503,"music_native_busy");
    if(status==1) return error(503,"music_library_unavailable");
    return error(503,"music_native_failed");
}
inline ApiResponse result(const std::string &backend,const char *status,int code,
                          std::uint32_t count=0)
{
    return read_detail::json(code,"{\"backendId\":"+read_detail::quote(backend)+
        ",\"status\":"+read_detail::quote(status)+
        (count?",\"count\":"+std::to_string(count):"")+"}");
}
} // namespace mutation_detail

inline bool parseMutationRequest(const std::string &uri,const std::string &body,MutationRequest &out)
{
    const std::string base="/api/v1/addons/music/",scope="backendId=";
    const auto at=uri.find('?');
    if(uri.size()>512||at==std::string::npos||uri.rfind(base,0)!=0||at<base.size()||
       uri.compare(at+1,scope.size(),scope)!=0) return false;
    MutationRequest r;
    r.backendId=uri.substr(at+1+scope.size());
    if(!validBackendId(r.backendId)) return false;
    const auto name=uri.substr(base.size(),at-base.size());
    mutation_detail::Fields fields;
    if(!mutation_detail::parseFields(body,fields)) return false;
    if(name=="control") {
        r.endpoint=MutationEndpoint::Control;
        if(!mutation_detail::control(fields,r.control)) return false;
    } else if(name=="play") {
        r.endpoint=MutationEndpoint::Play;
        if(!mutation_detail::play(fields,r.play)) return false;
    } else if(name=="edit") {
        r.endpoint=MutationEndpoint::Edit;
        if(!mutation_detail::edit(fields,r.edit)) return false;
    } else if(name=="session") {
        std::string action;
        if(!fields.string("action",action)) return false;
        if(action=="create") {
            r.endpoint=MutationEndpoint::SessionCreate;
            if(!fields.id("trackId",r.sessionTrackId)) return false;
        } else if(action=="stop"||action=="heard") {
            r.endpoint=action=="stop"?MutationEndpoint::SessionStop:MutationEndpoint::SessionHeard;
            if(!fields.string("sessionId",r.sessionId)||!validBackendId(r.sessionId)) return false;
        } else return false;
        if(!fields.empty()) return false;
    } else if(name=="scan") {
        r.endpoint=MutationEndpoint::Scan;
        if(!mutation_detail::scan(fields,r.scan)) return false;
    } else return false;
    out=std::move(r); return true;
}

// Existing HTTP security/CSRF/audit has admitted the exact backend.
// Native service admission remains authoritative: no snapshot preflight,
// retry, player, queue, scan worker or persistence path.
inline ApiResponse mutateMusicApi(const MutationRequest &request,bool enabled,MusicRuntime *runtime)
{
    using read_detail::error;
    using namespace mutation_detail;
    if(!enabled) return error(404,"music_disabled");
    if(!runtime) return error(503,"music_runtime_unavailable");
    if(request.endpoint==MutationEndpoint::SessionCreate || request.endpoint==MutationEndpoint::SessionStop ||
       request.endpoint==MutationEndpoint::SessionHeard)
        return error(503,"music_session_unavailable");
    if(request.endpoint==MutationEndpoint::Control) {
        native::ControlStatus status=native::ControlStatus::Invalid;
        const auto reply=runtime->control(request.control,status);
        if(!reply.transportSucceeded()) return unknown();
        if(reply.replyCode==900&&status==native::ControlStatus::Accepted)
            return result(request.backendId,"accepted",202);
        if(reply.replyCode==451&&status==native::ControlStatus::Inactive) return error(409,"music_player_inactive");
        if(reply.replyCode==451&&status==native::ControlStatus::Invalid) return error(400,"music_native_invalid");
        return error(503,"music_native_failed");
    }
    if(request.endpoint==MutationEndpoint::Play) {
        native::PlayResult play;
        const auto reply=runtime->play(request.play,play);
        if(!reply.transportSucceeded()) return unknown();
        if(reply.replyCode==900&&play.status==0)
            return result(request.backendId,"queued",202,play.count);
        return catalogFailure(play.status);
    }
    native::CatalogStatus status=native::CatalogStatus::Failed;
    const bool editing=request.endpoint==MutationEndpoint::Edit;
    const auto reply=editing?runtime->edit(request.edit,status):runtime->scan(request.scan,status);
    if(!reply.transportSucceeded()) return unknown();
    if(reply.replyCode==900&&status==native::CatalogStatus::Accepted)
        return result(request.backendId,editing?"completed":"accepted",editing?200:202);
    return catalogFailure(static_cast<std::uint32_t>(status));
}
}
