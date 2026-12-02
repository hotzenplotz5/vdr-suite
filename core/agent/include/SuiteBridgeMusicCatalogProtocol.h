// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "SuiteBridgeControlPlaneProtocol.h"
#include <limits>
#include <utility>

namespace vdrsuite::agent::music {
// Private local transport only. Source is a native identity, never a public ID.
// Length-prefixed fields preserve exact identities without JSON expansion.
constexpr std::uint32_t MaxRows = 12;
constexpr std::uint32_t ArtworkId = 64, AlbumSourceAlias = 128;
constexpr std::size_t SourceMax = 4095, TextMax = 1023;
static_assert(20 + MaxRows * (68 + SourceMax + 5 * TextMax) <
              control::MaximumResponsePayloadBytes);
enum Kind : std::uint32_t { Tracks=1, Artists=2, Albums=3, Genres=4, Playlists=5, Queue=6 };
struct Query {
    std::uint32_t kind=Tracks, flags=0, limit=MaxRows, offset=0;
    std::int64_t playlistId=0;
    std::string source, artist, album, albumArtist, genre, search;
};
struct Row {
    std::int64_t id=0, durationMs=0, count=0;
    std::uint32_t flags=0, favorite=0;
    std::int32_t disc=0, number=0, year=0;
    std::string source, title, artist, album, albumArtist, genre;
};
struct Page {
    std::uint32_t kind=0, status=5, flags=0;
    std::vector<Row> rows;
    std::uint64_t queueRevision=0;
    std::uint32_t selected=0,total=0;
};

inline bool validText(const std::string &value, std::size_t max)
{
    return value.size() <= max && value.find('\0') == std::string::npos;
}
inline bool validAlbumSourceAlias(const std::string &alias)
{
    if(alias.size()!=32) return false;
    for(char c:alias) if(!((c>='0'&&c<='9')||(c>='a'&&c<='f'))) return false;
    return true;
}
inline bool validQuery(const Query &q)
{
    if(q.kind<Tracks || q.kind>Queue || !q.limit || q.limit>MaxRows ||
       q.offset>static_cast<std::uint32_t>(std::numeric_limits<int>::max()-128) ||
       q.playlistId<0 || !validText(q.source,SourceMax) ||
       !validText(q.artist,TextMax) || !validText(q.album,TextMax) ||
       !validText(q.albumArtist,TextMax) || !validText(q.genre,TextMax) ||
       !validText(q.search,TextMax)) return false;
    const auto allowed=q.kind==Tracks?(3U|AlbumSourceAlias):q.kind==Albums?(ArtworkId|AlbumSourceAlias):0U;
    if(q.flags & ~allowed) return false;
    if(q.kind==Tracks && (q.flags&AlbumSourceAlias) &&
       (!(q.flags&1U)||q.album.empty()||!validAlbumSourceAlias(q.source))) return false;
    if(q.kind!=Tracks && ((!q.artist.empty() && q.kind!=Albums) ||
       !q.album.empty() || !q.albumArtist.empty() || !q.genre.empty() ||
       !q.search.empty() || q.playlistId)) return false;
    if((q.kind==Playlists||q.kind==Queue) && !q.source.empty()) return false;
    return q.albumArtist.empty() || (q.flags&1U);
}
namespace detail {
struct Writer {
    std::vector<std::uint8_t> bytes;
    void u32(std::uint32_t n) { control::append32(bytes,n); }
    void u64(std::uint64_t n) { control::append64(bytes,n); }
    void str(const std::string &s) {
        u32(static_cast<std::uint32_t>(s.size()));
        bytes.insert(bytes.end(),s.begin(),s.end());
    }
    std::string finish() const { return {bytes.begin(),bytes.end()}; }
};
struct Reader {
    explicit Reader(const std::string &s):bytes(s.begin(),s.end()) {}
    std::vector<std::uint8_t> bytes;
    std::size_t at=0;
    bool u32(std::uint32_t &n) {
        if(!control::read32(bytes,at,n)) return false;
        at+=4; return true;
    }
    bool u64(std::uint64_t &n) {
        if(!control::read64(bytes,at,n)) return false;
        at+=8; return true;
    }
    bool i64(std::int64_t &n) {
        std::uint64_t v=0;
        if(!control::read64(bytes,at,v) ||
           v>static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) return false;
        at+=8; n=static_cast<std::int64_t>(v); return true;
    }
    bool i32(std::int32_t &n) {
        std::uint32_t v=0;
        if(!u32(v)) return false;
        n=v<=0x7fffffffU?static_cast<std::int32_t>(v):
            -1-static_cast<std::int32_t>(0xffffffffU-v);
        return true;
    }
    bool str(std::string &s,std::size_t max) {
        std::uint32_t n=0;
        if(!u32(n) || n>max || n>bytes.size()-at) return false;
        s.assign(bytes.begin()+at,bytes.begin()+at+n); at+=n;
        return s.find('\0')==std::string::npos;
    }
    bool end() const { return at==bytes.size(); }
};
}
inline bool encodeQuery(const Query &q,std::string &out)
{
    if(!validQuery(q)) return false;
    detail::Writer w; w.u32(1); w.u32(q.kind); w.u32(q.flags);
    w.u32(q.limit); w.u32(q.offset); w.u64(q.playlistId);
    w.str(q.source); w.str(q.artist); w.str(q.album); w.str(q.albumArtist);
    w.str(q.genre); w.str(q.search);
    out=w.finish(); return out.size()<=control::MaximumRequestPayloadBytes;
}
inline bool decodeQuery(const std::string &in,Query &out)
{
    if(in.size()>control::MaximumRequestPayloadBytes) return false;
    detail::Reader r(in); Query q; std::uint32_t version=0;
    if(!r.u32(version) || version!=1 || !r.u32(q.kind) || !r.u32(q.flags) ||
       !r.u32(q.limit) || !r.u32(q.offset) || !r.i64(q.playlistId) ||
       !r.str(q.source,SourceMax) || !r.str(q.artist,TextMax) ||
       !r.str(q.album,TextMax) || !r.str(q.albumArtist,TextMax) ||
       !r.str(q.genre,TextMax) || !r.str(q.search,TextMax) ||
       !r.end() || !validQuery(q)) return false;
    out=std::move(q); return true;
}
inline bool validRow(const Row &r)
{
    return r.id>=0 && r.durationMs>=0 && r.count>=0 && r.favorite<=1 &&
       validText(r.source,SourceMax) && validText(r.title,TextMax) &&
       validText(r.artist,TextMax) && validText(r.album,TextMax) &&
       validText(r.albumArtist,TextMax) && validText(r.genre,TextMax);
}
inline bool encodePage(const Page &p,std::string &out)
{
    if(p.kind<Tracks || p.kind>Queue || p.status>5 || p.rows.size()>MaxRows ||
       (p.status && !p.rows.empty())) return false;
    detail::Writer w; w.u32(1); w.u32(p.kind); w.u32(p.status); w.u32(p.flags);
    w.u32(static_cast<std::uint32_t>(p.rows.size()));
    if(p.kind==Queue) {
        if(p.selected>p.total || p.rows.size()>p.total) return false;
        w.u64(p.queueRevision); w.u32(p.selected); w.u32(p.total);
    }
    for(const auto &r:p.rows) {
        if(!validRow(r)) return false;
        w.u64(r.id); w.u64(r.durationMs); w.u64(r.count);
        w.u32(r.flags); w.u32(r.favorite);
        w.u32(static_cast<std::uint32_t>(r.disc));
        w.u32(static_cast<std::uint32_t>(r.number));
        w.u32(static_cast<std::uint32_t>(r.year));
        w.str(r.source); w.str(r.title); w.str(r.artist);
        w.str(r.album); w.str(r.albumArtist); w.str(r.genre);
    }
    out=w.finish(); return out.size()<=control::MaximumResponsePayloadBytes;
}
inline bool decodePage(const std::string &in,const Query &q,Page &out)
{
    if(in.size()>control::MaximumResponsePayloadBytes) return false;
    detail::Reader r(in); Page p; std::uint32_t version=0,count=0;
    if(!r.u32(version) || version!=1 || !r.u32(p.kind) || p.kind!=q.kind ||
       !r.u32(p.status) || p.status>5 || !r.u32(p.flags) ||
       !r.u32(count) || count>q.limit || count>MaxRows || (p.status && count)) return false;
    if(p.kind==Queue && (!r.u64(p.queueRevision)||!r.u32(p.selected)||!r.u32(p.total)||
       p.selected>p.total||count>p.total||count>(q.offset>=p.total?0U:p.total-q.offset))) return false;
    p.rows.resize(count);
    for(auto &row:p.rows) {
        if(!r.i64(row.id) || !r.i64(row.durationMs) || !r.i64(row.count) ||
           !r.u32(row.flags) || !r.u32(row.favorite) ||
           !r.i32(row.disc) || !r.i32(row.number) || !r.i32(row.year) ||
           !r.str(row.source,SourceMax) || !r.str(row.title,TextMax) ||
           !r.str(row.artist,TextMax) || !r.str(row.album,TextMax) ||
           !r.str(row.albumArtist,TextMax) || !r.str(row.genre,TextMax) ||
           !validRow(row)) return false;
    }
    if(p.kind==Queue) {
        for(std::size_t i=0;i<p.rows.size();++i) {
            const auto &row=p.rows[i];
            if(row.number<=0 || static_cast<std::uint32_t>(row.number)!=q.offset+i+1 || !row.source.empty()) return false;
        }
    }
    if(!r.end()) return false;
    out=std::move(p); return true;
}
}
