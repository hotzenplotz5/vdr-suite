#include "RecordingMarksChangeTracker.h"
#include "EpgMetadataMaterializationQueue.h"
#include "SnapshotChangeFeed.h"
#include "SnapshotChangeFeedService.h"
#include "VdrChangeEvent.h"
#include "EpgMetadataMaterializationQueue.h"

#include <cassert>
#include <future>
#include <initializer_list>
#include <iostream>
#include <string>

namespace
{
void assertDomains(
    const SnapshotChangeFeedEntry& entry,
    std::initializer_list<const char*> expected)
{
    assert(entry.changedDomains().size() == expected.size());
    std::size_t index = 0;
    for (const char* domain : expected)
    {
        assert(entry.changedDomains().at(index) == domain);
        ++index;
    }
}
}

static void test_entry_stores_sequence_generation_backend_and_domains()
{
    SnapshotChangeFeedEntry entry(7, 3, {"status", "recordings"});
    assert(entry.sequenceNumber() == 7);
    assert(entry.snapshotGeneration() == 3);
    assert(entry.backendId() == "default");
    assert(entry.hasChanges());
    assertDomains(entry, {"status", "recordings"});
}

static void test_entry_stores_explicit_backend_id()
{
    SnapshotChangeFeedEntry entry(8, 4, {"timers"}, "parents-vdr");
    assert(entry.sequenceNumber() == 8);
    assert(entry.snapshotGeneration() == 4);
    assert(entry.backendId() == "parents-vdr");
    assertDomains(entry, {"timers"});
}

static void test_feed_tracks_latest_entry()
{
    SnapshotChangeFeed feed;
    assert(feed.empty());
    assert(feed.latestSequenceNumber() == 0);
    assert(feed.latestSnapshotGeneration() == 0);
    feed.addEntry(SnapshotChangeFeedEntry(1, 10, {"status"}));
    feed.addEntry(SnapshotChangeFeedEntry(2, 11, {"timers"}));
    assert(!feed.empty());
    assert(feed.entries().size() == 2);
    assert(feed.latestSequenceNumber() == 2);
    assert(feed.latestSnapshotGeneration() == 11);
    assert(feed.entries()[0].backendId() == "default");
    assert(feed.entries()[1].backendId() == "default");
}

static void test_service_creates_feed_from_change_events()
{
    SnapshotChangeFeedService service;
    const auto feed = service.createFeed(
        5,
        12,
        {
            VdrChangeEvent(VdrChangeType::ChannelsChanged),
            VdrChangeEvent(VdrChangeType::EventsChanged)
        });
    assert(!feed.empty());
    assert(feed.entries().size() == 1);
    assert(feed.latestSequenceNumber() == 5);
    assert(feed.latestSnapshotGeneration() == 12);
    assert(feed.entries()[0].backendId() == "default");
    assertDomains(feed.entries()[0], {"channels", "liveOverlay", "events"});
}

static void test_service_does_not_add_empty_feed_entry()
{
    SnapshotChangeFeedService service;
    const auto feed = service.createFeed(1, 1, {});
    assert(feed.empty());
    assert(feed.entries().empty());
}

static void test_change_feed_service_preserves_backend_id()
{
    SnapshotChangeFeedService service;
    const auto entry = service.createEntry(
        1,
        42,
        {VdrChangeEvent(VdrChangeType::ChannelsChanged)},
        "parents-vdr");
    assert(entry.hasChanges());
    assert(entry.backendId() == "parents-vdr");
    assert(entry.snapshotGeneration() == 42);
    assertDomains(entry, {"channels", "liveOverlay"});
}

static void test_continue_watching_change_uses_narrow_backend_domain()
{
    SnapshotChangeFeedService service;
    const auto entry = service.createEntry(
        17, 48, {VdrChangeEvent(VdrChangeType::ContinueWatchingChanged)},
        "living-room");
    assert(entry.hasChanges());
    assert(entry.backendId() == "living-room");
    assert(entry.recordingNativeIds().empty());
    assertDomains(entry, {"continueWatching"});
}

