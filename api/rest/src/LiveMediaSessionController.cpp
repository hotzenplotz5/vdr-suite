#include "LiveMediaSessionController.h"

#include "BackendAgentLiveProviderRuntime.h"
#include "LiveMediaSessionRequestParser.h"
#include "LiveMediaSessionRuntime.h"
#include "MediaAccessCredentialHttp.h"
#include "MediaSessionIssuanceService.h"
#include "MediaSessionRepository.h"
#include "RecordingMediaSessionRequestParser.h"

#include <string>
#include <utility>

namespace
{
constexpr int MediaSessionLifetimeSeconds = 21600;
constexpr const char* NativeLiveProviderId = "suitebridge-native-live";
constexpr const char* IptvLiveProviderId = "iptv-http";
constexpr const char* PendingLiveProfileId = "live-stream-negotiating";

ApiResponse jsonError(int statusCode, const std::string& code)
{
    ApiResponse response;
    response.statusCode = statusCode;
    response.contentType = "application/json";
    response.headers["Cache-Control"] = "no-store";
    response.headers["X-Content-Type-Options"] = "nosniff";
    response.body = "{\"error\":{\"code\":\"" + code + "\"}}";
    return response;
}

std::string jsonEscape(const std::string& value)
{
    std::string result;
    result.reserve(value.size());
    for (unsigned char character : value) {
        if (character == '"') result += "\\\"";
        else if (character == '\\') result += "\\\\";
        else if (character >= 0x20U) result.push_back(static_cast<char>(character));
    }
    return result;
}

const char* codecName(MediaCodec codec)
{
    switch (codec) {
    case MediaCodec::H264: return "h264";
    case MediaCodec::H265: return "h265";
    case MediaCodec::Mpeg2Video: return "mpeg2video";
    case MediaCodec::Aac: return "aac";
    case MediaCodec::Ac3: return "ac3";
    case MediaCodec::Eac3: return "eac3";
    case MediaCodec::Dts: return "dts";
    case MediaCodec::MpegAudio: return "mpeg-audio";
    case MediaCodec::None: return "none";
    case MediaCodec::Vp8: case MediaCodec::Vp9: case MediaCodec::Av1:
    case MediaCodec::Opus: case MediaCodec::Vorbis:
    case MediaCodec::Unknown: return "unknown";
    }
    return "unknown";
}

const char* adaptationName(MediaAdaptationClass value)
{
    switch (value) {
    case MediaAdaptationClass::PassThrough: return "pass-through";
    case MediaAdaptationClass::Remux: return "remux";
    case MediaAdaptationClass::Transcode: return "transcode";
    }
    return "unknown";
}

ApiResponse stoppedResponse(const std::string& sessionId, bool publicBrowserIptv)
{
    ApiResponse response;
    response.statusCode = 200;
    response.contentType = "application/json";
    response.headers["Cache-Control"] = "no-store";
    response.headers["X-Content-Type-Options"] = "nosniff";
    const std::string expiredCookie = publicBrowserIptv
        ? MediaAccessCredentialHttp::expiredPublicV1SessionCookie(sessionId, "")
        : MediaAccessCredentialHttp::expiredSessionCookie(sessionId);
    if (!expiredCookie.empty()) response.headers["Set-Cookie"] = expiredCookie;
    response.body = "{\"mediaSession\":{\"id\":\"" + jsonEscape(sessionId) +
        "\",\"resourceKind\":\"live-channel\",\"state\":\"ended\"}}";
    return response;
}
}

LiveMediaSessionController::LiveMediaSessionController(
    MediaSessionRepository& mediaSessionRepository,
    MediaSessionIssuanceService& mediaSessionIssuanceService,
    vdrsuite::agent::BackendAgentLiveProviderRuntime& providerRuntime,
    std::string workspaceRoot)
    : mediaSessionRepository_(mediaSessionRepository),
      mediaSessionIssuanceService_(mediaSessionIssuanceService),
      providerRuntime_(providerRuntime),
      runtime_(std::make_unique<LiveMediaSessionRuntime>(
          mediaSessionRepository, providerRuntime, std::move(workspaceRoot)))
{
}

