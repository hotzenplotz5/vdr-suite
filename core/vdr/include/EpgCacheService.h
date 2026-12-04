#pragma once

#include "EpgEventRepository.h"
#include "VdrEvent.h"
#include "VdrEventQuery.h"
#include "VdrService.h"

#include <cstddef>
#include <chrono>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

class EpgArtworkEnrichmentService;
class SearchTimerPreviewEpgCache;

struct EpgCacheRefreshResult
{
    bool accepted = false;
    bool fetched = false;
    bool stored = false;
    bool authoritative = false;
    std::size_t eventCount = 0;
    std::size_t removedEventCount = 0;
    bool artworkEnrichmentAvailable = false;
    bool artworkQueueAvailable = true;
    std::size_t artworkQueued = 0;
    std::size_t artworkDeduplicated = 0;
    std::size_t artworkSuppressed = 0;
    std::size_t artworkDropped = 0;
};

struct EpgCacheRefreshAcquisition
{
    long long startedAt = 0;
    std::chrono::steady_clock::time_point steadyStartedAt;
    std::vector<VdrEvent> events;
    bool fetched = false;
};

struct EpgCacheStatus
{
    std::string backendId;
    bool ready = false;
    int eventCount = 0;

    bool lastRefreshKnown = false;
    bool lastRefreshAccepted = false;
    bool lastRefreshFetched = false;
    bool lastRefreshStored = false;
    std::size_t lastRefreshEventCount = 0;
    long long lastRefreshStartedAt = 0;
    long long lastRefreshFinishedAt = 0;
    long long lastRefreshDurationMs = 0;
    std::string lastError;
};

class EpgCacheService
{
public:
    EpgCacheService(
        EpgEventRepository& repository,
        VdrService& vdrService,
        EpgArtworkEnrichmentService* artworkEnrichmentService = nullptr,
        EpgEventRepository* readRepository = nullptr,
        SearchTimerPreviewEpgCache* searchTimerPreviewEpgCache = nullptr);

    EpgCacheRefreshResult refreshBackendWindow(
        const std::string& backendId,
        const VdrEventQuery& query,
        bool publishSearchTimerPreview = false);

    // Acquisition reads only the native provider. The existing caller owns
    // persistence, preview publication, artwork dispatch and refresh status.
    EpgCacheRefreshAcquisition acquireBackendWindow(const VdrEventQuery& query) const;
    EpgCacheRefreshResult completeBackendWindow(const std::string& backendId,
        const VdrEventQuery& query, EpgCacheRefreshAcquisition acquired,
        bool publishSearchTimerPreview = false);

    EpgCacheStatus getStatusForBackend(
        const std::string& backendId) const;

    std::vector<VdrEvent> findNowNextForBackend(
        const std::string& backendId,
        const std::string& channelId,
        const std::string& fromTime,
        int eventLimit) const;

    std::vector<VdrEvent> findNowNextPerChannelForBackend(
        const std::string& backendId,
        const std::string& channelId,
        const std::string& fromTime,
        int perChannelLimit) const;

    std::vector<VdrEvent> findWindowForBackend(
        const std::string& backendId,
        const std::string& channelId,
        const std::string& fromTime,
        const std::string& untilTime,
        int eventLimit,
        const std::string& afterStartTime = {},
        const std::string& afterEventId = {}) const;

    bool hasWindowCursorAnchorForBackend(
        const std::string& backendId,
        const std::string& channelId,
        const std::string& fromTime,
        const std::string& untilTime,
        const std::string& startTime,
        const std::string& cacheEventId) const;

    // Exact source-provenanced event from the same read-repository as
    // window display; no independent source of EPG truth.
    std::optional<VdrEvent> findSourceEventForBackend(
        const std::string& backendId,
        const std::string& channelId,
        const std::string& nativeEventId) const;

    // A nonempty returned EPG cache key does not prove a real source ID.
    // Expose only the read-repository's durable, exact provenance evidence.
    bool hasSourceEventIdForBackend(
        const std::string& backendId,
        const std::string& channelId,
        const std::string& eventId) const;

    bool deleteExpiredForBackend(
        const std::string& backendId,
        const std::string& beforeEndTime);

    int countForBackend(
        const std::string& backendId) const;

    bool containsEventForBackend(
        const std::string& backendId,
        const std::string& channelId,
        const std::string& eventId) const;

    static bool isBoundedRefreshQuery(
        const VdrEventQuery& query);

    static bool isAuthoritativeRefreshQuery(
        const VdrEventQuery& query);

private:
    struct RefreshMetadata
    {
        bool known = false;
        bool accepted = false;
        bool fetched = false;
        bool stored = false;
        std::size_t eventCount = 0;
        long long startedAt = 0;
        long long finishedAt = 0;
        long long durationMs = 0;
        std::string lastError;
    };

    EpgEventRepository& repository_;
    EpgEventRepository* readRepository_;
    VdrService& vdrService_;
    EpgArtworkEnrichmentService* artworkEnrichmentService_;
    SearchTimerPreviewEpgCache* searchTimerPreviewEpgCache_;
    mutable std::mutex statusMutex_;
    std::unordered_map<std::string, RefreshMetadata> refreshMetadataByBackend_;

    void updateStatusForBackend(
        const std::string& backendId,
        const EpgCacheRefreshResult& result,
        long long startedAt,
        long long finishedAt,
        long long durationMs,
        const std::string& lastError);

    static std::string normalizeBackendId(
        const std::string& backendId);
};
