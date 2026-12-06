// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "SuiteBridgeMusicCatalogProtocol.h"

namespace vdrsuite::agent::music {
enum class PlayKind : std::uint32_t { Track=1, Album=2, Playlist=3, AlbumAlias=4 };
struct Play {
    PlayKind kind=PlayKind::Track;
    bool enqueue=false;
    std::int64_t id=0;
    std::string source, album, albumArtist;
};
struct PlayResult {
    std::uint32_t status=5, count=0;
};
inline bool validPlay(const Play &p)
{
    if(p.kind==PlayKind::Track || p.kind==PlayKind::Playlist)
        return p.id>0 && p.source.empty() && p.album.empty() && p.albumArtist.empty();
    return (p.kind==PlayKind::Album||p.kind==PlayKind::AlbumAlias) && p.id==0 &&
        (p.kind!=PlayKind::AlbumAlias||validAlbumSourceAlias(p.source)) &&
        !p.source.empty() && !p.album.empty() &&
        validText(p.source,SourceMax) && validText(p.album,TextMax) &&
        validText(p.albumArtist,TextMax);
}
inline bool encodePlay(const Play &p,std::string &out)
{
    if(!validPlay(p)) return false;
    detail::Writer w; w.u32(1); w.u32(static_cast<std::uint32_t>(p.kind));
    w.u32(p.enqueue?1:0); w.u64(p.id);
    w.str(p.source); w.str(p.album); w.str(p.albumArtist);
    out=w.finish(); return out.size()<=control::MaximumRequestPayloadBytes;
}
inline bool decodePlay(const std::string &in,Play &out)
{
    if(in.size()>control::MaximumRequestPayloadBytes) return false;
    detail::Reader r(in); Play p; std::uint32_t version=0,kind=0,enqueue=0;
    if(!r.u32(version) || version!=1 || !r.u32(kind) || !r.u32(enqueue) ||
       enqueue>1 || !r.i64(p.id) || !r.str(p.source,SourceMax) ||
       !r.str(p.album,TextMax) || !r.str(p.albumArtist,TextMax) || !r.end()) return false;
    p.kind=static_cast<PlayKind>(kind); p.enqueue=enqueue==1;
    if(!validPlay(p)) return false;
    out=std::move(p); return true;
}
inline bool validPlayResult(const PlayResult &r)
{
    return r.status<=5 && (r.status==0 ? r.count>0 : r.count==0);
}
inline bool encodePlayResult(const PlayResult &r,std::string &out)
{
    if(!validPlayResult(r)) return false;
    detail::Writer w; w.u32(1); w.u32(r.status); w.u32(r.count);
    out=w.finish(); return true;
}
inline bool decodePlayResult(const std::string &in,PlayResult &out)
{
    if(in.size()!=12) return false;
    detail::Reader r(in); PlayResult p; std::uint32_t version=0;
    if(!r.u32(version) || version!=1 || !r.u32(p.status) ||
       !r.u32(p.count) || !r.end() || !validPlayResult(p)) return false;
    out=p; return true;
}
}
