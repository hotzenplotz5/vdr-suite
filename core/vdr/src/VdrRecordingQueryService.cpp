#include "VdrRecordingQueryService.h"

#include "VdrRecordingCacheRepository.h"
#include "VdrRecordingDuration.h"
#include "VdrService.h"
#include "VdrRecordingQueryMatcher.h"

#include <algorithm>
#include <vector>

VdrRecordingQueryService::VdrRecordingQueryService(
    VdrService& vdrService,
    VdrRecordingCacheRepository* recordingCacheRepository,
    const std::string& defaultBackendId)
    : vdrService_(vdrService),
      recordingCacheRepository_(recordingCacheRepository),
      defaultBackendId_(defaultBackendId.empty() ? "default" : defaultBackendId)
{
}

VdrRecordingQueryResult VdrRecordingQueryService::queryRecordings(
    const VdrRecordingQuery& query) const
{
    const auto allRecordings =
        loadRecordings(query);

    std::vector<VdrRecording> filteredRecordings;

    for (const auto& recording : allRecordings)
    {
        VdrRecordingQueryMatcher matcher;

        if (matcher.matches(recording, query))
        {
            filteredRecordings.push_back(recording);
        }
    }

    if (query.hasSort())
    {
        // Reverse the operands, not the result: equal values must compare
        // false in both directions. Keep catalog order for equal keys so
        // adjacent Home pages do not reshuffle tied recording timestamps.
        std::stable_sort(
            filteredRecordings.begin(),
            filteredRecordings.end(),
            [&query](const VdrRecording& left, const VdrRecording& right)
            {
                const auto& a = query.sortDescending() ? right : left;
                const auto& b = query.sortDescending() ? left : right;
                switch (query.sortField())
                {
                    case VdrRecordingSortField::Title: return a.title < b.title;
                    case VdrRecordingSortField::StartTime: return a.startTime < b.startTime;
                    case VdrRecordingSortField::Duration: return a.durationSeconds < b.durationSeconds;
                    case VdrRecordingSortField::Size: return a.sizeMb < b.sizeMb;
                    case VdrRecordingSortField::None: return false;
                }
                return false;
            });
    }

    const int totalCount =
        static_cast<int>(filteredRecordings.size());

    std::vector<VdrRecording> page;

    const int offset =
        std::max(0, query.offset());

    const int limit =
        query.limit();

    if (offset < totalCount)
    {
        const int end =
            query.hasLimit()
                ? std::min(totalCount, offset + limit)
                : totalCount;

        for (int index = offset; index < end; ++index)
        {
            page.push_back(filteredRecordings.at(
                static_cast<std::size_t>(index)));
        }
    }

    return VdrRecordingQueryResult(
        page,
        totalCount,
        limit,
        offset);
}

bool VdrRecordingQueryService::findRecordingById(
    const std::string& backendId,
    const std::string& recordingId,
    VdrRecording& recording) const
{
    if (recordingId.empty())
    {
        return false;
    }

    VdrRecordingQuery query = VdrRecordingQuery::all();
    if (!backendId.empty())
    {
        query.setBackendFilter(backendId);
    }

    const auto recordings = loadRecordings(query);
    const auto match = std::find_if(
        recordings.begin(),
        recordings.end(),
        [&recordingId](const VdrRecording& candidate)
        {
            return candidate.id == recordingId;
        });

    if (match == recordings.end())
    {
        return false;
    }

    recording = *match;
    vdrsuite::recording::enrichFromIndex(recording);
    return true;
}

bool VdrRecordingQueryService::updateCachedRecording(
    const VdrRecording& recording) const
{
    if (recordingCacheRepository_ == nullptr || recording.id.empty())
    {
        return false;
    }

    const std::string backendId =
        recording.backendId.empty()
            ? defaultBackendId_
            : recording.backendId;
    return recordingCacheRepository_->upsertRecordingsForBackend(
        backendId,
        {recording});
}

std::vector<VdrRecording> VdrRecordingQueryService::loadRecordings(
    const VdrRecordingQuery& query) const
{
    const std::string backendId =
        effectiveBackendId(query);

    if (recordingCacheRepository_ != nullptr)
    {
        // The production daemon owns Recording refresh through its dedicated
        // backend-scoped worker. A browser read must never start a competing
        // live VDR/RESTfulAPI Recording load merely because the cache is
        // currently empty, warming, stale or failed.
        return recordingCacheRepository_->findAllForBackend(backendId);
    }

    if (query.hasBackendFilter() &&
        backendId != defaultBackendId_)
    {
        return {};
    }

    std::vector<VdrRecording> liveRecordings =
        vdrService_.getRecordings();

    vdrsuite::recording::normalizeForCatalog(liveRecordings);

    return liveRecordings;
}

std::string VdrRecordingQueryService::effectiveBackendId(
    const VdrRecordingQuery& query) const
{
    if (query.hasBackendFilter())
    {
        return query.backendFilter();
    }

    return defaultBackendId_;
}
