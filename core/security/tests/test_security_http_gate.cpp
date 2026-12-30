#include "SecurityHttpGateBrowserTestFixture.h"

#include "AccountabilityEventRepository.h"
#include "BrowserSessionAuthenticator.h"
#include "Database.h"
#include "SecurityHttpGate.h"
#include "SecurityPermissionGrantRepository.h"

#include <cassert>
#include <string>

namespace
{
HttpServerRequest getRequest()
{
    HttpServerRequest request;
    request.method = "GET";
    request.path = "/api/backends";
    return request;
}

HttpServerRequest publicV1GetRequest()
{
    HttpServerRequest request;
    request.method = "GET";
    request.path = "/api/v1";
    request.headers["X-Request-ID"] =
        "phase69b-public-security-request";
    request.headers["X-Correlation-ID"] =
        "phase69b-public-security-correlation";
    return request;
}

HttpServerRequest publicOperationGetRequest()
{
    HttpServerRequest request;
    request.method = "GET";
    request.path = "/api/v1/operations/operation-security-1";
    request.headers["X-Request-ID"] =
        "phase69c-operation-security-request";
    return request;
}

SecurityConfiguration enforcedConfiguration()
{
    return SecurityConfiguration{};
}

void setLiveChannelBody(HttpServerRequest& request, const std::string& backendId)
{
    request.body =
        "{\"backendId\":\"" + backendId +
        "\",\"resourceKind\":\"live-channel\""
        ",\"operationId\":\"phase65-live-security-test\"}";
}
}

