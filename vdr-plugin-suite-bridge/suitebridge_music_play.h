// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "SuiteBridgeMusicPlayProtocol.h"
#include <stdint.h>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>

// Native service.h ABI at MP3 4b5a42ee37e1f98cabd593209fd486b5509c70cb.
// Opt-in AlbumAlias kind 4 reuses the same exact album fields.
struct MP3CatalogPlayV1 {
    uint32_t size, kind, enqueue, status;
    int64_t id;
    char source[4096], album[1024], albumArtist[1024];
    uint64_t requestId;
};
struct MP3CatalogPlayResultV1 {
    uint32_t size, status, count;
    uint64_t requestId;
    char error[256];
};

class SuiteBridgeMusicPlay {
public:
    using Request=vdrsuite::agent::control::Request;
    using Result=vdrsuite::agent::control::Result;
    using Caller=std::function<bool(const char *,void *)>;
    enum class Admission { Accepted, Invalid, Busy };
    struct Job {
        int fd=-1;
        Request request;
        MP3CatalogPlayV1 native{};
        vdrsuite::agent::music::PlayResult outcome;
        enum Phase { Queued, Dispatching, Awaiting, Done } phase=Queued;
        Result result=Result::InternalFailure;
        uint64_t serial=0;
    };
    Admission Admit(int fd,const Request &request) {
        vdrsuite::agent::music::Play p;
        if(!vdrsuite::agent::music::decodePlay(request.payload,p)) return Admission::Invalid;
        auto job=std::make_unique<Job>();
        job->fd=fd; job->request=request;
        auto &n=job->native;
        n.size=sizeof(n); n.kind=static_cast<uint32_t>(p.kind); n.enqueue=p.enqueue;
        n.id=p.id; n.status=5;
        auto copy=[](auto &dest,const std::string &s) { std::memcpy(dest,s.c_str(),s.size()+1); };
        copy(n.source,p.source); copy(n.album,p.album); copy(n.albumArtist,p.albumArtist);
        std::lock_guard<std::mutex> guard(mutex_);
        if(job_) return Admission::Busy;
        job->serial=++serial_; job_=std::move(job); return Admission::Accepted;
    }
    void Dispatch(const Caller &call) {
        MP3CatalogPlayV1 n{}; uint64_t serial=0;
        {
            std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
            if(!lock.owns_lock() || !job_ || job_->phase!=Job::Queued ||
               vdrsuite::agent::control::monotonicNowNanoseconds()>=job_->request.deadlineNanoseconds) return;
            job_->phase=Job::Dispatching; serial=job_->serial; n=job_->native;
        }
        const bool available=call("MP3-CatalogPlay-v1",&n);
        std::lock_guard<std::mutex> guard(mutex_);
        if(!job_ || job_->serial!=serial) return;
        if(available && n.size==sizeof(n) && n.status==0 && n.requestId) {
            job_->native.requestId=n.requestId; job_->phase=Job::Awaiting;
        } else {
            job_->outcome.status=available && n.size==sizeof(n) && n.status>0 && n.status<=5?n.status:5;
            job_->result=!available?Result::ProviderUnavailable:Result::NativeRejected;
            job_->phase=Job::Done;
        }
    }
    bool OnResult(const MP3CatalogPlayResultV1 &r) {
        if(r.size!=sizeof(r)) return false;
        std::lock_guard<std::mutex> guard(mutex_);
        if(!job_ || job_->phase!=Job::Awaiting || r.requestId!=job_->native.requestId) return false;
        const vdrsuite::agent::music::PlayResult outcome{r.status,r.count};
        if(!vdrsuite::agent::music::validPlayResult(outcome)) {
            job_->outcome={5,0}; job_->result=Result::InternalFailure;
        } else {
            job_->outcome=outcome;
            job_->result=r.status?Result::NativeRejected:Result::Success;
        }
        job_->phase=Job::Done; return true;
    }
    std::unique_ptr<Job> Take(bool stopping=false) {
        std::lock_guard<std::mutex> guard(mutex_);
        if(!job_) return {};
        if(stopping) job_->result=Result::ProviderUnavailable;
        else if(vdrsuite::agent::control::monotonicNowNanoseconds()>=job_->request.deadlineNanoseconds)
            job_->result=Result::DeadlineExpired;
        else if(job_->phase!=Job::Done) return {};
        // A dispatched play may still take effect after timeout. No replay.
        return std::move(job_);
    }
private:
    std::mutex mutex_;
    std::unique_ptr<Job> job_;
    uint64_t serial_=0;
};
