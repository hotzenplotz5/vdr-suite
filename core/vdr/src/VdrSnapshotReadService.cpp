#include "VdrSnapshotReadService.h"

namespace
{
VdrSnapshotSummary summarize(const VdrSnapshot* snapshot)
{
    if (!snapshot) return {};
    VdrSnapshotSummary result;
    result.available = true;
    result.status = snapshot->status;
    result.channelCount = snapshot->channels.size();
    result.eventCount = snapshot->events.size();
    result.timerCount = snapshot->timers.size();
    result.recordingCount = snapshot->recordings.size();
    return result;
}
}

VdrSnapshotReadService::VdrSnapshotReadService(
    ISnapshotAccessService& snapshotAccessService)
    : snapshotAccessService_(snapshotAccessService)
{
}

bool VdrSnapshotReadService::hasSnapshot() const
{
    return snapshotAccessService_.hasSnapshot();
}

std::vector<VdrSnapshot> VdrSnapshotReadService::getSnapshots() const
{
    return snapshotAccessService_.snapshots();
}

VdrSnapshotSummary VdrSnapshotReadService::getSummary() const
{
    return summarize(snapshotAccessService_.snapshot());
}

VdrSnapshotSummary VdrSnapshotReadService::getSummaryForBackend(
    const std::string& backendId) const
{
    return summarize(snapshotAccessService_.snapshotForBackend(backendId));
}

bool VdrSnapshotReadService::hasSnapshotForBackend(
    const std::string& backendId) const
{
    return snapshotAccessService_.hasSnapshotForBackend(backendId);
}

VdrStatus VdrSnapshotReadService::getStatus() const
{
    const auto snapshot = snapshotAccessService_.snapshot();

    if (!snapshot)
    {
        return {false, "", "", 0, ""};
    }

    return snapshot->status;
}

VdrStatus VdrSnapshotReadService::getStatusForBackend(
    const std::string& backendId) const
{
    const auto snapshot =
        snapshotAccessService_.snapshotForBackend(backendId);

    if (!snapshot)
    {
        return {false, "", "", 0, ""};
    }

    return snapshot->status;
}

std::vector<VdrRecording> VdrSnapshotReadService::getRecordings() const
{
    const auto snapshot = snapshotAccessService_.snapshot();
    return snapshot ? snapshot->recordings : std::vector<VdrRecording>{};
}

std::vector<VdrRecording> VdrSnapshotReadService::getRecordingsForBackend(
    const std::string& backendId) const
{
    const auto snapshot =
        snapshotAccessService_.snapshotForBackend(backendId);

    return snapshot ? snapshot->recordings : std::vector<VdrRecording>{};
}

std::vector<VdrTimer> VdrSnapshotReadService::getTimers() const
{
    const auto snapshot = snapshotAccessService_.snapshot();
    return snapshot ? snapshot->timers : std::vector<VdrTimer>{};
}

std::vector<VdrTimer> VdrSnapshotReadService::getTimersForBackend(
    const std::string& backendId) const
{
    const auto snapshot =
        snapshotAccessService_.snapshotForBackend(backendId);

    return snapshot ? snapshot->timers : std::vector<VdrTimer>{};
}

std::vector<SearchTimer> VdrSnapshotReadService::getSearchTimers() const
{
    const auto snapshot = snapshotAccessService_.snapshot();
    return snapshot ? snapshot->searchTimers : std::vector<SearchTimer>{};
}

std::vector<SearchTimer> VdrSnapshotReadService::getSearchTimersForBackend(
    const std::string& backendId) const
{
    const auto snapshot =
        snapshotAccessService_.snapshotForBackend(backendId);

    return snapshot ? snapshot->searchTimers : std::vector<SearchTimer>{};
}

std::vector<VdrChannel> VdrSnapshotReadService::getChannels() const
{
    const auto snapshot = snapshotAccessService_.snapshot();
    return snapshot ? snapshot->channels : std::vector<VdrChannel>{};
}

std::vector<VdrChannel> VdrSnapshotReadService::getChannelsForBackend(
    const std::string& backendId) const
{
    const auto snapshot =
        snapshotAccessService_.snapshotForBackend(backendId);

    return snapshot ? snapshot->channels : std::vector<VdrChannel>{};
}

std::vector<VdrEvent> VdrSnapshotReadService::getEvents() const
{
    const auto snapshot = snapshotAccessService_.snapshot();
    return snapshot ? snapshot->events : std::vector<VdrEvent>{};
}

std::vector<VdrEvent> VdrSnapshotReadService::getEventsForBackend(
    const std::string& backendId) const
{
    const auto snapshot =
        snapshotAccessService_.snapshotForBackend(backendId);

    return snapshot ? snapshot->events : std::vector<VdrEvent>{};
}

SearchTimerPreviewEpgCache& VdrSnapshotReadService::searchTimerPreviewEpgCache()
{
    return snapshotAccessService_.searchTimerPreviewEpgCache();
}

const SearchTimerPreviewEpgCache& VdrSnapshotReadService::searchTimerPreviewEpgCache() const
{
    return snapshotAccessService_.searchTimerPreviewEpgCache();
}
