// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "IptvBrowseApi.h"
#include "IptvPlaybackIdentity.h"
#include "IptvVodHttpSource.h"
#include "MediaAccessCredentialHttp.h"
#include "MediaByteSessionRuntime.h"
#include "MediaPlaybackContract.h"

namespace vdrsuite::iptv {
struct VodSessionRequest {
    std::string backend,resourceId,sessionId;
    bool stop=false;
    std::optional<VodPlaybackIdentity> identity;
};

// One exact, flat public request. No URLs or provider credentials accepted.
inline std::optional<VodSessionRequest> parseVodSessionRequest(const std::string& body){
    if(body.size()>2048)return {};
    agent::osd_json::Cursor c(body);
    if(!c.consume('{'))return {};
    std::map<std::string,std::string> fields;
    if(c.consumeIf('}'))return {};
    do {
        std::string key,value;
        if(!c.string(key,32)||!c.consume(':')||!c.string(value,256)||
            !fields.emplace(key,std::move(value)).second)return {};
        if(c.consumeIf('}'))break;
        if(!c.consume(','))return {};
    }while(true);
    if(!c.finished()||fields["resourceKind"]!="iptv-vod"||!browse_detail::token(fields["backendId"],128))return {};
    VodSessionRequest q;q.backend=fields["backendId"];
    if(fields.count("operation")){
        if(fields["operation"]!="stop"||fields.size()!=4||
            !browse_detail::token(fields["sessionId"],128))return {};
        q.stop=true;q.sessionId=fields["sessionId"];return q;
    }
    if(fields.size()!=3)return {};
    q.resourceId=fields["resourceId"];q.identity=parseVodPlaybackIdentity(q.resourceId);
    if(!q.identity)return {};
    return q;
}

inline ApiResponse stopVodSession(MediaByteSessionRuntime& sessions,const std::string& actor,
    const VodSessionRequest& q){
    using namespace browse_detail;
    const auto stopped=sessions.stop(actor,q.backend,"iptv-vod",q.sessionId);
    if(stopped==MediaByteSessionRuntime::Stop::NotFound)return error(404,"media_session_not_found");
    if(stopped==MediaByteSessionRuntime::Stop::Failed)return error(503,"media_session_stop_failed");
    auto response=json(200,"{\"mediaSession\":{\"id\":"+quote(q.sessionId)+
        ",\"resourceKind\":\"iptv-vod\",\"state\":\"ended\"}}");
    response.headers["Set-Cookie"]=MediaAccessCredentialHttp::expiredPublicV1SessionCookie(q.sessionId,"");
    return response;
}
inline ApiResponse createVodSession(MediaByteSessionRuntime& sessions,const std::string& actor,
    const VodSessionRequest& q,std::shared_ptr<IptvVodHttpSource> source){
    using namespace browse_detail;
    if(!source)return error(422,"iptv_vod_direct_mp4_unavailable");
    MediaSessionIssuanceRequest request;
    request.actorId=actor;request.backendId=q.backend;request.resourceKind="iptv-vod";
    request.resourceId=q.resourceId;request.providerId="iptv-http";
    request.presentationProfileId="vod-progressive-direct";request.lifetimeSeconds=MediaByteSessionRuntime::LifetimeSeconds;
    auto created=sessions.create(request,std::move(source),"vod");
    if(created.status!=201)return error(created.status,created.reason.c_str());
    auto& issued=created.issuance.session;
    const auto cookie=MediaAccessCredentialHttp::publicV1SessionCookie(issued.sessionId,issued.accessCredential,
        MediaByteSessionRuntime::LifetimeSeconds,"");
    issued.clearSecret();
    if(cookie.empty()){
        sessions.stop(actor,q.backend,"iptv-vod",issued.sessionId);
        return error(503,"vod_session_cookie_failed");
    }
    auto response=json(201,"{\"mediaSession\":{\"id\":"+quote(issued.sessionId)+
        ",\"backendId\":"+quote(q.backend)+",\"resourceKind\":\"iptv-vod\",\"resourceId\":"+quote(q.resourceId)+
        ",\"state\":\"ready\",\"presentationProfileId\":\"vod-progressive-direct\",\"mediaPath\":"+
        quote("/api/v1/media/sessions/"+issued.sessionId+"/vod/video")+
        ",\"contentType\":"+quote(created.contentType)+",\"byteLength\":"+quote(std::to_string(created.byteLength))+
        ",\"expiresAt\":"+quote(issued.expiresAt)+",\"playbackContract\":"+
        MediaPlaybackContractFactory::json(MediaPlaybackContractFactory::vodDirect())+"}}");
    response.headers["Set-Cookie"]=cookie;
    return response;
}
}
