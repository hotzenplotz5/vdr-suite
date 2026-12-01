#include "SnapshotCacheService.h"

#include <cassert>
#include <vector>

static void test_service_exposes_existing_cache_boundary()
{
    SnapshotCache cache;
    SnapshotCacheService service(cache);

    assert(!service.cache().hasSnapshot());
    assert(service.generation() == 0);

    VdrSnapshot snapshot;
    service.cache().update(snapshot);

    assert(service.cache().hasSnapshot());

    service.cache().clear();

    assert(!service.cache().hasSnapshot());
    assert(service.generation() == 0);
}

static void test_update_snapshot_replaces_complete_snapshot()
{
    SnapshotCache cache;
    SnapshotCacheService service(cache);

    VdrSnapshot snapshot;
    snapshot.status.enabled = true;
    snapshot.status.mode = "test";
    snapshot.status.state = "connected";

    service.updateSnapshot(snapshot);

    assert(service.cache().hasSnapshot());
    assert(service.generation() == 1);
    assert(service.cache().snapshot().status.enabled == true);
    assert(service.cache().snapshot().status.mode == "test");
    assert(service.cache().snapshot().status.state == "connected");
}

static void test_event_free_snapshot_does_not_mark_preview_cache_ready()
{
    SnapshotCache cache;
    SnapshotCacheService service(cache);

    VdrSnapshot snapshot;
    snapshot.backendId = "default";

    service.updateSnapshot(snapshot);

    assert(service.searchTimerPreviewEpgCache().eventsForBackend("default") == nullptr);
}

static void test_service_exposes_backend_identity()
{
    SnapshotCache cache;
    SnapshotCacheService service(cache);

    assert(service.backendId() == "default");

    VdrSnapshot snapshot;
    snapshot.backendId = "parents-vdr";

    service.updateSnapshot(snapshot);

    assert(service.cache().hasSnapshot());
    assert(service.backendId() == "parents-vdr");

    service.clear();

    assert(!service.cache().hasSnapshot());
    assert(service.backendId() == "default");
}

static void test_update_status_updates_only_status_domain()
{
    SnapshotCache cache;
    SnapshotCacheService service(cache);

    VdrSnapshot snapshot;

    VdrRecording recording;
    recording.id = "recording-1";
    snapshot.recordings.push_back(recording);

    service.updateSnapshot(snapshot);

    VdrStatus status;
    status.enabled = true;
    status.mode = "partial";
    status.state = "connected";

    service.updateStatus(status);

    assert(service.cache().hasSnapshot());
    assert(service.generation() == 2);
    assert(service.cache().snapshot().status.enabled == true);
    assert(service.cache().snapshot().status.mode == "partial");
    assert(service.cache().snapshot().recordings.size() == 1);
    assert(service.cache().snapshot().recordings[0].id == "recording-1");
}

static void test_update_recordings_updates_only_recordings_domain()
{
    SnapshotCache cache;
    SnapshotCacheService service(cache);

    VdrSnapshot snapshot;
    snapshot.status.enabled = true;
    snapshot.status.mode = "test";

    service.updateSnapshot(snapshot);

    VdrRecording recording;
    recording.id = "recording-1";

    service.updateRecordings({ recording });

    assert(service.cache().hasSnapshot());
    assert(service.generation() == 2);
    assert(service.cache().snapshot().status.enabled == true);
    assert(service.cache().snapshot().status.mode == "test");
    assert(service.cache().snapshot().recordings.size() == 1);
    assert(service.cache().snapshot().recordings[0].id == "recording-1");
}

static void test_remove_recording_for_backend_is_targeted()
{
    SnapshotCache cache;
    SnapshotCacheService service(cache);

    VdrSnapshot snapshot;
    snapshot.backendId = "home-vdr";

    VdrRecording keep;
    keep.id = "recording-keep";
    keep.backendNativeId = "/srv/vdr/video/keep.rec";

    VdrRecording remove;
    remove.id = "recording-remove";
    remove.backendNativeId = "/srv/vdr/video/remove.rec";

    snapshot.recordings = {keep, remove};
    service.updateSnapshotForBackend("home-vdr", snapshot);
    const int generationBeforeRemove = service.generation();

    service.removeRecordingForBackend(
        "home-vdr",
        remove.backendNativeId);

    const VdrSnapshot* updated =
        service.cache().snapshotForBackend("home-vdr");

    assert(updated != nullptr);
    assert(updated->recordings.size() == 1);
    assert(updated->recordings.front().backendNativeId == keep.backendNativeId);
    assert(service.generation() == generationBeforeRemove + 1);

    service.removeRecordingForBackend(
        "home-vdr",
        "/srv/vdr/video/missing.rec");
    assert(service.generation() == generationBeforeRemove + 1);
}

