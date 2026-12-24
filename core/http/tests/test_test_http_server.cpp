#include "BrowserLiveEventSubscription.h"
#include "ContinueWatchingApiRuntime.h"
#include "GenreBrowserApiRuntime.h"
#include "VdrRecordingNativeMetadataRepository.h"
#include "VdrRecordingNativeIdentity.h"
#include "VdrRecordingCacheRepository.h"
#include "ApiRouter.h"
#include "BackendRegistry.h"
#include "BackendRegistryController.h"
#include "VdrCapabilitySet.h"
#include "CapabilityResolver.h"
#include "CapabilityReportService.h"
#include "CapabilityReportJsonSerializer.h"
#include "CapabilityReportBuilder.h"
#include "CapabilityController.h"
#include "BackendRegistryJsonSerializer.h"
#include "BackendRegistryService.h"
#include "DashboardController.h"
#include "EpgController.h"
#include "EpgCacheService.h"
#include "SearchTimerPreviewEpgCacheRefreshServiceRegistry.h"
#include "SearchTimerPreviewEpgCacheRefreshController.h"
#include "EpgSearchResultJsonSerializer.h"
#include "EpgSearchService.h"
#include "EpgQueryService.h"
#include "DashboardFacade.h"
#include "DashboardJsonSerializer.h"
#include "Database.h"
#include "TestDatabasePath.h"
#include "JobDashboardService.h"
#include "JobRepository.h"
#include "JobsController.h"
#include "LiveTransportController.h"
#include "MetadataController.h"
#include "MetadataRepository.h"
#include "MockVdrAdapter.h"
#include "RecordingDashboardService.h"
#include "RecordingRepository.h"
#include "RecordingsController.h"
#include "RecordingActionExecutionController.h"
#include "RecordingActionValidationController.h"
#include "RecordingActionValidationRequestParser.h"
#include "RecordingActionExecutionResultJsonSerializer.h"
#include "RecordingActionPreviewController.h"
#include "RecordingActionRequestPreviewResultJsonSerializer.h"
#include "RecordingActionRequestPreviewService.h"
#include "RecordingActionValidationResultJsonSerializer.h"
#include "RecordingActionBackendExecutorAdapterRegistry.h"
#include "RecordingActionExecutionService.h"
#include "RecordingActionValidationService.h"
#include "RuntimeDiagnosticsController.h"
#include "RuntimeDiagnosticsJsonSerializer.h"
#include "RuntimeDiagnosticsService.h"
#include "RuntimeMeasurement.h"
#include "SearchTimerDiscoveryController.h"
#include "SearchTimerDiscoveryJsonSerializer.h"
#include "SearchTimerDiscoveryService.h"
#include "SearchTimerDiscoveryStaticProvider.h"
#include "SnapshotAccessService.h"
#include "SnapshotChangeFeed.h"
#include "SnapshotChangeFeedController.h"
#include "SnapshotChangeFeedJsonSerializer.h"
#include "SseLiveTransport.h"
#include "DeviceLiveEventHub.h"
#include "SnapshotCache.h"
#include "SnapshotCacheService.h"
#include "TestHttpServer.h"
#include "HumanAccountRepository.h"
#include "SecurityIdentityProvisioningRepository.h"
#include "SecurityPermissionGrantRepository.h"
#include "HomeCacheScope.h"
#include "VdrController.h"
#include "VdrOverviewJsonSerializer.h"
#include "VdrOverviewService.h"
#include "VdrRecordingQueryController.h"
#include "VdrTimerActionController.h"
#include "VdrTimerActionExecutionService.h"
#include "VdrTimerActionExecutorAdapterRegistry.h"
#include "VdrTimerActionRequestParser.h"
#include "VdrTimerActionResultJsonSerializer.h"
#include "VdrRecordingQueryResultJsonSerializer.h"
#include "VdrRecordingQueryService.h"
#include "VdrService.h"
#include "VdrSnapshot.h"
#include "VdrSnapshotReadJsonSerializer.h"
#include "VdrSnapshotReadService.h"

#include <cassert>
#include <chrono>
#include <memory>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sys/stat.h>
#include <unistd.h>
#include <string>

static VdrSnapshot makeHttpServerSnapshot()
{
    VdrSnapshot snapshot;
    snapshot.backendId = "default";
    snapshot.status.enabled = true;
    snapshot.status.mode = "http-server-snapshot";
    snapshot.status.host = "http-server-host";
    snapshot.status.port = 8002;
    snapshot.status.state = "cached";
    return snapshot;
}

static void assertJsonResponse(
    const HttpServerResponse& response,
    int expectedStatusCode)
{
    assert(response.statusCode == expectedStatusCode);
    assert(response.headers.at("Content-Type") == "application/json");
}

static void authorize(HttpServerRequest& request)
{
    request.headers["Authorization"] =
        "Basic cGhhc2U2Mi1hZG1pbjp0ZXN0LXBhc3N3b3Jk";
}

static void authorizeRetiredLegacy(HttpServerRequest& request)
{
    request.headers["Authorization"] =
        "Basic YWRtaW46dmRyLXN1aXRl";
}

static void assertEmptyDiscoveryResponse(
    const HttpServerResponse& response,
    const std::string& expectedBackendId)
{
    assertJsonResponse(response, 200);

    const std::string expectedBody =
        "{"
        "\"backendId\":\"" + expectedBackendId + "\","
        "\"counts\":{"
        "\"extendedEpgInfo\":0,"
        "\"channelGroups\":0,"
        "\"blacklists\":0,"
        "\"recordingDirectories\":0"
        "},"
        "\"extendedEpgInfo\":[],"
        "\"channelGroups\":[],"
        "\"blacklists\":[],"
        "\"recordingDirectories\":[]"
        "}";

    assert(response.body == expectedBody);
}

