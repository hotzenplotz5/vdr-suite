// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef VDR_SUITE_BRIDGE_WEATHER_CONFIG_H
#define VDR_SUITE_BRIDGE_WEATHER_CONFIG_H
#include "SuiteBridgeWeatherConfigProtocol.h"
#include "suitebridge_weather_snapshot.h"
#include <functional>
#include <memory>
#include <mutex>

class SuiteBridgeWeatherConfig {
public:
    using Request=vdrsuite::agent::control::Request;
    using Result=vdrsuite::agent::control::Result;
    using Caller=std::function<bool(const char *,void *)>;
    enum class Admission { Accepted, Invalid, Busy };
    struct Job {
        int fd=-1;
        Request request;
        cServiceWeatherConfigUpdateV1 native{};
        enum Phase { Queued, Dispatching, Done } phase=Queued;
        Result result=Result::InternalFailure;
        std::uint64_t serial=0;
    };
    Admission Admit(int fd,const Request &request) {
        vdrsuite::agent::weather::ConfigUpdate u;
        if(!vdrsuite::agent::weather::decodeUpdate(request.payload,u)) return Admission::Invalid;
        auto job=std::make_unique<Job>();
        job->fd=fd; job->request=request; job->request.payload.clear();
        job->native.setLocation=u.setLocation; job->native.city=std::move(u.city);
        job->native.latitude=u.latitude; job->native.longitude=u.longitude;
        job->native.setInterval=u.setInterval; job->native.updateInterval=u.updateInterval;
        job->native.replaceApiKey=u.replaceApiKey; job->native.apiKey=std::move(u.apiKey);
        std::lock_guard<std::mutex> guard(mutex_);
        if(job_) return Admission::Busy;
        job->serial=++serial_; job_=std::move(job); return Admission::Accepted;
    }
    // Same nonwaiting main-thread handoff pattern as native Music control.
    // Setup.Save belongs to VDR; no HTTP or socket I/O in this callback.
    void Dispatch(const Caller &call) {
        cServiceWeatherConfigUpdateV1 native{};
        std::uint64_t serial=0;
        {
            std::unique_lock<std::mutex> lock(mutex_,std::try_to_lock);
            if(!lock.owns_lock() || !job_ || job_->phase!=Job::Queued ||
               vdrsuite::agent::control::monotonicNowNanoseconds()>=job_->request.deadlineNanoseconds) return;
            job_->phase=Job::Dispatching; serial=job_->serial; native=std::move(job_->native);
        }
        const bool available=call("Weatherforecast-SetConfig-v1.0",&native);
        // Only non-secret output crosses back into the socket completion.
        std::lock_guard<std::mutex> guard(mutex_);
        if(!job_ || job_->serial!=serial) return;
        job_->native.result=native.result; job_->native.config=std::move(native.config);
        const auto status=static_cast<int>(native.result);
        job_->result=!available?Result::ProviderUnavailable:
            status<1 || status>4?Result::InternalFailure:
            native.result==eWeatherConfigResultV1::applied?Result::Success:Result::NativeRejected;
        job_->phase=Job::Done;
    }
    std::unique_ptr<Job> Take(bool stopping=false) {
        std::lock_guard<std::mutex> guard(mutex_);
        if(!job_) return {};
        if(stopping) job_->result=Result::ProviderUnavailable;
        else if(vdrsuite::agent::control::monotonicNowNanoseconds()>=job_->request.deadlineNanoseconds)
            job_->result=Result::DeadlineExpired;
        else if(job_->phase!=Job::Done) return {};
        // Dispatch timeout is uncertain; no automatic replay.
        return std::move(job_);
    }
    static std::string Reply(const Job &job) {
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out << std::setprecision(std::numeric_limits<float>::max_digits10);
        out << "{\"schema\":1,\"result\":" << static_cast<int>(job.native.result)
            << ",\"config\":";
        suitebridge_weather::Config(out,job.native.config);
        out << '}';
        return out.str();
    }
private:
    std::mutex mutex_;
    std::unique_ptr<Job> job_;
    std::uint64_t serial_=0;
};
#endif
