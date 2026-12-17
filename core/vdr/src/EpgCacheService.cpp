#include "EpgCacheService.h"

#include "EpgArtworkEnrichmentService.h"
#include "EpgMetadataMaterializationQueue.h"
#include "SearchTimerPreviewEpgCache.h"

#include <chrono>
#include <map>
#include <sstream>
#include <utility>

namespace
{
long long currentEpochSeconds()
{
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

long long elapsedMilliseconds(
    const std::chrono::steady_clock::time_point& startedAt)
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - startedAt).count();
}

std::vector<std::string> splitChannelIds(const std::string& value)
{
    std::vector<std::string> result;
    std::istringstream input(value);
    std::string channelId;
    while (std::getline(input, channelId, ','))
    {
        if (!channelId.empty())
        {
            result.push_back(channelId);
        }
    }
    return result;
}

std::vector<std::string> authoritativeChannelsFor(
    const VdrEventQuery& query,
    const std::vector<VdrEvent>& events)
{
    // The ordered count map also represents explicitly requested channels
    // with no returned events. No second tree of channel IDs is needed.
    std::map<std::string, std::size_t> counts;
    for (const VdrEvent& event : events)
    {
        if (!event.channelId.empty())
        {
            ++counts[event.channelId];
        }
    }

    for (const std::string& channelId : splitChannelIds(query.channelId))
    {
        counts.try_emplace(channelId, 0);
    }

    std::vector<std::string> authoritative;
    authoritative.reserve(counts.size());
    for (const auto& entry : counts)
    {
        if (query.channelEventLimit <= 0 ||
            entry.second < static_cast<std::size_t>(query.channelEventLimit))
        {
            authoritative.push_back(entry.first);
        }
    }
    return authoritative;
}

}

EpgCacheService::EpgCacheService(
    EpgEventRepository& repository,
    VdrService& vdrService,
    EpgArtworkEnrichmentService* artworkEnrichmentService,
    EpgEventRepository* readRepository,
    SearchTimerPreviewEpgCache* searchTimerPreviewEpgCache)
    : repository_(repository),
      readRepository_(readRepository != nullptr ? readRepository : &repository),
      vdrService_(vdrService),
      artworkEnrichmentService_(artworkEnrichmentService),
      searchTimerPreviewEpgCache_(searchTimerPreviewEpgCache)
{
}

EpgCacheRefreshResult EpgCacheService::refreshBackendWindow(
    const std::string& backendId,
    const VdrEventQuery& query,
    bool publishSearchTimerPreview)
{
    return completeBackendWindow(backendId, query, acquireBackendWindow(query),
        publishSearchTimerPreview);
}

EpgCacheRefreshAcquisition EpgCacheService::acquireBackendWindow(
    const VdrEventQuery& query) const
{
    EpgCacheRefreshAcquisition acquired;
    acquired.startedAt = currentEpochSeconds();
    acquired.steadyStartedAt = std::chrono::steady_clock::now();
    if (isBoundedRefreshQuery(query)) {
        try {
            acquired.events = vdrService_.getEventsForRefresh(query);
            acquired.fetched = true;
        } catch (...) {
            // Complete the failure on the existing cache owner. A failed
            // provider response must not be interpreted as an empty window.
        }
    }
    return acquired;
}