LiveMediaSessionController::~LiveMediaSessionController() = default;

std::size_t LiveMediaSessionController::reapInactiveSessions(int idleTimeoutSeconds) const
{
    return runtime_->reapInactive(idleTimeoutSeconds);
}

ApiResponse LiveMediaSessionController::handleRequest(
    const std::string& body,
    const std::string& actorId) const
{
    if (actorId.empty()) return jsonError(401, "media_actor_required");
    const auto stopRequest = RecordingMediaSessionRequestParser().parseStop(body);
    if (stopRequest.valid) return stopSession(body, actorId);
    if (stopRequest.reasonCode != "media_session_stop_not_requested")
        return jsonError(400, stopRequest.reasonCode.empty()
            ? "invalid_media_session_operation" : stopRequest.reasonCode);
    return createSession(body, actorId, nullptr);
}

ApiResponse LiveMediaSessionController::createDeviceSession(
    const std::string& body, const std::string& actorId,
    std::string& issuedSessionId) const
{
    issuedSessionId.clear();
    const auto request = LiveMediaSessionRequestParser().parse(body);
    if (!request.valid)
        return jsonError(400, request.reasonCode.empty()
            ? "invalid_live_media_session_request" : request.reasonCode);
    if (!request.replacesSessionId.empty())
        return jsonError(400, "device_live_replacement_not_supported");
    if (actorId.empty()) return jsonError(401, "media_actor_required");
    return createSession(body, actorId, &issuedSessionId);
}

ApiResponse LiveMediaSessionController::handleIptvRequest(
    const std::string& body, const std::string& actorId,
    const std::string& authorizedBackendId,
    const IptvLocatorResolver& resolve) const
{
    if (actorId.empty()) return jsonError(401, "media_actor_required");
    const auto stop = RecordingMediaSessionRequestParser().parseStop(body);
    if (stop.valid) {
        if (authorizedBackendId.empty() || stop.backendId != authorizedBackendId)
            return jsonError(403, "backend_scope_denied");
        return stopSession(body, actorId, true);
    }
    if (stop.reasonCode != "media_session_stop_not_requested")
        return jsonError(400, "invalid_media_session_operation");

    const auto request = LiveMediaSessionRequestParser().parse(body);
    if (!request.valid) return jsonError(400, "invalid_iptv_playback_request");
    if (authorizedBackendId.empty() || request.backendId != authorizedBackendId)
        return jsonError(403, "backend_scope_denied");
    const auto identity = vdrsuite::iptv::parsePlaybackIdentity(request.channelId);
    if (!identity) return jsonError(400, "invalid_iptv_playback_identity");
    if (!resolve) return jsonError(503, "iptv_stream_unavailable");
    const auto locator = resolve(authorizedBackendId, *identity);
    if (locator.status != 200) return jsonError(locator.status, locator.reason);
    if (locator.privateUrl.empty()) return jsonError(503, "iptv_stream_unavailable");
    return createPreparedSession(request, actorId, nullptr, locator.privateUrl, nullptr);
}

bool LiveMediaSessionController::usesIptvBrowserTransport(const std::string& sessionId) const
{
    return runtime_->ownsHttpInput(sessionId);
}