int main()
{
    {
        Database historyDb;
        assert(historyDb.open(":memory:"));
        VdrRecordingCacheRepository historyCache(historyDb);
        assert(historyCache.ensureSchema());
        VdrRecording recording;
        recording.backendId = "default";
        recording.id = "history-r1";
        recording.backendNativeId = "/video/history-r1.rec";
        recording.path = recording.backendNativeId;
        recording.title = "History fixture";
        recording.durationSeconds = 1800;
        recording.recordingDurationKnown = true;
        assert(historyCache.upsertRecordingsForBackend("default", {recording}));

        auto& runtime = ContinueWatchingApiRuntime::instance();
        runtime.reset();
        int lookups = 0;
        assert(runtime.configure(historyDb, historyCache,
            [&lookups](const std::string& backend, const std::string& native)
            {
                ++lookups;
                assert(backend == "default");
                assert(native == "/video/history-r1.rec");
                return std::string("rec_0123456789abcdef0123456789abcdef");
            }, [](const VdrRecording&, const ManualRecordingMetadataAssignment&) {
                return std::string("0123456789abcdef0123456789abcdef");
            }));
        ApiResponse history;
        const std::string actor = "history-actor";
        const std::string cw = "/api/media/continue-watching";
        const std::string rw = "/api/media/recently-watched";
        const std::string list = R"({"operation":"list","backendId":"default"})";
        assert(runtime.tryHandlePost(cw,
            R"({"operation":"progress","backendId":"default","recordingId":"history-r1","operationId":"history-progress","positionSeconds":120,"resumeSupported":true})",
            actor, history));
        assert(history.statusCode == 200);
        assert(runtime.tryHandlePost(rw,
            R"({"operation":"activity","backendId":"default","recordingId":"history-r1","operationId":"history-activity","positionSeconds":120,"resumeSupportKnown":true,"resumeSupported":true})",
            actor, history));
        assert(history.statusCode == 200);
        for (const auto& route : {cw, rw}) {
            assert(runtime.tryHandlePost(route, list, actor, history));
            assert(history.statusCode == 200);
            assert(history.body.find("\"recording\":{\"publicRecordingId\":\"rec_0123456789abcdef0123456789abcdef\"") != std::string::npos);
            assert(history.body.find("\"recordingId\":\"history-r1\"") != std::string::npos);
            assert(runtime.tryHandlePost(route, list, "other-actor", history));
            assert(history.statusCode == 200);
            assert(history.body.find("publicRecordingId") == std::string::npos);
        }
        assert(lookups == 2);
        const auto resolve = [&recording](const std::string& backend,
            const std::string& id, VdrRecording& out) {
            if (backend != "default" || id != "rec_0123456789abcdef0123456789abcdef")
                return false;
            out = recording;
            return true;
        };
        const std::string progress = "/api/v1/browser/recording-playback-sessions/progress";
        const std::string activity = "/api/v1/browser/recording-playback-sessions/activity";
        const std::string revisionRead = R"({"operation":"revision","backendId":"default","recordingId":"rec_0123456789abcdef0123456789abcdef"})";
        assert(runtime.tryHandlePost(progress, revisionRead, actor, history, "other", resolve));
        assert(history.statusCode == 403);
        assert(runtime.tryHandlePost(progress, revisionRead, actor, history, "default", resolve));
        assert(history.statusCode == 200);
        // Legacy and Public-v1 observe the same repository revision. Read the
        // actual baseline instead of assuming the legacy initial revision.
        const auto baseline = history.body;
        assert(runtime.tryHandlePost(cw,
            R"({"operation":"revision","backendId":"default","recordingId":"history-r1"})", actor, history));
        assert(history.body == baseline);
        const std::string revision = baseline.substr(baseline.find(':') + 1,
            baseline.size() - baseline.find(':') - 2);
        const std::string write = std::string(R"({"operation":"progress","backendId":"default","recordingId":"rec_0123456789abcdef0123456789abcdef","operationId":"public-history-progress","positionSeconds":240,"resumeSupported":true,"notifyLive":true,"expectedRevision":)") + revision + "}";
        assert(runtime.tryHandlePost(progress, write, actor, history, "default", resolve));
        assert(history.statusCode == 200);
        assert(history.body.find("history-r1") == std::string::npos);
        assert(runtime.tryHandlePost(cw, list, actor, history));
        assert(history.body.find("\"resumePositionSeconds\":240") != std::string::npos);
        assert(runtime.tryHandlePost(progress,
            R"({"operation":"clear","backendId":"default","recordingId":"rec_0123456789abcdef0123456789abcdef","operationId":"stale-clear","expectedRevision":0})",
            actor, history, "default", resolve));
        assert(history.statusCode == 409);
        assert(runtime.tryHandlePost(progress,
            R"({"operation":"revision","backendId":"default","recordingId":"history-r1"})",
            actor, history, "default", resolve));
        assert(history.statusCode == 400);
        assert(runtime.tryHandlePost(activity,
            R"({"operation":"activity","backendId":"default","recordingId":"rec_0123456789abcdef0123456789abcdef","operationId":"public-history-activity","positionSeconds":240,"resumeSupportKnown":true,"resumeSupported":true})",
            actor, history, "default", resolve));
        assert(history.statusCode == 200);
        assert(runtime.tryHandlePost(rw, list, actor, history));
        assert(history.body.find("\"positionSeconds\":240") != std::string::npos);
        for (const auto& route : {progress, activity}) {
            assert(runtime.tryHandlePost(route, list, actor, history, "default", resolve));
            assert(history.statusCode == 200);
            assert(history.body.find("\"recordingId\":\"rec_0123456789abcdef0123456789abcdef\"") != std::string::npos);
            assert(history.body.find("\"preferredArtworkId\":\"0123456789abcdef0123456789abcdef\"") != std::string::npos);
            assert(history.body.find("/api/v1/recordings/rec_0123456789abcdef0123456789abcdef/artwork/0123456789abcdef0123456789abcdef?backendId=default") != std::string::npos);
            assert(history.body.find("\"backendNativeId\"") == std::string::npos);
            assert(history.body.find("history-r1") == std::string::npos);
            assert(runtime.tryHandlePost(route, list, "other-actor", history, "default", resolve));
            assert(history.statusCode == 200 && history.body == "{\"items\":[]}");
        }
        // Native samples enter the same existing repositories only after the
        // private backend evidence was verified by the HTTP runtime owner.
        const std::string nativeId = "rec_0123456789abcdef0123456789abcdef";
        const std::string nativeActor = "native-history-actor";
        const auto nativeRequest = [&](int position, int duration, int rev, int binding) {
            return ContinueWatchingApiRuntime::parsePublicProgressRequest(
                std::string(R"({"backendId":"default","recordingId":"rec_0123456789abcdef0123456789abcdef","operationId":"native-op","positionSeconds":)")+
                std::to_string(position)+",\"nativeDurationSeconds\":"+std::to_string(duration)+
                ",\"expectedRevision\":"+std::to_string(rev)+",\"playbackAccountRevision\":"+
                std::to_string(binding)+"}");
        };
        // A newly paired device has binding revision zero and its own actor.
        // No Human Account binding is needed for either durable history owner.
        const std::string deviceOnlyActor = "device-only-history-actor";
        const auto admitFixture = [&recording,&nativeId](const std::string& value)
            -> std::optional<std::string> {
            if(value == recording.backendNativeId) return nativeId;
            return std::nullopt;
        };
        auto independent = nativeRequest(180,1800,0,0);
        independent.operationId="device-only-native-progress";
        assert(independent.valid);
        assert(runtime.publicProgressUpdate(deviceOnlyActor,recording,nativeId,independent,true).statusCode==200);
        // Persist a different canonical movie title after the history was
        // created. The very first device list must show it, no detail call.
        BackendRegistry historyRegistry;
        BackendRegistryService historyRegistryService(historyRegistry);
        auto& historyGenres=GenreBrowserApiRuntime::instance();
        assert(historyGenres.configure(historyDb,historyRegistryService));
        VdrRecordingNativeMetadataRepository nativeMetadata(historyDb);
        assert(nativeMetadata.ensureSchema());
        VdrRecordingNativeMetadata nativeMovie;
        nativeMovie.recordingKey=VdrRecordingNativeIdentity::keyForNativeId(recording.backendNativeId);
        assert(VdrRecordingNativeIdentity::isValidKey(nativeMovie.recordingKey));
        nativeMovie.schema=1;
        nativeMovie.recordingIdentitySchema=1;
        nativeMovie.reason="none";
        nativeMovie.availability=VdrRecordingNativeMetadataAvailability::Found;
        nativeMovie.found=true;
        nativeMovie.mediaType="movie";
        nativeMovie.provider="tvscraper";
        nativeMovie.providerId=42;
        nativeMovie.title="Canonical history movie";
        assert(nativeMetadata.storeResolution("default",recording.backendNativeId,nativeMovie,1,100,0));
        const auto deviceContinue = runtime.publicContinueWatching(deviceOnlyActor,"default",admitFixture);
        const auto deviceRecent = runtime.publicRecentlyWatched(deviceOnlyActor,"default",admitFixture);
        assert(deviceContinue.statusCode==200 && deviceContinue.body.find("\"historyScope\":\"device\"")!=std::string::npos &&
            deviceContinue.body.find("\"positionSeconds\":180")!=std::string::npos);
        assert(deviceRecent.statusCode==200 && deviceRecent.body.find("\"historyScope\":\"device\"")!=std::string::npos &&
            deviceRecent.body.find("\"positionSeconds\":180")!=std::string::npos);
        for(const auto* response:{&deviceContinue,&deviceRecent}){
            assert(response->body.find("\"title\":\"Canonical history movie\"")!=std::string::npos);
            assert(response->body.find("\"title\":\"History fixture\"")==std::string::npos);
        }
        const auto deniedHistory=runtime.publicContinueWatching(deviceOnlyActor,"default",
            [](const std::string&)->std::optional<std::string>{return std::nullopt;});
        assert(deniedHistory.body.find("Canonical history movie")==std::string::npos);
        historyGenres.reset();
        const auto accountContinue = runtime.publicContinueWatching(actor,"default",admitFixture,true);
        const auto accountRecent = runtime.publicRecentlyWatched(actor,"default",admitFixture,true);
        assert(accountContinue.statusCode==200 && accountContinue.body.find("\"historyScope\":\"account\"")!=std::string::npos &&
            accountContinue.body.find("\"positionSeconds\":240")!=std::string::npos &&
            accountContinue.body.find("\"positionSeconds\":180")==std::string::npos);
        assert(accountRecent.statusCode==200 && accountRecent.body.find("\"historyScope\":\"account\"")!=std::string::npos &&
            accountRecent.body.find("\"positionSeconds\":240")!=std::string::npos &&
            accountRecent.body.find("\"positionSeconds\":180")==std::string::npos);
        assert(runtime.takePendingProgressBackends()==std::vector<std::string>{"default"});
        auto observed = nativeRequest(360,1800,0,3);
        assert(observed.valid && observed.nativeDurationSeconds==1800 && observed.playbackAccountRevision==3);
        assert(!nativeRequest(0,1800,0,3).valid && !nativeRequest(1801,1800,0,3).valid);
        assert(nativeRequest(1800,1800,0,3).valid);
        assert(!nativeRequest(360,1800,0,-1).valid);
        assert(!ContinueWatchingApiRuntime::parsePublicProgressRequest(
            R"({"backendId":"default","recordingId":"rec_0123456789abcdef0123456789abcdef","operationId":"native-op","positionSeconds":360,"expectedRevision":0})").valid);
        assert(!ContinueWatchingApiRuntime::parsePublicProgressRequest(
            R"({"backendId":"default","recordingId":"rec_0123456789abcdef0123456789abcdef","operationId":"native-op","positionSeconds":360,"expectedRevision":0,"nativeDurationSeconds":1800,"playbackAccountRevision":3,"sessionId":"ms_fake"})").valid);
        runtime.takePendingProgressBackends();
        assert(runtime.publicProgressUpdate(nativeActor,recording,nativeId,observed).statusCode==400);
        assert(runtime.takePendingProgressBackends().empty());
        // A failure in the activity owner rolls the position CAS back too.
        assert(historyDb.execute("CREATE TRIGGER native_history_fail BEFORE INSERT ON recently_watched_state BEGIN SELECT RAISE(ABORT,'test failure'); END;"));
        assert(runtime.publicProgressUpdate(nativeActor,recording,nativeId,observed,true).statusCode==503);
        assert(runtime.publicProgressGet(nativeActor,recording,nativeId).body.find("\"revision\":0")!=std::string::npos);
        assert(runtime.takePendingProgressBackends().empty());
        assert(historyDb.execute("DROP TRIGGER native_history_fail;"));
        assert(runtime.publicProgressUpdate(nativeActor,recording,nativeId,observed,true).statusCode==200);
        assert(runtime.publicProgressGet(nativeActor,recording,nativeId).body.find("\"positionSeconds\":360")!=std::string::npos);
        assert(runtime.takePendingProgressBackends()==std::vector<std::string>{"default"});
        assert(runtime.tryHandlePost(rw,list,nativeActor,history));
        assert(history.body.find("\"positionSeconds\":360")!=std::string::npos);
        observed.operationId="stale-native";observed.positionSeconds=480;
        assert(runtime.publicProgressUpdate(nativeActor,recording,nativeId,observed,true).statusCode==409);
        assert(runtime.takePendingProgressBackends().empty());
        assert(runtime.tryHandlePost(rw,list,nativeActor,history));
        assert(history.body.find("\"positionSeconds\":360")!=std::string::npos);
        auto completed = nativeRequest(1800,1800,1,3);
        completed.operationId="native-completed";
        assert(runtime.publicProgressUpdate(nativeActor,recording,nativeId,completed).statusCode==400);
        assert(runtime.takePendingProgressBackends().empty());
        auto staleCompleted = completed; staleCompleted.expectedRevision=0;
        assert(runtime.publicProgressUpdate(nativeActor,recording,nativeId,staleCompleted,true).statusCode==409);
        assert(runtime.takePendingProgressBackends().empty());
        auto result = runtime.publicProgressUpdate(nativeActor,recording,nativeId,completed,true);
        assert(result.statusCode==200 && result.body.find("\"positionSeconds\":0")!=std::string::npos &&
               result.body.find("\"revision\":2")!=std::string::npos);
        assert(runtime.publicProgressGet(nativeActor,recording,nativeId).body.find("\"hasProgress\":false")!=std::string::npos);
        assert(runtime.takePendingProgressBackends()==std::vector<std::string>{"default"});
        assert(runtime.tryHandlePost(rw,list,nativeActor,history));
        assert(history.body.find("\"positionSeconds\":1800")!=std::string::npos);
        assert(history.body.find("\"completionKnown\":true")!=std::string::npos);
        assert(history.body.find("\"completed\":true")!=std::string::npos);
        observed.operationId="stale-after-completion";
        assert(runtime.publicProgressUpdate(nativeActor,recording,nativeId,observed,true).statusCode==409);
        assert(runtime.takePendingProgressBackends().empty());
        runtime.reset();
    }
    {
        RequestSecurityContext context;
        context.authenticationState = AuthenticationState::Authenticated;
        context.actor = {"home-a", ActorType::User, "Home A", true};
        context.session = SessionIdentity{"session-a"};
        context.permissionGrantResolution = PermissionGrantResolutionState::Resolved;
        context.grants = {{"recordings.view", "default"}, {"media.recording.play", "default"}};
        HttpServerRequest request;
        request.method = "GET";
        request.path = "/api/backends/default/snapshot";
        HttpServerResponse response;
        response.body = "{}";
        {
            HttpServerRequest music;
            music.method="GET";
            music.path="/api/v1/addons/music/capabilities?backendId=default";
            HttpServerResponse cap;
            cap.headers["X-VDR-Suite-Music-Artwork-Eligible"]="1";
            vdrsuite::http::addMusicArtworkScope(music,cap,context,true,"default");
            assert(cap.headers.count("X-VDR-Suite-Music-Artwork-Eligible")==0);
            assert(cap.headers.at("X-VDR-Suite-Home-Music-Scope")==
                vdrsuite::http::browserHomeCacheScope(context,"default"));
            HttpServerResponse disabled;
            vdrsuite::http::addMusicArtworkScope(music,disabled,context,true,"default");
            assert(!disabled.headers.count("X-VDR-Suite-Home-Music-Scope"));
            music.path="/api/v1/addons/music/artwork?backendId=default&trackId=17";
            HttpServerResponse image;
            image.headers["Content-Type"]="image/png";
            image.body=std::string(512*1024,'x');
            auto wrong=image;
            vdrsuite::http::addMusicArtworkScope(music,wrong,context,true,"other");
            assert(!wrong.headers.count("ETag"));
            vdrsuite::http::addMusicArtworkScope(music,image,context,true,"default");
            assert(image.headers.at("X-VDR-Suite-Artwork-Scope")==cap.headers.at("X-VDR-Suite-Home-Music-Scope"));
            assert(image.body.size()==512*1024 && image.headers.count("ETag"));
            auto unchanged=HttpServerResponse{};
            unchanged.headers["Content-Type"]="image/png";
            unchanged.body=image.body;
            music.headers["If-None-Match"]=image.headers.at("ETag");
            vdrsuite::http::addMusicArtworkScope(music,unchanged,context,true,"default");
            assert(unchanged.statusCode==304 && unchanged.body.empty());
        }
        vdrsuite::http::addHomeCacheScope(request, response, context, true, {});
        const auto original = response.headers.at("X-VDR-Suite-Home-Recording-Scope");
        assert(original == response.headers.at("X-VDR-Suite-Home-History-Scope"));
        assert(response.headers.at("X-VDR-Suite-Home-Backend") == "default");
        assert(response.body == "{}" && response.statusCode == 200);
        response = HttpServerResponse{};
        context.session = SessionIdentity{"session-b"};
        vdrsuite::http::addHomeCacheScope(request, response, context, true, {});
        assert(original == response.headers.at("X-VDR-Suite-Home-Recording-Scope"));
        assert(original == response.headers.at("X-VDR-Suite-Home-History-Scope"));
        context.session.reset();
        assert(vdrsuite::http::browserHomeCacheScope(context, "default").empty());
        context.session = SessionIdentity{"session-a"};
        std::reverse(context.grants.begin(), context.grants.end());
        assert(original == vdrsuite::http::browserHomeCacheScope(context, "default"));
        assert(original != vdrsuite::http::browserHomeCacheScope(context, "other"));
        context.grants.push_back({"timers.view", "default"});
        assert(original != vdrsuite::http::browserHomeCacheScope(context, "default"));
        context.grants.pop_back();
        context.session->revoked = true;
        assert(vdrsuite::http::browserHomeCacheScope(context, "default").empty());
        context.session->revoked = false;
        context.permissionGrantResolution = PermissionGrantResolutionState::Unavailable;
        assert(vdrsuite::http::browserHomeCacheScope(context, "default").empty());
        context.permissionGrantResolution = PermissionGrantResolutionState::Resolved;
        for (const auto& query : {"backend=default&backend=other",
                "backend=default&backendId=other", "backend=default&%62ackend=other"})
            assert(vdrsuite::http::canonicalHomeCacheBackend(query).empty());
        assert(vdrsuite::http::canonicalHomeCacheBackend("backend=default&variant=home") == "default");
        response = HttpServerResponse{};
        context.actor.actorId = "home-b";
        vdrsuite::http::addHomeCacheScope(request, response, context, true, {});
        assert(original != response.headers.at("X-VDR-Suite-Home-Recording-Scope"));
        response = HttpServerResponse{};
        request.path = "/api/vdr/recordings/query?backend=default&backend=other";
        vdrsuite::http::addHomeCacheScope(request, response, context, true, {});
        assert(response.headers.empty());
        request.path = "/api/vdr/recordings/query?backend=other";
        vdrsuite::http::addHomeCacheScope(request, response, context, true, {});
        assert(response.headers.empty());
        request.path = "/api/vdr/recordings/query?backend=default";
        vdrsuite::http::addHomeCacheScope(request, response, context, false, {});
        assert(response.headers.empty());
        // Public-v1 genre pages use the same session/backend/grant proof as
        // the legacy overview, but only after the Public-v1 scope was admitted.
        context.grants = {{"recordings.view", "default"}};
        const auto genreScope = vdrsuite::http::browserHomeCacheScope(context, "default");
        for (const auto& target : {
            "/api/metadata/genres?backend=default&scope=recordings",
            "/api/v1/genres?backendId=default&locale=de&limit=30&offset=0",
            "/api/v1/genres?backendId=default&locale=de&limit=30&offset=30",
            "/api/v1/recordings?backendId=default&view=folders&limit=100&offset=0",
            "/api/v1/recordings?backendId=default&view=folders&folderId=fld1_0123456789abcdef0123456789abcdef&limit=12&offset=0"}) {
            request.path = target;
            response = HttpServerResponse{};
            response.body = "{}";
            vdrsuite::http::addHomeCacheScope(request, response, context, true, "default");
            assert(response.headers.at("X-VDR-Suite-Home-Recording-Scope") == genreScope);
            assert(response.headers.at("X-VDR-Suite-Home-Backend") == "default");
            assert(response.headers.at("Cache-Control") == "private, no-store");
            assert(response.headers.count("X-VDR-Suite-Home-History-Scope") == 0);
            assert(response.body == "{}" && response.statusCode == 200);
        }
        for (const auto& target : {
            "/api/v1/genres?backendId=default&backendId=other",
            "/api/v1/genres?backendId=default&backend=default",
            "/api/v1/genres?backend=default",
            "/api/v1/genres?%62ackendId=default",
            "/api/v1/genres?backendId=other",
            "/api/v1/genres/epg?backendId=default"}) {
            request.path = target;
            response = HttpServerResponse{};
            vdrsuite::http::addHomeCacheScope(request, response, context, true, "default");
            assert(response.headers.empty());
        }
        request.path = "/api/v1/genres?backendId=default";
        response = HttpServerResponse{};
        vdrsuite::http::addHomeCacheScope(request, response, context, true, "other");
        assert(response.headers.empty());
        vdrsuite::http::addHomeCacheScope(request, response, context, false, "default");
        assert(response.headers.empty());
        response.statusCode = 503;
        vdrsuite::http::addHomeCacheScope(request, response, context, true, "default");
        assert(response.headers.empty() && response.statusCode == 503);
        response = HttpServerResponse{};
        context.grants = {{"epg.view", "default"}};
        vdrsuite::http::addHomeCacheScope(request, response, context, true, "default");
        assert(response.headers.empty());
        context.grants = {{"recordings.view", "default"}};
        request.path = "/recording-artwork/default/0123456789abcdef0123456789abcdef?variant=home";
        response = HttpServerResponse{};
        response.statusCode = 404;
        vdrsuite::http::addDirectHomeArtworkFallbackScope(request, response, context, true);
        assert(response.statusCode == 404);
        assert(response.headers.at("X-VDR-Suite-Artwork-Scope") ==
            vdrsuite::http::browserHomeCacheScope(context, "default"));
        assert(response.headers.at("Cache-Control") == "private, no-store");
        for (const auto& target : {
            "/recording-artwork/other/0123456789abcdef0123456789abcdef?variant=home",
            "/recording-artwork/default/short?variant=home",
            "/recording-artwork/%64efault/0123456789abcdef0123456789abcdef?variant=home",
            "/recording-artwork/default/0123456789abcdef0123456789abcdef?variant=home&backend=other",
            "/recording-artwork/default/0123456789abcdef0123456789abcdef"}) {
            request.path = target;
            response = HttpServerResponse{};
            response.statusCode = 404;
            vdrsuite::http::addDirectHomeArtworkFallbackScope(request, response, context, true);
            assert(response.headers.empty());
        }
        request.path = "/recording-artwork/default/0123456789abcdef0123456789abcdef?variant=home";
        response = HttpServerResponse{};
        response.statusCode = 404;
        vdrsuite::http::addDirectHomeArtworkFallbackScope(request, response, context, false);
        assert(response.headers.empty());
        context.grants = {{"media.recording.play", "default"}};
        vdrsuite::http::addDirectHomeArtworkFallbackScope(request, response, context, true);
        assert(response.headers.empty());

        const std::string epgTarget =
            "/api/epg/cache/artwork?backend=default&channelId=C-1&eventId=42";
        context.grants = {{"recordings.view", "default"}};
        request.path = epgTarget;
        response = HttpServerResponse{};
        vdrsuite::http::addEpgArtworkScope(request, response, context, true);
        assert(response.headers.empty());
        context.grants = {{"epg.view", "default"}};
        vdrsuite::http::addEpgArtworkScope(request, response, context, true);
        const auto epgScope = vdrsuite::http::browserHomeCacheScope(context, "default");
        assert(response.headers.at("X-VDR-Suite-Artwork-Scope") == epgScope);
        response = HttpServerResponse{};
        response.statusCode = 404;
        vdrsuite::http::addEpgArtworkScope(request, response, context, true);
        assert(response.statusCode == 404 && response.headers.at("Cache-Control") == "private, no-store");
        const std::string epgMetadata = "/api/epg/cache/metadata/image?backend=default&channelId=C-1&eventId=42&kind=preferred&index=0";
        request.path = epgMetadata;
        response = HttpServerResponse{};
        vdrsuite::http::addEpgArtworkScope(request, response, context, true);
        assert(response.headers.at("X-VDR-Suite-Artwork-Scope") == epgScope);
        for (const auto& target : {epgTarget + "&eventId=43", epgTarget + "&token=bad",
                epgTarget + "&variant=full", epgMetadata + "&index=1",
                std::string("/api/epg/cache/artwork?backend=other&channelId=C-1&eventId=42"),
                std::string("/api/epg/cache/artwork?%62ackend=default&channelId=C-1&eventId=42")}) {
            request.path = target;
            response = HttpServerResponse{};
            vdrsuite::http::addEpgArtworkScope(request, response, context, true);
            assert(response.headers.empty());
        }
        request.path = epgTarget;
        response = HttpServerResponse{};
        vdrsuite::http::addEpgArtworkScope(request, response, context, false);
        assert(response.headers.empty());
        for (const auto* read : {"/api/backends/default/snapshot",
            "/api/epg/cache/now-next-artwork?backend=default&channelIds=C-1",
            "/api/v1/browser/epg/now-next?backend=default&channelIds=C-1",
            "/api/v1/browser/epg/now-next-artwork?backend=default&channelIds=C-1",
            "/api/v1/browser/epg/window?backend=default&channelIds=C-1&fromTime=1000&untilTime=2000&limit=0",
            "/api/v1/browser/epg/metadata?backend=default&channelId=C-1&eventId=42"}) {
            request.path = read;
            response = HttpServerResponse{};
            vdrsuite::http::addHomeCacheScope(request, response, context, true, {});
            assert(response.headers.at("X-VDR-Suite-Home-Epg-Scope") == epgScope);
            assert(response.headers.count("X-VDR-Suite-Home-Recording-Scope") == 0);
        }

        // Public previews reuse the same exact domain and session partition.
        const std::string publicRecording =
            "/api/v1/recordings/rec_0123456789abcdef0123456789abcdef/artwork/0123456789abcdef0123456789abcdef?backendId=default&variant=home";
        const std::string publicEpg =
            "/api/v1/epg/artwork?backendId=default&channelId=C-1&eventId=42&variant=home";
        const std::string publicPreferred =
            "/api/v1/epg/preferred-artwork?backendId=default&channelId=C-1&eventId=42&variant=home";
        for (const auto& target : {publicRecording, publicEpg, publicPreferred}) {
            const bool recordingImage = target == publicRecording;
            const std::string permission = recordingImage ? "recordings.view" : "epg.view";
            request.path = target;
            context.grants = {{permission, "default"}};
            response = HttpServerResponse{};
            vdrsuite::http::addPublicHomeArtworkScope(request, response, context, true, {"default"});
            assert(response.headers.at("X-VDR-Suite-Artwork-Scope") ==
                vdrsuite::http::browserHomeCacheScope(context, "default"));
            assert(response.headers.at("Cache-Control") == "private, no-cache");
            for (const auto& invalid : {target + "&backendId=other", target + "&variant=home",
                    target + "&unknown=1", target.substr(0, target.find("&variant=home"))}) {
                request.path = invalid;
                response = HttpServerResponse{};
                vdrsuite::http::addPublicHomeArtworkScope(request, response, context, true, {"default"});
                assert(response.headers.empty());
            }
            request.path = target;
            response = HttpServerResponse{};
            vdrsuite::http::addPublicHomeArtworkScope(request, response, context, true, {"other"});
            assert(response.headers.empty());
            vdrsuite::http::addPublicHomeArtworkScope(request, response, context, false, {"default"});
            assert(response.headers.empty());
            response.statusCode = 404;
            vdrsuite::http::addPublicHomeArtworkScope(request, response, context, true, {"default"});
            assert(response.headers.empty());
            response = HttpServerResponse{};
            context.grants = {{recordingImage ? "epg.view" : "recordings.view", "default"}};
            vdrsuite::http::addPublicHomeArtworkScope(request, response, context, true, {"default"});
            assert(response.headers.empty());
        }

        const std::string seriesTarget =
            "/api/backends/default/settings/series-artwork/image?seriesKey=folder%3Aseries&revision=7&variant=home";
        context.grants = {{"recordings.view", "default"}};
        request.path = seriesTarget;
        response = HttpServerResponse{};
        response.headers["X-VDR-Suite-Series-Cover-Revision"] = "7";
        vdrsuite::http::addSeriesHomeArtworkScope(request, response, context, true);
        assert(response.headers.at("X-VDR-Suite-Artwork-Scope") ==
            vdrsuite::http::browserHomeCacheScope(context, "default"));
        assert(response.headers.count("X-VDR-Suite-Series-Cover-Revision") == 0);
        for (const auto& target : {seriesTarget + "&token=bad",
            std::string("/api/backends/other/settings/series-artwork/image?seriesKey=x&revision=7&variant=home"),
            std::string("/api/backends/default/settings/series-artwork/image?seriesKey=x&revision=8&variant=home"),
            std::string("/api/backends/default/settings/series-artwork/candidate-image?seriesKey=x&revision=7&variant=home")}) {
            request.path = target;
            response = HttpServerResponse{};
            response.headers["X-VDR-Suite-Series-Cover-Revision"] = "7";
            vdrsuite::http::addSeriesHomeArtworkScope(request, response, context, true);
            assert(response.headers.empty());
        }
        request.path = seriesTarget;
        response = HttpServerResponse{};
        response.headers["X-VDR-Suite-Series-Cover-Revision"] = "7";
        vdrsuite::http::addSeriesHomeArtworkScope(request, response, context, false);
        assert(response.headers.empty());
        context.grants = {{"media.recording.play", "default"}};
        response.headers["X-VDR-Suite-Series-Cover-Revision"] = "7";
        vdrsuite::http::addSeriesHomeArtworkScope(request, response, context, true);
        assert(response.headers.empty());
        response = HttpServerResponse{};
        request.method = "POST";
        request.path = "/api/media/continue-watching";
        request.body = R"({"operation":"clear","backendId":"default"})";
        vdrsuite::http::addHomeCacheScope(request, response, context, true, "default");
        assert(response.headers.empty());
        request.body = R"({"operation":"list","backendId":"default"})";
        vdrsuite::http::addHomeCacheScope(request, response, context, true, "default");
        assert(response.headers.count("X-VDR-Suite-Home-History-Scope") == 1);
        assert(response.headers.count("X-VDR-Suite-Home-Recording-Scope") == 0);
    }
    // NP.1: device scopes are derived only from authenticated Public-v1 reads.
    {
        RequestSecurityContext device;
        device.authenticationState = AuthenticationState::Authenticated;
        device.actor = {"native-actor", ActorType::Service, "native", true};
        device.device = DeviceIdentity{"native-device"};
        device.credential = CredentialIdentity{"native-credential"};
        device.permissionGrantResolution = PermissionGrantResolutionState::Resolved;
        device.grants = {{"recordings.view", "default"}, {"epg.view", "default"}};
        HttpServerRequest read;
        read.method = "GET";
        read.path = "/api/v1/recordings?backendId=default&view=movies";
        auto scopeFor = [&](bool admitted = true, const std::string& backend = "default",
                            int status = 200) {
            HttpServerResponse result;
            result.statusCode = status;
            result.body = "{}";
            vdrsuite::http::addHomeCacheScope(read, result, device, false, backend, admitted);
            assert(result.statusCode == status && result.body == "{}");
            if (result.headers.empty()) return std::string{};
            assert(result.headers.at("Cache-Control") == "private, no-store");
            assert(result.headers.at("X-VDR-Suite-Home-Backend") == backend);
            assert(!result.headers.count("X-VDR-Suite-Home-History-Scope"));
            assert(!result.headers.count("X-VDR-Suite-Home-Epg-Scope"));
            return result.headers.at("X-VDR-Suite-Home-Recording-Scope");
        };
        const auto initial = scopeFor();
        assert(!initial.empty());
        assert(vdrsuite::http::browserHomeCacheScope(device, "default").empty());
        auto browser = device;
        browser.actor.type = ActorType::User;
        browser.session = SessionIdentity{"browser"};
        assert(initial != vdrsuite::http::browserHomeCacheScope(browser, "default"));
        std::reverse(device.grants.begin(), device.grants.end());
        assert(initial == scopeFor());
        device.credential->credentialId = "rotated";
        assert(initial != scopeFor() && !scopeFor().empty());
        device.credential->credentialId = "native-credential";
        device.device->deviceId = "different-device";
        assert(initial != scopeFor());
        device.device->deviceId = "native-device";
        device.grants.push_back({"timers.view", "default"});
        assert(initial != scopeFor());
        device.grants.pop_back();
        assert(scopeFor(false).empty() && scopeFor(true, "other").empty());
        assert(scopeFor(true, "default", 403).empty());
        device.permissionGrantResolution = PermissionGrantResolutionState::Unavailable;
        assert(scopeFor().empty());
        device.permissionGrantResolution = PermissionGrantResolutionState::Resolved;
        device.credential->revoked = true;
        assert(scopeFor().empty());
        device.credential->revoked = false;
        device.device->active = false;
        assert(scopeFor().empty());
        device.device->active = true;
        device.grants = {{"epg.view", "default"}};
        assert(scopeFor().empty());
        device.grants = {{"recordings.view", "default"}};
        for (const auto* target : {
                 "/api/vdr/recordings/query?backend=default",
                 "/api/v1/browser/epg/now-next?backend=default",
                 "/api/v1/recordings?backendId=default&backendId=other&view=movies",
                 "/api/v1/recordings?backendId=default&backend=default&view=movies",
                 "/api/v1/recordings?backendId=default&view=unknown"}) {
            read.path = target;
            assert(scopeFor().empty());
        }
        read.path = "/api/v1/genres?backendId=default";
        assert(!scopeFor().empty());
        read.method = "POST";
        assert(scopeFor().empty());
    }
    Database db;
    if (!db.open(vdrSuiteTestDatabasePath()))
    {
        std::cerr << "database open failed" << std::endl;
        return 1;
    }

    JobRepository jobRepository(db);
    RecordingRepository recordingRepository(db);
    MetadataRepository metadataRepository(db);

    JobDashboardService jobDashboardService(jobRepository);
    RecordingDashboardService recordingDashboardService(
        recordingRepository,
        metadataRepository);
    DashboardFacade dashboardFacade(
        jobDashboardService,
        recordingDashboardService);
    DashboardJsonSerializer dashboardJsonSerializer;
    DashboardController dashboardController(
        dashboardFacade,
        dashboardJsonSerializer);

    JobsController jobsController(jobRepository);
    RecordingsController recordingsController(recordingRepository);
    MetadataController metadataController(metadataRepository);

    MockVdrAdapter adapter;
    VdrService vdrService(adapter);
    EpgQueryService epgQueryService(vdrService);
    EpgSearchService epgSearchService;
    EpgSearchResultJsonSerializer epgSearchResultJsonSerializer;
    EpgController epgController(
        epgQueryService,
        epgSearchService,
        epgSearchResultJsonSerializer);
    VdrOverviewService vdrOverviewService(vdrService);
    VdrOverviewJsonSerializer vdrJsonSerializer;
    VdrRecordingQueryService vdrRecordingQueryService(vdrService);
    VdrRecordingQueryResultJsonSerializer vdrRecordingQueryJsonSerializer;
    VdrRecordingQueryController vdrRecordingQueryController(
        vdrRecordingQueryService,
        vdrRecordingQueryJsonSerializer);

    SnapshotCache snapshotCache;
    SnapshotCacheService snapshotCacheService(snapshotCache);
    SnapshotAccessService snapshotAccessService(snapshotCacheService);
    snapshotCache.update(makeHttpServerSnapshot());

    VdrSnapshotReadService snapshotReadService(snapshotAccessService);
    VdrSnapshotReadJsonSerializer snapshotReadJsonSerializer;
    VdrController vdrController(
        vdrOverviewService,
        vdrJsonSerializer,
        snapshotReadService,
        snapshotReadJsonSerializer);

    BackendRegistry backendRegistry;
    BackendNode defaultBackend;
    defaultBackend.backendId = "default";
    defaultBackend.backendName = "Default VDR";
    defaultBackend.backendType = "vdr";
    defaultBackend.enabled = true;
    defaultBackend.online = false;
    backendRegistry.addBackend(defaultBackend);

    BackendRegistryService backendRegistryService(backendRegistry);
    BackendRegistryJsonSerializer backendRegistryJsonSerializer;
    BackendRegistryController backendRegistryController(
        backendRegistryService,
        backendRegistryJsonSerializer);

    VdrCapabilitySet capabilitySet =
        VdrCapabilitySet::snapshotReadOnly();
    CapabilityResolver capabilityResolver(capabilitySet);
    CapabilityReportBuilder capabilityReportBuilder;
    CapabilityReportService capabilityReportService(
        "default",
        capabilityResolver,
        capabilityReportBuilder);
    CapabilityReportJsonSerializer capabilityReportJsonSerializer;
    CapabilityController capabilityController(
        capabilityReportService,
        capabilityReportJsonSerializer);

    RecordingActionValidationService recordingActionValidationService;
    RecordingActionValidationResultJsonSerializer recordingActionValidationJsonSerializer;
    RecordingActionValidationRequestParser recordingActionValidationRequestParser;
    RecordingActionValidationController recordingActionValidationController(
        recordingActionValidationService,
        recordingActionValidationJsonSerializer,
        recordingActionValidationRequestParser);

    RecordingActionExecutionService recordingActionExecutionService;
    RecordingActionExecutionResultJsonSerializer recordingActionExecutionJsonSerializer;
    RecordingActionBackendExecutorAdapterRegistry recordingActionBackendExecutorAdapterRegistry;
    RecordingActionExecutionController recordingActionExecutionController(
        recordingActionExecutionService,
        recordingActionExecutionJsonSerializer,
        recordingActionBackendExecutorAdapterRegistry,
        recordingActionValidationRequestParser);

    RecordingActionRequestPreviewService
        recordingActionRequestPreviewService;

    RecordingActionRequestPreviewResultJsonSerializer
        recordingActionRequestPreviewJsonSerializer;

    RecordingActionPreviewController
        recordingActionPreviewController(
            recordingActionRequestPreviewService,
            recordingActionRequestPreviewJsonSerializer,
            recordingActionValidationRequestParser);

    VdrTimerActionExecutionService vdrTimerActionExecutionService;
    VdrTimerActionResultJsonSerializer vdrTimerActionResultJsonSerializer;
    VdrTimerActionRequestParser vdrTimerActionRequestParser;
    VdrTimerActionController vdrTimerActionController(
        vdrTimerActionExecutionService,
        vdrTimerActionResultJsonSerializer,
        vdrTimerActionRequestParser);
    VdrTimerActionExecutorAdapterRegistry vdrTimerActionExecutorAdapterRegistry;

    RuntimeDiagnosticsService runtimeDiagnosticsService;
    RuntimeDiagnosticsJsonSerializer runtimeJsonSerializer;

    RuntimeMeasurement firstMeasurement;
    firstMeasurement.component = "PollingService";
    firstMeasurement.operation = "Poll cycle";
    firstMeasurement.durationMs = 30;
    firstMeasurement.statusCode = 0;
    firstMeasurement.sizeBytes = 100;
    firstMeasurement.itemCount = 4;
    runtimeDiagnosticsService.recordMeasurement(firstMeasurement);

    RuntimeMeasurement secondMeasurement;
    secondMeasurement.component = "PollingService";
    secondMeasurement.operation = "Poll cycle";
    secondMeasurement.durationMs = 10;
    secondMeasurement.statusCode = 0;
    secondMeasurement.sizeBytes = 200;
    secondMeasurement.itemCount = 12;
    runtimeDiagnosticsService.recordMeasurement(secondMeasurement);

    RuntimeDiagnosticsController runtimeDiagnosticsController(
        runtimeDiagnosticsService,
        runtimeJsonSerializer);

    SnapshotChangeFeed snapshotChangeFeed;
    snapshotChangeFeed.addEntry(SnapshotChangeFeedEntry(3, 1, {"status"}));
    SnapshotChangeFeedJsonSerializer snapshotChangeFeedJsonSerializer;
    SnapshotChangeFeedController snapshotChangeFeedController(
        snapshotChangeFeed,
        snapshotChangeFeedJsonSerializer);

    SseLiveTransport liveTransport;
    LiveTransportController liveTransportController(liveTransport);

    SearchTimerDiscoveryStaticProvider searchTimerDiscoveryProvider;
    SearchTimerDiscoveryService searchTimerDiscoveryService(
        searchTimerDiscoveryProvider);
    SearchTimerDiscoveryJsonSerializer searchTimerDiscoveryJsonSerializer;
    SearchTimerDiscoveryController searchTimerDiscoveryController(
        searchTimerDiscoveryService,
        searchTimerDiscoveryJsonSerializer);

    EpgEventRepository epgCacheRepository(db);
    assert(epgCacheRepository.ensureSchema());
    EpgCacheService epgCacheService(epgCacheRepository, vdrService);
    EpgCacheController epgCacheController(epgCacheService);
    SearchTimerPreviewEpgCacheRefreshService previewRefreshService(
        snapshotReadService.searchTimerPreviewEpgCache(), vdrService);
    SearchTimerPreviewEpgCacheRefreshServiceRegistry previewRefreshRegistry;
    previewRefreshRegistry.registerService("default", previewRefreshService);
    SearchTimerPreviewEpgCacheRefreshController previewRefreshController(previewRefreshRegistry);
    ApiRouter router(
        dashboardController,
        jobsController,
        recordingsController,
        metadataController,
        vdrController,
        vdrRecordingQueryController,
        snapshotReadService,
        &epgController,
        nullptr,
        nullptr,
        backendRegistryController,
        capabilityController,
        recordingActionValidationController,
        recordingActionExecutionController,
        recordingActionPreviewController,
        vdrTimerActionController,
        vdrTimerActionExecutorAdapterRegistry,
        runtimeDiagnosticsController,
        snapshotChangeFeedController,
        nullptr,
        liveTransportController,
        nullptr,
        nullptr,
        nullptr,
        &searchTimerDiscoveryController,
        nullptr,
        &previewRefreshController,
        &epgCacheController);

    PublicApiRuntime::instance().resetOperationLookup();
    PublicApiRuntime::instance().registerOperationLookup(
        [](
            const std::string& operationId,
            const std::string& actorRef)
        {
            PublicOperationLookupResult result;

            if ((operationId != "http-op-1" &&
                 operationId != "op_12345678901234567890123456789012") ||
                actorRef.empty())
            {
                result.status =
                    PublicOperationLookupStatus::notFound;
                return result;
            }

            result.status = PublicOperationLookupStatus::ok;
            result.operation.operationId = operationId;
            result.operation.state = "dispatching";
            result.operation.backendId = "default";
            result.operation.resourceRevision = "3";
            return result;
        });

    setenv(
        "VDR_SUITE_MANAGED_BASIC_USERNAME",
        "phase62-admin",
        1);
    setenv(
        "VDR_SUITE_MANAGED_BASIC_PASSWORD_HASH",
        "$6$testsalt$qzmynZ3SU0S5D.QBAsFplf6HVa.jpeEdx88KlHvhGfddFSPHoEWMArwiVQ1PLzZDrJJ9Vs/zKBgHPMSwmFddx.",
        1);
    setenv(
        "VDR_SUITE_MANAGED_BASIC_PERMISSIONS",
        "*@*",
        1);

    const std::string nativeAccount="native-osd-test-"+std::to_string(::getpid());
    const std::string nativeActor=nativeAccount+"-actor";
    assert(::setenv("VDR_SUITE_LOCAL_OSD_ACCOUNT_ID",nativeAccount.c_str(),1)==0);
    auto eventHub = std::make_shared<DeviceLiveEventHub>();
    TestHttpServer server(router, eventHub);
    {
        // Exercise the real SecurityHttpGate, router, provider acquisition,
        // cache publication and outcome repository, not a mock HTTP response.
        AccountabilityEventRepository audit(db);
        std::function<void()> acquisition;
        router.setCacheRefreshScheduler([&](const std::string& id, std::function<void()> read) {
            assert(id == "default");
            acquisition = std::move(read);
            return true;
        });
        for (const std::string path : {
                "/api/epg/cache/refresh",
                "/api/searchtimers/preview/cache/refresh",
                "/api/vdr/searchtimers/preview/cache/refresh"}) {
            const bool epg = path == "/api/epg/cache/refresh";
            HttpServerRequest refresh;
            refresh.method = "POST";
            refresh.path = path + "?backend=default&channelId=mock-channel-1&from=100&timespan=7200&limit=2";
            refresh.deferCacheRefresh = true;
            assert(server.handleRequest(refresh).statusCode == 401);
            assert(!acquisition);
            authorize(refresh);
            const auto outcomeCount = [&]() {
                std::size_t count = 0;
                for (const auto& event : audit.listAll())
                    if ((event.eventType == "operation.succeeded" || event.eventType == "operation.failed") &&
                        event.permission == (epg ? "epg.cache.refresh" : "searchtimers.preview-cache.refresh"))
                        ++count;
                return count;
            };
            const auto before = outcomeCount();
            auto pending = server.handleRequest(refresh);
            assert(pending.deferredCacheRefresh && !acquisition);
            auto complete = std::move(pending.deferredCacheRefresh);
            assert(!complete(pending, false) && acquisition);
            assert(outcomeCount() == before);
            acquisition();
            acquisition = {};
            assert(outcomeCount() == before);
            assert(complete(pending, false));
            assertJsonResponse(pending, 200);
            assert(pending.headers.count("X-Request-ID") == 1);
            assert(pending.body.find(epg ? "\"stored\":true" : "\"available\":true") != std::string::npos);
            assert(outcomeCount() == before + 1);
            pending = server.handleRequest(refresh);
            complete = std::move(pending.deferredCacheRefresh);
            assert(complete && complete(pending, true));
            assertJsonResponse(pending, 503);
            assert(!acquisition && outcomeCount() == before + 2);
        }
        std::cout << "DEFERRED_CACHE_REFRESH_ACTUAL_OUTCOME_AUDIT=PASS" << std::endl;
        router.setCacheRefreshScheduler([&](const std::string& id, std::function<void()> read) {
            assert(id == "default");
            acquisition = std::move(read);
            return true;
        }, "default");
        for (const std::string path : {
                "/api/epg/now-next?channelId=mock-channel-1",
                "/api/epg/time-window?channelId=mock-channel-1&timespan=7200",
                "/api/epg/channel-window?channelId=mock-channel-1&limit=2",
                "/api/epg/search?query=Tatort&backend=default",
                "/api/epg/search?query=Tatort&timespan=0"}) {
            HttpServerRequest read;
            read.method = "GET";
            read.path = path;
            authorize(read);
            const auto synchronous = server.handleRequest(read);
            assert(synchronous.statusCode == (path.find("timespan=0") != std::string::npos ? 400 : 200));
            read.deferLiveTimerRead = true;
            auto pending = server.handleRequest(read);
            assert(pending.deferredProviderRead && acquisition);
            auto complete = std::move(pending.deferredProviderRead);
            assert(!complete(pending, false));
            acquisition();
            acquisition = {};
            assert(complete(pending, false));
            assert(pending.statusCode == synchronous.statusCode);
            assert(pending.body == synchronous.body);
            assert(pending.headers.at("Content-Type") == synchronous.headers.at("Content-Type"));
            assert(pending.headers.count("X-Request-ID") == 1);
            read.headers.clear();
            const auto rejected = server.handleRequest(read);
            assert(rejected.statusCode == 401 && !rejected.deferredProviderRead && !acquisition);
        }
        router.setCacheRefreshScheduler({});
        std::cout << "LEGACY_EPG_DEFERRED_ROUTE_RESPONSE_EQUIVALENCE=PASS" << std::endl;
    }
    // Exercise the actual HTTP server account repository and API router,
    // not a mock native authentication callback.
    HumanAccountRepository localAccounts(db);
    SecurityIdentityProvisioningRepository localIdentities(db);
    SecurityPermissionGrantRepository localGrants(db);
    assert(db.execute("BEGIN IMMEDIATE"));
    assert(localIdentities.ensureHumanCredentialInActiveTransaction(
        nativeActor,"Native OSD fixture",nativeActor+"-credential","human-password"));
    assert(localAccounts.ensureAccountInActiveTransaction(
        nativeAccount,nativeActor,"Native OSD fixture"));
    assert(db.execute("COMMIT"));
    assert(localGrants.ensureGrant(nativeActor,"recordings.view","default"));
    assert(localGrants.ensureGrant(nativeActor,"epg.view","default"));
    assert(localGrants.ensureGrant(nativeActor,"media.recording.play","default"));
    HttpServerRequest localRequest;
    localRequest.method="GET";
    localRequest.path="/api/vdr/recordings/query?backend=default&limit=1&offset=0";
    localRequest.headers["X-Local-OSD-Peer"]="true";
    assert(server.handleRequest(localRequest).statusCode==401);
    localRequest.localOsdPeer=true;
    const auto localResponse=server.handleRequest(localRequest);
    HttpServerRequest ordinaryRequest=localRequest;
    ordinaryRequest.localOsdPeer=false;
    authorize(ordinaryRequest);
    const auto ordinaryResponse=server.handleRequest(ordinaryRequest);
    assert(localResponse.statusCode==200 && ordinaryResponse.statusCode==200);
    assert(localResponse.body==ordinaryResponse.body);
    localRequest.path="/api/vdr/recordings/query?backend=secondary&limit=1";
    assert(server.handleRequest(localRequest).statusCode==403);
    localRequest.method="POST";
    localRequest.path="/api/media/continue-watching";
    localRequest.body=R"({"operation":"list","backendId":"default"})";
    const auto history=server.handleRequest(localRequest);
    // This fixture does not install the ContinueWatching runtime; it must
    // nevertheless reach the same history owner (not an authentication error).
    assert(history.statusCode!=401 && history.statusCode!=403 && history.statusCode!=404);
    localRequest.body=R"({"operation":"clear","backendId":"default"})";
    assert(server.handleRequest(localRequest).statusCode==404);
    localRequest.method="GET";localRequest.body.clear();
    localRequest.path="/api/v1/accounts";
    assert(server.handleRequest(localRequest).statusCode==404);
    const auto existingAccount=localAccounts.findByAccountId(nativeAccount);
    assert(existingAccount.status==HumanAccountRepositoryStatus::ok);
    assert(db.execute("BEGIN IMMEDIATE"));
    assert(localAccounts.setActiveInActiveTransaction(nativeAccount,
        existingAccount.account.revision,false)==HumanAccountRepositoryStatus::ok);
    assert(db.execute("COMMIT"));
    localRequest.path="/api/vdr/recordings/query?backend=default&limit=1";
    assert(server.handleRequest(localRequest).statusCode==401);
    ::unsetenv("VDR_SUITE_LOCAL_OSD_ACCOUNT_ID");

    // Exercise real HTTP dispatch and byte-preserving response mapping with
    // an isolated callback. Provider/filesystem behavior has its own test.
    unsigned pictureReads = 0;
    const std::string jpeg("\xff\xd8\xff\0\x01",5);
    server.setImageGalleryApi({},[&](const RequestSecurityContext& actor,const std::string& path) {
        assert(actor.authenticated());
        ++pictureReads;
        if (path.find("/photo?") != std::string::npos ||
            path.find("/preview?") != std::string::npos)
            return ApiResponse{200,"image/jpeg",jpeg,{{"Cache-Control","no-store"}}};
        return ApiResponse{200,"application/json",R"({"entries":[]})",{}};
    });
    for (const std::string endpoint : {"library","browse","preview","photo"}) {
        HttpServerRequest picture;
        picture.method = "GET";
        picture.path = "/api/v1/addons/image/" + endpoint + "?backendId=default";
        if (endpoint == "library") picture.path += "&sample=1";
        else picture.path += "&sourceId=pictures&path=Urlaub.jpg";
        const auto before = pictureReads;
        assert(server.handleRequest(picture).statusCode == 401);
        assert(pictureReads == before);
        authorize(picture);
        const auto allowed = server.handleRequest(picture);
        assert(allowed.statusCode == 200 && pictureReads == before + 1);
        if (endpoint == "preview" || endpoint == "photo") {
            assert(allowed.headers.at("Content-Type") == "image/jpeg");
            assert(allowed.headers.at("Cache-Control") == "no-store");
            assert(allowed.body == jpeg);
        }
        picture.path += "&backendId=default";
        assert(server.handleRequest(picture).statusCode == 400);
        assert(pictureReads == before + 1);
    }

    HttpServerRequest fullPhoto;
    fullPhoto.method = "GET";
    fullPhoto.path = "/api/v1/addons/image/preview?backendId=default&sourceId=pictures&path=Urlaub.jpg&variant=fullscreen";
    const auto beforeFull = pictureReads;
    assert(server.handleRequest(fullPhoto).statusCode == 401);
    assert(pictureReads == beforeFull);
    authorize(fullPhoto);
    assert(server.handleRequest(fullPhoto).statusCode == 200 && pictureReads == beforeFull + 1);

    // Weather uses existing backend read authorization and administrator
    // browser settings/activation admission, not a separate grant.
    unsigned weatherReads=0,weatherWrites=0,weatherActivations=0;
    bool weatherComplete=false;
    server.setWeatherApi(
        [&](const RequestSecurityContext& actor,const std::string& path,DeferredProviderRead* pending)->ApiResponse {
            assert(actor.authenticated()&&path=="/api/v1/addons/weather/forecast?backendId=default");
            ++weatherReads;
            if(pending) {
                *pending=[&](bool cancelled)->std::optional<ApiResponse> {
                    if(cancelled)return ApiResponse{503,"application/json","{}",{}};
                    if(!weatherComplete)return std::nullopt;
                    return ApiResponse{200,"application/json",R"({"enabled":true})",{{"Cache-Control","no-store"}}};
                };
                return {};
            }
            return ApiResponse{200,"application/json",R"({"enabled":true})",{{"Cache-Control","no-store"}}};
        },
        [&](const RequestSecurityContext&,const std::string&,const std::string&,const std::string&) {
            ++weatherWrites;return ApiResponse{200,"application/json","{}",{}};
        });
    server.setWeatherActivation(
        [&](const RequestSecurityContext&,const std::string&) {
            ++weatherActivations;return ApiResponse{200,"application/json","{}",{}};
        },
        [&](const RequestSecurityContext&,const std::string&) {
            ++weatherActivations;return ApiResponse{200,"application/json","{}",{}};
        });
    HttpServerRequest weather;
    weather.method="GET";weather.path="/api/v1/addons/weather/forecast?backendId=default";
    assert(server.handleRequest(weather).statusCode==401&&weatherReads==0);
    authorize(weather);
    const auto weatherResponse=server.handleRequest(weather);
    assert(weatherResponse.statusCode==200&&weatherReads==1);
    assert(weatherResponse.headers.at("Cache-Control")=="no-store");
    weather.path+="&backendId=secondary";
    assert(server.handleRequest(weather).statusCode==400&&weatherReads==1);
    weather.path="/api/v1/addons/weather/forecast?backendId=default";
    weather.deferLiveTimerRead=true;
    auto pendingWeather=server.handleRequest(weather);
    assert(pendingWeather.deferredProviderRead&&weatherReads==2);
    auto completeWeather=std::move(pendingWeather.deferredProviderRead);
    assert(!completeWeather(pendingWeather,false));
    weatherComplete=true;
    assert(completeWeather(pendingWeather,false)&&pendingWeather.statusCode==200);
    assert(pendingWeather.headers.at("Cache-Control")=="no-store");

    // Basic credentials, even when valid, do not authorize browser-only
    // administrator settings. Never invoke a provider callback on rejection.
    for(const std::string endpoint:{"settings","activation"}) {
        HttpServerRequest adminWeather;
        adminWeather.method="GET";adminWeather.path="/api/v1/addons/weather/"+endpoint+"?backendId=default";
        assert(server.handleRequest(adminWeather).statusCode==401);
        authorize(adminWeather);
        assert(server.handleRequest(adminWeather).statusCode==403);
        adminWeather.method="POST";
        adminWeather.body=R"({"location":null,"updateInterval":null,"apiKey":"fixtureKey123"})";
        assert(server.handleRequest(adminWeather).statusCode==403);
        assert(weatherReads==2&&weatherWrites==0&&weatherActivations==0);
    }

    unsigned musicReads=0;
    server.setMusicReadApi([&](const RequestSecurityContext& actor,const std::string& path) {
        assert(actor.authenticated());
        assert(path.find("?backendId=default")!=std::string::npos);
        ++musicReads;
        if(path.find("/music/artwork?")!=std::string::npos)
            return ApiResponse{200,"image/png",std::string("PNG\0bytes",9),{{"Cache-Control","no-store"}}};
        return ApiResponse{200,"application/json",R"({"enabled":false})",{{"Cache-Control","no-store"}}};
    });
    for(const std::string endpoint:{"capabilities","playback","tracks","artists","albums","genres","playlists","artwork","queue","lyrics","history"}) {
        HttpServerRequest music;
        music.method="GET";
        music.path="/api/v1/addons/music/"+endpoint+"?backendId=default";
        if(endpoint=="artwork"||endpoint=="lyrics") music.path+="&trackId=17";
        const auto before=musicReads;
        assert(server.handleRequest(music).statusCode==401 && musicReads==before);
        authorize(music);
        const auto allowed=server.handleRequest(music);
        assert(allowed.statusCode==200 && musicReads==before+1);
        if(endpoint=="artwork") assert(allowed.headers.at("Content-Type")=="image/png" && allowed.body==std::string("PNG\0bytes",9));
        assert(allowed.headers.at("Cache-Control")=="no-store");
        music.path+="&backendId=secondary";
        assert(server.handleRequest(music).statusCode==400 && musicReads==before+1);
    }

    // Authorization remains synchronous; native Music acquisition may be
    // deferred without publishing a placeholder or corrupting binary images.
    unsigned deferredMusicReads=0;
    bool musicComplete=false;
    server.setMusicReadApi([&](const RequestSecurityContext& actor,const std::string& path,
                               DeferredProviderRead* pending) -> ApiResponse {
        assert(actor.authenticated() && path.find("/music/artwork?")!=std::string::npos);
        assert(pending);
        ++deferredMusicReads;
        *pending=[&](bool cancelled) -> std::optional<ApiResponse> {
            if(cancelled) return ApiResponse{503,"application/json","{}",{}};
            if(!musicComplete) return std::nullopt;
            return ApiResponse{200,"image/png",std::string("PNG\0bytes",9),
                {{"Cache-Control","no-store"}}};
        };
        return {};
    });
    HttpServerRequest musicImage;
    musicImage.method="GET";
    musicImage.path="/api/v1/addons/music/artwork?backendId=default&trackId=17";
    musicImage.deferLiveTimerRead=true;
    assert(server.handleRequest(musicImage).statusCode==401 && deferredMusicReads==0);
    authorize(musicImage);
    auto pendingMusic=server.handleRequest(musicImage);
    assert(pendingMusic.deferredProviderRead && deferredMusicReads==1);
    auto completeMusic=std::move(pendingMusic.deferredProviderRead);
    assert(!completeMusic(pendingMusic,false));
    musicComplete=true;
    assert(completeMusic(pendingMusic,false));
    assert(pendingMusic.statusCode==200 && pendingMusic.body==std::string("PNG\0bytes",9));
    assert(pendingMusic.headers.at("Content-Type")=="image/png");
    assert(pendingMusic.headers.at("Cache-Control")=="no-store");

    unsigned musicWrites=0;
    server.setMusicMutationApi([&](const RequestSecurityContext& actor,const std::string& path,
                                    const std::string& body,const std::string& backend) {
        assert(actor.authenticated() && backend=="default");
        assert(path.find("?backendId=default")!=std::string::npos);
        assert(body==R"({"action":"pause"})");
        ++musicWrites;
        return ApiResponse{202,"application/json",R"({"status":"accepted"})",{{"Cache-Control","no-store"}}};
    });
    for(const std::string endpoint:{"control","play","edit","scan"}) {
        HttpServerRequest music;
        music.method="POST"; music.path="/api/v1/addons/music/"+endpoint+"?backendId=default";
        music.body=R"({"action":"pause"})";
        const auto before=musicWrites;
        assert(server.handleRequest(music).statusCode==401 && musicWrites==before);
        authorize(music);
        const auto accepted=server.handleRequest(music);
        assert(accepted.statusCode==202 && musicWrites==before+1);
        music.path+="&backendId=secondary";
        assert(server.handleRequest(music).statusCode==400 && musicWrites==before+1);
    }

    // Verify the productive browser route and existing admission gate.
    HttpServerRequest unauthenticatedLive;
    unauthenticatedLive.method = "GET";
    unauthenticatedLive.path = "/api/vdr/live";
    const auto rejectedLive = server.handleRequest(unauthenticatedLive);
    assert(rejectedLive.statusCode != 200);
    assert(!rejectedLive.browserEventSubscription);
    unauthenticatedLive.path = "/api/v1/browser/events";
    const auto rejectedVersionedLive = server.handleRequest(unauthenticatedLive);
    assert(rejectedVersionedLive.statusCode == 401);
    assert(!rejectedVersionedLive.browserEventSubscription);

    liveTransport.publish(LiveUpdateEvent(1, 1, {"recordings"}, "default"));
    liveTransport.publish(LiveUpdateEvent(2, 2, {"timers"}, "secondary"));
    HttpServerRequest authenticatedLive;
    authenticatedLive.method = "GET";
    authenticatedLive.path = "/api/v1/browser/events";
    authorize(authenticatedLive);
    authenticatedLive.headers["last-event-id"] =
        liveTransport.daemonEpoch() + ":1";
    const auto replay = server.handleRequest(authenticatedLive);
    assert(replay.statusCode == 200);
    assert(replay.headers.at("Content-Type") == "text/event-stream");
    assert(replay.body.empty());
    assert(replay.browserEventSubscription);
    std::string browserFrame;
    assert(replay.browserEventSubscription->next(
        browserFrame, std::chrono::milliseconds(10)));
    assert(browserFrame.find("\"backendId\":\"secondary\"") != std::string::npos);
    assert(browserFrame.find("id: " + liveTransport.daemonEpoch() + ":1\n") ==
           std::string::npos);
    assert(browserFrame.find("id: " + liveTransport.daemonEpoch() + ":2\n") !=
           std::string::npos);
    auto legacyLive = authenticatedLive;
    legacyLive.path = "/api/vdr/live";
    const auto legacyReplay = server.handleRequest(legacyLive);
    assert(legacyReplay.statusCode == 200 && legacyReplay.browserEventSubscription);
    std::string legacyFrame;
    assert(legacyReplay.browserEventSubscription->next(
        legacyFrame, std::chrono::milliseconds(10)));
    assert(legacyFrame == browserFrame);
    legacyReplay.browserEventSubscription->close();
    auto invalidMethod = authenticatedLive;
    invalidMethod.method = "POST";
    const auto rejectedMethod = server.handleRequest(invalidMethod);
    assert(rejectedMethod.statusCode == 405);
    assert(!rejectedMethod.browserEventSubscription);
    liveTransport.publish(LiveUpdateEvent(3, 3, {"continueWatching", "music"}, "default"));
    assert(replay.browserEventSubscription->next(
        browserFrame, std::chrono::milliseconds(10)));
    assert(browserFrame.find("\"changedDomains\":[\"continueWatching\",\"music\"]") !=
           std::string::npos);
    authenticatedLive.headers["last-event-id"] = "invalid";
    const auto invalidLive = server.handleRequest(authenticatedLive);
    assert(invalidLive.browserEventSubscription);
    assert(invalidLive.browserEventSubscription->next(
        browserFrame, std::chrono::milliseconds(10)));
    assert(browserFrame.find("event: resync") != std::string::npos);
    replay.browserEventSubscription->close();
    invalidLive.browserEventSubscription->close();

    // Public-v1 M2: HTTP route must reject duplicate/encoded-alias EPG
    // identities rather than accepting RestQueryParameters' last value.
    // All examples retain the same authorized backend and valid image IDs.
    for (const std::string& target : {
        std::string("/api/v1/epg/artwork?backendId=default&channelId=S19.2E-1-100&eventId=42&channelId=other"),
        std::string("/api/v1/epg/preferred-artwork?backendId=default&channelId=S19.2E-1-100&eventId=42&eventId=43"),
        std::string("/api/v1/epg/preferred-artwork?backendId=default&channelId=S19.2E-1-100&eventId=42&%65ventId=43"),
        std::string("/api/v1/epg/artwork?backendId=default&channelId=S19.2E-1-100&eventId=42&unknown=1"),
        std::string("/api/v1/epg/artwork?backendId=default&channelId=S19.2E-1-100&eventId=42&variant=other"),
        std::string("/api/v1/epg/preferred-artwork?backendId=default&channelId=S19.2E-1-100&eventId=42&variant=home&variant=home")
    })
    {
        HttpServerRequest artworkRequest;
        artworkRequest.method = "GET";
        artworkRequest.path = target;
        authorize(artworkRequest);
        const HttpServerResponse artworkResponse =
            server.handleRequest(artworkRequest);
        assertJsonResponse(artworkResponse, 400);
        assert(artworkResponse.body.find("invalid_epg_artwork_scope") !=
            std::string::npos);
    }

    for (const auto* route : {"/api/v1/epg/artwork", "/api/v1/epg/preferred-artwork"})
    {
        HttpServerRequest artworkRequest;
        artworkRequest.method = "GET";
        artworkRequest.path = std::string(route) +
            "?backendId=default&channelId=S19.2E-1-100&eventId=42";
        authorize(artworkRequest);
        const auto original = server.handleRequest(artworkRequest);
        artworkRequest.path += "&variant=home";
        const auto previewSource = server.handleRequest(artworkRequest);
        assert(original.statusCode != 400);
        assert(previewSource.statusCode == original.statusCode);
        assert(previewSource.body == original.body);
    }

    // The Genre variant is valid only on preferred-artwork and reuses
    // the direct image owner if no portrait is materialized in the index.
    HttpServerRequest genreArtworkRequest;
    genreArtworkRequest.method = "GET";
    genreArtworkRequest.path = "/api/v1/epg/artwork?backendId=default&channelId=S19.2E-1-100&eventId=42";
    authorize(genreArtworkRequest);
    const auto directGenreFallback = server.handleRequest(genreArtworkRequest);
    genreArtworkRequest.path = "/api/v1/epg/preferred-artwork?backendId=default&channelId=S19.2E-1-100&eventId=42&variant=genre";
    const auto selectedGenreArtwork = server.handleRequest(genreArtworkRequest);
    assert(selectedGenreArtwork.statusCode == directGenreFallback.statusCode);
    assert(selectedGenreArtwork.body == directGenreFallback.body);
    genreArtworkRequest.path = "/api/v1/epg/artwork?backendId=default&channelId=S19.2E-1-100&eventId=42&variant=genre";
    assertJsonResponse(server.handleRequest(genreArtworkRequest), 400);

    HttpServerRequest anonymousFrontendRequest;
    anonymousFrontendRequest.method = "GET";
    anonymousFrontendRequest.path = "/";
    const HttpServerResponse anonymousFrontendResponse =
        server.handleRequest(anonymousFrontendRequest);
    assert(anonymousFrontendResponse.statusCode == 200);
    assert(anonymousFrontendResponse.headers.at("Content-Type") ==
        "text/html; charset=utf-8");
    assert(anonymousFrontendResponse.headers.find("WWW-Authenticate") ==
        anonymousFrontendResponse.headers.end());
    assert(anonymousFrontendResponse.body.find("<!doctype html>") !=
        std::string::npos);

    HttpServerRequest anonymousFrontendAssetRequest;
    anonymousFrontendAssetRequest.method = "GET";
    anonymousFrontendAssetRequest.path = "/frontend/style.css";
    const HttpServerResponse anonymousFrontendAssetResponse =
        server.handleRequest(anonymousFrontendAssetRequest);
    assert(anonymousFrontendAssetResponse.statusCode == 200);
    assert(anonymousFrontendAssetResponse.headers.at("Content-Type") ==
        "text/css; charset=utf-8");
    assert(anonymousFrontendAssetResponse.headers.find("WWW-Authenticate") ==
        anonymousFrontendAssetResponse.headers.end());

    assert(anonymousFrontendResponse.body.find("../frontend/manifest.webmanifest") != std::string::npos);
    assert(anonymousFrontendResponse.body.find("../frontend/pwa-register.js") != std::string::npos);
    anonymousFrontendAssetRequest.path = "/frontend/manifest.webmanifest";
    const auto manifestResponse = server.handleRequest(anonymousFrontendAssetRequest);
    assert(manifestResponse.statusCode == 200);
    assert(manifestResponse.headers.at("Content-Type") == "application/manifest+json; charset=utf-8");
    assert(manifestResponse.body.find("\"start_url\": \"./\"") != std::string::npos);
    assert(anonymousFrontendResponse.body.find("vdr-suite-pwa-install-button") != std::string::npos);
    for (const auto* iconPath : {"/frontend/pwa-icon-192.png", "/frontend/pwa-icon-512.png"})
    {
        anonymousFrontendAssetRequest.path = iconPath;
        const auto icon = server.handleRequest(anonymousFrontendAssetRequest);
        assert(icon.statusCode == 200);
        assert(icon.headers.at("Content-Type") == "image/png");
        assert(icon.body.size() > 24 && icon.body.compare(0, 8, "\x89PNG\r\n\x1a\n", 8) == 0);
        assert(manifestResponse.body.find(std::string(iconPath).substr(10)) != std::string::npos);
    }
    anonymousFrontendAssetRequest.path = "/frontend/service-worker.js";
    const auto workerResponse = server.handleRequest(anonymousFrontendAssetRequest);
    assert(workerResponse.statusCode == 200);
    assert(workerResponse.headers.at("Content-Type") == "application/javascript; charset=utf-8");
    assert(workerResponse.headers.at("Cache-Control") == "no-cache");
    assert(workerResponse.body.find("vdr-suite-pwa-shell:") != std::string::npos);
    anonymousFrontendAssetRequest.path = "/frontend/pwa-register.js";
    const auto registrationResponse = server.handleRequest(anonymousFrontendAssetRequest);
    assert(registrationResponse.statusCode == 200);
    assert(registrationResponse.body.find("serviceWorker.register") != std::string::npos);

    assert(anonymousFrontendResponse.body.find("../frontend/platform/home-persistence.js") != std::string::npos);
    anonymousFrontendAssetRequest.path = "/frontend/platform/home-persistence.js";
    const auto persistenceResponse = server.handleRequest(anonymousFrontendAssetRequest);
    assert(persistenceResponse.statusCode == 200);
    assert(persistenceResponse.headers.at("Content-Type") == "application/javascript; charset=utf-8");
    assert(persistenceResponse.body.find("VdrSuiteHomePersistence") != std::string::npos);
    anonymousFrontendAssetRequest.path = "/frontend/platform/home-cache-runtime.js";
    const auto homeCacheResponse = server.handleRequest(anonymousFrontendAssetRequest);
    assert(homeCacheResponse.statusCode == 200);
    assert(homeCacheResponse.body.find("VdrSuiteHomeCache") != std::string::npos);

    HttpServerRequest anonymousApiRequest;
    anonymousApiRequest.method = "GET";
    anonymousApiRequest.path = "/api/backends";
    const HttpServerResponse anonymousApiResponse =
        server.handleRequest(anonymousApiRequest);
    assertJsonResponse(anonymousApiResponse, 401);
    assert(anonymousApiResponse.headers.find("WWW-Authenticate") ==
        anonymousApiResponse.headers.end());
    assert(anonymousApiResponse.body.find(
        "\"code\":\"authentication_required\"") !=
        std::string::npos);

    HttpServerRequest anonymousOperationRequest;
    anonymousOperationRequest.method = "GET";
    anonymousOperationRequest.path =
        "/api/v1/operations/http-op-1";
    const HttpServerResponse anonymousOperationResponse =
        server.handleRequest(anonymousOperationRequest);
    assert(anonymousOperationResponse.statusCode == 401);
    assert(
        anonymousOperationResponse.headers.at("Content-Type") ==
        "application/problem+json");
    assert(anonymousOperationResponse.body.find(
        "\"code\":\"unauthorized\"") !=
        std::string::npos);

    HttpServerRequest retiredLegacyOperationRequest;
    retiredLegacyOperationRequest.method = "GET";
    retiredLegacyOperationRequest.path =
        "/api/v1/operations/http-op-1";
    authorizeRetiredLegacy(retiredLegacyOperationRequest);
    const HttpServerResponse retiredLegacyOperationResponse =
        server.handleRequest(retiredLegacyOperationRequest);
    assert(retiredLegacyOperationResponse.statusCode == 401);

    HttpServerRequest operationRequest;
    operationRequest.method = "GET";
    operationRequest.path =
        "/api/v1/operations/http-op-1";
    authorize(operationRequest);
    const HttpServerResponse operationResponse =
        server.handleRequest(operationRequest);
    assert(operationResponse.statusCode == 200);
    assert(
        operationResponse.headers.at("Content-Type") ==
        "application/json; charset=utf-8");
    assert(operationResponse.headers.find("ETag") !=
        operationResponse.headers.end());
    assert(operationResponse.body.find(
        "\"operationId\":\"http-op-1\"") !=
        std::string::npos);
    assert(operationResponse.body.find(
        "\"state\":\"dispatching\"") !=
        std::string::npos);

    HttpServerRequest conditionalOperationRequest =
        operationRequest;
    conditionalOperationRequest.headers["if-none-match"] =
        operationResponse.headers.at("ETag");
    const HttpServerResponse conditionalOperationResponse =
        server.handleRequest(
            conditionalOperationRequest);
    assert(conditionalOperationResponse.statusCode == 304);
    assert(conditionalOperationResponse.body.empty());
    assert(conditionalOperationResponse.headers.at("ETag") ==
        operationResponse.headers.at("ETag"));

    // SSE for an Operation is authorized via its existing actor-owned GET.
    const std::string eventPath =
        "/api/v1/operations/op_12345678901234567890123456789012/events";
    HttpServerRequest anonymousEventRequest;
    anonymousEventRequest.method = "GET";
    anonymousEventRequest.path = eventPath;
    const auto anonymousEvent = server.handleRequest(anonymousEventRequest);
    assert(anonymousEvent.statusCode == 401 &&
           !anonymousEvent.deviceEventSubscription);
    HttpServerRequest foreignEvent = operationRequest;
    foreignEvent.path = "/api/v1/operations/op_aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa/events";
    assert(server.handleRequest(foreignEvent).statusCode == 404);
    HttpServerRequest permittedEvent = operationRequest;
    permittedEvent.path = eventPath;
    const auto stream = server.handleRequest(permittedEvent);
    assert(stream.statusCode == 200);
    assert(stream.headers.at("Content-Type") == "text/event-stream");
    assert(stream.deviceEventSubscription);
    std::string eventFrame;
    assert(stream.deviceEventSubscription->next(
        eventFrame, std::chrono::milliseconds(10)));
    assert(eventFrame.find("event: hello") != std::string::npos);
    eventHub->publishOperation("op_aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    assert(stream.deviceEventSubscription->next(
        eventFrame, std::chrono::milliseconds(10)));
    assert(eventFrame.empty());
    eventHub->publishOperation("op_12345678901234567890123456789012");
    assert(stream.deviceEventSubscription->next(
        eventFrame, std::chrono::milliseconds(10)));
    assert(eventFrame.find("event: operation") != std::string::npos);
    assert(eventFrame.find("op_12345678901234567890123456789012") !=
           std::string::npos);
    stream.deviceEventSubscription->close();

    HttpServerRequest dashboardRequest;
    dashboardRequest.method = "GET";
    dashboardRequest.path = "/api/dashboard";
    authorize(dashboardRequest);
    HttpServerResponse dashboardResponse =
        server.handleRequest(dashboardRequest);
    assertJsonResponse(dashboardResponse, 200);
    assert(dashboardResponse.body.find("\"jobs\"") != std::string::npos);
    assert(dashboardResponse.body.find("\"recordings\"") != std::string::npos);

    HttpServerRequest vdrStatusRequest;
    vdrStatusRequest.method = "GET";
    vdrStatusRequest.path = "/api/vdr/status";
    authorize(vdrStatusRequest);
    HttpServerResponse vdrStatusResponse =
        server.handleRequest(vdrStatusRequest);
    assertJsonResponse(vdrStatusResponse, 200);
    assert(vdrStatusResponse.body.find("\"mode\":\"http-server-snapshot\"") != std::string::npos);
    assert(vdrStatusResponse.body.find("\"host\":\"http-server-host\"") != std::string::npos);

    HttpServerRequest backendHealthRequest;
    backendHealthRequest.method = "GET";
    backendHealthRequest.path = "/api/backends/default/health";
    authorize(backendHealthRequest);
    HttpServerResponse backendHealthResponse =
        server.handleRequest(backendHealthRequest);
    assertJsonResponse(backendHealthResponse, 200);
    assert(backendHealthResponse.body.find("\"backendId\":\"default\"") != std::string::npos);
    assert(backendHealthResponse.body.find("\"snapshotAvailable\":true") != std::string::npos);

    HttpServerRequest runtimeSummaryRequest;
    runtimeSummaryRequest.method = "GET";
    runtimeSummaryRequest.path = "/api/runtime/summary";
    authorize(runtimeSummaryRequest);
    HttpServerResponse runtimeSummaryResponse =
        server.handleRequest(runtimeSummaryRequest);
    assertJsonResponse(runtimeSummaryResponse, 200);
    assert(runtimeSummaryResponse.body.find("\"summaries\"") != std::string::npos);
    assert(runtimeSummaryResponse.body.find("\"count\":2") != std::string::npos);

    HttpServerRequest dashboardQueryRequest;
    dashboardQueryRequest.method = "GET";
    dashboardQueryRequest.path = "/api/dashboard?ignored=true";
    authorize(dashboardQueryRequest);
    HttpServerResponse dashboardQueryResponse =
        server.handleRequest(dashboardQueryRequest);
    assertJsonResponse(dashboardQueryResponse, 200);
    assert(dashboardQueryResponse.body.find("\"jobs\"") != std::string::npos);

    HttpServerRequest epgQueryRequest;
    epgQueryRequest.method = "GET";
    epgQueryRequest.path = "/api/epg/now-next?channelId=1&from=123";
    authorize(epgQueryRequest);
    HttpServerResponse epgQueryResponse =
        server.handleRequest(epgQueryRequest);
    assertJsonResponse(epgQueryResponse, 200);
    assert(epgQueryResponse.body.find("\"events\"") != std::string::npos);

    HttpServerRequest discoveryRequest;
    discoveryRequest.method = "GET";
    discoveryRequest.path = "/api/searchtimers/discovery?backend=http-server";
    authorize(discoveryRequest);
    HttpServerResponse discoveryResponse =
        server.handleRequest(discoveryRequest);
    assertEmptyDiscoveryResponse(
        discoveryResponse,
        "http-server");

    HttpServerRequest vdrDiscoveryDefaultRequest;
    vdrDiscoveryDefaultRequest.method = "GET";
    vdrDiscoveryDefaultRequest.path = "/api/vdr/searchtimers/discovery";
    authorize(vdrDiscoveryDefaultRequest);
    HttpServerResponse vdrDiscoveryDefaultResponse =
        server.handleRequest(vdrDiscoveryDefaultRequest);
    assertEmptyDiscoveryResponse(
        vdrDiscoveryDefaultResponse,
        "default");

    HttpServerRequest vdrDiscoveryBackendRequest;
    vdrDiscoveryBackendRequest.method = "GET";
    vdrDiscoveryBackendRequest.path = "/api/vdr/searchtimers/discovery?backend=ferienhaus";
    authorize(vdrDiscoveryBackendRequest);
    HttpServerResponse vdrDiscoveryBackendResponse =
        server.handleRequest(vdrDiscoveryBackendRequest);
    assertEmptyDiscoveryResponse(
        vdrDiscoveryBackendResponse,
        "ferienhaus");

    HttpServerRequest discoveryPostRequest;
    discoveryPostRequest.method = "POST";
    discoveryPostRequest.path = "/api/searchtimers/discovery";
    discoveryPostRequest.body = "{\"ignored\":true}";
    authorize(discoveryPostRequest);
    HttpServerResponse discoveryPostResponse =
        server.handleRequest(discoveryPostRequest);
    assertJsonResponse(discoveryPostResponse, 503);
    assert(discoveryPostResponse.body.find(
        "security_policy_not_migrated") != std::string::npos);

    HttpServerRequest missingRequest;
    missingRequest.method = "GET";
    missingRequest.path = "/api/missing";
    authorize(missingRequest);
    HttpServerResponse missingResponse =
        server.handleRequest(missingRequest);
    assertJsonResponse(missingResponse, 404);
    assert(missingResponse.body == "{\"error\":\"not found\"}");

    HttpServerRequest missingLogoRequest;
    missingLogoRequest.method = "GET";
    missingLogoRequest.path = "/channel-logos/definitely-missing-logo.png";
    HttpServerResponse missingLogoResponse =
        server.handleRequest(missingLogoRequest);
    assert(missingLogoResponse.statusCode == 204);
    assert(missingLogoResponse.headers.at("Content-Type") == "image/png");
    assert(missingLogoResponse.headers.at("Cache-Control") == "public, max-age=300");
    assert(missingLogoResponse.headers.find("WWW-Authenticate") ==
        missingLogoResponse.headers.end());
    assert(missingLogoResponse.body.empty());

    // Exercise the actual anonymous asset handler and configured-root priority.
    char logoTemp[] = "/tmp/vdr-suite-channel-logos-XXXXXX";
    char* logoBase = mkdtemp(logoTemp);
    assert(logoBase != nullptr);
    const std::string configuredRoot = std::string(logoBase) + "/root";
    const std::string configuredCache = std::string(logoBase) + "/cache";
    assert(::mkdir(configuredRoot.c_str(), 0700) == 0);
    assert(::mkdir(configuredCache.c_str(), 0700) == 0);
    const std::string pngName = "/das erste hd.png";
    {
        std::ofstream png(configuredRoot + pngName, std::ios::binary);
        png << "configured-root-logo";
        assert(png.good());
    }
    {
        std::ofstream png(configuredCache + pngName, std::ios::binary);
        png << "cache-logo";
        assert(png.good());
    }
    {
        std::ofstream svg(configuredRoot + "/zdf_neo.svg");
        svg << "<svg xmlns=\"http://www.w3.org/2000/svg\"/>";
        assert(svg.good());
    }
    assert(setenv("VDR_SUITE_CHANNEL_LOGO_ROOT", configuredRoot.c_str(), 1) == 0);
    assert(setenv("VDR_SUITE_CHANNEL_LOGO_CACHE", configuredCache.c_str(), 1) == 0);

    HttpServerRequest foundLogo;
    foundLogo.method = "GET";
    foundLogo.path = "/channel-logos/das%20erste%20hd.png";
    const auto foundLogoResponse = server.handleRequest(foundLogo);
    assert(foundLogoResponse.statusCode == 200);
    assert(foundLogoResponse.body == "configured-root-logo");
    assert(foundLogoResponse.headers.at("Content-Type") == "image/png");
    assert(foundLogoResponse.headers.at("Cache-Control") == "public, max-age=3600");

    foundLogo.path = "/channel-logos/zdf_neo.svg";
    const auto svgLogoResponse = server.handleRequest(foundLogo);
    assert(svgLogoResponse.statusCode == 200);
    assert(svgLogoResponse.headers.at("Content-Type") == "image/svg+xml");
    assert(svgLogoResponse.headers.at("Cache-Control") == "public, max-age=3600");

    foundLogo.path = "/channel-logos/%2e%2e/hidden.png";
    assert(server.handleRequest(foundLogo).statusCode == 404);
    foundLogo.path = "/channel-logos/unknown-extension.jpg";
    assert(server.handleRequest(foundLogo).statusCode == 404);

    unsetenv("VDR_SUITE_CHANNEL_LOGO_ROOT");
    unsetenv("VDR_SUITE_CHANNEL_LOGO_CACHE");
    assert(std::remove((configuredRoot + pngName).c_str()) == 0);
    assert(std::remove((configuredCache + pngName).c_str()) == 0);
    assert(std::remove((configuredRoot + "/zdf_neo.svg").c_str()) == 0);
    assert(::rmdir(configuredRoot.c_str()) == 0);
    assert(::rmdir(configuredCache.c_str()) == 0);
    assert(::rmdir(logoBase) == 0);

    HttpServerRequest postRequest;
    postRequest.method = "POST";
    postRequest.path = "/api/dashboard";
    postRequest.body = "{\"ignored\":true}";
    authorize(postRequest);
    HttpServerResponse postResponse =
        server.handleRequest(postRequest);
    assertJsonResponse(postResponse, 503);
    assert(postResponse.body.find(
        "security_policy_not_migrated") != std::string::npos);

    HttpServerRequest validationRequest;
    validationRequest.method = "POST";
    validationRequest.path = "/api/recordings/actions/validate";
    validationRequest.body =
        "{"
        "\"backendId\":\"default\","
        "\"recordingId\":\"http-recording-1\","
        "\"action\":\"MOVE\","
        "\"dryRun\":true,"
        "\"targetPath\":\"/srv/vdr/video/archive\""
        "}";
    authorize(validationRequest);
    HttpServerResponse validationResponse =
        server.handleRequest(validationRequest);
    assertJsonResponse(validationResponse, 200);
    assert(validationResponse.body.find("\"valid\":true") != std::string::npos);
    assert(validationResponse.body.find("\"dryRun\":true") != std::string::npos);
    assert(validationResponse.body.find("\"wouldCreateJob\":false") != std::string::npos);
    assert(validationResponse.body.find("\"recordingId\":\"http-recording-1\"") != std::string::npos);
    assert(validationResponse.body.find("\"requiredCapabilities\":[\"recording.action.move\"]")
           != std::string::npos);
    assert(validationResponse.body.find("\"warnings\":[\"dry-run only\"]")
           != std::string::npos);

    HttpServerRequest vdrValidationRequest;
    vdrValidationRequest.method = "POST";
    vdrValidationRequest.path = "/api/vdr/recordings/actions/validate";
    vdrValidationRequest.body =
        "{"
        "\"backendId\":\"default\","
        "\"recordingId\":\"http-recording-2\","
        "\"action\":\"DELETE\","
        "\"dryRun\":true"
        "}";
    authorize(vdrValidationRequest);
    HttpServerResponse vdrValidationResponse =
        server.handleRequest(vdrValidationRequest);
    assertJsonResponse(vdrValidationResponse, 200);
    assert(vdrValidationResponse.body.find("\"valid\":true") != std::string::npos);
    assert(vdrValidationResponse.body.find("\"recordingId\":\"http-recording-2\"") != std::string::npos);
    assert(vdrValidationResponse.body.find("\"requiredCapabilities\":[\"recording.action.delete\"]")
           != std::string::npos);

    HttpServerRequest unsupportedMethodRequest;
    unsupportedMethodRequest.method = "PUT";
    unsupportedMethodRequest.path = "/api/dashboard";
    authorize(unsupportedMethodRequest);
    HttpServerResponse unsupportedMethodResponse =
        server.handleRequest(unsupportedMethodRequest);
    assertJsonResponse(unsupportedMethodResponse, 405);
    assert(unsupportedMethodResponse.body == "{\"error\":\"method not allowed\"}");

    PublicApiRuntime::instance().resetOperationLookup();

    unsetenv("VDR_SUITE_MANAGED_BASIC_USERNAME");
    unsetenv("VDR_SUITE_MANAGED_BASIC_PASSWORD_HASH");
    unsetenv("VDR_SUITE_MANAGED_BASIC_PERMISSIONS");

    db.close();

    std::cout
        << "test_test_http_server passed"
        << std::endl;

    return 0;
}
