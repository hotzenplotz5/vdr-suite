// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "MediaFileSourceRegistry.h"
#include "MediaSessionIssuanceService.h"

#include <map>
#include <string>
#include <utility>

// One finite-byte lifecycle owner, composed with the existing MediaSession
// repository/issuance/gateway on Core. Provider adapters supply pinned sources.
class MediaByteSessionRuntime final {
public:
    static constexpr int LifetimeSeconds=21600;
    struct Created {
        int status=503;
        std::string reason;
        MediaSessionIssuanceResult issuance;
        std::string contentType;
        std::uint64_t byteLength=0;
    };
    MediaByteSessionRuntime(MediaSessionRepository& repository,MediaSessionIssuanceService& issuer,
        MediaFileSourceRegistry& sources):repository_(repository),issuer_(issuer),sources_(sources){}
    ~MediaByteSessionRuntime(){
        for(const auto& item:active_){
            sources_.remove(item.first);
            repository_.endBundle(item.first,"daemon_shutdown");
        }
    }
    MediaByteSessionRuntime(const MediaByteSessionRuntime&)=delete;
    MediaByteSessionRuntime& operator=(const MediaByteSessionRuntime&)=delete;

    Created create(const MediaSessionIssuanceRequest& request,std::shared_ptr<MediaByteSource> source,
        const std::string& reasonPrefix) {
        Created out;out.reason=reasonPrefix+"_session_unavailable";
        if(!source||!source->available()||(!source->size()&&
            !(source->streamOnly()&&request.resourceKind=="iptv-vod"&&request.presentationProfileId=="progressive-fmp4"))){
            out.status=409;out.reason=reasonPrefix+"_source_unavailable";return out;
        }
        out.issuance=issuer_.issue(request);
        if(!out.issuance.issued)return out;
        const auto& id=out.issuance.session.sessionId;
        if(!sources_.registerSource(id,source)||!repository_.activateBundle(id)){
            sources_.remove(id);repository_.failBundle(id,reasonPrefix+"_source_provision_failed");
            out.issuance.session.clearSecret();return out;
        }
        active_.emplace(id,Active{request.backendId,request.resourceKind,out.issuance.session.grantId,reasonPrefix});
        out.contentType=source->contentType();out.byteLength=source->size();out.status=201;out.reason.clear();
        return out;
    }
    std::optional<std::string> activeResource(const std::string& actor,const std::string& backend,
            const std::string& kind,const std::string& id) const {
        const auto stored=repository_.findSession(id);
        if(!stored||stored->actorId!=actor||stored->backendId!=backend||stored->resourceKind!=kind||
            stored->state!="ready"||active_.count(id)==0)return {};
        return stored->resourceId;
    }
    // Called after the existing actor/backend/session ownership check.
    bool presentationCompleted(const std::string& id) const {
        const auto source=sources_.lookup(id);
        return active_.count(id)!=0&&source&&source->presentationCompleted();
    }
    enum class Stop {Stopped,NotFound,Failed};
    Stop stop(const std::string& actor,const std::string& backend,const std::string& kind,const std::string& id){
        const auto stored=repository_.findSession(id);
        if(!stored||stored->actorId!=actor||stored->backendId!=backend||stored->resourceKind!=kind)return Stop::NotFound;
        if(stored->state=="ended"||stored->state=="failed"||stored->state=="revoked"){
            sources_.remove(id);active_.erase(id);return Stop::Stopped;
        }
        return finish(id,"client_closed")?Stop::Stopped:Stop::Failed;
    }
    void revokeBackend(const std::string& backend,const std::string& kind,const std::string& reason){
        for(auto it=active_.begin();it!=active_.end();){
            auto current=it++;
            if(current->second.backend==backend&&current->second.kind==kind)finish(current->first,reason);
        }
    }
    void reapInactive(int idleTimeoutSeconds){
        for(auto it=active_.begin();it!=active_.end();){
            auto current=it++;
            const auto id=current->first;
            const auto source=sources_.lookup(id);
            if(!source||!source->available()){finish(id,current->second.reasonPrefix+"_source_unavailable");continue;}
            if(source->recentlyRead(std::chrono::seconds(10)))
                repository_.touchGrantIfDue(current->second.grant,60);
            const auto grant=repository_.findResolvedGrant(current->second.grant,idleTimeoutSeconds);
            if(!grant||!grant->active||grant->revoked||grant->expired||grant->idleExpired)
                finish(id,"media_access_inactive");
        }
    }
private:
    struct Active {std::string backend,kind,grant,reasonPrefix;};
    bool finish(const std::string& id,const std::string& reason){
        sources_.remove(id);
        if(!repository_.endBundle(id,reason))return false;
        active_.erase(id);return true;
    }
    MediaSessionRepository& repository_;
    MediaSessionIssuanceService& issuer_;
    MediaFileSourceRegistry& sources_;
    std::map<std::string,Active> active_;
};
