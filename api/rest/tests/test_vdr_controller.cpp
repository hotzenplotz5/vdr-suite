#include "MockVdrAdapter.h"
#include "SearchTimer.h"
#include "SnapshotAccessService.h"
#include "SnapshotCache.h"
#include "SnapshotCacheService.h"
#include "VdrController.h"
#include "VdrOverviewJsonSerializer.h"
#include "VdrOverviewService.h"
#include "VdrService.h"
#include "VdrSnapshot.h"
#include "VdrSnapshotReadJsonSerializer.h"
#include "VdrSnapshotReadService.h"

#include <cassert>
#include <chrono>
#include <iostream>
#include <string>

static VdrSnapshot makeControllerSnapshot()
{
    VdrSnapshot snapshot;

    snapshot.status.enabled = true;
    snapshot.status.mode = "snapshot-controller";
    snapshot.status.host = "snapshot-controller-host";
    snapshot.status.port = 1234;
    snapshot.status.state = "cached";

    VdrChannel channel;
    channel.id = "snapshot-channel-1";
    channel.number = 1;
    channel.name = "Snapshot Channel";
    channel.provider = "Snapshot Provider";
    channel.group = "Snapshot Group";
    channel.radio = true;
    channel.encrypted = true;
    channel.enabled = true;
    snapshot.channels.push_back(channel);

    VdrEvent event;
    event.id = "snapshot-event-1";
    event.channelId = "snapshot-channel-1";
    event.title = "Snapshot Event";
    event.subtitle = "Snapshot Event Subtitle";
    event.description = "Snapshot Event Description";
    event.startTime = "2026-06-04T20:00:00";
    event.endTime = "2026-06-04T21:00:00";
    event.durationSeconds = 3600;
    event.contentDescriptors.push_back("movie/drama");
    event.contentDescriptors.push_back("hd");
    event.parentalRating = 12;
    snapshot.events.push_back(event);

    SearchTimer searchTimer = SearchTimer::create(
        SearchTimerId::fromBackendNativeId("default", "searchtimer-1"),
        "Snapshot SearchTimer",
        "Terra X",
        SearchTimerState::Active);
    snapshot.searchTimers.push_back(searchTimer);

    VdrTimer timer;
    timer.id = "snapshot-timer-1";
    timer.channelId = "snapshot-channel-1";
    timer.eventId = "snapshot-event-1";
    timer.title = "Snapshot Timer";
    timer.subtitle = "Snapshot Timer Subtitle";
    timer.startTime = "2026-06-04T20:00:00";
    timer.endTime = "2026-06-04T21:00:00";
    timer.priority = 50;
    timer.lifetime = 99;
    timer.enabled = true;
    timer.recording = true;
    snapshot.timers.push_back(timer);

    VdrRecording recording;
    recording.id = "snapshot-recording-1";
    recording.title = "Snapshot Recording";
    recording.path = "/srv/vdr/video/Snapshot_Recording/2026-06-04.20.00.1-0.rec";
    recording.startTime = "2026-06-04T20:00:00";
    recording.durationSeconds = 3600;
    recording.sizeMb = 2048;
    snapshot.recordings.push_back(recording);

    return snapshot;
}

static void assertJsonResponse(const ApiResponse& response)
{
    assert(response.statusCode == 200);

    assert(response.contentType
           == "application/json");
}

static void assertCommonOverviewResponse(const ApiResponse& response)
{
    assertJsonResponse(response);

    assert(response.body.find("\"status\"")
           != std::string::npos);

    assert(response.body.find("\"channels\"")
           != std::string::npos);

    assert(response.body.find("\"events\"")
           != std::string::npos);

    assert(response.body.find("\"timers\"")
           != std::string::npos);

    assert(response.body.find("\"recordings\"")
           != std::string::npos);
}

