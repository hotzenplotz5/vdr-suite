// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "SuiteBridgeLocalControlTransport.h"
#include "OsdJsonCursor.h"

#include <atomic>
#include <chrono>
#include <mutex>
#include <functional>
#include <limits>
#include <optional>
#include <utility>

namespace vdrsuite::musicaddon {
namespace native=agent::music;

// Private provider state, never an authorization or public identifier.
enum Capability : std::uint32_t {
    PlaybackState=1, PlaybackControl=2, Events=4, LibraryEnabled=8,
    CatalogQuery=16, CatalogPlay=32, CatalogEdit=64, Artwork=128,
    ScanControl=256, FilteredAlbums=512, AlbumArtworkId=1024, AlbumSourceAlias=2048, AlbumAliasPlay=4096, QueuePage=8192, LyricsPage=16384, ExactTrackQuery=32768, TrackAudioQuery=65536, GroupGenre=131072, RandomAlbumSample=262144, TrackHistoryQuery=524288, TrackHistoryBatchQuery=1048576
};
struct Playback {
    std::uint32_t mode=0,scan=0;
    std::uint64_t sequence=0,queueRevision=0,libraryRevision=0;
    std::int64_t trackId=0;
    std::int32_t positionMs=0,durationMs=0,selected=0,count=0;
    bool loop=false,shuffle=false,stream=false;
    std::string title,artist;
};
struct Snapshot {
    std::uint32_t flags=0;
    std::optional<Playback> playback;
    bool supports(std::uint32_t required) const {
        return (flags&required)==required;
    }
};

// The private schema-1 producer emits a fixed ordered object. Reuse the
// existing bounded JSON cursor; reject incomplete/duplicate/extra fields.
// Do not derive a live playback clock from the last-change position.
inline bool decodeSnapshot(const std::string &body,Snapshot &out)
{
    if(body.size()>8192) return false;
    agent::osd_json::Cursor c(body);
    Snapshot s;
    auto u32=[&](std::uint32_t &value) {
        std::uint64_t n=0;
        if(!c.unsignedInteger(n) || n>std::numeric_limits<std::uint32_t>::max()) return false;
        value=static_cast<std::uint32_t>(n); return true;
    };
    auto i32=[&](std::int32_t &value) {
        std::int64_t n=0;
        if(!c.signedInteger(n) || n<std::numeric_limits<std::int32_t>::min() ||
           n>std::numeric_limits<std::int32_t>::max()) return false;
        value=static_cast<std::int32_t>(n); return true;
    };
    auto flag=[&](bool &value) {
        std::uint32_t n=0;
        if(!u32(n) || n>1) return false;
        value=n==1; return true;
    };
    auto key=[&](const char *name) { return c.consume(',') && c.key(name); };
    std::uint32_t schema=0;
    if(!c.consume('{') || !c.key("schema") || !u32(schema) || schema!=1 ||
       !key("flags") || !u32(s.flags) || !key("playback")) return false;
    if(!s.supports(PlaybackState)) {
        // Cursor has no null reader; the fixed private producer emits exactly
        // this bounded suffix. Do not accept playback without its capability.
        const std::string expected="{\"schema\":1,\"flags\":"+std::to_string(s.flags)+",\"playback\":null}";
        if(body!=expected) return false;
        out=std::move(s); return true;
    }
    Playback p;
    if(!c.consume('{') || !c.key("mode") || !u32(p.mode) || p.mode>3 ||
       !key("sequence") || !c.unsignedInteger(p.sequence) ||
       !key("queueRevision") || !c.unsignedInteger(p.queueRevision) ||
       !key("libraryRevision") || !c.unsignedInteger(p.libraryRevision) ||
       !key("trackId") || !c.signedInteger(p.trackId) || p.trackId<0 ||
       !key("positionMs") || !i32(p.positionMs) ||
       !key("durationMs") || !i32(p.durationMs) ||
       !key("selected") || !i32(p.selected) ||
       !key("count") || !i32(p.count) ||
       !key("loop") || !flag(p.loop) || !key("shuffle") || !flag(p.shuffle) ||
       !key("stream") || !flag(p.stream) || !key("scan") || !u32(p.scan) || p.scan>4 ||
       !key("title") || !c.string(p.title,768) ||
       !key("artist") || !c.string(p.artist,768) ||
       !c.consume('}') || !c.consume('}') || !c.finished()) return false;
    s.playback=std::move(p); out=std::move(s); return true;
}

enum class SnapshotStatus { Ready,Unavailable,Failed };
struct SnapshotRead {
    SnapshotStatus status=SnapshotStatus::Failed;
    std::optional<Snapshot> snapshot;
    // Captured before the read; if a newer hint arrives, reread. The hint is
    // not the provider sequence and reconnect may reset provider revisions.
    std::uint64_t hintRevision=0;
};

// One runtime per existing local BackendRuntimeContext. No implicit network
// call or subscription on construction. The Core owner must supply current
// backend/actor/add-on authorization before invoking these private methods.
// No DB, scanner, player, persistent cache or permission decision here.
class MusicRuntime final {
public:
    MusicRuntime(std::string backendId,agent::SuiteBridgeLocalControlTransportConfig config)
        :backendId_(std::move(backendId)),transport_(std::move(config)) {}
    ~MusicRuntime() { stopEvents(); }
    MusicRuntime(const MusicRuntime&)=delete;
    MusicRuntime& operator=(const MusicRuntime&)=delete;
    const std::string &backendId() const { return backendId_; }

