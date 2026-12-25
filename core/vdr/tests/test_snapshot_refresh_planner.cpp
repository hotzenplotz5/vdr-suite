#include "SnapshotRefreshPlanner.h"
#include "VdrChangeEvent.h"

#include <cassert>
#include <iostream>
#include <vector>

static void test_empty_events_create_empty_plan()
{
    SnapshotRefreshPlanner planner;

    const auto plan = planner.createPlan({});

    assert(plan.hasRefreshWork() == false);
    assert(plan.requiresFullSnapshot() == false);
}

static void test_single_domain_event_creates_matching_domain_refresh()
{
    SnapshotRefreshPlanner planner;

    const auto plan = planner.createPlan({
        VdrChangeEvent(VdrChangeType::ChannelsChanged)
    });

    assert(plan.hasRefreshWork() == true);
    assert(plan.requiresFullSnapshot() == false);
    assert(plan.shouldRefreshStatus() == false);
    assert(plan.shouldRefreshChannels() == true);
    assert(plan.shouldRefreshRecordings() == false);
    assert(plan.shouldRefreshTimers() == false);
    assert(plan.shouldRefreshEvents() == false);
    assert(plan.hasSelectiveEventRefresh() == false);
}

static void test_multiple_lightweight_domain_events_are_merged_into_one_plan()
{
    SnapshotRefreshPlanner planner;

    const auto plan = planner.createPlan({
        VdrChangeEvent(VdrChangeType::RecordingsChanged),
        VdrChangeEvent(VdrChangeType::TimersChanged)
    });

    assert(plan.hasRefreshWork() == true);
    assert(plan.requiresFullSnapshot() == false);
    assert(plan.shouldRefreshStatus() == false);
    assert(plan.shouldRefreshChannels() == false);
    assert(plan.shouldRefreshRecordings() == true);
    assert(plan.shouldRefreshTimers() == true);
    assert(plan.shouldRefreshEvents() == false);
}

static void test_events_changed_creates_selective_event_refresh_by_default()
{
    SnapshotRefreshPlanner planner;

    const auto plan = planner.createPlan({
        VdrChangeEvent(VdrChangeType::EventsChanged)
    });

    const auto query = plan.selectiveEventQuery();

    assert(plan.hasRefreshWork() == true);
    assert(plan.requiresFullSnapshot() == false);
    assert(plan.shouldRefreshEvents() == false);
    assert(plan.hasSelectiveEventRefresh() == true);
    assert(query.channelEventLimit == 2);
}

static void test_events_changed_falls_back_to_full_refresh_when_selective_refresh_is_disabled()
{
    DomainRefreshPolicy policy;
    policy.setAllowSelectiveEventRefresh(false);

    SnapshotRefreshPlanner planner(policy);

    const auto plan = planner.createPlan({
        VdrChangeEvent(VdrChangeType::EventsChanged)
    });

    assert(plan.hasRefreshWork() == true);
    assert(plan.requiresFullSnapshot() == false);
    assert(plan.shouldRefreshEvents() == true);
    assert(plan.hasSelectiveEventRefresh() == false);
}

static void test_mixed_events_change_keeps_lightweight_refreshes_only()
{
    SnapshotRefreshPlanner planner;

    const auto plan = planner.createPlan({
        VdrChangeEvent(VdrChangeType::RecordingsChanged),
        VdrChangeEvent(VdrChangeType::EventsChanged),
        VdrChangeEvent(VdrChangeType::TimersChanged)
    });

    assert(plan.hasRefreshWork() == true);
    assert(plan.requiresFullSnapshot() == false);
    assert(plan.shouldRefreshRecordings() == true);
    assert(plan.shouldRefreshTimers() == true);
    assert(plan.shouldRefreshEvents() == false);
}

static void test_status_event_creates_status_refresh()
{
    SnapshotRefreshPlanner planner;

    const auto plan = planner.createPlan({
        VdrChangeEvent(VdrChangeType::StatusChanged)
    });

    assert(plan.hasRefreshWork() == true);
    assert(plan.shouldRefreshStatus() == true);
    assert(plan.shouldRefreshChannels() == false);
    assert(plan.shouldRefreshRecordings() == false);
    assert(plan.shouldRefreshTimers() == false);
    assert(plan.shouldRefreshEvents() == false);
}

