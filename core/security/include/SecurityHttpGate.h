#pragma once

#include "AccountabilityEventRepository.h"
#include "AuthorizationService.h"
#include "BrowserSessionAuthenticator.h"
#include "DeviceCredentialAuthenticator.h"
#include "HttpServerRequest.h"
#include "HttpServerResponse.h"
#include "ManagedBasicAuthenticator.h"
#include "PersistentIdentityResolver.h"
#include "PublicProblemDetails.h"
#include "SecurityConfiguration.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <ctime>
#include <iomanip>
#include <functional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

struct SecurityGateDecision
{
    bool allowed = false;
    bool protectedMutation = false;
    bool browserSessionPresented = false;
    bool browserAuthenticated = false;
    bool deviceAuthenticated = false;
    bool publicApiV1 = false;
    AuthorizationDecision authorizationDecision;
    std::vector<std::string> authorizedBackendIds;
    std::vector<std::string> deviceEventDomains;
    std::string operationId;
    RequestSecurityContext context;
    HttpServerResponse rejection;
};

class SecurityHttpGate
{
private:
    struct AuthenticationResult
    {
        RequestSecurityContext context;
        bool browserSessionPresented = false;
        bool browserAuthenticated = false;
        bool deviceAuthenticated = false;
    };

public:
    bool reauthorizeIptvPlayback(const HttpServerRequest& request,
            const std::string& actorId, const std::string& backendId) const
    {
        const auto authentication=authenticate(request);
        if(!authentication.browserAuthenticated || authentication.context.actor.type!=ActorType::User ||
            !authentication.context.session.has_value() || !authentication.context.authenticated() ||
            authentication.context.permissionGrantResolution==PermissionGrantResolutionState::Unavailable ||
            authentication.context.actor.actorId!=actorId)
            return false;
        AuthorizationRequest check;
        check.backendId=backendId;check.permission="media.live.play";check.action=check.permission;
        return authorizationService_.authorize(authentication.context,check).allowed;
    }

    SecurityHttpGate(
        SecurityConfiguration configuration,
        AccountabilityEventRepository& accountabilityRepository,
        const PersistentIdentityResolver* persistentIdentityResolver = nullptr,
        const ManagedBasicAuthenticator* managedBasicAuthenticator = nullptr,
        const BrowserSessionAuthenticator* browserSessionAuthenticator = nullptr,
        const DeviceCredentialAuthenticator* deviceCredentialAuthenticator = nullptr,
        std::function<RequestSecurityContext()> localOsdIdentity = {})
        : accountabilityRepository_(accountabilityRepository),
          persistentIdentityResolver_(persistentIdentityResolver),
          managedBasicAuthenticator_(managedBasicAuthenticator),
          browserSessionAuthenticator_(browserSessionAuthenticator),
          deviceCredentialAuthenticator_(deviceCredentialAuthenticator),
          localOsdIdentity_(std::move(localOsdIdentity))
    {
        (void)configuration;
    }

