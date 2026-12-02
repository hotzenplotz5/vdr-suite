#ifndef VDR_SNAPSHOT_H
#define VDR_SNAPSHOT_H

#include "SearchTimer.h"
#include "VdrChannel.h"
#include "VdrEvent.h"
#include "VdrRecording.h"
#include "VdrStatus.h"
#include "VdrTimer.h"

#include <cstddef>
#include <string>
#include <vector>

struct VdrSnapshot {
    std::string backendId = "default";
    VdrStatus status;
    std::vector<VdrRecording> recordings;
    std::vector<VdrTimer> timers;
    std::vector<SearchTimer> searchTimers;
    std::vector<VdrChannel> channels;
    std::vector<VdrEvent> events;
};

// Value-only projection for serial Core snapshot health/summary reads.
struct VdrSnapshotSummary
{
    std::string backendId;
    bool available = false;
    VdrStatus status{false, "", "", 0, ""};
    std::size_t channelCount = 0;
    std::size_t eventCount = 0;
    std::size_t timerCount = 0;
    std::size_t recordingCount = 0;

    static VdrSnapshotSummary fromSnapshot(const VdrSnapshot* snapshot)
    {
        if (!snapshot) return {};
        VdrSnapshotSummary result;
        result.backendId = snapshot->backendId;
        result.available = true;
        result.status = snapshot->status;
        result.channelCount = snapshot->channels.size();
        result.eventCount = snapshot->events.size();
        result.timerCount = snapshot->timers.size();
        result.recordingCount = snapshot->recordings.size();
        return result;
    }
};

#endif
