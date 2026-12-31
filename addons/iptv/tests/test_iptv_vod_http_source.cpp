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
int main(int argc,char** argv) {
    assert(argc==2);
    const std::string base=argv[1];
    const auto deadline=MediaByteSource::Clock::now()+std::chrono::minutes(1);
    auto source=IptvVodHttpSource::open(base+"/movie?token=private",deadline);
    assert(source&&source->size()==Length&&source->contentType()=="video/mp4");
    assert(!IptvVodHttpSource::open(base+"/no-range",deadline));
    assert(!IptvVodHttpSource::open(base+"/bad-range",deadline));
    assert(!IptvVodHttpSource::open(base+"/wrong-format",deadline));
    assert(!IptvVodHttpSource::open("file:///tmp/fixture",deadline));
    auto changed=IptvVodHttpSource::open(base+"/changed",deadline);
    assert(changed);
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
    auto issued=createVodSession(sessions,"actor-fixture",*request,source);
    assert(issued.statusCode==201);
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
    assert(stopVodSession(sessions,"actor-fixture",*stop).statusCode==200);
    assert(inFlight.streamBodyRead().empty()&&!source->available());
    assert(stopVodSession(sessions,"actor-fixture",*stop).statusCode==200);
    assert(gateway.handleRequest(http).statusCode==401);
    std::cout<<"IPTV finite VOD HTTP and MediaGateway: PASS\n";
}
