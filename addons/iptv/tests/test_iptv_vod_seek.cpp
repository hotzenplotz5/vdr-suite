// SPDX-License-Identifier: GPL-3.0-or-later
#include "Database.h"
#include "FfmpegLiveStreamCommandBuilder.h"
#include "IptvVodCompatibility.h"
#include "IptvVodCompatibilitySession.h"
#include <curl/curl.h>
#include "IptvVodHttpSource.h"
#include "MediaAccessGrantAuthenticator.h"
#include "MediaByteSessionRuntime.h"
#include "MediaGatewayHttpServer.h"
#include "MediaHlsArtifactReader.h"
#include "MediaProcessRunner.h"
#include "MediaRouteLeaseRepository.h"
#include "SimpleHttpListener.h"

#include <arpa/inet.h>
#include <atomic>
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <sys/wait.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

namespace {
class Fallback : public IHttpServer {
    HttpServerResponse handleRequest(const HttpServerRequest&) const override {
        HttpServerResponse response; response.statusCode=404; return response;
    }
};
}

int main(int argc, char** argv)
{
    using namespace vdrsuite::iptv;
    assert(argc == 4);
    const int port = std::stoi(argv[2]);
    const std::string directory = argv[3];
    auto source = IptvVodHttpSource::open(argv[1],
        MediaByteSource::Clock::now()+std::chrono::minutes(2));
    assert(source && source->contentType() == "video/x-matroska");
    const auto probe = probeVodEbml(*source);
    assert(probe.valid && probe.source.videoStreams.size() == 1);
    ClientMediaCapabilities client;
    client.protocols = {MediaDeliveryProtocol::Progressive};
    client.containers = {MediaContainer::Fmp4};
    client.videoCodecs = {MediaCodec::H264};
    client.audioCodecs = {MediaCodec::Aac};
    const auto profile = selectVodEbmlProfile(probe, client, MediaTranscodePolicy{});
    assert(profile.available && profile.adaptationClass == MediaAdaptationClass::Remux);
    // FFprobe itself has no credential, so inject the report environment
    // only after it exits. The credential-bearing child must suppress it.
    const std::string report="file="+directory+"/private-report.log:level=48";
    assert(::setenv("FFREPORT",report.c_str(),1)==0);

    Database db; assert(db.open(":memory:"));
    MediaSessionRepository repository(db); assert(repository.ensureSchema());
    MediaSessionIssuanceService issuer(repository);
    MediaRouteLeaseRepository routes(db);
    MediaAccessGrantAuthenticator auth(repository,300,60);
    MediaHlsArtifactReader artifacts(directory);
    MediaFileSourceRegistry sources;
    MediaByteSessionRuntime sessions(repository,issuer,sources);
    const MediaSessionIssuanceRequest request{"fixture-actor","default","iptv-vod",
        "fixture-resource","vod-progressive-direct","iptv",300};
    auto created = sessions.create(request,source,"iptv_vod");
    assert(created.status == 201 && created.issuance.issued);
    auto& session = created.issuance.session;

    MediaGatewayHttpServer gateway(std::make_unique<Fallback>(),auth,routes,artifacts,
        directory,nullptr,[&](const std::string& id,const std::string& actor,
        const std::string& backend,bool publicPath){
            const auto stored=repository.findSession(id);
            return publicPath && stored && stored->actorId==actor &&
                stored->backendId==backend && stored->resourceKind=="iptv-vod" && sources.lookup(id);
        },&sources);

    std::atomic<bool> stop{false};
    SimpleHttpListener listener("127.0.0.1",port,gateway,[&]{return stop.load();});
    int listenerResult=-1;
    std::thread server([&]{listenerResult=listener.runUntilStopped();});
    bool ready=false;
    for(int attempt=0;attempt<100&&!ready;++attempt) {
        const int fd=::socket(AF_INET,SOCK_STREAM|SOCK_CLOEXEC,0);
        assert(fd>=0);
        sockaddr_in address{};address.sin_family=AF_INET;
        address.sin_port=htons(static_cast<uint16_t>(port));
        address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
        ready=::connect(fd,reinterpret_cast<sockaddr*>(&address),sizeof(address))==0;
        ::close(fd);
        if(!ready)std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    assert(ready);

    const auto plan = FfmpegLiveStreamCommandBuilder().buildInheritedMatroskaSeek(
        profile,directory+"/seek.mp4");
    assert(plan.valid);
    for(const auto& arg:plan.argv) {
        assert(arg.find(session.accessCredential)==std::string::npos);
        assert(arg.find(argv[1])==std::string::npos);
        assert(arg.find(session.sessionId)==std::string::npos);
    }
    const auto run = [&](bool revoked){
        const std::string output=directory+(revoked?"/revoked.mp4":"/seek.mp4");
        const std::string log=directory+(revoked?"/revoked.log":"/seek.log");
        MediaProcessRunner runner;
        const pid_t child=startVodSeekWorker(session,port,30000,profile,directory,output,log);
        assert(child>0);
        const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(30);
        int status=0;
        pid_t waited=0;
        do {
            waited=::waitpid(child,&status,WNOHANG);
            if(waited==0)std::this_thread::sleep_for(std::chrono::milliseconds(20));
        } while((waited==0 || (waited<0 && errno==EINTR)) && std::chrono::steady_clock::now()<end);
        if(waited!=child)runner.terminateAndWait(child,std::chrono::milliseconds(50));
        std::ifstream input(log);
        std::ostringstream content; content<<input.rdbuf();
        assert(content.str().find(session.accessCredential)==std::string::npos);
        assert(content.str().find(argv[1])==std::string::npos);
        if(!revoked && (waited!=child || !WIFEXITED(status) || WEXITSTATUS(status)!=0))
            std::cerr<<content.str();
        return waited==child && WIFEXITED(status) && WEXITSTATUS(status)==0;
    };
    assert(startVodSeekWorker(session,-1,30000,profile,directory,
        directory+"/invalid.mp4",directory+"/invalid.log")==-1);
    IssuedMediaSession invalid;
    invalid.sessionId=session.sessionId;
    invalid.grantId=session.grantId;
    invalid.accessCredential=session.accessCredential;
    invalid.accessCredential.back()='\n';
    assert(startVodSeekWorker(invalid,port,30000,profile,directory,
        directory+"/invalid.mp4",directory+"/invalid.log")==-1);
    auto result=run(false);
    assert(result);
    assert(source->recentlyRead(std::chrono::seconds(10)));
    assert(sessions.stop("fixture-actor","default","iptv-vod",session.sessionId)==
        MediaByteSessionRuntime::Stop::Stopped);
    assert(!source->available());
    // The exact same credential is no longer usable after canonical stop.
    result=run(true);
    assert(!result);
    // The real API composition now owns one adapted session and exposes the
    // existing progressive media contract, without pretending to have a
    // finite output byte length. Feed the gateway FIFO to a real HTTP client.
    auto compatSource=IptvVodHttpSource::open(std::string(argv[1])+"-compat",
        MediaByteSource::Clock::now()+std::chrono::minutes(2));
    assert(compatSource);
    const auto identity="iptv-vod:"+std::string(32,'a')+":"+std::string(32,'b')+
        ":movie:vod_"+std::string(32,'a')+"_m_p1";
    const auto requestCompat=parseVodSessionRequest("{\"resourceKind\":\"iptv-vod\",\"backendId\":\"default\",\"resourceId\":\""+
        identity+"\",\"presentationProfileId\":\"progressive-fmp4\"}");
    assert(requestCompat&&requestCompat->compatibility);
    const auto response=createVodCompatibilitySession(sessions,"fixture-actor",*requestCompat,
        compatSource,profile,std::nullopt,directory,port);
    assert(response.statusCode==201&&response.body.find("byteLength")==std::string::npos);
    const auto from=response.body.find("\"id\":\"")+6;
    const auto compatId=response.body.substr(from,response.body.find('"',from)-from);
    HttpServerRequest denied;
    denied.method="GET";denied.path="/api/v1/media/sessions/"+compatId+"/vod/stream.mp4";
    assert(gateway.handleRequest(denied).statusCode==401);
    auto evidenceRequest=*requestCompat;
    evidenceRequest.operation="progress";evidenceRequest.sessionId=compatId;
    evidenceRequest.positionSeconds=12;evidenceRequest.operationId="test-progress";
    int calls=0;
    const VodProgressUpdate progressUpdate=[&](const std::string&,const std::string&,const std::string&,
            int position,bool completed,const std::string&,std::int64_t revision){
        assert(position==12&&!completed);++calls;
        return ContinueWatchingMutationResult{ContinueWatchingMutationStatus::applied,revision+1};
    };
    assert(!sessions.presentationCompleted(compatId));
    const auto pendingProgress=updateVodSessionProgress(sessions,"fixture-actor",evidenceRequest,progressUpdate);
    assert(pendingProgress.statusCode==200&&pendingProgress.body.find("presentationCompleted")==std::string::npos);
    assert(updateVodSessionProgress(sessions,"foreign-actor",evidenceRequest,progressUpdate).statusCode==404&&calls==1);
    assert(response.body.find(argv[1])==std::string::npos);
    const auto url="http://127.0.0.1:"+std::to_string(port)+"/api/v1/media/sessions/"+compatId+"/vod/stream.mp4";
    const auto cookie=response.headers.at("Set-Cookie");
    const auto cookieValue=cookie.substr(0,cookie.find(';'));
    auto* curl=curl_easy_init();assert(curl);
    auto* file=std::fopen((directory+"/compat.mp4").c_str(),"wb");assert(file);
    curl_easy_setopt(curl,CURLOPT_URL,url.c_str());
    curl_easy_setopt(curl,CURLOPT_PROXY,"");
    curl_easy_setopt(curl,CURLOPT_COOKIE,cookieValue.c_str());
    curl_easy_setopt(curl,CURLOPT_WRITEDATA,file);
    curl_easy_setopt(curl,CURLOPT_TIMEOUT,30L);
    assert(curl_easy_perform(curl)==CURLE_OK);
    long status=0;curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,&status);assert(status==200);
    std::fclose(file);curl_easy_cleanup(curl);
    // EOF on the socket can precede waitpid by a few scheduling ticks.
    // Wait only in the fixture; the production progress path never blocks.
    for(int n=0;n<100&&!sessions.presentationCompleted(compatId);++n)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    assert(sessions.presentationCompleted(compatId));
    evidenceRequest.expectedRevision=1;evidenceRequest.operationId="test-terminal";
    const auto terminal=updateVodSessionProgress(sessions,"fixture-actor",evidenceRequest,progressUpdate);
    assert(terminal.statusCode==200&&terminal.body.find("\"presentationCompleted\":true")!=std::string::npos);
    assert(terminal.body.find("\"completed\":false")!=std::string::npos&&calls==2);
    assert(sessions.stop("fixture-actor","default","iptv-vod",compatId)==MediaByteSessionRuntime::Stop::Stopped);
    assert(!compatSource->available()&& !sources.lookup(compatId));
    assert(!std::filesystem::exists(std::filesystem::path(directory)/compatId));
    denied.headers["Cookie"]=cookieValue;
    assert(gateway.handleRequest(denied).statusCode==401);
    assert(!sessions.presentationCompleted(compatId));
    assert(updateVodSessionProgress(sessions,"fixture-actor",evidenceRequest,progressUpdate).statusCode==404&&calls==2);
    // Test actual cancellation and a failed FFmpeg process, retaining the
    // valid origin and session owner. A bound but non-listening loopback
    // port makes the FFmpeg input connection fail deterministically.
    const int refused=::socket(AF_INET,SOCK_STREAM|SOCK_CLOEXEC,0);
    assert(refused>=0);
    sockaddr_in refusedAddress{};refusedAddress.sin_family=AF_INET;
    refusedAddress.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    assert(::bind(refused,reinterpret_cast<sockaddr*>(&refusedAddress),sizeof(refusedAddress))==0);
    socklen_t addressLength=sizeof(refusedAddress);
    assert(::getsockname(refused,reinterpret_cast<sockaddr*>(&refusedAddress),&addressLength)==0);
    for(const bool cancel:{true,false}){
        auto failureSource=IptvVodHttpSource::open(std::string(argv[1])+"-compat",
            MediaByteSource::Clock::now()+std::chrono::minutes(2));
        assert(failureSource);
        const auto failure=createVodCompatibilitySession(sessions,"fixture-actor",*requestCompat,
            failureSource,profile,std::nullopt,directory,cancel?port:ntohs(refusedAddress.sin_port));
        assert(failure.statusCode==201);
        const auto from=failure.body.find("\"id\":\"")+6;
        const auto id=failure.body.substr(from,failure.body.find('"',from)-from);
        auto owner=sources.lookup(id);assert(owner);
        if(!cancel){
            for(int n=0;n<200&&owner->available();++n)
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            assert(!owner->available());
            evidenceRequest.sessionId=id;
            const auto incomplete=updateVodSessionProgress(sessions,"fixture-actor",evidenceRequest,progressUpdate);
            assert(incomplete.statusCode==200&&incomplete.body.find("presentationCompleted")==std::string::npos);
        }
        assert(!sessions.presentationCompleted(id));
        assert(sessions.stop("fixture-actor","default","iptv-vod",id)==MediaByteSessionRuntime::Stop::Stopped);
        assert(!owner->presentationCompleted()&&!sessions.presentationCompleted(id));
    }
    ::close(refused);
    std::cout<<"IPTV VOD worker completion evidence: success, failure, cancellation and ownership PASS\n";
    // Real non-keyframe resume with an already-selected software video
    // transcode, a nonzero source start timestamp and audio preroll.
    auto resumeSource=IptvVodHttpSource::open(std::string(argv[1])+"-resume",
        MediaByteSource::Clock::now()+std::chrono::minutes(2));
    assert(resumeSource);
    assert(::unsetenv("FFREPORT")==0);
    const auto resumeProbe=probeVodEbml(*resumeSource);
    assert(::setenv("FFREPORT",report.c_str(),1)==0);
    assert(resumeProbe.valid&&resumeProbe.vodStartTimeMs&&*resumeProbe.vodStartTimeMs>4000);
    MediaTranscodePolicyConfig software;
    software.videoEncoderMode=MediaVideoEncoderMode::Software;
    software.globalPresetMode=MediaTranscodePresetMode::Veryfast;
    const auto resumeProfile=selectVodEbmlProfile(resumeProbe,client,MediaTranscodePolicy(software));
    assert(resumeProfile.available&&resumeProfile.videoAction==MediaTrackAction::Transcode);
    const auto resumeJson="{\"resourceKind\":\"iptv-vod\",\"backendId\":\"default\",\"resourceId\":\""+
        identity+"\",\"presentationProfileId\":\"progressive-fmp4\",\"resume\":true}";
    const auto parsedResume=parseVodSessionRequest(resumeJson);
    assert(parsedResume&&parsedResume->resumeCompatibility);
    assert(!parseVodSessionRequest(resumeJson.substr(0,resumeJson.size()-1)+",\"positionSeconds\":7}"));
    const auto seekJson=resumeJson.substr(0,resumeJson.find(",\"resume\""))+",\"positionSeconds\":7}";
    const auto parsedSeek=parseVodSessionRequest(seekJson);
    assert(parsedSeek&&parsedSeek->seekCompatibility&&!parsedSeek->resumeCompatibility&&parsedSeek->positionSeconds==7);
    assert(!parseVodSessionRequest(seekJson.substr(0,seekJson.size()-2)+"-1}"));
    assert(!parseVodSessionRequest(seekJson.substr(0,seekJson.size()-2)+"1.5}"));
    assert(!parseVodSessionRequest(seekJson.substr(0,seekJson.find(",\"presentationProfileId\""))+",\"positionSeconds\":7}"));
    const auto zeroSeek=parseVodSessionRequest(seekJson.substr(0,seekJson.size()-2)+"0}");
    assert(zeroSeek&&zeroSeek->seekCompatibility&&zeroSeek->positionSeconds==0);
    const auto resumeRequest=*parsedResume;
    const VodProgressState saved{vodHistoryKey(*resumeRequest.identity),7,false,1,{}};
    // A missing source clock must not silently overwrite the checkpoint.
    assert(createVodCompatibilitySession(sessions,"fixture-actor",resumeRequest,resumeSource,resumeProfile,
        saved,directory,port,std::nullopt).statusCode==422);
    const auto resumed=createVodCompatibilitySession(sessions,"fixture-actor",resumeRequest,resumeSource,
        resumeProfile,saved,directory,port,resumeProbe.vodStartTimeMs);
    assert(resumed.statusCode==201);
    assert(resumed.body.find("\"presentationBasePositionSeconds\":7")!=std::string::npos);
    const auto resumeFrom=resumed.body.find("\"id\":\"")+6;
    const auto resumeId=resumed.body.substr(resumeFrom,resumed.body.find('"',resumeFrom)-resumeFrom);
    const auto resumeUrl="http://127.0.0.1:"+std::to_string(port)+"/api/v1/media/sessions/"+resumeId+"/vod/stream.mp4";
    const auto resumeCookie=resumed.headers.at("Set-Cookie");
    const auto resumeCookieValue=resumeCookie.substr(0,resumeCookie.find(';'));
    curl=curl_easy_init();assert(curl);
    file=std::fopen((directory+"/resume.mp4").c_str(),"wb");assert(file);
    curl_easy_setopt(curl,CURLOPT_URL,resumeUrl.c_str());
    curl_easy_setopt(curl,CURLOPT_PROXY,"");
    curl_easy_setopt(curl,CURLOPT_COOKIE,resumeCookieValue.c_str());
    curl_easy_setopt(curl,CURLOPT_WRITEDATA,file);
    curl_easy_setopt(curl,CURLOPT_TIMEOUT,30L);
    assert(curl_easy_perform(curl)==CURLE_OK);
    curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,&status);assert(status==200);
    std::fclose(file);curl_easy_cleanup(curl);
    assert(sessions.stop("fixture-actor","default","iptv-vod",resumeId)==MediaByteSessionRuntime::Stop::Stopped);
    assert(!resumeSource->available()&&!sources.lookup(resumeId));
    for(const int checkpoint:{7,1}){
        const auto suffix=checkpoint==7?"-copy":"-copy-early";
        auto copySource=IptvVodHttpSource::open(std::string(argv[1])+suffix,
            MediaByteSource::Clock::now()+std::chrono::minutes(2));
        assert(copySource);
        assert(::unsetenv("FFREPORT")==0);
        const auto copyProbe=probeVodEbml(*copySource);
        assert(::setenv("FFREPORT",report.c_str(),1)==0);
        assert(copyProbe.valid&&copyProbe.vodStartTimeMs&&*copyProbe.vodStartTimeMs>4000);
        const auto copyProfile=selectVodEbmlProfile(copyProbe,client,MediaTranscodePolicy{});
        assert(copyProfile.available&&copyProfile.videoAction==MediaTrackAction::Copy&&copyProfile.audioAction==MediaTrackAction::Copy);
        auto copySaved=saved;copySaved.positionSeconds=checkpoint==7?2:checkpoint;
        const auto& copyRequest=checkpoint==7?*parsedSeek:resumeRequest;
        if(checkpoint==7)assert(createVodCompatibilitySession(sessions,"fixture-actor",copyRequest,copySource,
            copyProfile,copySaved,directory,port,std::nullopt).statusCode==422);
        const auto copied=createVodCompatibilitySession(sessions,"fixture-actor",copyRequest,copySource,
            copyProfile,copySaved,directory,port,copyProbe.vodStartTimeMs);
        assert(copied.statusCode==201);
        assert(copied.body.find("\"presentationBasePositionSeconds\":0")!=std::string::npos);
        assert(copied.body.find("\"presentationTimestampOffsetSeconds\":-60")!=std::string::npos);
        assert(copied.body.find("\"positionSeconds\":"+std::to_string(checkpoint))!=std::string::npos);
        assert(copied.body.find("\"mode\":\"replacement-session-restart\"")!=std::string::npos);
        assert(copied.body.find("\"progress\":{\"positionSeconds\":"+std::to_string(copySaved.positionSeconds))!=std::string::npos);
        const auto copyFrom=copied.body.find("\"id\":\"")+6;
        const auto copyId=copied.body.substr(copyFrom,copied.body.find('"',copyFrom)-copyFrom);
        const auto copyUrl="http://127.0.0.1:"+std::to_string(port)+"/api/v1/media/sessions/"+copyId+"/vod/stream.mp4";
        const auto copyCookie=copied.headers.at("Set-Cookie");
        const auto copyCookieValue=copyCookie.substr(0,copyCookie.find(';'));
        curl=curl_easy_init();assert(curl);
        file=std::fopen((directory+"/resume"+suffix+".mp4").c_str(),"wb");assert(file);
        curl_easy_setopt(curl,CURLOPT_URL,copyUrl.c_str());
        curl_easy_setopt(curl,CURLOPT_PROXY,"");
        curl_easy_setopt(curl,CURLOPT_COOKIE,copyCookieValue.c_str());
        curl_easy_setopt(curl,CURLOPT_WRITEDATA,file);
        curl_easy_setopt(curl,CURLOPT_TIMEOUT,30L);
        assert(curl_easy_perform(curl)==CURLE_OK);
        curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,&status);assert(status==200);
        std::fclose(file);curl_easy_cleanup(curl);
        assert(sessions.stop("fixture-actor","default","iptv-vod",copyId)==MediaByteSessionRuntime::Stop::Stopped);
        assert(!copySource->available()&&!sources.lookup(copyId));
    }
    stop.store(true);
    server.join();
    assert(listenerResult==0);
    std::cout<<"IPTV seek worker through existing authenticated MediaGateway: PASS\n";
}