    SecurityGateDecision evaluate(const HttpServerRequest& request) const
    {
        SecurityGateDecision gate;
        const std::string path = requestPath(request.path);
        gate.publicApiV1 =
            path == "/api/v1" ||
            path.rfind("/api/v1/", 0) == 0;
        AuthenticationResult authentication = authenticate(request);
        gate.browserSessionPresented = authentication.browserSessionPresented;
        gate.browserAuthenticated = authentication.browserAuthenticated;
        gate.deviceAuthenticated = authentication.deviceAuthenticated;
        gate.context = std::move(authentication.context);

        if (gate.context.authenticationState !=
                AuthenticationState::Anonymous &&
            !gate.context.authenticated())
        {
            return rejectAuthentication(gate);
        }

        if ((gate.browserAuthenticated || gate.deviceAuthenticated || request.localOsdPeer) &&
            gate.context.permissionGrantResolution ==
                PermissionGrantResolutionState::Unavailable)
        {
            AuthorizationDecision decision;
            decision.reasonCode = "permission_grants_unavailable";
            decision.permission = "security.permissions.resolve";
            decision.backendId = "*";
            decision.action = "http.browser.access";
            return rejectWithAudit(
                gate,
                decision,
                503,
                "Browser permission persistence is unavailable",
                "");
        }

        // The native socket is a transport, not a new permission catalogue.
        // Use the existing recording/EPG grants for the shared read projections.
        if (request.localOsdPeer && request.method == "GET") {
            if (!gate.context.authenticated()) return rejectAuthentication(gate);
            const std::string backend = queryStringValue(request.path,"backend");
            const std::string scope = backend.empty() ? "default" : backend;
            const std::vector<std::string> permissions = path == "/api/search"
                ? std::vector<std::string>{"recordings.view","epg.view"}
                : std::vector<std::string>{"recordings.view"};
            for (const auto& permission : permissions) {
                AuthorizationRequest read;
                read.permission=permission;
                read.backendId=scope;
                read.action=permission;
                const auto decision=authorizationService_.authorize(gate.context,read);
                if (!decision.allowed)
                    return rejectWithAudit(gate,decision,403,messageForReason(decision.reasonCode),"");
                if (!appendDecisionEvent(gate.context,decision,"")) {
                    gate.rejection=errorResponse(503,"accountability_unavailable",
                        "Security accountability persistence is unavailable",gate.context);
                    return gate;
                }
                gate.authorizationDecision=decision;
            }
        }

        const bool isPost = request.method == "POST";
        const bool isBrowserEventStream =
            path == "/api/v1/browser/events";
        const bool isBrowserBackendSelector =
            path == "/api/v1/browser/backends";
        const bool isBrowserEpgCacheRead =
            path == "/api/v1/browser/epg/now-next" ||
            path == "/api/v1/browser/epg/now-next-artwork" ||
            path == "/api/v1/browser/epg/window" ||
            path == "/api/v1/browser/epg/channel-window" ||
            path == "/api/v1/browser/epg/metadata";
        const bool isPrivateLegacyApiRead =
            request.method == "GET" &&
            path.rfind("/api/", 0) == 0 &&
            !gate.publicApiV1 &&
            path != "/api/security/browser-sessions/current";
        const bool isAddonActivationMutation =
            isPost && (path == "/api/v1/addons/rectools/activation" ||
                       path == "/api/v1/addons/image/activation" ||
                        path == "/api/v1/addons/music/activation" ||
                        path == "/api/v1/addons/weather/activation" ||
                        path == "/api/v1/addons/iptv/activation");
        const bool isAddonActivationRead =
            request.method == "GET" &&
            (path == "/api/v1/addons/rectools/activation" ||
             path == "/api/v1/addons/image/activation" ||
                        path == "/api/v1/addons/music/activation" ||
                        path == "/api/v1/addons/weather/activation" ||
                        path == "/api/v1/addons/iptv/activation");
        const bool isDvbGuideMutation = isPost &&
            (path == "/api/v1/addons/iptv/dvb-guide-preview" ||
             path == "/api/v1/addons/iptv/dvb-guide-publish");
        const bool isAddonSourceMutation =
            isDvbGuideMutation || (isPost && (path == "/api/v1/addons/rectools/sources" ||
                       path == "/api/v1/addons/image/sources" ||
                       path == "/api/v1/addons/iptv/sources" ||
                       path == "/api/v1/addons/iptv/refresh" ||
                       path == "/api/v1/addons/iptv/import" ||
                       path == "/api/v1/addons/iptv/guide-publish" ||
                       path == "/api/v1/addons/weather/settings"));
        const bool isAddonSourceRead =
            request.method == "GET" &&
            (path == "/api/v1/addons/rectools/sources" ||
             path == "/api/v1/addons/image/sources" ||
             path == "/api/v1/addons/iptv/sources" ||
                       path == "/api/v1/addons/weather/settings");
        const bool isImageGalleryRead = request.method == "GET" &&
            (path == "/api/v1/addons/image/library" ||
             path == "/api/v1/addons/image/browse" ||
             path == "/api/v1/addons/image/photo" ||
             path == "/api/v1/addons/image/preview");
        const bool isWeatherRead = request.method == "GET" &&
            path == "/api/v1/addons/weather/forecast";
        const bool isMusicRead = request.method == "GET" &&
            (path == "/api/v1/addons/music/capabilities" ||
             path == "/api/v1/addons/music/playback" ||
             path == "/api/v1/addons/music/tracks" ||
             path == "/api/v1/addons/music/artists" ||
             path == "/api/v1/addons/music/albums" ||
             path == "/api/v1/addons/music/genres" ||
             path == "/api/v1/addons/music/playlists" ||
              path == "/api/v1/addons/music/artwork" || path == "/api/v1/addons/music/queue" || path == "/api/v1/addons/music/lyrics" || path == "/api/v1/addons/music/history");
        const bool isMusicMutation = isPost &&
            (path == "/api/v1/addons/music/control" || path == "/api/v1/addons/music/play" ||
             path == "/api/v1/addons/music/edit" || path == "/api/v1/addons/music/scan" ||
             path == "/api/v1/addons/music/session");
        const bool isAddonEncodingMutation =
            isPost && path == "/api/v1/addons/media-tools/encoding";
        const bool isAddonEncodingRead =
            request.method == "GET" &&
            path == "/api/v1/addons/media-tools/encoding";
        const bool isRemoteAction = isPost && path == "/api/vdr/remote/actions";
        const bool isTimerCreateAction = isPost && path == "/api/vdr/timers/actions/create";
        const bool isTimerUpdateAction = isPost && path == "/api/vdr/timers/actions/update";
        const bool isTimerDeleteAction = isPost && path == "/api/vdr/timers/actions/delete";
        const bool isPublicChannelMove = isPost &&
            path == "/api/v1/channels/actions/move";
        const bool isChannelMoveAction = isPost &&
            (isPublicChannelMove || path == "/api/vdr/channels/move" ||
             path == "/api/vdr/channels/actions/move");
        const bool isRecordingExecutionAction = isPost &&
            (path == "/api/recordings/actions/execute" ||
             path == "/api/vdr/recordings/actions/execute" ||
             path == "/api/v1/recordings/actions/execute" ||
             path == "/api/v1/recordings/actions/validate");
        // Existing native edit permissions also protect the public routes.
        const std::string publicEditPrefix = "/api/v1/recordings/";
        const std::size_t publicEditSlash =
            path.compare(0U, publicEditPrefix.size(), publicEditPrefix) == 0
                ? path.find('/', publicEditPrefix.size())
                : std::string::npos;
        const bool publicEditPath =
            publicEditSlash != std::string::npos &&
            publicEditSlash > publicEditPrefix.size();
        const bool isPublicRecordingMarks =
            publicEditPath && path.substr(publicEditSlash) == "/marks";
        const bool isPublicRecordingCut =
            publicEditPath && path.substr(publicEditSlash) == "/cut";
        const bool isPublicRecordingEditRead =
            request.method == "GET" &&
            (isPublicRecordingMarks || isPublicRecordingCut);
        const bool isRecordingMarksModifyAction =
            isPost && (path == "/api/vdr/recordings/marks" ||
                       isPublicRecordingMarks);
        const bool isRecordingCutAction =
            isPost && (path == "/api/vdr/recordings/cut" ||
                       isPublicRecordingCut);
        const bool isSearchTimerCreateAction = isPost &&
            (path == "/api/searchtimers" || path == "/api/vdr/searchtimers");
        const bool isSearchTimerUpdateAction = isPost &&
            (path == "/api/searchtimers/update" || path == "/api/vdr/searchtimers/update");
        const bool isSearchTimerDeleteAction = isPost &&
            (path == "/api/searchtimers/delete" || path == "/api/vdr/searchtimers/delete");
        const bool isSearchTimerExecuteAction = isPost &&
            (path == "/api/searchtimers/execute" || path == "/api/vdr/searchtimers/execute");
        const bool isSearchTimerRealTestAction = isPost &&
            (path == "/api/searchtimers/real-test" || path == "/api/vdr/searchtimers/real-test");
        const bool isPublicSearchTimerPreviewCacheRefresh = isPost &&
            path == "/api/v1/search-timers/preview-cache/refresh";
        const bool isSearchTimerPreviewCacheRefreshAction = isPost &&
            (isPublicSearchTimerPreviewCacheRefresh ||
             path == "/api/searchtimers/preview/cache/refresh" || path == "/api/vdr/searchtimers/preview/cache/refresh");
        const bool isEpgCacheRefreshAction = isPost && path == "/api/epg/cache/refresh";
        const bool isNativeFuzzyRefreshAction = isPost &&
            (path == "/api/epgsearch/native-fuzzy/refresh" || path == "/api/vdr/epgsearch/native-fuzzy/refresh");
        const bool isNativeFuzzyStaleProbeDeleteAction = isPost &&
            (path == "/api/epgsearch/native-fuzzy/stale-probes/delete" ||
             path == "/api/vdr/epgsearch/native-fuzzy/stale-probes/delete");
        const bool isSeriesArtworkSettingsAction =
            isPost &&
            path.size() > std::string("/api/backends/").size() +
                std::string("/settings/series-artwork").size() &&
            path.compare(0, std::string("/api/backends/").size(), "/api/backends/") == 0 &&
            path.compare(
                path.size() - std::string("/settings/series-artwork").size(),
                std::string("/settings/series-artwork").size(),
                "/settings/series-artwork") == 0;
        std::string mediaTranscodeSettingsBackendId;
        const std::string calibrationSuffix = "/calibration";
        const bool isMediaCalibrationRoute = path.size() > calibrationSuffix.size() &&
            path.compare(path.size() - calibrationSuffix.size(), calibrationSuffix.size(),
                         calibrationSuffix) == 0 &&
            mediaTranscodeSettingsRoute(path.substr(0, path.size() - calibrationSuffix.size()),
                                        mediaTranscodeSettingsBackendId);
        const bool isMediaTranscodeSettingsRoute = isMediaCalibrationRoute ||
            mediaTranscodeSettingsRoute(path, mediaTranscodeSettingsBackendId);
        const bool isMediaTranscodeSettingsGet =
            request.method == "GET" && isMediaTranscodeSettingsRoute;
        const bool isMediaTranscodeSettingsAction =
            isPost && isMediaTranscodeSettingsRoute;
        const bool isLegacyOsdSessionStatusRead =
            request.method == "GET" &&
            path == "/api/vdr/legacy-osd/sessions/status";
        const bool isLegacyOsdSessionCreate =
            isPost &&
            path == "/api/vdr/legacy-osd/sessions";
        const bool isLegacyOsdViewerAttach =
            isPost &&
            path == "/api/vdr/legacy-osd/viewers";
        const bool isLegacyOsdViewerDetach =
            isPost &&
            path == "/api/vdr/legacy-osd/viewers/detach";
        const bool isLegacyOsdControllerAcquire =
            isPost &&
            path == "/api/vdr/legacy-osd/controller-leases";
        const bool isLegacyOsdControllerRenew =
            isPost &&
            path == "/api/vdr/legacy-osd/controller-leases/renew";
        const bool isLegacyOsdControllerRelease =
            isPost &&
            path == "/api/vdr/legacy-osd/controller-leases/release";
        const bool isLegacyOsdControllerStatusRead =
            request.method == "GET" &&
            path == "/api/vdr/legacy-osd/controller-leases/status";
        const bool isLegacyOsdInput =
            isPost &&
            path == "/api/vdr/legacy-osd/input";
        const bool isLegacyOsdControllerMutation =
            isLegacyOsdControllerAcquire ||
            isLegacyOsdControllerRenew ||
            isLegacyOsdControllerRelease;
        std::string legacyOsdBackendId;
        if (isLegacyOsdSessionStatusRead ||
            isLegacyOsdControllerStatusRead)
        {
            legacyOsdBackendId =
                queryStringValue(request.path, "backend");
            const bool validBackend =
                !legacyOsdBackendId.empty() &&
                legacyOsdBackendId.size() <= 128U &&
                std::all_of(
                    legacyOsdBackendId.begin(),
                    legacyOsdBackendId.end(),
                    [](unsigned char character) {
                        return std::isalnum(character) ||
                            character == '.' ||
                            character == '_' ||
                            character == '-';
                    });
            if (!validBackend) legacyOsdBackendId.clear();
        }

        const bool isHbbtvDiscoveryRead =
            request.method == "GET" &&
            path == "/api/vdr/broadcast/hbbtv/applications";
        const bool isHbbtvPresentationRead =
            request.method == "GET" &&
            path == "/api/vdr/broadcast/hbbtv/sessions/presentation";
        const bool isHbbtvMediaRead =
            request.method == "GET" &&
            path == "/api/vdr/broadcast/hbbtv/sessions/media";
        const bool isHbbtvSessionLaunch =
            isPost &&
            path == "/api/vdr/broadcast/hbbtv/sessions";
        const bool isHbbtvSessionStatus =
            isPost &&
            path == "/api/vdr/broadcast/hbbtv/sessions/status";
        const bool isHbbtvSessionInput =
            isPost &&
            path == "/api/vdr/broadcast/hbbtv/sessions/input";
        const bool isHbbtvSessionClose =
            isPost &&
            path == "/api/vdr/broadcast/hbbtv/sessions/close";
        const bool isHbbtvMediaMutation =
            isPost &&
            path == "/api/vdr/broadcast/hbbtv/sessions/media";
        const bool isHbbtvSessionMutation =
            isHbbtvSessionLaunch ||
            isHbbtvSessionStatus ||
            isHbbtvSessionInput ||
            isHbbtvSessionClose ||
            isHbbtvMediaMutation;
        std::string hbbtvBackendId;
        if (isLegacyOsdSessionStatusRead ||
            isLegacyOsdControllerStatusRead)
        {
            if (!gate.context.authenticated())
                return rejectAuthentication(gate);

            AuthorizationRequest osdRequest;
            osdRequest.permission = "osd.view";
            osdRequest.backendId = legacyOsdBackendId;
            osdRequest.action = isLegacyOsdControllerStatusRead
                ? "osd.controller.status"
                : "osd.session.status";
            const AuthorizationDecision decision =
                authorizationService_.authorize(
                    gate.context,
                    osdRequest);

            if (!appendDecisionEvent(
                    gate.context,
                    decision,
                    ""))
            {
                gate.rejection = errorResponse(
                    503,
                    "accountability_unavailable",
                    "Security accountability persistence is unavailable",
                    gate.context);
                return gate;
            }

            if (!decision.allowed)
            {
                const int statusCode =
                    decision.reasonCode == "invalid_backend_scope"
                        ? 400
                        : (authenticationFailure(decision) ? 401 : 403);
                gate.rejection = errorResponse(
                    statusCode,
                    decision.reasonCode,
                    messageForReason(decision.reasonCode),
                    gate.context,
                    authenticationFailure(decision));
                return gate;
            }

            gate.authorizationDecision = decision;
            gate.allowed = true;
            return gate;
        }

        if (isHbbtvDiscoveryRead || isHbbtvPresentationRead ||
            isHbbtvMediaRead)
        {
            hbbtvBackendId = queryStringValue(request.path, "backend");
            const bool validBackend =
                !hbbtvBackendId.empty() &&
                hbbtvBackendId.size() <= 128U &&
                std::all_of(
                    hbbtvBackendId.begin(),
                    hbbtvBackendId.end(),
                    [](unsigned char character) {
                        return std::isalnum(character) ||
                            character == '.' || character == '_' ||
                            character == '-';
                    });
            if (!validBackend) hbbtvBackendId.clear();
        }

        const bool isTeletextRead =
            request.method == "GET" &&
            (path == "/api/vdr/broadcast/teletext/service" ||
             path == "/api/vdr/broadcast/teletext/page");
        std::string teletextBackendId;
        if (isTeletextRead)
        {
            teletextBackendId = queryStringValue(request.path, "backend");
            const bool validBackend =
                !teletextBackendId.empty() &&
                teletextBackendId.size() <= 128U &&
                std::all_of(
                    teletextBackendId.begin(),
                    teletextBackendId.end(),
                    [](unsigned char character) {
                        return std::isalnum(character) ||
                            character == '.' || character == '_' ||
                            character == '-';
                    });
            if (!validBackend) teletextBackendId.clear();
        }
        std::string manualMetadataBackendId;
        std::string manualMetadataOperation;
        const bool isManualRecordingMetadataRoute =
            manualRecordingMetadataRoute(path, manualMetadataBackendId, manualMetadataOperation);
        const bool isManualRecordingMetadataAction = isPost &&
            isManualRecordingMetadataRoute && manualMetadataOperation != "manual";
        const bool isPublicManualMetadataRead = request.method == "GET" &&
            isManualRecordingMetadataRoute &&
            (manualMetadataOperation == "genre" || manualMetadataOperation == "trailer" ||
             manualMetadataOperation == "manual") &&
            path.compare(0, std::string("/api/v1/backends/").size(), "/api/v1/backends/") == 0;
        std::string recordingSeriesHierarchyBackendId;
        const bool isRecordingSeriesHierarchyAction =
            isPost &&
            recordingSeriesHierarchyRoute(
                path,
                recordingSeriesHierarchyBackendId);
        const bool isPublicBrowserRecordingSessionCreate =
            isPost && path == "/api/v1/browser/recording-playback-sessions";
        const bool isPublicBrowserRecordingSessionControl =
            isPost && path == "/api/v1/browser/recording-playback-sessions/control";
        const bool isPublicBrowserRecordingHistory =
            isPost && (path == "/api/v1/browser/recording-playback-sessions/progress" ||
                       path == "/api/v1/browser/recording-playback-sessions/activity");
        const bool isPublicBrowserIptvSession =
            isPost && path == "/api/v1/addons/iptv/playback-sessions";
        const bool isMediaSessionMutation = isPost && path == "/api/media/sessions";
        const bool isRecordingPlaybackSessionCreate =
            isMediaSessionMutation || isPublicBrowserRecordingSessionCreate ||
            isPublicBrowserRecordingSessionControl || isPublicBrowserRecordingHistory ||
            isPublicBrowserIptvSession;
        // Control-plane reservation. Media bytes use the separately guarded
        // /api/v1/media/sessions/{sessionId}/... gateway namespace.
        const bool isPublicDeviceRecordingSessionCreate =
            isPost && path == "/api/v1/recording-playback-sessions";
        const bool isPublicDeviceRecordingProgressUpdate =
            isPost && path == "/api/v1/recording-playback-sessions/progress";
        const bool isPublicDeviceLiveSessionCreate =
            isPost && path == "/api/v1/live-playback-sessions";
        const std::string liveSessionPrefix =
            "/api/v1/live-playback-sessions/";
        const bool isPublicDeviceLiveSessionRead =
            request.method == "GET" &&
            path.rfind(liveSessionPrefix, 0) == 0;
        const bool isPublicDeviceLiveSessionStop =
            isPost && path.rfind(liveSessionPrefix, 0) == 0 &&
            path.size() > liveSessionPrefix.size() + 5U &&
            path.compare(path.size()-5U, 5U, "/stop") == 0 &&
            path.find('/', liveSessionPrefix.size()) == path.size()-5U;
        const std::string playbackStopPrefix =
            "/api/v1/recording-playback-sessions/";
        const bool isPublicDeviceRecordingSessionRead =
            request.method == "GET" &&
            path.rfind(playbackStopPrefix, 0) == 0;
        const bool isPublicDeviceRecordingSubtitleSelection =
            isPost && path.rfind(playbackStopPrefix, 0) == 0 &&
            path.size() > playbackStopPrefix.size() +
                std::string("/subtitles").size() &&
            path.compare(path.size() - std::string("/subtitles").size(),
                         std::string("/subtitles").size(), "/subtitles") == 0 &&
            path.find('/', playbackStopPrefix.size()) ==
                path.size() - std::string("/subtitles").size();
        const bool isPublicDeviceRecordingSessionStop =
            isPost && path.rfind(playbackStopPrefix, 0) == 0 &&
            path.size() > playbackStopPrefix.size() +
                std::string("/stop").size() &&
            path.compare(
                path.size() - std::string("/stop").size(),
                std::string("/stop").size(), "/stop") == 0 &&
            path.find('/', playbackStopPrefix.size()) ==
                path.size() - std::string("/stop").size();
        const std::string publicOperationPrefix =
            "/api/v1/operations/";
        const bool isPublicOperationResource =
            path.compare(
                0,
                publicOperationPrefix.size(),
                publicOperationPrefix) == 0 &&
            path.size() > publicOperationPrefix.size() &&
            path.find(
                '/',
                publicOperationPrefix.size()) ==
                std::string::npos;
        const bool isPublicOperationRead =
            request.method == "GET" &&
            isPublicOperationResource;
        const std::string operationEventSuffix = "/events";
        const bool isPublicOperationEventResource =
            path.compare(0, publicOperationPrefix.size(),
                         publicOperationPrefix) == 0 &&
            path.size() > publicOperationPrefix.size() +
                operationEventSuffix.size() &&
            path.compare(path.size() - operationEventSuffix.size(),
                         operationEventSuffix.size(),
                         operationEventSuffix) == 0 &&
            path.find('/', publicOperationPrefix.size()) ==
                path.size() - operationEventSuffix.size();
        const bool isPublicOperationEventRead =
            request.method == "GET" && isPublicOperationEventResource;
        const bool isPublicBackendCollection =
            path == "/api/v1/backends";
        const std::string snapshotPrefix = "/api/v1/backends/";
        const std::string snapshotSuffix = "/snapshot";
        const bool isPublicBackendSnapshot =
            path.size() > snapshotPrefix.size() + snapshotSuffix.size() &&
            path.compare(0, snapshotPrefix.size(), snapshotPrefix) == 0 &&
            path.compare(path.size() - snapshotSuffix.size(), snapshotSuffix.size(),
                         snapshotSuffix) == 0 &&
            path.find('/', snapshotPrefix.size()) == path.size() - snapshotSuffix.size();
        const std::string publicSnapshotBackend = isPublicBackendSnapshot
            ? path.substr(snapshotPrefix.size(),
                path.size() - snapshotPrefix.size() - snapshotSuffix.size())
            : std::string{};
        const std::string mediaImportCapabilityPrefix = "/api/v1/backends/";
        const std::string mediaImportCapabilitySuffix =
            "/capabilities/media-import";
        const bool isPublicMediaImportCapabilityResource =
            path.compare(0, mediaImportCapabilityPrefix.size(),
                         mediaImportCapabilityPrefix) == 0 &&
            path.size() > mediaImportCapabilityPrefix.size() +
                          mediaImportCapabilitySuffix.size() &&
            path.compare(path.size() - mediaImportCapabilitySuffix.size(),
                         mediaImportCapabilitySuffix.size(),
                         mediaImportCapabilitySuffix) == 0 &&
            path.substr(mediaImportCapabilityPrefix.size(),
                path.size() - mediaImportCapabilityPrefix.size() -
                mediaImportCapabilitySuffix.size()).find('/') ==
                    std::string::npos;
        const std::string mediaImportCollectionSuffix = "/media-imports";
        const bool mediaImportCollectionPrefix =
            path.compare(0, mediaImportCapabilityPrefix.size(),
                         mediaImportCapabilityPrefix) == 0 &&
            path.size() > mediaImportCapabilityPrefix.size() +
                mediaImportCollectionSuffix.size() &&
            path.compare(path.size() - mediaImportCollectionSuffix.size(),
                         mediaImportCollectionSuffix.size(),
                         mediaImportCollectionSuffix) == 0;
        const std::string publicMediaImportBackendId =
            mediaImportCollectionPrefix
                ? path.substr(mediaImportCapabilityPrefix.size(),
                    path.size() - mediaImportCapabilityPrefix.size() -
                    mediaImportCollectionSuffix.size())
                : std::string();
        const bool isPublicMediaImportCollection =
            !publicMediaImportBackendId.empty() &&
            publicMediaImportBackendId.size() <= 128U &&
            publicMediaImportBackendId != "*" &&
            publicMediaImportBackendId != "." &&
            publicMediaImportBackendId != ".." &&
            std::all_of(publicMediaImportBackendId.begin(),
                publicMediaImportBackendId.end(), [](unsigned char ch) {
                    return std::isalnum(ch) || ch == '-' ||
                        ch == '_' || ch == '.';
                });
        const bool isPublicMediaImportCreate =
            isPost && isPublicMediaImportCollection;
        const std::string metadataResolveSuffix = "/metadata/resolve";
        const bool metadataResolvePrefix =
            path.compare(0, mediaImportCapabilityPrefix.size(),
                         mediaImportCapabilityPrefix) == 0 &&
            path.size() > mediaImportCapabilityPrefix.size() +
                metadataResolveSuffix.size() &&
            path.compare(path.size() - metadataResolveSuffix.size(),
                         metadataResolveSuffix.size(),
                         metadataResolveSuffix) == 0;
        const std::string publicMetadataResolveBackendId =
            metadataResolvePrefix
                ? path.substr(mediaImportCapabilityPrefix.size(),
                    path.size() - mediaImportCapabilityPrefix.size() -
                    metadataResolveSuffix.size())
                : std::string();
        const bool isPublicMetadataResolve = isPost &&
            !publicMetadataResolveBackendId.empty() &&
            publicMetadataResolveBackendId.size() <= 128U &&
            publicMetadataResolveBackendId != "*" &&
            publicMetadataResolveBackendId != "." &&
            publicMetadataResolveBackendId != ".." &&
            std::all_of(publicMetadataResolveBackendId.begin(),
                publicMetadataResolveBackendId.end(), [](unsigned char ch) {
                    return std::isalnum(ch) || ch == '-' ||
                        ch == '_' || ch == '.';
                });

        const std::string metadataArtworkSuffix = "/metadata/artwork";
        const bool metadataArtworkPrefix =
            path.compare(0, mediaImportCapabilityPrefix.size(),
                         mediaImportCapabilityPrefix) == 0 &&
            path.size() > mediaImportCapabilityPrefix.size() +
                metadataArtworkSuffix.size() &&
            path.compare(path.size() - metadataArtworkSuffix.size(),
                         metadataArtworkSuffix.size(),
                         metadataArtworkSuffix) == 0;
        const std::string publicMetadataArtworkBackendId =
            metadataArtworkPrefix
                ? path.substr(mediaImportCapabilityPrefix.size(),
                    path.size() - mediaImportCapabilityPrefix.size() -
                    metadataArtworkSuffix.size())
                : std::string();
        const bool isPublicMetadataArtwork = request.method == "GET" &&
            !publicMetadataArtworkBackendId.empty() &&
            publicMetadataArtworkBackendId.size() <= 128U &&
            publicMetadataArtworkBackendId != "*" &&
            publicMetadataArtworkBackendId != "." &&
            publicMetadataArtworkBackendId != ".." &&
            std::all_of(publicMetadataArtworkBackendId.begin(),
                publicMetadataArtworkBackendId.end(), [](unsigned char ch) {
                    return std::isalnum(ch) || ch == '-' ||
                        ch == '_' || ch == '.';
                });

        const std::string mediaImportSourcesSuffix = "/media-import-sources";
        const bool isPublicMediaImportSourcesResource =
            path.compare(0, mediaImportCapabilityPrefix.size(),
                         mediaImportCapabilityPrefix) == 0 &&
            path.size() > mediaImportCapabilityPrefix.size() +
                mediaImportSourcesSuffix.size() &&
            path.compare(path.size() - mediaImportSourcesSuffix.size(),
                         mediaImportSourcesSuffix.size(),
                         mediaImportSourcesSuffix) == 0 &&
            path.substr(mediaImportCapabilityPrefix.size(),
                path.size() - mediaImportCapabilityPrefix.size() -
                mediaImportSourcesSuffix.size()).find('/') ==
                    std::string::npos;
        const std::string mediaImportPreviewMarker = "/media-import-sources/";
        const std::string mediaImportPreviewSuffix = "/preview";
        bool isPublicMediaImportPreviewResource = false;
        if (path.compare(0, mediaImportCapabilityPrefix.size(),
                         mediaImportCapabilityPrefix) == 0 &&
            path.size() > mediaImportCapabilityPrefix.size() +
                mediaImportPreviewMarker.size() +
                mediaImportPreviewSuffix.size() &&
            path.compare(path.size() - mediaImportPreviewSuffix.size(),
                mediaImportPreviewSuffix.size(),
                mediaImportPreviewSuffix) == 0) {
            const auto split = path.find(
                mediaImportPreviewMarker, mediaImportCapabilityPrefix.size());
            if (split != std::string::npos) {
                const std::string backend = path.substr(
                    mediaImportCapabilityPrefix.size(),
                    split - mediaImportCapabilityPrefix.size());
                const std::string token = path.substr(
                    split + mediaImportPreviewMarker.size(),
                    path.size() - mediaImportPreviewSuffix.size() -
                        split - mediaImportPreviewMarker.size());
                isPublicMediaImportPreviewResource =
                    !backend.empty() && backend.size() <= 128U &&
                    backend != "." && backend != ".." && backend != "*" &&
                    std::all_of(backend.begin(), backend.end(),
                        [](unsigned char c) {
                            return std::isalnum(c) || c == '.' ||
                                c == '-' || c == '_';
                        }) &&
                    token.size() >= 16U && token.size() <= 64U &&
                    std::all_of(token.begin(), token.end(),
                        [](unsigned char c) {
                            return std::isalnum(c) || c == '-' || c == '_';
                        });
            }
        }
        const std::string mediaCheckBase = "/api/v1/backends/";
        const std::string mediaCheckCapabilitySuffix =
            "/capabilities/media-check";
        const std::string mediaCheckCollectionSuffix = "/media-checks";
        std::string publicMediaCheckBackendId;
        bool isPublicMediaCheckCapabilityResource = false;
        bool isPublicMediaCheckCollection = false;
        bool isPublicMediaCheckStatusResource = false;
        bool isPublicMediaShrinkCapabilityResource = false;
        bool isPublicMediaShrinkPlanCollection = false;
        bool isPublicMediaShrinkStageCollection = false;
        bool isPublicMediaShrinkPublishCollection = false;
        bool isPublicMediaShrinkReviewResource = false;
        bool isPublicMediaShrinkOperationResource = false;
        bool isPublicMediaShrinkRecordingResource = false;
        std::string publicMediaShrinkBackendId;
        if (path.compare(0, mediaCheckBase.size(), mediaCheckBase) == 0) {
            const std::size_t split = path.find('/', mediaCheckBase.size());
            if (split != std::string::npos) {
                const std::string candidate = path.substr(
                    mediaCheckBase.size(), split - mediaCheckBase.size());
                const std::string tail = path.substr(split);
                const bool valid = !candidate.empty() &&
                    candidate.size() <= 128 &&
                    candidate != "." && candidate != ".." &&
                    candidate != "*" &&
                    std::all_of(candidate.begin(), candidate.end(),
                        [](unsigned char ch) {
                            return std::isalnum(ch) || ch == '-' ||
                                ch == '_' || ch == '.';
                        });
                if (valid) {
                    isPublicMediaCheckCapabilityResource =
                        tail == mediaCheckCapabilitySuffix;
                    isPublicMediaCheckCollection =
                        tail == mediaCheckCollectionSuffix;
                    isPublicMediaCheckStatusResource =
                        tail.compare(0, mediaCheckCollectionSuffix.size() + 1,
                            mediaCheckCollectionSuffix + "/") == 0 &&
                        tail.find('/', mediaCheckCollectionSuffix.size() + 1)
                            == std::string::npos;
                    if (isPublicMediaCheckCapabilityResource ||
                        isPublicMediaCheckCollection ||
                        isPublicMediaCheckStatusResource)
                        publicMediaCheckBackendId = candidate;
                    isPublicMediaShrinkCapabilityResource =
                        tail == "/capabilities/media-shrink";
                    isPublicMediaShrinkPlanCollection =
                        tail == "/media-shrink-plans";
                    isPublicMediaShrinkStageCollection =
                        tail == "/media-shrink-stages";
                    isPublicMediaShrinkPublishCollection =
                        tail == "/media-shrink-publications";
                    const std::string reviewPrefix = "/media-shrink-reviews/";
                    isPublicMediaShrinkReviewResource =
                        tail.compare(0, reviewPrefix.size(), reviewPrefix) == 0 &&
                        tail.size() > reviewPrefix.size() &&
                        tail.find('/', reviewPrefix.size()) == std::string::npos;
                    const std::string operationPrefix =
                        "/media-shrink-operations/";
                    isPublicMediaShrinkOperationResource =
                        tail.compare(0, operationPrefix.size(),
                                     operationPrefix) == 0 &&
                        tail.size() > operationPrefix.size() &&
                        tail.find('/', operationPrefix.size()) ==
                            std::string::npos;
                    const std::string recordingPrefix =
                        "/media-shrink-recordings/";
                    isPublicMediaShrinkRecordingResource =
                        tail.compare(0, recordingPrefix.size(),
                                     recordingPrefix) == 0 &&
                        tail.size() > recordingPrefix.size() &&
                        tail.find('/', recordingPrefix.size()) ==
                            std::string::npos;
                    if (isPublicMediaShrinkCapabilityResource ||
                        isPublicMediaShrinkPlanCollection ||
                        isPublicMediaShrinkStageCollection ||
                        isPublicMediaShrinkPublishCollection ||
                        isPublicMediaShrinkReviewResource ||
                        isPublicMediaShrinkOperationResource ||
                        isPublicMediaShrinkRecordingResource)
                        publicMediaShrinkBackendId = candidate;
                }
            }
        }
        const bool isPublicMediaCheckCreate =
            isPost && isPublicMediaCheckCollection;
        const bool isPublicMediaShrinkPlanCreate =
            isPost && isPublicMediaShrinkPlanCollection;
        const bool isPublicMediaShrinkStageCreate =
            isPost && isPublicMediaShrinkStageCollection;
        const bool isPublicMediaShrinkPublishCreate =
            isPost && isPublicMediaShrinkPublishCollection;
        const bool isPublicBackendRead =
            request.method == "GET" &&
            (isPublicBackendCollection || isPublicBackendSnapshot || isPublicMediaImportCapabilityResource ||
             isPublicMediaImportCollection || isPublicMediaImportSourcesResource ||
             isPublicMediaImportPreviewResource ||
             isPublicMediaCheckCapabilityResource ||
             isPublicMediaShrinkCapabilityResource);
        const bool isPublicAccountCollection =
            path == "/api/v1/accounts";
        const std::string publicAccountPrefix =
            "/api/v1/accounts/";
        const bool isPublicAccountResource =
            path.compare(
                0,
                publicAccountPrefix.size(),
                publicAccountPrefix) == 0 &&
            path.size() > publicAccountPrefix.size() &&
            path.find(
                '/',
                publicAccountPrefix.size()) ==
                std::string::npos;
        std::string publicAccountGrantAccountId;
        const std::string publicAccountGrantSuffix =
            "/grants";
        const bool isPublicAccountGrantResource =
            path.compare(
                0,
                publicAccountPrefix.size(),
                publicAccountPrefix) == 0 &&
            path.size() >
                publicAccountPrefix.size() +
                publicAccountGrantSuffix.size() &&
            path.compare(
                path.size() -
                    publicAccountGrantSuffix.size(),
                publicAccountGrantSuffix.size(),
                publicAccountGrantSuffix) == 0 &&
            (publicAccountGrantAccountId =
                path.substr(
                    publicAccountPrefix.size(),
                    path.size() -
                        publicAccountPrefix.size() -
                        publicAccountGrantSuffix.size()))
                    .find('/') == std::string::npos &&
            !publicAccountGrantAccountId.empty();
        const bool isPublicDeviceCollectionRead =
            request.method == "GET" && path == "/api/v1/devices";
        const std::string publicDeviceGrantPrefix = "/api/v1/devices/";
        const std::string publicDeviceGrantSuffix = "/grants";
        const bool isPublicDeviceGrantResource =
            path.compare(0U, publicDeviceGrantPrefix.size(),
                         publicDeviceGrantPrefix) == 0 &&
            path.size() > publicDeviceGrantPrefix.size() +
                          publicDeviceGrantSuffix.size() &&
            path.compare(path.size() - publicDeviceGrantSuffix.size(),
                         publicDeviceGrantSuffix.size(),
                         publicDeviceGrantSuffix) == 0 &&
            path.find('/', publicDeviceGrantPrefix.size()) ==
                path.size() - publicDeviceGrantSuffix.size();
        const std::string lifecycleSuffix = "/lifecycle";
        const bool lifecycleCandidate =
            path.compare(0U, publicDeviceGrantPrefix.size(),
                         publicDeviceGrantPrefix) == 0 &&
            path.size() > publicDeviceGrantPrefix.size() +
                          lifecycleSuffix.size() &&
            path.compare(path.size() - lifecycleSuffix.size(),
                         lifecycleSuffix.size(), lifecycleSuffix) == 0;
        const std::string lifecycleMiddle = lifecycleCandidate
            ? path.substr(publicDeviceGrantPrefix.size(),
                          path.size() - publicDeviceGrantPrefix.size() -
                              lifecycleSuffix.size())
            : "";
        const std::string lifecycleMarker = "/credentials/";
        const std::size_t lifecycleMarkerAt =
            lifecycleMiddle.find(lifecycleMarker);
        const bool isPublicDeviceLifecycleCredential =
            lifecycleCandidate &&
            lifecycleMarkerAt != std::string::npos &&
            lifecycleMarkerAt > 0U &&
            lifecycleMarkerAt + lifecycleMarker.size() <
                lifecycleMiddle.size() &&
            lifecycleMiddle.find('/', lifecycleMarkerAt +
                    lifecycleMarker.size()) == std::string::npos;
        const bool isPublicDeviceLifecycleResource =
            lifecycleCandidate &&
            ((lifecycleMarkerAt == std::string::npos &&
              !lifecycleMiddle.empty() &&
              lifecycleMiddle.find('/') == std::string::npos) ||
             isPublicDeviceLifecycleCredential);
        const bool isPublicDeviceLifecycleRead =
            request.method == "GET" && isPublicDeviceLifecycleResource;
        const bool isPublicDeviceLifecycleMutation =
            isPost && isPublicDeviceLifecycleResource;
        const std::string rotationSuffix = "/rotate";
        const bool isPublicDeviceCredentialRotation =
            isPost &&
            path.compare(0U, publicDeviceGrantPrefix.size(),
                         publicDeviceGrantPrefix) == 0 &&
            path.size() > publicDeviceGrantPrefix.size() +
                          lifecycleMarker.size() + rotationSuffix.size() &&
            path.compare(path.size() - rotationSuffix.size(),
                         rotationSuffix.size(), rotationSuffix) == 0 &&
            [&]() {
                const std::string middle = path.substr(
                    publicDeviceGrantPrefix.size(),
                    path.size() - publicDeviceGrantPrefix.size() -
                        rotationSuffix.size());
                const std::size_t marker = middle.find(lifecycleMarker);
                return marker != std::string::npos && marker > 0U &&
                    marker + lifecycleMarker.size() < middle.size() &&
                    middle.find('/', marker + lifecycleMarker.size()) ==
                        std::string::npos;
            }();

        const bool isPublicDeviceGrantRead =
            request.method == "GET" && isPublicDeviceGrantResource;
        const bool isPublicDeviceGrantMutation =
            isPost && isPublicDeviceGrantResource;
        const std::string playbackAccountSuffix = "/playback-account";
        const bool isPublicDevicePlaybackAccountResource =
            path.compare(0U, publicDeviceGrantPrefix.size(),
                         publicDeviceGrantPrefix) == 0 &&
            path.size() > publicDeviceGrantPrefix.size() +
                          playbackAccountSuffix.size() &&
            path.compare(path.size() - playbackAccountSuffix.size(),
                         playbackAccountSuffix.size(),
                         playbackAccountSuffix) == 0 &&
            path.find('/', publicDeviceGrantPrefix.size()) ==
                path.size() - playbackAccountSuffix.size();
        const bool isPublicDevicePlaybackAccountRead =
            request.method == "GET" && isPublicDevicePlaybackAccountResource;
        const bool isPublicDevicePlaybackAccountMutation =
            isPost && isPublicDevicePlaybackAccountResource;

        const bool isPublicAccountGrantRead =
            request.method == "GET" &&
            isPublicAccountGrantResource;
        std::string publicAccountCredentialAccountId;
        const std::string publicAccountCredentialSuffix =
            "/credentials";
        const bool isPublicAccountCredentialResource =
            path.compare(
                0,
                publicAccountPrefix.size(),
                publicAccountPrefix) == 0 &&
            path.size() >
                publicAccountPrefix.size() +
                publicAccountCredentialSuffix.size() &&
            path.compare(
                path.size() -
                    publicAccountCredentialSuffix.size(),
                publicAccountCredentialSuffix.size(),
                publicAccountCredentialSuffix) == 0 &&
            (publicAccountCredentialAccountId =
                path.substr(
                    publicAccountPrefix.size(),
                    path.size() -
                        publicAccountPrefix.size() -
                        publicAccountCredentialSuffix.size()))
                    .find('/') == std::string::npos &&
            !publicAccountCredentialAccountId.empty();
        std::string publicAccountCredentialItemAccountId;
        std::string publicAccountCredentialItemId;
        const std::string publicAccountCredentialItemMarker =
            "/credentials/";
        const std::size_t publicAccountCredentialItemMarkerOffset =
            path.compare(
                0,
                publicAccountPrefix.size(),
                publicAccountPrefix) == 0
                ? path.find(
                    publicAccountCredentialItemMarker,
                    publicAccountPrefix.size())
                : std::string::npos;
        const bool isPublicAccountCredentialItemResource =
            publicAccountCredentialItemMarkerOffset != std::string::npos &&
            (publicAccountCredentialItemAccountId =
                path.substr(
                    publicAccountPrefix.size(),
                    publicAccountCredentialItemMarkerOffset -
                        publicAccountPrefix.size()))
                    .find('/') == std::string::npos &&
            !publicAccountCredentialItemAccountId.empty() &&
            (publicAccountCredentialItemId =
                path.substr(
                    publicAccountCredentialItemMarkerOffset +
                    publicAccountCredentialItemMarker.size()))
                    .find('/') == std::string::npos &&
            !publicAccountCredentialItemId.empty();

        std::string publicAccountSessionAccountId;
        const std::string publicAccountSessionSuffix =
            "/sessions";
        const bool isPublicAccountSessionResource =
            path.compare(
                0,
                publicAccountPrefix.size(),
                publicAccountPrefix) == 0 &&
            path.size() >
                publicAccountPrefix.size() +
                publicAccountSessionSuffix.size() &&
            path.compare(
                path.size() -
                    publicAccountSessionSuffix.size(),
                publicAccountSessionSuffix.size(),
                publicAccountSessionSuffix) == 0 &&
            (publicAccountSessionAccountId =
                path.substr(
                    publicAccountPrefix.size(),
                    path.size() -
                        publicAccountPrefix.size() -
                        publicAccountSessionSuffix.size()))
                    .find('/') == std::string::npos &&
            !publicAccountSessionAccountId.empty();
        std::string publicAccountSessionItemAccountId;
        std::string publicAccountSessionItemId;
        const std::string publicAccountSessionItemMarker =
            "/sessions/";
        const std::size_t publicAccountSessionItemMarkerOffset =
            path.compare(
                0,
                publicAccountPrefix.size(),
                publicAccountPrefix) == 0
                ? path.find(
                    publicAccountSessionItemMarker,
                    publicAccountPrefix.size())
                : std::string::npos;
        const bool isPublicAccountSessionItemResource =
            publicAccountSessionItemMarkerOffset != std::string::npos &&
            (publicAccountSessionItemAccountId =
                path.substr(
                    publicAccountPrefix.size(),
                    publicAccountSessionItemMarkerOffset -
                        publicAccountPrefix.size()))
                    .find('/') == std::string::npos &&
            !publicAccountSessionItemAccountId.empty() &&
            (publicAccountSessionItemId =
                path.substr(
                    publicAccountSessionItemMarkerOffset +
                    publicAccountSessionItemMarker.size()))
                    .find('/') == std::string::npos &&
            !publicAccountSessionItemId.empty();

        const std::string publicDevicePairingCollection =
            "/api/v1/device-pairings";
        const std::string publicDevicePairingPrefix =
            "/api/v1/device-pairings/";
        const bool isPublicDevicePairingCollection =
            path == publicDevicePairingCollection;
        const bool isPublicDevicePairingItem =
            path.compare(
                0U,
                publicDevicePairingPrefix.size(),
                publicDevicePairingPrefix) == 0 &&
            path.size() > publicDevicePairingPrefix.size() &&
            path.find(
                '/',
                publicDevicePairingPrefix.size()) ==
                std::string::npos;
        const bool hasPublicDevicePairingToken =
            !headerValue(
                request,
                "X-VDR-Suite-Pairing-Token").empty();
        const std::string publicDeviceCredentialSuffix = "/credential";
        const bool isPublicDeviceCredentialIssueResource =
            isPost &&
            path.compare(0U, publicDevicePairingPrefix.size(),
                         publicDevicePairingPrefix) == 0 &&
            path.size() > publicDevicePairingPrefix.size() +
                          publicDeviceCredentialSuffix.size() &&
            path.compare(path.size() - publicDeviceCredentialSuffix.size(),
                         publicDeviceCredentialSuffix.size(),
                         publicDeviceCredentialSuffix) == 0 &&
            path.find('/', publicDevicePairingPrefix.size()) ==
                path.size() - publicDeviceCredentialSuffix.size();
        const bool isPublicDeviceCredentialIssue =
            isPublicDeviceCredentialIssueResource &&
            hasPublicDevicePairingToken;
        const bool isPublicDevicePairingBootstrapCreate =
            isPost &&
            isPublicDevicePairingCollection;
        const bool isPublicDevicePairingBootstrapPoll =
            request.method == "GET" &&
            isPublicDevicePairingItem &&
            hasPublicDevicePairingToken;
        const bool isPublicDevicePairingAdminRead =
            request.method == "GET" &&
            (isPublicDevicePairingCollection ||
             isPublicDevicePairingItem) &&
            !isPublicDevicePairingBootstrapPoll;
        const bool isPublicDevicePairingDecision =
            isPost &&
            isPublicDevicePairingItem;

        if (isPublicDeviceCredentialIssueResource &&
            !hasPublicDevicePairingToken)
        {
            AuthorizationDecision decision;
            decision.reasonCode = "pairing_token_required";
            decision.permission = "device.pairing.issue";
            decision.backendId = "*";
            decision.action = "device_pairing.issue";
            return rejectWithAudit(
                gate, decision, 401,
                "A pairing token is required", "");
        }

        if (isPublicDevicePairingBootstrapCreate ||
            isPublicDevicePairingBootstrapPoll ||
            isPublicDeviceCredentialIssue)
        {
            gate.allowed = true;
            return gate;
        }

        const bool isPublicAccountCredentialRead =
            request.method == "GET" &&
            (isPublicAccountCredentialResource ||
             isPublicAccountCredentialItemResource);
        const bool isPublicAccountSessionRead =
            request.method == "GET" &&
            (isPublicAccountSessionResource ||
             isPublicAccountSessionItemResource);
        const bool isPublicAccountRead =
            request.method == "GET" &&
            (isPublicAccountCollection ||
             isPublicAccountResource);
        const bool isPublicAccountCreate =
            isPost &&
            isPublicAccountCollection;
        const bool isPublicAccountMutation =
            isPost &&
            isPublicAccountResource;
        const bool isPublicAccountGrantMutation =
            isPost &&
            isPublicAccountGrantResource;
        const bool isPublicAccountCredentialMutation =
            isPost &&
            isPublicAccountCredentialItemResource;
        const bool isPublicAccountSessionMutation =
            isPost &&
            isPublicAccountSessionItemResource;
        const std::string publicRecordingItemPrefix =
            "/api/v1/recordings/";
        const bool isPublicRecordingDetail =
            path.compare(0U, publicRecordingItemPrefix.size(),
                publicRecordingItemPrefix) == 0 &&
            path.size() > publicRecordingItemPrefix.size() &&
            path.find('/', publicRecordingItemPrefix.size()) ==
                std::string::npos;
        const std::size_t artworkSlash =
            path.find("/artwork", publicRecordingItemPrefix.size());
        const bool isPublicRecordingArtwork =
            path.compare(0U, publicRecordingItemPrefix.size(),
                publicRecordingItemPrefix) == 0 &&
            artworkSlash != std::string::npos &&
            (artworkSlash + 8U == path.size() ||
             (artworkSlash + 8U < path.size() &&
              path[artworkSlash + 8U] == '/'));
        const bool isPublicRecordingRead =
            request.method == "GET" &&
            (path == "/api/v1/recordings" ||
             isPublicRecordingDetail ||
             isPublicRecordingArtwork ||
             isPublicRecordingEditRead ||
             isPublicManualMetadataRead ||
             path == "/api/v1/genres" ||
             path == "/api/v1/genres/recordings" ||
             path == "/api/v1/search/recordings" ||
             path == "/api/v1/search");
        // IPTV browsing uses the existing native channel discovery rights.
        // Unlike the federated native collection, every IPTV page is scoped
        // to exactly one backend and one source generation.
        const bool isIptvBrowseResource =
            path == "/api/v1/addons/iptv/library" ||
            path == "/api/v1/addons/iptv/groups" ||
            path == "/api/v1/addons/iptv/channels" ||
            path == "/api/v1/addons/iptv/catalog-logo";
        const bool isPublicChannelCollection =
            path == "/api/v1/channels" || isIptvBrowseResource;
        const bool isPublicEpgNowNext =
            path == "/api/v1/genres/epg" ||
            path == "/api/v1/genres/epg/events" ||
            path == "/api/v1/epg/now-next" ||
            path == "/api/v1/epg/window" ||
            path == "/api/v1/epg/event" ||
            path == "/api/v1/epg/artwork" ||
            path == "/api/v1/epg/preferred-artwork" ||
            path == "/api/v1/search/epg";
        const std::string nativeTimerItemPrefix = "/api/v1/native-timers/";
        const bool isPublicNativeTimerItem =
            path.compare(0U, nativeTimerItemPrefix.size(),
                nativeTimerItemPrefix) == 0 &&
            path.size() > nativeTimerItemPrefix.size() &&
            path.find('/', nativeTimerItemPrefix.size()) ==
                std::string::npos;
        // Direct external/unbound actions inherit the EXACT existing
        // Public-v1 timers.modify / timers.delete authorization and CSRF.
        const auto nativeDirectPath = [&](const std::string& suffix) {
            return isPost &&
                path.compare(0U, nativeTimerItemPrefix.size(),
                    nativeTimerItemPrefix) == 0 &&
                path.size() > nativeTimerItemPrefix.size() + suffix.size() &&
                path.compare(path.size() - suffix.size(),
                    suffix.size(), suffix) == 0 &&
                path.find('/', nativeTimerItemPrefix.size()) ==
                    path.size() - suffix.size();
        };
        const bool isPublicNativeTimerDirectUpdate =
            nativeDirectPath("/direct-update");
        const bool isPublicNativeTimerDirectDelete =
            nativeDirectPath("/direct-delete");
        const std::string modificationSuffix = "/modifications";
        const bool isPublicNativeTimerModify =
            (isPost && path.compare(0U, nativeTimerItemPrefix.size(),
                nativeTimerItemPrefix) == 0 &&
            path.size() > nativeTimerItemPrefix.size() + modificationSuffix.size() &&
            path.compare(path.size() - modificationSuffix.size(),
                modificationSuffix.size(), modificationSuffix) == 0 &&
            path.find('/', nativeTimerItemPrefix.size()) ==
                path.size() - modificationSuffix.size()) ||
            isPublicNativeTimerDirectUpdate;
        const bool isPublicNativeTimerDelete =
            (request.method == "DELETE" && isPublicNativeTimerItem) ||
            isPublicNativeTimerDirectDelete;
        const std::string nativeAuxSuffix = "/aux";
        const bool isPublicNativeTimerAuxRead =
            request.method == "GET" &&
            path.compare(0U, nativeTimerItemPrefix.size(),
                nativeTimerItemPrefix) == 0 &&
            path.size() > nativeTimerItemPrefix.size() + nativeAuxSuffix.size() &&
            path.compare(path.size() - nativeAuxSuffix.size(),
                nativeAuxSuffix.size(), nativeAuxSuffix) == 0 &&
            path.find('/', nativeTimerItemPrefix.size()) ==
                path.size() - nativeAuxSuffix.size();
        const bool isPublicNativeTimerRead =
            request.method == "GET" &&
            (path == "/api/v1/native-timers" || isPublicNativeTimerItem ||
             isPublicNativeTimerAuxRead ||
             path == "/api/v1/native-timers/conflicts/live" ||
             path == "/api/v1/native-timers/live/list");
        const bool isPublicDeviceEventRead =
            request.method == "GET" && path == "/api/v1/events";
        const bool isPublicEpgNowNextRead =
            request.method == "GET" && isPublicEpgNowNext;
        std::vector<std::string> publicChannelBackendIds;
        bool publicChannelBackendScopeValid = true;
        if (isPublicChannelCollection)
        {
            publicChannelBackendIds =
                queryStringValues(request.path, "backendId");
            if (publicChannelBackendIds.empty() ||
                publicChannelBackendIds.size() > 16U ||
                (isIptvBrowseResource && publicChannelBackendIds.size() != 1U))
            {
                publicChannelBackendScopeValid = false;
            }
            for (const std::string& candidate : publicChannelBackendIds)
            {
                const bool validBackend =
                    !candidate.empty() &&
                    candidate.size() <= 128U &&
                    std::all_of(
                        candidate.begin(),
                        candidate.end(),
                        [](unsigned char character) {
                            return std::isalnum(character) ||
                                character == '.' ||
                                character == '_' ||
                                character == '-';
                        });
                if (!validBackend)
                    publicChannelBackendScopeValid = false;
            }
            std::sort(
                publicChannelBackendIds.begin(),
                publicChannelBackendIds.end());
            if (std::adjacent_find(
                    publicChannelBackendIds.begin(),
                    publicChannelBackendIds.end()) !=
                publicChannelBackendIds.end())
            {
                publicChannelBackendScopeValid = false;
            }
        }
        const bool isPublicChannelRead =
            request.method == "GET" &&
            isPublicChannelCollection;
        const std::string publicSearchTimerCollection =
            "/api/v1/search-timers";
        const std::string publicSearchTimerPreviewPrefix =
            "/api/v1/search-timers/";
        const bool isPublicSearchTimerPreviewResource =
            path.size() > publicSearchTimerPreviewPrefix.size() + 8U &&
            path.compare(0U, publicSearchTimerPreviewPrefix.size(),
                publicSearchTimerPreviewPrefix) == 0 &&
            path.compare(path.size() - 8U, 8U, "/preview") == 0;
        const bool isPublicSearchTimerDraftPreview =
            path == "/api/v1/search-timers/draft-preview";
        const bool isPublicSearchTimerPreviewRead =
            request.method == "GET" &&
            (isPublicSearchTimerPreviewResource || isPublicSearchTimerDraftPreview);
        // Manual and EPG one-shot CREATE share the EXISTING exact
        // timers.create authorization, Browser CSRF and audited mutation.
        const bool isPublicEpgTimerIntentCreate =
            isPost && (path == "/api/v1/epg/timer-intents" ||
                       path == "/api/v1/manual/timer-intents" ||
                       path == "/api/v1/native-timers/actions/create");
        const std::string publicEpgTimerBackendId =
            isPublicEpgTimerIntentCreate
                ? jsonStringValue(request.body, "backendId") : std::string();
        const bool isPublicSearchTimerCreate =
            isPost && path == publicSearchTimerCollection;
        // Public-v1 mutations are protected independently of legacy
        // SearchTimer routes. Only canonical public IDs may select a rule.
        const std::string searchMutationPrefix =
            "/api/v1/search-timers/";
        const bool searchMutationUnderPrefix =
            path.compare(0U, searchMutationPrefix.size(),
                searchMutationPrefix) == 0;
        const std::string searchMutationRest = searchMutationUnderPrefix
            ? path.substr(searchMutationPrefix.size()) : std::string();
        const bool searchMutationItem =
            searchMutationRest.size() == 35U &&
            searchMutationRest.compare(0U, 3U, "st_") == 0 &&
            std::all_of(searchMutationRest.begin() + 3,
                searchMutationRest.end(), [](unsigned char c) {
                    return (c >= '0' && c <= '9') ||
                        (c >= 'a' && c <= 'f');
                });
        const bool searchMutationActivate =
            searchMutationRest.size() == 44U &&
            searchMutationRest.compare(35U, 9U, "/activate") == 0;
        const bool searchMutationDeactivate =
            searchMutationRest.size() == 46U &&
            searchMutationRest.compare(35U, 11U, "/deactivate") == 0;
        const bool searchMutationActionItem =
            searchMutationRest.size() >= 35U &&
            searchMutationRest.compare(0U, 3U, "st_") == 0 &&
            std::all_of(searchMutationRest.begin() + 3,
                searchMutationRest.begin() + 35, [](unsigned char c) {
                    return (c >= '0' && c <= '9') ||
                        (c >= 'a' && c <= 'f');
                });
        const bool searchMutationEndpoint =
            searchMutationActionItem &&
            searchMutationRest.size() == 45U &&
            searchMutationRest.compare(35U, 10U, "/mutations") == 0;
        const bool searchVersionEndpoint =
            searchMutationActionItem &&
            searchMutationRest.size() == 43U &&
            searchMutationRest.compare(35U, 8U, "/version") == 0;
        const bool isPublicSearchTimerMutation =
            ((request.method == "PATCH" || request.method == "DELETE") &&
                searchMutationItem) ||
            (isPost && searchMutationActionItem &&
                (searchMutationActivate || searchMutationDeactivate ||
                 searchMutationEndpoint));
        const std::string searchMutationAction =
            searchMutationEndpoint
                ? jsonStringValue(request.body, "action") : std::string();
        const std::string searchMutationPermission =
            request.method == "DELETE" ||
            searchMutationAction == "delete" ? "searchtimers.delete" :
            searchMutationActivate ||
            searchMutationAction == "activate" ? "searchtimers.execute" :
            "searchtimers.modify";
        // Detail GET uses the collection's independent SearchTimer view
        // permission, never EPG grants; Browser administrators use their own session.
        const bool isPublicSearchTimerDetailResource =
            path.size() > publicSearchTimerPreviewPrefix.size() &&
            path.compare(0U, publicSearchTimerPreviewPrefix.size(),
                publicSearchTimerPreviewPrefix) == 0 &&
            path.find('/', publicSearchTimerPreviewPrefix.size()) ==
                std::string::npos &&
            !isPublicSearchTimerDraftPreview;
        const bool isPublicSearchTimerRead =
            request.method == "GET" &&
            (path == publicSearchTimerCollection ||
                isPublicSearchTimerDetailResource ||
                isPublicSearchTimerPreviewResource ||
                isPublicSearchTimerDraftPreview ||
                searchVersionEndpoint);
        const std::string publicSearchTimerBackendId =
            queryStringValue(request.path, "backend");
        // Browser sessions and paired Devices share the existing scoped
        // SearchTimer permissions. The authorization service below checks
        // the exact action; a session is not an implicit grant.
        const bool searchTimerDeviceClient =
            gate.deviceAuthenticated &&
            gate.context.actor.type == ActorType::Service &&
            gate.context.device.has_value() &&
            gate.context.credential.has_value() &&
            !gate.context.session.has_value();
        const bool searchTimerBrowserClient =
            gate.browserAuthenticated &&
            gate.context.actor.type == ActorType::User &&
            gate.context.session.has_value();
        const std::string publicTimerAssignmentCollection =
            "/api/v1/timer-assignments";
        const std::string publicTimerAssignmentPrefix =
            "/api/v1/timer-assignments/";
        const bool isPublicTimerAssignmentCollection =
            path == publicTimerAssignmentCollection;
        const bool isPublicTimerAssignmentResource =
            path.compare(
                0,
                publicTimerAssignmentPrefix.size(),
                publicTimerAssignmentPrefix) == 0 &&
            path.size() > publicTimerAssignmentPrefix.size() &&
            path.find(
                '/',
                publicTimerAssignmentPrefix.size()) ==
                std::string::npos;
        std::string publicTimerAssignmentBackendId;
        if (isPublicTimerAssignmentResource ||
            isPublicTimerAssignmentCollection)
        {
            const std::string candidate =
                queryStringValue(request.path, "backend");
            const bool validBackend =
                !candidate.empty() &&
                candidate.size() <= 128U &&
                std::all_of(
                    candidate.begin(),
                    candidate.end(),
                    [](unsigned char character) {
                        return std::isalnum(character) ||
                            character == '.' ||
                            character == '_' ||
                            character == '-';
                    });
            if (validBackend)
                publicTimerAssignmentBackendId = candidate;
        }
        const bool isPublicTimerAssignmentRead =
            request.method == "GET" &&
            (isPublicTimerAssignmentResource ||
             isPublicTimerAssignmentCollection);
        const bool isPublicTimerAssignmentCreate =
            isPost &&
            isPublicTimerAssignmentResource;
        const bool isPublicV1ReadOnlyMethodMismatch =
            isPost &&
            (path == "/api/v1" ||
             path == "/api/v1/capabilities" ||
             isPublicBackendCollection || isPublicBackendSnapshot ||
             isBrowserBackendSelector || isBrowserEventStream || isBrowserEpgCacheRead ||
             path == "/api/v1/devices" ||
             isPublicMediaImportCapabilityResource ||
             isPublicMediaImportSourcesResource ||
             isPublicMediaImportPreviewResource ||
             isPublicChannelCollection ||
             isPublicEpgNowNext ||
             isPublicRecordingDetail ||
             isPublicRecordingArtwork ||
             isPublicMetadataArtwork ||
             path == "/api/v1/search" ||
             path == "/api/v1/native-timers" ||
             path == "/api/v1/native-timers/conflicts/live" ||
             path == "/api/v1/native-timers/live/list" ||
             isPublicNativeTimerItem ||
             path == "/api/v1/events" ||
             isPublicTimerAssignmentCollection ||
             (path == publicSearchTimerCollection &&
              !isPublicSearchTimerCreate) ||
             isPublicSearchTimerPreviewResource ||
             isPublicSearchTimerDetailResource ||
             isPublicSearchTimerDraftPreview ||
             searchVersionEndpoint ||
             isPublicOperationResource ||
             isPublicOperationEventResource ||
             isPublicAccountCredentialResource ||
             isPublicAccountSessionResource);
        const bool isSafePost = isPost &&
            (path == "/api/recordings/actions/validate" ||
             path == "/api/vdr/recordings/actions/validate" ||
             path == "/api/recordings/actions/preview" ||
             path == "/api/vdr/recordings/actions/preview" ||
             path == "/api/searchtimers/validate" ||
             path == "/api/vdr/searchtimers/validate" ||
             path == "/api/searchtimers/plan" ||
             path == "/api/vdr/searchtimers/plan");
        const bool isProtectedMutation =
            isPublicNativeTimerModify || isPublicNativeTimerDelete ||
            isAddonActivationMutation || isAddonSourceMutation ||
            isAddonEncodingMutation ||
            isRemoteAction || isMusicMutation || isTimerCreateAction ||
            isPublicDevicePairingDecision ||
            isPublicAccountCreate ||
            isPublicAccountMutation ||
            isPublicAccountGrantMutation ||
            isPublicDeviceGrantMutation ||
            isPublicDevicePlaybackAccountMutation ||
            isPublicDeviceLifecycleMutation ||
            isPublicDeviceCredentialRotation ||
            isPublicAccountCredentialMutation ||
            isPublicAccountSessionMutation ||
            isPublicTimerAssignmentCreate ||
            isPublicEpgTimerIntentCreate ||
            isPublicSearchTimerCreate ||
            isPublicSearchTimerMutation ||
            isPublicMediaImportCreate ||
            isPublicMetadataResolve ||
            isPublicMediaCheckCreate ||
            isPublicMediaShrinkPlanCreate ||
            isPublicMediaShrinkStageCreate ||
            isPublicMediaShrinkPublishCreate ||
            isPublicDeviceRecordingSessionCreate ||
            isPublicDeviceRecordingProgressUpdate ||
            isPublicDeviceLiveSessionCreate ||
            isPublicDeviceLiveSessionStop ||
            isPublicDeviceRecordingSessionStop ||
            isPublicDeviceRecordingSubtitleSelection || isTimerUpdateAction ||
            isTimerDeleteAction || isChannelMoveAction || isRecordingExecutionAction ||
            isRecordingMarksModifyAction || isRecordingCutAction ||
            isSearchTimerCreateAction || isSearchTimerUpdateAction || isSearchTimerDeleteAction ||
            isSearchTimerExecuteAction || isSearchTimerRealTestAction ||
            isSearchTimerPreviewCacheRefreshAction || isEpgCacheRefreshAction ||
            isNativeFuzzyRefreshAction || isNativeFuzzyStaleProbeDeleteAction ||
            isSeriesArtworkSettingsAction || isMediaTranscodeSettingsAction ||
            isManualRecordingMetadataAction ||
            isRecordingSeriesHierarchyAction ||
            isHbbtvSessionMutation ||
            isLegacyOsdControllerMutation ||
            isLegacyOsdInput;
        const bool isExplicitlyAuthorizedPost =
            (isProtectedMutation || isRecordingPlaybackSessionCreate) ||
            isLegacyOsdSessionCreate ||
            isLegacyOsdViewerAttach ||
            isLegacyOsdViewerDetach;

        if (isAddonActivationRead || isAddonSourceRead || isAddonEncodingRead)
        {
            if (!gate.browserAuthenticated ||
                gate.context.actor.type != ActorType::User ||
                !gate.context.session.has_value())
            {
                if (!gate.context.authenticated()) return rejectAuthentication(gate);
                AuthorizationDecision denial;
                denial.permission = "role.admin";
                denial.backendId = "*";
                denial.action = isAddonEncodingRead ? "addons.encoding.read" :
                    (isAddonSourceRead ? "addons.sources.read" : "addons.intent.read");
                denial.reasonCode = "browser_session_required";
                return rejectWithAudit(gate, denial, 403,
                    "An administrator Browser Session is required", "");
            }
            const AuthorizationDecision decision =
                authorizationService_.authorize(
                    gate.context, {"role.admin", "*",
                        isAddonEncodingRead ? "addons.encoding.read" :
                            (isAddonSourceRead ? "addons.sources.read"
                                               : "addons.intent.read")});
            if (!decision.allowed)
                return rejectWithAudit(gate, decision, 403,
                    "Administrator permission is required", "");
            if (!appendDecisionEvent(gate.context, decision, ""))
            {
                gate.rejection = errorResponse(503, "accountability_unavailable",
                    "Security accountability persistence is unavailable",
                    gate.context);
                return gate;
            }
            gate.authorizationDecision = decision;
            gate.allowed = true;
            return gate;
        }
        if (isHbbtvDiscoveryRead || isHbbtvPresentationRead ||
            isHbbtvMediaRead)
        {
            if (!gate.context.authenticated()) return rejectAuthentication(gate);

            AuthorizationRequest hbbtvRequest;
            hbbtvRequest.permission =
                (isHbbtvPresentationRead || isHbbtvMediaRead)
                    ? "broadcast.session.manage_own"
                    : "broadcast.hbbtv.view";
            hbbtvRequest.backendId = hbbtvBackendId;
            hbbtvRequest.action = isHbbtvPresentationRead
                ? "broadcast.hbbtv.presentation"
                : (isHbbtvMediaRead
                    ? "broadcast.hbbtv.media"
                    : "broadcast.hbbtv.view");
            const AuthorizationDecision decision =
                authorizationService_.authorize(gate.context, hbbtvRequest);

            if (!appendDecisionEvent(gate.context, decision, ""))
            {
                gate.rejection = errorResponse(
                    503,
                    "accountability_unavailable",
                    "Security accountability persistence is unavailable",
                    gate.context);
                return gate;
            }

            if (!decision.allowed)
            {
                const int statusCode =
                    decision.reasonCode == "invalid_backend_scope"
                        ? 400
                        : (authenticationFailure(decision) ? 401 : 403);
                gate.rejection = errorResponse(
                    statusCode,
                    decision.reasonCode,
                    messageForReason(decision.reasonCode),
                    gate.context,
                    authenticationFailure(decision));
                return gate;
            }

            gate.authorizationDecision = decision;
            gate.allowed = true;
            return gate;
        }

        if (isTeletextRead)
        {
            if (!gate.context.authenticated()) return rejectAuthentication(gate);

            AuthorizationRequest teletextRequest;
            teletextRequest.permission = "broadcast.teletext.view";
            teletextRequest.backendId = teletextBackendId;
            teletextRequest.action = "broadcast.teletext.view";
            const AuthorizationDecision decision =
                authorizationService_.authorize(gate.context, teletextRequest);

            if (!appendDecisionEvent(gate.context, decision, ""))
            {
                gate.rejection = errorResponse(
                    503,
                    "accountability_unavailable",
                    "Security accountability persistence is unavailable",
                    gate.context);
                return gate;
            }

            if (!decision.allowed)
            {
                const int statusCode =
                    decision.reasonCode == "invalid_backend_scope"
                        ? 400
                        : (authenticationFailure(decision) ? 401 : 403);
                gate.rejection = errorResponse(
                    statusCode,
                    decision.reasonCode,
                    messageForReason(decision.reasonCode),
                    gate.context,
                    authenticationFailure(decision));
                return gate;
            }

            gate.authorizationDecision = decision;
            gate.allowed = true;
            return gate;
        }

        if (isMediaTranscodeSettingsGet)
        {
            if (!gate.context.authenticated()) return rejectAuthentication(gate);

            AuthorizationRequest settingsRequest;
            settingsRequest.permission = "backend.settings.media-transcode.read";
            settingsRequest.backendId = isMediaCalibrationRoute && !mediaTranscodeSettingsBackendId.empty()
                ? "*" : mediaTranscodeSettingsBackendId;
            settingsRequest.action = "backend.settings.media-transcode.read";
            const AuthorizationDecision decision =
                authorizationService_.authorize(gate.context, settingsRequest);

            if (!appendDecisionEvent(gate.context, decision, ""))
            {
                gate.rejection = errorResponse(
                    503,
                    "accountability_unavailable",
                    "Security accountability persistence is unavailable",
                    gate.context);
                return gate;
            }

            if (!decision.allowed)
            {
                const int statusCode =
                    decision.reasonCode == "invalid_backend_scope"
                        ? 400
                        : (authenticationFailure(decision) ? 401 : 403);
                gate.rejection = errorResponse(
                    statusCode,
                    decision.reasonCode,
                    messageForReason(decision.reasonCode),
                    gate.context,
                    authenticationFailure(decision));
                return gate;
            }

            gate.authorizationDecision = decision;
            gate.allowed = true;
            return gate;
        }

        if (isPublicAccountCredentialRead ||
            isPublicAccountSessionRead)
        {
            if (!gate.context.authenticated())
                return rejectAuthentication(gate);

            AuthorizationRequest metadataReadRequest;
            metadataReadRequest.permission =
                isPublicAccountCredentialRead
                    ? "accounts.credentials.view"
                    : "accounts.sessions.view";
            metadataReadRequest.backendId = "*";
            metadataReadRequest.action =
                metadataReadRequest.permission;
            const AuthorizationDecision decision =
                authorizationService_.authorize(
                    gate.context,
                    metadataReadRequest);

            if (!appendDecisionEvent(
                    gate.context,
                    decision,
                    ""))
            {
                gate.rejection = errorResponse(
                    503,
                    "accountability_unavailable",
                    "Security accountability persistence is unavailable",
                    gate.context);
                return gate;
            }

            if (!decision.allowed)
            {
                const int statusCode =
                    authenticationFailure(decision)
                        ? 401
                        : 403;
                gate.rejection = errorResponse(
                    statusCode,
                    decision.reasonCode,
                    messageForReason(
                        decision.reasonCode),
                    gate.context,
                    authenticationFailure(decision),
                    gate.publicApiV1);
                return gate;
            }

            gate.authorizationDecision = decision;
            gate.allowed = true;
            return gate;
        }

        if (isPublicDeviceLifecycleRead)
        {
            if (!gate.context.authenticated())
                return rejectAuthentication(gate);
            AuthorizationRequest lifecycle;
            lifecycle.permission = "devices.lifecycle.view";
            lifecycle.backendId = "*";
            lifecycle.action = "devices.lifecycle.view";
            const AuthorizationDecision decision =
                authorizationService_.authorize(gate.context, lifecycle);
            if (!appendDecisionEvent(gate.context, decision, ""))
            {
                gate.rejection = errorResponse(
                    503, "accountability_unavailable",
                    "Security accountability persistence is unavailable",
                    gate.context);
                return gate;
            }
            if (!decision.allowed)
            {
                gate.rejection = errorResponse(
                    authenticationFailure(decision) ? 401 : 403,
                    decision.reasonCode, messageForReason(decision.reasonCode),
                    gate.context, authenticationFailure(decision),
                    gate.publicApiV1);
                return gate;
            }
            gate.authorizationDecision = decision;
            gate.allowed = true;
            return gate;
        }

        if (isPublicDevicePlaybackAccountRead &&
            (!gate.browserAuthenticated ||
             gate.context.actor.type != ActorType::User ||
             !gate.context.session.has_value()))
        {
            if (!gate.context.authenticated())
                return rejectAuthentication(gate);
            AuthorizationDecision denial;
            denial.permission = "devices.grants.view";
            denial.backendId = "*";
            denial.action = "devices.playback_account.view";
            denial.reasonCode = "browser_session_required";
            return rejectWithAudit(gate, denial, 403,
                "Administrator Browser Session required", "");
        }
        if (isPublicDeviceGrantRead || isPublicDeviceCollectionRead ||
            isPublicDevicePlaybackAccountRead)
        {
            if (!gate.context.authenticated())
                return rejectAuthentication(gate);
            AuthorizationRequest readRequest;
            readRequest.permission = "devices.grants.view";
            readRequest.backendId = "*";
            readRequest.action = "devices.grants.view";
            const AuthorizationDecision decision =
                authorizationService_.authorize(gate.context, readRequest);
            if (!appendDecisionEvent(gate.context, decision, ""))
            {
                gate.rejection = errorResponse(
                    503, "accountability_unavailable",
                    "Security accountability persistence is unavailable",
                    gate.context);
                return gate;
            }
            if (!decision.allowed)
            {
                gate.rejection = errorResponse(
                    authenticationFailure(decision) ? 401 : 403,
                    decision.reasonCode,
                    messageForReason(decision.reasonCode),
                    gate.context,
                    authenticationFailure(decision), gate.publicApiV1);
                return gate;
            }
            gate.authorizationDecision = decision;
            gate.allowed = true;
            return gate;
        }

        if (isPublicAccountGrantRead)
        {
            if (!gate.context.authenticated())
                return rejectAuthentication(gate);

            AuthorizationRequest grantReadRequest;
            grantReadRequest.permission =
                "accounts.grants.view";
            grantReadRequest.backendId = "*";
            grantReadRequest.action =
                "accounts.grants.view";
            const AuthorizationDecision decision =
                authorizationService_.authorize(
                    gate.context,
                    grantReadRequest);

            if (!appendDecisionEvent(
                    gate.context,
                    decision,
                    ""))
            {
                gate.rejection = errorResponse(
                    503,
                    "accountability_unavailable",
                    "Security accountability persistence is unavailable",
                    gate.context);
                return gate;
            }

            if (!decision.allowed)
            {
                const int statusCode =
                    authenticationFailure(decision)
                        ? 401
                        : 403;
                gate.rejection = errorResponse(
                    statusCode,
                    decision.reasonCode,
                    messageForReason(
                        decision.reasonCode),
                    gate.context,
                    authenticationFailure(decision),
                    gate.publicApiV1);
                return gate;
            }

            gate.authorizationDecision = decision;
            gate.allowed = true;
            return gate;
        }

        if (isPublicDevicePairingAdminRead)
        {
            if (!gate.context.authenticated())
                return rejectAuthentication(gate);

            AuthorizationRequest pairingReadRequest;
            pairingReadRequest.permission = "device.pairing.view";
            pairingReadRequest.backendId = "*";
            pairingReadRequest.action =
                "device_pairing.view";
            const AuthorizationDecision decision =
                authorizationService_.authorize(
                    gate.context,
                    pairingReadRequest);

            if (!appendDecisionEvent(
                    gate.context,
                    decision,
                    ""))
            {
                gate.rejection = errorResponse(
                    503,
                    "accountability_unavailable",
                    "Security accountability persistence is unavailable",
                    gate.context);
                return gate;
            }

            if (!decision.allowed)
            {
                const int statusCode =
                    authenticationFailure(decision)
                        ? 401
                        : 403;
                gate.rejection = errorResponse(
                    statusCode,
                    decision.reasonCode,
                    messageForReason(
                        decision.reasonCode),
                    gate.context,
                    authenticationFailure(decision),
                    gate.publicApiV1);
                return gate;
            }

            gate.authorizationDecision = decision;
            gate.allowed = true;
            return gate;
        }

        if (isPublicAccountRead)
        {
            if (!gate.context.authenticated())
                return rejectAuthentication(gate);

            AuthorizationRequest accountReadRequest;
            accountReadRequest.permission = "accounts.view";
            accountReadRequest.backendId = "*";
            accountReadRequest.action = "accounts.view";
            const AuthorizationDecision decision =
                authorizationService_.authorize(
                    gate.context,
                    accountReadRequest);

            if (!appendDecisionEvent(gate.context, decision, ""))
            {
                gate.rejection = errorResponse(
                    503,
                    "accountability_unavailable",
                    "Security accountability persistence is unavailable",
                    gate.context);
                return gate;
            }

            if (!decision.allowed)
            {
                const int statusCode =
                    authenticationFailure(decision) ? 401 : 403;
                gate.rejection = errorResponse(
                    statusCode,
                    decision.reasonCode,
                    messageForReason(decision.reasonCode),
                    gate.context,
                    authenticationFailure(decision),
                    gate.publicApiV1);
                return gate;
            }

            gate.authorizationDecision = decision;
            gate.allowed = true;
            return gate;
        }

        if (isPublicBackendRead)
        {
            if (!gate.context.authenticated())
                return rejectAuthentication(gate);

            if (gate.context.permissionGrantResolution ==
                PermissionGrantResolutionState::Unavailable)
            {
                AuthorizationDecision decision;
                decision.reasonCode = "permission_grants_unavailable";
                decision.permission = "security.permissions.resolve";
                decision.backendId = "*";
                decision.action = "backends.discover";
                return rejectWithAudit(
                    gate,
                    decision,
                    503,
                    "Backend discovery permission scopes are unavailable",
                    "");
            }

            std::vector<std::string> discoveryScopes;
            for (const PermissionGrant& grant : gate.context.grants)
            {
                if (grant.permission == "role.read-only" ||
                    grant.backendId.empty())
                {
                    continue;
                }
                discoveryScopes.push_back(grant.backendId);
            }

            std::sort(
                discoveryScopes.begin(),
                discoveryScopes.end());
            discoveryScopes.erase(
                std::unique(
                    discoveryScopes.begin(),
                    discoveryScopes.end()),
                discoveryScopes.end());

            if (isPublicBackendSnapshot)
            {
                const bool valid = publicSnapshotBackend.size() <= 128U &&
                    publicSnapshotBackend != "." && publicSnapshotBackend != ".." &&
                    publicSnapshotBackend.find_first_not_of(
                        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-") == std::string::npos;
                const bool visible = std::find(discoveryScopes.begin(), discoveryScopes.end(),
                    publicSnapshotBackend) != discoveryScopes.end() ||
                    std::find(discoveryScopes.begin(), discoveryScopes.end(), "*") != discoveryScopes.end();
                if (!valid || !visible)
                {
                    AuthorizationDecision denial;
                    denial.reasonCode = valid ? "backend_scope_denied" : "invalid_backend_scope";
                    denial.backendId = publicSnapshotBackend;
                    denial.action = "backends.discover";
                    return rejectWithAudit(gate, denial, valid ? 403 : 400,
                        "Backend snapshot scope is not available.", "");
                }
                gate.authorizationDecision.backendId = publicSnapshotBackend;
                gate.authorizedBackendIds = {publicSnapshotBackend};
                gate.allowed = true;
                return gate;
            }
            gate.authorizedBackendIds =
                std::move(discoveryScopes);
            gate.allowed = true;
            return gate;
        }

        // M2 reports and HEVC Operation readbacks require the same backend
        // playback grant as their read-only review/check resources. The
        // read facade additionally scopes each Operation to its owning actor,
        // so knowing an op_ ID does not reveal another actor's work.
        if (request.method == "GET" &&
            (isPublicMediaCheckStatusResource ||
             isPublicMediaShrinkReviewResource ||
             isPublicMediaShrinkOperationResource ||
             isPublicMediaShrinkRecordingResource))
        {
            if (!gate.context.authenticated())
                return rejectAuthentication(gate);

            AuthorizationRequest checkRead;
            checkRead.permission = "media.recording.play";
            checkRead.backendId = (isPublicMediaShrinkReviewResource ||
                                   isPublicMediaShrinkOperationResource ||
                                   isPublicMediaShrinkRecordingResource)
                ? publicMediaShrinkBackendId : publicMediaCheckBackendId;
            checkRead.action = (isPublicMediaShrinkOperationResource ||
                                isPublicMediaShrinkRecordingResource)
                ? "media.recording.shrink.operation.read"
                : (isPublicMediaShrinkReviewResource
                    ? "media.recording.shrink.review.read"
                    : "media.recording.check.read");
            const AuthorizationDecision decision =
                authorizationService_.authorize(gate.context, checkRead);
            if (!appendDecisionEvent(gate.context, decision, ""))
            {
                gate.rejection = errorResponse(
                    503, "accountability_unavailable",
                    "Security accountability persistence is unavailable",
                    gate.context);
                return gate;
            }
            if (!decision.allowed)
            {
                const int statusCode =
                    decision.reasonCode == "invalid_backend_scope"
                        ? 400
                        : (authenticationFailure(decision) ? 401 : 403);
                gate.rejection = errorResponse(
                    statusCode, decision.reasonCode,
                    messageForReason(decision.reasonCode),
                    gate.context, authenticationFailure(decision),
                    gate.publicApiV1);
                return gate;
            }

            gate.authorizationDecision = decision;
            gate.authorizedBackendIds = {checkRead.backendId};
            gate.allowed = true;
            return gate;
        }

        if (isPublicMetadataArtwork)
        {
            if (!gate.context.authenticated())
                return rejectAuthentication(gate);

            AuthorizationRequest artworkRequest;
            artworkRequest.permission = "recordings.view";
            artworkRequest.action = "metadata.recording.artwork";
            artworkRequest.backendId = publicMetadataArtworkBackendId;

            const AuthorizationDecision decision =
                authorizationService_.authorize(
                    gate.context, artworkRequest);

            if (!appendDecisionEvent(gate.context, decision, ""))
            {
                gate.rejection = errorResponse(
                    503,
                    "accountability_unavailable",
                    "Security accountability persistence is unavailable",
                    gate.context,
                    false,
                    gate.publicApiV1);
                return gate;
            }

            if (!decision.allowed)
            {
                gate.rejection = errorResponse(
                    authenticationFailure(decision) ? 401 : 403,
                    decision.reasonCode,
                    messageForReason(decision.reasonCode),
                    gate.context,
                    authenticationFailure(decision),
                    gate.publicApiV1);
                return gate;
            }

            gate.authorizationDecision = decision;
            gate.authorizedBackendIds = {
                publicMetadataArtworkBackendId
            };
            gate.allowed = true;
            return gate;
        }

        if (isPublicRecordingRead || isImageGalleryRead || isMusicRead || isWeatherRead)
        {
            if (!gate.context.authenticated())
                return rejectAuthentication(gate);

            const auto scopes = isPublicManualMetadataRead
                ? std::vector<std::string>{manualMetadataBackendId}
                : queryStringValues(request.path, "backendId");
            const bool validScope = scopes.size() == 1U &&
                !scopes.front().empty() &&
                scopes.front().size() <= 128U &&
                std::all_of(scopes.front().begin(), scopes.front().end(),
                    [](unsigned char ch) {
                        return std::isalnum(ch) || ch == '.' ||
                            ch == '-' || ch == '_';
                    });
            if (!validScope)
            {
                AuthorizationDecision invalid;
                invalid.reasonCode = "invalid_backend_scope";
                invalid.permission = "recordings.view";
                invalid.backendId = "*";
                invalid.action = "recordings.view";
                return rejectWithAudit(
                    gate, invalid, 400,
                    "A single valid backendId is required.", "");
            }

            // The combined projection reads both already-authorized domains.
            // Reuse their existing grants and audit path; the split endpoints
            // and private browser authorization are unchanged.
            const std::vector<std::string> permissions = path == "/api/v1/search"
                ? std::vector<std::string>{"recordings.view", "epg.view"}
                : std::vector<std::string>{isPublicManualMetadataRead && manualMetadataOperation == "manual"
                    ? "metadata.recording.assign" : "recordings.view"};
            for (const auto& permission : permissions)
            {
                AuthorizationRequest recordingReadRequest;
                recordingReadRequest.permission = permission;
                recordingReadRequest.backendId = scopes.front();
                recordingReadRequest.action = permission;
                const AuthorizationDecision decision =
                    authorizationService_.authorize(
                        gate.context, recordingReadRequest);
                if (!appendDecisionEvent(gate.context, decision, ""))
                {
                    gate.rejection = errorResponse(
                        503, "accountability_unavailable",
                        "Security accountability persistence is unavailable",
                        gate.context);
                    return gate;
                }
                if (!decision.allowed)
                {
                    const int statusCode =
                        decision.reasonCode == "invalid_backend_scope"
                            ? 400
                            : (authenticationFailure(decision) ? 401 : 403);
                    gate.rejection = errorResponse(
                        statusCode, decision.reasonCode,
                        messageForReason(decision.reasonCode),
                        gate.context, authenticationFailure(decision),
                        gate.publicApiV1);
                    return gate;
                }

                gate.authorizationDecision = decision;
            }
            gate.authorizedBackendIds = scopes;
            gate.allowed = true;
            return gate;
        }

        if (isPublicEpgNowNextRead)
        {
            if (!gate.context.authenticated())
                return rejectAuthentication(gate);

            const auto scopes = queryStringValues(
                request.path, "backendId");
            const bool validScope = scopes.size() == 1U &&
                !scopes.front().empty() &&
                scopes.front().size() <= 128U &&
                std::all_of(scopes.front().begin(), scopes.front().end(),
                    [](unsigned char ch) {
                        return std::isalnum(ch) || ch == '.' ||
                            ch == '-' || ch == '_';
                    });
            if (!validScope)
            {
                AuthorizationDecision invalid;
                invalid.reasonCode = "invalid_backend_scope";
                invalid.permission = "epg.view";
                invalid.backendId = "*";
                invalid.action = "epg.view";
                return rejectWithAudit(
                    gate, invalid, 400,
                    "A single valid backendId is required.", "");
            }

            // EPG-only access is permitted, and a backend-scoped Live-TV
            // playback grant includes the guide for that same backend.
            // channels.view alone does not imply Live-TV or EPG rights.
            AuthorizationRequest epgRequest;
            epgRequest.permission = "epg.view";
            epgRequest.backendId = scopes.front();
            epgRequest.action = "epg.view";
            AuthorizationDecision decision =
                authorizationService_.authorize(gate.context, epgRequest);
            if (!appendDecisionEvent(gate.context, decision, ""))
            {
                gate.rejection = errorResponse(
                    503, "accountability_unavailable",
                    "Security accountability persistence is unavailable",
                    gate.context);
                return gate;
            }

            if (!decision.allowed &&
                (path == "/api/v1/epg/now-next" ||
                 path == "/api/v1/epg/window"))
            {
                AuthorizationRequest liveRequest;
                liveRequest.permission = "media.live.play";
                liveRequest.backendId = scopes.front();
                liveRequest.action = "epg.view.via_live";
                const AuthorizationDecision liveDecision =
                    authorizationService_.authorize(
                        gate.context, liveRequest);
                if (!appendDecisionEvent(gate.context, liveDecision, ""))
                {
                    gate.rejection = errorResponse(
                        503, "accountability_unavailable",
                        "Security accountability persistence is unavailable",
                        gate.context);
                    return gate;
                }
                if (liveDecision.allowed)
                    decision = liveDecision;
            }
            if (!decision.allowed)
            {
                const int statusCode =
                    decision.reasonCode == "invalid_backend_scope"
                        ? 400
                        : (authenticationFailure(decision) ? 401 : 403);
                gate.rejection = errorResponse(
                    statusCode, decision.reasonCode,
                    messageForReason(decision.reasonCode),
                    gate.context, authenticationFailure(decision),
                    gate.publicApiV1);
                return gate;
            }

            gate.authorizationDecision = decision;
            gate.authorizedBackendIds = scopes;
            gate.allowed = true;
            return gate;
        }

        if (isPublicChannelRead)
        {
            if (!gate.context.authenticated())
                return rejectAuthentication(gate);

            if (!publicChannelBackendScopeValid)
            {
                AuthorizationDecision decision;
                decision.reasonCode = "invalid_backend_scope";
                decision.permission = "channels.view";
                decision.backendId = "*";
                decision.action = "channels.view";
                return rejectWithAudit(
                    gate,
                    decision,
                    400,
                    "The public Channel collection requires one or more valid backendId scopes",
                    "");
            }

            AuthorizationDecision lastDecision;
            for (const std::string& backendId : publicChannelBackendIds)
            {
                AuthorizationRequest channelReadRequest;
                channelReadRequest.permission = "channels.view";
                channelReadRequest.backendId = backendId;
                channelReadRequest.action = "channels.view";
                AuthorizationDecision decision =
                    authorizationService_.authorize(
                        gate.context,
                        channelReadRequest);

                if (!appendDecisionEvent(gate.context, decision, ""))
                {
                    gate.rejection = errorResponse(
                        503,
                        "accountability_unavailable",
                        "Security accountability persistence is unavailable",
                        gate.context);
                    return gate;
                }

                // A backend-scoped Live-TV playback grant necessarily
                // permits discovery of channels on that same backend.
                // Independent channels.view-only access stays possible;
                // neither grant is written or inherited persistently.
                if (!decision.allowed)
                {
                    AuthorizationRequest liveReadRequest;
                    liveReadRequest.permission = "media.live.play";
                    liveReadRequest.backendId = backendId;
                    liveReadRequest.action = "channels.view.via_live";
                    const AuthorizationDecision liveDecision =
                        authorizationService_.authorize(
                            gate.context, liveReadRequest);
                    if (!appendDecisionEvent(
                            gate.context, liveDecision, ""))
                    {
                        gate.rejection = errorResponse(
                            503, "accountability_unavailable",
                            "Security accountability persistence is unavailable",
                            gate.context);
                        return gate;
                    }
                    if (liveDecision.allowed)
                        decision = liveDecision;
                }

                if (!decision.allowed)
                {
                    const int statusCode =
                        decision.reasonCode == "invalid_backend_scope"
                            ? 400
                            : (authenticationFailure(decision) ? 401 : 403);
                    gate.rejection = errorResponse(
                        statusCode,
                        decision.reasonCode,
                        messageForReason(decision.reasonCode),
                        gate.context,
                        authenticationFailure(decision),
                        gate.publicApiV1);
                    return gate;
                }

                lastDecision = decision;
            }

            gate.authorizationDecision = lastDecision;
            gate.authorizedBackendIds =
                std::move(publicChannelBackendIds);
            gate.allowed = true;
            return gate;
        }

        if (isPublicSearchTimerRead)
        {
            if (!gate.context.authenticated())
                return rejectAuthentication(gate);
            if (!searchTimerDeviceClient && !searchTimerBrowserClient)
            {
                AuthorizationDecision denial;
                denial.permission = "searchtimers.view";
                denial.backendId = publicSearchTimerBackendId;
                denial.action = "searchtimers.view";
                denial.reasonCode = "device_credential_required";
                return rejectWithAudit(gate, denial, 403,
                    "Verified Device credential or authorized Browser Session required", "");
            }
            const bool validScope =
                !publicSearchTimerBackendId.empty() &&
                publicSearchTimerBackendId.size() <= 128U &&
                std::all_of(publicSearchTimerBackendId.begin(),
                    publicSearchTimerBackendId.end(),
                    [](unsigned char c) {
                        return std::isalnum(c) ||
                            c == '.' || c == '_' || c == '-';
                    });
            if (!validScope)
            {
                AuthorizationDecision denial;
                denial.permission = "searchtimers.view";
                denial.backendId = publicSearchTimerBackendId;
                denial.action = "searchtimers.view";
                denial.reasonCode = "invalid_backend_scope";
                return rejectWithAudit(gate, denial, 400,
                    "Invalid backend scope", "");
            }
            AuthorizationRequest read;
            read.permission = "searchtimers.view";
            read.backendId = publicSearchTimerBackendId;
            read.action = "searchtimers.view";
            const AuthorizationDecision decision =
                authorizationService_.authorize(gate.context, read);
            if (!appendDecisionEvent(gate.context, decision, ""))
            {
                gate.rejection = errorResponse(
                    503, "accountability_unavailable",
                    "Security accountability persistence is unavailable",
                    gate.context);
                return gate;
            }
            if (!decision.allowed)
            {
                gate.rejection = errorResponse(
                    authenticationFailure(decision) ? 401 : 403,
                    decision.reasonCode,
                    messageForReason(decision.reasonCode),
                    gate.context,
                    authenticationFailure(decision),
                    gate.publicApiV1);
                return gate;
            }
            if (isPublicSearchTimerPreviewRead)
            {
                // SearchTimer viewing is independent. Its EPG preview
                // additionally needs either an explicit EPG grant or the
                // already-authorized Live-TV grant on this same backend.
                AuthorizationRequest epgRead;
                epgRead.permission = "epg.view";
                epgRead.backendId = publicSearchTimerBackendId;
                epgRead.action = "searchtimers.preview";
                AuthorizationDecision epgDecision =
                    authorizationService_.authorize(gate.context, epgRead);
                if (!appendDecisionEvent(gate.context, epgDecision, ""))
                {
                    gate.rejection = errorResponse(
                        503, "accountability_unavailable",
                        "Security accountability persistence is unavailable",
                        gate.context);
                    return gate;
                }
                if (!epgDecision.allowed)
                {
                    AuthorizationRequest liveRead;
                    liveRead.permission = "media.live.play";
                    liveRead.backendId = publicSearchTimerBackendId;
                    liveRead.action = "searchtimers.preview.via_live";
                    const AuthorizationDecision liveDecision =
                        authorizationService_.authorize(gate.context, liveRead);
                    if (!appendDecisionEvent(gate.context, liveDecision, ""))
                    {
                        gate.rejection = errorResponse(
                            503, "accountability_unavailable",
                            "Security accountability persistence is unavailable",
                            gate.context);
                        return gate;
                    }
                    if (liveDecision.allowed)
                        epgDecision = liveDecision;
                }
                if (!epgDecision.allowed)
                {
                    gate.rejection = errorResponse(
                        authenticationFailure(epgDecision) ? 401 : 403,
                        epgDecision.reasonCode,
                        messageForReason(epgDecision.reasonCode),
                        gate.context,
                        authenticationFailure(epgDecision),
                        gate.publicApiV1);
                    return gate;
                }
            }
            gate.authorizationDecision = decision;
            gate.allowed = true;
            return gate;
        }

        if (isPublicNativeTimerModify)
        {
            if (!gate.context.authenticated())
                return rejectAuthentication(gate);
            const auto scopes = queryStringValues(request.path, "backendId");
            const bool valid = scopes.size() == 1U &&
                !scopes.front().empty() &&
                scopes.front().size() <= 128U &&
                scopes.front() != "." && scopes.front() != ".." &&
                scopes.front() != "*" &&
                std::all_of(scopes.front().begin(), scopes.front().end(),
                    [](unsigned char ch) {
                        return std::isalnum(ch) || ch == '.' ||
                            ch == '_' || ch == '-';
                    });
            if (!valid)
            {
                AuthorizationDecision denial;
                denial.permission = "timers.modify";
                denial.backendId = "*";
                denial.action = "native_timers.modify";
                denial.reasonCode = "invalid_backend_scope";
                return rejectWithAudit(gate, denial, 400,
                    "One exact backendId required", "");
            }
            const bool deviceClient =
                gate.deviceAuthenticated &&
                gate.context.actor.type == ActorType::Service &&
                gate.context.device.has_value() &&
                gate.context.credential.has_value() &&
                !gate.context.session.has_value();
            // Human permission semantics belong to AuthorizationService.
            // Keep the verified Browser Session and CSRF boundary here;
            // do not reject existing wildcard grants before authorization.
            const bool browserAuthorized =
                gate.browserAuthenticated &&
                gate.context.actor.type == ActorType::User &&
                gate.context.session.has_value();
            if (!deviceClient && !browserAuthorized)
            {
                AuthorizationDecision denial;
                denial.permission = "timers.modify";
                denial.backendId = scopes.front();
                denial.action = "native_timers.modify";
                denial.reasonCode = "device_credential_required";
                return rejectWithAudit(gate, denial, 403,
                    "Verified Device credential or authorized Browser Session required", "");
            }
            // This route returns before the shared Browser CSRF gate.
            if (browserAuthorized &&
                (browserSessionAuthenticator_ == nullptr ||
                 !browserSessionAuthenticator_->verifyCsrf(request.headers)))
            {
                AuthorizationDecision denial;
                denial.permission = "timers.modify";
                denial.backendId = scopes.front();
                denial.action = "native_timers.modify";
                denial.reasonCode = "csrf_validation_failed";
                return rejectWithAudit(gate, denial, 403,
                    "A valid CSRF token is required", "");
            }
            const bool exactGrant = std::any_of(
                gate.context.grants.begin(), gate.context.grants.end(),
                [&scopes](const PermissionGrant& grant) {
                    return grant.permission == "timers.modify" &&
                        grant.backendId == scopes.front();
                });
            if (deviceClient && !exactGrant)
            {
                AuthorizationDecision denial;
                denial.permission = "timers.modify";
                denial.backendId = scopes.front();
                denial.action = "native_timers.modify";
                denial.reasonCode = "permission_denied";
                return rejectWithAudit(gate, denial, 403,
                    "Exact backend timers.modify grant required", "");
            }
            AuthorizationRequest auth;
            auth.permission = "timers.modify";
            auth.backendId = scopes.front();
            auth.action = "native_timers.modify";
            const auto decision = authorizationService_.authorize(
                gate.context, auth);
            if (!appendDecisionEvent(gate.context, decision, ""))
            {
                gate.rejection = errorResponse(
                    503, "accountability_unavailable",
                    "Security accountability persistence is unavailable",
                    gate.context);
                return gate;
            }
            if (!decision.allowed)
            {
                gate.rejection = errorResponse(
                    authenticationFailure(decision) ? 401 : 403,
                    decision.reasonCode, messageForReason(decision.reasonCode),
                    gate.context, authenticationFailure(decision),
                    gate.publicApiV1);
                return gate;
            }
            gate.authorizationDecision = decision;
            gate.authorizedBackendIds = scopes;
            gate.protectedMutation = true;
            gate.allowed = true;
            return gate;
        }
        if (isPublicNativeTimerDelete)
        {
            if (!gate.context.authenticated())
                return rejectAuthentication(gate);
            const auto scopes = queryStringValues(request.path, "backendId");
            const bool valid = scopes.size() == 1U &&
                !scopes.front().empty() &&
                scopes.front().size() <= 128U &&
                scopes.front() != "." && scopes.front() != ".." &&
                scopes.front() != "*" &&
                std::all_of(scopes.front().begin(), scopes.front().end(),
                    [](unsigned char ch) {
                        return std::isalnum(ch) || ch == '.' ||
                            ch == '_' || ch == '-';
                    });
            if (!valid)
            {
                AuthorizationDecision denial;
                denial.permission = "timers.delete";
                denial.backendId = "*";
                denial.action = "native_timers.delete";
                denial.reasonCode = "invalid_backend_scope";
                return rejectWithAudit(gate, denial, 400,
                    "One exact backendId required", "");
            }
            const bool deviceClient =
                gate.deviceAuthenticated &&
                gate.context.actor.type == ActorType::Service &&
                gate.context.device.has_value() &&
                gate.context.credential.has_value() &&
                !gate.context.session.has_value();
            // Human permission semantics belong to AuthorizationService.
            // Keep the verified Browser Session and CSRF boundary here;
            // do not reject existing wildcard grants before authorization.
            const bool browserAuthorized =
                gate.browserAuthenticated &&
                gate.context.actor.type == ActorType::User &&
                gate.context.session.has_value();
            if (!deviceClient && !browserAuthorized)
            {
                AuthorizationDecision denial;
                denial.permission = "timers.delete";
                denial.backendId = scopes.front();
                denial.action = "native_timers.delete";
                denial.reasonCode = "device_credential_required";
                return rejectWithAudit(gate, denial, 403,
                    "Verified Device credential or authorized Browser Session required", "");
            }
            // This route returns before the shared Browser CSRF gate.
            if (browserAuthorized &&
                (browserSessionAuthenticator_ == nullptr ||
                 !browserSessionAuthenticator_->verifyCsrf(request.headers)))
            {
                AuthorizationDecision denial;
                denial.permission = "timers.delete";
                denial.backendId = scopes.front();
                denial.action = "native_timers.delete";
                denial.reasonCode = "csrf_validation_failed";
                return rejectWithAudit(gate, denial, 403,
                    "A valid CSRF token is required", "");
            }
            const bool exactGrant = std::any_of(
                gate.context.grants.begin(), gate.context.grants.end(),
                [&scopes](const PermissionGrant& grant) {
                    return grant.permission == "timers.delete" &&
                        grant.backendId == scopes.front();
                });
            if (deviceClient && !exactGrant)
            {
                AuthorizationDecision denial;
                denial.permission = "timers.delete";
                denial.backendId = scopes.front();
                denial.action = "native_timers.delete";
                denial.reasonCode = "permission_denied";
                return rejectWithAudit(gate, denial, 403,
                    "Exact backend timers.delete grant required", "");
            }
            AuthorizationRequest auth;
            auth.permission = "timers.delete";
            auth.backendId = scopes.front();
            auth.action = "native_timers.delete";
            const auto decision = authorizationService_.authorize(
                gate.context, auth);
            if (!appendDecisionEvent(gate.context, decision, ""))
            {
                gate.rejection = errorResponse(
                    503, "accountability_unavailable",
                    "Security accountability persistence is unavailable",
                    gate.context);
                return gate;
            }
            if (!decision.allowed)
            {
                gate.rejection = errorResponse(
                    authenticationFailure(decision) ? 401 : 403,
                    decision.reasonCode, messageForReason(decision.reasonCode),
                    gate.context, authenticationFailure(decision),
                    gate.publicApiV1);
                return gate;
            }
            gate.authorizationDecision = decision;
            gate.authorizedBackendIds = scopes;
            gate.protectedMutation = true;
            gate.allowed = true;
            return gate;
        }
        if (isPublicNativeTimerRead)
        {
            if (!gate.context.authenticated())
                return rejectAuthentication(gate);
            const auto scopes = queryStringValues(request.path, "backendId");
            const bool validScope = scopes.size() == 1U &&
                !scopes.front().empty() &&
                scopes.front().size() <= 128U &&
                std::all_of(scopes.front().begin(),scopes.front().end(),
                    [](unsigned char c) {
                        return std::isalnum(c) || c == '.' ||
                            c == '_' || c == '-';
                    });
            if (!validScope)
            {
                AuthorizationDecision invalid;
                invalid.permission = "timers.view";
                invalid.backendId = "*";
                invalid.reasonCode = "invalid_backend_scope";
                invalid.action = "native_timers.view";
                return rejectWithAudit(gate, invalid, 400,
                    "One backendId is required.", "");
            }
            AuthorizationRequest timerRequest;
            timerRequest.permission = "timers.view";
            timerRequest.backendId = scopes.front();
            timerRequest.action = "native_timers.view";
            const AuthorizationDecision decision =
                authorizationService_.authorize(gate.context,timerRequest);
            if (!appendDecisionEvent(gate.context,decision,""))
            {
                gate.rejection = errorResponse(
                    503, "accountability_unavailable",
                    "Security accountability persistence is unavailable",
                    gate.context);
                return gate;
            }
            if (!decision.allowed)
            {
                const int code =
                    decision.reasonCode == "invalid_backend_scope"
                        ? 400
                        : (authenticationFailure(decision) ? 401 : 403);
                gate.rejection = errorResponse(
                    code,decision.reasonCode,
                    messageForReason(decision.reasonCode),
                    gate.context,authenticationFailure(decision),
                    gate.publicApiV1);
                return gate;
            }
            gate.authorizationDecision = decision;
            gate.authorizedBackendIds = scopes;
            gate.allowed = true;
            return gate;
        }

        if (isPublicDeviceEventRead)
        {
            if (!gate.context.authenticated())
                return rejectAuthentication(gate);
            if (!gate.deviceAuthenticated ||
                gate.context.actor.type != ActorType::Service ||
                !gate.context.device || !gate.context.credential ||
                gate.context.session.has_value())
            {
                AuthorizationDecision denial;
                denial.permission = "timers.view";
                denial.backendId = "*";
                denial.action = "device_events.subscribe";
                denial.reasonCode = "device_credential_required";
                return rejectWithAudit(gate, denial, 403,
                    "A verified Device credential is required.", "");
            }

            const auto scopes = queryStringValues(request.path, "backendId");
            const bool validScope = scopes.size() == 1U &&
                !scopes.front().empty() && scopes.front().size() <= 128U &&
                std::all_of(scopes.front().begin(), scopes.front().end(),
                    [](unsigned char ch) {
                        return std::isalnum(ch) || ch == '.' ||
                            ch == '-' || ch == '_';
                    });
            if (!validScope)
            {
                AuthorizationDecision invalid;
                invalid.reasonCode = "invalid_backend_scope";
                invalid.permission = "timers.view";
                invalid.backendId = "*";
                invalid.action = "device_events.subscribe";
                return rejectWithAudit(gate, invalid, 400,
                    "One valid backendId is required.", "");
            }

            // One requested domain, one exact backend grant, one stream.
            // This prevents subscribing to a domain the TV is not viewing.
            const auto requested = queryStringValues(request.path, "domain");
            if (requested.size() != 1U ||
                (requested.front() != "timers" &&
                 requested.front() != "recordings" && requested.front() != "continueWatching" &&
                 requested.front() != "music"))
            {
                AuthorizationDecision invalid;
                invalid.permission = "timers.view";
                invalid.backendId = scopes.front();
                invalid.action = "device_events.subscribe";
                invalid.reasonCode = "invalid_event_domain";
                return rejectWithAudit(gate, invalid, 400,
                    "One native timers, recordings, continueWatching or music domain is required.", "");
            }
            AuthorizationRequest read;
            read.permission = requested.front() == "timers"
                ? "timers.view" : requested.front() == "continueWatching"
                    ? "media.recording.play" : "recordings.view";
            read.backendId = scopes.front();
            read.action = "device_events.subscribe";
            const AuthorizationDecision decision =
                authorizationService_.authorize(gate.context, read);
            if (!appendDecisionEvent(gate.context, decision, ""))
            {
                gate.rejection = errorResponse(
                    503, "accountability_unavailable",
                    "Security accountability persistence is unavailable",
                    gate.context);
                return gate;
            }
            if (!decision.allowed)
            {
                gate.rejection = errorResponse(
                    authenticationFailure(decision) ? 401 : 403,
                    decision.reasonCode.empty()
                        ? "permission_denied" : decision.reasonCode,
                    "Device has no event read permission on this backend.",
                    gate.context,
                    authenticationFailure(decision), gate.publicApiV1);
                return gate;
            }
            gate.deviceEventDomains.push_back(requested.front());
            gate.authorizationDecision = decision;
            gate.authorizedBackendIds = scopes;
            gate.allowed = true;
            return gate;
        }

        if (isPublicTimerAssignmentRead)
        {
            if (!gate.context.authenticated())
            {
                return rejectAuthentication(gate);
            }

            AuthorizationRequest timerReadRequest;
            timerReadRequest.permission = "timers.view";
            timerReadRequest.backendId =
                publicTimerAssignmentBackendId;
            timerReadRequest.action = "timers.view";
            const AuthorizationDecision decision =
                authorizationService_.authorize(
                    gate.context,
                    timerReadRequest);

            if (!appendDecisionEvent(gate.context, decision, ""))
            {
                gate.rejection = errorResponse(
                    503,
                    "accountability_unavailable",
                    "Security accountability persistence is unavailable",
                    gate.context);
                return gate;
            }

            if (!decision.allowed)
            {
                const int statusCode =
                    decision.reasonCode == "invalid_backend_scope"
                        ? 400
                        : (authenticationFailure(decision) ? 401 : 403);
                gate.rejection = errorResponse(
                    statusCode,
                    decision.reasonCode,
                    messageForReason(decision.reasonCode),
                    gate.context,
                    authenticationFailure(decision));
                return gate;
            }

            gate.authorizationDecision = decision;
            gate.allowed = true;
            return gate;
        }

        if (isPublicDeviceRecordingSessionRead ||
            isPublicDeviceLiveSessionRead)
        {
            // The actual owner and live play grant are rechecked against
            // persistence by PublicDevicePlaybackRegistry before returning
            // any session state. Browser and anonymous GETs cannot inspect it.
            if (!gate.context.authenticated())
                return rejectAuthentication(gate);
            if (!gate.deviceAuthenticated ||
                gate.context.actor.type != ActorType::Service ||
                !gate.context.device || !gate.context.credential ||
                gate.context.session.has_value())
            {
                AuthorizationDecision denial;
                denial.permission = isPublicDeviceLiveSessionRead ?
                    "media.live.play" : "media.recording.play";
                denial.action = isPublicDeviceLiveSessionRead ?
                    "media.live.status" : "media.recording.status";
                denial.backendId = "*";
                denial.reasonCode = "device_credential_required";
                return rejectWithAudit(
                    gate, denial, 403,
                    "A verified Device credential is required for recording playback", "");
            }
            gate.allowed = true;
            return gate;
        }

        if (isPublicOperationRead || isPublicOperationEventRead)
        {
            if (!gate.context.authenticated())
            {
                return rejectAuthentication(gate);
            }

            gate.allowed = true;
            return gate;
        }

        // Versioned first-party reads retain the authenticated legacy policy.
        if ((isPrivateLegacyApiRead ||
             ((isBrowserBackendSelector || isBrowserEventStream || isBrowserEpgCacheRead) &&
              request.method == "GET")) &&
            !gate.context.authenticated())
        {
            return rejectAuthentication(gate);
        }

        if (isPublicV1ReadOnlyMethodMismatch)
        {
            gate.allowed = true;
            return gate;
        }

        if (isSafePost)
        {
            if (!gate.context.authenticated()) return rejectAuthentication(gate);
            gate.allowed = true;
            return gate;
        }

        if (isPost && gate.browserAuthenticated && !isExplicitlyAuthorizedPost)
        {
            AuthorizationDecision decision;
            decision.reasonCode = "security_policy_not_migrated";
            decision.permission = "unmapped.browser.mutation";
            decision.backendId = "*";
            decision.action = "http.browser.mutation";
            return rejectWithAudit(
                gate, decision, 503,
                "Browser-session mutations have not yet been migrated to the Phase 62 CSRF contract",
                "");
        }

        if (!isExplicitlyAuthorizedPost)
        {
            const bool explicitPolicyRequired = isPost;
            if (explicitPolicyRequired)
            {
                AuthorizationDecision decision;
                decision.reasonCode = "security_policy_not_migrated";
                decision.permission = "unmapped.mutation";
                decision.backendId = "*";
                decision.action = "http.mutation";
                return rejectWithAudit(
                    gate, decision, 503,
                    "This mutation route has not yet been migrated to the Phase 62 security contract",
                    "");
            }
            gate.allowed = true;
            return gate;
        }

        gate.protectedMutation = isProtectedMutation;
        // Native EPG/manual Timer CREATE accepts a verified, explicitly
        // granted Device or a Human Browser Session with existing
        // timers.create/administrator rights. Browser CSRF remains mandatory.
        if (isPublicEpgTimerIntentCreate)
        {
            if (!gate.context.authenticated())
                return rejectAuthentication(gate);
            const bool deviceClient =
                gate.deviceAuthenticated &&
                gate.context.actor.type == ActorType::Service &&
                gate.context.device.has_value() &&
                gate.context.credential.has_value() &&
                !gate.context.session.has_value();
            // Human permission semantics belong to AuthorizationService.
            // Keep the verified Browser Session and CSRF boundary here;
            // do not reject existing wildcard grants before authorization.
            const bool browserAuthorized =
                gate.browserAuthenticated &&
                gate.context.actor.type == ActorType::User &&
                gate.context.session.has_value();
            if (!deviceClient && !browserAuthorized)
            {
                AuthorizationDecision denial;
                denial.permission = "timers.create";
                denial.backendId = publicEpgTimerBackendId;
                denial.action = "timers.create";
                denial.reasonCode = "device_credential_required";
                return rejectWithAudit(gate, denial, 403,
                    "Verified Device credential or authorized Browser Session required", "");
            }
            const bool validBackend =
                !publicEpgTimerBackendId.empty() &&
                publicEpgTimerBackendId.size() <= 128U &&
                publicEpgTimerBackendId != "." &&
                publicEpgTimerBackendId != ".." &&
                publicEpgTimerBackendId != "*" &&
                std::all_of(publicEpgTimerBackendId.begin(),
                    publicEpgTimerBackendId.end(),
                    [](unsigned char c) {
                        return std::isalnum(c) || c == '.' || c == '_' || c == '-';
                    });
            if (!validBackend)
            {
                AuthorizationDecision denial;
                denial.permission = "timers.create";
                denial.backendId = publicEpgTimerBackendId;
                denial.action = "timers.create";
                denial.reasonCode = "invalid_backend_scope";
                return rejectWithAudit(gate, denial, 400,
                    "Invalid Timer backend", "");
            }
            const bool exactGrant = std::any_of(
                gate.context.grants.begin(), gate.context.grants.end(),
                [&publicEpgTimerBackendId](const PermissionGrant& grant) {
                    return grant.permission == "timers.create" &&
                        grant.backendId == publicEpgTimerBackendId;
                });
            if (deviceClient && !exactGrant)
            {
                AuthorizationDecision denial;
                denial.permission = "timers.create";
                denial.backendId = publicEpgTimerBackendId;
                denial.action = "timers.create";
                denial.reasonCode = "permission_denied";
                return rejectWithAudit(gate, denial, 403,
                    "Exact backend timers.create grant required", "");
            }
        }
        if (isPublicSearchTimerCreate)
        {
            if (!gate.context.authenticated())
                return rejectAuthentication(gate);
            if (!searchTimerDeviceClient && !searchTimerBrowserClient)
            {
                AuthorizationDecision denial;
                denial.permission = "searchtimers.create";
                denial.backendId = publicSearchTimerBackendId;
                denial.action = "searchtimers.create";
                denial.reasonCode = "device_credential_required";
                return rejectWithAudit(gate, denial, 403,
                    "Verified Device credential or authorized Browser Session required", "");
            }
            if (searchTimerBrowserClient &&
                (browserSessionAuthenticator_ == nullptr ||
                 !browserSessionAuthenticator_->verifyCsrf(request.headers)))
            {
                AuthorizationDecision denial;
                denial.permission = "searchtimers.create";
                denial.backendId = publicSearchTimerBackendId;
                denial.action = "searchtimers.create";
                denial.reasonCode = "csrf_validation_failed";
                return rejectWithAudit(gate, denial, 403,
                    "Browser CSRF validation failed", "");
            }
            const bool validBackend =
                !publicSearchTimerBackendId.empty() &&
                publicSearchTimerBackendId.size() <= 128U &&
                publicSearchTimerBackendId != "." &&
                publicSearchTimerBackendId != ".." &&
                publicSearchTimerBackendId != "*" &&
                std::all_of(publicSearchTimerBackendId.begin(),
                    publicSearchTimerBackendId.end(),
                    [](unsigned char c) {
                        return std::isalnum(c) ||
                            c == '.' || c == '_' || c == '-';
                    });
            if (!validBackend)
            {
                AuthorizationDecision denial;
                denial.permission = "searchtimers.create";
                denial.backendId = publicSearchTimerBackendId;
                denial.action = "searchtimers.create";
                denial.reasonCode = "invalid_backend_scope";
                return rejectWithAudit(gate, denial, 400,
                    "Invalid CREATE backend", "");
            }
            const bool exactGrant = std::any_of(
                gate.context.grants.begin(), gate.context.grants.end(),
                [&publicSearchTimerBackendId](const PermissionGrant& grant) {
                    return grant.permission == "searchtimers.create" &&
                        grant.backendId == publicSearchTimerBackendId;
                });
            if (searchTimerDeviceClient && !exactGrant)
            {
                AuthorizationDecision denial;
                denial.permission = "searchtimers.create";
                denial.backendId = publicSearchTimerBackendId;
                denial.action = "searchtimers.create";
                denial.reasonCode = "permission_denied";
                return rejectWithAudit(gate, denial, 403,
                    "Exact backend SearchTimer CREATE grant required", "");
            }
        }
        if (isPublicSearchTimerMutation)
        {
            if (!gate.context.authenticated())
                return rejectAuthentication(gate);
            if (!searchTimerDeviceClient &&
                !(searchMutationEndpoint && searchTimerBrowserClient))
            {
                AuthorizationDecision denial;
                denial.permission = searchMutationPermission;
                denial.backendId = publicSearchTimerBackendId;
                denial.action = searchMutationPermission;
                denial.reasonCode = "device_credential_required";
                return rejectWithAudit(gate, denial, 403,
                    "Verified Device credential or authorized Browser Session required", "");
            }
            const bool validBackend =
                !publicSearchTimerBackendId.empty() &&
                publicSearchTimerBackendId.size() <= 128U &&
                publicSearchTimerBackendId != "." &&
                publicSearchTimerBackendId != ".." &&
                publicSearchTimerBackendId != "*" &&
                std::all_of(publicSearchTimerBackendId.begin(),
                    publicSearchTimerBackendId.end(), [](unsigned char c) {
                        return std::isalnum(c) || c == '.' ||
                            c == '_' || c == '-';
                    });
            if (!validBackend)
            {
                AuthorizationDecision denial;
                denial.permission = searchMutationPermission;
                denial.backendId = publicSearchTimerBackendId;
                denial.action = searchMutationPermission;
                denial.reasonCode = "invalid_backend_scope";
                return rejectWithAudit(gate, denial, 400,
                    "Invalid mutation backend", "");
            }
            const bool exactGrant = std::any_of(gate.context.grants.begin(),
                gate.context.grants.end(),
                [&publicSearchTimerBackendId, &searchMutationPermission](
                    const PermissionGrant& grant) {
                    return grant.permission == searchMutationPermission &&
                        grant.backendId == publicSearchTimerBackendId;
                });
            if (searchTimerDeviceClient && !exactGrant)
            {
                AuthorizationDecision denial;
                denial.permission = searchMutationPermission;
                denial.backendId = publicSearchTimerBackendId;
                denial.action = searchMutationPermission;
                denial.reasonCode = "permission_denied";
                return rejectWithAudit(gate, denial, 403,
                    "Exact backend SearchTimer mutation grant required", "");
            }
        }
        if (isPublicDevicePlaybackAccountMutation &&
            (!gate.browserAuthenticated ||
             gate.context.actor.type != ActorType::User ||
             !gate.context.session.has_value()))
        {
            if (!gate.context.authenticated())
                return rejectAuthentication(gate);
            AuthorizationDecision denial;
            denial.permission = "devices.grants.modify";
            denial.backendId = "*";
            denial.action = "devices.playback_account.bind";
            denial.reasonCode = "browser_session_required";
            return rejectWithAudit(gate, denial, 403,
                "Administrator Browser Session required", "");
        }
        if ((isPublicDeviceRecordingSessionCreate ||
             isPublicDeviceRecordingProgressUpdate ||
             isPublicDeviceRecordingSessionStop ||
             isPublicDeviceLiveSessionCreate ||
             isPublicDeviceLiveSessionStop ||
              isPublicDeviceRecordingSubtitleSelection) &&
            (!gate.deviceAuthenticated ||
             gate.context.actor.type != ActorType::Service ||
             !gate.context.device || !gate.context.credential ||
             gate.context.session.has_value()))
        {
            if (!gate.context.authenticated())
                return rejectAuthentication(gate);
            AuthorizationDecision denial;
            const bool live = isPublicDeviceLiveSessionCreate ||
                isPublicDeviceLiveSessionStop;
            denial.permission = live ? "media.live.play" : "media.recording.play";
            denial.action = denial.permission;
            denial.backendId = jsonStringValue(request.body, "backendId");
            denial.reasonCode = "device_credential_required";
            return rejectWithAudit(
                gate, denial, 403,
                "A verified Device credential is required for recording playback", "");
        }
        if (isPublicDeviceRecordingSessionCreate ||
            isPublicDeviceRecordingProgressUpdate ||
            isPublicDeviceRecordingSessionStop ||
            isPublicDeviceLiveSessionCreate ||
            isPublicDeviceLiveSessionStop ||
            isPublicDeviceRecordingSubtitleSelection)
        {
            // Match the canonical PublicRecordingPlaybackTargetResolver's
            // backend grammar before authorization or domain resolution.
            const std::string backendId =
                jsonStringValue(request.body, "backendId");
            const bool validBackend =
                !backendId.empty() && backendId.size() <= 128U &&
                backendId != "*" && backendId != "." &&
                backendId != ".." &&
                std::all_of(
                    backendId.begin(), backendId.end(),
                    [](unsigned char character) {
                        return std::isalnum(character) ||
                            character == '-' || character == '_' ||
                            character == '.';
                    });
            if (!validBackend)
            {
                AuthorizationDecision denial;
                const bool live = isPublicDeviceLiveSessionCreate ||
                    isPublicDeviceLiveSessionStop;
                denial.permission = live ? "media.live.play" : "media.recording.play";
                denial.action = denial.permission;
                denial.backendId = backendId;
                denial.reasonCode = "invalid_backend_scope";
                return rejectWithAudit(
                    gate, denial, 400,
                    "Invalid backend scope for Device recording playback", "");
            }
        }
        // Credential issuance to an existing Device is administrator-browser
        // only even if a Service Actor somehow obtained an administrative grant.
        if ((isAddonActivationMutation || isAddonSourceMutation ||
             isAddonEncodingMutation) &&
            (!gate.browserAuthenticated ||
             gate.context.actor.type != ActorType::User ||
             !gate.context.session.has_value()))
        {
            if (!gate.context.authenticated())
                return rejectAuthentication(gate);
            AuthorizationDecision denial;
            denial.permission = "role.admin";
            denial.action = "addons.intent.update";
            denial.backendId = "*";
            denial.reasonCode = "browser_session_required";
            return rejectWithAudit(gate, denial, 403,
                "A verified administrator Browser Session is required", "");
        }
        // The full-field Browser SearchTimer CREATE uses the existing
        // authenticated legacy controller. A Device/Service actor must use
        // Public-v1's independent inactive-only CREATE contract instead.
        if (isSearchTimerCreateAction &&
            (!gate.browserAuthenticated ||
             gate.context.actor.type != ActorType::User ||
             !gate.context.session.has_value()))
        {
            if (!gate.context.authenticated())
                return rejectAuthentication(gate);
            AuthorizationDecision denial;
            denial.permission = "searchtimers.create";
            denial.action = "searchtimers.create";
            denial.backendId = jsonStringValue(request.body, "backendId");
            denial.reasonCode = "browser_session_required";
            return rejectWithAudit(gate, denial, 403,
                "SearchTimer full CREATE requires a Browser Session", "");
        }
        if (isPublicDeviceCredentialRotation && !gate.browserAuthenticated)
        {
            if (!gate.context.authenticated())
                return rejectAuthentication(gate);
            AuthorizationDecision denial;
            denial.permission = "devices.credentials.rotate";
            denial.action = "devices.credentials.rotate";
            denial.backendId = "*";
            denial.reasonCode = "browser_session_required";
            return rejectWithAudit(
                gate, denial, 403,
                "Credential rotation requires an administrator Browser Session",
                "");
        }
        if ((isPublicBrowserRecordingSessionCreate || isPublicBrowserRecordingSessionControl ||
             isPublicBrowserRecordingHistory || isPublicBrowserIptvSession) &&
            (!gate.browserAuthenticated || gate.context.actor.type != ActorType::User ||
             !gate.context.session.has_value()))
        {
            if (!gate.context.authenticated()) return rejectAuthentication(gate);
            AuthorizationDecision denial;
            denial.permission = isPublicBrowserIptvSession ? "media.live.play" : "media.recording.play";
            denial.action = denial.permission;
            denial.backendId = "*";
            denial.reasonCode = "browser_session_required";
            return rejectWithAudit(gate, denial, 403,
                "A verified Browser Session is required", "");
        }
        AuthorizationRequest requestToAuthorize;
        requestToAuthorize.backendId = isDvbGuideMutation ? "*" : jsonStringValue(request.body, "backendId");
        bool recordingActionSupported = true;
        bool publicAccountMutationSupported = true;

        if (isAddonActivationMutation || isAddonSourceMutation ||
            isAddonEncodingMutation)
        {
            requestToAuthorize.backendId = "*";
            requestToAuthorize.permission = "role.admin";
            requestToAuthorize.action = isAddonEncodingMutation
                ? "addons.encoding.update"
                : (isAddonSourceMutation
                    ? "addons.sources.update" : "addons.intent.update");
        }
        else if (isPublicDevicePairingDecision)
        {
            requestToAuthorize.backendId = "*";
            requestToAuthorize.permission =
                "device.pairing.decide";
            requestToAuthorize.action =
                "device_pairing.decide";
        }
        else if (isPublicAccountCredentialMutation)
        {
            requestToAuthorize.backendId = "*";
            requestToAuthorize.permission =
                "accounts.credentials.revoke";
            requestToAuthorize.action =
                "accounts.credentials.revoke";
        }
        else if (isPublicAccountSessionMutation)
        {
            requestToAuthorize.backendId = "*";
            requestToAuthorize.permission =
                "accounts.sessions.revoke";
            requestToAuthorize.action =
                "accounts.sessions.revoke";
        }
        else if (isPublicDeviceCredentialRotation)
        {
            requestToAuthorize.backendId = "*";
            requestToAuthorize.permission = "devices.credentials.rotate";
            requestToAuthorize.action = "devices.credentials.rotate";
        }
        else if (isPublicDeviceLifecycleMutation)
        {
            requestToAuthorize.backendId = "*";
            requestToAuthorize.permission =
                isPublicDeviceLifecycleCredential
                    ? "devices.credentials.revoke" : "devices.revoke";
            requestToAuthorize.action = requestToAuthorize.permission;
        }
        else if (isPublicDevicePlaybackAccountMutation)
        {
            requestToAuthorize.backendId = "*";
            requestToAuthorize.permission = "devices.grants.modify";
            requestToAuthorize.action = "devices.playback_account.bind";
        }
        else if (isPublicDeviceGrantMutation)
        {
            requestToAuthorize.backendId = "*";
            requestToAuthorize.permission = "devices.grants.modify";
            requestToAuthorize.action = "devices.grants.modify";
        }
        else if (isPublicAccountGrantMutation)
        {
            requestToAuthorize.backendId = "*";
            requestToAuthorize.permission =
                "accounts.grants.modify";
            requestToAuthorize.action =
                "accounts.grants.modify";
        }
        else if (isPublicAccountCreate)
        {
            requestToAuthorize.backendId = "*";
            requestToAuthorize.permission = "accounts.create";
            requestToAuthorize.action = "accounts.create";
        }
        else if (isPublicAccountMutation)
        {
            requestToAuthorize.backendId = "*";
            if (!publicAccountMutationAuthorization(
                    request.body,
                    requestToAuthorize.permission,
                    requestToAuthorize.action))
            {
                publicAccountMutationSupported = false;
                requestToAuthorize.permission =
                    "accounts.modify";
                requestToAuthorize.action =
                    "accounts.modify";
            }
        }
        else if (isLegacyOsdControllerMutation || isLegacyOsdInput)
        {
            requestToAuthorize.permission = "osd.control";
            requestToAuthorize.action = isLegacyOsdInput
                ? "osd.input"
                : (isLegacyOsdControllerAcquire
                    ? "osd.controller.acquire"
                    : (isLegacyOsdControllerRenew
                        ? "osd.controller.renew"
                        : "osd.controller.release"));
        }
        else if (isLegacyOsdSessionCreate ||
                 isLegacyOsdViewerAttach ||
                 isLegacyOsdViewerDetach)
        {
            requestToAuthorize.permission = "osd.view";
            requestToAuthorize.action = isLegacyOsdViewerAttach
                ? "osd.viewer.attach"
                : (isLegacyOsdViewerDetach
                    ? "osd.viewer.detach"
                    : "osd.session.create");
        }
        else if (isHbbtvSessionLaunch)
        {
            requestToAuthorize.permission = "broadcast.hbbtv.launch";
            requestToAuthorize.action = "broadcast.hbbtv.launch";
        }
        else if (isHbbtvSessionInput)
        {
            requestToAuthorize.permission = "broadcast.hbbtv.input";
            requestToAuthorize.action = "broadcast.hbbtv.input";
        }
        else if (isHbbtvSessionStatus ||
                 isHbbtvSessionClose ||
                 isHbbtvMediaMutation)
        {
            requestToAuthorize.permission =
                "broadcast.session.manage_own";
            requestToAuthorize.action =
                isHbbtvSessionClose
                    ? "broadcast.hbbtv.close"
                    : (isHbbtvMediaMutation
                        ? "broadcast.hbbtv.media"
                        : "broadcast.hbbtv.status");
        }
        else if (isMediaTranscodeSettingsAction)
        {
            requestToAuthorize.permission = "backend.settings.media-transcode.modify";
            requestToAuthorize.action = "backend.settings.media-transcode.modify";
            // Calibration is host-wide; reuse the existing global grant scope.
            // Ordinary encoder settings remain backend-scoped.
            requestToAuthorize.backendId = isMediaCalibrationRoute && !mediaTranscodeSettingsBackendId.empty()
                ? "*" : mediaTranscodeSettingsBackendId;
        }
        else if (isPublicDeviceLiveSessionCreate ||
                 isPublicDeviceLiveSessionStop || isPublicBrowserIptvSession)
        {
            requestToAuthorize.permission = "media.live.play";
            requestToAuthorize.action = "media.live.play";
        }
        else if (isPublicDeviceRecordingSessionCreate ||
                 isPublicDeviceRecordingProgressUpdate ||
                 isPublicDeviceRecordingSessionStop ||
                  isPublicDeviceRecordingSubtitleSelection)
        {
            requestToAuthorize.permission = "media.recording.play";
            requestToAuthorize.action = "media.recording.play";
        }
        else if (isPublicBrowserRecordingSessionCreate || isPublicBrowserRecordingSessionControl ||
             isPublicBrowserRecordingHistory)
        {
            requestToAuthorize.permission = "media.recording.play";
            requestToAuthorize.action = "media.recording.play";
        }
        else if (isMediaSessionMutation)
        {
            const std::string resourceKind = jsonStringValue(request.body, "resourceKind");
            if (resourceKind == "live-channel")
            {
                requestToAuthorize.permission = "media.live.play";
                requestToAuthorize.action = "media.live.play";
            }
            else
            {
                requestToAuthorize.permission = "media.recording.play";
                requestToAuthorize.action = "media.recording.play";
            }
        }
        else if (isRemoteAction || isMusicMutation)
        {
            requestToAuthorize.permission = "remote.control";
            requestToAuthorize.action = "remote.control";
            if (isMusicMutation)
            {
                if (!gate.context.authenticated()) return rejectAuthentication(gate);
                const auto scopes=queryStringValues(request.path,"backendId");
                const bool valid=scopes.size()==1U && !scopes.front().empty() &&
                    scopes.front().size()<=128U && scopes.front()!="." && scopes.front()!=".." &&
                    std::all_of(scopes.front().begin(),scopes.front().end(),[](unsigned char c) {
                        return std::isalnum(c)||c=='.'||c=='-'||c=='_';
                    });
                if (!valid)
                {
                    AuthorizationDecision denial;
                    denial.permission="remote.control"; denial.action="remote.control";
                    denial.backendId="*"; denial.reasonCode="invalid_backend_scope";
                    return rejectWithAudit(gate,denial,400,"A single valid backendId is required.","");
                }
                requestToAuthorize.backendId=scopes.front();
            }
        }
        else if (isPublicSearchTimerCreate)
        {
            requestToAuthorize.permission = "searchtimers.create";
            requestToAuthorize.action = "searchtimers.create";
            requestToAuthorize.backendId = publicSearchTimerBackendId;
        }
        else if (isPublicSearchTimerMutation)
        {
            requestToAuthorize.permission = searchMutationPermission;
            requestToAuthorize.action = searchMutationPermission;
            requestToAuthorize.backendId = publicSearchTimerBackendId;
        }
        else if (isPublicEpgTimerIntentCreate)
        {
            requestToAuthorize.permission = "timers.create";
            // Distinguish native Public-v1 EPG CREATE from legacy CREATE.
            // Only this exact action receives role.admin@* expansion.
            requestToAuthorize.action = "native_timers.create";
            requestToAuthorize.backendId = publicEpgTimerBackendId;
        }
        else if (isPublicMetadataResolve)
        {
            // The resolver only returns TMDb candidates: no assignment.
            // Reuse the existing recordings.view grant, no new role.
            requestToAuthorize.permission = "recordings.view";
            requestToAuthorize.action = "metadata.recording.resolve";
            requestToAuthorize.backendId = publicMetadataResolveBackendId;
        }
        else if (isPublicMediaImportCreate)
        {
            requestToAuthorize.permission = "addons.media.import";
            requestToAuthorize.action = "media.import";
            requestToAuthorize.backendId = publicMediaImportBackendId;
        }
        else if (isPublicMediaCheckCreate)
        {
            requestToAuthorize.permission = "media.recording.play";
            requestToAuthorize.action = "media.recording.check";
            requestToAuthorize.backendId = publicMediaCheckBackendId;
        }
        else if (isPublicMediaShrinkPlanCreate)
        {
            requestToAuthorize.permission = "media.recording.play";
            requestToAuthorize.action = "media.recording.shrink.plan";
            requestToAuthorize.backendId = publicMediaShrinkBackendId;
        }
        else if (isPublicMediaShrinkStageCreate ||
                 isPublicMediaShrinkPublishCreate)
        {
            // Mutations NEVER inherit playback or administrator permission.
            // Core independently rechecks effective actor grants, backend
            // generation, addon activation and exact immutable Operation.
            requestToAuthorize.permission = "addons.media.shrink";
            requestToAuthorize.action = isPublicMediaShrinkStageCreate
                ? "media.shrink.stage" : "media.shrink.publish";
            requestToAuthorize.backendId = publicMediaShrinkBackendId;
        }
        else if (isTimerCreateAction ||
                 isPublicTimerAssignmentCreate)
        {
            requestToAuthorize.permission = "timers.create";
            requestToAuthorize.action = "timers.create";
            if (isPublicTimerAssignmentCreate)
            {
                requestToAuthorize.backendId =
                    publicTimerAssignmentBackendId;
            }
        }
        else if (isTimerUpdateAction)
        {
            requestToAuthorize.permission = "timers.modify";
            requestToAuthorize.action = "timers.modify";
        }
        else if (isTimerDeleteAction)
        {
            requestToAuthorize.permission = "timers.delete";
            requestToAuthorize.action = "timers.delete";
        }
        else if (isChannelMoveAction)
        {
            requestToAuthorize.permission = "channels.move";
            requestToAuthorize.action = "channels.move";
            if (isPublicChannelMove)
            {
                const auto scopes = queryStringValues(request.path, "backendId");
                if (scopes.size() != 1U || scopes.front().empty() ||
                    scopes.front().size() > 128U ||
                    scopes.front() == "." || scopes.front() == ".." ||
                    !std::all_of(scopes.front().begin(), scopes.front().end(),
                        [](unsigned char ch) {
                            return std::isalnum(ch) || ch == '.' || ch == '_' || ch == '-';
                        }))
                {
                    AuthorizationDecision invalid;
                    invalid.permission = requestToAuthorize.permission;
                    invalid.action = requestToAuthorize.action;
                    invalid.backendId = "*";
                    invalid.reasonCode = "invalid_backend_scope";
                    return rejectWithAudit(gate, invalid, 400, "One exact backendId is required.", "");
                }
                requestToAuthorize.backendId = scopes.front();
            }
        }
        else if (isRecordingMarksModifyAction)
        {
            requestToAuthorize.permission = "recordings.marks.modify";
            requestToAuthorize.action = "recordings.marks.modify";
        }
        else if (isRecordingCutAction)
        {
            requestToAuthorize.permission = "recordings.cut";
            requestToAuthorize.action = "recordings.cut";
        }
        else if (isSearchTimerCreateAction)
        {
            requestToAuthorize.permission = "searchtimers.create";
            requestToAuthorize.action = "searchtimers.create";
            defaultBackend(requestToAuthorize);
        }
        else if (isSearchTimerUpdateAction)
        {
            requestToAuthorize.permission = "searchtimers.modify";
            requestToAuthorize.action = "searchtimers.modify";
            defaultBackend(requestToAuthorize);
        }
        else if (isSearchTimerDeleteAction)
        {
            requestToAuthorize.permission = "searchtimers.delete";
            requestToAuthorize.action = "searchtimers.delete";
            defaultBackend(requestToAuthorize);
        }
        else if (isSearchTimerExecuteAction || isSearchTimerRealTestAction)
        {
            requestToAuthorize.permission = "searchtimers.execute";
            requestToAuthorize.action = "searchtimers.execute";
            defaultBackend(requestToAuthorize);
        }
        else if (isSearchTimerPreviewCacheRefreshAction)
        {
            requestToAuthorize.permission = "searchtimers.preview-cache.refresh";
            requestToAuthorize.action = "searchtimers.preview-cache.refresh";
            if (isPublicSearchTimerPreviewCacheRefresh)
            {
                const auto scopes = queryStringValues(request.path, "backendId");
                if (scopes.size() != 1U || scopes.front().empty() ||
                    scopes.front().size() > 128U ||
                    scopes.front() == "." || scopes.front() == ".." ||
                    !std::all_of(scopes.front().begin(), scopes.front().end(),
                        [](unsigned char ch) {
                            return std::isalnum(ch) || ch == '.' || ch == '_' || ch == '-';
                        }))
                {
                    AuthorizationDecision invalid;
                    invalid.permission = requestToAuthorize.permission;
                    invalid.action = requestToAuthorize.action;
                    invalid.backendId = "*";
                    invalid.reasonCode = "invalid_backend_scope";
                    return rejectWithAudit(gate, invalid, 400, "One exact backendId is required.", "");
                }
                requestToAuthorize.backendId = scopes.front();
            }
            else
            {
                requestToAuthorize.backendId = queryStringValue(request.path, "backend");
                defaultBackend(requestToAuthorize);
            }
        }
        else if (isEpgCacheRefreshAction)
        {
            requestToAuthorize.permission = "epg.cache.refresh";
            requestToAuthorize.action = "epg.cache.refresh";
            requestToAuthorize.backendId = queryStringValue(request.path, "backend");
            defaultBackend(requestToAuthorize);
        }
        else if (isNativeFuzzyStaleProbeDeleteAction)
        {
            requestToAuthorize.permission = "epgsearch.native-fuzzy.stale-probes.delete";
            requestToAuthorize.action = "epgsearch.native-fuzzy.stale-probes.delete";
            requestToAuthorize.backendId = "*";
        }
        else if (isNativeFuzzyRefreshAction)
        {
            requestToAuthorize.permission = "epgsearch.native-fuzzy.refresh";
            requestToAuthorize.action = "epgsearch.native-fuzzy.refresh";
            defaultBackend(requestToAuthorize);
        }
        else if (isManualRecordingMetadataAction)
        {
            requestToAuthorize.permission = "metadata.recording.assign";
            requestToAuthorize.action = "metadata.recording." + manualMetadataOperation;
            requestToAuthorize.backendId = manualMetadataBackendId;
        }
        else if (isRecordingSeriesHierarchyAction)
        {
            requestToAuthorize.permission = "metadata.recording.assign";
            requestToAuthorize.action = "metadata.recording.hierarchy";
            requestToAuthorize.backendId =
                recordingSeriesHierarchyBackendId;
        }
        else if (isSeriesArtworkSettingsAction)
        {
            requestToAuthorize.permission = "backend.settings.series-artwork.modify";
            requestToAuthorize.action = "backend.settings.series-artwork.modify";
        }
        else
        {
            const std::string recordingAction = jsonStringValue(request.body, "action");
            if (recordingAction == "RENAME")
            {
                requestToAuthorize.permission = "recordings.rename";
                requestToAuthorize.action = "recordings.rename";
            }
            else if (recordingAction == "MOVE")
            {
                requestToAuthorize.permission = "recordings.move";
                requestToAuthorize.action = "recordings.move";
            }
            else if (recordingAction == "DELETE")
            {
                requestToAuthorize.permission = "recordings.delete";
                requestToAuthorize.action = "recordings.delete";
            }
            else
            {
                recordingActionSupported = false;
                requestToAuthorize.permission = "recordings.execute";
                requestToAuthorize.action = "recordings.execute";
            }
        }

        const std::string operationId = (isDvbGuideMutation || isMusicMutation || path == "/api/v1/addons/weather/settings") ? std::string{} : jsonStringValue(request.body, "operationId");

        if (gate.browserAuthenticated &&
            (browserSessionAuthenticator_ == nullptr ||
             !browserSessionAuthenticator_->verifyCsrf(request.headers)))
        {
            AuthorizationDecision decision;
            decision.reasonCode = "csrf_validation_failed";
            decision.permission = requestToAuthorize.permission;
            decision.backendId = requestToAuthorize.backendId;
            decision.action = requestToAuthorize.action;
            return rejectWithAudit(
                gate, decision, 403, "A valid CSRF token is required", operationId);
        }

        if (isPublicAccountMutation &&
            !publicAccountMutationSupported)
        {
            AuthorizationDecision decision;
            decision.reasonCode =
                "invalid_account_mutation";
            decision.permission =
                requestToAuthorize.permission;
            decision.backendId = "*";
            decision.action =
                requestToAuthorize.action;
            return rejectWithAudit(
                gate,
                decision,
                400,
                "Account mutation accepts exactly one displayName or active field",
                operationId);
        }

        if (isRecordingExecutionAction && !recordingActionSupported)
        {
            AuthorizationDecision decision;
            decision.reasonCode = "invalid_recording_action";
            decision.permission = requestToAuthorize.permission;
            decision.backendId = requestToAuthorize.backendId;
            decision.action = requestToAuthorize.action;
            return rejectWithAudit(
                gate, decision, 400, "Unsupported recording execution action", operationId);
        }

        const AuthorizationDecision decision =
            authorizationService_.authorize(gate.context, requestToAuthorize);

        if (!appendDecisionEvent(gate.context, decision, operationId))
        {
            gate.rejection = errorResponse(
                503,
                "accountability_unavailable",
                "Security accountability persistence is unavailable",
                gate.context,
                false,
                isPublicSearchTimerPreviewCacheRefresh || isPublicChannelMove);
            return gate;
        }

        if (!decision.allowed)
        {
            const int statusCode =
                decision.reasonCode == "invalid_backend_scope"
                    ? 400
                    : (authenticationFailure(decision) ? 401 : 403);
            gate.rejection = errorResponse(
                statusCode,
                decision.reasonCode,
                messageForReason(decision.reasonCode),
                gate.context,
                false,
                isPublicSearchTimerPreviewCacheRefresh || isPublicChannelMove);
            return gate;
        }

        gate.authorizationDecision = decision;
        gate.operationId = operationId;
        gate.allowed = true;
        return gate;
    }

    void decorateResponse(
        const RequestSecurityContext& context,
        HttpServerResponse& response) const
    {
        response.headers["X-Request-ID"] = context.requestId;
        if (!context.correlationId.empty())
            response.headers["X-Correlation-ID"] = context.correlationId;
    }

    bool appendProtectedMutationOutcome(
        const SecurityGateDecision& gate,
        int statusCode) const
    {
        if (!gate.allowed || !gate.protectedMutation ||
            !gate.authorizationDecision.allowed) return false;

        const bool succeeded = statusCode >= 200 && statusCode <= 299;
        AccountabilityEvent event;
        event.eventId = opaqueId("audit");
        event.classes = succeeded ? "audit" : "audit,security";
        event.eventType = succeeded ? "operation.succeeded" : "operation.failed";
        event.severity = succeeded ? "info" : "error";
        event.occurredAt = nowUtc();
        event.actorId = gate.context.actor.actorId.empty() ? "anonymous" : gate.context.actor.actorId;
        event.actorType = actorTypeName(gate.context.actor.type);
        event.deviceId = gate.context.device ? gate.context.device->deviceId : "";
        event.sessionId = gate.context.session ? gate.context.session->sessionId : "";
        event.authenticationState = authenticationStateName(gate.context.authenticationState);
        event.permission = gate.authorizationDecision.permission;
        event.backendId = gate.authorizationDecision.backendId;
        event.operationId = gate.operationId;
        event.requestId = gate.context.requestId;
        event.correlationId = gate.context.correlationId;
        event.action = gate.authorizationDecision.action;
        event.decision = "allowed";
        event.reasonCode = "http_status_" + std::to_string(statusCode);
        event.outcome = succeeded ? "succeeded" : "failed";
        return accountabilityRepository_.append(event);
    }

    HttpServerResponse outcomeAccountabilityUnavailableResponse(
        const RequestSecurityContext& context) const
    {
        return errorResponse(
            503,
            "accountability_unavailable",
            "Security outcome accountability persistence is unavailable",
            context);
    }

private:
    static void defaultBackend(AuthorizationRequest& request)
    {
        if (request.backendId.empty()) request.backendId = "default";
    }

    static std::string lowerAscii(std::string value)
    {
        std::transform(value.begin(), value.end(), value.begin(),
            [](unsigned char character) {
                return static_cast<char>(std::tolower(character));
            });
        return value;
    }

    static std::string requestPath(const std::string& target)
    {
        const std::size_t query = target.find('?');
        return query == std::string::npos ? target : target.substr(0, query);
    }

    static bool mediaTranscodeSettingsRoute(
        const std::string& path,
        std::string& backendId)
    {
        backendId.clear();
        const std::string prefix = "/api/backends/";
        const std::string suffix = "/settings/media-transcode";
        if (path.size() <= prefix.size() + suffix.size() ||
            path.compare(0, prefix.size(), prefix) != 0 ||
            path.compare(path.size() - suffix.size(), suffix.size(), suffix) != 0)
        {
            return false;
        }

        const std::string candidate = path.substr(
            prefix.size(),
            path.size() - prefix.size() - suffix.size());
        const bool validBackend =
            !candidate.empty() && candidate.size() <= 128U &&
            std::all_of(candidate.begin(), candidate.end(),
                [](unsigned char character) {
                    return std::isalnum(character) || character == '.' ||
                        character == '_' || character == '-';
                });
        if (validBackend) backendId = candidate;
        return true;
    }

    static bool recordingSeriesHierarchyRoute(
        const std::string& path,
        std::string& backendId)
    {
        backendId.clear();

        const std::string publicPrefix = "/api/v1/backends/";
        const std::string prefix = path.compare(0, publicPrefix.size(), publicPrefix) == 0
            ? publicPrefix : "/api/backends/";
        const std::string suffix =
            "/recordings/series-hierarchy";

        if (path.size() <= prefix.size() + suffix.size() ||
            path.compare(
                0,
                prefix.size(),
                prefix) != 0 ||
            path.compare(
                path.size() - suffix.size(),
                suffix.size(),
                suffix) != 0)
        {
            return false;
        }

        const std::string candidate = path.substr(
            prefix.size(),
            path.size() -
                prefix.size() -
                suffix.size());

        const bool validBackend =
            !candidate.empty() &&
            candidate.size() <= 128U &&
            std::all_of(
                candidate.begin(),
                candidate.end(),
                [](unsigned char character) {
                    return std::isalnum(character) ||
                        character == '.' ||
                        character == '_' ||
                        character == '-';
                });

        if (!validBackend)
            return false;

        backendId = candidate;
        return true;
    }

    static bool manualRecordingMetadataRoute(
        const std::string& path,
        std::string& backendId,
        std::string& operation)
    {
        backendId.clear();
        operation.clear();
        const std::string publicPrefix = "/api/v1/backends/";
        const bool publicApi = path.compare(0, publicPrefix.size(), publicPrefix) == 0;
        const std::string prefix = publicApi ? publicPrefix : "/api/backends/";
        const std::string segment = "/recordings/metadata/";
        if (path.compare(0, prefix.size(), prefix) != 0) return false;
        const std::size_t separator = path.find(segment, prefix.size());
        if (separator == std::string::npos) return false;
        backendId = path.substr(prefix.size(), separator - prefix.size());
        operation = path.substr(separator + segment.size());
        const bool validBackend =
            !backendId.empty() && backendId.size() <= 128U &&
            std::all_of(backendId.begin(), backendId.end(),
                [](unsigned char character) {
                    return std::isalnum(character) || character == '.' ||
                        character == '_' || character == '-';
                });
        if (!validBackend || operation.empty() || operation.find('/') != std::string::npos)
            return false;
        return operation == "search" || operation == "seasons" ||
            operation == "episodes" || operation == "assign" ||
            operation == "withdraw" || operation == "genre" ||
            (publicApi && (operation == "trailer" || operation == "manual"));
    }

    static int hexValue(char value)
    {
        if (value >= '0' && value <= '9') return value - '0';
        if (value >= 'A' && value <= 'F') return value - 'A' + 10;
        if (value >= 'a' && value <= 'f') return value - 'a' + 10;
        return -1;
    }

    static std::string urlDecode(const std::string& value)
    {
        std::string decoded;
        decoded.reserve(value.size());
        for (std::size_t index = 0; index < value.size(); ++index)
        {
            const char current = value[index];
            if (current == '+')
            {
                decoded.push_back(' ');
                continue;
            }
            if (current == '%' && index + 2 < value.size())
            {
                const int high = hexValue(value[index + 1]);
                const int low = hexValue(value[index + 2]);
                if (high >= 0 && low >= 0)
                {
                    decoded.push_back(static_cast<char>((high << 4) | low));
                    index += 2;
                    continue;
                }
            }
            decoded.push_back(current);
        }
        return decoded;
    }

    static std::string queryStringValue(
        const std::string& target,
        const std::string& key)
    {
        const std::size_t queryStart = target.find('?');
        if (queryStart == std::string::npos || queryStart + 1 >= target.size()) return "";
        std::string result;
        std::size_t position = queryStart + 1;
        while (position <= target.size())
        {
            const std::size_t separator = target.find('&', position);
            const std::string item = target.substr(
                position,
                separator == std::string::npos ? std::string::npos : separator - position);
            const std::size_t equals = item.find('=');
            const std::string itemKey = urlDecode(
                equals == std::string::npos ? item : item.substr(0, equals));
            if (itemKey == key)
                result = equals == std::string::npos ? "" : urlDecode(item.substr(equals + 1));
            if (separator == std::string::npos) break;
            position = separator + 1;
        }
        return result;
    }

    static std::vector<std::string> queryStringValues(
        const std::string& target,
        const std::string& key)
    {
        std::vector<std::string> values;
        const std::size_t queryStart = target.find('?');
        if (queryStart == std::string::npos ||
            queryStart + 1 >= target.size())
            return values;

        std::size_t position = queryStart + 1;
        while (position <= target.size())
        {
            const std::size_t separator = target.find('&', position);
            const std::string item = target.substr(
                position,
                separator == std::string::npos
                    ? std::string::npos
                    : separator - position);
            const std::size_t equals = item.find('=');
            const std::string itemKey = urlDecode(
                equals == std::string::npos
                    ? item
                    : item.substr(0, equals));
            if (itemKey == key)
            {
                values.push_back(
                    equals == std::string::npos
                        ? ""
                        : urlDecode(item.substr(equals + 1)));
            }
            if (separator == std::string::npos) break;
            position = separator + 1;
        }
        return values;
    }

    static std::string headerValue(
        const HttpServerRequest& request,
        const std::string& name)
    {
        const std::string wanted = lowerAscii(name);
        for (const auto& header : request.headers)
            if (lowerAscii(header.first) == wanted) return header.second;
        return "";
    }

    static std::string jsonStringValue(
        const std::string& body,
        const std::string& field)
    {
        const std::string needle = "\"" + field + "\"";
        std::size_t position = body.find(needle);
        if (position == std::string::npos) return "";
        position = body.find(':', position + needle.size());
        if (position == std::string::npos) return "";
        do { ++position; }
        while (position < body.size() && std::isspace(static_cast<unsigned char>(body[position])));
        if (position >= body.size() || body[position] != '"') return "";

        ++position;
        std::string value;
        while (position < body.size())
        {
            const char character = body[position++];
            if (character == '"') return value;
            if (character != '\\')
            {
                value.push_back(character);
                continue;
            }
            if (position >= body.size()) return "";
            switch (body[position++])
            {
                case '"': value.push_back('"'); break;
                case '\\': value.push_back('\\'); break;
                case '/': value.push_back('/'); break;
                case 'b': value.push_back('\b'); break;
                case 'f': value.push_back('\f'); break;
                case 'n': value.push_back('\n'); break;
                case 'r': value.push_back('\r'); break;
                case 't': value.push_back('\t'); break;
                default: return "";
            }
        }
        return "";
    }

    static void skipAccountMutationWhitespace(
        const std::string& body,
        std::size_t& position)
    {
        while (position < body.size() &&
               std::isspace(
                   static_cast<unsigned char>(
                       body[position])))
        {
            ++position;
        }
    }

    static bool parseAccountMutationJsonString(
        const std::string& body,
        std::size_t& position,
        std::string& value)
    {
        if (position >= body.size() ||
            body[position] != '"')
        {
            return false;
        }
        ++position;
        value.clear();

        while (position < body.size())
        {
            const unsigned char character =
                static_cast<unsigned char>(
                    body[position++]);
            if (character == '"')
            {
                return true;
            }
            if (character < 0x20U)
            {
                return false;
            }
            if (character != '\\')
            {
                value.push_back(
                    static_cast<char>(character));
                continue;
            }
            if (position >= body.size())
            {
                return false;
            }

            switch (body[position++])
            {
                case '"': value.push_back('"'); break;
                case '\\': value.push_back('\\'); break;
                case '/': value.push_back('/'); break;
                case 'b': value.push_back('\b'); break;
                case 'f': value.push_back('\f'); break;
                case 'n': value.push_back('\n'); break;
                case 'r': value.push_back('\r'); break;
                case 't': value.push_back('\t'); break;
                default: return false;
            }
        }

        return false;
    }

    static bool consumeAccountMutationLiteral(
        const std::string& body,
        std::size_t& position,
        const char* literal)
    {
        const std::string value(literal);
        if (body.compare(
                position,
                value.size(),
                value) != 0)
        {
            return false;
        }
        position += value.size();
        return true;
    }

    static bool publicAccountMutationAuthorization(
        const std::string& body,
        std::string& permission,
        std::string& action)
    {
        std::size_t position = 0U;
        skipAccountMutationWhitespace(
            body,
            position);
        if (position >= body.size() ||
            body[position++] != '{')
        {
            return false;
        }

        skipAccountMutationWhitespace(
            body,
            position);
        std::string key;
        if (!parseAccountMutationJsonString(
                body,
                position,
                key))
        {
            return false;
        }

        skipAccountMutationWhitespace(
            body,
            position);
        if (position >= body.size() ||
            body[position++] != ':')
        {
            return false;
        }
        skipAccountMutationWhitespace(
            body,
            position);

        if (key == "displayName")
        {
            std::string displayName;
            if (!parseAccountMutationJsonString(
                    body,
                    position,
                    displayName))
            {
                return false;
            }
            permission = "accounts.modify";
            action = "accounts.modify";
        }
        else if (key == "active")
        {
            bool active = false;
            if (consumeAccountMutationLiteral(
                    body,
                    position,
                    "true"))
            {
                active = true;
            }
            else if (!consumeAccountMutationLiteral(
                         body,
                         position,
                         "false"))
            {
                return false;
            }

            permission = active
                ? "accounts.activate"
                : "accounts.deactivate";
            action = permission;
        }
        else
        {
            return false;
        }

        skipAccountMutationWhitespace(
            body,
            position);
        if (position >= body.size() ||
            body[position++] != '}')
        {
            return false;
        }
        skipAccountMutationWhitespace(
            body,
            position);
        return position == body.size();
    }

    static std::string jsonEscape(const std::string& value)
    {
        std::string escaped;
        escaped.reserve(value.size());
        for (const char character : value)
        {
            switch (character)
            {
                case '"': escaped += "\\\""; break;
                case '\\': escaped += "\\\\"; break;
                case '\b': escaped += "\\b"; break;
                case '\f': escaped += "\\f"; break;
                case '\n': escaped += "\\n"; break;
                case '\r': escaped += "\\r"; break;
                case '\t': escaped += "\\t"; break;
                default:
                    if (static_cast<unsigned char>(character) >= 0x20)
                        escaped.push_back(character);
                    break;
            }
        }
        return escaped;
    }

    static bool safeContextToken(const std::string& value)
    {
        if (value.empty() || value.size() > 128) return false;
        return std::all_of(value.begin(), value.end(),
            [](unsigned char character) {
                return std::isalnum(character) || character == '-' ||
                    character == '_' || character == '.' || character == ':';
            });
    }

    static std::string authenticationReason(const RequestSecurityContext& context)
    {
        if (context.authenticationState == AuthenticationState::Anonymous) return "authentication_required";
        if (context.authenticationState == AuthenticationState::Invalid) return "invalid_credentials";
        if (!context.actor.active || context.actor.actorId.empty()) return "actor_revoked";
        if (context.device.has_value() && !context.device->active) return "device_revoked";
        if (context.credential.has_value())
        {
            if (context.credential->revoked || !context.credential->active) return "credential_revoked";
            if (context.credential->expired) return "credential_expired";
        }
        if (context.session.has_value())
        {
            if (context.session->revoked || !context.session->active) return "session_revoked";
            if (context.session->expired) return "session_expired";
        }
        if (context.authenticationState == AuthenticationState::Expired) return "session_expired";
        if (context.authenticationState == AuthenticationState::Revoked) return "session_revoked";
        return "invalid_credentials";
    }

    static bool authenticationFailure(const AuthorizationDecision& decision)
    {
        return decision.reasonCode == "authentication_required" ||
            decision.reasonCode == "invalid_credentials" ||
            decision.reasonCode == "session_expired" ||
            decision.reasonCode == "session_revoked" ||
            decision.reasonCode == "credential_expired" ||
            decision.reasonCode == "credential_revoked" ||
            decision.reasonCode == "actor_revoked" ||
            decision.reasonCode == "device_revoked";
    }

    static std::string messageForReason(const std::string& reasonCode)
    {
        if (reasonCode == "authentication_required") return "Authentication is required";
        if (reasonCode == "invalid_credentials") return "The supplied credentials are invalid";
        if (reasonCode == "session_expired") return "The authenticated session has expired";
        if (reasonCode == "credential_expired") return "The authenticated credential has expired";
        if (reasonCode == "session_revoked" || reasonCode == "credential_revoked" ||
            reasonCode == "actor_revoked" || reasonCode == "device_revoked")
            return "The authenticated identity is no longer active";
        if (reasonCode == "backend_scope_denied") return "The actor is not permitted to mutate this backend";
        if (reasonCode == "permission_denied") return "The actor lacks the required permission";
        if (reasonCode == "role_read_only") return "The actor is read-only for this backend";
        if (reasonCode == "permission_grants_unavailable") return "Browser permission persistence is unavailable";
        if (reasonCode == "invalid_backend_scope") return "A valid backend scope is required";
        if (reasonCode == "csrf_validation_failed") return "A valid CSRF token is required";
        return "The request is not authorized";
    }

    static std::string nowUtc()
    {
        const std::time_t now = std::time(nullptr);
        std::tm utc{};
#if defined(_WIN32)
        gmtime_s(&utc, &now);
#else
        gmtime_r(&now, &utc);
#endif
        std::ostringstream output;
        output << std::put_time(&utc, "%Y-%m-%dT%H:%M:%SZ");
        return output.str();
    }

    std::string opaqueId(const std::string& prefix) const
    {
        const auto ticks = std::chrono::steady_clock::now().time_since_epoch().count();
        const unsigned long long sequence = idCounter_.fetch_add(1) + 1;
        std::ostringstream output;
        output << prefix << '-' << std::hex << static_cast<unsigned long long>(ticks)
               << '-' << sequence;
        return output.str();
    }

    RequestSecurityContext resolvePersistentIdentity(RequestSecurityContext context) const
    {
        if (persistentIdentityResolver_ != nullptr)
            context = persistentIdentityResolver_->resolve(std::move(context));
        return context;
    }

    AuthenticationResult authenticate(const HttpServerRequest& request) const
    {
        AuthenticationResult result;
        std::string requestId = headerValue(request, "X-Request-ID");
        if (!safeContextToken(requestId)) requestId = opaqueId("req");

        std::string correlationId = headerValue(request, "X-Correlation-ID");
        if (!correlationId.empty() && !safeContextToken(correlationId)) correlationId.clear();

        if (request.localOsdPeer) {
            if (localOsdIdentity_) {
                result.context=resolvePersistentIdentity(localOsdIdentity_());
                result.context.requestId=requestId;
                result.context.correlationId=correlationId;
            }
            return result;
        }

        if (deviceCredentialAuthenticator_ != nullptr &&
            DeviceCredentialAuthenticator::hasDeviceAuthorization(request.headers))
        {
            // Device credentials are a Public-v1 identity proof only. Never
            // silently grant access to legacy unversioned HTTP surfaces.
            const std::string path = requestPath(request.path);
            // These versioned first-party reads retain their legacy
            // authentication boundary; Device grants are not a substitute.
            if ((path != "/api/v1" && path.rfind("/api/v1/", 0U) != 0U) ||
                path == "/api/v1/browser/backends" ||
                path == "/api/v1/browser/events" ||
                path == "/api/v1/browser/epg/now-next" ||
                path == "/api/v1/browser/epg/now-next-artwork" ||
                path == "/api/v1/browser/epg/window" ||
                path == "/api/v1/browser/epg/channel-window" ||
                path == "/api/v1/browser/epg/metadata")
            {
                result.context.requestId = requestId;
                result.context.correlationId = correlationId;
                result.context.authenticationState =
                    AuthenticationState::Invalid;
                return result;
            }
            result.context = deviceCredentialAuthenticator_->authenticate(
                request.headers, requestId, correlationId);
            // No Browser Session may override a presented device credential.
            if (browserSessionAuthenticator_ != nullptr &&
                browserSessionAuthenticator_->hasSessionCookie(request.headers))
            {
                result.context.authenticationState = AuthenticationState::Invalid;
                return result;
            }
            if (result.context.authenticated())
            {
                result.context = resolvePersistentIdentity(std::move(result.context));
                result.deviceAuthenticated = result.context.authenticated();
            }
            return result;
        }

        if (browserSessionAuthenticator_ != nullptr &&
            browserSessionAuthenticator_->hasSessionCookie(request.headers))
        {
            result.browserSessionPresented = true;
            result.context = browserSessionAuthenticator_->authenticate(
                request.headers, requestId, correlationId);
            if (result.context.authenticated())
            {
                result.context = resolvePersistentIdentity(std::move(result.context));
                result.browserAuthenticated = result.context.authenticated();
            }
            return result;
        }

        result.context.requestId = requestId;
        result.context.correlationId = correlationId;

        if (managedBasicAuthenticator_ != nullptr)
        {
            RequestSecurityContext managedContext =
                managedBasicAuthenticator_->authenticate(
                    request.headers,
                    requestId,
                    correlationId);
            if (managedContext.authenticated())
            {
                result.context =
                    resolvePersistentIdentity(std::move(managedContext));
                return result;
            }
            if (managedContext.authenticationState !=
                AuthenticationState::Anonymous)
            {
                result.context = std::move(managedContext);
            }
        }
        return result;
    }

    SecurityGateDecision rejectAuthentication(SecurityGateDecision gate) const
    {
        AuthorizationDecision decision;
        decision.reasonCode = authenticationReason(gate.context);
        decision.action = "http.access";
        decision.permission = "authentication.access";
        decision.backendId = "*";
        return rejectWithAudit(
            gate, decision, 401, messageForReason(decision.reasonCode), "");
    }

    bool appendDecisionEvent(
        const RequestSecurityContext& context,
        const AuthorizationDecision& decision,
        const std::string& operationId) const
    {
        AccountabilityEvent event;
        event.eventId = opaqueId("audit");
        event.classes = decision.allowed ? "audit" : "audit,security";
        event.eventType = decision.allowed ? "authorization.allowed" : "authorization.denied";
        event.severity = decision.allowed ? "info" : "warning";
        event.occurredAt = nowUtc();
        event.actorId = context.actor.actorId.empty() ? "anonymous" : context.actor.actorId;
        event.actorType = actorTypeName(context.actor.type);
        event.deviceId = context.device ? context.device->deviceId : "";
        event.sessionId = context.session ? context.session->sessionId : "";
        event.authenticationState = authenticationStateName(context.authenticationState);
        event.permission = decision.permission;
        event.backendId = decision.backendId;
        event.operationId = operationId;
        event.requestId = context.requestId;
        event.correlationId = context.correlationId;
        event.action = decision.action;
        event.decision = decision.allowed ? "allowed" : "denied";
        event.reasonCode = decision.reasonCode;
        event.outcome = decision.allowed ? "dispatch_authorized" : "dispatch_denied";
        return accountabilityRepository_.append(event);
    }

    SecurityGateDecision rejectWithAudit(
        SecurityGateDecision gate,
        const AuthorizationDecision& decision,
        int statusCode,
        const std::string& message,
        const std::string& operationId,
        bool advertiseBasic = false) const
    {
        if (!appendDecisionEvent(gate.context, decision, operationId))
        {
            gate.rejection = errorResponse(
                503,
                "accountability_unavailable",
                "Security accountability persistence is unavailable",
                gate.context,
                false,
                gate.publicApiV1);
            return gate;
        }
        gate.rejection = errorResponse(
            statusCode,
            decision.reasonCode,
            message,
            gate.context,
            advertiseBasic,
            gate.publicApiV1);
        return gate;
    }

    static std::string publicProblemCode(
        int statusCode,
        const std::string& internalCode)
    {
        if (internalCode == "read_only_backend")
        {
            return "read_only_backend";
        }

        switch (statusCode)
        {
            case 400: return "invalid_request";
            case 401: return "unauthorized";
            case 403: return "forbidden";
            case 404: return "not_found";
            case 409: return "operation_conflict";
            case 410: return "not_found";
            case 412: return "revision_conflict";
            case 415: return "invalid_request";
            case 422: return "validation_error";
            case 428: return "precondition_required";
            case 429: return "rate_limited";
            case 502: return "upstream_error";
            case 503: return "service_unavailable";
            case 504: return "upstream_timeout";
            default: return "internal_error";
        }
    }

    HttpServerResponse errorResponse(
        int statusCode,
        const std::string& code,
        const std::string& message,
        const RequestSecurityContext& context,
        bool advertiseBasic = false,
        bool publicApiV1 = false) const
    {
        HttpServerResponse response;
        response.statusCode = statusCode;
        response.headers["Content-Type"] = publicApiV1
            ? PublicProblemDetails::contentType()
            : "application/json";
        response.headers["Cache-Control"] = "no-store";
        if (publicApiV1)
        {
            response.headers["X-Content-Type-Options"] = "nosniff";
        }
        if (advertiseBasic)
            response.headers["WWW-Authenticate"] = "Basic realm=\"VDR-Suite\", charset=\"UTF-8\"";

        if (publicApiV1)
        {
            PublicProblemDetails problem;
            problem.statusCode = statusCode;
            problem.code = publicProblemCode(
                statusCode,
                code);
            problem.detail = message;
            problem.requestId = context.requestId;
            problem.correlationId = context.correlationId;
            response.body = problem.serialize();
        }
        else
        {
            response.body =
                "{\"error\":{\"code\":\"" + jsonEscape(code) +
                "\",\"message\":\"" + jsonEscape(message) +
                "\",\"requestId\":\"" + jsonEscape(context.requestId) + "\"}}";
        }

        decorateResponse(context, response);
        return response;
    }

    AuthorizationService authorizationService_;
    AccountabilityEventRepository& accountabilityRepository_;
    const PersistentIdentityResolver* persistentIdentityResolver_;
    const ManagedBasicAuthenticator* managedBasicAuthenticator_;
    const BrowserSessionAuthenticator* browserSessionAuthenticator_;
    const DeviceCredentialAuthenticator* deviceCredentialAuthenticator_;
    std::function<RequestSecurityContext()> localOsdIdentity_;
    mutable std::atomic<unsigned long long> idCounter_{0};
};
