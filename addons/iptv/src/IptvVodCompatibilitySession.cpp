// SPDX-License-Identifier: GPL-3.0-or-later
#include "IptvVodCompatibilitySession.h"
#include "MediaProcessRunner.h"
#include "MediaSessionWorkspace.h"
#include "IptvLiveHttpInput.h"
#include "FfmpegLiveStreamCommandBuilder.h"
#include <unistd.h>

#include <mutex>
#include <limits>
#include <sys/wait.h>

namespace vdrsuite::iptv {
constexpr int HlsCopyTimestampBiasSeconds=60;
// The existing finite source registry owns both the source and the adapted
// worker. Revocation/rollback/idle reap use the original session lifecycle.
class CompatibilitySource final : public MediaByteSource {
public:
    CompatibilitySource(std::shared_ptr<IptvVodHttpSource> source,const std::string& root)
        :source_(std::move(source)),workspace_(root){}
    CompatibilitySource(std::unique_ptr<IptvLiveHttpInput> input,int fd,
        MediaPresentationProfile profile,bool mp4,const std::string& root,bool seekAvailable,int target,
        std::optional<std::int64_t> timestampOffset,std::optional<int> declaredSeekEnd)
        :workspace_(root),input_(std::move(input)),fd_(fd),profile_(std::move(profile)),mp4_(mp4),hls_(true),
         seekAvailable_(seekAvailable),target_(target),timestampOffset_(timestampOffset),declaredSeekEnd_(declaredSeekEnd){}
    bool seekAvailable() const{return seekAvailable_;}
    int target() const{return target_;}
    bool timestampShifted() const{return timestampOffset_.has_value();}
    std::optional<int> declaredSeekEnd() const{return declaredSeekEnd_;}
    ~CompatibilitySource() override {revoke();}
    std::uint64_t size() const override{return source_?source_->size():0;}
    const std::string& contentType() const override{return source_?source_->contentType():mp4Type_;}
    bool streamOnly() const override{return hls_;}
    bool available() const override{
        std::lock_guard<std::mutex> lock(mutex_);
        if(!inputAvailableLocked())return false;
        reapWorkerLocked();
        return !workerFailed_;
    }
    bool presentationCompleted() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        if(!inputAvailableLocked())return false;
        reapWorkerLocked();
        if(!workerSucceeded_)return false;
        if(!hls_||input_->finiteVodComplete())return true;
        // A positively verified replacement presentation begins at an
        // independently verified boundary and includes every segment from
        // there through ENDLIST. It may now confirm its own terminal result;
        // this is not a claim that media before the checkpoint was acquired.
        // Browser end, terminal index and the normal CAS remain necessary.
        return seekAvailable_&&target_>0&&timestampOffset_.has_value()&&
            input_->finiteVodSelectionComplete();
    }
    bool recentlyRead(Clock::duration interval) const override{
        std::lock_guard<std::mutex> lock(mutex_);
        return source_?source_->recentlyRead(interval):input_&&input_->recentlyRead(interval);
    }
    Reader openReader(std::uint64_t offset,std::uint64_t count) const override{return source_?source_->openReader(offset,count):Reader{};}
    bool start(const IssuedMediaSession& issued,int port,const MediaPresentationProfile& profile,std::uint64_t positionMs,bool trimPreroll,
        std::optional<std::int64_t> copyTimestampOffsetSeconds){
        std::lock_guard<std::mutex> lock(mutex_);
        if(!source_->available()||!workspace_.prepareVodStream(issued.workspaceId).ready)return false;
        pid_=startVodSeekWorker(issued,port,positionMs,profile,workspace_.directory(),workspace_.vodStreamPath(),workspace_.logPath(),trimPreroll,copyTimestampOffsetSeconds);
        return pid_>0;
    }
    bool startHls(const IssuedMediaSession& issued){
        std::lock_guard<std::mutex> lock(mutex_);
        if(!inputAvailableLocked()||fd_<0||!workspace_.prepareVodStream(issued.workspaceId).ready)return false;
        const auto plan=FfmpegLiveStreamCommandBuilder().buildInheritedFiniteHls(profile_,mp4_,workspace_.vodStreamPath(),timestampOffset_);
        if(!plan.valid)return false;
        pid_=MediaProcessRunner().spawnLogged(plan.argv,workspace_.directory(),workspace_.logPath(),fd_,
            MediaProcessEnvironment::WithoutFfmpegReport);
        ::close(fd_);fd_=-1;
        return pid_>0;
    }
    void revoke() override{
        if(source_)source_->revoke();
        std::lock_guard<std::mutex> lock(mutex_);
        if(pid_>0){
            MediaProcessRunner().terminateAndWait(pid_,std::chrono::milliseconds(100));
            pid_=-1;
        }
        workerSucceeded_=false;
        if(fd_>=0){::close(fd_);fd_=-1;}
        input_.reset();
        workspace_.cleanup();
    }
private:
    bool inputAvailableLocked() const {
        return source_?source_->available():input_&&input_->failureReason().empty();
    }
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
    std::unique_ptr<IptvLiveHttpInput> input_;
    int fd_=-1;
    MediaPresentationProfile profile_;
    bool mp4_=false,hls_=false;
    const std::string mp4Type_="video/mp4";
    bool seekAvailable_=false;
    int target_=0;
    std::optional<std::int64_t> timestampOffset_;
    std::optional<int> declaredSeekEnd_;
    mutable std::mutex mutex_;
    mutable pid_t pid_=-1;
    mutable bool workerFailed_=false,workerSucceeded_=false;
};