static VdrController makeLiveController(
    VdrOverviewService& overviewService,
    VdrOverviewJsonSerializer& jsonSerializer,
    VdrSnapshotReadService& snapshotReadService,
    VdrSnapshotReadJsonSerializer& snapshotReadJsonSerializer)
{
    return VdrController(
        overviewService,
        jsonSerializer,
        snapshotReadService,
        snapshotReadJsonSerializer);
}

static void test_vdr_controller_returns_live_overview()
{
    MockVdrAdapter adapter;

    VdrService vdrService(adapter);

    VdrOverviewService overviewService(
        vdrService);

    VdrOverviewJsonSerializer jsonSerializer;

    SnapshotCache cache;
    SnapshotCacheService cacheService(cache);
    SnapshotAccessService accessService(cacheService);
    VdrSnapshotReadService snapshotReadService(accessService);
    VdrSnapshotReadJsonSerializer snapshotReadJsonSerializer;

    VdrController controller = makeLiveController(
        overviewService,
        jsonSerializer,
        snapshotReadService,
        snapshotReadJsonSerializer);

    ApiResponse response =
        controller.getOverview();

    assertCommonOverviewResponse(response);

    assert(response.body.find("\"totalChannels\":3")
           != std::string::npos);

    assert(response.body.find("\"totalEvents\":2")
           != std::string::npos);

    assert(response.body.find("\"totalRecordings\":2")
           != std::string::npos);
}

static void test_vdr_controller_returns_snapshot_backed_overview()
{
    SnapshotCache cache;
    SnapshotCacheService cacheService(cache);
    SnapshotAccessService accessService(cacheService);

    VdrSnapshot snapshot = makeControllerSnapshot();
    cache.update(snapshot);

    VdrOverviewService overviewService(accessService);
    VdrOverviewJsonSerializer jsonSerializer;
    VdrSnapshotReadService snapshotReadService(accessService);
    VdrSnapshotReadJsonSerializer snapshotReadJsonSerializer;

    VdrController controller = makeLiveController(
        overviewService,
        jsonSerializer,
        snapshotReadService,
        snapshotReadJsonSerializer);

    ApiResponse response =
        controller.getOverview();

    assertCommonOverviewResponse(response);

    assert(response.body.find("\"mode\":\"snapshot-controller\"")
           != std::string::npos);

    assert(response.body.find("\"host\":\"snapshot-controller-host\"")
           != std::string::npos);

    assert(response.body.find("\"state\":\"cached\"")
           != std::string::npos);

    assert(response.body.find("\"totalChannels\":1")
           != std::string::npos);

    assert(response.body.find("\"radioChannels\":1")
           != std::string::npos);

    assert(response.body.find("\"encryptedChannels\":1")
           != std::string::npos);

    assert(response.body.find("\"totalEvents\":1")
           != std::string::npos);

    assert(response.body.find("\"totalTimers\":1")
           != std::string::npos);

    assert(response.body.find("\"activeTimers\":1")
           != std::string::npos);

    assert(response.body.find("\"recordingTimers\":1")
           != std::string::npos);

    assert(response.body.find("\"hasNextTimer\":true")
           != std::string::npos);

    assert(response.body.find("\"id\":\"snapshot-timer-1\"")
           != std::string::npos);

    assert(response.body.find("\"totalRecordings\":1")
           != std::string::npos);

    assert(response.body.find("\"hasLatestRecording\":true")
           != std::string::npos);

    assert(response.body.find("\"title\":\"Snapshot Recording\"")
           != std::string::npos);
}