EpgCacheRefreshResult EpgCacheService::completeBackendWindow(
    const std::string& backendId, const VdrEventQuery& query,
    EpgCacheRefreshAcquisition acquired, bool publishSearchTimerPreview)
{
    const std::string normalizedBackendId = normalizeBackendId(backendId);
    const auto startedAt = acquired.startedAt;
    const auto steadyStartedAt = acquired.steadyStartedAt;
    EpgCacheRefreshResult result;
    result.accepted = isBoundedRefreshQuery(query);
    result.artworkEnrichmentAvailable = artworkEnrichmentService_ != nullptr;

    if (!result.accepted)
    {
        updateStatusForBackend(
            normalizedBackendId,
            result,
            startedAt,
            currentEpochSeconds(),
            elapsedMilliseconds(steadyStartedAt),
            "refresh-not-accepted");
        return result;
    }

    if (!acquired.fetched) {
        updateStatusForBackend(normalizedBackendId, result, startedAt,
            currentEpochSeconds(), elapsedMilliseconds(steadyStartedAt), "provider-fetch-failed");
        return result;
    }

    auto events = std::move(acquired.events);

    result.fetched = true;
    result.eventCount = events.size();
    result.authoritative = isAuthoritativeRefreshQuery(query);

    if (result.authoritative)
    {
        const std::vector<std::string> authoritativeChannels =
            authoritativeChannelsFor(query, events);
        if (!authoritativeChannels.empty())
        {
            const long long from = query.from;
            const long long until = from + query.timespan;
            const EpgAuthoritativeWindowResult stored =
                repository_.replaceAuthoritativeWindowForBackend(
                    normalizedBackendId,
                    std::to_string(from),
                    std::to_string(until),
                    authoritativeChannels,
                    events);
            result.stored = stored.stored;
            result.removedEventCount = stored.removedEvents.size();
        }
        else
        {
            result.stored = repository_.upsertEventsForBackend(
                normalizedBackendId,
                events);
        }
    }
    else
    {
        result.stored = repository_.upsertEventsForBackend(
            normalizedBackendId,
            events);
    }

    // Both the background and explicit API refresh use this committed
    // cache boundary. Wake the existing Genre worker, not a second poller.
    if (result.stored)
        EpgMetadataMaterializationQueue::instance().notifyCacheStored(normalizedBackendId);

    // The EPG warmup already fetched this bounded native event window.
    // Reuse its successful authoritative payload for SearchTimer matching.
    // Selective reads must never replace the full preview catalogue.
    std::shared_ptr<const std::vector<VdrEvent>> publishedEvents;
    if (publishSearchTimerPreview && searchTimerPreviewEpgCache_ &&
        result.stored && query.channelId.empty() &&
        isAuthoritativeRefreshQuery(query))
    {
        publishedEvents = searchTimerPreviewEpgCache_->updateReadyOwned(
            normalizedBackendId, std::move(events));
    }

    if (result.stored && artworkEnrichmentService_ != nullptr)
    {
        // Use the exact generation just published, not a second cache read.
        const EpgArtworkEnrichmentResult artworkResult =
            artworkEnrichmentService_->enrich(normalizedBackendId,
                publishedEvents ? *publishedEvents : events);
        result.artworkQueueAvailable = artworkResult.queueAvailable;
        result.artworkQueued = artworkResult.queued;
        result.artworkDeduplicated = artworkResult.deduplicated;
        result.artworkSuppressed = artworkResult.suppressed;
        result.artworkDropped = artworkResult.dropped;
    }

    updateStatusForBackend(
        normalizedBackendId,
        result,
        startedAt,
        currentEpochSeconds(),
        elapsedMilliseconds(steadyStartedAt),
        result.stored ? "" : "store-failed");

    return result;
}

EpgCacheStatus EpgCacheService::getStatusForBackend(
    const std::string& backendId) const
{
    const std::string normalizedBackendId = normalizeBackendId(backendId);

    EpgCacheStatus status;
    status.backendId = normalizedBackendId;
    status.eventCount = readRepository_->countForBackend(normalizedBackendId);
    status.ready = status.eventCount > 0;

    std::lock_guard<std::mutex> lock(statusMutex_);

    const auto found = refreshMetadataByBackend_.find(normalizedBackendId);

    if (found == refreshMetadataByBackend_.end())
    {
        return status;
    }

    const RefreshMetadata& metadata = found->second;
    status.lastRefreshKnown = metadata.known;
    status.lastRefreshAccepted = metadata.accepted;
    status.lastRefreshFetched = metadata.fetched;
    status.lastRefreshStored = metadata.stored;
    status.lastRefreshEventCount = metadata.eventCount;
    status.lastRefreshStartedAt = metadata.startedAt;
    status.lastRefreshFinishedAt = metadata.finishedAt;
    status.lastRefreshDurationMs = metadata.durationMs;
    status.lastError = metadata.lastError;

    return status;
}

std::vector<VdrEvent> EpgCacheService::findNowNextForBackend(
    const std::string& backendId,
    const std::string& channelId,
    const std::string& fromTime,
    int eventLimit) const
{
    return readRepository_->findNowNextForBackend(
        backendId,
        channelId,
        fromTime,
        eventLimit);
}

