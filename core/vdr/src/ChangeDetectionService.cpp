#include "ChangeDetectionService.h"

std::vector<VdrChangeEvent> ChangeDetectionService::detectChanges(
    const VdrChangeState& previous,
    const VdrChangeState& current,
    bool refreshAfterGenerationChange) const
{
    std::vector<VdrChangeEvent> events;
    // Native counters can repeat after restart. An absent boot ID is not
    // evidence of a restart for older providers.
    const bool restarted = refreshAfterGenerationChange ||
        (!previous.bootId.empty() && !current.bootId.empty() &&
            previous.bootId != current.bootId);

    if (restarted || previous.statusVersion != current.statusVersion) {
        events.emplace_back(VdrChangeType::StatusChanged);
    }

    if (restarted || previous.channelsVersion != current.channelsVersion) {
        events.emplace_back(VdrChangeType::ChannelsChanged);
    }

    if (restarted || previous.recordingsVersion != current.recordingsVersion) {
        events.emplace_back(VdrChangeType::RecordingsChanged);
    }

    if (restarted || previous.timersVersion != current.timersVersion) {
        events.emplace_back(VdrChangeType::TimersChanged);
    }

    if (restarted || previous.searchTimersVersion != current.searchTimersVersion) {
        events.emplace_back(VdrChangeType::SearchTimersChanged);
    }

    if (restarted || previous.eventsVersion != current.eventsVersion) {
        events.emplace_back(VdrChangeType::EventsChanged);
    }

    return events;
}