static void test_vdr_controller_returns_empty_snapshot_overview_defaults()
{
    SnapshotCache cache;
    SnapshotCacheService cacheService(cache);
    SnapshotAccessService accessService(cacheService);

    VdrSnapshot snapshot = makeControllerSnapshot();
    snapshot.recordings.clear();
    cache.update(snapshot);

    VdrOverviewService overviewService(accessService);
    VdrOverviewJsonSerializer jsonSerializer;
    VdrSnapshotReadService snapshotReadService(accessService);
    VdrSnapshotReadJsonSerializer snapshotReadJsonSerializer;

    VdrController controller = makeLiveController(
        overviewService,
        jsonSerializer,
        snapshotReadService,
        snapshotReadJsonSerializer);

    ApiResponse response =
        controller.getOverview();

    assertCommonOverviewResponse(response);

    assert(response.body.find("\"totalRecordings\":0")
           != std::string::npos);

    assert(response.body.find("\"hasLatestRecording\":false")
           != std::string::npos);

    const std::string expectedLatestRecording =
        "\"latestRecording\":{\"id\":\"\",\"title\":\"\",\"path\":\"\","
        "\"startTime\":\"\",\"durationSeconds\":0,\"sizeMb\":0}";

    assert(response.body.find(expectedLatestRecording)
           != std::string::npos);
}

static void test_vdr_controller_returns_snapshot_read_status()
{
    SnapshotCache cache;
    SnapshotCacheService cacheService(cache);
    SnapshotAccessService accessService(cacheService);

    VdrSnapshot snapshot = makeControllerSnapshot();
    cache.update(snapshot);

    VdrOverviewService overviewService(accessService);
    VdrOverviewJsonSerializer jsonSerializer;
    VdrSnapshotReadService snapshotReadService(accessService);
    VdrSnapshotReadJsonSerializer snapshotReadJsonSerializer;

    VdrController controller = makeLiveController(
        overviewService,
        jsonSerializer,
        snapshotReadService,
        snapshotReadJsonSerializer);

    ApiResponse response =
        controller.getStatus();

    assertJsonResponse(response);

    assert(response.body.find("\"enabled\":true")
           != std::string::npos);

    assert(response.body.find("\"mode\":\"snapshot-controller\"")
           != std::string::npos);

    assert(response.body.find("\"host\":\"snapshot-controller-host\"")
           != std::string::npos);

    assert(response.body.find("\"port\":1234")
           != std::string::npos);

    assert(response.body.find("\"state\":\"cached\"")
           != std::string::npos);
}


static void test_vdr_controller_returns_capabilities()
{
    SnapshotCache cache;
    SnapshotCacheService cacheService(cache);
    SnapshotAccessService accessService(cacheService);

    VdrOverviewService overviewService(accessService);
    VdrOverviewJsonSerializer jsonSerializer;
    VdrSnapshotReadService snapshotReadService(accessService);
    VdrSnapshotReadJsonSerializer snapshotReadJsonSerializer;

    VdrController controller = makeLiveController(
        overviewService,
        jsonSerializer,
        snapshotReadService,
        snapshotReadJsonSerializer);

    ApiResponse response =
        controller.getCapabilities();

    assertJsonResponse(response);

    assert(response.body.find("\"snapshotRead\":true")
           != std::string::npos);
    assert(response.body.find("\"statusRead\":true")
           != std::string::npos);
    assert(response.body.find("\"healthRead\":true")
           != std::string::npos);
    assert(response.body.find("\"recordingsRead\":true")
           != std::string::npos);
    assert(response.body.find("\"timersRead\":true")
           != std::string::npos);
    assert(response.body.find("\"channelsRead\":true")
           != std::string::npos);
    assert(response.body.find("\"eventsRead\":true")
           != std::string::npos);
}

static void test_vdr_controller_returns_snapshot_summary()
{
    SnapshotCache cache;
    SnapshotCacheService cacheService(cache);
    SnapshotAccessService accessService(cacheService);

    VdrSnapshot snapshot = makeControllerSnapshot();
    cache.update(snapshot);

    VdrOverviewService overviewService(accessService);
    VdrOverviewJsonSerializer jsonSerializer;
    VdrSnapshotReadService snapshotReadService(accessService);
    VdrSnapshotReadJsonSerializer snapshotReadJsonSerializer;

    VdrController controller = makeLiveController(
        overviewService,
        jsonSerializer,
        snapshotReadService,
        snapshotReadJsonSerializer);

    ApiResponse response =
        controller.getSnapshotSummary();

    assertJsonResponse(response);

    assert(response.body.find("\"snapshotAvailable\":true")
           != std::string::npos);

    assert(response.body.find("\"channelCount\":1")
           != std::string::npos);

    assert(response.body.find("\"eventCount\":1")
           != std::string::npos);

    assert(response.body.find("\"timerCount\":1")
           != std::string::npos);

    assert(response.body.find("\"recordingCount\":1")
           != std::string::npos);
}

