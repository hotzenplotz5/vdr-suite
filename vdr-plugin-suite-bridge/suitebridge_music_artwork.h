// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "SuiteBridgeMusicArtworkProtocol.h"
#include <stdint.h>
#include <functional>
#include <memory>
#include <mutex>

// Native service.h ABI at MP3 9e84f05a35a3fad755007648c66959285196fd18.
struct MP3CatalogArtworkV1 {
    uint32_t size,status;
    int64_t trackId;
    uint64_t requestId;
};
struct MP3CatalogArtworkResultV1 {
    uint32_t size,status,bytes;
    int64_t trackId;
    uint64_t requestId;
    const unsigned char *png;
};

class SuiteBridgeMusicArtwork {
public:
    using Request=vdrsuite::agent::control::Request;
    using Result=vdrsuite::agent::control::Result;
    using Caller=std::function<bool(const char *,void *)>;
    enum class Admission { Accepted, Invalid, Busy };
    struct Job {
        int fd=-1;
        Request request;
        MP3CatalogArtworkV1 native{};
        vdrsuite::agent::music::ArtworkResult outcome;
        enum Phase { Queued, Dispatching, Awaiting, Done } phase=Queued;
        Result result=Result::InternalFailure;
        uint64_t serial=0;
        std::size_t offset=0;
    };
    Admission Admit(int fd,const Request &request) {
        std::int64_t id=0;
        if(!vdrsuite::agent::music::decodeArtworkRequest(request.payload,id)) return Admission::Invalid;
        auto job=std::make_unique<Job>();
        job->fd=fd; job->request=request;
        job->native={sizeof(MP3CatalogArtworkV1),5,id,0};
        job->outcome.trackId=id;
        // Allocate on socket worker, not during the borrowed native callback.
        job->outcome.png.reserve(vdrsuite::agent::music::MaxArtworkBytes);
        std::lock_guard<std::mutex> guard(mutex_);
        if(job_) return Admission::Busy;
        job->serial=++serial_; job_=std::move(job); return Admission::Accepted;
    }
    void Dispatch(const Caller &call) {
        MP3CatalogArtworkV1 n{}; uint64_t serial=0;
        {
            std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
            if(!lock.owns_lock() || !job_ || job_->phase!=Job::Queued ||
               vdrsuite::agent::control::monotonicNowNanoseconds()>=job_->request.deadlineNanoseconds) return;
            job_->phase=Job::Dispatching; serial=job_->serial; n=job_->native;
        }
        const bool available=call("MP3-CatalogArtwork-v1",&n);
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
    bool OnResult(const MP3CatalogArtworkResultV1 &r) {
        if(r.size!=sizeof(r)) return false;
        std::lock_guard<std::mutex> guard(mutex_);
        if(!job_ || job_->phase!=Job::Awaiting || r.requestId!=job_->native.requestId ||
           r.trackId!=job_->native.trackId) return false;
        const char *png=reinterpret_cast<const char *>(r.png);
        if(r.status>5 || (r.status && r.bytes) || (r.bytes &&
            !vdrsuite::agent::music::validArtworkHeader(png,r.bytes))) {
            job_->result=Result::InternalFailure;
        } else {
            job_->outcome.status=r.status;
            if(r.bytes) job_->outcome.png.assign(png,r.bytes);
            job_->result=r.status?Result::NativeRejected:Result::Success;
        }
        // Borrowed bytes copied; no conversion, filesystem or socket I/O here.
        job_->phase=Job::Done; return true;
    }
    std::unique_ptr<Job> Take(bool stopping=false) {
        std::lock_guard<std::mutex> guard(mutex_);
        if(!job_) return {};
        if(stopping) job_->result=Result::ProviderUnavailable;
        else if(vdrsuite::agent::control::monotonicNowNanoseconds()>=job_->request.deadlineNanoseconds)
            job_->result=Result::DeadlineExpired;
        else if(job_->phase!=Job::Done) return {};
        return std::move(job_);
    }
private:
    std::mutex mutex_;
    std::unique_ptr<Job> job_;
    uint64_t serial_=0;
};
