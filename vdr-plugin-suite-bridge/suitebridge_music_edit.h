// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "SuiteBridgeMusicEditProtocol.h"
#include <stdint.h>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>

// Native service.h ABI at MP3 9e84f05a3fad755007648c66959285196fd18.
struct MP3CatalogEditV1 {
    uint32_t size,kind,favorite,status;
    int64_t trackId,playlistId;
    char name[256];
    uint64_t requestId;
};
struct MP3CatalogEditResultV1 {
    uint32_t size,status;
    uint64_t requestId;
    char error[256];
};
struct MP3CatalogScanV1 { uint32_t size,action,status; };

class SuiteBridgeMusicEdit {
public:
    using Request=vdrsuite::agent::control::Request;
    using Result=vdrsuite::agent::control::Result;
    using Caller=std::function<bool(const char *,void *)>;
    enum class Admission { Accepted,Invalid,Busy };
    struct Job {
        int fd=-1;
        Request request;
        MP3CatalogEditV1 native{};
        enum Phase { Queued,Dispatching,Awaiting,Done } phase=Queued;
        Result result=Result::InternalFailure;
        uint64_t serial=0;
    };
    Admission Admit(int fd,const Request &request) {
        vdrsuite::agent::music::Edit e;
        if(!vdrsuite::agent::music::decodeEdit(request.payload,e)) return Admission::Invalid;
        auto job=std::make_unique<Job>();
        job->fd=fd; job->request=request;
        auto &n=job->native;
        n.size=sizeof(n); n.kind=static_cast<uint32_t>(e.kind); n.favorite=e.favorite;
        n.status=5; n.trackId=e.trackId; n.playlistId=e.playlistId;
        std::memcpy(n.name,e.name.c_str(),e.name.size()+1);
        std::lock_guard<std::mutex> guard(mutex_);
        if(job_) return Admission::Busy;
        job->serial=++serial_; job_=std::move(job); return Admission::Accepted;
    }
    void Dispatch(const Caller &call) {
        MP3CatalogEditV1 n{}; uint64_t serial=0;
        {
            std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
            if(!lock.owns_lock() || !job_ || job_->phase!=Job::Queued ||
               vdrsuite::agent::control::monotonicNowNanoseconds()>=job_->request.deadlineNanoseconds) return;
            job_->phase=Job::Dispatching; serial=job_->serial; n=job_->native;
        }
        const bool available=call("MP3-CatalogEdit-v1",&n);
        std::lock_guard<std::mutex> guard(mutex_);
        if(!job_ || job_->serial!=serial) return;
        if(available && n.size==sizeof(n) && n.status==0 && n.requestId) {
            job_->native.requestId=n.requestId; job_->phase=Job::Awaiting;
        } else {
            job_->native.status=available && n.size==sizeof(n) && n.status>0 && n.status<=5?n.status:5;
            job_->result=!available?Result::ProviderUnavailable:Result::NativeRejected;
            job_->phase=Job::Done;
        }
    }
    bool OnResult(const MP3CatalogEditResultV1 &r) {
        if(r.size!=sizeof(r)) return false;
        std::lock_guard<std::mutex> guard(mutex_);
        if(!job_ || job_->phase!=Job::Awaiting || r.requestId!=job_->native.requestId) return false;
        job_->native.status=r.status<=5?r.status:5;
        job_->result=r.status>5?Result::InternalFailure:r.status?Result::NativeRejected:Result::Success;
        // Error strings can contain native paths; return typed status only.
        job_->phase=Job::Done; return true;
    }
    std::unique_ptr<Job> Take(bool stopping=false) {
        std::lock_guard<std::mutex> guard(mutex_);
        if(!job_) return {};
        if(stopping) job_->result=Result::ProviderUnavailable;
        else if(vdrsuite::agent::control::monotonicNowNanoseconds()>=job_->request.deadlineNanoseconds)
            job_->result=Result::DeadlineExpired;
        else if(job_->phase!=Job::Done) return {};
        // A dispatched write may still commit. Never replay it automatically.
        return std::move(job_);
    }
private:
    std::mutex mutex_;
    std::unique_ptr<Job> job_;
    uint64_t serial_=0;
};

class SuiteBridgeMusicScan {
public:
    using Request=vdrsuite::agent::control::Request;
    using Result=vdrsuite::agent::control::Result;
    using Caller=SuiteBridgeMusicEdit::Caller;
    using Admission=SuiteBridgeMusicEdit::Admission;
    struct Job {
        int fd=-1;
        Request request;
        MP3CatalogScanV1 native{};
        enum Phase { Queued,Dispatching,Done } phase=Queued;
        Result result=Result::InternalFailure;
        uint64_t serial=0;
    };
    Admission Admit(int fd,const Request &request) {
        vdrsuite::agent::music::ScanAction action;
        if(!vdrsuite::agent::music::decodeScan(request.payload,action)) return Admission::Invalid;
        auto job=std::make_unique<Job>();
        job->fd=fd; job->request=request;
        job->native={sizeof(MP3CatalogScanV1),static_cast<uint32_t>(action),5};
        std::lock_guard<std::mutex> guard(mutex_);
        if(job_) return Admission::Busy;
        job->serial=++serial_; job_=std::move(job); return Admission::Accepted;
    }
    void Dispatch(const Caller &call) {
        MP3CatalogScanV1 n{}; uint64_t serial=0;
        {
            std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
            if(!lock.owns_lock() || !job_ || job_->phase!=Job::Queued ||
               vdrsuite::agent::control::monotonicNowNanoseconds()>=job_->request.deadlineNanoseconds) return;
            job_->phase=Job::Dispatching; serial=job_->serial; n=job_->native;
        }
        const bool available=call("MP3-CatalogScan-v1",&n);
        std::lock_guard<std::mutex> guard(mutex_);
        if(!job_ || job_->serial!=serial) return;
        job_->native.status=n.status;
        job_->result=!available?Result::ProviderUnavailable:
            n.size!=sizeof(n)||n.status>5?Result::InternalFailure:
            n.status?Result::NativeRejected:Result::Success;
        job_->phase=Job::Done;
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