static void test_vdr_controller_returns_snapshot_health()
{
    SnapshotCache cache;
    SnapshotCacheService cacheService(cache);
    SnapshotAccessService accessService(cacheService);

    VdrSnapshot snapshot = makeControllerSnapshot();
    cache.update(snapshot);

    VdrOverviewService overviewService(accessService);
    VdrOverviewJsonSerializer jsonSerializer;
    VdrSnapshotReadService snapshotReadService(accessService);
    VdrSnapshotReadJsonSerializer snapshotReadJsonSerializer;

    VdrController controller = makeLiveController(
        overviewService,
        jsonSerializer,
        snapshotReadService,
        snapshotReadJsonSerializer);

    ApiResponse response =
        controller.getHealth();

    assertJsonResponse(response);

    assert(response.body.find("\"snapshotAvailable\":true")
           != std::string::npos);

    assert(response.body.find("\"state\":\"cached\"")
           != std::string::npos);

    assert(response.body.find("\"mode\":\"snapshot-controller\"")
           != std::string::npos);

    assert(response.body.find("\"host\":\"snapshot-controller-host\"")
           != std::string::npos);

    assert(response.body.find("\"port\":1234")
           != std::string::npos);

    assert(response.body.find("\"channelCount\":1")
           != std::string::npos);

    assert(response.body.find("\"eventCount\":1")
           != std::string::npos);

    assert(response.body.find("\"timerCount\":1")
           != std::string::npos);

    assert(response.body.find("\"recordingCount\":1")
           != std::string::npos);
}