ApiResponse LiveMediaSessionController::stopSession(
    const std::string& body,
    const std::string& actorId, bool iptvOnly) const
{
    if (!LiveMediaSessionRequestParser::requestsLiveChannel(body))
        return jsonError(400, "invalid_live_resource_kind");
    const auto request = RecordingMediaSessionRequestParser().parseStop(body);
    if (!request.valid) return jsonError(400, request.reasonCode.empty()
        ? "invalid_live_media_session_stop_request" : request.reasonCode);
    const auto stored = mediaSessionRepository_.findSession(request.sessionId);
    if (!stored.has_value() || stored->backendId != request.backendId ||
        stored->resourceKind != "live-channel")
        return jsonError(404, "media_session_not_found");
    const bool iptv = vdrsuite::iptv::parsePlaybackIdentity(stored->resourceId).has_value();
    if (iptvOnly && !iptv) return jsonError(404, "media_session_not_found");
    if (stored->actorId != actorId) return jsonError(403, "media_session_not_owned");
    if (stored->state == "ended" || stored->state == "failed")
        return stoppedResponse(request.sessionId, iptv);
    if (!runtime_->stop(request.sessionId, "client_closed")) {
        mediaSessionRepository_.endBundle(request.sessionId, "client_stop_runtime_unavailable");
        return jsonError(503, "media_session_stop_failed");
    }
    return stoppedResponse(request.sessionId, iptv);
}

ApiResponse LiveMediaSessionController::createSession(
    const std::string& body,
    const std::string& actorId,
    std::string* deviceSessionId) const
{
    const auto request = LiveMediaSessionRequestParser().parse(body);
    if (!request.valid) return jsonError(400, request.reasonCode.empty()
        ? "invalid_live_media_session_request" : request.reasonCode);

    // Validate B completely through authority/fences before touching A. This
    // does not tune or attach a receiver.
    // Only the Device entry point supplies an output session ID. Browser
    // playback must never switch the physical VDR, even on legacy bridges.
    using Mode = vdrsuite::agent::SuiteBridgeLiveOpenMode;
    const auto preparation = providerRuntime_.prepare(request.backendId, request.channelId,
        deviceSessionId ? Mode::LocalView : Mode::Independent);
    if (!preparation.valid) return jsonError(503, preparation.reasonCode.empty()
        ? "live_provider_authority_unavailable" : preparation.reasonCode);
    return createPreparedSession(request, actorId, &preparation, "", deviceSessionId);
}

