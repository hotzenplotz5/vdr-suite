// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "IptvBrowseApi.h"
#include "IptvPlaybackIdentity.h"
#include "IptvVodHttpSource.h"
#include "MediaAccessCredentialHttp.h"
#include "MediaByteSessionRuntime.h"
#include "MediaPlaybackContract.h"
#include "ContinueWatching.h"

namespace vdrsuite::iptv {
struct VodSessionRequest {
    std::string backend,resourceId,sessionId,operation="create",operationId,sourceId,generation;
    bool stop=false,completed=false,compatibility=false,resumeCompatibility=false,seekCompatibility=false;
    int positionSeconds=0;
    std::int64_t expectedRevision=0;
    std::optional<VodPlaybackIdentity> identity;
};

// Stable source-qualified identifier, not the ephemeral catalog generation
// or a provider locator. No Recording resolver ever sees this typed key.
inline std::string vodHistoryPrefix(const std::string& source){return "iptv-vod:"+source+":";}
inline std::string vodHistoryKey(const VodPlaybackIdentity& identity){
    return vodHistoryPrefix(identity.sourceId)+identity.type+":"+identity.id;
}
inline std::optional<VodPlaybackIdentity> vodHistoryIdentity(const std::string& key,
    const std::string& source,const std::string& generation){
    const auto prefix=vodHistoryPrefix(source);
    if(key.rfind(prefix,0)!=0)return {};
    return parseVodPlaybackIdentity(prefix+generation+":"+key.substr(prefix.size()));
}

// One exact, flat public request. No URLs, native recording paths, or actor
// claims. Position and CAS revision are exact JSON integers.
inline std::optional<VodSessionRequest> parseVodSessionRequest(const std::string& body){
    if(body.size()>2048)return {};
    agent::osd_json::Cursor c(body);
    if(!c.consume('{'))return {};
    std::map<std::string,std::string> fields;
    std::set<std::string> seen;
    VodSessionRequest q;
    if(c.consumeIf('}'))return {};
    do {
        std::string key,value;
        if(!c.string(key,32)||!c.consume(':')||!seen.insert(key).second)return {};
        if(key=="positionSeconds"||key=="expectedRevision"){
            std::uint64_t number=0;
            if(!c.unsignedInteger(number))return {};
            if(key=="positionSeconds"){
                if(number>static_cast<std::uint64_t>(std::numeric_limits<int>::max()))return {};
                q.positionSeconds=static_cast<int>(number);
            }else{
                if(number>static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))return {};
                q.expectedRevision=static_cast<std::int64_t>(number);
            }
        }else if(key=="resume"){
            if(!c.boolean(q.resumeCompatibility))return {};
        }else if(key=="completed"){
            if(!c.boolean(q.completed))return {};
        }else{
            if(!c.string(value,256))return {};
            fields.emplace(key,std::move(value));
        }
        if(c.consumeIf('}'))break;
        if(!c.consume(','))return {};
    }while(true);
    if(!c.finished()||fields["resourceKind"]!="iptv-vod"||!browse_detail::token(fields["backendId"],128))return {};
    q.backend=fields["backendId"];
    if(seen.count("operation")){
        q.operation=fields["operation"];
        if(seen.count("resume"))return {};
        if(q.operation=="stop"||q.operation=="progress"||q.operation=="progress-stop"){
            if(!browse_detail::token(fields["sessionId"],128))return {};
            q.sessionId=fields["sessionId"];q.stop=q.operation!="progress";
            if(q.operation=="stop"){
                if(seen.size()!=4)return {};
            }else{
                if(seen.size()!=8||!seen.count("positionSeconds")||!seen.count("completed")||
                    !seen.count("expectedRevision")||!browse_detail::token(fields["operationId"],128)||
                    (q.completed&&q.positionSeconds!=0))return {};
                q.operationId=fields["operationId"];
            }
            return q;
        }
        if(q.operation=="history"){
            if(seen.size()!=5||!browse_detail::opaque(fields["sourceId"])||
                !browse_detail::opaque(fields["generation"]))return {};
            q.sourceId=fields["sourceId"];q.generation=fields["generation"];return q;
        }
        if(q.operation!="state"||seen.size()!=4)return {};
    }else if(seen.size()!=3){
        if(fields["presentationProfileId"]!="progressive-fmp4"||
            (seen.size()!=4&&!(seen.size()==5&&
                ((seen.count("resume")&&q.resumeCompatibility)||seen.count("positionSeconds"))))||
            (seen.count("resume")&&!q.resumeCompatibility))return {};
        q.compatibility=true;
        q.seekCompatibility=seen.count("positionSeconds")!=0;
    }
    q.resourceId=fields["resourceId"];q.identity=parseVodPlaybackIdentity(q.resourceId);
    if(!q.identity)return {};
    q.sourceId=q.identity->sourceId;q.generation=q.identity->generation;
    return q;
}