std::vector<VdrEvent>
EpgCacheService::findNowNextPerChannelForBackend(
    const std::string& backendId,
    const std::string& channelId,
    const std::string& fromTime,
    int perChannelLimit) const
{
    return readRepository_->findNowNextPerChannelForBackend(
        backendId,
        channelId,
        fromTime,
        perChannelLimit);
}

std::optional<VdrEvent> EpgCacheService::findSourceEventForBackend(
    const std::string& backendId,
    const std::string& channelId,
    const std::string& nativeEventId) const
{
    return readRepository_ != nullptr
        ? readRepository_->findSourceEventForBackend(
            backendId, channelId, nativeEventId)
        : std::nullopt;
}

bool EpgCacheService::hasSourceEventIdForBackend(
    const std::string& backendId,
    const std::string& channelId,
    const std::string& eventId) const
{
    return readRepository_ != nullptr &&
        readRepository_->hasSourceEventIdForBackend(
            backendId, channelId, eventId);
}

std::vector<VdrEvent> EpgCacheService::findWindowForBackend(
    const std::string& backendId,
    const std::string& channelId,
    const std::string& fromTime,
    const std::string& untilTime,
    int eventLimit,
    const std::string& afterStartTime,
    const std::string& afterEventId) const
{
    return readRepository_->findWindowForBackend(
        backendId, channelId, fromTime, untilTime, eventLimit,
        afterStartTime, afterEventId);
}

bool EpgCacheService::hasWindowCursorAnchorForBackend(
    const std::string& backendId,
    const std::string& channelId,
    const std::string& fromTime,
    const std::string& untilTime,
    const std::string& startTime,
    const std::string& cacheEventId) const
{
    return readRepository_ &&
        readRepository_->hasWindowCursorAnchorForBackend(
            backendId, channelId, fromTime, untilTime,
            startTime, cacheEventId);
}

bool EpgCacheService::deleteExpiredForBackend(
    const std::string& backendId,
    const std::string& beforeEndTime)
{
    return repository_.deleteExpiredForBackend(
        backendId,
        beforeEndTime);
}

int EpgCacheService::countForBackend(
    const std::string& backendId) const
{
    return readRepository_->countForBackend(backendId);
}

bool EpgCacheService::containsEventForBackend(
    const std::string& backendId,
    const std::string& channelId,
    const std::string& eventId) const
{
    return readRepository_->containsEventForBackend(
        backendId,
        channelId,
        eventId);
}

bool EpgCacheService::isAuthoritativeRefreshQuery(
    const VdrEventQuery& query)
{
    return !query.onlyCount &&
        query.eventId.empty() &&
        query.from >= 0 &&
        query.timespan > 0 &&
        query.start < 0 &&
        query.limit <= 0;
}

bool EpgCacheService::isBoundedRefreshQuery(
    const VdrEventQuery& query)
{
    if (query.onlyCount)
    {
        return false;
    }

    if (!query.eventId.empty())
    {
        return true;
    }

    if (query.limit > 0 || query.channelEventLimit > 0)
    {
        return true;
    }

    if (query.timespan > 0)
    {
        return true;
    }

    if (!query.channelId.empty() && query.from >= 0)
    {
        return true;
    }

    return false;
}

void EpgCacheService::updateStatusForBackend(
    const std::string& backendId,
    const EpgCacheRefreshResult& result,
    long long startedAt,
    long long finishedAt,
    long long durationMs,
    const std::string& lastError)
{
    const std::string normalizedBackendId = normalizeBackendId(backendId);

    RefreshMetadata metadata;
    metadata.known = true;
    metadata.accepted = result.accepted;
    metadata.fetched = result.fetched;
    metadata.stored = result.stored;
    metadata.eventCount = result.eventCount;
    metadata.startedAt = startedAt;
    metadata.finishedAt = finishedAt;
    metadata.durationMs = durationMs;
    metadata.lastError = lastError;

    std::lock_guard<std::mutex> lock(statusMutex_);
    refreshMetadataByBackend_[normalizedBackendId] = metadata;
}

std::string EpgCacheService::normalizeBackendId(
    const std::string& backendId)
{
    if (backendId.empty())
    {
        return "default";
    }

    return backendId;
}