static void test_vdr_controller_returns_snapshot_read_domain_lists()
{
    SnapshotCache cache;
    SnapshotCacheService cacheService(cache);
    SnapshotAccessService accessService(cacheService);

    VdrSnapshot snapshot = makeControllerSnapshot();
    cache.update(snapshot);

    VdrOverviewService overviewService(accessService);
    VdrOverviewJsonSerializer jsonSerializer;
    VdrSnapshotReadService snapshotReadService(accessService);
    VdrSnapshotReadJsonSerializer snapshotReadJsonSerializer;

    VdrController controller = makeLiveController(
        overviewService,
        jsonSerializer,
        snapshotReadService,
        snapshotReadJsonSerializer);

    ApiResponse recordingsResponse =
        controller.getRecordings();
    assertJsonResponse(recordingsResponse);
    assert(recordingsResponse.body.find("\"recordings\"")
           != std::string::npos);
    assert(recordingsResponse.body.find("\"id\":\"snapshot-recording-1\"")
           != std::string::npos);
    assert(recordingsResponse.body.find("\"title\":\"Snapshot Recording\"")
           != std::string::npos);
    assert(recordingsResponse.body.find("\"path\":\"/srv/vdr/video/Snapshot_Recording/2026-06-04.20.00.1-0.rec\"")
           != std::string::npos);
    assert(recordingsResponse.body.find("\"startTime\":\"2026-06-04T20:00:00\"")
           != std::string::npos);
    assert(recordingsResponse.body.find("\"durationSeconds\":3600")
           != std::string::npos);
    assert(recordingsResponse.body.find("\"sizeMb\":2048")
           != std::string::npos);

    ApiResponse timersResponse =
        controller.getTimers();
    assertJsonResponse(timersResponse);
    assert(timersResponse.body.find("\"timers\"")
           != std::string::npos);
    assert(timersResponse.body.find("\"id\":\"snapshot-timer-1\"")
           != std::string::npos);
    assert(timersResponse.body.find("\"channelId\":\"snapshot-channel-1\"")
           != std::string::npos);
    assert(timersResponse.body.find("\"eventId\":\"snapshot-event-1\"")
           != std::string::npos);
    assert(timersResponse.body.find("\"title\":\"Snapshot Timer\"")
           != std::string::npos);
    assert(timersResponse.body.find("\"subtitle\":\"Snapshot Timer Subtitle\"")
           != std::string::npos);
    assert(timersResponse.body.find("\"startTime\":\"2026-06-04T20:00:00\"")
           != std::string::npos);
    assert(timersResponse.body.find("\"endTime\":\"2026-06-04T21:00:00\"")
           != std::string::npos);
    assert(timersResponse.body.find("\"priority\":50")
           != std::string::npos);
    assert(timersResponse.body.find("\"lifetime\":99")
           != std::string::npos);
    assert(timersResponse.body.find("\"enabled\":true")
           != std::string::npos);
    assert(timersResponse.body.find("\"recording\":true")
           != std::string::npos);

    ApiResponse searchTimersResponse =
        controller.getSearchTimers();
    assertJsonResponse(searchTimersResponse);
    assert(searchTimersResponse.body.find("\"searchTimers\"")
           != std::string::npos);
    assert(searchTimersResponse.body.find("\"backendNativeId\":\"searchtimer-1\"")
           != std::string::npos);
    assert(searchTimersResponse.body.find("\"name\":\"Snapshot SearchTimer\"")
           != std::string::npos);
    assert(searchTimersResponse.body.find("\"query\":\"Terra X\"")
           != std::string::npos);
    assert(searchTimersResponse.body.find("\"active\":true")
           != std::string::npos);

    ApiResponse channelsResponse =
        controller.getChannels();
    assertJsonResponse(channelsResponse);
    assert(channelsResponse.body.find("\"channels\"")
           != std::string::npos);
    assert(channelsResponse.body.find("\"id\":\"snapshot-channel-1\"")
           != std::string::npos);
    assert(channelsResponse.body.find("\"number\":1")
           != std::string::npos);
    assert(channelsResponse.body.find("\"name\":\"Snapshot Channel\"")
           != std::string::npos);
    assert(channelsResponse.body.find("\"provider\":\"Snapshot Provider\"")
           != std::string::npos);
    assert(channelsResponse.body.find("\"group\":\"Snapshot Group\"")
           != std::string::npos);
    assert(channelsResponse.body.find("\"radio\":true")
           != std::string::npos);
    assert(channelsResponse.body.find("\"encrypted\":true")
           != std::string::npos);
    assert(channelsResponse.body.find("\"enabled\":true")
           != std::string::npos);

    ApiResponse eventsResponse =
        controller.getEvents();
    assertJsonResponse(eventsResponse);
    assert(eventsResponse.body.find("\"events\"")
           != std::string::npos);
    assert(eventsResponse.body.find("\"id\":\"snapshot-event-1\"")
           != std::string::npos);
    assert(eventsResponse.body.find("\"channelId\":\"snapshot-channel-1\"")
           != std::string::npos);
    assert(eventsResponse.body.find("\"title\":\"Snapshot Event\"")
           != std::string::npos);
    assert(eventsResponse.body.find("\"subtitle\":\"Snapshot Event Subtitle\"")
           != std::string::npos);
    assert(eventsResponse.body.find("\"description\":\"Snapshot Event Description\"")
           != std::string::npos);
    assert(eventsResponse.body.find("\"startTime\":\"2026-06-04T20:00:00\"")
           != std::string::npos);
    assert(eventsResponse.body.find("\"endTime\":\"2026-06-04T21:00:00\"")
           != std::string::npos);
    assert(eventsResponse.body.find("\"durationSeconds\":3600")
           != std::string::npos);
    assert(eventsResponse.body.find("\"contentDescriptors\":[\"movie/drama\",\"hd\"]")
           != std::string::npos);
    assert(eventsResponse.body.find("\"parentalRating\":12")
           != std::string::npos);
}