static void test_update_timers_updates_only_timers_domain()
{
    SnapshotCache cache;
    SnapshotCacheService service(cache);

    VdrTimer timer;
    timer.id = "timer-1";

    service.updateTimers({ timer });

    assert(service.cache().hasSnapshot());
    assert(service.generation() == 1);
    assert(service.cache().snapshot().timers.size() == 1);
    assert(service.cache().snapshot().timers[0].id == "timer-1");
}

static void test_update_channels_updates_only_channels_domain()
{
    SnapshotCache cache;
    SnapshotCacheService service(cache);

    VdrChannel channel;
    channel.id = "channel-1";

    service.updateChannels({ channel });

    assert(service.cache().hasSnapshot());
    assert(service.generation() == 1);
    assert(service.cache().snapshot().channels.size() == 1);
    assert(service.cache().snapshot().channels[0].id == "channel-1");
}

static void test_update_events_updates_only_events_domain()
{
    SnapshotCache cache;
    SnapshotCacheService service(cache);

    VdrEvent event;
    event.id = "event-1";

    service.updateEvents({ event });

    assert(service.cache().hasSnapshot());
    assert(service.generation() == 1);
    assert(service.cache().snapshot().events.size() == 1);
    assert(service.cache().snapshot().events[0].id == "event-1");
}

static void test_update_events_marks_preview_cache_ready()
{
    SnapshotCache cache;
    SnapshotCacheService service(cache);

    VdrEvent event;
    event.id = "event-1";

    service.updateEvents({ event });

    const std::vector<VdrEvent>* cachedEvents =
        service.searchTimerPreviewEpgCache().eventsForBackend("default");

    assert(cachedEvents != nullptr);
    assert(cachedEvents->size() == 1);
    assert(cachedEvents->at(0).id == "event-1");
}

static void test_update_empty_events_marks_preview_cache_ready_with_zero_events()
{
    SnapshotCache cache;
    SnapshotCacheService service(cache);

    service.updateEvents({});

    const std::vector<VdrEvent>* cachedEvents =
        service.searchTimerPreviewEpgCache().eventsForBackend("default");

    assert(cachedEvents != nullptr);
    assert(cachedEvents->empty());
}

static void test_merge_events_keeps_existing_events_and_replaces_matching_ids()
{
    SnapshotCache cache;
    SnapshotCacheService service(cache);

    VdrEvent existingEvent;
    existingEvent.id = "event-1";
    existingEvent.title = "old title";

    VdrEvent untouchedEvent;
    untouchedEvent.id = "event-2";
    untouchedEvent.title = "keep title";

    service.updateEvents({ existingEvent, untouchedEvent });

    VdrEvent updatedEvent;
    updatedEvent.id = "event-1";
    updatedEvent.title = "new title";

    VdrEvent newEvent;
    newEvent.id = "event-3";
    newEvent.title = "added title";

    service.mergeEvents({ updatedEvent, newEvent });

    assert(service.cache().hasSnapshot());
    assert(service.generation() == 2);
    assert(service.cache().snapshot().events.size() == 3);
    assert(service.cache().snapshot().events[0].id == "event-1");
    assert(service.cache().snapshot().events[0].title == "new title");
    assert(service.cache().snapshot().events[1].id == "event-2");
    assert(service.cache().snapshot().events[1].title == "keep title");
    assert(service.cache().snapshot().events[2].id == "event-3");
    assert(service.cache().snapshot().events[2].title == "added title");

    const std::vector<VdrEvent>* cachedEvents =
        service.searchTimerPreviewEpgCache().eventsForBackend("default");

    assert(cachedEvents != nullptr);
    assert(cachedEvents->size() == 3);
}

static void test_merge_events_for_backend_keeps_existing_backend_events()
{
    SnapshotCache cache;
    SnapshotCacheService service(cache);

    VdrSnapshot snapshot;
    snapshot.backendId = "home-vdr";

    VdrEvent existingEvent;
    existingEvent.id = "event-1";
    existingEvent.title = "old title";

    VdrEvent untouchedEvent;
    untouchedEvent.id = "event-2";
    untouchedEvent.title = "keep title";

    snapshot.events = { existingEvent, untouchedEvent };

    service.updateSnapshotForBackend("home-vdr", snapshot);

    VdrEvent updatedEvent;
    updatedEvent.id = "event-1";
    updatedEvent.title = "new title";

    VdrEvent newEvent;
    newEvent.id = "event-3";
    newEvent.title = "added title";

    service.mergeEventsForBackend("home-vdr", { updatedEvent, newEvent });

    const VdrSnapshot* updatedSnapshot =
        service.cache().snapshotForBackend("home-vdr");

    assert(updatedSnapshot != nullptr);
    assert(service.generation() == 2);
    assert(updatedSnapshot->events.size() == 3);
    assert(updatedSnapshot->events[0].id == "event-1");
    assert(updatedSnapshot->events[0].title == "new title");
    assert(updatedSnapshot->events[1].id == "event-2");
    assert(updatedSnapshot->events[1].title == "keep title");
    assert(updatedSnapshot->events[2].id == "event-3");
    assert(updatedSnapshot->events[2].title == "added title");

    const std::vector<VdrEvent>* cachedEvents =
        service.searchTimerPreviewEpgCache().eventsForBackend("home-vdr");

    assert(cachedEvents != nullptr);
    assert(cachedEvents->size() == 3);
}

