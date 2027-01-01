// SPDX-License-Identifier: GPL-3.0-or-later
#include "FfmpegLiveStreamCommandBuilder.h"
#include "IptvLiveHttpInput.h"
#include "MediaProcessRunner.h"
#include "IptvVodCompatibilitySession.h"
#include "Database.h"
#include "MediaAccessGrantAuthenticator.h"
#include "MediaGatewayHttpServer.h"
#include "MediaHlsArtifactReader.h"
#include "MediaRouteLeaseRepository.h"
#include <fstream>
#include <filesystem>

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
class Fallback : public IHttpServer {
    HttpServerResponse handleRequest(const HttpServerRequest&) const override {
        HttpServerResponse response;response.statusCode=404;return response;
    }
};
void sessionTests(const std::string& base,const std::string& directory){
    const auto report=std::string(std::getenv("FFREPORT")?std::getenv("FFREPORT"):"");
    ::unsetenv("FFREPORT");
    Database db;assert(db.open(":memory:"));
    MediaSessionRepository repository(db);assert(repository.ensureSchema());
    MediaSessionIssuanceService issuer(repository);
    MediaRouteLeaseRepository routes(db);
    MediaAccessGrantAuthenticator auth(repository,300,60);
    MediaHlsArtifactReader artifacts(directory);
    MediaFileSourceRegistry sources;
    MediaByteSessionRuntime sessions(repository,issuer,sources);
    MediaGatewayHttpServer gateway(std::make_unique<Fallback>(),auth,routes,artifacts,
        directory,nullptr,[&](const std::string& id,const std::string& actor,
        const std::string& backend,bool publicPath){
            const auto stored=repository.findSession(id);
            return publicPath&&stored&&stored->actorId==actor&&stored->backendId==backend&&sources.lookup(id);
        },&sources);
    ClientMediaCapabilities client;
    client.protocols={MediaDeliveryProtocol::Progressive};client.containers={MediaContainer::Fmp4};
    client.videoCodecs={MediaCodec::H264};client.audioCodecs={MediaCodec::Aac};
    client.maxVideoWidth=320;client.maxVideoHeight=180;client.maxAudioChannels=2;
    const auto identity="iptv-vod:"+std::string(32,'a')+":"+std::string(32,'b')+
        ":movie:vod_"+std::string(32,'a')+"_m_p1";
    auto request=parseVodSessionRequest("{\"resourceKind\":\"iptv-vod\",\"backendId\":\"default\",\"resourceId\":\""+
        identity+"\",\"presentationProfileId\":\"progressive-fmp4\"}");
    assert(request);
    assert(!prepareVodHls(base+"/rolling.m3u8",client,MediaTranscodePolicy{},directory));
    MediaTranscodePolicyConfig software;software.videoEncoderMode=MediaVideoEncoderMode::Software;
    const MediaTranscodePolicy softwarePolicy(software);
    for(const std::string name:{"ts","fmp4","sw-ts","sw-fmp4","audio-ts","audio-fmp4","sw-audio-ts"}){
        auto capabilities=client;
        if(name.rfind("sw-",0)==0){capabilities.maxVideoWidth=160;capabilities.maxVideoHeight=90;}
        if(name=="audio-fmp4")capabilities.maxAudioChannels=1;
        auto owner=prepareVodHls(base+"/session-"+name+"/index.m3u8",capabilities,softwarePolicy,directory);
        assert(owner);
        if(!report.empty())::setenv("FFREPORT",report.c_str(),1);
        VodProgressState progress{};
        request->resumeCompatibility=true;progress.positionSeconds=12;
        assert(createVodHlsSession(sessions,"fixture-actor",*request,owner,progress).statusCode==422);
        request->resumeCompatibility=false;request->seekCompatibility=true;request->positionSeconds=5;
        assert(createVodHlsSession(sessions,"fixture-actor",*request,owner,progress).statusCode==422);
        request->seekCompatibility=false;request->resumeCompatibility=true;progress.positionSeconds=0;
        const auto response=createVodHlsSession(sessions,"fixture-actor",*request,owner,progress);
        assert(response.statusCode==201&&response.body.find("byteLength")==std::string::npos);
        assert(response.body.find("\"durationSeconds\":null")!=std::string::npos);
        if(name.find("audio-")!=std::string::npos){
            assert(response.body.find("\"presentationTimestampOffsetSeconds\":-60")!=std::string::npos);
            assert(response.body.find("\"positionSeconds\":0")!=std::string::npos);
        }
        assert(response.body.find("\"window\":{\"startSeconds\":0,\"endSeconds\":10}")!=std::string::npos);
        assert(response.body.find("synthetic-secret")==std::string::npos);
        const auto from=response.body.find("\"id\":\"")+6;
        const auto id=response.body.substr(from,response.body.find('"',from)-from);
        assert(!sessions.presentationCompleted(id));
        HttpServerRequest get;get.method="GET";get.path="/api/v1/media/sessions/"+id+"/vod/stream.mp4";
        assert(gateway.handleRequest(get).statusCode==401);
        const auto cookie=response.headers.at("Set-Cookie");
        get.headers["Cookie"]=cookie.substr(0,cookie.find(';'));
        const auto stream=gateway.handleRequest(get);
        assert(stream.statusCode==200&&!stream.streamBodyPath.empty());
        auto direct=get;direct.path="/api/v1/media/sessions/"+id+"/vod/video";
        assert(gateway.handleRequest(direct).statusCode==409);
        std::ifstream input(stream.streamBodyPath,std::ios::binary);
        std::ofstream output(directory+"/session-"+name+".mp4",std::ios::binary);
        output<<input.rdbuf();output.close();
        for(int i=0;i<100&&!sessions.presentationCompleted(id);++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        assert(sessions.presentationCompleted(id));
        assert(sessions.stop("foreign-actor","default","iptv-vod",id)==MediaByteSessionRuntime::Stop::NotFound);
        assert(sessions.stop("fixture-actor","default","iptv-vod",id)==MediaByteSessionRuntime::Stop::Stopped);
        assert(!sources.lookup(id)&&!sessions.presentationCompleted(id));
        assert(!std::filesystem::exists(stream.streamBodyPath));
        assert(gateway.handleRequest(get).statusCode==401);
        ::unsetenv("FFREPORT");
        std::cout<<"HLS "<<name<<" codec probe, MediaSession authorization, FIFO, completion and revoke: PASS\n";
    }
    for(const std::string name:{"ts","fmp4","aes","sw-ts","sw-fmp4","sw-aes","audio-ts","audio-fmp4","sw-audio-ts"}){
        auto capabilities=client;
        if(name.rfind("sw-",0)==0){capabilities.maxVideoWidth=160;capabilities.maxVideoHeight=90;}
        if(name=="audio-fmp4")capabilities.maxAudioChannels=1;
        auto owner=prepareVodHls(base+"/runtime-"+name+"/index.m3u8",capabilities,softwarePolicy,directory,5);
        assert(owner);
        if(!report.empty())::setenv("FFREPORT",report.c_str(),1);
        VodProgressState progress{};
        request->resumeCompatibility=true;request->seekCompatibility=false;
        progress.positionSeconds=6;
        assert(createVodHlsSession(sessions,"fixture-actor",*request,owner,progress).statusCode==422);
        progress.positionSeconds=5;
        if(name=="fmp4"||name=="sw-fmp4"||name=="audio-fmp4"){request->resumeCompatibility=false;request->seekCompatibility=true;request->positionSeconds=5;}
        const auto response=createVodHlsSession(sessions,"fixture-actor",*request,owner,progress);
        assert(response.statusCode==201&&response.body.find("byteLength")==std::string::npos);
        assert(response.body.find("\"durationSeconds\":null")!=std::string::npos);
        assert(response.body.find("\"window\":{\"startSeconds\":0,\"endSeconds\":10}")!=std::string::npos);
        assert(response.body.find("\"presentationTimestampOffsetSeconds\":-60")!=std::string::npos);
        assert(response.body.find("\"positionSeconds\":5")!=std::string::npos);
        assert(response.body.find("replacement-session-restart")!=std::string::npos);
        const auto from=response.body.find("\"id\":\"")+6;
        const auto id=response.body.substr(from,response.body.find('"',from)-from);
        HttpServerRequest get;get.method="GET";get.path="/api/v1/media/sessions/"+id+"/vod/stream.mp4";
        assert(gateway.handleRequest(get).statusCode==401);
        const auto cookie=response.headers.at("Set-Cookie");
        get.headers["Cookie"]=cookie.substr(0,cookie.find(';'));
        const auto stream=gateway.handleRequest(get);
        assert(stream.statusCode==200&&!stream.streamBodyPath.empty());
        auto evidenceRequest=*request;
        evidenceRequest.operation="progress";evidenceRequest.sessionId=id;
        evidenceRequest.positionSeconds=10;evidenceRequest.operationId="verified-hls-end";
        int calls=0;
        const VodProgressUpdate progressUpdate=[&](const std::string&,const std::string&,const std::string&,
            int position,bool completed,const std::string&,std::int64_t revision){
            assert(position==(completed?0:10));++calls;
            return ContinueWatchingMutationResult{ContinueWatchingMutationStatus::applied,revision+1};
        };
        const auto pending=updateVodSessionProgress(sessions,"fixture-actor",evidenceRequest,progressUpdate);
        assert(pending.statusCode==200&&pending.body.find("presentationCompleted")==std::string::npos);
        assert(updateVodSessionProgress(sessions,"foreign-actor",evidenceRequest,progressUpdate).statusCode==404&&calls==1);
        std::ifstream input(stream.streamBodyPath,std::ios::binary);
        std::ofstream output(directory+"/runtime-"+name+".mp4",std::ios::binary);
        output<<input.rdbuf();output.close();
        // Verified suffix delivery + successful child exit confirm THIS
        // presentation, not full acquisition from source zero. The server
        // only returns evidence, not an automatic watched mutation.
        for(int i=0;i<100&&!sessions.presentationCompleted(id);++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        assert(sessions.presentationCompleted(id));
        evidenceRequest.expectedRevision=1;evidenceRequest.operationId="confirmed-hls-end";
        const auto terminal=updateVodSessionProgress(sessions,"fixture-actor",evidenceRequest,progressUpdate);
        assert(terminal.statusCode==200&&terminal.body.find("\"presentationCompleted\":true")!=std::string::npos);
        assert(terminal.body.find("\"completed\":false")!=std::string::npos&&calls==2);
        evidenceRequest.expectedRevision=2;evidenceRequest.operationId="watched-hls";
        evidenceRequest.completed=true;evidenceRequest.positionSeconds=0;
        const auto watched=updateVodSessionProgress(sessions,"fixture-actor",evidenceRequest,progressUpdate);
        assert(watched.statusCode==200&&watched.body.find("\"completed\":true")!=std::string::npos&&calls==3);
        assert(sessions.stop("fixture-actor","default","iptv-vod",id)==MediaByteSessionRuntime::Stop::Stopped);
        assert(gateway.handleRequest(get).statusCode==401&&!sessions.presentationCompleted(id));
        assert(updateVodSessionProgress(sessions,"fixture-actor",evidenceRequest,progressUpdate).statusCode==404&&calls==3);
        ::unsetenv("FFREPORT");
        std::cout<<"HLS "<<name<<" replacement MediaSession, suffix completion evidence + authorized CAS: PASS\n";
    }
    request->seekCompatibility=false;request->resumeCompatibility=false;
    // Actual later-start cancellation and failed terminal transfer must
    // never produce successful presentation evidence.
    for(const std::string name:{"runtime-cancel","runtime-broken"}){
        auto owner=prepareVodHls(base+"/"+name+"/index.m3u8",client,MediaTranscodePolicy{},directory,5);
        assert(owner);
        request->seekCompatibility=true;request->positionSeconds=5;
        const auto response=createVodHlsSession(sessions,"fixture-actor",*request,owner,std::nullopt);
        assert(response.statusCode==201);
        const auto from=response.body.find("\"id\":\"")+6;
        const auto id=response.body.substr(from,response.body.find('"',from)-from);
        auto source=sources.lookup(id);assert(source&&!sessions.presentationCompleted(id));
        if(name=="runtime-broken"){
            HttpServerRequest get;get.method="GET";get.path="/api/v1/media/sessions/"+id+"/vod/stream.mp4";
            const auto cookie=response.headers.at("Set-Cookie");
            get.headers["Cookie"]=cookie.substr(0,cookie.find(';'));
            const auto stream=gateway.handleRequest(get);
            assert(stream.statusCode==200&&!stream.streamBodyPath.empty());
            std::ifstream input(stream.streamBodyPath,std::ios::binary);
            std::ofstream discard(directory+"/runtime-broken.mp4",std::ios::binary);
            discard<<input.rdbuf();discard.close();
            for(int i=0;i<100&&source->available();++i)
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            assert(!source->available());
        }
        assert(!sessions.presentationCompleted(id));
        assert(sessions.stop("fixture-actor","default","iptv-vod",id)==MediaByteSessionRuntime::Stop::Stopped);
        assert(!source->available()&&!source->presentationCompleted());
    }
    request->seekCompatibility=false;
    std::cout<<"HLS replacement cancellation and missing terminal segment never confirm completion: PASS\n";
    // Stop a live worker before its FIFO is opened by a viewer. The
    // canonical owner must release the socket, child, workspace and grant.
    auto cancelled=prepareVodHls(base+"/session-cancel.m3u8",client,MediaTranscodePolicy{},directory);
    assert(cancelled);
    request->resumeCompatibility=false;
    const auto response=createVodHlsSession(sessions,"fixture-actor",*request,cancelled,std::nullopt);
    assert(response.statusCode==201);
    assert(response.body.find("\"window\"")==std::string::npos);
    assert(response.body.find("\"durationSeconds\":null")!=std::string::npos);
    const auto from=response.body.find("\"id\":\"")+6;
    const auto id=response.body.substr(from,response.body.find('"',from)-from);
    assert(!sessions.presentationCompleted(id));
    auto source=sources.lookup(id);assert(source&&source->streamOnly()&&source->size()==0);
    assert(sessions.stop("fixture-actor","default","iptv-vod",id)==MediaByteSessionRuntime::Stop::Stopped);
    assert(!source->available()&&!source->presentationCompleted()&&!sources.lookup(id));
    assert(!std::filesystem::exists(std::filesystem::path(directory)/id));
    std::cout<<"HLS MediaSession cancellation before reader attachment: PASS\n";
    if(!report.empty())::setenv("FFREPORT",report.c_str(),1);
}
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
void boundaryTests(const std::string& base,const std::string& directory){
    const auto report=std::string(std::getenv("FFREPORT")?std::getenv("FFREPORT"):"");
    ::unsetenv("FFREPORT");
    const FfprobeRecordingSource parser;
    assert(parser.parseVodHlsBoundary("pts_time=0.000000|flags=K__\n")==0);
    for(const auto* malformed:{"pts_time=1.000000|flags=___","pts_time=N/A|flags=K__",
        "pts_time=1.000000|flags=KD_","pts_time=-1.000000|flags=K__",
        "pts_time=1.000000|flags=K__\npts_time=2.000000|flags=K__"})
        assert(!parser.parseVodHlsBoundary(malformed));
    ClientMediaCapabilities client;
    client.protocols={MediaDeliveryProtocol::Progressive};client.containers={MediaContainer::Fmp4};
    client.videoCodecs={MediaCodec::H264};client.audioCodecs={MediaCodec::Aac};
    client.maxVideoWidth=320;client.maxVideoHeight=180;client.maxAudioChannels=2;
    for(const std::string name:{"ts","fmp4","bad","aes"}){
        const auto locator=base+"/seek-"+name+"/index.m3u8";
        auto reference=IptvLiveHttpInput::openFiniteVod(locator,320,180,180);
        assert(reference);
        const auto fd=reference->takeReadFd();assert(fd>=0);
        const auto firstPrefix=peekFiniteVodPrefix(*reference,fd);
        const auto first=reference->finiteVodInfo();
        assert(first&&first->manifestFingerprint&&first->independentSegments&&first->selectedMediaSequence==first->firstMediaSequence);
        const auto firstPts=probeVodHlsBoundary(firstPrefix,first->fragmentedMp4);
        assert(firstPts);
        ::close(fd);reference.reset();
        auto suffix=IptvLiveHttpInput::openFiniteVodAt(locator,*first->manifestFingerprint,5000000,320,180,180);
        assert(suffix);
        const auto reader=suffix->takeReadFd();assert(reader>=0);
        const auto prefix=peekFiniteVodPrefix(*suffix,reader);
        const auto selected=suffix->finiteVodInfo();
        assert(selected&&selected->selectedMediaSequence==first->firstMediaSequence+2);
        assert(selected->selectedStartMicroseconds==(name=="bad"?4500000:4000000));
        const auto pts=probeVodHlsBoundary(prefix,selected->fragmentedMp4);assert(pts);
        const auto measured=verifyVodHlsBoundary(*first,*selected,*firstPts,*pts);
        if(name=="bad"){
            assert(!measured);
            ::close(reader);suffix.reset();
            std::cout<<"HLS declared timestamp disagrees with actual key packet: rejected\n";
            continue;
        }
        assert(measured&&*measured==4000000);
        assert(!verifyVodHlsBoundary(*first,*selected,*firstPts,*pts+1001));
        auto wrong=*selected;(*wrong.manifestFingerprint)[0]^=1;
        assert(!verifyVodHlsBoundary(*first,wrong,*firstPts,*pts));
        const auto profile=selectVodHlsProfile(probeVodHlsPrefix(prefix,selected->fragmentedMp4),client,MediaTranscodePolicy{});
        assert(profile.available&&profile.adaptationClass==MediaAdaptationClass::Remux);
        const auto plan=FfmpegLiveStreamCommandBuilder().buildInheritedFiniteHls(
            profile,selected->fragmentedMp4,directory+"/seek-"+name+".mp4");
        assert(plan.valid);
        if(!report.empty())::setenv("FFREPORT",report.c_str(),1);
        const auto child=MediaProcessRunner().spawnLogged(plan.argv,directory,
            directory+"/seek-"+name+".log",reader,MediaProcessEnvironment::WithoutFfmpegReport);
        ::close(reader);assert(child>0);
        int status=0;assert(::waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==0);
        assert(suffix->finiteVodSelectionComplete()&&!suffix->finiteVodComplete());
        ::unsetenv("FFREPORT");
        auto different=IptvLiveHttpInput::openFiniteVodAt(locator,*wrong.manifestFingerprint,5000000,320,180,180);
        assert(different&&drain(different->takeReadFd())==0&&!different->finiteVodInfo());
        assert(different->failureReason()=="iptv_hls_vod_seek_unavailable");
        auto outside=IptvLiveHttpInput::openFiniteVodAt(locator,*first->manifestFingerprint,10000000,320,180,180);
        assert(outside&&drain(outside->takeReadFd())==0&&!outside->finiteVodInfo());
        assert(outside->failureReason()=="iptv_hls_vod_seek_unavailable");
        std::cout<<"HLS "<<name<<" 5s request -> verified 4s segment and suffix worker: PASS\n";
    }
    // Ordinary playback without independence or exact duration evidence is
    // unchanged, but random segment entry is not admitted.
    for(const std::string name:{"no-independent","unknown"}){
        const auto locator=base+"/seek-"+name+"/index.m3u8";
        auto regular=IptvLiveHttpInput::openFiniteVod(locator,320,180,180);
        assert(regular&&drain(regular->takeReadFd())>0);
        const auto info=regular->finiteVodInfo();
        assert(info&&info->manifestFingerprint&&(name=="unknown"?!info->declaredDurationMicroseconds:!info->independentSegments));
        auto denied=IptvLiveHttpInput::openFiniteVodAt(locator,*info->manifestFingerprint,1000000,320,180,180);
        assert(denied&&drain(denied->takeReadFd())==0&&!denied->finiteVodInfo());
        assert(denied->failureReason()=="iptv_hls_vod_seek_unavailable");
    }
    if(!report.empty())::setenv("FFREPORT",report.c_str(),1);
}

}

int main(int argc,char** argv) {
    assert(argc==3);
    const std::string base=argv[1],directory=argv[2];
    sessionTests(base,directory);
    boundaryTests(base,directory);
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
