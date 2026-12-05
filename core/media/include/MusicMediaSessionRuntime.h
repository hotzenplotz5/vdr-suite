// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "MediaFileSourceRegistry.h"
#include "MediaSessionIssuanceService.h"

#include <map>
#include <string>
#include <utility>

// One backend-local source adapter composed by the existing MediaSession
// HTTP owner. The common repository owns identities, grants, routes and state.
// Methods run on the serial Core owner; workers retain only pinned sources.
class MusicMediaSessionRuntime final {
public:
    static constexpr int LifetimeSeconds=21600;
    struct Created {
        int status=503;
        std::string reason="music_session_unavailable";
        MediaSessionIssuanceResult issuance;
        std::string contentType;
        std::uint64_t byteLength=0;
    };
    MusicMediaSessionRuntime(MediaSessionRepository& repository,
                             MediaSessionIssuanceService& issuer,
                             MediaFileSourceRegistry& sources)
        :repository_(repository),issuer_(issuer),sources_(sources) {}
    ~MusicMediaSessionRuntime() {
        for(const auto& item:active_) {
            sources_.remove(item.first);
            repository_.endBundle(item.first,"daemon_shutdown");
        }
    }
    MusicMediaSessionRuntime(const MusicMediaSessionRuntime&)=delete;
    MusicMediaSessionRuntime& operator=(const MusicMediaSessionRuntime&)=delete;

    Created create(const std::string& actor,const std::string& backend,
                   std::int64_t trackId,const std::string& root,const std::string& relative) {
        Created out;
        auto source=MediaFileSource::openAudio(root,relative,
            MediaFileSource::Clock::now()+std::chrono::seconds(LifetimeSeconds));
        if(!source) {out.status=409;out.reason="music_source_unavailable";return out;}
        MediaSessionIssuanceRequest request;
        request.actorId=actor;request.backendId=backend;request.resourceKind="music-track";
        request.resourceId=std::to_string(trackId);request.providerId="local-vdr-music";
        request.presentationProfileId="music-audio-direct";request.lifetimeSeconds=LifetimeSeconds;
        out.issuance=issuer_.issue(request);
        if(!out.issuance.issued) return out;
        const auto& id=out.issuance.session.sessionId;
        if(!sources_.registerSource(id,source) || !repository_.activateBundle(id)) {
            sources_.remove(id);repository_.failBundle(id,"music_source_provision_failed");
            out.issuance.session.clearSecret();return out;
        }
        active_.emplace(id,Active{backend,out.issuance.session.grantId});
        out.contentType=source->contentType();out.byteLength=source->size();out.status=201;out.reason.clear();
        return out;
    }

    enum class Stop { Stopped, NotFound, Failed };
    Stop stop(const std::string& actor,const std::string& backend,const std::string& id) {
        const auto stored=repository_.findSession(id);
        if(!stored || stored->actorId!=actor || stored->backendId!=backend ||
           stored->resourceKind!="music-track") return Stop::NotFound;
        if(stored->state=="ended" || stored->state=="failed" || stored->state=="revoked") {
            sources_.remove(id);active_.erase(id);return Stop::Stopped;
        }
        return finish(id,"client_closed")?Stop::Stopped:Stop::Failed;
    }

    MediaSessionRepository::MusicActivity recordHeard(const std::string& actor,
            const std::string& backend,const std::string& id) {
        return repository_.recordMusicActivity(actor,backend,id);
    }
    std::optional<std::vector<std::string>> recentTracks(const std::string& actor,
            const std::string& backend,unsigned limit) const {
        return repository_.recentMusicTracks(actor,backend,limit);
    }

    void revokeBackend(const std::string& backend) {
        for(auto it=active_.begin();it!=active_.end();) {
            auto current=it++;
            if(current->second.backend==backend) finish(current->first,"music_disabled");
        }
    }
    void reapInactive(int idleTimeoutSeconds) {
        for(auto it=active_.begin();it!=active_.end();) {
            auto current=it++;
            const auto id=current->first;
            const auto source=sources_.lookup(id);
            if(!source || !source->available()) {finish(id,"music_source_unavailable");continue;}
            // A long GET may be the only HTTP request during playback. Keep
            // the existing grant clock current from actual byte reads, not
            // from client polling or an independent heartbeat.
            if(source->recentlyRead(std::chrono::seconds(10)))
                repository_.touchGrantIfDue(current->second.grant,60);
            const auto grant=repository_.findResolvedGrant(current->second.grant,idleTimeoutSeconds);
            if(!grant || !grant->active || grant->revoked || grant->expired || grant->idleExpired)
                finish(id,"media_access_inactive");
        }
    }
private:
    struct Active {std::string backend,grant;};
    bool finish(const std::string& id,const std::string& reason) {
        sources_.remove(id);
        if(!repository_.endBundle(id,reason)) return false;
        active_.erase(id);return true;
    }
    MediaSessionRepository& repository_;
    MediaSessionIssuanceService& issuer_;
    MediaFileSourceRegistry& sources_;
    std::map<std::string,Active> active_;
};
