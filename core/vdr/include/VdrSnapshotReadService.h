#pragma once

#include "ISnapshotAccessService.h"
#include "SearchTimer.h"
#include "SearchTimerPreviewEpgCache.h"
#include "VdrChannel.h"
#include "VdrEvent.h"
#include "VdrRecording.h"
#include "VdrStatus.h"
#include "VdrTimer.h"

#include <cstddef>
#include <string>
#include <vector>

// Value-only projection for serial Core snapshot health/summary reads.
struct VdrSnapshotSummary
{
    bool available = false;
    VdrStatus status{false, "", "", 0, ""};
    std::size_t channelCount = 0;
    std::size_t eventCount = 0;
    std::size_t timerCount = 0;
    std::size_t recordingCount = 0;
};

class VdrSnapshotReadService
{
public:
    explicit VdrSnapshotReadService(
        ISnapshotAccessService& snapshotAccessService);

    bool hasSnapshot() const;
    bool hasSnapshotForBackend(const std::string& backendId) const;
    std::vector<VdrSnapshot> getSnapshots() const;
    VdrSnapshotSummary getSummary() const;
    VdrSnapshotSummary getSummaryForBackend(const std::string& backendId) const;

    VdrStatus getStatus() const;
    VdrStatus getStatusForBackend(const std::string& backendId) const;

    std::vector<VdrRecording> getRecordings() const;
    std::vector<VdrRecording> getRecordingsForBackend(const std::string& backendId) const;

    std::vector<VdrTimer> getTimers() const;
    std::vector<VdrTimer> getTimersForBackend(const std::string& backendId) const;

    std::vector<SearchTimer> getSearchTimers() const;
    std::vector<SearchTimer> getSearchTimersForBackend(const std::string& backendId) const;

    std::vector<VdrChannel> getChannels() const;
    std::vector<VdrChannel> getChannelsForBackend(const std::string& backendId) const;

    std::vector<VdrEvent> getEvents() const;
    std::vector<VdrEvent> getEventsForBackend(const std::string& backendId) const;

    SearchTimerPreviewEpgCache& searchTimerPreviewEpgCache();
    const SearchTimerPreviewEpgCache& searchTimerPreviewEpgCache() const;

private:
    ISnapshotAccessService& snapshotAccessService_;
};