static void test_vdr_controller_returns_backend_snapshot_status()
{
    SnapshotCache cache;
    SnapshotCacheService cacheService(cache);
    SnapshotAccessService accessService(cacheService);

    VdrSnapshot snapshot = makeControllerSnapshot();
    snapshot.backendId = "default";
    cache.update(snapshot);

    VdrOverviewService overviewService(accessService);
    VdrOverviewJsonSerializer jsonSerializer;
    VdrSnapshotReadService snapshotReadService(accessService);
    VdrSnapshotReadJsonSerializer snapshotReadJsonSerializer;

    VdrController controller = makeLiveController(
        overviewService,
        jsonSerializer,
        snapshotReadService,
        snapshotReadJsonSerializer);

    ApiResponse response =
        controller.getStatusForBackend("default");

    assertJsonResponse(response);

    assert(response.body.find("\"mode\":\"snapshot-controller\"")
           != std::string::npos);

    assert(response.body.find("\"state\":\"cached\"")
           != std::string::npos);
}

static void test_vdr_controller_returns_empty_backend_snapshot_status_for_missing_backend()
{
    SnapshotCache cache;
    SnapshotCacheService cacheService(cache);
    SnapshotAccessService accessService(cacheService);

    VdrSnapshot snapshot = makeControllerSnapshot();
    snapshot.backendId = "default";
    cache.update(snapshot);

    VdrOverviewService overviewService(accessService);
    VdrOverviewJsonSerializer jsonSerializer;
    VdrSnapshotReadService snapshotReadService(accessService);
    VdrSnapshotReadJsonSerializer snapshotReadJsonSerializer;

    VdrController controller = makeLiveController(
        overviewService,
        jsonSerializer,
        snapshotReadService,
        snapshotReadJsonSerializer);

    ApiResponse response =
        controller.getStatusForBackend("ferienhaus");

    assertJsonResponse(response);

    assert(response.body.find("\"enabled\":false")
           != std::string::npos);
}

static void test_vdr_controller_returns_backend_snapshot_summary()
{
    SnapshotCache cache;
    SnapshotCacheService cacheService(cache);
    SnapshotAccessService accessService(cacheService);

    VdrSnapshot snapshot = makeControllerSnapshot();
    snapshot.backendId = "default";
    snapshot.status.diskFreeMb = 1572864;
    cache.update(snapshot);
    auto remote = snapshot;
    remote.backendId = "remote";
    remote.status.diskFreeMb = 0;
    cache.update(remote);

    VdrOverviewService overviewService(accessService);
    VdrOverviewJsonSerializer jsonSerializer;
    VdrSnapshotReadService snapshotReadService(accessService);
    VdrSnapshotReadJsonSerializer snapshotReadJsonSerializer;

    VdrController controller = makeLiveController(
        overviewService,
        jsonSerializer,
        snapshotReadService,
        snapshotReadJsonSerializer);

    ApiResponse response =
        controller.getSnapshotSummaryForBackend("default");

    assertJsonResponse(response);

    assert(response.body.find("\"backendId\":\"default\"")
           != std::string::npos);
    assert(response.body.find("\"snapshotAvailable\":true")
           != std::string::npos);
    assert(response.body.find("\"channelCount\":1")
           != std::string::npos);
    assert(response.body.find("\"eventCount\":1")
           != std::string::npos);
    assert(response.body.find("\"timerCount\":1")
           != std::string::npos);
    assert(response.body.find("\"recordingCount\":1")
           != std::string::npos);
    assert(response.body.find("\"diskFreeMb\":1572864") != std::string::npos);
    assert(controller.getSnapshotSummaryForBackend("remote").body.find("\"diskFreeMb\":0") != std::string::npos);
    assert(controller.getSnapshotSummaryForBackend("missing").body.find("\"diskFreeMb\"") == std::string::npos);
}

