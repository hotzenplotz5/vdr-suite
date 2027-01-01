// SPDX-License-Identifier: GPL-3.0-or-later
#include "IptvVodCompatibilitySession.h"
#include "MediaProcessRunner.h"
#include "MediaSessionWorkspace.h"
#include "IptvLiveHttpInput.h"
#include "FfmpegLiveStreamCommandBuilder.h"
#include <sys/socket.h>
#include <unistd.h>
#include <thread>

#include <mutex>
#include <sys/wait.h>

namespace vdrsuite::iptv {
// The existing finite source registry owns both the source and the adapted
// worker. Revocation/rollback/idle reap use the original session lifecycle.
class CompatibilitySource final : public MediaByteSource {
public:
    CompatibilitySource(std::shared_ptr<IptvVodHttpSource> source,const std::string& root)
        :source_(std::move(source)),workspace_(root){}
    CompatibilitySource(std::unique_ptr<IptvLiveHttpInput> input,int fd,
        MediaPresentationProfile profile,bool mp4,const std::string& root)
        :workspace_(root),input_(std::move(input)),fd_(fd),profile_(std::move(profile)),mp4_(mp4),hls_(true){}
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
        return workerSucceeded_&&(!hls_||input_->finiteVodComplete());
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
        const auto plan=FfmpegLiveStreamCommandBuilder().buildInheritedFiniteHls(profile_,mp4_,workspace_.vodStreamPath());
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
    mutable std::mutex mutex_;
    mutable pid_t pid_=-1;
    mutable bool workerFailed_=false,workerSucceeded_=false;
};

std::shared_ptr<CompatibilitySource> prepareVodHls(const std::string& locator,
    const ClientMediaCapabilities& client,const MediaTranscodePolicy& policy,const std::string& root)
{
    auto input=IptvLiveHttpInput::openFiniteVod(locator,client.maxVideoWidth,client.maxVideoHeight);
    if(!input)return {};
    // Peek the same socket the worker will consume. Never refetch or skip
    // initial segments. Bounded even when the producer fills the socket.
    const int fd=input->takeReadFd();
    if(fd<0)return {};
    struct ReaderFd {int fd;~ReaderFd(){if(fd>=0)::close(fd);}} reader{fd};
    constexpr std::size_t limit=256*1024;
    std::string prefix(limit,'\0');
    std::size_t count=0;
    const auto deadline=MediaByteSource::Clock::now()+std::chrono::seconds(5);
    auto changed=MediaByteSource::Clock::now();
    while(MediaByteSource::Clock::now()<deadline){
        if(!input->failureReason().empty())return {};
        const auto n=::recv(fd,prefix.data(),prefix.size(),MSG_PEEK|MSG_DONTWAIT);
        if(n<0&&errno!=EAGAIN&&errno!=EWOULDBLOCK&&errno!=EINTR)return {};
        if(n>0&&static_cast<std::size_t>(n)!=count){
            count=static_cast<std::size_t>(n);changed=MediaByteSource::Clock::now();
        }
        if(count==limit||input->finiteVodComplete()||
            (count>=16384&&MediaByteSource::Clock::now()-changed>=std::chrono::milliseconds(150)))break;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    const auto info=input->finiteVodInfo();
    if(!info||!count||!input->failureReason().empty())return {};
    prefix.resize(info->fragmentedMp4?count:count-count%188);
    const auto probe=probeVodHlsPrefix(prefix,info->fragmentedMp4);
    const auto profile=selectVodHlsProfile(probe,client,policy);
    if(!profile.available||profile.profileId!="progressive-fmp4"||!input->failureReason().empty())return {};
    auto owner=std::make_shared<CompatibilitySource>(std::move(input),fd,profile,info->fragmentedMp4,root);
    reader.fd=-1;
    return owner;
}

ApiResponse createVodHlsSession(MediaByteSessionRuntime& sessions,const std::string& actor,
    const VodSessionRequest& request,std::shared_ptr<CompatibilitySource> owner,
    const std::optional<VodProgressState>& progress)
{
    using namespace browse_detail;
    if(!owner)return error(422,"iptv_vod_compatibility_unavailable");
    if(request.seekCompatibility)return error(422,"iptv_vod_compatibility_seek_unavailable");
    if(request.resumeCompatibility&&(!progress||(!progress->completed&&progress->positionSeconds>0)))
        return error(422,"iptv_vod_compatibility_resume_unavailable");
    MediaSessionIssuanceRequest issue{actor,request.backend,"iptv-vod",request.resourceId,
        "progressive-fmp4","iptv-http",MediaByteSessionRuntime::LifetimeSeconds};
    auto created=sessions.create(issue,owner,"vod");
    if(created.status!=201)return error(created.status,created.reason.c_str());
    if(!owner->startHls(created.issuance.session)){
        sessions.stop(actor,request.backend,"iptv-vod",created.issuance.session.sessionId);
        return error(503,"iptv_vod_worker_start_failed");
    }
    return vodSessionResponse(sessions,actor,request,created,progress,true);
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
