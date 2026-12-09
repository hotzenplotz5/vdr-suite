// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "SuiteBridgeMusicCatalogProtocol.h"
#include <stdint.h>
#include <array>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>

// Native ABI mirror, vdr-plugin-mp3 service.h at ce53b85e25c96a37497e807fc854fc183c192d61.
// Opt-in album source aliases use the existing flags/source fields; no layout change.
// No link dependency on the optional provider.
struct MP3CatalogQueryV1 {
    uint32_t size, kind, flags, limit, offset;
    union { int64_t playlistId; int64_t trackId; };
    char source[4096], artist[1024], album[1024], albumArtist[1024], genre[1024], search[1024];
    uint64_t requestId;
    uint32_t status;
};
struct MP3CatalogRowV1 {
    int64_t id, durationMs, count;
    uint32_t flags, favorite;
    int32_t disc, number, year;
    char source[4096], path[4096], title[1024], artist[1024], album[1024], albumArtist[1024], genre[1024];
};
struct MP3CatalogResultV1 {
    uint32_t size, kind, status, flags, count;
    uint64_t requestId;
    const MP3CatalogRowV1 *rows;
    char error[256];
};

// Optional metadata-only read service. Same bounded provider worker.
struct MP3CatalogHistoryBatchV1 {
    uint32_t size,count;
    int64_t trackIds[12];
    uint64_t requestId;
    uint32_t status;
};
struct MP3CatalogReadTakeV1 {
    uint32_t size, capacity, ready;
    uint64_t requestId;
    MP3CatalogResultV1 result;
    MP3CatalogRowV1 *rows;
};
struct MP3CatalogReadCancelV1 {
    uint32_t size;
    uint64_t requestId;
};

// Queue read ABI from MP3 462158d9529d482f86dc59d5070a4992e7e06284.
struct MP3QueueRowV1 {
    int64_t trackId;
    uint32_t position;
    char title[256],artist[256],album[256];
};
struct MP3QueuePageV1 {
    uint32_t size,offset,limit,status;
    uint64_t revision;
    uint32_t selected,total,count;
    MP3QueueRowV1 rows[12];
};

// Current-track lyrics ABI from MP3 bafab98dacc9f00a926089e2ab8a5113ff1fa267.
struct MP3LyricsLineV1 { int32_t timeMs; char text[8193]; };
struct MP3LyricsPageV1 {
    uint32_t size,offset,limit,status;
    int64_t trackId;
    uint64_t revision;
    uint32_t state,kind,origin,total,count;
    MP3LyricsLineV1 lines[12];
};

