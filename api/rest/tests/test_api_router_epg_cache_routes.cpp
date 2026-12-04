#include "ApiRouter.h"
#include "BackendRegistry.h"
#include "BackendRegistryController.h"
#include "BackendRegistryJsonSerializer.h"
#include "BackendRegistryService.h"
#include "CapabilityController.h"
#include "CapabilityReportBuilder.h"
#include "CapabilityReportJsonSerializer.h"
#include "CapabilityReportService.h"
#include "CapabilityResolver.h"
#include "DashboardController.h"
#include "DashboardFacade.h"
#include "DashboardJsonSerializer.h"
#include "Database.h"
#include "TestDatabasePath.h"
#include "EpgCacheController.h"
#include "JobDashboardService.h"
#include "JobRepository.h"
#include "JobsController.h"
#include "LiveTransportController.h"
#include "MetadataController.h"
#include "MetadataRepository.h"
#include "MockVdrAdapter.h"
#include "RecordingActionBackendExecutorAdapterRegistry.h"
#include "RecordingActionExecutionController.h"
#include "RecordingActionPreviewController.h"
#include "RecordingActionExecutionResultJsonSerializer.h"
#include "RecordingActionExecutionService.h"
#include "RecordingActionValidationController.h"
#include "RecordingActionValidationRequestParser.h"
#include "RecordingActionValidationResultJsonSerializer.h"
#include "RecordingActionValidationService.h"
#include "RecordingDashboardService.h"
#include "RecordingRepository.h"
#include "RecordingsController.h"
#include "RuntimeDiagnosticsController.h"
#include "RuntimeDiagnosticsJsonSerializer.h"
#include "RuntimeDiagnosticsService.h"
#include "SnapshotAccessService.h"
#include "SnapshotCache.h"
#include "SnapshotCacheService.h"
#include "SnapshotChangeFeed.h"
#include "SnapshotChangeFeedController.h"
#include "SnapshotChangeFeedJsonSerializer.h"
#include "SseLiveTransport.h"
#include "VdrCapabilitySet.h"
#include "VdrController.h"
#include "VdrOverviewJsonSerializer.h"
#include "VdrOverviewService.h"
#include "VdrRecordingQueryController.h"
#include "VdrRecordingQueryResultJsonSerializer.h"
#include "VdrRecordingQueryService.h"
#include "VdrService.h"
#include "VdrSnapshot.h"
#include "VdrSnapshotReadJsonSerializer.h"
#include "VdrSnapshotReadService.h"
#include "VdrTimerActionController.h"
#include "VdrTimerActionExecutionService.h"
#include "VdrTimerActionExecutorAdapterRegistry.h"
#include "VdrTimerActionRequestParser.h"
#include "VdrTimerActionResultJsonSerializer.h"

#include <cassert>
#include <iostream>
#include <string>

class FakeEpgCacheController : public IEpgCacheController
{
public:
    int refreshCalls = 0;
    int statusCalls = 0;
    int nowNextCalls = 0;
    int nowNextArtworkCalls = 0;
    int nowNextPerChannelCalls = 0;
    int windowCalls = 0;

    std::string lastBackendId;
    std::string lastChannelId;
    std::string lastFromTime;
    std::string lastUntilTime;
    int lastEventLimit = 0;
    int lastPerChannelLimit = 0;
    VdrEventQuery lastQuery;

    ApiResponse refreshBackendWindow(
        const std::string& backendId,
        const VdrEventQuery& query) override
    {
        ++refreshCalls;
        lastBackendId = backendId;
        lastQuery = query;

        ApiResponse response;
        response.statusCode = 200;
        response.contentType = "application/json";
        response.body = "{\"route\":\"refresh\"}";
        return response;
    }


    ApiResponse getStatus(
        const std::string& backendId) const override
    {
        FakeEpgCacheController* self =
            const_cast<FakeEpgCacheController*>(this);
        ++self->statusCalls;
        self->lastBackendId = backendId;

        ApiResponse response;
        response.statusCode = 200;
        response.contentType = "application/json";
        response.body = "{\"route\":\"status\"}";
        return response;
    }

