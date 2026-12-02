// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "SuiteBridgeMusicControlProtocol.h"
#include <stdint.h>
#include <functional>
#include <memory>
#include <mutex>

// Exact native service.h ABI; no provider link dependency.
struct MP3PlaybackControlV1 {
    uint32_t size, action;
    int32_t seconds;
    uint32_t result;
};

class SuiteBridgeMusicControl {
public:
    using Request=vdrsuite::agent::control::Request;
    using Result=vdrsuite::agent::control::Result;
    using Caller=std::function<bool(const char *,void *)>;
    enum class Admission { Accepted, Invalid, Busy };
    struct Job {
        int fd=-1;
        Request request;
        MP3PlaybackControlV1 native{};
        enum Phase { Queued, Dispatching, Done } phase=Queued;
        Result result=Result::InternalFailure;
        uint64_t serial=0;
    };
    Admission Admit(int fd,const Request &request) {
        vdrsuite::agent::music::Control c;
        if(!vdrsuite::agent::music::decodeControl(request.payload,c)) return Admission::Invalid;
        auto job=std::make_unique<Job>();
        job->fd=fd; job->request=request;
        job->native={sizeof(MP3PlaybackControlV1),static_cast<uint32_t>(c.action),c.value,3};
        std::lock_guard<std::mutex> guard(mutex_);
        if(job_) return Admission::Busy;
        job->serial=++serial_; job_=std::move(job); return Admission::Accepted;
    }
    // Never wait on the catalog worker. This is native playback control only.
    void Dispatch(const Caller &call) {
        MP3PlaybackControlV1 native{};
        uint64_t serial=0;
        {
            std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
            if(!lock.owns_lock() || !job_ || job_->phase!=Job::Queued ||
               vdrsuite::agent::control::monotonicNowNanoseconds()>=job_->request.deadlineNanoseconds) return;
            job_->phase=Job::Dispatching; serial=job_->serial; native=job_->native;
        }
        const bool available=call("MP3-PlaybackControl-v1",&native);
        std::lock_guard<std::mutex> guard(mutex_);
        if(!job_ || job_->serial!=serial) return;
        job_->native.result=native.result;
        job_->result=!available?Result::ProviderUnavailable:
            native.size!=sizeof(native)||native.result>3?Result::InternalFailure:
            native.result?Result::NativeRejected:Result::Success;
        job_->phase=Job::Done;
    }
    std::unique_ptr<Job> Take(bool stopping=false) {
        std::lock_guard<std::mutex> guard(mutex_);
        if(!job_) return {};
        if(stopping) job_->result=Result::ProviderUnavailable;
        else if(vdrsuite::agent::control::monotonicNowNanoseconds()>=job_->request.deadlineNanoseconds)
            job_->result=Result::DeadlineExpired;
        else if(job_->phase!=Job::Done) return {};
        // A timeout after dispatch is uncertain; never automatically replay.
        return std::move(job_);
    }
private:
    std::mutex mutex_;
    std::unique_ptr<Job> job_;
    uint64_t serial_=0;
};
