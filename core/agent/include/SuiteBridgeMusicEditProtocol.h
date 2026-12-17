// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "SuiteBridgeMusicCatalogProtocol.h"

namespace vdrsuite::agent::music {
enum class EditKind : std::uint32_t {
    Favorite=1,CreatePlaylist=2,AppendByName=3,RemoveTrack=4,
    RenamePlaylist=5,DeletePlaylist=6,MoveUp=7,MoveDown=8
};
struct Edit {
    EditKind kind=EditKind::Favorite;
    bool favorite=false;
    std::int64_t trackId=0,playlistId=0;
    std::string name;
};
inline bool validEdit(const Edit &e)
{
    if(e.trackId<0 || e.playlistId<0 || !validText(e.name,255) ||
       (e.kind!=EditKind::Favorite && e.favorite)) return false;
    switch(e.kind) {
      case EditKind::Favorite: return e.trackId>0 && !e.playlistId && e.name.empty();
      case EditKind::CreatePlaylist: return !e.trackId && !e.playlistId && !e.name.empty();
      case EditKind::AppendByName: return e.trackId>0 && !e.playlistId && !e.name.empty();
      case EditKind::RenamePlaylist: return !e.trackId && e.playlistId>0 && !e.name.empty();
      case EditKind::DeletePlaylist: return !e.trackId && e.playlistId>0 && e.name.empty();
      case EditKind::RemoveTrack: case EditKind::MoveUp: case EditKind::MoveDown:
        return e.trackId>0 && e.playlistId>0 && e.name.empty();
    }
    return false;
}
inline bool encodeEdit(const Edit &e,std::string &out)
{
    if(!validEdit(e)) return false;
    detail::Writer w; w.u32(1); w.u32(static_cast<std::uint32_t>(e.kind));
    w.u32(e.favorite?1:0); w.u64(e.trackId); w.u64(e.playlistId); w.str(e.name);
    out=w.finish(); return true;
}
inline bool decodeEdit(const std::string &in,Edit &out)
{
    if(in.size()>287) return false;
    detail::Reader r(in); Edit e; std::uint32_t version=0,kind=0,favorite=0;
    if(!r.u32(version) || version!=1 || !r.u32(kind) || !r.u32(favorite) ||
       favorite>1 || !r.i64(e.trackId) || !r.i64(e.playlistId) ||
       !r.str(e.name,255) || !r.end()) return false;
    e.kind=static_cast<EditKind>(kind); e.favorite=favorite==1;
    if(!validEdit(e)) return false;
    out=std::move(e); return true;
}
enum class ScanAction : std::uint32_t { Incremental=1,Full=2,Cancel=3 };
inline bool encodeScan(ScanAction action,std::string &out)
{
    const auto n=static_cast<std::uint32_t>(action);
    if(n<1 || n>3) return false;
    detail::Writer w; w.u32(1); w.u32(n); out=w.finish(); return true;
}
inline bool decodeScan(const std::string &in,ScanAction &out)
{
    if(in.size()!=8) return false;
    detail::Reader r(in); std::uint32_t v=0,n=0;
    if(!r.u32(v) || v!=1 || !r.u32(n) || n<1 || n>3 || !r.end()) return false;
    out=static_cast<ScanAction>(n); return true;
}
// Native MP3 catalog statuses, separate from socket transport result.
enum class CatalogStatus : std::uint32_t {
    Accepted=0,Disabled=1,Invalid=2,Busy=3,WrongThread=4,Failed=5
};
inline bool decodeCatalogStatus(const std::string &in,CatalogStatus &out)
{
    if(in.size()!=1 || in[0]<'0' || in[0]>'5') return false;
    out=static_cast<CatalogStatus>(in[0]-'0'); return true;
}
}
