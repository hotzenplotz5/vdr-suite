// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "MediaByteSessionRuntime.h"

// Existing music adapter delegates to the shared finite-byte session owner.
class MusicMediaSessionRuntime final {
public:
    static constexpr int LifetimeSeconds=MediaByteSessionRuntime::LifetimeSeconds;
    using Created=MediaByteSessionRuntime::Created;
    using Stop=MediaByteSessionRuntime::Stop;
    MusicMediaSessionRuntime(MediaSessionRepository& repository,MediaByteSessionRuntime& sessions)
        :repository_(repository),sessions_(sessions){}
    // Standalone composition retained for existing focused callers.
    MusicMediaSessionRuntime(MediaSessionRepository& repository,MediaSessionIssuanceService& issuer,
        MediaFileSourceRegistry& sources)
        :repository_(repository),owned_(std::make_unique<MediaByteSessionRuntime>(repository,issuer,sources)),sessions_(*owned_){}
    MusicMediaSessionRuntime(const MusicMediaSessionRuntime&)=delete;
    MusicMediaSessionRuntime& operator=(const MusicMediaSessionRuntime&)=delete;

    Created create(const std::string& actor,const std::string& backend,
        std::int64_t trackId,const std::string& root,const std::string& relative){
        auto source=MediaFileSource::openAudio(root,relative,
            MediaFileSource::Clock::now()+std::chrono::seconds(LifetimeSeconds));
        MediaSessionIssuanceRequest request;
        request.actorId=actor;request.backendId=backend;request.resourceKind="music-track";
        request.resourceId=std::to_string(trackId);request.providerId="local-vdr-music";
        request.presentationProfileId="music-audio-direct";request.lifetimeSeconds=LifetimeSeconds;
        return sessions_.create(request,std::move(source),"music");
    }
    Stop stop(const std::string& actor,const std::string& backend,const std::string& id){
        return sessions_.stop(actor,backend,"music-track",id);
    }
    MediaSessionRepository::MusicActivity recordHeard(const std::string& actor,const std::string& backend,const std::string& id){
        return repository_.recordMusicActivity(actor,backend,id);
    }
    std::optional<std::vector<std::string>> recentTracks(const std::string& actor,const std::string& backend,unsigned limit)const{
        return repository_.recentMusicTracks(actor,backend,limit);
    }
    void revokeBackend(const std::string& backend){sessions_.revokeBackend(backend,"music-track","music_disabled");}
    void reapInactive(int idleTimeoutSeconds){sessions_.reapInactive(idleTimeoutSeconds);}
private:
    MediaSessionRepository& repository_;
    std::unique_ptr<MediaByteSessionRuntime> owned_;
    MediaByteSessionRuntime& sessions_;
};
