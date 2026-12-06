// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "SuiteBridgeMusicCatalogProtocol.h"
#include <algorithm>
#include <cstring>

namespace vdrsuite::agent::music {
// Same maximum as native music-artwork.h; never enlarge the shared frame.
constexpr std::size_t MaxArtworkBytes=8U*1024U*1024U;
constexpr std::size_t ArtworkChunkBytes=64U*1024U;
constexpr std::size_t ArtworkHeaderBytes=24;
static_assert(ArtworkChunkBytes+ArtworkHeaderBytes<control::MaximumResponsePayloadBytes);
struct ArtworkResult {
    std::int64_t trackId=0;
    std::uint32_t status=5;
    std::string png;
};
inline bool validArtworkHeader(const char *p,std::size_t size)
{
    if(!p || size<24 || size>MaxArtworkBytes ||
       std::memcmp(p,"\x89PNG\r\n\x1a\n",8) ||
       std::memcmp(p+8,"\0\0\0\x0dIHDR",8)) return false;
    const auto *b=reinterpret_cast<const unsigned char *>(p);
    auto u32=[b](std::size_t i) {
        return (std::uint32_t(b[i])<<24)|(std::uint32_t(b[i+1])<<16)|
               (std::uint32_t(b[i+2])<<8)|std::uint32_t(b[i+3]);
    };
    return u32(16)>0 && u32(16)<=512 && u32(20)>0 && u32(20)<=512;
}
inline bool encodeArtworkRequest(std::int64_t id,std::string &out)
{
    if(id<=0) return false;
    detail::Writer w; w.u32(1); w.u64(id); out=w.finish(); return true;
}
inline bool decodeArtworkRequest(const std::string &in,std::int64_t &id)
{
    if(in.size()!=12) return false;
    detail::Reader r(in); std::uint32_t version=0; std::int64_t n=0;
    if(!r.u32(version) || version!=1 || !r.i64(n) || n<=0 || !r.end()) return false;
    id=n; return true;
}
inline bool encodeArtworkChunk(const ArtworkResult &r,std::size_t offset,std::string &out)
{
    const auto total=r.png.size();
    if(r.trackId<=0 || r.status>5 || total>MaxArtworkBytes ||
       (r.status && total) || offset>total || (total && offset==total)) return false;
    detail::Writer w; w.u32(1); w.u32(r.status); w.u64(r.trackId);
    w.u32(static_cast<std::uint32_t>(total)); w.u32(static_cast<std::uint32_t>(offset));
    out=w.finish(); out.append(r.png,offset,std::min(ArtworkChunkBytes,total-offset)); return true;
}
// One ordered stream, one native identity. No partial image escapes on error.
class ArtworkAssembly {
public:
    explicit ArtworkAssembly(std::int64_t id):id_(id) {}
    bool Append(const control::Response &response) {
        if(done_ || response.payload.size()<ArtworkHeaderBytes ||
           response.payload.size()>ArtworkHeaderBytes+ArtworkChunkBytes) return false;
        detail::Reader r(response.payload);
        std::uint32_t version=0,status=0,total=0,offset=0; std::int64_t id=0;
        if(!r.u32(version) || version!=1 || !r.u32(status) || status>5 ||
           !r.i64(id) || id!=id_ || !r.u32(total) || total>MaxArtworkBytes ||
           !r.u32(offset) || offset!=image_.png.size() || offset>total ||
           (status && total)) return false;
        if(status==0 ? response.result!=control::Result::Success || response.replyCode!=900 :
                       response.result!=control::Result::NativeRejected || response.replyCode!=451) return false;
        const auto count=response.payload.size()-ArtworkHeaderBytes;
        if(count!=std::min<std::size_t>(ArtworkChunkBytes,total-offset) ||
           (total && !count)) return false;
        if(!started_) {
            if(total && !validArtworkHeader(response.payload.data()+ArtworkHeaderBytes,count)) return false;
            image_.trackId=id; image_.status=status; total_=total;
            image_.png.reserve(total); started_=true;
        } else if(status!=image_.status || total!=total_) return false;
        image_.png.append(response.payload,ArtworkHeaderBytes,count);
        done_=image_.png.size()==total_;
        return true;
    }
    bool Done() const { return done_; }
    ArtworkResult Take() { return done_?std::move(image_):ArtworkResult{}; }
private:
    std::int64_t id_;
    std::size_t total_=0;
    bool started_=false,done_=false;
    ArtworkResult image_;
};
}
