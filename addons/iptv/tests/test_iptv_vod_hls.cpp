// SPDX-License-Identifier: GPL-3.0-or-later
#include "FfmpegLiveStreamCommandBuilder.h"
#include "IptvLiveHttpInput.h"
#include "MediaProcessRunner.h"

#include <algorithm>
#include <cassert>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>
#include <sys/wait.h>
#include <unistd.h>

using namespace vdrsuite::iptv;

namespace {
std::optional<IptvFiniteVodInfo> waitForInfo(const IptvLiveHttpInput& input) {
    for (int attempt=0;attempt<500;++attempt) {
        if(auto info=input.finiteVodInfo())return info;
        if(!input.failureReason().empty())break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return {};
}
std::size_t drain(int fd) {
    std::size_t total=0;
    char buffer[8192];
    for(;;){
        const auto size=::read(fd,buffer,sizeof(buffer));
        if(size<0&&errno==EINTR)continue;
        assert(size>=0);
        if(!size)break;
        total+=static_cast<std::size_t>(size);
    }
    ::close(fd);
    return total;
}
}

int main(int argc,char** argv) {
    assert(argc==3);
    const std::string base=argv[1],directory=argv[2];
    for(const std::string name:{"ts-copy","ts-software","fmp4-copy","ts-aes"}){
        const bool mp4=name=="fmp4-copy",transcode=name=="ts-software",encrypted=name=="ts-aes";
        const auto locator=base+(mp4?"/fmp4/index.m3u8":encrypted?"/encrypted.m3u8":"/master.m3u8");
        auto input=IptvLiveHttpInput::openFiniteVod(locator,320,180,180);
        assert(input);
        const auto info=waitForInfo(*input);
        assert(info&&info->fragmentedMp4==mp4&&input->fragmentedMp4()==mp4);
        assert(info->firstMediaSequence==(mp4?21:11));
        assert(info->segmentCount==(encrypted?1U:5U)&&info->declaredDurationMicroseconds==(encrypted?2000000U:10000000U));
        // Known fixture codecs, not a claim of runtime auto-probing.
        MediaPresentationProfile profile;
        profile.available=true;profile.profileId="progressive-fmp4";
        profile.protocol=MediaDeliveryProtocol::Progressive;profile.container=MediaContainer::Fmp4;
        profile.adaptationClass=transcode?MediaAdaptationClass::Transcode:MediaAdaptationClass::Remux;
        profile.videoAction=transcode?MediaTrackAction::Transcode:MediaTrackAction::Copy;
        profile.audioAction=MediaTrackAction::Copy;
        profile.sourceVideoStreamIndex=0;profile.sourceAudioStreamIndex=0;
        profile.targetVideoCodec=MediaCodec::H264;profile.targetAudioCodec=MediaCodec::Aac;
        const auto plan=FfmpegLiveStreamCommandBuilder().buildInheritedFiniteHls(
            profile,mp4,directory+"/"+name+".mp4");
        assert(plan.valid);
        assert(std::find(plan.argv.begin(),plan.argv.end(),"-xerror")!=plan.argv.end());
        assert(std::find(plan.argv.begin(),plan.argv.end(),"+nobuffer")==plan.argv.end());
        for(const auto& arg:plan.argv)assert(arg.find("http")==std::string::npos&&arg.find("synthetic-secret")==std::string::npos);
        if(!mp4&&transcode){
            const auto live=FfmpegLiveStreamCommandBuilder().buildInheritedTs(profile,directory+"/unused.mp4");
            assert(live.valid&&std::find(live.argv.begin(),live.argv.end(),"+nobuffer")!=live.argv.end());
        }
        const auto fd=input->takeReadFd();assert(fd>=0);
        const auto child=MediaProcessRunner().spawnLogged(plan.argv,directory,
            directory+"/"+name+".log",fd,MediaProcessEnvironment::WithoutFfmpegReport);
        ::close(fd);assert(child>0);
        int status=0;pid_t result;
        do {result=::waitpid(child,&status,0);}while(result<0&&errno==EINTR);
        assert(result==child&&WIFEXITED(status)&&WEXITSTATUS(status)==0);
        assert(input->finiteVodComplete()&&input->failureReason().empty());
        std::cout<<"Finite private HLS "<<name<<" -> shared FFmpeg: PASS\n";
    }
    for(const auto* path:{"/rolling.m3u8","/delta.m3u8","/discontinuity.m3u8","/external-audio.m3u8","/direct"}){
        auto input=IptvLiveHttpInput::openFiniteVod(base+path);
        assert(input&&drain(input->takeReadFd())==0);
        assert(!input->finiteVodInfo()&&!input->finiteVodComplete()&&!input->failureReason().empty());
        if(std::string(path)=="/rolling.m3u8")assert(input->failureReason()=="iptv_hls_vod_not_finite");
    }
    // A non-representable EXTINF is unverified duration, not a fabricated
    // target-duration estimate or a barrier to otherwise valid media.
    auto unknown=IptvLiveHttpInput::openFiniteVod(base+"/unknown.m3u8");
    assert(unknown&&drain(unknown->takeReadFd())>0);
    const auto unknownInfo=unknown->finiteVodInfo();
    assert(unknownInfo&&unknownInfo->segmentCount==1&&!unknownInfo->declaredDurationMicroseconds);
    assert(unknown->finiteVodComplete());
    auto missing=IptvLiveHttpInput::openFiniteVod(base+"/missing.m3u8");
    assert(missing&&drain(missing->takeReadFd())>0);
    assert(missing->finiteVodInfo()&&!missing->finiteVodComplete());
    assert(!missing->failureReason().empty());
    auto partial=IptvLiveHttpInput::openFiniteVod(base+"/partial.m3u8");
    assert(partial&&drain(partial->takeReadFd())==0);
    assert(partial->finiteVodInfo()&&!partial->finiteVodComplete()&&!partial->failureReason().empty());
    auto cancelled=IptvLiveHttpInput::openFiniteVod(base+"/cancel.m3u8");
    assert(cancelled&&waitForInfo(*cancelled));
    const auto fd=cancelled->takeReadFd();assert(fd>=0);
    char byte=0;assert(::read(fd,&byte,1)==1);
    ::close(fd);
    cancelled.reset(); // joins the same curl producer, including blocked send
    // Old live input still accepts direct bytes, and never claims finite VOD.
    auto live=IptvLiveHttpInput::open(base+"/direct");
    assert(live&&drain(live->takeReadFd())==256&&!live->finiteVodInfo()&&!live->finiteVodComplete());
    assert(live->failureReason().empty());
    auto liveHls=IptvLiveHttpInput::open(base+"/live-rolling.m3u8");
    assert(liveHls&&drain(liveHls->takeReadFd())>0);
    assert(!liveHls->finiteVodInfo()&&!liveHls->finiteVodComplete()&&liveHls->failureReason().empty());
    std::cout<<"Finite playlist admission, unknown duration, missing segment, cancellation and Live direct regression: PASS\n";
}
