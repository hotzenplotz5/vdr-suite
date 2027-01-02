// SPDX-License-Identifier: GPL-3.0-or-later
#include "IptvVodHttpSource.h"
#include "IptvPlaybackIdentity.h"
#include "IptvVodSessionApi.h"
#include "Database.h"
#include "MediaAccessGrantAuthenticator.h"
#include "MediaGatewayHttpServer.h"
#include "MediaHlsArtifactReader.h"
#include "MediaRouteLeaseRepository.h"
#include "MediaSessionIssuanceService.h"
#include <cassert>
#include <iostream>

using namespace vdrsuite::iptv;
namespace {
class Fallback : public IHttpServer {
    HttpServerResponse handleRequest(const HttpServerRequest&) const override {
        HttpServerResponse out;out.statusCode=418;return out;
    }
};
constexpr std::size_t Length=2*1024*1024+57;
std::string bytes(std::size_t offset,std::size_t count) {
    std::string result;
    result.reserve(count);
    const std::string prefix("\0\0\0\x18" "ftypisom",12);
    for(std::size_t i=offset;i<offset+count;++i)
        result+=i<prefix.size()?prefix[i]:static_cast<char>(i%251);
    return result;
}
std::string drain(HttpServerResponse& response) {
    std::string output;
    for(;;) {
        const auto chunk=response.streamBodyRead();
        if(chunk.empty())break;
        assert(chunk.size()<=MediaByteSource::ChunkBytes);
        output+=chunk;
    }
    return output;
}
}
namespace {
struct TempStage {
    int fd=-1;
    TempStage(){char path[]="/tmp/iptv-acquire-XXXXXX";fd=::mkstemp(path);assert(fd>=0);assert(::unlink(path)==0);}
    ~TempStage(){::close(fd);}
    std::uint64_t size() const {struct stat st{};assert(::fstat(fd,&st)==0);return st.st_size;}
    std::string read() const {
        std::string out(size(),'\0');
        std::size_t done=0;
        while(done<out.size()){
            auto n=::pread(fd,out.data()+done,out.size()-done,done);
            assert(n>0);done+=static_cast<std::size_t>(n);
        }
        return out;
    }
};
void acquisition(const std::string& base,MediaByteSource::Clock::time_point deadline) {
    using State=VodAcquisitionState;
    for(const auto* path:{"/acquire","/acquire-mkv","/acquire-webm"}){
        auto origin=IptvVodHttpSource::open(base+path,deadline);assert(origin);
        TempStage stage;std::uint64_t progress=0;unsigned reports=0;
        assert(origin->acquireTo(stage.fd,[]{return false;}).state==State::interrupted);
        assert(origin->acquireTo(-1,[]{return true;}).state==State::stagingFailed);
        auto result=origin->acquireTo(stage.fd,[]{return true;},[&](auto n,auto total){
            assert(n>progress&&n-progress<=MediaByteSource::ChunkBytes&&total==Length);
            progress=n;++reports;
        });
        assert(result.state==State::complete&&result.bytes==Length&&stage.size()==Length);
        assert(progress==Length&&reports>1&&!origin->recentlyRead(std::chrono::minutes(1)));
        auto expected=bytes(0,Length);
        if(std::string(path)!="/acquire"){
            const std::string type=std::string(path)=="/acquire-mkv"?"matroska":"webm";
            std::string children("\x42\x86\x81\x01\x42\x82",6);
            children+=static_cast<char>(0x80|type.size());children+=type;
            std::string header("\x1a\x45\xdf\xa3",4);
            header+=static_cast<char>(0x80|children.size());header+=children;
            expected.replace(0,header.size(),header);
        }
        assert(stage.read()==expected);
        // No overwrite, no accidental continuation of a previously staged object.
        assert(origin->acquireTo(stage.fd,[]{return true;}).state==State::stagingFailed);
        assert(stage.read()==expected);
        origin->revoke();
        assert(origin->acquireTo(stage.fd,[]{return true;}).state==State::interrupted);
    }
    for(const auto* path:{"/acquire-truncated","/acquire-changed","/acquire-wrong-format","/acquire-cancel"}){
        auto origin=IptvVodHttpSource::open(base+path,deadline);assert(origin);
        TempStage stage;bool permitted=true;
        const bool cancel=std::string(path)=="/acquire-cancel";
        auto result=origin->acquireTo(stage.fd,[&]{return permitted;},[&](auto,auto){if(cancel)permitted=false;});
        assert(result.state==(cancel?State::interrupted:State::originFailed));
        assert(result.bytes==stage.size());
        if(cancel||std::string(path)=="/acquire-truncated")assert(result.bytes>0&&result.bytes<Length);
        if(std::string(path)=="/acquire-changed")assert(result.bytes==0);
        if(std::string(path)=="/acquire-wrong-format")assert(result.bytes==Length);
        assert(!origin->recentlyRead(std::chrono::minutes(1)));
    }
    std::cout<<"IPTV finite VOD staged acquisition, cancellation and terminal validation: PASS\n";
}
}