static void test_vdr_controller_returns_backend_snapshot_health()
{
    SnapshotCache cache;
    SnapshotCacheService cacheService(cache);
    SnapshotAccessService accessService(cacheService);

    VdrSnapshot snapshot = makeControllerSnapshot();
    snapshot.backendId = "default";
    cache.update(snapshot);

    VdrOverviewService overviewService(accessService);
    VdrOverviewJsonSerializer jsonSerializer;
    VdrSnapshotReadService snapshotReadService(accessService);
    VdrSnapshotReadJsonSerializer snapshotReadJsonSerializer;

    VdrController controller = makeLiveController(
        overviewService,
        jsonSerializer,
        snapshotReadService,
        snapshotReadJsonSerializer);

    ApiResponse response =
        controller.getHealthForBackend("default");

    assertJsonResponse(response);

    assert(response.body.find("\"backendId\":\"default\"")
           != std::string::npos);
    assert(response.body.find("\"snapshotAvailable\":true")
           != std::string::npos);
    assert(response.body.find("\"state\":\"cached\"")
           != std::string::npos);
    assert(response.body.find("\"mode\":\"snapshot-controller\"")
           != std::string::npos);
}

class CountingSummaryAccess final : public SnapshotAccessService
{
public:
    using SnapshotAccessService::SnapshotAccessService;
    mutable int reads = 0;
    mutable int fullCollectionReads = 0;
    std::vector<VdrSnapshot> snapshots() const override
    {
        ++fullCollectionReads;
        return SnapshotAccessService::snapshots();
    }
    const VdrSnapshot* snapshot() const override
    {
        ++reads;
        return SnapshotAccessService::snapshot();
    }
    const VdrSnapshot* snapshotForBackend(const std::string& backendId) const override
    {
        ++reads;
        return SnapshotAccessService::snapshotForBackend(backendId);
    }
};

static void test_summary_routes_read_only_one_snapshot()
{
    SnapshotCache cache;
    SnapshotCacheService cacheService(cache);
    CountingSummaryAccess accessService(cacheService);
    auto home = makeControllerSnapshot();
    home.backendId = "home";
    home.status.diskFreeMb = 500;
    cache.updateForBackend("home", home);
    auto remote = makeControllerSnapshot();
    remote.backendId = "remote";
    remote.status.diskFreeMb = 0;
    remote.channels.clear();
    remote.recordings.clear();
    remote.events.resize(4096, remote.events.front());
    remote.events.front().description = std::string(8192, 'x');
    cache.updateForBackend("remote", remote);

    VdrOverviewService overviewService(accessService);
    VdrOverviewJsonSerializer jsonSerializer;
    VdrSnapshotReadService readService(accessService);
    VdrSnapshotReadJsonSerializer serializer;
    auto controller = makeLiveController(
        overviewService, jsonSerializer, readService, serializer);

    const auto check = [&](const ApiResponse& response, const std::string& expected) {
        assertJsonResponse(response);
        assert(response.body == expected);
        assert(accessService.reads == 1);
        accessService.reads = 0;
    };
    // Legacy unscoped routes retain the last-backend view and default label.
    check(controller.getHealth(),
          serializer.serializeHealth(true, remote.status, 0, 4096, 1, 0));
    check(controller.getSnapshotSummary(),
          serializer.serializeSnapshotSummary(true, 0, 4096, 1, 0, "default", 0));
    check(controller.getHealthForBackend("home"),
          serializer.serializeHealth(true, home.status, 1, 1, 1, 1, "home"));
    check(controller.getSnapshotSummaryForBackend("home"),
          serializer.serializeSnapshotSummary(true, 1, 1, 1, 1, "home", 500));
    check(controller.getSnapshotSummaryForBackend("remote"),
          serializer.serializeSnapshotSummary(true, 0, 4096, 1, 0, "remote", 0));
    const VdrStatus missing{false, "", "", 0, ""};
    check(controller.getHealthForBackend("missing"),
          serializer.serializeHealth(false, missing, 0, 0, 0, 0, "missing"));
    check(controller.getSnapshotSummaryForBackend("missing"),
          serializer.serializeSnapshotSummary(false, 0, 0, 0, 0, "missing"));
    const auto collection = controller.getSnapshots();
    assertJsonResponse(collection);
    assert(collection.body == serializer.serializeSnapshots({home, remote}));
    assert(accessService.reads == 2);
    assert(accessService.fullCollectionReads == 0);
    accessService.reads = 0;
    cache.clearBackend("home");
    const auto single = controller.getSnapshots();
    assertJsonResponse(single);
    assert(single.body == serializer.serializeSnapshots({remote}));
    assert(accessService.reads == 1);
    assert(accessService.fullCollectionReads == 0);
    accessService.reads = 0;
    cache.clear();
    const auto empty = controller.getSnapshots();
    assertJsonResponse(empty);
    assert(empty.body == serializer.serializeSnapshots({}));
    assert(accessService.reads == 0);
    assert(accessService.fullCollectionReads == 0);
    std::cout << "VDR_SNAPSHOT_COLLECTION_NO_DOMAIN_COPIES=PASS\n";
    check(controller.getHealth(),
          serializer.serializeHealth(false, missing, 0, 0, 0, 0));
    check(controller.getSnapshotSummary(),
          serializer.serializeSnapshotSummary(false, 0, 0, 0, 0));
    std::cout << "VDR_SNAPSHOT_SUMMARY_SINGLE_READ=PASS\n";
}