inline std::string vodProgressJson(const VodProgressState& state){
    return "{\"positionSeconds\":"+std::to_string(state.positionSeconds)+
        ",\"completed\":"+(state.completed?"true":"false")+",\"revision\":"+std::to_string(state.revision)+"}";
}
using VodHistoryTitleLookup=std::function<std::optional<VodItem>(const VodPlaybackIdentity&)>;
inline ApiResponse vodHistoryResponse(const VodSessionRequest& request,
    const std::vector<VodProgressState>& items,const VodHistoryTitleLookup& lookup){
    using namespace browse_detail;
    std::string out="{\"sourceId\":"+quote(request.sourceId)+",\"generation\":"+quote(request.generation)+",\"items\":[";
    bool first=true;
    for(const auto& item:items){
        if(item.completed||item.positionSeconds<=0)continue;
        const auto id=vodHistoryIdentity(item.resourceId,request.sourceId,request.generation);
        if(!id)continue;
        const auto title=lookup(*id);
        if(!title)continue;
        if(!first)out+=',';
        first=false;
        out+="{\"id\":"+quote(id->id)+",\"type\":"+quote(id->type)+",\"title\":"+quote(title->title)+
            ",\"progress\":"+vodProgressJson(item)+"}";
    }
    return json(200,out+"]}");
}
using VodProgressUpdate=std::function<ContinueWatchingMutationResult(const std::string&,const std::string&,
    const std::string&,int,bool,const std::string&,std::int64_t)>;