    SnapshotRead snapshot() {
        SnapshotRead read;
        read.hintRevision=hintRevision();
        const auto catalogHint=catalogHintRevision();
        auto reply=transport_.readMusicSnapshot();
        if(!reply.transportSucceeded()) {
            invalidateMetadataSnapshot();
            if(reply.transportStatus==agent::SuiteBridgeTransportStatus::Unavailable ||
               reply.diagnostic=="provider_unavailable") read.status=SnapshotStatus::Unavailable;
            return read;
        }
        Snapshot decoded;
        if(reply.replyCode!=900 || !decodeSnapshot(reply.payload,decoded)) {
            invalidateMetadataSnapshot();
            return read;
        }
        read.status=SnapshotStatus::Ready; read.snapshot=std::move(decoded);
        {
            std::lock_guard<std::mutex> guard(metadataMutex_);
            if(catalogHint==catalogHintRevision()) {
                metadataSnapshot_=read;
                metadataCatalogHint_=catalogHint;
                metadataReadAt_=std::chrono::steady_clock::now();
            }
        }
        return read;
    }

    // Catalog and artwork need provider capabilities, not a fresh playback
    // clock for every image. Reuse the native snapshot within the same
    // event revision and a short bounded burst; mutations and playback
    // still take a fresh snapshot through the original path.
    SnapshotRead metadataSnapshot() {
        {
            std::lock_guard<std::mutex> guard(metadataMutex_);
            if(metadataSnapshot_ && metadataCatalogHint_==catalogHintRevision() &&
               std::chrono::steady_clock::now()-metadataReadAt_<std::chrono::seconds(5))
                return *metadataSnapshot_;
        }
        return snapshot();
    }

    agent::SuiteBridgeCommandReply catalog(const native::Query &q,native::Page &page) {
        page={}; return transport_.queryMusicCatalog(q,page);
    }
    // Internal source evidence for the existing media owner; never a public path.
    agent::SuiteBridgeCommandReply resolveTrackSource(std::int64_t trackId,native::Page &page,bool audioMetadata=false) {
        native::Query q; q.kind=audioMetadata?native::TrackAudio:native::TrackSource; q.trackId=trackId; q.limit=1;
        return catalog(q,page);
    }
    agent::SuiteBridgeCommandReply control(const native::Control &c,native::ControlStatus &status) {
        return transport_.controlMusicPlayback(c,status);
    }
    agent::SuiteBridgeCommandReply play(const native::Play &p,native::PlayResult &result) {
        return transport_.playMusicCatalog(p,result);
    }
    agent::SuiteBridgeCommandReply artwork(std::int64_t trackId,native::ArtworkResult &result) {
        return transport_.readMusicArtwork(trackId,result);
    }
    agent::SuiteBridgeCommandReply edit(const native::Edit &e,native::CatalogStatus &status) {
        return transport_.editMusicCatalog(e,status);
    }
    agent::SuiteBridgeCommandReply scan(native::ScanAction action,native::CatalogStatus &status) {
        return transport_.scanMusicCatalog(action,status);
    }

    // Explicit lifecycle only. Callback must enqueue/wake the existing Core
    // owner, not perform I/O, publish directly or reenter stopEvents().
    bool startEvents(std::function<void()> notify) {
        if(!notify) return false;
        return transport_.startDetailedMusicEvents([this,notify=std::move(notify)](bool catalogMayHaveChanged) {
            if(catalogMayHaveChanged)++catalogHintRevision_;
            ++hintRevision_;
            notify();
        });
    }
    void stopEvents() { transport_.stopMusicEvents(); invalidateMetadataSnapshot(); }
    std::uint64_t hintRevision() const { return hintRevision_.load(); }
    std::uint64_t catalogHintRevision() const { return catalogHintRevision_.load(); }

private:
    void invalidateMetadataSnapshot() {
        std::lock_guard<std::mutex> guard(metadataMutex_);
        metadataSnapshot_.reset();
    }
    std::mutex metadataMutex_;
    std::optional<SnapshotRead> metadataSnapshot_;
    std::uint64_t metadataCatalogHint_=0;
    std::chrono::steady_clock::time_point metadataReadAt_{};
    std::string backendId_;
    std::atomic<std::uint64_t> hintRevision_{0},catalogHintRevision_{0};
    // Dedicated instance of the existing transport because status/HbbTV
    // already own their subscription streams. Same socket, no new server.
    agent::SuiteBridgeLocalControlTransport transport_;
};
}