static void test_live_timer_deferred_body_matches_synchronous_read()
{
    MockVdrAdapter adapter;
    VdrService service(adapter);
    SnapshotCache cache;
    SnapshotCacheService cacheService(cache);
    SnapshotAccessService access(cacheService);
    VdrOverviewService overview(access);
    VdrOverviewJsonSerializer overviewJson;
    VdrSnapshotReadService snapshotRead(access);
    VdrSnapshotReadJsonSerializer snapshotJson;
    VdrController controller(overview, overviewJson, snapshotRead, snapshotJson, &service);
    std::function<void()> work;
    controller.setLiveReadScheduler([&](std::function<void()> read) {
        work = std::move(read);
        return true;
    });
    for (bool conflicts : {false, true}) {
        std::shared_future<std::string> result;
        assert(controller.tryDeferLiveRead(conflicts, result));
        assert(result.wait_for(std::chrono::seconds(0)) == std::future_status::timeout);
        work();
        assert(result.get() == (conflicts ? controller.getLiveTimerConflicts().body
                                         : controller.getLiveTimers().body));
    }
    controller.setLiveReadScheduler([](std::function<void()>) { return false; });
    std::shared_future<std::string> result;
    assert(!controller.tryDeferLiveRead(false, result));
    assert(!result.valid());
    VdrController noLive(overview, overviewJson, snapshotRead, snapshotJson);
    noLive.setLiveReadScheduler([](std::function<void()>) { assert(false); return false; });
    assert(!noLive.tryDeferLiveRead(false, result));
    assert(!noLive.tryDeferLiveRead(true, result));
    std::cout << "VDR_LIVE_TIMER_DEFERRED_BODY_EQUIVALENCE=PASS" << std::endl;
}

int main()
{
    test_live_timer_deferred_body_matches_synchronous_read();
    test_summary_routes_read_only_one_snapshot();
    test_vdr_controller_returns_live_overview();
    test_vdr_controller_returns_snapshot_backed_overview();
    test_vdr_controller_returns_empty_snapshot_overview_defaults();
    test_vdr_controller_returns_snapshot_read_status();
    test_vdr_controller_returns_capabilities();
    test_vdr_controller_returns_snapshot_summary();
    test_vdr_controller_returns_snapshot_health();
    test_vdr_controller_returns_snapshot_read_domain_lists();
    test_vdr_controller_returns_backend_snapshot_status();
    test_vdr_controller_returns_empty_backend_snapshot_status_for_missing_backend();
    test_vdr_controller_returns_backend_snapshot_summary();
    test_vdr_controller_returns_backend_snapshot_health();

    std::cout
        << "test_vdr_controller passed"
        << std::endl;

    return 0;
}