std::shared_ptr<CompatibilitySource> prepareVodHls(const std::string& locator,
    const ClientMediaCapabilities& client,const MediaTranscodePolicy& policy,const std::string& root,int targetSeconds)
{
    if(targetSeconds<0)return {};
    auto input=IptvLiveHttpInput::openFiniteVod(locator,client.maxVideoWidth,client.maxVideoHeight);
    if(!input)return {};
    // Peek the same socket the worker will consume; ordinary playback
    // keeps every initial segment. The shared probe is bounded.
    int fd=input->takeReadFd();
    if(fd<0)return {};
    struct ReaderFd {int fd;~ReaderFd(){if(fd>=0)::close(fd);}} reader{fd};
    const auto prefix=peekFiniteVodPrefix(*input,fd);
    const auto info=input->finiteVodInfo();
    if(!info||prefix.empty())return {};
    const auto probe=probeVodHlsPrefix(prefix,info->fragmentedMp4);
    auto profile=selectVodHlsProfile(probe,client,policy);
    if(!profile.available||profile.profileId!="progressive-fmp4"||!input->failureReason().empty())return {};
    const auto canPreserveTimeline=[](const MediaPresentationProfile& p){
        return p.available&&p.profileId=="progressive-fmp4"&&
            (p.videoAction==MediaTrackAction::Copy||(p.videoAction==MediaTrackAction::Transcode&&
                p.videoEncoderBackend==MediaVideoEncoderBackend::SoftwareX264&&!p.deinterlaceVideo))&&
            p.targetVideoCodec==MediaCodec::H264&&
            (p.audioAction==MediaTrackAction::Omit||p.targetAudioCodec==MediaCodec::Aac);
    };
    // Only positively evidenced independent variants with preserved timestamps can
    // use source-relative timestamps. Ordinary adaptation remains available.
    const auto firstPts=info->independentSegments&&info->manifestFingerprint&&info->declaredDurationMicroseconds&&
        canPreserveTimeline(profile)?probeVodHlsBoundary(prefix,info->fragmentedMp4):std::nullopt;
    // Bound the difference between the normal demux start and the video
    // anchor used for the preserved timeline. Unusual lead/lag is not yet a
    // verified replacement presentation (ordinary playback is unaffected).
    const auto nearDemuxStart=[](const FfprobeRecordingResult& inventory,std::uint64_t pts){
        if(!inventory.vodStartTimeMs||*inventory.vodStartTimeMs<0)return false;
        const auto start=static_cast<std::uint64_t>(*inventory.vodStartTimeMs)*1000;
        return (pts>=start?pts-start:start-pts)<=250000;
    };
    const bool seekAvailable=firstPts&&*firstPts<=static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())&&
        nearDemuxStart(probe,*firstPts);
    std::optional<std::int64_t> timestampOffset;
    if(targetSeconds>0){
        if(!seekAvailable)return {};
        const auto target=static_cast<std::uint64_t>(targetSeconds)*1000000;
        // Close the reference input before acquiring the replacement. Never
        // ask the provider to maintain two active segment consumers.
        ::close(reader.fd);reader.fd=-1;input.reset();
        input=IptvLiveHttpInput::openFiniteVodAt(locator,*info->manifestFingerprint,target,
            client.maxVideoWidth,client.maxVideoHeight);
        if(!input)return {};
        fd=input->takeReadFd();reader.fd=fd;
        if(fd<0)return {};
        const auto selectedPrefix=peekFiniteVodPrefix(*input,fd);
        const auto selected=input->finiteVodInfo();
        if(!selected||selectedPrefix.empty())return {};
        const auto selectedPts=probeVodHlsBoundary(selectedPrefix,selected->fragmentedMp4);
        const auto selectedProbe=probeVodHlsPrefix(selectedPrefix,selected->fragmentedMp4);
        const auto selectedProfile=selectVodHlsProfile(selectedProbe,client,policy);
        if(!selectedPts||!nearDemuxStart(selectedProbe,*selectedPts)||!canPreserveTimeline(selectedProfile)||
            !verifyVodHlsBoundary(*info,*selected,*firstPts,*selectedPts)||
            selectedProfile.videoAction!=profile.videoAction||
            selectedProfile.videoEncoderBackend!=profile.videoEncoderBackend||
            selectedProfile.deinterlaceVideo!=profile.deinterlaceVideo||
            selectedProfile.targetVideoWidth!=profile.targetVideoWidth||
            selectedProfile.targetVideoHeight!=profile.targetVideoHeight||
            selectedProfile.sourceVideoStreamIndex!=profile.sourceVideoStreamIndex||
            selectedProfile.sourceAudioStreamIndex!=profile.sourceAudioStreamIndex||
            selectedProfile.audioAction!=profile.audioAction||
            selectedProfile.targetAudioChannels!=profile.targetAudioChannels||
            !input->failureReason().empty())return {};
        profile=selectedProfile;
        timestampOffset=static_cast<std::int64_t>(HlsCopyTimestampBiasSeconds)*1000000-
            static_cast<std::int64_t>(*firstPts);
    }
    // AAC encoding introduces priming timestamps even at source zero.
    // Normalize the verified fresh and replacement presentations against
    // the same video anchor instead of letting the muxer shift fresh PTS.
    if(targetSeconds==0&&seekAvailable&&profile.audioAction==MediaTrackAction::Transcode)
        timestampOffset=static_cast<std::int64_t>(HlsCopyTimestampBiasSeconds)*1000000-
            static_cast<std::int64_t>(*firstPts);
    std::optional<int> declaredSeekEnd;
    if(seekAvailable&&info->declaredDurationMicroseconds){
        // Integer targets strictly below the existing manifest limit.
        // Round up without overflow; leave unrepresentable windows unknown.
        const auto us=*info->declaredDurationMicroseconds;
        const auto end=us/1000000+(us%1000000!=0);
        if(end>0&&end<=static_cast<std::uint64_t>(std::numeric_limits<int>::max()))
            declaredSeekEnd=static_cast<int>(end);
    }
    auto owner=std::make_shared<CompatibilitySource>(std::move(input),fd,profile,info->fragmentedMp4,root,
        seekAvailable,targetSeconds,timestampOffset,declaredSeekEnd);
    reader.fd=-1;
    return owner;
}

