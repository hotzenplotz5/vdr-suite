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
    int64_t playlistId;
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
        std::array<MP3CatalogRowV1,vdrsuite::agent::music::MaxRows> rows{};
        uint32_t count=0, flags=0, status=5;
        enum Phase { Queued, Dispatching, Awaiting, Done } phase=Queued;
        Result result=Result::NativeRejected;
        uint64_t serial=0;
    };
    Admission Admit(int fd,const Request &request) {
        vdrsuite::agent::music::Query q;
        if(!vdrsuite::agent::music::decodeQuery(request.payload,q)) return Admission::Invalid;
        auto job=std::make_unique<Job>();
        job->fd=fd; job->request=request;
        auto &n=job->query;
        n.size=sizeof(n); n.kind=q.kind; n.flags=q.flags; n.limit=q.limit;
        n.offset=q.offset; n.playlistId=q.playlistId;
        auto copy=[](auto &dest,const std::string &s) { std::memcpy(dest,s.c_str(),s.size()+1); };
        copy(n.source,q.source); copy(n.artist,q.artist); copy(n.album,q.album);
        copy(n.albumArtist,q.albumArtist); copy(n.genre,q.genre); copy(n.search,q.search);
        std::lock_guard<std::mutex> guard(mutex_);
        if(job_) return Admission::Busy;
        job->serial=++serial_; job_=std::move(job); return Admission::Accepted;
    }
    // MainThreadHook only. Try-lock admission; no provider call while holding
    // the slot lock. Native service accepts asynchronously, never waits for SQL.
    void Dispatch(const Caller &call) {
        MP3CatalogQueryV1 q{};
        uint64_t serial=0;
        {
            std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
            if(!lock.owns_lock() || !job_ || job_->phase!=Job::Queued ||
               vdrsuite::agent::control::monotonicNowNanoseconds()>=job_->request.deadlineNanoseconds) return;
            job_->phase=Job::Dispatching; serial=job_->serial; q=job_->query;
        }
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
    // Native result callback, same VDR main thread. Copy bounded borrowed rows
    // before return; no SQL, string encoding, socket I/O or external callback.
    bool OnResult(const MP3CatalogResultV1 &r) {
        if(r.size!=sizeof(r)) return false;
        std::lock_guard<std::mutex> guard(mutex_);
        if(!job_ || job_->phase!=Job::Awaiting || r.requestId!=job_->query.requestId ||
           r.kind!=job_->query.kind) return false;
        if(r.status>5 || r.count>job_->query.limit || (r.count && !r.rows) ||
           (r.status && r.count)) {
            job_->status=5; job_->result=Result::NativeRejected;
        } else {
            job_->status=r.status; job_->flags=r.flags; job_->count=r.count;
            for(uint32_t i=0;i<r.count;++i) job_->rows[i]=r.rows[i];
            job_->result=r.status?Result::NativeRejected:Result::Success;
        }
        job_->phase=Job::Done; return true;
    }
    // Existing accept worker owns the socket and deadline. Never hold the slot
    // mutex across serialization or socket I/O.
    std::unique_ptr<Job> Take(bool stopping=false) {
        std::lock_guard<std::mutex> guard(mutex_);
        if(!job_) return {};
        if(stopping) job_->result=Result::ProviderUnavailable;
        else if(vdrsuite::agent::control::monotonicNowNanoseconds()>=job_->request.deadlineNanoseconds)
            job_->result=Result::DeadlineExpired;
        else if(job_->phase!=Job::Done) return {};
        return std::move(job_);
    }
    static bool Encode(const Job &job,std::string &payload) {
        vdrsuite::agent::music::Page p;
        p.kind=job.query.kind; p.status=job.status; p.flags=job.flags;
        auto bounded=[](const auto &field) {
            auto end=static_cast<const char *>(std::memchr(field,0,sizeof(field)));
            return end?std::string(field,end):std::string(field,sizeof(field));
        };
        for(uint32_t i=0;i<job.count;++i) {
            const auto &n=job.rows[i];
            vdrsuite::agent::music::Row r;
            r.id=n.id; r.durationMs=n.durationMs; r.count=n.count;
            r.flags=n.flags; r.favorite=n.favorite; r.disc=n.disc; r.number=n.number; r.year=n.year;
            r.source=bounded(n.source); r.title=bounded(n.title); r.artist=bounded(n.artist);
            r.album=bounded(n.album); r.albumArtist=bounded(n.albumArtist); r.genre=bounded(n.genre);
            // Do not forward the native filesystem/stream path or provider error.
            p.rows.push_back(std::move(r));
        }
        return vdrsuite::agent::music::encodePage(p,payload);
    }
private:
    std::mutex mutex_;
    std::unique_ptr<Job> job_;
    uint64_t serial_=0;
};
