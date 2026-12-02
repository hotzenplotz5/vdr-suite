#pragma once

#include "SearchTimer.h"
#include "VdrChannel.h"
#include "VdrEvent.h"
#include "VdrRecording.h"
#include "VdrSnapshot.h"
#include "VdrStatus.h"
#include "VdrTimer.h"
#include "VdrTimerConflict.h"
#include "VdrCapabilitySet.h"

#include <string>
#include <vector>

class VdrSnapshotReadJsonSerializer
{
public:
    std::string serializeStatus(
        const VdrStatus& status) const;

    std::string serializeRecordings(
        const std::vector<VdrRecording>& recordings) const;

    std::string serializeTimers(
        const std::vector<VdrTimer>& timers) const;

    std::string serializeTimerConflictReport(
        const VdrTimerConflictReport& report) const;

    std::string serializeSearchTimers(
        const std::vector<SearchTimer>& searchTimers) const;

    std::string serializeChannels(
        const std::vector<VdrChannel>& channels) const;

    std::string serializeEvents(
        const std::vector<VdrEvent>& events) const;

    std::string serializeHealth(
        bool snapshotAvailable,
        const VdrStatus& status,
        std::size_t channelCount,
        std::size_t eventCount,
        std::size_t timerCount,
        std::size_t recordingCount,
        const std::string& backendId = "default") const;

    std::string serializeSnapshotSummary(
        bool snapshotAvailable,
        std::size_t channelCount,
        std::size_t eventCount,
        std::size_t timerCount,
        std::size_t recordingCount,
        const std::string& backendId = "default",
        std::int64_t diskFreeMb = -1) const;

    std::string serializeSnapshots(
        const std::vector<VdrSnapshot>& snapshots) const;

    std::string serializeSnapshotSummaries(
        const std::vector<VdrSnapshotSummary>& summaries) const;

    std::string serializeCapabilities(
        const VdrCapabilitySet& capabilities) const;
};
