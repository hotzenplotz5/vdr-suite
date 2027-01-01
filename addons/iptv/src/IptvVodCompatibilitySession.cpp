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
        if(pid_>0){
            int status=0;
            if(waitpid(pid_,&status,WNOHANG)==pid_){
                pid_=-1;
                workerFailed_=!WIFEXITED(status)||WEXITSTATUS(status)!=0;
            }
        }
        // Successful worker exit does not prove browser playback completion.
        return !workerFailed_;
    }
    bool recentlyRead(Clock::duration interval) const override{return source_->recentlyRead(interval);}
    Reader openReader(std::uint64_t offset,std::uint64_t count) const override{return source_->openReader(offset,count);}
    bool start(const IssuedMediaSession& issued,int port,const MediaPresentationProfile& profile,std::uint64_t positionMs,bool trimPreroll){
        std::lock_guard<std::mutex> lock(mutex_);
        if(!source_->available()||!workspace_.prepareVodStream(issued.workspaceId).ready)return false;
        pid_=startVodSeekWorker(issued,port,positionMs,profile,workspace_.directory(),workspace_.vodStreamPath(),workspace_.logPath(),trimPreroll);
        return pid_>0;
    }
    void revoke() override{
        source_->revoke();
        std::lock_guard<std::mutex> lock(mutex_);
        if(pid_>0){
            MediaProcessRunner().terminateAndWait(pid_,std::chrono::milliseconds(100));
            pid_=-1;
        }
        workspace_.cleanup();
    }
private:
    std::shared_ptr<IptvVodHttpSource> source_;
    MediaSessionWorkspace workspace_;
    mutable std::mutex mutex_;
    mutable pid_t pid_=-1;
    mutable bool workerFailed_=false;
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
    // A resumed linear output starts at the saved source position, not at
    // the previous keyframe. Only an already selected decoded-video plan
    // can trim preroll; copy plans still support the existing start-at-zero.
    int base=0;
    std::int64_t sourcePositionMs=0;
    if(request.resumeCompatibility){
        if(!progress||progress->completed||progress->positionSeconds<=0)
            return error(422,"iptv_vod_compatibility_resume_unavailable");
        base=progress->positionSeconds;
        if(!sourceStartTimeMs||profile.videoAction!=MediaTrackAction::Transcode||
            profile.videoEncoderBackend!=MediaVideoEncoderBackend::SoftwareX264)
            return error(422,"iptv_vod_compatibility_resume_unavailable");
        sourcePositionMs=static_cast<std::int64_t>(base)*1000+*sourceStartTimeMs;
        if(sourcePositionMs<0)return error(422,"iptv_vod_compatibility_resume_unavailable");
    }
    auto owner=std::make_shared<CompatibilitySource>(std::move(source),workspaceRoot);
    MediaSessionIssuanceRequest issue{actor,request.backend,"iptv-vod",request.resourceId,
        "progressive-fmp4","iptv-http",MediaByteSessionRuntime::LifetimeSeconds};
    auto created=sessions.create(issue,owner,"vod");
    if(created.status!=201)return error(created.status,created.reason.c_str());
    if(!owner->start(created.issuance.session,localMediaPort,profile,static_cast<std::uint64_t>(sourcePositionMs),base>0)){
        sessions.stop(actor,request.backend,"iptv-vod",created.issuance.session.sessionId);
        return error(503,"iptv_vod_worker_start_failed");
    }
    return vodSessionResponse(sessions,actor,request,created,progress,true,base);
}
}
