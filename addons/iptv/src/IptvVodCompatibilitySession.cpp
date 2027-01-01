// SPDX-License-Identifier: GPL-3.0-or-later
#include "IptvVodCompatibilitySession.h"
#include "MediaProcessRunner.h"
#include "MediaSessionWorkspace.h"

#include <mutex>
#include <sys/wait.h>

namespace vdrsuite::iptv {
namespace {
// The existing finite source registry owns both the source and the adapted
// worker. Revocation/rollback/idle reap use the original session lifecycle.
class CompatibilitySource final : public MediaByteSource {
public:
    CompatibilitySource(std::shared_ptr<IptvVodHttpSource> source,const std::string& root)
        :source_(std::move(source)),workspace_(root){}
    ~CompatibilitySource() override {revoke();}
    std::uint64_t size() const override{return source_->size();}
    const std::string& contentType() const override{return source_->contentType();}
    bool available() const override{
        if(!source_->available())return false;
        std::lock_guard<std::mutex> lock(mutex_);
        reapWorkerLocked();
        return !workerFailed_;
    }
    bool presentationCompleted() const override {
        if(!source_->available())return false;
        std::lock_guard<std::mutex> lock(mutex_);
        reapWorkerLocked();
        return workerSucceeded_;
    }
    bool recentlyRead(Clock::duration interval) const override{return source_->recentlyRead(interval);}
    Reader openReader(std::uint64_t offset,std::uint64_t count) const override{return source_->openReader(offset,count);}
    bool start(const IssuedMediaSession& issued,int port,const MediaPresentationProfile& profile,std::uint64_t positionMs,bool trimPreroll,
        std::optional<std::int64_t> copyTimestampOffsetSeconds){
        std::lock_guard<std::mutex> lock(mutex_);
        if(!source_->available()||!workspace_.prepareVodStream(issued.workspaceId).ready)return false;
        pid_=startVodSeekWorker(issued,port,positionMs,profile,workspace_.directory(),workspace_.vodStreamPath(),workspace_.logPath(),trimPreroll,copyTimestampOffsetSeconds);
        return pid_>0;
    }
    void revoke() override{
        source_->revoke();
        std::lock_guard<std::mutex> lock(mutex_);
        if(pid_>0){
            MediaProcessRunner().terminateAndWait(pid_,std::chrono::milliseconds(100));
            pid_=-1;
        }
        workerSucceeded_=false;
        workspace_.cleanup();
    }
private:
    void reapWorkerLocked() const {
        if(pid_<=0)return;
        int status=0;
        const auto result=waitpid(pid_,&status,WNOHANG);
        if(result==pid_){
            pid_=-1;
            workerSucceeded_=WIFEXITED(status)&&WEXITSTATUS(status)==0;
            workerFailed_=!workerSucceeded_;
        }else if(result<0&&errno==ECHILD){
            pid_=-1;workerFailed_=true;workerSucceeded_=false;
        }
    }
    std::shared_ptr<IptvVodHttpSource> source_;
    MediaSessionWorkspace workspace_;
    mutable std::mutex mutex_;
    mutable pid_t pid_=-1;
    mutable bool workerFailed_=false,workerSucceeded_=false;
};
}

ApiResponse createVodCompatibilitySession(MediaByteSessionRuntime& sessions,const std::string& actor,
    const VodSessionRequest& request,std::shared_ptr<IptvVodHttpSource> source,
    const MediaPresentationProfile& profile,const std::optional<VodProgressState>& progress,
    const std::string& workspaceRoot,int localMediaPort,std::optional<std::int64_t> sourceStartTimeMs)
{
    using namespace browse_detail;
    if(!source||!profile.available||profile.profileId!="progressive-fmp4"||
        profile.adaptationClass==MediaAdaptationClass::PassThrough)
        return error(422,"iptv_vod_compatibility_unavailable");
    // Decoded video is trimmed at the checkpoint. Copy retains the prior
    // keyframe and original relative timestamps; a known positive bias
    // keeps initial B-frame DTS above zero even at the beginning of a film.
    // The browser removes this bias on the shared MSE SourceBuffer.
    constexpr int copyTimestampBiasSeconds=60;
    int base=0;
    std::optional<int> initialPosition,timestampOffset;
    std::optional<std::int64_t> copyTimestampOffsetSeconds;
    std::int64_t sourcePositionMs=0;
    const bool seekAvailable=sourceStartTimeMs.has_value()&&
        (profile.videoAction==MediaTrackAction::Copy||
         (profile.videoAction==MediaTrackAction::Transcode&&
          profile.videoEncoderBackend==MediaVideoEncoderBackend::SoftwareX264));
    if(request.resumeCompatibility||request.seekCompatibility){
        const char* unavailable=request.resumeCompatibility?"iptv_vod_compatibility_resume_unavailable":
            "iptv_vod_compatibility_seek_unavailable";
        if(!seekAvailable)return error(422,unavailable);
        if(request.resumeCompatibility){
            if(!progress||progress->completed||progress->positionSeconds<=0)return error(422,unavailable);
            base=progress->positionSeconds;
        }else{
            base=request.positionSeconds;
            if(base<0)return error(422,unavailable);
            initialPosition=base;
        }
        if(base>0){
            sourcePositionMs=static_cast<std::int64_t>(base)*1000+*sourceStartTimeMs;
            if(sourcePositionMs<0)return error(422,unavailable);
            if(profile.videoAction==MediaTrackAction::Copy){
                initialPosition=base;
                copyTimestampOffsetSeconds=static_cast<std::int64_t>(base)+copyTimestampBiasSeconds;
                timestampOffset=-copyTimestampBiasSeconds;
                base=0;
            }
        }
    }
    auto owner=std::make_shared<CompatibilitySource>(std::move(source),workspaceRoot);
    MediaSessionIssuanceRequest issue{actor,request.backend,"iptv-vod",request.resourceId,
        "progressive-fmp4","iptv-http",MediaByteSessionRuntime::LifetimeSeconds};
    auto created=sessions.create(issue,owner,"vod");
    if(created.status!=201)return error(created.status,created.reason.c_str());
    if(!owner->start(created.issuance.session,localMediaPort,profile,static_cast<std::uint64_t>(sourcePositionMs),base>0,copyTimestampOffsetSeconds)){
        sessions.stop(actor,request.backend,"iptv-vod",created.issuance.session.sessionId);
        return error(503,"iptv_vod_worker_start_failed");
    }
    return vodSessionResponse(sessions,actor,request,created,progress,true,base,initialPosition,timestampOffset,seekAvailable);
}
}