int main(int argc,char** argv) {
    assert(argc==2);
    const std::string base=argv[1];
    const auto deadline=MediaByteSource::Clock::now()+std::chrono::minutes(1);
    acquisition(base,deadline);
    auto source=IptvVodHttpSource::open(base+"/movie?token=private",deadline);
    assert(source&&source->size()==Length&&source->contentType()=="video/mp4");
    assert(!IptvVodHttpSource::open(base+"/no-range",deadline));
    assert(!IptvVodHttpSource::open(base+"/bad-range",deadline));
    assert(!IptvVodHttpSource::open(base+"/wrong-format",deadline));
    assert(!IptvVodHttpSource::open("file:///tmp/fixture",deadline));
    auto changed=IptvVodHttpSource::open(base+"/changed",deadline);
    assert(changed);
    for(const auto* malformed:{"/unknown-ebml","/truncated-ebml","/unknown-size-ebml","/fake-doctype","/duplicate-doctype"})
        assert(!IptvVodHttpSource::open(base+malformed,deadline));
    auto changedReader=changed->openReader(32,100);
    assert(changedReader&&changedReader().empty());
    assert(!source->openReader(Length,1)&&!source->openReader(0,Length+1));

    // Real issuer, route/grant repository, source registry and gateway.
    // No HTTP API composition or client player is claimed by this fixture.
    Database db;assert(db.open(":memory:"));
    MediaSessionRepository repository(db);assert(repository.ensureSchema());
    MediaSessionIssuanceService issuer(repository);
    MediaRouteLeaseRepository routes(db);
    MediaAccessGrantAuthenticator auth(repository,300,60);
    MediaHlsArtifactReader artifacts("/tmp");
    MediaFileSourceRegistry sources;
    MediaByteSessionRuntime sessions(repository,issuer,sources);
    ContinueWatchingRepository history(db);assert(history.ensureSchema());
    const std::string sourceId(32,'a'),generation(32,'b');
    const auto identity="iptv-vod:"+sourceId+":"+generation+":movie:vod_"+sourceId+"_m_p7";
    const auto parsed=parseVodPlaybackIdentity(identity);
    assert(parsed&&parsed->sourceId==sourceId&&parsed->generation==generation&&parsed->type=="movie");
    assert(!parsePlaybackIdentity(identity));
    assert(!parseVodPlaybackIdentity("iptv-vod:"+sourceId+":"+generation+":series:vod_"+sourceId+"_s_p7"));
    assert(!parseVodPlaybackIdentity("iptv-vod:"+sourceId+":"+generation+":episode:vod_"+sourceId+"_m_p7"));
    assert(!parseVodPlaybackIdentity("iptv-vod:"+sourceId+":"+generation+":movie:vod_"+generation+"_m_p7"));
    assert(!parseVodPlaybackIdentity("iptv-vod:"+sourceId+":"+generation+":movie:https://example.test/"));
    const auto request=parseVodSessionRequest("{\"resourceKind\":\"iptv-vod\",\"backendId\":\"default\",\"resourceId\":\""+identity+"\"}");
    assert(request&&!request->stop&&request->resourceId==identity);
    assert(!parseVodSessionRequest("{\"resourceKind\":\"iptv-vod\",\"backendId\":\"default\",\"resourceId\":\""+identity+"\",\"url\":\"http://example.test\"}"));
    const auto key=vodHistoryKey(*request->identity);
    assert(vodHistoryIdentity(key,sourceId,generation)->id==parsed->id);
    assert(!vodHistoryIdentity(key,generation,sourceId));
    assert(history.updateVod("actor-fixture","default",key,41,false,"previous",0).status==
        ContinueWatchingMutationStatus::applied);
    auto issued=createVodSession(sessions,"actor-fixture",*request,source,history.readVod("actor-fixture","default",key));
    assert(issued.statusCode==201&&issued.body.find("\"positionSeconds\":41")!=std::string::npos);
    assert(issued.body.find("token=private")==std::string::npos);
    const auto idStart=issued.body.find("\"id\":\"")+6;
    const auto sessionId=issued.body.substr(idStart,issued.body.find('"',idStart)-idStart);
    assert(!sessionId.empty());
    const auto cookie=issued.headers.at("Set-Cookie");
    assert(cookie.find("HttpOnly")!=std::string::npos);
    const auto stop=parseVodSessionRequest("{\"resourceKind\":\"iptv-vod\",\"backendId\":\"default\",\"sessionId\":\""+sessionId+"\",\"operation\":\"stop\"}");
    assert(stop&&stop->stop);
    assert(stopVodSession(sessions,"another",*stop).statusCode==404);
    assert(sessions.stop("actor-fixture","default","music-track",sessionId)==MediaByteSessionRuntime::Stop::NotFound);
    const auto progressJson="{\"resourceKind\":\"iptv-vod\",\"backendId\":\"default\",\"sessionId\":\""+sessionId+
        "\",\"operation\":\"progress\",\"operationId\":\"p1\",\"positionSeconds\":93,"
        "\"completed\":false,\"expectedRevision\":1}";
    const auto progress=parseVodSessionRequest(progressJson);
    assert(progress&&progress->positionSeconds==93&&progress->expectedRevision==1);
    assert(!parseVodSessionRequest(progressJson.substr(0,progressJson.size()-1)+",\"actorId\":\"other\"}"));
    const VodProgressUpdate update=[&](const std::string& actor,const std::string& backend,const std::string& key,
        int pos,bool done,const std::string& op,std::int64_t rev){
        return history.updateVod(actor,backend,key,pos,done,op,rev);
    };
    assert(updateVodSessionProgress(sessions,"other",*progress,update).statusCode==404);
    auto wrongBackend=*progress;wrongBackend.backend="other";
    assert(updateVodSessionProgress(sessions,"actor-fixture",wrongBackend,update).statusCode==404);
    assert(updateVodSessionProgress(sessions,"actor-fixture",*progress,update).statusCode==200);
    assert(history.readVod("actor-fixture","default",key)->positionSeconds==93);
    const auto historyRequest=parseVodSessionRequest("{\"resourceKind\":\"iptv-vod\",\"backendId\":\"default\","
        "\"operation\":\"history\",\"sourceId\":\""+sourceId+"\",\"generation\":\""+generation+"\"}");
    assert(historyRequest&&historyRequest->operation=="history");
    const auto current=history.listVod("actor-fixture","default",vodHistoryPrefix(sourceId));
    assert(current&&current->size()==1);
    const auto projection=vodHistoryResponse(*historyRequest,*current,[&](const VodPlaybackIdentity& id)->std::optional<VodItem>{
        if(id.id!=parsed->id)return {};
        VodItem item;item.id=id.id;item.title="Fixture title";return item;
    });
    assert(projection.statusCode==200&&projection.body.find("Fixture title")!=std::string::npos);
    assert(projection.body.find("\"positionSeconds\":93")!=std::string::npos&&projection.body.find("token=private")==std::string::npos);
    const auto removed=vodHistoryResponse(*historyRequest,*current,[](const VodPlaybackIdentity&)->std::optional<VodItem>{return {};});
    assert(removed.body.find("\"items\":[]")!=std::string::npos);

    assert(updateVodSessionProgress(sessions,"actor-fixture",*progress,update).statusCode==200);
    auto stale=*progress;stale.operationId="stale";stale.positionSeconds=12;
    assert(updateVodSessionProgress(sessions,"actor-fixture",stale,update).statusCode==409);
    auto completed=*progress;completed.expectedRevision=2;completed.completed=true;completed.positionSeconds=0;completed.operationId="done";
    assert(updateVodSessionProgress(sessions,"actor-fixture",completed,update).statusCode==200);
    assert(history.readVod("actor-fixture","default",key)->completed);

    MediaGatewayHttpServer gateway(std::make_unique<Fallback>(),auth,routes,artifacts,
        "/tmp",nullptr,[&](const std::string& id,const std::string& actor,
        const std::string& backend,bool publicPath){
            const auto stored=repository.findSession(id);
            return publicPath&&stored&&stored->actorId==actor&&stored->backendId==backend&&
                stored->resourceKind=="iptv-vod"&&sources.lookup(id);
        },&sources);
    HttpServerRequest http;
    http.method="GET";http.path="/api/v1/media/sessions/"+sessionId+"/vod/video";
    assert(gateway.handleRequest(http).statusCode==401);
    http.headers["Cookie"]=cookie.substr(0,cookie.find(';'));
    http.headers["Range"]="bytes="+std::to_string(Length)+"-";
    assert(gateway.handleRequest(http).statusCode==416);
    http.headers["Range"]="bytes=0-1,4-5";
    assert(gateway.handleRequest(http).statusCode==400);
    http.headers["Range"]="bytes=17-2000000";
    auto partial=gateway.handleRequest(http);
    assert(partial.statusCode==206&&partial.headers.at("Content-Range")==
        "bytes 17-2000000/"+std::to_string(Length));
    assert(partial.headers.at("Content-Type")=="video/mp4");
    assert(drain(partial)==bytes(17,2000000-17+1));
    assert(source->recentlyRead(std::chrono::seconds(10)));
    http.headers["Range"]="bytes=-57";
    auto suffix=gateway.handleRequest(http);
    assert(suffix.statusCode==206&&drain(suffix)==bytes(Length-57,57));
    http.headers.erase("Range");
    auto full=gateway.handleRequest(http);
    assert(full.statusCode==200&&full.headers.at("Content-Length")==std::to_string(Length));
    assert(drain(full)==bytes(0,Length));
    auto inFlight=gateway.handleRequest(http);
    assert(inFlight.statusCode==200&&!inFlight.streamBodyRead().empty());
    auto finalProgress=*progress;finalProgress.operation="progress-stop";finalProgress.stop=true;
    finalProgress.operationId="last";finalProgress.expectedRevision=3;finalProgress.positionSeconds=12;
    const auto finalResponse=finishVodSessionProgress(sessions,"actor-fixture",finalProgress,update);
    assert(finalResponse.statusCode==200&&finalResponse.body.find("\"positionSeconds\":12")!=std::string::npos);
    assert(finalResponse.headers.at("Set-Cookie").find("Max-Age=0")!=std::string::npos);
    assert(history.readVod("actor-fixture","default",key)->positionSeconds==12);
    assert(inFlight.streamBodyRead().empty()&&!source->available());
    assert(stopVodSession(sessions,"actor-fixture",*stop).statusCode==200);
    assert(updateVodSessionProgress(sessions,"actor-fixture",completed,update).statusCode==404);
    assert(gateway.handleRequest(http).statusCode==401);
    // A competing actor-local checkpoint wins CAS, but cannot prevent release.
    auto second=createVodSession(sessions,"actor-fixture",*request,changed,history.readVod("actor-fixture","default",key));
    assert(second.statusCode==201);
    const auto secondStart=second.body.find("\"id\":\"")+6;
    auto conflictStop=finalProgress;
    conflictStop.sessionId=second.body.substr(secondStart,second.body.find('"',secondStart)-secondStart);
    conflictStop.operationId="stale-close";conflictStop.positionSeconds=7;
    const auto conflictResponse=finishVodSessionProgress(sessions,"actor-fixture",conflictStop,update);
    assert(conflictResponse.statusCode==409&&conflictResponse.headers.count("Set-Cookie"));
    assert(!sessions.activeResource("actor-fixture","default","iptv-vod",conflictStop.sessionId));
    assert(history.readVod("actor-fixture","default",key)->positionSeconds==12);
    // Same issuer/gateway/cookie and range semantics for the two newly
    // supported containers; the returned MIME comes from the EBML header.
    for(const auto& [path,type]:std::vector<std::pair<std::string,std::string>>{
        {"/webm","video/webm"},{"/mkv","video/x-matroska"}}){
        auto alternate=IptvVodHttpSource::open(base+path,deadline);
        assert(alternate&&alternate->size()==Length&&alternate->contentType()==type);
        auto created=createVodSession(sessions,"actor-fixture",*request,alternate);
        assert(created.statusCode==201&&created.body.find("\"contentType\":\""+type+"\"")!=std::string::npos);
        const auto start=created.body.find("\"id\":\"")+6;
        auto release=*stop;
        release.sessionId=created.body.substr(start,created.body.find('"',start)-start);
        HttpServerRequest read;
        read.method="GET";read.path="/api/v1/media/sessions/"+release.sessionId+"/vod/video";
        assert(gateway.handleRequest(read).statusCode==401);
        const auto credential=created.headers.at("Set-Cookie");
        read.headers["Cookie"]=credential.substr(0,credential.find(';'));
        read.headers["Range"]="bytes=0-31";
        auto prefix=gateway.handleRequest(read);
        assert(prefix.statusCode==206&&prefix.headers.at("Content-Type")==type);
        const auto payload=drain(prefix);
        assert(payload.size()==32&&payload.substr(0,4)=="\x1a\x45\xdf\xa3");
        assert(payload.find(path=="/webm"?"webm":"matroska")!=std::string::npos);
        read.headers["Range"]="bytes=-57";
        auto tail=gateway.handleRequest(read);
        assert(tail.statusCode==206&&tail.headers.at("Content-Type")==type);
        assert(drain(tail)==bytes(Length-57,57));
        assert(stopVodSession(sessions,"actor-fixture",release).statusCode==200);
        assert(!alternate->available()&&gateway.handleRequest(read).statusCode==401);
    }
    std::cout<<"IPTV finite VOD HTTP and MediaGateway: PASS\n";
}