int main()
{
    SecurityHttpGateBrowserTestFixture fixture;

    // Native identity is supplied only by the kernel-verified local transport,
    // and uses the existing persisted actor and grant lifecycle.
    assert(fixture.grantRepository.ensureGrant(fixture.actorId,"recordings.view","default"));
    assert(fixture.grantRepository.ensureGrant(fixture.actorId,"epg.view","default"));
    SecurityHttpGate localGate(enforcedConfiguration(),fixture.accountabilityRepository,
        &fixture.identityResolver,nullptr,&fixture.browserAuthenticator,nullptr,[&] {
            RequestSecurityContext context;
            context.authenticationState=AuthenticationState::Authenticated;
            context.actor.actorId=fixture.actorId;
            const auto grants=fixture.grantRepository.findActiveGrantsForActor(fixture.actorId);
            context.grants=grants.grants;
            context.permissionGrantResolution=grants.available
                ?PermissionGrantResolutionState::Resolved:PermissionGrantResolutionState::Unavailable;
            return context;
        });
    auto local=getRequest();
    local.path="/api/search?backend=default&query=Will%20Smith";
    local.headers["X-Local-OSD-Peer"]="true";
    assert(!localGate.evaluate(local).allowed);
    local.localOsdPeer=true;
    auto localRead=localGate.evaluate(local);
    assert(localRead.allowed && localRead.context.actor.actorId==fixture.actorId);
    assert(!localRead.browserAuthenticated && !localRead.deviceAuthenticated);
    local.path="/api/search?backend=secondary&query=Will%20Smith";
    assert(!localGate.evaluate(local).allowed);
    assert(fixture.grantRepository.revokeGrant(fixture.actorId,"recordings.view","default"));
    assert(fixture.grantRepository.revokeGrant(fixture.actorId,"epg.view","default"));

    // The gallery uses the existing backend-scoped media read permission.
    // Neither a source ID nor knowledge of a photo URL bypasses it.
    assert(fixture.grantRepository.ensureGrant(fixture.actorId,"recordings.view","default"));
    for (const std::string endpoint : {"library","browse","photo","preview"}) {
        HttpServerRequest picture = getRequest();
        picture.path = "/api/v1/addons/image/" + endpoint + "?backendId=default";
        if (endpoint != "library") picture.path += "&sourceId=pictures&path=Urlaub.jpg";
        const auto anon = fixture.gate.evaluate(picture);
        assert(!anon.allowed && anon.rejection.statusCode == 401);
        fixture.addBrowserAuthentication(picture);
        const auto allowed = fixture.gate.evaluate(picture);
        assert(allowed.allowed && allowed.authorizationDecision.permission == "recordings.view");
        assert(allowed.authorizationDecision.backendId == "default");
        const auto valid = picture.path;
        picture.path = valid + "&backendId=default";
        assert(fixture.gate.evaluate(picture).rejection.statusCode == 400);
        picture.path = valid;
        picture.path.replace(picture.path.find("backendId=default"),17,"backendId=secondary");
        assert(fixture.gate.evaluate(picture).rejection.statusCode == 403);
    }
    assert(fixture.grantRepository.revokeGrant(fixture.actorId,"recordings.view","default"));
    auto galleryRead = getRequest();
    galleryRead.path = "/api/v1/addons/image/library?backendId=default";
    fixture.addBrowserAuthentication(galleryRead);
    assert(fixture.gate.evaluate(galleryRead).rejection.statusCode == 403);

    // Music reuses the established add-on read admission. No new grants.
    assert(fixture.grantRepository.ensureGrant(fixture.actorId,"recordings.view","default"));
    for (const std::string endpoint : {"capabilities","playback","tracks","artists","albums","genres","playlists","artwork","queue","lyrics","history"}) {
        auto music=getRequest();
        music.path="/api/v1/addons/music/"+endpoint+"?backendId=default";
        assert(fixture.gate.evaluate(music).rejection.statusCode==401);
        fixture.addBrowserAuthentication(music);
        const auto permitted=fixture.gate.evaluate(music);
        assert(permitted.allowed && permitted.authorizationDecision.backendId=="default" &&
               permitted.authorizationDecision.permission=="recordings.view");
        const auto original=music.path;
        music.path=original+"&backendId=default";
        assert(fixture.gate.evaluate(music).rejection.statusCode==400);
        music.path="/api/v1/addons/music/"+endpoint+"?backendId=secondary";
        assert(fixture.gate.evaluate(music).rejection.statusCode==403);
    }
    assert(fixture.grantRepository.revokeGrant(fixture.actorId,"recordings.view","default"));
    auto deniedMusic=getRequest();
    deniedMusic.path="/api/v1/addons/music/playback?backendId=default";
    fixture.addBrowserAuthentication(deniedMusic);
    assert(fixture.gate.evaluate(deniedMusic).rejection.statusCode==403);

    // Native music mutations reuse existing remote.control and Browser CSRF.
    assert(fixture.grantRepository.ensureGrant(fixture.actorId,"recordings.view","default"));
    for (const std::string endpoint : {"control","play","edit","scan"}) {
        auto music=getRequest(); music.method="POST";
        music.path="/api/v1/addons/music/"+endpoint+"?backendId=default";
        music.body=R"({"action":"pause"})";
        assert(fixture.gate.evaluate(music).rejection.statusCode==401);
        fixture.addBrowserAuthentication(music,true);
        assert(fixture.gate.evaluate(music).rejection.statusCode==403);
        assert(fixture.grantRepository.ensureGrant(fixture.actorId,"remote.control","default"));
        const auto permitted=fixture.gate.evaluate(music);
        assert(permitted.allowed && permitted.protectedMutation &&
               permitted.authorizationDecision.backendId=="default" &&
               permitted.authorizationDecision.permission=="remote.control");
        const auto original=music.path;
        music.path=original+"&backendId=default";
        assert(fixture.gate.evaluate(music).rejection.statusCode==400);
        music.path="/api/v1/addons/music/"+endpoint+"?backendId=secondary";
        assert(fixture.gate.evaluate(music).rejection.statusCode==403);
        music.path=original; music.headers.erase("X-CSRF-Token");
        assert(fixture.gate.evaluate(music).rejection.statusCode==403);
        assert(fixture.grantRepository.revokeGrant(fixture.actorId,"remote.control","default"));
    }
    assert(fixture.grantRepository.revokeGrant(fixture.actorId,"recordings.view","default"));

    for(const std::string endpoint : {"import","guide-publish","dvb-guide-preview","dvb-guide-publish"}) {
        auto request=fixture.mutationRequest("/api/v1/addons/iptv/"+endpoint,"default");
        assert(!fixture.gate.evaluate(request).allowed);
        fixture.addBrowserAuthentication(request,true);
        assert(fixture.gate.evaluate(request).rejection.statusCode==403);
        assert(fixture.grantRepository.ensureGrant(fixture.actorId,"role.admin","*"));
        if(endpoint.rfind("dvb-guide-",0)==0)
            request.body+="\n{\"operationId\":\"PRIVATE-UPLOADED-CONTENT\"}";
        const auto admitted=fixture.gate.evaluate(request);
        assert(admitted.allowed&&admitted.authorizationDecision.permission=="role.admin");
        if(endpoint.rfind("dvb-guide-",0)==0)assert(admitted.operationId.empty());
        request.headers.erase("X-CSRF-Token");
        assert(fixture.gate.evaluate(request).rejection.statusCode==403);
        assert(fixture.grantRepository.revokeGrant(fixture.actorId,"role.admin","*"));
    }
    // Existing admin/CSRF rules, not a new gallery-specific role.
    for (const std::string endpoint : {"activation","sources"}) {
        const auto path = "/api/v1/addons/image/" + endpoint;
        auto read = getRequest();
        read.path = path + "?backendId=default";
        fixture.addBrowserAuthentication(read);
        assert(fixture.gate.evaluate(read).rejection.statusCode == 403);
        auto mutation = fixture.mutationRequest(path,"default");
        fixture.addBrowserAuthentication(mutation,true);
        assert(fixture.gate.evaluate(mutation).rejection.statusCode == 403);
        assert(fixture.grantRepository.ensureGrant(fixture.actorId,"role.admin","*"));
        assert(fixture.gate.evaluate(read).allowed);
        assert(fixture.gate.evaluate(mutation).allowed);
        mutation.headers.erase("X-CSRF-Token");
        assert(fixture.gate.evaluate(mutation).rejection.statusCode == 403);
        assert(fixture.grantRepository.revokeGrant(fixture.actorId,"role.admin","*"));
    }
    for (const std::string endpoint : {"activation"}) {
        const auto path = "/api/v1/addons/music/" + endpoint;
        auto read = getRequest();
        read.path = path + "?backendId=default";
        fixture.addBrowserAuthentication(read);
        assert(fixture.gate.evaluate(read).rejection.statusCode == 403);
        auto mutation = fixture.mutationRequest(path,"default");
        fixture.addBrowserAuthentication(mutation,true);
        assert(fixture.gate.evaluate(mutation).rejection.statusCode == 403);
        assert(fixture.grantRepository.ensureGrant(fixture.actorId,"role.admin","*"));
        assert(fixture.gate.evaluate(read).allowed);
        assert(fixture.gate.evaluate(mutation).allowed);
        mutation.headers.erase("X-CSRF-Token");
        assert(fixture.gate.evaluate(mutation).rejection.statusCode == 403);
        assert(fixture.grantRepository.revokeGrant(fixture.actorId,"role.admin","*"));
    }

    const SecurityGateDecision anonymous =
        fixture.gate.evaluate(getRequest());
    assert(!anonymous.allowed);
    assert(!anonymous.context.authenticated());
    assert(anonymous.rejection.statusCode == 401);
    assert(anonymous.rejection.body.find(
        "authentication_required") != std::string::npos);
    assert(anonymous.rejection.headers.find(
        "WWW-Authenticate") ==
        anonymous.rejection.headers.end());

    const char* privateLegacyReads[] = {
        "/api/vdr/live",
        "/api/vdr/channels?backend=default",
        "/api/backends",
        "/api/recordings"
    };
    for (const char* path : privateLegacyReads)
    {
        HttpServerRequest request = getRequest();
        request.path = path;
        const SecurityGateDecision decision =
            fixture.gate.evaluate(request);
        assert(!decision.allowed);
        assert(decision.rejection.statusCode == 401);
        assert(decision.rejection.body.find(
            "authentication_required") != std::string::npos);
        assert(decision.rejection.headers.find(
            "WWW-Authenticate") ==
            decision.rejection.headers.end());
    }

    HttpServerRequest browserSessionCurrent = getRequest();
    browserSessionCurrent.path =
        "/api/security/browser-sessions/current";
    const SecurityGateDecision anonymousSessionRecovery =
        fixture.gate.evaluate(browserSessionCurrent);
    assert(anonymousSessionRecovery.allowed);
    assert(!anonymousSessionRecovery.context.authenticated());

    const SecurityGateDecision publicAnonymous =
        fixture.gate.evaluate(publicV1GetRequest());
    assert(publicAnonymous.allowed);
    assert(publicAnonymous.publicApiV1);
    assert(!publicAnonymous.context.authenticated());

    HttpServerRequest retiredLegacyGet = getRequest();
    fixture.addRetiredLegacyAuthentication(retiredLegacyGet);

    const SecurityGateDecision retiredLegacyRead =
        fixture.gate.evaluate(retiredLegacyGet);
    assert(!retiredLegacyRead.allowed);
    assert(!retiredLegacyRead.context.authenticated());
    assert(retiredLegacyRead.rejection.statusCode == 401);
    assert(retiredLegacyRead.rejection.headers.find(
        "WWW-Authenticate") ==
        retiredLegacyRead.rejection.headers.end());

    HttpServerRequest browserPreferred = getRequest();
    fixture.addBrowserAuthentication(browserPreferred);
    browserPreferred.headers["Authorization"] =
        "Basic invalid-fallback";

    const SecurityGateDecision browserAllowed =
        fixture.gate.evaluate(browserPreferred);
    assert(browserAllowed.allowed);
    assert(browserAllowed.browserSessionPresented);
    assert(browserAllowed.browserAuthenticated);
    assert(browserAllowed.context.actor.actorId ==
        fixture.actorId);

    HttpServerRequest invalidBrowser = getRequest();
    invalidBrowser.headers["Cookie"] =
        "vdr_suite_session=" + fixture.tokenId +
        ".invalid-session-secret";
    fixture.addRetiredLegacyAuthentication(invalidBrowser);

    const SecurityGateDecision invalidBrowserDecision =
        fixture.gate.evaluate(invalidBrowser);
    assert(!invalidBrowserDecision.allowed);
    assert(invalidBrowserDecision.browserSessionPresented);
    assert(invalidBrowserDecision.rejection.statusCode == 401);
    assert(invalidBrowserDecision.rejection.headers.find(
        "WWW-Authenticate") ==
        invalidBrowserDecision.rejection.headers.end());

    HttpServerRequest invalidPublicBrowser =
        publicV1GetRequest();
    invalidPublicBrowser.headers["Cookie"] =
        "vdr_suite_session=" + fixture.tokenId +
        ".invalid-session-secret";

    const SecurityGateDecision invalidPublicBrowserDecision =
        fixture.gate.evaluate(invalidPublicBrowser);
    assert(!invalidPublicBrowserDecision.allowed);
    assert(invalidPublicBrowserDecision.publicApiV1);
    assert(invalidPublicBrowserDecision.browserSessionPresented);
    assert(invalidPublicBrowserDecision.rejection.statusCode == 401);
    assert(invalidPublicBrowserDecision.rejection.headers.at("Content-Type") ==
        "application/problem+json");
    assert(invalidPublicBrowserDecision.rejection.body.find(
        "\"code\":\"unauthorized\"") !=
        std::string::npos);
    assert(invalidPublicBrowserDecision.rejection.body.find(
        "invalid_credentials") ==
        std::string::npos);

    Database closedGrantDatabase;
    SecurityPermissionGrantRepository unavailableGrants(
        closedGrantDatabase);
    BrowserSessionAuthenticator unavailableBrowserAuthenticator(
        fixture.browserRepository,
        unavailableGrants);
    SecurityHttpGate unavailableGrantGate(
        SecurityHttpGateBrowserTestFixture::configuration(),
        fixture.accountabilityRepository,
        &fixture.identityResolver,
        nullptr,
        &unavailableBrowserAuthenticator);

    HttpServerRequest unavailableGrantRequest = getRequest();
    fixture.addBrowserAuthentication(
        unavailableGrantRequest);

    const SecurityGateDecision unavailableGrantDecision =
        unavailableGrantGate.evaluate(
            unavailableGrantRequest);
    assert(!unavailableGrantDecision.allowed);
    assert(
        unavailableGrantDecision.rejection.statusCode ==
        503);
    assert(unavailableGrantDecision.rejection.body.find(
        "permission_grants_unavailable") !=
        std::string::npos);

    HttpServerRequest missingCsrf =
        fixture.mutationRequest(
            "/api/vdr/remote/actions",
            "default");
    fixture.addBrowserAuthentication(missingCsrf);

    const SecurityGateDecision missingCsrfDecision =
        fixture.gate.evaluate(missingCsrf);
    assert(!missingCsrfDecision.allowed);
    assert(missingCsrfDecision.protectedMutation);
    assert(missingCsrfDecision.rejection.statusCode == 403);
    assert(missingCsrfDecision.rejection.body.find(
        "csrf_validation_failed") !=
        std::string::npos);

    HttpServerRequest anonymousPlayback =
        fixture.mutationRequest(
            "/api/media/sessions",
            "default");

    const SecurityGateDecision anonymousPlaybackDecision =
        fixture.gate.evaluate(anonymousPlayback);
    assert(!anonymousPlaybackDecision.allowed);
    assert(anonymousPlaybackDecision.rejection.statusCode == 401);
    assert(anonymousPlaybackDecision.rejection.body.find(
        "authentication_required") !=
        std::string::npos);
    assert(anonymousPlaybackDecision.rejection.headers.find(
        "WWW-Authenticate") ==
        anonymousPlaybackDecision.rejection.headers.end());

    HttpServerRequest playbackMissingCsrf =
        fixture.mutationRequest(
            "/api/media/sessions",
            "default");
    fixture.addBrowserAuthentication(playbackMissingCsrf);

    const SecurityGateDecision playbackMissingCsrfDecision =
        fixture.gate.evaluate(playbackMissingCsrf);
    assert(!playbackMissingCsrfDecision.allowed);
    assert(!playbackMissingCsrfDecision.protectedMutation);
    assert(playbackMissingCsrfDecision.rejection.statusCode == 403);
    assert(playbackMissingCsrfDecision.rejection.body.find(
        "csrf_validation_failed") !=
        std::string::npos);

    assert(fixture.grantRepository.ensureGrant(
        fixture.actorId,
        "media.recording.play",
        "default"));

    HttpServerRequest playback =
        fixture.mutationRequest(
            "/api/media/sessions",
            "default");
    fixture.addBrowserAuthentication(playback, true);

    const SecurityGateDecision playbackAllowed =
        fixture.gate.evaluate(playback);
    assert(playbackAllowed.allowed);
    assert(!playbackAllowed.protectedMutation);
    assert(playbackAllowed.authorizationDecision.allowed);
    assert(playbackAllowed.authorizationDecision.permission ==
        "media.recording.play");
    assert(playbackAllowed.authorizationDecision.backendId ==
        "default");
    assert(playbackAllowed.authorizationDecision.action ==
        "media.recording.play");
    assert(!fixture.gate.appendProtectedMutationOutcome(
        playbackAllowed,
        201));

    // Versioned Browser CREATE has precisely the existing playback grant
    // and Browser CSRF boundary, not the Device-only control-plane policy.
    auto publicBrowserPlayback = fixture.mutationRequest(
        "/api/v1/browser/recording-playback-sessions", "default");
    assert(fixture.gate.evaluate(publicBrowserPlayback).rejection.statusCode == 401);
    fixture.addBrowserAuthentication(publicBrowserPlayback);
    assert(fixture.gate.evaluate(publicBrowserPlayback).rejection.statusCode == 403);
    fixture.addBrowserAuthentication(publicBrowserPlayback, true);
    const auto publicPlaybackAllowed = fixture.gate.evaluate(publicBrowserPlayback);
    assert(publicPlaybackAllowed.allowed && publicPlaybackAllowed.publicApiV1);
    assert(!publicPlaybackAllowed.protectedMutation);
    assert(publicPlaybackAllowed.authorizationDecision.permission == "media.recording.play");
    assert(publicPlaybackAllowed.authorizationDecision.backendId == "default");
    auto publicWrongScope = fixture.mutationRequest(
        "/api/v1/browser/recording-playback-sessions", "house-b");
    fixture.addBrowserAuthentication(publicWrongScope, true);
    assert(fixture.gate.evaluate(publicWrongScope).rejection.statusCode == 403);

    // The control plane keeps the same Browser/CSRF/backend grant boundary.
    auto publicControl = fixture.mutationRequest(
        "/api/v1/browser/recording-playback-sessions/control", "default");
    publicControl.body = R"json({"backendId":"default","sessionId":"mediasess_fixture","operation":"stop"})json";
    assert(fixture.gate.evaluate(publicControl).rejection.statusCode == 401);
    fixture.addBrowserAuthentication(publicControl);
    assert(fixture.gate.evaluate(publicControl).rejection.statusCode == 403);
    fixture.addBrowserAuthentication(publicControl, true);
    const auto publicControlAllowed = fixture.gate.evaluate(publicControl);
    assert(publicControlAllowed.allowed && publicControlAllowed.publicApiV1);
    assert(!publicControlAllowed.protectedMutation);
    assert(publicControlAllowed.authorizationDecision.permission == "media.recording.play");
    assert(publicControlAllowed.authorizationDecision.backendId == "default");
    auto publicControlWrongScope = fixture.mutationRequest(
        "/api/v1/browser/recording-playback-sessions/control", "house-b");
    publicControlWrongScope.body = R"json({"backendId":"house-b","sessionId":"mediasess_fixture","operation":"seek","positionSeconds":1})json";
    fixture.addBrowserAuthentication(publicControlWrongScope, true);
    assert(fixture.gate.evaluate(publicControlWrongScope).rejection.statusCode == 403);

    for (const auto* historyPath : {"/api/v1/browser/recording-playback-sessions/progress",
            "/api/v1/browser/recording-playback-sessions/activity"}) {
        auto history = fixture.mutationRequest(historyPath, "default");
        assert(fixture.gate.evaluate(history).rejection.statusCode == 401);
        fixture.addBrowserAuthentication(history);
        assert(fixture.gate.evaluate(history).rejection.statusCode == 403);
        fixture.addBrowserAuthentication(history, true);
        const auto allowed = fixture.gate.evaluate(history);
        assert(allowed.allowed && allowed.publicApiV1 && !allowed.protectedMutation);
        assert(allowed.authorizationDecision.permission == "media.recording.play");
        assert(allowed.authorizationDecision.backendId == "default");
        auto wrong = fixture.mutationRequest(historyPath, "house-b");
        fixture.addBrowserAuthentication(wrong, true);
        assert(fixture.gate.evaluate(wrong).rejection.statusCode == 403);
    }

    HttpServerRequest livePlaybackWithoutGrant =
        fixture.mutationRequest(
            "/api/media/sessions",
            "default");
    setLiveChannelBody(livePlaybackWithoutGrant, "default");
    fixture.addBrowserAuthentication(livePlaybackWithoutGrant, true);

    const SecurityGateDecision livePlaybackWithoutGrantDecision =
        fixture.gate.evaluate(livePlaybackWithoutGrant);
    assert(!livePlaybackWithoutGrantDecision.allowed);
    assert(!livePlaybackWithoutGrantDecision.protectedMutation);
    assert(livePlaybackWithoutGrantDecision.rejection.statusCode == 403);
    assert(livePlaybackWithoutGrantDecision.rejection.body.find(
        "permission_denied") != std::string::npos);

    const std::string iptvPath = "/api/v1/addons/iptv/playback-sessions";
    auto iptvNoAuth = fixture.mutationRequest(iptvPath, "default");
    setLiveChannelBody(iptvNoAuth, "default");
    assert(fixture.gate.evaluate(iptvNoAuth).rejection.statusCode == 401);
    auto iptvNoGrant = iptvNoAuth;
    fixture.addBrowserAuthentication(iptvNoGrant, true);
    assert(fixture.gate.evaluate(iptvNoGrant).rejection.statusCode == 403);

    assert(fixture.grantRepository.ensureGrant(
        fixture.actorId,
        "media.live.play",
        "default"));

    const auto iptvAllowed = fixture.gate.evaluate(iptvNoGrant);
    assert(iptvAllowed.allowed && !iptvAllowed.protectedMutation);
    assert(iptvAllowed.authorizationDecision.permission == "media.live.play");
    auto iptvNoCsrf = iptvNoAuth;
    fixture.addBrowserAuthentication(iptvNoCsrf, false);
    assert(fixture.gate.evaluate(iptvNoCsrf).rejection.statusCode == 403);
    auto iptvWrongBackend = fixture.mutationRequest(iptvPath, "house-b");
    setLiveChannelBody(iptvWrongBackend, "house-b");
    fixture.addBrowserAuthentication(iptvWrongBackend, true);
    assert(fixture.gate.evaluate(iptvWrongBackend).rejection.statusCode == 403);

    HttpServerRequest livePlayback =
        fixture.mutationRequest(
            "/api/media/sessions",
            "default");
    setLiveChannelBody(livePlayback, "default");
    fixture.addBrowserAuthentication(livePlayback, true);

    const SecurityGateDecision livePlaybackAllowed =
        fixture.gate.evaluate(livePlayback);
    assert(livePlaybackAllowed.allowed);
    assert(!livePlaybackAllowed.protectedMutation);
    assert(livePlaybackAllowed.authorizationDecision.allowed);
    assert(livePlaybackAllowed.authorizationDecision.permission ==
        "media.live.play");
    assert(livePlaybackAllowed.authorizationDecision.backendId ==
        "default");
    assert(livePlaybackAllowed.authorizationDecision.action ==
        "media.live.play");

    HttpServerRequest playbackWrongScope =
        fixture.mutationRequest(
            "/api/media/sessions",
            "house-b");
    fixture.addBrowserAuthentication(playbackWrongScope, true);

    const SecurityGateDecision playbackWrongScopeDecision =
        fixture.gate.evaluate(playbackWrongScope);
    assert(!playbackWrongScopeDecision.allowed);
    assert(!playbackWrongScopeDecision.protectedMutation);
    assert(playbackWrongScopeDecision.rejection.statusCode == 403);
    assert(playbackWrongScopeDecision.rejection.body.find(
        "backend_scope_denied") !=
        std::string::npos);

    HttpServerRequest playbackMissingBackend =
        fixture.mutationRequest(
            "/api/media/sessions",
            "",
            false);
    fixture.addBrowserAuthentication(playbackMissingBackend, true);

    const SecurityGateDecision playbackMissingBackendDecision =
        fixture.gate.evaluate(playbackMissingBackend);
    assert(!playbackMissingBackendDecision.allowed);
    assert(!playbackMissingBackendDecision.protectedMutation);
    assert(playbackMissingBackendDecision.rejection.statusCode == 400);
    assert(playbackMissingBackendDecision.rejection.body.find(
        "invalid_backend_scope") !=
        std::string::npos);

    HttpServerRequest missingPermission =
        fixture.mutationRequest(
            "/api/vdr/remote/actions",
            "default");
    fixture.addBrowserAuthentication(
        missingPermission,
        true);

    const SecurityGateDecision missingPermissionDecision =
        fixture.gate.evaluate(missingPermission);
    assert(!missingPermissionDecision.allowed);
    assert(
        missingPermissionDecision.rejection.statusCode ==
        403);
    assert(missingPermissionDecision.rejection.body.find(
        "permission_denied") !=
        std::string::npos);

    HttpServerRequest publicRootPost =
        fixture.mutationRequest(
            "/api/v1",
            "default");
    fixture.addBrowserAuthentication(publicRootPost);

    const SecurityGateDecision publicRootPostDecision =
        fixture.gate.evaluate(publicRootPost);
    assert(publicRootPostDecision.allowed);
    assert(!publicRootPostDecision.protectedMutation);

    HttpServerRequest publicCapabilitiesPost =
        fixture.mutationRequest(
            "/api/v1/capabilities",
            "default");
    fixture.addBrowserAuthentication(publicCapabilitiesPost);

    const SecurityGateDecision publicCapabilitiesPostDecision =
        fixture.gate.evaluate(publicCapabilitiesPost);
    assert(publicCapabilitiesPostDecision.allowed);
    assert(!publicCapabilitiesPostDecision.protectedMutation);

    // A Browser login (even with the media grant) is not a Device
    // Credential and must never issue or stop Public-v1 playback.
    HttpServerRequest browserDevicePlayback =
        fixture.mutationRequest(
            "/api/v1/recording-playback-sessions",
            "default");
    fixture.addBrowserAuthentication(browserDevicePlayback, true);
    const auto browserDeviceDecision =
        fixture.gate.evaluate(browserDevicePlayback);
    assert(!browserDeviceDecision.allowed);
    assert(browserDeviceDecision.rejection.statusCode == 403);
    HttpServerRequest browserDeviceStop =
        fixture.mutationRequest(
            "/api/v1/recording-playback-sessions/"
            "ms_0123456789abcdef0123456789abcdef/stop",
            "default");
    fixture.addBrowserAuthentication(browserDeviceStop, true);
    const auto browserStopDecision = fixture.gate.evaluate(browserDeviceStop);
    assert(!browserStopDecision.allowed);
    assert(browserStopDecision.rejection.statusCode == 403);
    // Subtitles use the same Device proof, play grant, CSRF-independent
    // session-owner boundary as protected Device Playback STOP.
    HttpServerRequest browserDeviceSubtitles =
        fixture.mutationRequest(
            "/api/v1/recording-playback-sessions/"
            "ms_0123456789abcdef0123456789abcdef/subtitles",
            "default");
    fixture.addBrowserAuthentication(browserDeviceSubtitles, true);
    const auto browserSubtitlesDecision =
        fixture.gate.evaluate(browserDeviceSubtitles);
    assert(!browserSubtitlesDecision.allowed);
    assert(browserSubtitlesDecision.rejection.statusCode == 403);

    HttpServerRequest unknownPublicPost =
        fixture.mutationRequest(
            "/api/v1/private",
            "default");
    fixture.addBrowserAuthentication(unknownPublicPost);

    const SecurityGateDecision unknownPublicPostDecision =
        fixture.gate.evaluate(unknownPublicPost);
    assert(!unknownPublicPostDecision.allowed);
    assert(unknownPublicPostDecision.publicApiV1);
    assert(unknownPublicPostDecision.rejection.statusCode == 503);
    assert(unknownPublicPostDecision.rejection.headers.at("Content-Type") ==
        "application/problem+json");
    assert(unknownPublicPostDecision.rejection.body.find(
        "\"type\":\"urn:vdr-suite:error:service-unavailable\"") !=
        std::string::npos);
    assert(unknownPublicPostDecision.rejection.body.find(
        "\"code\":\"service_unavailable\"") !=
        std::string::npos);
    assert(unknownPublicPostDecision.rejection.body.find(
        "security_policy_not_migrated") ==
        std::string::npos);

    HttpServerRequest unmigrated =
        fixture.mutationRequest(
            "/api/phase62/unmapped-mutation",
            "default");
    fixture.addBrowserAuthentication(
        unmigrated,
        true);

    const SecurityGateDecision unmigratedBrowser =
        fixture.gate.evaluate(unmigrated);
    assert(!unmigratedBrowser.allowed);
    assert(!unmigratedBrowser.publicApiV1);
    assert(unmigratedBrowser.rejection.statusCode == 503);
    assert(unmigratedBrowser.rejection.headers.at("Content-Type") ==
        "application/json");
    assert(unmigratedBrowser.rejection.body.find(
        "security_policy_not_migrated") !=
        std::string::npos);
    assert(unmigratedBrowser.rejection.body.find(
        "\"error\":{") !=
        std::string::npos);

    HttpServerRequest legacyUnmigrated =
        fixture.mutationRequest(
            "/api/phase62/unmapped-mutation",
            "default");
    fixture.addRetiredLegacyAuthentication(legacyUnmigrated);
    const SecurityGateDecision retiredLegacyUnmigrated =
        fixture.gate.evaluate(legacyUnmigrated);
    assert(!retiredLegacyUnmigrated.allowed);
    assert(retiredLegacyUnmigrated.rejection.statusCode == 503);

    assert(fixture.grantRepository.ensureGrant(
        fixture.actorId,
        "remote.control",
        "default"));

    SecurityHttpGate enforcedGate(
        enforcedConfiguration(),
        fixture.accountabilityRepository,
        &fixture.identityResolver,
        nullptr,
        &fixture.browserAuthenticator);

    HttpServerRequest legacyRemote =
        fixture.mutationRequest(
            "/api/vdr/remote/actions",
            "default");
    fixture.addRetiredLegacyAuthentication(legacyRemote);
    const SecurityGateDecision legacyRemoteDenied =
        enforcedGate.evaluate(legacyRemote);
    assert(!legacyRemoteDenied.allowed);
    assert(legacyRemoteDenied.rejection.statusCode == 401);

    HttpServerRequest remote =
        fixture.mutationRequest(
            "/api/vdr/remote/actions",
            "default");
    fixture.addBrowserAuthentication(remote, true);

    const SecurityGateDecision anonymousOperationRead =
        enforcedGate.evaluate(publicOperationGetRequest());
    assert(!anonymousOperationRead.allowed);
    assert(anonymousOperationRead.publicApiV1);
    assert(
        anonymousOperationRead.rejection.statusCode ==
        401);
    assert(
        anonymousOperationRead.rejection.headers.at(
            "Content-Type") ==
        "application/problem+json");
    assert(anonymousOperationRead.rejection.body.find(
        "\"code\":\"unauthorized\"") !=
        std::string::npos);

    HttpServerRequest legacyOperationRead =
        publicOperationGetRequest();
    fixture.addRetiredLegacyAuthentication(
        legacyOperationRead);
    const SecurityGateDecision deniedLegacyOperationRead =
        enforcedGate.evaluate(
            legacyOperationRead);
    assert(!deniedLegacyOperationRead.allowed);
    assert(deniedLegacyOperationRead.rejection.statusCode == 401);

    HttpServerRequest authenticatedOperationRead =
        publicOperationGetRequest();
    fixture.addBrowserAuthentication(
        authenticatedOperationRead);
    const SecurityGateDecision allowedOperationRead =
        enforcedGate.evaluate(
            authenticatedOperationRead);
    assert(allowedOperationRead.allowed);
    assert(allowedOperationRead.publicApiV1);
    assert(allowedOperationRead.context.authenticated());

    const SecurityGateDecision remoteAllowed =
        enforcedGate.evaluate(remote);
    assert(remoteAllowed.allowed);
    assert(remoteAllowed.protectedMutation);
    assert(remoteAllowed.context.requestId ==
        "phase62-test-request");
    assert(remoteAllowed.context.correlationId ==
        "phase62-test-correlation");
    assert(remoteAllowed.authorizationDecision.allowed);
    assert(remoteAllowed.authorizationDecision.permission ==
        "remote.control");
    assert(remoteAllowed.authorizationDecision.backendId ==
        "default");
    assert(remoteAllowed.authorizationDecision.action ==
        "remote.control");
    assert(remoteAllowed.operationId ==
        "phase62-test-operation");

    assert(!enforcedGate.appendProtectedMutationOutcome(
        retiredLegacyRead,
        200));
    assert(enforcedGate.appendProtectedMutationOutcome(
        remoteAllowed,
        204));
    assert(enforcedGate.appendProtectedMutationOutcome(
        remoteAllowed,
        503));

    HttpServerRequest wrongScope =
        fixture.mutationRequest(
            "/api/vdr/remote/actions",
            "house-b");
    fixture.addBrowserAuthentication(wrongScope, true);

    const SecurityGateDecision wrongScopeDecision =
        enforcedGate.evaluate(wrongScope);
    assert(!wrongScopeDecision.allowed);
    assert(wrongScopeDecision.rejection.statusCode == 403);
    assert(wrongScopeDecision.rejection.body.find(
        "backend_scope_denied") !=
        std::string::npos);

    HttpServerRequest missingBackend =
        fixture.mutationRequest(
            "/api/vdr/remote/actions",
            "");
    fixture.addBrowserAuthentication(missingBackend, true);

    const SecurityGateDecision missingBackendDecision =
        enforcedGate.evaluate(missingBackend);
    assert(!missingBackendDecision.allowed);
    assert(
        missingBackendDecision.rejection.statusCode ==
        400);
    assert(missingBackendDecision.rejection.body.find(
        "invalid_backend_scope") !=
        std::string::npos);

    bool sawRemoteAllowed = false;
    bool sawUnmigratedDenied = false;
    bool sawPlaybackAllowed = false;
    bool sawLivePlaybackDenied = false;
    bool sawLivePlaybackAllowed = false;
    bool sawRemoteSucceeded = false;
    bool sawRemoteFailed = false;

    for (const AccountabilityEvent& event :
         fixture.accountabilityRepository.listAll())
    {
        sawRemoteAllowed = sawRemoteAllowed ||
            (event.permission == "remote.control" &&
             event.outcome == "dispatch_authorized");
        sawUnmigratedDenied = sawUnmigratedDenied ||
            (event.reasonCode ==
                 "security_policy_not_migrated" &&
             event.outcome == "dispatch_denied");
        sawPlaybackAllowed = sawPlaybackAllowed ||
            (event.permission == "media.recording.play" &&
             event.backendId == "default" &&
             event.action == "media.recording.play" &&
             event.outcome == "dispatch_authorized");
        sawLivePlaybackDenied = sawLivePlaybackDenied ||
            (event.permission == "media.live.play" &&
             event.backendId == "default" &&
             event.action == "media.live.play" &&
             event.outcome == "dispatch_denied" &&
             event.reasonCode == "permission_denied");
        sawLivePlaybackAllowed = sawLivePlaybackAllowed ||
            (event.permission == "media.live.play" &&
             event.backendId == "default" &&
             event.action == "media.live.play" &&
             event.outcome == "dispatch_authorized");
        sawRemoteSucceeded = sawRemoteSucceeded ||
            (event.eventType == "operation.succeeded" &&
             event.permission == "remote.control" &&
             event.backendId == "default" &&
             event.action == "remote.control" &&
             event.operationId == "phase62-test-operation" &&
             event.requestId == "phase62-test-request" &&
             event.correlationId == "phase62-test-correlation" &&
             event.reasonCode == "http_status_204" &&
             event.outcome == "succeeded");
        sawRemoteFailed = sawRemoteFailed ||
            (event.eventType == "operation.failed" &&
             event.permission == "remote.control" &&
             event.backendId == "default" &&
             event.action == "remote.control" &&
             event.operationId == "phase62-test-operation" &&
             event.requestId == "phase62-test-request" &&
             event.correlationId == "phase62-test-correlation" &&
             event.reasonCode == "http_status_503" &&
             event.outcome == "failed");

        assert(event.permission.find("Basic ") ==
            std::string::npos);
        assert(event.reasonCode.find(
            SecurityHttpGateBrowserTestFixture::
                sessionSecret) ==
            std::string::npos);
        assert(event.reasonCode.find(
            SecurityHttpGateBrowserTestFixture::
                csrfSecret) ==
            std::string::npos);
    }

    assert(sawRemoteAllowed);
    assert(sawUnmigratedDenied);
    assert(sawPlaybackAllowed);
    assert(sawLivePlaybackDenied);
    assert(sawLivePlaybackAllowed);
    assert(sawRemoteSucceeded);
    assert(sawRemoteFailed);

    Database closedAuditDatabase;
    AccountabilityEventRepository unavailableAudit(
        closedAuditDatabase);
    SecurityHttpGate unavailableAuditGate(
        enforcedConfiguration(),
        unavailableAudit,
        &fixture.identityResolver);

    const SecurityGateDecision auditFailure =
        unavailableAuditGate.evaluate(remote);
    assert(!auditFailure.allowed);
    assert(auditFailure.rejection.statusCode == 503);
    assert(auditFailure.rejection.body.find(
        "accountability_unavailable") !=
        std::string::npos);

    assert(!unavailableAuditGate.appendProtectedMutationOutcome(
        remoteAllowed,
        200));
    const HttpServerResponse outcomeAuditFailure =
        unavailableAuditGate.outcomeAccountabilityUnavailableResponse(
            remoteAllowed.context);
    assert(outcomeAuditFailure.statusCode == 503);
    assert(outcomeAuditFailure.body.find(
        "accountability_unavailable") !=
        std::string::npos);
    assert(outcomeAuditFailure.headers.at("X-Request-ID") ==
        "phase62-test-request");
    assert(outcomeAuditFailure.headers.at("X-Correlation-ID") ==
        "phase62-test-correlation");

    // The legacy Browser route may still pass authorization for old
    // clients, but the runtime policy permanently prevents its write.
    // Authorization is NOT a separate production CREATE dispatch.
    assert(fixture.grantRepository.ensureGrant(
        fixture.actorId, "role.admin", "*"));
    HttpServerRequest legacySearchCreate = fixture.mutationRequest(
        "/api/vdr/searchtimers", "default");
    fixture.addBrowserAuthentication(legacySearchCreate, true);
    const auto legacyAllowed = fixture.gate.evaluate(legacySearchCreate);
    assert(legacyAllowed.allowed);
    assert(legacyAllowed.browserAuthenticated);
    assert(legacyAllowed.authorizationDecision.permission ==
        "searchtimers.create");

    HttpServerRequest legacyNoCsrf = fixture.mutationRequest(
        "/api/vdr/searchtimers", "default");
    fixture.addBrowserAuthentication(legacyNoCsrf);
    const auto legacyCsrfRejected = fixture.gate.evaluate(legacyNoCsrf);
    assert(!legacyCsrfRejected.allowed);
    assert(legacyCsrfRejected.rejection.statusCode == 403);

    HttpServerRequest legacyUnauthenticated = fixture.mutationRequest(
        "/api/vdr/searchtimers", "default");
    const auto legacyAnonRejected = fixture.gate.evaluate(
        legacyUnauthenticated);
    assert(!legacyAnonRejected.allowed);
    assert(legacyAnonRejected.rejection.statusCode == 401);

    // SearchTimer CREATE: an authenticated Browser administrator uses the
    // same durable Public-v1 CREATE as a Device; browser CSRF is mandatory.
    assert(fixture.grantRepository.ensureGrant(
        fixture.actorId, "role.admin", "*"));
    HttpServerRequest browserSearchCreate = fixture.mutationRequest(
        "/api/v1/search-timers?backend=default", "default");
    fixture.addBrowserAuthentication(browserSearchCreate, true);
    const auto searchCreateAllowed = fixture.gate.evaluate(browserSearchCreate);
    assert(searchCreateAllowed.allowed);
    assert(searchCreateAllowed.authorizationDecision.permission ==
        "searchtimers.create");

    const std::string searchMutationPath =
        "/api/v1/search-timers/st_00000000000000000000000000000001"
        "/mutations?backend=default";
    const char* searchActions[] = {
        "update", "activate", "deactivate", "delete"
    };
    const char* searchPermissions[] = {
        "searchtimers.modify", "searchtimers.execute",
        "searchtimers.modify", "searchtimers.delete"
    };
    for (int i = 0; i < 4; ++i)
    {
        auto mutation = fixture.mutationRequest(searchMutationPath, "default");
        mutation.body = std::string("{\"action\":\"") + searchActions[i] +
            "\",\"confirmed\":true" +
            (i == 0 ? ",\"query\":\"Tatort\"" : "") + "}";
        fixture.addBrowserAuthentication(mutation, true);
        const auto allowed = fixture.gate.evaluate(mutation);
        assert(allowed.allowed);
        assert(allowed.browserAuthenticated);
        assert(!allowed.deviceAuthenticated);
        assert(allowed.authorizationDecision.permission == searchPermissions[i]);
        assert(allowed.authorizationDecision.backendId == "default");
        mutation.headers.erase("X-CSRF-Token");
        const auto noCsrf = fixture.gate.evaluate(mutation);
        assert(!noCsrf.allowed);
        assert(noCsrf.rejection.statusCode == 403);
    }
    auto browserSearchMutation = fixture.mutationRequest(searchMutationPath, "default");
    browserSearchMutation.body = "{\"action\":\"delete\",\"confirmed\":true}";
    fixture.addBrowserAuthentication(browserSearchMutation, true);


    HttpServerRequest searchMissingCsrf = fixture.mutationRequest(
        "/api/v1/search-timers?backend=default", "default");
    fixture.addBrowserAuthentication(searchMissingCsrf);
    const auto searchCsrfRejected = fixture.gate.evaluate(searchMissingCsrf);
    assert(!searchCsrfRejected.allowed);
    assert(searchCsrfRejected.rejection.statusCode == 403);

    assert(fixture.grantRepository.ensureGrant(
        fixture.actorId, "role.read-only", "default"));
    const auto searchReadOnlyRejected = fixture.gate.evaluate(browserSearchCreate);
    assert(!searchReadOnlyRejected.allowed);
    assert(searchReadOnlyRejected.rejection.statusCode == 403);
    const auto searchMutationReadOnly = fixture.gate.evaluate(browserSearchMutation);
    assert(!searchMutationReadOnly.allowed);
    assert(searchMutationReadOnly.rejection.statusCode == 403);
    assert(fixture.grantRepository.revokeGrant(
        fixture.actorId, "role.read-only", "default"));

    assert(fixture.grantRepository.revokeGrant(
        fixture.actorId, "role.admin", "*"));
    const auto searchNonAdminRejected = fixture.gate.evaluate(browserSearchCreate);
    assert(!searchNonAdminRejected.allowed);
    assert(searchNonAdminRejected.rejection.statusCode == 403);
    assert(fixture.grantRepository.ensureGrant(
        fixture.actorId, "searchtimers.delete", "default"));
    const auto searchMutationNonAdmin = fixture.gate.evaluate(browserSearchMutation);
    assert(searchMutationNonAdmin.allowed);
    assert(searchMutationNonAdmin.authorizationDecision.permission == "searchtimers.delete");
    assert(searchMutationNonAdmin.authorizationDecision.backendId == "default");

    assert(fixture.grantRepository.ensureGrant(
        fixture.actorId, "channels.move", "default"));
    auto move = fixture.mutationRequest(
        "/api/v1/channels/actions/move?backendId=default", "default");
    move.body = R"json({"sourceNumber":7,"targetNumber":3})json";
    fixture.addBrowserAuthentication(move, true);
    const auto moveAllowed = fixture.gate.evaluate(move);
    assert(moveAllowed.allowed);
    assert(moveAllowed.authorizationDecision.permission == "channels.move");
    assert(moveAllowed.authorizationDecision.backendId == "default");
    move.path = "/api/v1/channels/actions/move?backendId=default&backendId=other";
    const auto duplicateScope = fixture.gate.evaluate(move);
    assert(!duplicateScope.allowed && duplicateScope.rejection.statusCode == 400);
    move.path = "/api/v1/channels/actions/move?backendId=other";
    assert(!fixture.gate.evaluate(move).allowed);
    move.path = "/api/v1/channels/actions/move?backendId=default";
    move.headers.erase("X-CSRF-Token");
    const auto moveNoCsrf = fixture.gate.evaluate(move);
    assert(!moveNoCsrf.allowed && moveNoCsrf.rejection.statusCode == 403);

    assert(fixture.browserRepository.revokeBySessionId(
        fixture.sessionId));

    const SecurityGateDecision replayDenied =
        fixture.gate.evaluate(browserPreferred);
    assert(!replayDenied.allowed);
    assert(replayDenied.rejection.statusCode == 401);

    return 0;
}
