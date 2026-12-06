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

struct MP3CatalogArtworkReadTakeV1 {
    uint32_t size, capacity, ready, status, bytes;
    int64_t trackId;
    uint64_t requestId;
    unsigned char *png;
};
struct MP3CatalogArtworkReadCancelV1 {
    uint32_t size;
    uint64_t requestId;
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
        enum Phase { Queued, Dispatching, Awaiting, DirectQueued, DirectAwaiting, Done } phase=Queued;
        Result result=Result::InternalFailure;
        uint64_t serial=0,admittedNs=0,submittedNs=0,readyNs=0;
        std::size_t offset=0;
        bool directFailed=false;
    };
    Admission Admit(int fd,const Request &request,bool directReads=false) {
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
        if(directReads) job->phase=Job::DirectQueued;
        job->admittedNs=vdrsuite::agent::control::monotonicNowNanoseconds();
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
    // Only the socket worker advances direct jobs; native callback cannot
    // consume a direct completion. Legacy providers retain their old path.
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
            auto n=job->native;
            const bool available=call("MP3-CatalogArtworkReadSubmit-v1",&n);
            std::lock_guard<std::mutex> guard(mutex_);
            if(!available) { job->phase=Job::Queued; return; }
            if(n.size==sizeof(n) && n.status==0 && n.requestId) {
                job->native.requestId=n.requestId;
                job->submittedNs=vdrsuite::agent::control::monotonicNowNanoseconds();
                // Writable storage allocated once on the socket worker.
                job->outcome.png.resize(vdrsuite::agent::music::MaxArtworkBytes);
                job->phase=Job::DirectAwaiting;
            } else {
                job->outcome.status=n.size==sizeof(n)&&n.status>0&&n.status<=5?n.status:5;
                job->result=Result::NativeRejected;job->phase=Job::Done;
            }
            return;
        }
        MP3CatalogArtworkReadTakeV1 n{};
        n.size=sizeof(n);n.capacity=static_cast<uint32_t>(job->outcome.png.size());
        n.trackId=job->native.trackId;n.requestId=job->native.requestId;
        n.png=reinterpret_cast<unsigned char *>(&job->outcome.png[0]);
        const bool available=call("MP3-CatalogArtworkReadTake-v1",&n);
        std::lock_guard<std::mutex> guard(mutex_);
        const bool shape=available && n.size==sizeof(n) && n.capacity==job->outcome.png.size() &&
            n.trackId==job->native.trackId && n.requestId==job->native.requestId &&
            n.png==reinterpret_cast<unsigned char *>(&job->outcome.png[0]);
        if(shape && n.ready==0) return;
        if(!shape || n.ready!=1 || n.status>5 || n.bytes>n.capacity ||
           (n.status && n.bytes) || (n.bytes &&
           !vdrsuite::agent::music::validArtworkHeader(job->outcome.png.data(),n.bytes))) {
            job->outcome.png.clear();job->result=Result::InternalFailure;job->directFailed=true;
            return;
        }
        job->outcome.png.resize(n.bytes);job->outcome.status=n.status;
        job->result=n.status?Result::NativeRejected:Result::Success;
        job->readyNs=vdrsuite::agent::control::monotonicNowNanoseconds();
        job->phase=Job::Done;
    }
    static void CancelReadOnly(const Job &job,const Caller &call) {
        if(!call || job.phase!=Job::DirectAwaiting || !job.native.requestId) return;
        MP3CatalogArtworkReadCancelV1 cancel{};
        cancel.size=sizeof(cancel);cancel.requestId=job.native.requestId;
        call("MP3-CatalogArtworkReadCancel-v1",&cancel);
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
        else if(job_->phase!=Job::Done && !job_->directFailed) return {};
        return std::move(job_);
    }
private:
    std::mutex mutex_;
    std::unique_ptr<Job> job_;
    uint64_t serial_=0;
};