// Same-backend partial updates leave the unrelated domain storage alone;
// the historical unscoped view still follows the latest backend.
static void test_scoped_updates_preserve_other_domains_and_legacy_view()
{
    SnapshotCache cache;
    SnapshotCacheService service(cache);
    VdrSnapshot first;
    first.backendId = "a";
    first.events.resize(4096);
    first.events.front().title = "first event";
    first.recordings.resize(128);
    first.recordings.front().backendNativeId = "recording-a";
    first.channels.resize(64);
    first.channels.front().id = "channel-a";
    first.searchTimers.resize(4);
    service.updateSnapshotForBackend("a", first);

    const auto* scoped = cache.snapshotForBackend("a");
    const auto* scopedEvents = scoped->events.data();
    const auto* legacyEvents = cache.snapshot().events.data();
    const auto* scopedRecordings = scoped->recordings.data();
    const auto* legacyRecordings = cache.snapshot().recordings.data();
    VdrStatus status;
    status.mode = "updated";
    service.updateStatusForBackend("a", status);
    VdrTimer timer;
    timer.id = "timer-a";
    service.updateTimersForBackend("a", {timer});
    assert(service.generation() == 3);
    assert(scoped->status.mode == "updated");
    assert(cache.snapshot().status.mode == "updated");
    assert(scoped->timers.front().id == "timer-a");
    assert(cache.snapshot().timers.front().id == "timer-a");
    assert(scoped->events.data() == scopedEvents);
    assert(cache.snapshot().events.data() == legacyEvents);
    assert(scoped->recordings.data() == scopedRecordings);
    assert(cache.snapshot().recordings.data() == legacyRecordings);
    assert(scoped->channels.front().id == "channel-a");
    assert(cache.snapshot().searchTimers.size() == 4);

    VdrSnapshot second;
    second.backendId = "b";
    second.events.resize(2);
    second.events.front().title = "second event";
    service.updateSnapshotForBackend("b", second);
    assert(cache.snapshot().backendId == "b");
    service.updateStatusForBackend("a", status);
    assert(cache.snapshot().backendId == "a");
    assert(cache.snapshot().events.size() == 4096);
    assert(cache.snapshot().events.front().title == "first event");
    assert(cache.snapshotForBackend("b")->events.front().title == "second event");
    assert(scoped->events.data() == scopedEvents);

    service.updateTimersForBackend("new", {timer});
    assert(cache.snapshot().backendId == "new");
    assert(cache.snapshot().events.empty());
    assert(cache.snapshotForBackend("new")->timers.size() == 1);
    service.updateStatus(status);
    assert(cache.snapshotForBackend("new")->status.mode == "updated");
    assert(service.generation() == 7);
}

static void test_clear_clears_cache()
{
    SnapshotCache cache;
    SnapshotCacheService service(cache);

    VdrSnapshot snapshot;
    service.updateSnapshot(snapshot);

    assert(service.cache().hasSnapshot());
    assert(service.generation() == 1);

    service.clear();

    assert(!service.cache().hasSnapshot());
    assert(service.generation() == 0);
    assert(service.searchTimerPreviewEpgCache().eventsForBackend("default") == nullptr);
}

int main()
{
    test_service_exposes_existing_cache_boundary();
    test_update_snapshot_replaces_complete_snapshot();
    test_event_free_snapshot_does_not_mark_preview_cache_ready();
    test_service_exposes_backend_identity();
    test_update_status_updates_only_status_domain();
    test_update_recordings_updates_only_recordings_domain();
    test_remove_recording_for_backend_is_targeted();
    test_update_timers_updates_only_timers_domain();
    test_update_channels_updates_only_channels_domain();
    test_update_events_updates_only_events_domain();
    test_update_events_marks_preview_cache_ready();
    test_update_empty_events_marks_preview_cache_ready_with_zero_events();
    test_merge_events_keeps_existing_events_and_replaces_matching_ids();
    test_merge_events_for_backend_keeps_existing_backend_events();
    test_scoped_updates_preserve_other_domains_and_legacy_view();
    test_clear_clears_cache();

    return 0;
}