inline ApiResponse updateVodSessionProgress(MediaByteSessionRuntime& sessions,const std::string& actor,
    const VodSessionRequest& q,const VodProgressUpdate& update){
    using namespace browse_detail;
    const auto resource=sessions.activeResource(actor,q.backend,"iptv-vod",q.sessionId);
    if(!resource)return error(404,"media_session_not_found");
    const auto identity=parseVodPlaybackIdentity(*resource);
    if(!identity)return error(409,"iptv_vod_identity_unavailable");
    const auto key=vodHistoryKey(*identity);
    const auto result=update(actor,q.backend,key,q.positionSeconds,q.completed,q.operationId,q.expectedRevision);
    using Status=ContinueWatchingMutationStatus;
    if(result.status==Status::conflict)return error(409,"vod_progress_conflict");
    if(result.status==Status::invalid)return error(400,"invalid_vod_progress");
    if(result.status!=Status::applied&&result.status!=Status::replayed)return error(503,"vod_progress_unavailable");
    // Informational worker outcome on the existing CAS response. Never
    // automatically change a user's progress merely because FFmpeg exited.
    const bool presentationCompleted=q.operation=="progress"&&!q.completed&&
        sessions.presentationCompleted(q.sessionId);
    return json(200,"{\"progress\":"+vodProgressJson({key,q.positionSeconds,q.completed,result.revision,{}})+
        (presentationCompleted?",\"presentationCompleted\":true":"")+"}");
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
inline ApiResponse finishVodSessionProgress(MediaByteSessionRuntime& sessions,const std::string& actor,
    const VodSessionRequest& q,const VodProgressUpdate& update){
    auto progress=updateVodSessionProgress(sessions,actor,q,update);
    auto stopped=stopVodSession(sessions,actor,q);
    if(stopped.statusCode!=200)return stopped;
    if(progress.statusCode==200){
        stopped.body.pop_back();stopped.body+=","+progress.body.substr(1);
        return stopped;
    }
    // A conflicting progress write must never keep the session alive.
    progress.headers["Set-Cookie"]=stopped.headers.at("Set-Cookie");
    return progress;
}
inline ApiResponse vodSessionResponse(MediaByteSessionRuntime& sessions,const std::string& actor,
    const VodSessionRequest& q,MediaByteSessionRuntime::Created& created,
    const std::optional<VodProgressState>& progress,bool compatibility=false,int presentationBase=0,
    std::optional<int> initialPosition=std::nullopt,std::optional<int> timestampOffset=std::nullopt,bool replacementSeek=false,
    std::optional<int> declaredSeekEnd=std::nullopt){
    using namespace browse_detail;
    auto& issued=created.issuance.session;
    const auto cookie=MediaAccessCredentialHttp::publicV1SessionCookie(issued.sessionId,issued.accessCredential,
        MediaByteSessionRuntime::LifetimeSeconds,"");
    issued.clearSecret();
    if(cookie.empty()){
        sessions.stop(actor,q.backend,"iptv-vod",issued.sessionId);
        return error(503,"vod_session_cookie_failed");
    }
    auto contract=compatibility?MediaPlaybackContractFactory::vodCompatibility(presentationBase,initialPosition,timestampOffset,replacementSeek):MediaPlaybackContractFactory::vodDirect();
    // HLS uses an exclusive integer target window from its selected finite
    // manifest. It is not a measured playback duration or assurance that
    // every candidate boundary will pass the existing media verification.
    if(compatibility&&replacementSeek&&declaredSeekEnd&&*declaredSeekEnd>0){
        contract.seek.windowStartSeconds=0;
        contract.seek.windowEndSeconds=*declaredSeekEnd;
    }
    auto response=json(201,"{\"mediaSession\":{\"id\":"+quote(issued.sessionId)+
        ",\"backendId\":"+quote(q.backend)+",\"resourceKind\":\"iptv-vod\",\"resourceId\":"+quote(q.resourceId)+
        ",\"state\":\"ready\",\"presentationProfileId\":"+quote(contract.presentationProfileId)+",\"mediaPath\":"+
        quote("/api/v1/media/sessions/"+issued.sessionId+(compatibility?"/vod/stream.mp4":"/vod/video"))+
        ",\"contentType\":"+quote(compatibility?"video/mp4":created.contentType)+
        (compatibility?"":",\"byteLength\":"+quote(std::to_string(created.byteLength)))+
        ",\"expiresAt\":"+quote(issued.expiresAt)+",\"playbackContract\":"+
        MediaPlaybackContractFactory::json(contract)+
        ",\"progress\":"+(progress?vodProgressJson(*progress):"null")+"}}");
    response.headers["Set-Cookie"]=cookie;
    return response;
}
inline ApiResponse createVodSession(MediaByteSessionRuntime& sessions,const std::string& actor,
    const VodSessionRequest& q,std::shared_ptr<IptvVodHttpSource> source,
    const std::optional<VodProgressState>& progress=std::nullopt){
    using namespace browse_detail;
    if(!source)return error(422,"iptv_vod_direct_mp4_unavailable");
    MediaSessionIssuanceRequest request;
    request.actorId=actor;request.backendId=q.backend;request.resourceKind="iptv-vod";
    request.resourceId=q.resourceId;request.providerId="iptv-http";
    request.presentationProfileId="vod-progressive-direct";request.lifetimeSeconds=MediaByteSessionRuntime::LifetimeSeconds;
    auto created=sessions.create(request,std::move(source),"vod");
    if(created.status!=201)return error(created.status,created.reason.c_str());
    return vodSessionResponse(sessions,actor,q,created,progress);
}
}