ApiResponse LiveMediaSessionController::createPreparedSession(
    const LiveMediaSessionRequest& request, const std::string& actorId,
    const vdrsuite::agent::BackendAgentLiveProviderPreparation* preparation,
    const std::string& privateIptvLocator, std::string* deviceSessionId) const
{
    const bool iptv = preparation == nullptr;
    if (!request.replacesSessionId.empty()) {
        const auto replaced = mediaSessionRepository_.findSession(request.replacesSessionId);
        if (!replaced.has_value() || replaced->backendId != request.backendId ||
            replaced->resourceKind != "live-channel")
            return jsonError(404, "replaced_live_session_not_found");
        if (replaced->actorId != actorId)
            return jsonError(403, "replaced_live_session_not_owned");
        if (replaced->state != "ended" && replaced->state != "failed" &&
            !runtime_->stop(request.replacesSessionId, "channel_replaced"))
            return jsonError(503, "replaced_live_session_stop_failed");
    }

    MediaSessionIssuanceRequest issuanceRequest;
    issuanceRequest.actorId = actorId;
    issuanceRequest.backendId = request.backendId;
    issuanceRequest.resourceKind = "live-channel";
    issuanceRequest.resourceId = request.channelId;
    issuanceRequest.presentationProfileId = PendingLiveProfileId;
    issuanceRequest.providerId = iptv ? IptvLiveProviderId : NativeLiveProviderId;
    issuanceRequest.lifetimeSeconds = MediaSessionLifetimeSeconds;
    auto issuance = mediaSessionIssuanceService_.issue(issuanceRequest);
    if (!issuance.issued) return jsonError(503, issuance.reasonCode.empty()
        ? "media_session_issue_failed" : issuance.reasonCode);

    const std::string cookie = deviceSessionId || iptv
        ? MediaAccessCredentialHttp::publicV1SessionCookie(
            issuance.session.sessionId, issuance.session.accessCredential,
            MediaSessionLifetimeSeconds, deviceSessionId ? "/vdr-suite" : "")
        : MediaAccessCredentialHttp::sessionCookie(
            issuance.session.sessionId, issuance.session.accessCredential,
            MediaSessionLifetimeSeconds);
    if (cookie.empty()) {
        mediaSessionRepository_.endBundle(
            issuance.session.sessionId, "credential_transport_failed");
        issuance.session.clearSecret();
        return jsonError(500, "media_access_credential_transport_failed");
    }

    const auto provision = iptv
        ? runtime_->provisionHttpStream(
            issuance.session.sessionId, issuance.session.workspaceId,
            issuance.session.leaseId, issuance.session.grantId,
            request.backendId, privateIptvLocator, request.capabilities, request.preferredHlsHeight)
        : runtime_->provisionStream(
            issuance.session.sessionId, issuance.session.workspaceId,
            issuance.session.leaseId, issuance.session.grantId,
            *preparation, request.capabilities);
    if (!provision.ready) {
        issuance.session.clearSecret();
        return jsonError(503, provision.reasonCode.empty()
            ? "live_media_stream_provision_failed" : provision.reasonCode);
    }

    if (provision.presentation.profileId.empty() ||
        !mediaSessionRepository_.updateProvisioningPresentationProfile(
            issuance.session.sessionId, provision.presentation.profileId)) {
        runtime_->stop(issuance.session.sessionId, "presentation_profile_persistence_failed");
        issuance.session.clearSecret();
        return jsonError(503, "presentation_profile_persistence_failed");
    }
    if (!mediaSessionRepository_.activateBundle(issuance.session.sessionId)) {
        runtime_->stop(issuance.session.sessionId, "media_session_activation_failed");
        issuance.session.clearSecret();
        return jsonError(503, "media_session_activation_failed");
    }

    const MediaVideoStreamDescriptor* video = provision.source.videoStreams.empty()
        ? nullptr : &provision.source.videoStreams.front();
    const MediaAudioStreamDescriptor* audio = provision.source.audioStreams.empty()
        ? nullptr : &provision.source.audioStreams.front();

    ApiResponse response;
    response.statusCode = 201;
    response.contentType = "application/json";
    response.headers["Cache-Control"] = "no-store";
    response.headers["X-Content-Type-Options"] = "nosniff";
    response.headers["Set-Cookie"] = cookie;
    response.body =
        "{\"mediaSession\":{"
        "\"id\":\"" + jsonEscape(issuance.session.sessionId) + "\"," +
        "\"resourceKind\":\"live-channel\"," +
        "\"state\":\"ready\"," +
        "\"backendId\":\"" + jsonEscape(request.backendId) + "\"," +
        "\"channelId\":\"" + jsonEscape(request.channelId) + "\"," +
        "\"presentationProfileId\":\"" + jsonEscape(provision.presentation.profileId) + "\"," +
        "\"adaptation\":\"" + adaptationName(provision.presentation.adaptationClass) + "\"," +
        "\"videoCodec\":\"" + (video == nullptr ? std::string("none") : codecName(video->codec)) + "\"," +
        "\"audioCodec\":\"" + (audio == nullptr ? std::string("none") : codecName(audio->codec)) + "\"," +
        "\"width\":" + std::to_string(video == nullptr ? 0 : video->width) + "," +
        "\"height\":" + std::to_string(video == nullptr ? 0 : video->height) + "," +
        "\"interlaced\":" + std::string(video != nullptr && video->interlaced ? "true" : "false") + "," +
        "\"mediaPath\":\"" + std::string(deviceSessionId
            ? "/vdr-suite/api/v1/media/sessions/"
            : (iptv ? "/api/v1/media/sessions/" : "/api/media/sessions/")) +
            jsonEscape(issuance.session.sessionId) + "/live/stream.mp4\"," +
        "\"expiresAt\":\"" + jsonEscape(issuance.session.expiresAt) + "\"}}";
    if (deviceSessionId) *deviceSessionId = issuance.session.sessionId;
    issuance.session.clearSecret();
    return response;
}