static void test_recording_index_change_uses_narrow_backend_domain()
{
    SnapshotChangeFeedService service;
    const auto entry = service.createEntry(
        22, 48, {VdrChangeEvent(VdrChangeType::RecordingIndexChanged)},
        "backend-a");
    assert(entry.hasChanges());
    assert(entry.backendId() == "backend-a");
    assert(entry.recordingNativeIds().empty());
    assertDomains(entry, {"recordingIndex"});
}

static void test_media_import_preview_change_uses_narrow_backend_domain()
{
    SnapshotChangeFeedService service;
    const auto entry = service.createEntry(
        23, 48, {VdrChangeEvent(VdrChangeType::MediaImportPreviewChanged)},
        "backend-a");
    assert(entry.hasChanges());
    assert(entry.backendId() == "backend-a");
    assert(entry.recordingNativeIds().empty());
    assertDomains(entry, {"mediaImportPreview"});
    const auto mediaCheck = service.createEntry(24, 48,
        {VdrChangeEvent(VdrChangeType::MediaCheckCompleted)}, "backend-a");
    assert(mediaCheck.backendId() == "backend-a");
    assert(mediaCheck.recordingNativeIds().empty());
    assertDomains(mediaCheck, {"mediaCheck"});
}

static void test_epg_metadata_worker_wakes_on_demand_and_stop()
{
    using namespace std::chrono;
    auto& queue = EpgMetadataMaterializationQueue::instance();
    using Clock = EpgMetadataMaterializationQueue::Clock;
    queue.reset();
    std::atomic<bool> stop{false};
    std::promise<void> entered;
    auto waiter = std::async(std::launch::async, [&] {
        entered.set_value();
        queue.waitUntil(Clock::now() + seconds(10), Clock::now(), stop);
    });
    entered.get_future().wait();
    assert(waiter.wait_for(milliseconds(20)) == std::future_status::timeout);
    assert(queue.request("backend-a", "channel", "first"));
    assert(waiter.wait_for(seconds(2)) == std::future_status::ready);
    waiter.get();
    assert(queue.hasQueuedRequests());
    auto requests = queue.take(4);
    assert(requests.size() == 1);
    assert(!queue.hasQueuedRequests());
    queue.complete(requests[0], EpgMetadataMaterializationOutcome::Success);
    assert(queue.request("backend-a", "channel", "second"));
    const auto notBefore = Clock::now() + milliseconds(60);
    queue.waitUntil(Clock::now() + seconds(2), notBefore, stop);
    assert(Clock::now() >= notBefore);
    assert(queue.hasQueuedRequests());
    auto backoff = std::async(std::launch::async, [&] {
        return queue.waitForStop(seconds(120), stop);
    });
    assert(backoff.wait_for(milliseconds(20)) == std::future_status::timeout);
    stop.store(true);
    queue.notifyStop();
    assert(backoff.wait_for(seconds(2)) == std::future_status::ready);
    assert(backoff.get());
    queue.reset();
    stop.store(false);
    const auto maintenance = Clock::now() + milliseconds(40);
    queue.waitUntil(maintenance, Clock::now(), stop);
    assert(Clock::now() >= maintenance);

    auto idle = std::async(std::launch::async, [&] {
        queue.waitUntil(Clock::time_point::max(), Clock::now(), stop);
    });
    assert(idle.wait_for(milliseconds(20)) == std::future_status::timeout);
    queue.notifyCacheStored("backend-b");
    assert(idle.wait_for(seconds(2)) == std::future_status::ready);
    idle.get();
    assert(queue.takeStoredBackends() == std::set<std::string>{"backend-b"});
    assert(queue.takeStoredBackends().empty());

    std::atomic<bool> dirty{false};
    const auto debounce = Clock::now() + milliseconds(80);
    auto dirtyWaiter = std::async(std::launch::async, [&] {
        queue.waitUntil(Clock::time_point::max(), Clock::now(), stop,
                        &dirty, debounce);
    });
    dirty.store(true);
    queue.notifyDirty();
    assert(dirtyWaiter.wait_for(seconds(2)) == std::future_status::ready);
    dirtyWaiter.get();
    assert(Clock::now() >= debounce);
    queue.reset();
}