ApiResponse createVodHlsSession(MediaByteSessionRuntime& sessions,const std::string& actor,
    const VodSessionRequest& request,std::shared_ptr<CompatibilitySource> owner,
    const std::optional<VodProgressState>& progress)
{
    using namespace browse_detail;
    if(!owner)return error(422,"iptv_vod_compatibility_unavailable");
    int target=0;
    if(request.resumeCompatibility){
        if(!progress)return error(422,"iptv_vod_compatibility_resume_unavailable");
        if(!progress->completed)target=progress->positionSeconds;
    }else if(request.seekCompatibility)target=request.positionSeconds;
    if(target<0||target!=owner->target()||
        ((request.seekCompatibility||target>0)&&!owner->seekAvailable())||
        (target>0&&!owner->timestampShifted()))
        return error(422,request.resumeCompatibility?"iptv_vod_compatibility_resume_unavailable":
            "iptv_vod_compatibility_seek_unavailable");
    MediaSessionIssuanceRequest issue{actor,request.backend,"iptv-vod",request.resourceId,
        "progressive-fmp4","iptv-http",MediaByteSessionRuntime::LifetimeSeconds};
    auto created=sessions.create(issue,owner,"vod");
    if(created.status!=201)return error(created.status,created.reason.c_str());
    if(!owner->startHls(created.issuance.session)){
        sessions.stop(actor,request.backend,"iptv-vod",created.issuance.session.sessionId);
        return error(503,"iptv_vod_worker_start_failed");
    }
    return vodSessionResponse(sessions,actor,request,created,progress,true,0,
        (owner->timestampShifted()||request.seekCompatibility)?std::optional<int>(target):std::nullopt,
        owner->timestampShifted()?std::optional<int>(-HlsCopyTimestampBiasSeconds):std::nullopt,owner->seekAvailable(),owner->declaredSeekEnd());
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