    ApiResponse getNowNext(
        const std::string& backendId,
        const std::string& channelId,
        const std::string& fromTime,
        int eventLimit) const override
    {
        FakeEpgCacheController* self =
            const_cast<FakeEpgCacheController*>(this);
        ++self->nowNextCalls;
        self->lastBackendId = backendId;
        self->lastChannelId = channelId;
        self->lastFromTime = fromTime;
        self->lastEventLimit = eventLimit;

        ApiResponse response;
        response.statusCode = 200;
        response.contentType = "application/json";
        response.body = "{\"route\":\"now-next\"}";
        return response;
    }

    ApiResponse getNowNextPerChannel(
        const std::string& backendId,
        const std::string& channelId,
        const std::string& fromTime,
        int perChannelLimit) const override
    {
        FakeEpgCacheController* self =
            const_cast<FakeEpgCacheController*>(this);

        ++self->nowNextPerChannelCalls;
        self->lastBackendId = backendId;
        self->lastChannelId = channelId;
        self->lastFromTime = fromTime;
        self->lastPerChannelLimit = perChannelLimit;

        ApiResponse response;
        response.statusCode = 200;
        response.contentType = "application/json";
        response.body =
            "{\"route\":\"now-next-per-channel\"}";

        return response;
    }


    ApiResponse getNowNextArtworkManifest(
        const std::string& backendId,
        const std::string& channelId,
        const std::string& fromTime,
        int perChannelLimit) const override
    {
        FakeEpgCacheController* self =
            const_cast<FakeEpgCacheController*>(this);

        ++self->nowNextArtworkCalls;
        self->lastBackendId = backendId;
        self->lastChannelId = channelId;
        self->lastFromTime = fromTime;
        self->lastEventLimit = perChannelLimit;

        ApiResponse response;
        response.statusCode = 200;
        response.contentType = "application/json";
        response.body =
            "{\"route\":\"now-next-artwork\"}";
        return response;
    }

    ApiResponse getWindow(
        const std::string& backendId,
        const std::string& channelId,
        const std::string& fromTime,
        const std::string& untilTime,
        int eventLimit) const override
    {
        FakeEpgCacheController* self =
            const_cast<FakeEpgCacheController*>(this);
        ++self->windowCalls;
        self->lastBackendId = backendId;
        self->lastChannelId = channelId;
        self->lastFromTime = fromTime;
        self->lastUntilTime = untilTime;
        self->lastEventLimit = eventLimit;

        ApiResponse response;
        response.statusCode = 200;
        response.contentType = "application/json";
        response.body = "{\"route\":\"window\"}";
        return response;
    }
};

static bool contains(
    const std::string& text,
    const std::string& needle)
{
    return text.find(needle) != std::string::npos;
}