static void test_epg_metadata_completion_uses_narrow_backend_domain()
{
    auto& queue = EpgMetadataMaterializationQueue::instance();
    queue.reset();
    assert(queue.request("backend-a", "channel", "one"));
    assert(queue.request("backend-a", "channel", "two"));
    assert(queue.request("backend-b", "channel", "three"));
    const auto requests = queue.take(4);
    assert(requests.size() == 3);
    assert(queue.takeCompletedBackends().empty());
    queue.complete(requests[0], EpgMetadataMaterializationOutcome::Success);
    queue.complete(requests[1], EpgMetadataMaterializationOutcome::NotFound);
    queue.complete(requests[2], EpgMetadataMaterializationOutcome::TransportFailure);
    const auto backends = queue.takeCompletedBackends();
    assert(backends.size() == 2);
    assert(backends.count("backend-a") == 1 && backends.count("backend-b") == 1);
    assert(queue.takeCompletedBackends().empty());
    assert(!queue.request("backend-a", "channel", "two"));
    assert(!queue.request("backend-b", "channel", "three"));
    SnapshotChangeFeedService service;
    const auto entry = service.createEntry(
        24, 48, {VdrChangeEvent(VdrChangeType::EpgMetadataChanged)}, "backend-a");
    assert(entry.backendId() == "backend-a");
    assert(entry.recordingNativeIds().empty());
    assertDomains(entry, {"epgMetadata"});
    queue.reset();
}

static void test_media_import_sources_change_uses_narrow_backend_domain()
{
    SnapshotChangeFeedService service;
    const auto entry = service.createEntry(
        21, 48, {VdrChangeEvent(VdrChangeType::MediaImportSourcesChanged)},
        "backend-a");
    assert(entry.hasChanges());
    assert(entry.backendId() == "backend-a");
    assert(entry.recordingNativeIds().empty());
    assertDomains(entry, {"mediaImportSources"});
}

static void test_recording_marks_change_uses_narrow_domain()
{
    SnapshotChangeFeedService service;
    const auto entry = service.createEntry(
        2,
        43,
        {
            VdrChangeEvent(VdrChangeType::RecordingMarksChanged),
            VdrChangeEvent(VdrChangeType::RecordingMarksChanged)
        },
        "default");

    assert(entry.hasChanges());
    assertDomains(entry, {"recordingMarks"});
}

static void test_recording_cut_change_uses_narrow_domain()
{
    SnapshotChangeFeedService service;
    const auto entry = service.createEntry(
        22, 48, {VdrChangeEvent(VdrChangeType::RecordingCutChanged),
                 VdrChangeEvent(VdrChangeType::RecordingCutChanged)}, "backend-a");
    assert(entry.hasChanges());
    assert(entry.backendId() == "backend-a");
    assert(entry.recordingNativeIds().empty());
    assertDomains(entry, {"recordingCut"});
}

static void test_append_changes_adds_next_sequence_number()
{
    SnapshotChangeFeed feed;
    SnapshotChangeFeedService service;
    service.appendChanges(
        feed,
        10,
        {VdrChangeEvent(VdrChangeType::StatusChanged)},
        "default");
    assert(!feed.empty());
    assert(feed.entries().size() == 1);
    assert(feed.latestSequenceNumber() == 1);
    assert(feed.latestSnapshotGeneration() == 10);
    assert(feed.entries()[0].backendId() == "default");
    assertDomains(feed.entries()[0], {"status", "liveOverlay"});
}