class SuiteBridgeMusicCatalog {
public:
    using Request = vdrsuite::agent::control::Request;
    using Result = vdrsuite::agent::control::Result;
    using Caller = std::function<bool(const char *,void *)>;
    enum class Admission { Accepted, Invalid, Busy };
    struct Job {
        int fd=-1;
        Request request;
        MP3CatalogQueryV1 query{};
        MP3CatalogHistoryBatchV1 history{};
        MP3QueuePageV1 queue{};
        std::int64_t lyricsTrackId=0;
        std::unique_ptr<MP3LyricsPageV1> lyrics;
        std::array<MP3CatalogRowV1,vdrsuite::agent::music::MaxRows> rows{};
        uint32_t count=0, flags=0, status=5;
        enum Phase { Queued, Dispatching, Awaiting, DirectQueued, DirectAwaiting, Done } phase=Queued;
        Result result=Result::NativeRejected;
        uint64_t serial=0;
        bool directFailed=false;
    };
    Admission Admit(int fd,const Request &request,bool directReads=false) {
        vdrsuite::agent::music::Query q;
        if(!vdrsuite::agent::music::decodeQuery(request.payload,q)) return Admission::Invalid;
        if(q.kind==vdrsuite::agent::music::TrackHistoryBatch&&!directReads)return Admission::Invalid;
        auto job=std::make_unique<Job>();
        job->fd=fd; job->request=request;
        auto &n=job->query;
        n.size=sizeof(n); n.kind=q.kind; n.flags=q.flags; n.limit=q.limit;
        n.offset=q.offset;
        if(vdrsuite::agent::music::isExactTrack(q.kind)) n.trackId=q.trackId; else n.playlistId=q.playlistId;
        job->lyricsTrackId=q.lyricsTrackId;
        if(q.kind==vdrsuite::agent::music::TrackHistoryBatch) {
            job->history.size=sizeof(job->history);job->history.count=q.limit;
            std::copy(q.trackIds.begin(),q.trackIds.end(),job->history.trackIds);
        }
        auto copy=[](auto &dest,const std::string &s) { std::memcpy(dest,s.c_str(),s.size()+1); };
        copy(n.source,q.source); copy(n.artist,q.artist); copy(n.album,q.album);
        copy(n.albumArtist,q.albumArtist); copy(n.genre,q.genre); copy(n.search,q.search);
        std::lock_guard<std::mutex> guard(mutex_);
        if(job_) return Admission::Busy;
        if(directReads && ((q.kind>=vdrsuite::agent::music::Tracks && q.kind<=vdrsuite::agent::music::Playlists) || vdrsuite::agent::music::isSourceTrack(q.kind) || q.kind==vdrsuite::agent::music::TrackHistory || q.kind==vdrsuite::agent::music::TrackHistoryBatch)) job->phase=Job::DirectQueued;
        job->serial=++serial_; job_=std::move(job); return Admission::Accepted;
    }
    // MainThreadHook only. Try-lock admission; no provider call while holding
    // the slot lock. Native service accepts asynchronously, never waits for SQL.
    void Dispatch(const Caller &call) {
        MP3CatalogQueryV1 q{};
        uint64_t serial=0;
        std::int64_t lyricsTrackId=0;
        {
            std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
            if(!lock.owns_lock() || !job_ || job_->phase!=Job::Queued ||
               vdrsuite::agent::control::monotonicNowNanoseconds()>=job_->request.deadlineNanoseconds) return;
            job_->phase=Job::Dispatching; serial=job_->serial; q=job_->query;
            lyricsTrackId=job_->lyricsTrackId;
        }
        if(q.kind==vdrsuite::agent::music::Lyrics) {
            auto page=std::make_unique<MP3LyricsPageV1>();
            page->size=sizeof(*page); page->offset=q.offset; page->limit=q.limit;
            page->trackId=lyricsTrackId; page->status=5;
            const bool available=call("MP3-LyricsPage-v1",page.get());
            std::lock_guard<std::mutex> guard(mutex_);
            if(!job_ || job_->serial!=serial) return;
            if(available && page->size==sizeof(*page) && page->status<=5 &&
               page->trackId==lyricsTrackId && page->offset==q.offset && page->limit==q.limit &&
               page->count<=q.limit && page->count<=(q.offset>=page->total?0U:page->total-q.offset) &&
               (!page->status||!page->count)) {
                job_->status=page->status; job_->result=page->status?Result::NativeRejected:Result::Success;
                job_->lyrics=std::move(page);
            } else {
                job_->status=5; job_->result=available?Result::InternalFailure:Result::ProviderUnavailable;
            }
            job_->phase=Job::Done; return;
        }
        if(q.kind==vdrsuite::agent::music::Queue) {
            MP3QueuePageV1 page{};
            page.size=sizeof(page); page.offset=q.offset; page.limit=q.limit; page.status=5;
            const bool available=call("MP3-QueuePage-v1",&page);
            std::lock_guard<std::mutex> guard(mutex_);
            if(!job_ || job_->serial!=serial) return;
            if(available && page.size==sizeof(page) && page.status<=5 &&
               page.offset==q.offset && page.limit==q.limit && page.count<=q.limit &&
               page.selected<=page.total && page.count<=(q.offset>=page.total?0U:page.total-q.offset) &&
               (!page.status||!page.count)) {
                job_->queue=page; job_->status=page.status;
                job_->result=page.status?Result::NativeRejected:Result::Success;
            } else {
                job_->status=5;
                job_->result=available?Result::InternalFailure:Result::ProviderUnavailable;
            }
            job_->phase=Job::Done;
            return;
        }
        // Native kind 6 is exact track; private kind 6 remains queue pages.
        if(q.kind==vdrsuite::agent::music::TrackSource) q.kind=6;
        else if(q.kind==vdrsuite::agent::music::TrackAudio) q.kind=7;
        else if(q.kind==vdrsuite::agent::music::TrackHistory) q.kind=8;
        const bool available=call("MP3-CatalogQuery-v1",&q);
        std::lock_guard<std::mutex> guard(mutex_);
        if(!job_ || job_->serial!=serial) return;
        if(available && q.size==sizeof(q) && q.status==0 && q.requestId) {
            job_->query.requestId=q.requestId; job_->phase=Job::Awaiting;
        } else {
            job_->status=available && q.size==sizeof(q) && q.status>0 && q.status<=5?q.status:5;
            job_->result=available?Result::NativeRejected:Result::ProviderUnavailable;
            job_->phase=Job::Done;
        }
    }
    // Only the existing socket accept worker calls this method and Take().
    // No DB work or waiting for the native QueryWorker here. The old
    // main-thread dispatcher cannot claim a direct job.
    bool DirectPending() {
        std::lock_guard<std::mutex> guard(mutex_);
        return job_&&(job_->phase==Job::DirectQueued||job_->phase==Job::DirectAwaiting);
    }
    void DispatchReadOnly(const Caller &call) {
        if(!call) return;
        Job *job=nullptr;
        Job::Phase phase=Job::Done;
        {
            std::lock_guard<std::mutex> guard(mutex_);
            if(!job_ || vdrsuite::agent::control::monotonicNowNanoseconds()>=job_->request.deadlineNanoseconds) return;
            phase=job_->phase;
            if(phase!=Job::DirectQueued && phase!=Job::DirectAwaiting) return;
            job=job_.get();
        }
        if(phase==Job::DirectQueued) {
            auto q=job->query;
            const bool source=vdrsuite::agent::music::isSourceTrack(q.kind);
            if(q.kind==vdrsuite::agent::music::TrackSource) q.kind=6;
            else if(q.kind==vdrsuite::agent::music::TrackAudio) q.kind=7;
            else if(q.kind==vdrsuite::agent::music::TrackHistory) q.kind=8;
            const bool batch=q.kind==vdrsuite::agent::music::TrackHistoryBatch;
            bool available=false;
            if(batch) {
                auto history=job->history;
                available=call("MP3-CatalogHistoryReadSubmit-v1",&history);
                q.status=history.size==sizeof(history)&&history.count==job->history.count?history.status:5;
                q.requestId=history.requestId;
            } else available=call(source?"MP3-CatalogSourceReadSubmit-v1":"MP3-CatalogReadSubmit-v1",&q);
            std::lock_guard<std::mutex> guard(mutex_);
            if(batch&&!available) {
                job->status=2;job->result=Result::NativeRejected;job->phase=Job::Done;return;
            }
            if(!available) { job->phase=Job::Queued; return; }
            if(q.size==sizeof(q) && q.status==0 && q.requestId) {
                job->query.requestId=q.requestId;
                job->phase=Job::DirectAwaiting;
            } else {
                job->status=q.size==sizeof(q) && q.status>0 && q.status<=5?q.status:5;
                job->result=Result::NativeRejected;
                job->phase=Job::Done;
            }
            return;
        }
        MP3CatalogReadTakeV1 read{};
        read.size=sizeof(read); read.capacity=static_cast<uint32_t>(job->rows.size());
        read.requestId=job->query.requestId; read.rows=job->rows.data();
        const bool available=call("MP3-CatalogReadTake-v1",&read);
        std::lock_guard<std::mutex> guard(mutex_);
        const bool shape=available && read.size==sizeof(read) &&
            read.requestId==job->query.requestId && read.rows==job->rows.data() &&
            read.capacity==job->rows.size();
        if(shape && read.ready==0) return;
        if(shape && read.ready==1 && read.result.size==sizeof(read.result) &&
            (!read.result.count || read.result.rows==job->rows.data()) &&
            CompleteResultLocked(read.result)) return;
        // Leave the outstanding ID available for the accept worker to cancel.
        job->status=5; job->result=Result::InternalFailure;
        job->phase=Job::DirectAwaiting;
        job->directFailed=true;
    }
    static void CancelReadOnly(const Job &job,const Caller &call) {
        if(!call || job.phase!=Job::DirectAwaiting || !job.query.requestId) return;
        MP3CatalogReadCancelV1 cancel{};
        cancel.size=sizeof(cancel); cancel.requestId=job.query.requestId;
        call("MP3-CatalogReadCancel-v1",&cancel);
    }
    // Native result callback, same VDR main thread. Copy bounded borrowed rows
    // before return; no SQL, string encoding, socket I/O or external callback.
    bool OnResult(const MP3CatalogResultV1 &r) {
        if(r.size!=sizeof(r)) return false;
        std::lock_guard<std::mutex> guard(mutex_);
        if(!job_ || job_->phase!=Job::Awaiting) return false;
        return CompleteResultLocked(r);
    }
private:
    bool CompleteResultLocked(const MP3CatalogResultV1 &r) {
        if(!job_ || r.requestId!=job_->query.requestId ||
           r.kind!=(job_->query.kind==vdrsuite::agent::music::TrackSource?6U:
                    job_->query.kind==vdrsuite::agent::music::TrackAudio?7U:
                    job_->query.kind==vdrsuite::agent::music::TrackHistory?8U:
                    job_->query.kind==vdrsuite::agent::music::TrackHistoryBatch?9U:job_->query.kind)) return false;
        if(r.status>5 || r.count>job_->query.limit || (r.count && !r.rows) ||
           (r.status && r.count) ||
           (vdrsuite::agent::music::isExactTrack(job_->query.kind) && r.count &&
             r.rows[0].id!=job_->query.trackId)) {
            job_->status=5; job_->result=Result::NativeRejected;
        } else {
            job_->status=r.status; job_->flags=r.flags; job_->count=r.count;
            for(uint32_t i=0;i<r.count;++i) job_->rows[i]=r.rows[i];
            job_->result=r.status?Result::NativeRejected:Result::Success;
        }
        job_->phase=Job::Done; return true;
    }
public:
    // Existing accept worker owns the socket and deadline. Never hold the slot
    // mutex across serialization or socket I/O.
    std::unique_ptr<Job> Take(bool stopping=false) {
        std::lock_guard<std::mutex> guard(mutex_);
        if(!job_) return {};
        if(stopping) job_->result=Result::ProviderUnavailable;
        else if(vdrsuite::agent::control::monotonicNowNanoseconds()>=job_->request.deadlineNanoseconds)
            job_->result=Result::DeadlineExpired;
        else if(job_->phase!=Job::Done && !job_->directFailed) return {};
        return std::move(job_);
    }
    static bool Encode(const Job &job,std::string &payload) {
        vdrsuite::agent::music::Page p;
        p.kind=job.query.kind; p.status=job.status; p.flags=job.flags;
        auto bounded=[](const auto &field) {
            auto end=static_cast<const char *>(std::memchr(field,0,sizeof(field)));
            return end?std::string(field,end):std::string(field,sizeof(field));
        };
        if(p.kind==vdrsuite::agent::music::Lyrics) {
            p.lyricsTrackId=job.lyricsTrackId;
            if(job.lyrics && !p.status) {
                const auto &q=*job.lyrics;
                p.lyricsRevision=q.revision; p.lyricsState=q.state;
                p.lyricsKind=q.kind; p.lyricsOrigin=q.origin; p.total=q.total;
                if(q.offset<q.total && q.count<q.total-q.offset) p.flags|=16;
                for(uint32_t i=0;i<q.count;++i)
                    p.lines.push_back({q.lines[i].timeMs,bounded(q.lines[i].text)});
            }
            return vdrsuite::agent::music::encodePage(p,payload);
        }
        if(p.kind==vdrsuite::agent::music::Queue) {
            const auto &q=job.queue;
            p.queueRevision=q.revision; p.selected=q.selected; p.total=q.total;
            if(!p.status && q.offset<q.total && q.count<q.total-q.offset) p.flags|=16;
            for(uint32_t i=0;i<q.count;++i) {
                const auto &n=q.rows[i];
                if(n.position!=q.offset+i+1 || n.position>2147483647U) return false;
                vdrsuite::agent::music::Row r;
                r.id=n.trackId; r.number=static_cast<int32_t>(n.position);
                r.title=bounded(n.title); r.artist=bounded(n.artist); r.album=bounded(n.album);
                p.rows.push_back(std::move(r));
            }
            return vdrsuite::agent::music::encodePage(p,payload);
        }
        for(uint32_t i=0;i<job.count;++i) {
            const auto &n=job.rows[i];
            vdrsuite::agent::music::Row r;
            r.id=n.id; r.durationMs=n.durationMs; r.count=n.count;
            r.flags=n.flags; r.favorite=n.favorite; r.disc=n.disc; r.number=n.number; r.year=n.year;
            r.source=bounded(n.source); r.title=bounded(n.title); r.artist=bounded(n.artist);
            r.album=bounded(n.album); r.albumArtist=bounded(n.albumArtist); r.genre=bounded(n.genre);
            // Only the explicit private source lookup carries a relative path.
            // Legacy catalog rows never forward native paths or provider errors.
            if(vdrsuite::agent::music::isSourceTrack(p.kind)) {
                if(r.flags&vdrsuite::agent::music::LocalSource) r.relativePath=bounded(n.path);
                else r.source.clear();
            } else if((p.kind==vdrsuite::agent::music::TrackHistory||p.kind==vdrsuite::agent::music::TrackHistoryBatch) && n.path[0]) return false;
            p.rows.push_back(std::move(r));
        }
        return vdrsuite::agent::music::encodePage(p,payload);
    }
private:
    std::mutex mutex_;
    std::unique_ptr<Job> job_;
    uint64_t serial_=0;
};