static void test_recording_marks_event_does_not_refresh_snapshot_domains()
{
    SnapshotRefreshPlanner planner;

    const auto plan = planner.createPlan({
        VdrChangeEvent(VdrChangeType::RecordingMarksChanged),
        VdrChangeEvent(VdrChangeType::RecordingCutChanged)
    });

    assert(plan.hasRefreshWork() == false);
    assert(plan.requiresFullSnapshot() == false);
    assert(plan.shouldRefreshStatus() == false);
    assert(plan.shouldRefreshChannels() == false);
    assert(plan.shouldRefreshRecordings() == false);
    assert(plan.shouldRefreshTimers() == false);
    assert(plan.shouldRefreshEvents() == false);
    assert(plan.hasSelectiveEventRefresh() == false);
}

static void test_continue_watching_event_does_not_refresh_snapshot_domains()
{
    SnapshotRefreshPlanner planner;
    const auto plan = planner.createPlan({
        VdrChangeEvent(VdrChangeType::ContinueWatchingChanged)
    });
    assert(plan.hasRefreshWork() == false);
    assert(plan.requiresFullSnapshot() == false);
    assert(plan.hasSelectiveEventRefresh() == false);
}

static void test_live_overlay_event_does_not_refresh_snapshot_domains()
{
    SnapshotRefreshPlanner planner;

    const auto plan = planner.createPlan({
        VdrChangeEvent(VdrChangeType::LiveOverlayChanged)
    });

    assert(plan.hasRefreshWork() == false);
    assert(plan.requiresFullSnapshot() == false);
    assert(plan.shouldRefreshStatus() == false);
    assert(plan.shouldRefreshChannels() == false);
    assert(plan.shouldRefreshRecordings() == false);
    assert(plan.shouldRefreshTimers() == false);
    assert(plan.shouldRefreshEvents() == false);
    assert(plan.hasSelectiveEventRefresh() == false);
}

static void test_music_event_does_not_refresh_snapshot_domains()
{
    SnapshotRefreshPlanner planner;
    const auto plan = planner.createPlan({VdrChangeEvent(VdrChangeType::MusicChanged)});
    assert(!plan.hasRefreshWork());
    assert(!plan.requiresFullSnapshot());
    assert(!plan.hasSelectiveEventRefresh());
    const auto mixed = planner.createPlan({
        VdrChangeEvent(VdrChangeType::MusicChanged),
        VdrChangeEvent(VdrChangeType::TimersChanged)});
    assert(mixed.shouldRefreshTimers());
    assert(!mixed.shouldRefreshEvents());
    assert(!mixed.shouldRefreshRecordings());
}

int main()
{
    test_music_event_does_not_refresh_snapshot_domains();
    for (const auto type : {VdrChangeType::IptvChanged, VdrChangeType::WeatherChanged, VdrChangeType::MusicPlaybackChanged,
                            VdrChangeType::HbbtvPresentationChanged}) {
        SnapshotRefreshPlanner planner;
        const auto narrow = planner.createPlan({VdrChangeEvent(type)});
        assert(!narrow.hasRefreshWork());
        assert(!narrow.requiresFullSnapshot());
        assert(!narrow.hasSelectiveEventRefresh());
        const auto mixed = planner.createPlan({
            VdrChangeEvent(type), VdrChangeEvent(VdrChangeType::TimersChanged)});
        assert(mixed.shouldRefreshTimers());
        assert(!mixed.shouldRefreshRecordings());
        assert(!mixed.shouldRefreshEvents());
        assert(!mixed.requiresFullSnapshot());
    }
    test_empty_events_create_empty_plan();
    test_single_domain_event_creates_matching_domain_refresh();
    test_multiple_lightweight_domain_events_are_merged_into_one_plan();
    test_events_changed_creates_selective_event_refresh_by_default();
    test_events_changed_falls_back_to_full_refresh_when_selective_refresh_is_disabled();
    test_mixed_events_change_keeps_lightweight_refreshes_only();
    test_status_event_creates_status_refresh();
    test_recording_marks_event_does_not_refresh_snapshot_domains();
    test_continue_watching_event_does_not_refresh_snapshot_domains();
    assert(!SnapshotRefreshPlanner().createPlan({
        VdrChangeEvent(VdrChangeType::EpgMetadataChanged)}).hasRefreshWork());
    test_live_overlay_event_does_not_refresh_snapshot_domains();

    std::cout
        << "test_snapshot_refresh_planner passed"
        << std::endl;

    return 0;
}