int main()
{
    Database db;

    if (!db.open(vdrSuiteTestDatabasePath())) {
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

    SnapshotCache snapshotCache;
    SnapshotCacheService snapshotCacheService(snapshotCache);
    SnapshotAccessService snapshotAccessService(snapshotCacheService);

    VdrSnapshot snapshot;
    snapshot.backendId = "default";
    snapshotCache.update(snapshot);

    VdrSnapshotReadService snapshotReadService(snapshotAccessService);
    VdrSnapshotReadJsonSerializer snapshotReadJsonSerializer;

    VdrOverviewService vdrOverviewService(vdrService);
    VdrOverviewJsonSerializer vdrOverviewJsonSerializer;
    VdrController vdrController(
        vdrOverviewService,
        vdrOverviewJsonSerializer,
        snapshotReadService,
        snapshotReadJsonSerializer);

    VdrRecordingQueryService vdrRecordingQueryService(vdrService);
    VdrRecordingQueryResultJsonSerializer vdrRecordingQueryJsonSerializer;
    VdrRecordingQueryController vdrRecordingQueryController(
        vdrRecordingQueryService,
        vdrRecordingQueryJsonSerializer);

    BackendRegistry backendRegistry;
    BackendNode backend;
    backend.backendId = "default";
    backend.backendName = "Default VDR";
    backend.backendType = "vdr";
    backend.enabled = true;
    backend.online = true;
    backend.capabilities = VdrCapabilitySet::snapshotReadOnly();
    backendRegistry.addBackend(backend);

    BackendRegistryService backendRegistryService(backendRegistry);
    BackendRegistryJsonSerializer backendRegistryJsonSerializer;
    BackendRegistryController backendRegistryController(
        backendRegistryService,
        backendRegistryJsonSerializer);

    VdrCapabilitySet capabilitySet = VdrCapabilitySet::snapshotReadOnly();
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

    RecordingActionRequestPreviewService recordingActionPreviewService;
    RecordingActionRequestPreviewResultJsonSerializer
        recordingActionPreviewJsonSerializer;
    RecordingActionPreviewController recordingActionPreviewController(
        recordingActionPreviewService,
        recordingActionPreviewJsonSerializer,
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
    RuntimeDiagnosticsJsonSerializer runtimeDiagnosticsJsonSerializer;
    RuntimeDiagnosticsController runtimeDiagnosticsController(
        runtimeDiagnosticsService,
        runtimeDiagnosticsJsonSerializer);

    SnapshotChangeFeed snapshotChangeFeed;
    SnapshotChangeFeedJsonSerializer snapshotChangeFeedJsonSerializer;
    SnapshotChangeFeedController snapshotChangeFeedController(
        snapshotChangeFeed,
        snapshotChangeFeedJsonSerializer);

    SseLiveTransport liveTransport;
    LiveTransportController liveTransportController(liveTransport);

    ApiRouter unavailableRouter(
        dashboardController,
        jobsController,
        recordingsController,
        metadataController,
        vdrController,
        vdrRecordingQueryController,
        snapshotReadService,
        nullptr,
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
        liveTransportController);

    const ApiResponse unavailableRefresh = unavailableRouter.handlePost(
        "/api/epg/cache/refresh?backend=home-vdr&channelId=channel-1&from=0&chevents=2",
        "");
    assert(unavailableRefresh.statusCode == 503);
    assert(contains(unavailableRefresh.body, "epg cache unavailable"));

    const ApiResponse unavailableRead = unavailableRouter.handleGet(
        "/api/epg/cache/now-next?backend=home-vdr&channelId=channel-1&fromTime=1000&limit=2");
    assert(unavailableRead.statusCode == 503);
    assert(contains(unavailableRead.body, "epg cache unavailable"));

    const ApiResponse unavailableArtworkManifest =
        unavailableRouter.handleGet(
            "/api/epg/cache/now-next-artwork?"
            "backend=home-vdr&"
            "channelIds=channel-1%2Cchannel-2&"
            "fromTime=1000&"
            "perChannelLimit=2");

    assert(unavailableArtworkManifest.statusCode == 503);
    assert(contains(
        unavailableArtworkManifest.body,
        "epg cache unavailable"));

    const ApiResponse unavailableStatus = unavailableRouter.handleGet(
        "/api/epg/cache/status?backend=home-vdr");
    assert(unavailableStatus.statusCode == 503);
    assert(contains(unavailableStatus.body, "epg cache unavailable"));

    FakeEpgCacheController fakeEpgCacheController;

    ApiRouter router(
        dashboardController,
        jobsController,
        recordingsController,
        metadataController,
        vdrController,
        vdrRecordingQueryController,
        snapshotReadService,
        nullptr,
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
        nullptr,
        nullptr,
        nullptr,
        &fakeEpgCacheController);

    const ApiResponse refresh = router.handlePost(
        "/api/epg/cache/refresh?backend=home-vdr&channelId=channel-1&from=0&timespan=7200&start=3&limit=4&chevents=2",
        "");

    assert(refresh.statusCode == 200);
    assert(contains(refresh.body, "refresh"));
    assert(fakeEpgCacheController.refreshCalls == 1);
    assert(fakeEpgCacheController.lastBackendId == "home-vdr");
    assert(fakeEpgCacheController.lastQuery.channelId == "channel-1");
    assert(fakeEpgCacheController.lastQuery.from == 0);
    assert(fakeEpgCacheController.lastQuery.timespan == 7200);
    assert(fakeEpgCacheController.lastQuery.start == 3);
    assert(fakeEpgCacheController.lastQuery.limit == 4);
    assert(fakeEpgCacheController.lastQuery.channelEventLimit == 2);

    const ApiResponse status = router.handleGet(
        "/api/epg/cache/status?backend=status-vdr");

    assert(status.statusCode == 200);
    assert(contains(status.body, "status"));
    assert(fakeEpgCacheController.statusCalls == 1);
    assert(fakeEpgCacheController.lastBackendId == "status-vdr");

    const ApiResponse nowNext = router.handleGet(
        "/api/epg/cache/now-next?backend=parents-vdr&channelId=channel-2&fromTime=1000&limit=9");

    assert(nowNext.statusCode == 200);
    assert(contains(nowNext.body, "now-next"));
    assert(fakeEpgCacheController.nowNextCalls == 1);
    assert(fakeEpgCacheController.lastBackendId == "parents-vdr");
    assert(fakeEpgCacheController.lastChannelId == "channel-2");
    assert(fakeEpgCacheController.lastFromTime == "1000");
    assert(fakeEpgCacheController.lastEventLimit == 9);

    const ApiResponse perChannelNowNext =
        router.handleGet(
            "/api/epg/cache/now-next"
            "?backend=home-vdr"
            "&channelIds=channel-1%2Cchannel-2"
            "&fromTime=1000"
            "&perChannelLimit=2");

    assert(perChannelNowNext.statusCode == 200);

    assert(contains(
        perChannelNowNext.body,
        "now-next-per-channel"));

    assert(
        fakeEpgCacheController.nowNextPerChannelCalls == 1);

    assert(
        fakeEpgCacheController.lastBackendId ==
        "home-vdr");

    assert(
        fakeEpgCacheController.lastChannelId ==
        "channel-1,channel-2");

    assert(
        fakeEpgCacheController.lastFromTime ==
        "1000");

    assert(
        fakeEpgCacheController.lastPerChannelLimit ==
        2);

    const ApiResponse artworkManifest = router.handleGet(
        "/api/epg/cache/now-next-artwork?"
        "backend=art-vdr&"
        "channelIds=channel-1%2Cchannel-2&"
        "fromTime=1234&"
        "perChannelLimit=2");

    assert(artworkManifest.statusCode == 200);
    assert(contains(
        artworkManifest.body,
        "now-next-artwork"));

    assert(
        fakeEpgCacheController.nowNextArtworkCalls == 1);

    assert(
        fakeEpgCacheController.lastBackendId ==
        "art-vdr");

    assert(
        fakeEpgCacheController.lastChannelId ==
        "channel-1,channel-2");

    assert(
        fakeEpgCacheController.lastFromTime ==
        "1234");

    assert(
        fakeEpgCacheController.lastEventLimit == 2);

    // Versioned Browser routes use exactly the same query and cache owner.
    const std::string batch = "?backend=home-vdr&channelIds=channel-1%2Cchannel-2&fromTime=1000&perChannelLimit=2";
    const auto versionedNowNext = router.handleClientGet("/api/v1/browser/epg/now-next" + batch, "browser-actor");
    assert(versionedNowNext.statusCode == perChannelNowNext.statusCode);
    assert(versionedNowNext.body == perChannelNowNext.body);
    assert(fakeEpgCacheController.nowNextPerChannelCalls == 2);
    assert(fakeEpgCacheController.lastBackendId == "home-vdr");
    assert(fakeEpgCacheController.lastChannelId == "channel-1,channel-2");
    assert(fakeEpgCacheController.lastFromTime == "1000");
    assert(fakeEpgCacheController.lastPerChannelLimit == 2);
    const auto versionedArtwork = router.handleClientGet(
        "/api/v1/browser/epg/now-next-artwork?backend=art-vdr&channelIds=channel-1%2Cchannel-2&fromTime=1234&perChannelLimit=2", "browser-actor");
    assert(versionedArtwork.statusCode == artworkManifest.statusCode);
    assert(versionedArtwork.body == artworkManifest.body);
    assert(fakeEpgCacheController.nowNextArtworkCalls == 2);
    assert(fakeEpgCacheController.lastBackendId == "art-vdr");
    assert(fakeEpgCacheController.lastChannelId == "channel-1,channel-2");
    assert(fakeEpgCacheController.lastFromTime == "1234");
    assert(fakeEpgCacheController.lastEventLimit == 2);
    const auto versionedFull = router.handleClientGet(
        "/api/v1/browser/epg/now-next?backend=parents-vdr&channelId=channel-2&fromTime=1000&limit=9", "browser-actor");
    assert(versionedFull.body == nowNext.body);
    assert(fakeEpgCacheController.nowNextCalls == 2);
    assert(fakeEpgCacheController.lastEventLimit == 9);
    for (const std::string& target : {std::string("/api/v1/browser/epg/now-next") + batch,
                                      std::string("/api/v1/browser/epg/now-next-artwork") + batch})
    {
        assert(router.handleClientGet(target).statusCode == 401);
        assert(router.handleClientPost(target, "").statusCode == 405);
        assert(router.handleClientUnsupportedMethod("PUT", target).statusCode == 405);
    }
    assert(fakeEpgCacheController.nowNextPerChannelCalls == 2);
    assert(fakeEpgCacheController.nowNextArtworkCalls == 2);

    const ApiResponse window = router.handleGet(
        "/api/epg/cache/window?channelId=channel-3&fromTime=0900&untilTime=1300&limit=11");

    assert(window.statusCode == 200);
    assert(contains(window.body, "window"));
    assert(fakeEpgCacheController.windowCalls == 1);
    assert(fakeEpgCacheController.lastBackendId == "default");
    assert(fakeEpgCacheController.lastChannelId == "channel-3");
    assert(fakeEpgCacheController.lastFromTime == "0900");
    assert(fakeEpgCacheController.lastUntilTime == "1300");
    assert(fakeEpgCacheController.lastEventLimit == 11);

    const ApiResponse batchWindow = router.handleGet(
        "/api/epg/cache/window?backend=batch-vdr&channelIds=channel-1%2Cchannel-2&fromTime=0900&untilTime=1300&limit=0");

    assert(batchWindow.statusCode == 200);
    assert(contains(batchWindow.body, "window"));
    assert(fakeEpgCacheController.windowCalls == 2);
    assert(fakeEpgCacheController.lastBackendId == "batch-vdr");
    assert(fakeEpgCacheController.lastChannelId == "channel-1,channel-2");
    assert(fakeEpgCacheController.lastFromTime == "0900");
    assert(fakeEpgCacheController.lastUntilTime == "1300");
    assert(fakeEpgCacheController.lastEventLimit == 0);

    // Batch and single-channel compatibility preserve the same cache owner.
    const std::string batchQuery = "?backend=batch-vdr&channelIds=channel-1%2Cchannel-2&fromTime=0900&untilTime=1300&limit=0";
    const auto versionedBatch = router.handleClientGet("/api/v1/browser/epg/window" + batchQuery, "browser-actor");
    assert(versionedBatch.statusCode == batchWindow.statusCode);
    assert(versionedBatch.body == batchWindow.body);
    assert(fakeEpgCacheController.windowCalls == 3);
    assert(fakeEpgCacheController.lastBackendId == "batch-vdr");
    assert(fakeEpgCacheController.lastChannelId == "channel-1,channel-2");
    assert(fakeEpgCacheController.lastFromTime == "0900");
    assert(fakeEpgCacheController.lastUntilTime == "1300");
    assert(fakeEpgCacheController.lastEventLimit == 0);
    const std::string channelQuery = "?channelId=channel-3&from=1000&timespan=7200&limit=192";
    const auto originalChannel = router.handleGet("/api/epg/channel-window" + channelQuery);
    const auto versionedChannel = router.handleClientGet("/api/v1/browser/epg/channel-window" + channelQuery, "browser-actor");
    assert(versionedChannel.statusCode == originalChannel.statusCode);
    assert(versionedChannel.body == originalChannel.body);
    for (const std::string& target : {std::string("/api/v1/browser/epg/window") + batchQuery,
                                     std::string("/api/v1/browser/epg/channel-window") + channelQuery})
    {
        assert(router.handleClientGet(target).statusCode == 401);
        assert(router.handleClientPost(target, "").statusCode == 405);
        assert(router.handleClientUnsupportedMethod("PUT", target).statusCode == 405);
    }
    assert(fakeEpgCacheController.windowCalls == 3);

    const std::string metadataQuery = "?backend=batch-vdr&channelId=channel-1&eventId=17";
    const auto oldMetadata = router.handleGet("/api/epg/cache/metadata" + metadataQuery);
    const auto newMetadata = router.handleClientGet("/api/v1/browser/epg/metadata" + metadataQuery, "browser-actor");
    assert(newMetadata.statusCode == oldMetadata.statusCode);
    assert(newMetadata.body == oldMetadata.body);
    assert(router.handleClientGet("/api/v1/browser/epg/metadata" + metadataQuery).statusCode == 401);
    assert(router.handleClientPost("/api/v1/browser/epg/metadata" + metadataQuery, "").statusCode == 405);

    std::cout << "test_api_router_epg_cache_routes passed" << std::endl;
    return 0;
}