static void test_append_changes_increments_sequence_number()
{
    SnapshotChangeFeed feed;
    SnapshotChangeFeedService service;
    service.appendChanges(feed, 10, {VdrChangeEvent(VdrChangeType::StatusChanged)}, "default");
    service.appendChanges(feed, 11, {VdrChangeEvent(VdrChangeType::RecordingsChanged)}, "default");
    assert(feed.entries().size() == 2);
    assert(feed.entries()[0].sequenceNumber() == 1);
    assert(feed.entries()[1].sequenceNumber() == 2);
    assert(feed.latestSequenceNumber() == 2);
    assert(feed.latestSnapshotGeneration() == 11);
    assertDomains(feed.entries()[1], {"recordings"});
}

static void test_append_changes_preserves_recording_id_scope()
{
    SnapshotChangeFeed feed;
    SnapshotChangeFeedService service;
    service.appendChanges(
        feed, 12, {VdrChangeEvent(VdrChangeType::RecordingsChanged)},
        "home-vdr", {"native-1", "native-2"});
    assert(feed.entries().size() == 1);
    assert(feed.entries().front().backendId() == "home-vdr");
    assert((feed.entries().front().recordingNativeIds() ==
        std::vector<std::string>{"native-1", "native-2"}));
    service.appendChanges(
        feed, 13, {VdrChangeEvent(VdrChangeType::RecordingsChanged)},
        "home-vdr");
    assert(feed.entries().size() == 2);
    assert(feed.entries().back().recordingNativeIds().empty());
}

static void test_append_changes_does_not_add_empty_entry()
{
    SnapshotChangeFeed feed;
    SnapshotChangeFeedService service;
    service.appendChanges(feed, 10, {}, "default");
    assert(feed.empty());
    assert(feed.entries().empty());
    assert(feed.latestSequenceNumber() == 0);
    assert(feed.latestSnapshotGeneration() == 0);
}

static void test_append_changes_preserves_backend_id()
{
    SnapshotChangeFeed feed;
    SnapshotChangeFeedService service;
    service.appendChanges(
        feed,
        15,
        {VdrChangeEvent(VdrChangeType::TimersChanged)},
        "parents-vdr");
    assert(feed.entries().size() == 1);
    assert(feed.entries()[0].backendId() == "parents-vdr");
    assert(feed.entries()[0].snapshotGeneration() == 15);
    assertDomains(feed.entries()[0], {"timers", "liveOverlay"});
}

static void test_append_changes_preserves_multiple_changed_domains()
{
    SnapshotChangeFeed feed;
    SnapshotChangeFeedService service;
    service.appendChanges(
        feed,
        20,
        {
            VdrChangeEvent(VdrChangeType::ChannelsChanged),
            VdrChangeEvent(VdrChangeType::EventsChanged),
            VdrChangeEvent(VdrChangeType::RecordingsChanged)
        },
        "default");
    assert(feed.entries().size() == 1);
    assertDomains(feed.entries()[0], {"channels", "liveOverlay", "events", "recordings"});
}

static void test_append_changes_preserves_multiple_backend_entries()
{
    SnapshotChangeFeed feed;
    SnapshotChangeFeedService service;
    service.appendChanges(
        feed,
        21,
        {VdrChangeEvent(VdrChangeType::ChannelsChanged)},
        "home-vdr");
    service.appendChanges(
        feed,
        22,
        {VdrChangeEvent(VdrChangeType::RecordingsChanged)},
        "ferienhaus-vdr");
    assert(feed.entries().size() == 2);
    assert(feed.entries()[0].sequenceNumber() == 1);
    assert(feed.entries()[0].snapshotGeneration() == 21);
    assert(feed.entries()[0].backendId() == "home-vdr");
    assertDomains(feed.entries()[0], {"channels", "liveOverlay"});
    assert(feed.entries()[1].sequenceNumber() == 2);
    assert(feed.entries()[1].snapshotGeneration() == 22);
    assert(feed.entries()[1].backendId() == "ferienhaus-vdr");
    assertDomains(feed.entries()[1], {"recordings"});
    assert(feed.latestSequenceNumber() == 2);
    assert(feed.latestSnapshotGeneration() == 22);
}

