// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "SuiteBridgeControlPlaneProtocol.h"
#include <limits>
#include <algorithm>
#include <utility>

namespace vdrsuite::agent::music {
// Private local transport only. Source is a native identity, never a public ID.
// Length-prefixed fields preserve exact identities without JSON expansion.
constexpr std::uint32_t MaxRows = 12;
constexpr std::uint32_t ArtworkId = 64, AlbumSourceAlias = 128, LocalSource = 256;
constexpr std::uint32_t TrackGain=512, TrackPeak=1024, AlbumGain=2048, AlbumPeak=4096;
constexpr std::uint32_t GainMask=TrackGain|TrackPeak|AlbumGain|AlbumPeak;
constexpr std::uint32_t RandomAlbums=8192; // Albums request flag only
constexpr std::size_t SourceMax = 4095, TextMax = 1023, LyricsLineMax = 8192;
static_assert(48 + MaxRows * (8 + LyricsLineMax) < control::MaximumResponsePayloadBytes);
static_assert(20 + MaxRows * (68 + SourceMax + 5 * TextMax) <
              control::MaximumResponsePayloadBytes);
enum Kind : std::uint32_t { Tracks=1, Artists=2, Albums=3, Genres=4, Playlists=5, Queue=6, Lyrics=7, TrackSource=8, TrackAudio=9, TrackHistory=10, TrackHistoryBatch=11 };
inline bool isSourceTrack(std::uint32_t kind) {return kind==TrackSource || kind==TrackAudio;}
inline bool isExactTrack(std::uint32_t kind) {return isSourceTrack(kind) || kind==TrackHistory;}
struct Query {
    std::uint32_t kind=Tracks, flags=0, limit=MaxRows, offset=0;
    std::int64_t playlistId=0;
    std::string source, artist, album, albumArtist, genre, search;
    std::int64_t lyricsTrackId=0, trackId=0;
    std::vector<std::int64_t> trackIds;
};
struct Row {
    std::int64_t id=0, durationMs=0, count=0;
    std::uint32_t flags=0, favorite=0;
    std::int32_t disc=0, number=0, year=0;
    std::string source, title, artist, album, albumArtist, genre;
    // TrackAudio only: durationMs/count carry track/album peak millionths;
    // disc/number carry track/album gain millidecibels. Presence flags above.
    std::string relativePath; // private exact source kinds only
};
struct LyricLine { std::int32_t timeMs=-1; std::string text; };
struct Page {
    std::uint32_t kind=0, status=5, flags=0;
    std::vector<Row> rows;
    std::uint64_t queueRevision=0;
    std::uint32_t selected=0,total=0;
    std::int64_t lyricsTrackId=0;
    std::uint64_t lyricsRevision=0;
    std::uint32_t lyricsState=0,lyricsKind=0,lyricsOrigin=0;
    std::vector<LyricLine> lines;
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
    if(q.kind<Tracks || q.kind>TrackHistoryBatch || !q.limit || q.limit>MaxRows ||
       q.offset>static_cast<std::uint32_t>(std::numeric_limits<int>::max()-128) ||
       q.playlistId<0 || !validText(q.source,SourceMax) ||
       !validText(q.artist,TextMax) || !validText(q.album,TextMax) ||
       !validText(q.albumArtist,TextMax) || !validText(q.genre,TextMax) ||
       !validText(q.search,TextMax)) return false;
    if(q.kind==TrackHistoryBatch) {
        if(q.trackIds.size()!=q.limit||q.trackId||q.offset||q.flags||q.playlistId||q.lyricsTrackId||
           !q.source.empty()||!q.artist.empty()||!q.album.empty()||!q.albumArtist.empty()||
           !q.genre.empty()||!q.search.empty())return false;
        for(auto it=q.trackIds.begin();it!=q.trackIds.end();++it)
            if(*it<=0||std::find(q.trackIds.begin(),it,*it)!=it)return false;
        return true;
    }
    if(!q.trackIds.empty())return false;
    if(isExactTrack(q.kind)) return q.trackId>0 && q.limit==1 && !q.offset &&
        !q.flags && !q.playlistId && !q.lyricsTrackId && q.source.empty() && q.artist.empty() &&
        q.album.empty() && q.albumArtist.empty() && q.genre.empty() && q.search.empty();
    if(q.trackId) return false;
    const auto allowed=q.kind==Tracks?(3U|AlbumSourceAlias):q.kind==Albums?(ArtworkId|AlbumSourceAlias|RandomAlbums):0U;
    if(q.flags & ~allowed) return false;
    if((q.flags&RandomAlbums) && q.offset) return false;
    if(q.kind==Tracks && (q.flags&AlbumSourceAlias) &&
       (!(q.flags&1U)||q.album.empty()||!validAlbumSourceAlias(q.source))) return false;
    if(q.kind!=Tracks && ((!q.artist.empty() && q.kind!=Albums) ||
       !q.album.empty() || !q.albumArtist.empty() ||
       (!q.genre.empty() && q.kind!=Albums && q.kind!=Artists) ||
       !q.search.empty() || q.playlistId)) return false;
    if((q.kind==Playlists||q.kind==Queue||q.kind==Lyrics) && !q.source.empty()) return false;
    if(q.kind==Lyrics?q.lyricsTrackId<=0:q.lyricsTrackId!=0) return false;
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
    w.u32(q.limit); w.u32(q.offset); w.u64(isExactTrack(q.kind)?q.trackId:q.playlistId);
    w.str(q.source); w.str(q.artist); w.str(q.album); w.str(q.albumArtist);
    w.str(q.genre); w.str(q.search);
    if(q.kind==Lyrics) w.u64(q.lyricsTrackId);
    if(q.kind==TrackHistoryBatch)for(auto id:q.trackIds)w.u64(id);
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
       !r.str(q.genre,TextMax) || !r.str(q.search,TextMax)) return false;
    if(isExactTrack(q.kind)) { q.trackId=q.playlistId; q.playlistId=0; }
    if(q.kind==Lyrics && !r.i64(q.lyricsTrackId)) return false;
    if(q.kind==TrackHistoryBatch) {
        if(!q.limit||q.limit>MaxRows)return false;
        q.trackIds.resize(q.limit);
        for(auto &id:q.trackIds)if(!r.i64(id))return false;
    }
    if(!r.end() || !validQuery(q)) return false;
    out=std::move(q); return true;
}
inline bool validRow(const Row &r)
{
    return r.id>=0 && r.durationMs>=0 && r.count>=0 && r.favorite<=1 &&
       validText(r.source,SourceMax) && validText(r.title,TextMax) &&
       validText(r.artist,TextMax) && validText(r.album,TextMax) &&
       validText(r.albumArtist,TextMax) && validText(r.genre,TextMax);
}
inline bool validTrackSource(const Row &r)
{
    if(!(r.flags&LocalSource)) return r.source.empty() && r.relativePath.empty();
    if(r.source.empty() || r.source.front()!='/' || r.relativePath.empty() ||
       !validText(r.relativePath,SourceMax)) return false;
    std::size_t start=0;
    while(start<=r.relativePath.size()) {
        auto end=r.relativePath.find('/',start);
        auto part=r.relativePath.substr(start,end==std::string::npos?end:end-start);
        if(part.empty() || part=="." || part=="..") return false;
        if(end==std::string::npos) break;
        start=end+1;
    }
    return true;
}
inline bool validHistoryTrack(const Row &r)
{
    if(r.id<=0 || (r.flags&LocalSource) || !r.relativePath.empty()) return false;
    return (r.flags&AlbumSourceAlias)
        ? validAlbumSourceAlias(r.source) && !r.album.empty()
        : r.source.empty();
}
inline bool validAudioGain(const Row &r)
{
    auto gain=[](bool present,std::int64_t n) {return present?n>=-60000&&n<=60000:n==0;};
    auto peak=[](bool present,std::int64_t n) {return present?n>0&&n<=64000000:n==0;};
    return gain(r.flags&TrackGain,r.disc) && gain(r.flags&AlbumGain,r.number) &&
        peak(r.flags&TrackPeak,r.durationMs) && peak(r.flags&AlbumPeak,r.count);
}
inline bool validLyrics(const Page &p)
{
    if(p.lyricsTrackId<=0 || p.lyricsState>2 || p.lyricsKind>4 || p.lyricsOrigin>4 ||
       p.total>4096 || p.lines.size()>MaxRows || p.lines.size()>p.total || !p.rows.empty()) return false;
    if(p.lyricsState!=2 && (p.total||!p.lines.empty()||p.lyricsKind||p.lyricsOrigin)) return false;
    if((p.lyricsState!=0)!= (p.lyricsRevision!=0)) return false;
    if(p.total && p.lyricsKind!=1 && p.lyricsKind!=2) return false;
    for(const auto &line:p.lines) if(!validText(line.text,LyricsLineMax) ||
       (p.lyricsKind==2?(line.timeMs<0||line.timeMs>86400000):line.timeMs!=-1)) return false;
    return true;
}
inline bool encodePage(const Page &p,std::string &out)
{
    if(p.kind<Tracks || p.kind>TrackHistoryBatch || p.status>5 || p.rows.size()>MaxRows ||
       (p.status && (!p.rows.empty()||!p.lines.empty()))) return false;
    if(p.kind!=Lyrics && !p.lines.empty()) return false;
    if(isExactTrack(p.kind) && (p.rows.size()>1 || (p.flags&16U))) return false;
    if(p.kind==TrackHistoryBatch&&(p.flags&16U))return false;
    detail::Writer w; w.u32(1); w.u32(p.kind); w.u32(p.status); w.u32(p.flags);
    w.u32(static_cast<std::uint32_t>(p.kind==Lyrics?p.lines.size():p.rows.size()));
    if(p.kind==Lyrics) {
        if(!validLyrics(p)) return false;
        w.u64(p.lyricsTrackId); w.u64(p.lyricsRevision);
        w.u32(p.lyricsState); w.u32(p.lyricsKind); w.u32(p.lyricsOrigin); w.u32(p.total);
        for(const auto &line:p.lines) {w.u32(static_cast<std::uint32_t>(line.timeMs));w.str(line.text);}
        out=w.finish(); return out.size()<=control::MaximumResponsePayloadBytes;
    }
    if(p.kind==Queue) {
        if(p.selected>p.total || p.rows.size()>p.total) return false;
        w.u64(p.queueRevision); w.u32(p.selected); w.u32(p.total);
    }
    for(const auto &r:p.rows) {
        if(!validRow(r) || (isSourceTrack(p.kind)?!validTrackSource(r):!r.relativePath.empty()) ||
            ((p.kind==TrackHistory||p.kind==TrackHistoryBatch)&&!validHistoryTrack(r)) ||
            (p.kind==TrackAudio?!validAudioGain(r):bool(r.flags&GainMask))) return false;
        w.u64(r.id); w.u64(r.durationMs); w.u64(r.count);
        w.u32(r.flags); w.u32(r.favorite);
        w.u32(static_cast<std::uint32_t>(r.disc));
        w.u32(static_cast<std::uint32_t>(r.number));
        w.u32(static_cast<std::uint32_t>(r.year));
        w.str(r.source); w.str(r.title); w.str(r.artist);
        w.str(r.album); w.str(r.albumArtist); w.str(r.genre);
        if(isSourceTrack(p.kind)) w.str(r.relativePath);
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
    if(p.kind==Lyrics) {
        if(!r.i64(p.lyricsTrackId)||p.lyricsTrackId!=q.lyricsTrackId||!r.u64(p.lyricsRevision)||
           !r.u32(p.lyricsState)||!r.u32(p.lyricsKind)||!r.u32(p.lyricsOrigin)||!r.u32(p.total)||
           count>(q.offset>=p.total?0U:p.total-q.offset)) return false;
        p.lines.resize(count);
        for(auto &line:p.lines) if(!r.i32(line.timeMs)||!r.str(line.text,LyricsLineMax)) return false;
        if(!r.end()||!validLyrics(p)) return false;
        out=std::move(p); return true;
    }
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
        if(isSourceTrack(p.kind) && (!r.str(row.relativePath,SourceMax) || !validTrackSource(row))) return false;
        if(isExactTrack(p.kind) && row.id!=q.trackId) return false;
        if((p.kind==TrackHistory||p.kind==TrackHistoryBatch) && !validHistoryTrack(row)) return false;
        if(p.kind==TrackAudio?!validAudioGain(row):bool(row.flags&GainMask)) return false;
    }
    if(isExactTrack(p.kind) && (count>1 || (p.flags&16U))) return false;
    if(p.kind==TrackHistoryBatch) {
        if(p.flags&16U)return false;
        auto at=q.trackIds.begin();
        for(const auto &row:p.rows) {
            at=std::find(at,q.trackIds.end(),row.id);
            if(at==q.trackIds.end())return false;
            ++at;
        }
    }
    if((q.flags&RandomAlbums) && (p.flags&16U)) return false;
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
