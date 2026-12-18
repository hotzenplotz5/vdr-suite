#pragma once

#include "DashboardController.h"
#include "IptvPlaybackIdentity.h"
#include <functional>

#include <cstddef>
#include <memory>
#include <string>

namespace vdrsuite::agent {
class BackendAgentLiveProviderRuntime;
struct BackendAgentLiveProviderPreparation;
}
struct LiveMediaSessionRequest;
class LiveMediaSessionRuntime;
class MediaSessionIssuanceService;
class MediaSessionRepository;

class LiveMediaSessionController
{
public:
    LiveMediaSessionController(
        MediaSessionRepository& mediaSessionRepository,
        MediaSessionIssuanceService& mediaSessionIssuanceService,
        vdrsuite::agent::BackendAgentLiveProviderRuntime& providerRuntime,
        std::string workspaceRoot);
    ~LiveMediaSessionController();

    ApiResponse handleRequest(
        const std::string& body,
        const std::string& actorId) const;

    ApiResponse createDeviceSession(
        const std::string& body, const std::string& actorId,
        std::string& issuedSessionId) const;

    using IptvLocatorResolver = std::function<vdrsuite::iptv::PlaybackLocator(
        const std::string& backendId, const vdrsuite::iptv::PlaybackIdentity&)>;
    ApiResponse handleIptvRequest(
        const std::string& body, const std::string& actorId,
        const std::string& authorizedBackendId,
        const IptvLocatorResolver& resolve) const;
    bool usesIptvBrowserTransport(const std::string& sessionId) const;

    std::size_t reapInactiveSessions(int idleTimeoutSeconds) const;

private:
    ApiResponse createSession(
        const std::string& body,
        const std::string& actorId,
        std::string* deviceSessionId) const;
    ApiResponse createPreparedSession(
        const LiveMediaSessionRequest& request, const std::string& actorId,
        const vdrsuite::agent::BackendAgentLiveProviderPreparation* preparation,
        const std::string& privateIptvLocator, std::string* deviceSessionId) const;
    ApiResponse stopSession(
        const std::string& body,
        const std::string& actorId, bool iptvOnly = false) const;

    MediaSessionRepository& mediaSessionRepository_;
    MediaSessionIssuanceService& mediaSessionIssuanceService_;
    vdrsuite::agent::BackendAgentLiveProviderRuntime& providerRuntime_;
    std::unique_ptr<LiveMediaSessionRuntime> runtime_;
};