static void test_explicit_live_overlay_change_is_not_duplicated()
{
    SnapshotChangeFeedService service;
    const auto entry = service.createEntry(
        9,
        23,
        {
            VdrChangeEvent(VdrChangeType::StatusChanged),
            VdrChangeEvent(VdrChangeType::LiveOverlayChanged)
        },
        "default");
    assertDomains(entry, {"status", "liveOverlay"});
}

static void test_recording_marks_change_tracker_consumes_each_advance_once()
{
    RecordingMarksChangeTracker tracker;

    assert(!tracker.observe("epoch-a", 2, true, false));
    assert(!tracker.observe("epoch-a", 2, true, false));
    assert(tracker.observe("epoch-a", 3, true, false));
    assert(!tracker.observe("epoch-a", 3, true, false));
    assert(tracker.observe("epoch-a", 5, true, false));
}

static void test_recording_marks_change_tracker_fences_unusable_continuity()
{
    RecordingMarksChangeTracker tracker;

    assert(!tracker.observe("epoch-a", 2, true, false));
    assert(!tracker.observe("epoch-a", 4, false, false));
    assert(tracker.observe("epoch-a", 4, true, false));

    assert(!tracker.observe("epoch-a", 5, false, true));
    assert(!tracker.observe("epoch-a", 6, true, false));
    assert(!tracker.observe("epoch-b", 7, true, false));
    assert(tracker.observe("epoch-b", 8, true, false));
}


static void test_feed_retention_limits_and_monotonic_cursor()
{
    SnapshotChangeFeed feed;
    SnapshotChangeFeedService service;
    for (int i = 1; i <= 2048; ++i)
        service.appendChanges(feed, i,
            {VdrChangeEvent(VdrChangeType::RecordingsChanged)}, "home");
    assert(feed.entries().size() == SnapshotChangeFeed::maxRetainedEntries);
    assert(feed.oldestSequenceNumber() == 1793);
    assert(feed.latestSequenceNumber() == 2048);
    assert(feed.latestSnapshotGeneration() == 2048);
    feed.clear();
    assert(feed.empty());
    assert(feed.latestSequenceNumber() == 2048);
    service.appendChanges(feed, 2049,
        {VdrChangeEvent(VdrChangeType::TimersChanged)}, "secondary");
    assert(feed.latestSequenceNumber() == 2049);
    assert(feed.oldestSequenceNumber() == 2049);
    assert(feed.entries().front().backendId() == "secondary");
    feed.addEntry(SnapshotChangeFeedEntry(2048, 2048, {"events"}));
    assert(feed.entries().size() == 1);
    feed.addEntry(SnapshotChangeFeedEntry(2050, 2050,
        {std::string(SnapshotChangeFeed::maxRetainedBytes + 1, 'x')}));
    assert(feed.empty());
    assert(feed.latestSequenceNumber() == 2050);
    service.appendChanges(feed, 2051,
        {VdrChangeEvent(VdrChangeType::StatusChanged)});
    assert(feed.oldestSequenceNumber() == 2051);
}

static void test_epg_metadata_completion_uses_narrow_domain()
{
    auto& queue = EpgMetadataMaterializationQueue::instance();
    queue.reset();
    std::string status;
    assert(queue.request("home", "C-1", "17", &status));
    assert(status == "pending");
    assert(!queue.request("home", "C-1", "17", &status));
    assert(status == "pending");
    assert(queue.request("home", "C-2", "18", &status));
    assert(queue.request("other", "C-1", "17", &status));
    assert(queue.takeCompletedBackends().empty());
    const auto requests = queue.take(4);
    assert(requests.size() == 3);
    queue.complete(requests[0], EpgMetadataMaterializationOutcome::NotFound);
    queue.complete(requests[1], EpgMetadataMaterializationOutcome::TransportFailure);
    queue.complete(requests[2], EpgMetadataMaterializationOutcome::Success);
    assert(!queue.request("home", "C-1", "17", &status));
    assert(status == "not-found");
    assert(!queue.request("home", "C-2", "18", &status));
    assert(status == "transport-failure");
    const auto backends = queue.takeCompletedBackends();
    assert(backends.size() == 2 && backends.count("home") && backends.count("other"));
    assert(queue.takeCompletedBackends().empty());
    SnapshotChangeFeed feed;
    SnapshotChangeFeedService service;
    for (const auto& backend : backends)
        service.appendChanges(feed, 23,
            {VdrChangeEvent(VdrChangeType::EpgMetadataChanged)}, backend);
    assert(feed.entries().size() == 2);
    assertDomains(feed.entries().front(), {"epgMetadata"});
    assert(feed.entries().front().backendId() == "home");
    assert(feed.entries().back().sequenceNumber() == 2);
    queue.reset();
}

int main()
{
    {
        SnapshotChangeFeedService service;
        const auto playback=service.createEntry(1,2,{VdrChangeEvent(VdrChangeType::MusicPlaybackChanged)},"backend-music");
        assertDomains(playback,{"music","musicPlayback"});
        const auto catalog=service.createEntry(2,2,{VdrChangeEvent(VdrChangeType::MusicChanged)},"backend-music");
        assertDomains(catalog,{"music","musicCatalog"});
        const auto combined=service.createEntry(3,2,{VdrChangeEvent(VdrChangeType::MusicPlaybackChanged),VdrChangeEvent(VdrChangeType::MusicChanged)},"backend-music");
        assertDomains(combined,{"music","musicPlayback","musicCatalog"});
        const auto weather=service.createEntry(4,2,{VdrChangeEvent(VdrChangeType::WeatherChanged)},"backend-weather");
        assertDomains(weather,{"weather"});
        const auto iptv=service.createEntry(5,2,{VdrChangeEvent(VdrChangeType::IptvChanged)},"backend-iptv");
        assertDomains(iptv,{"iptv"});
        assert(iptv.backendId()=="backend-iptv");
    }
    test_epg_metadata_completion_uses_narrow_domain();
    test_feed_retention_limits_and_monotonic_cursor();
    test_entry_stores_sequence_generation_backend_and_domains();
    test_entry_stores_explicit_backend_id();
    test_feed_tracks_latest_entry();
    test_service_creates_feed_from_change_events();
    test_service_does_not_add_empty_feed_entry();
    test_change_feed_service_preserves_backend_id();
    test_continue_watching_change_uses_narrow_backend_domain();
    test_media_import_sources_change_uses_narrow_backend_domain();
    test_media_import_preview_change_uses_narrow_backend_domain();
    test_epg_metadata_worker_wakes_on_demand_and_stop();
    test_epg_metadata_completion_uses_narrow_backend_domain();
    test_recording_index_change_uses_narrow_backend_domain();
    test_recording_marks_change_uses_narrow_domain();
    test_recording_cut_change_uses_narrow_domain();
    test_append_changes_adds_next_sequence_number();
    test_append_changes_increments_sequence_number();
    test_append_changes_does_not_add_empty_entry();
    test_append_changes_preserves_recording_id_scope();
    test_append_changes_preserves_backend_id();
    test_append_changes_preserves_multiple_changed_domains();
    test_append_changes_preserves_multiple_backend_entries();
    test_explicit_live_overlay_change_is_not_duplicated();
    test_recording_marks_change_tracker_consumes_each_advance_once();
    test_recording_marks_change_tracker_fences_unusable_continuity();

    std::cout << "test_snapshot_change_feed passed" << std::endl;
    return 0;
}
