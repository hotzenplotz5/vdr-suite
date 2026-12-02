#pragma once

#include "VdrEvent.h"

#include <cstddef>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

/*
 * Header-only by design: legacy single-target Makefile tests compile
 * SnapshotCacheService.cpp without the full VDR source list.
 *
 * Runtime refresh and Public-v1 preview can run on different threads.
 * Readers of live cache data must retain a shared immutable snapshot,
 * never a pointer into a vector being replaced by a refresh.
 */
enum class SearchTimerPreviewEpgCacheStatus
{
    Unknown,
    Warming,
    Ready,
    Stale,
    Unavailable
};

struct SearchTimerPreviewEpgCacheEntry
{
    SearchTimerPreviewEpgCacheEntry()
        : status(SearchTimerPreviewEpgCacheStatus::Unknown)
    {
    }

    SearchTimerPreviewEpgCacheStatus status;
    std::shared_ptr<const std::vector<VdrEvent>> events;
};

struct SearchTimerPreviewEpgCacheRead
{
    SearchTimerPreviewEpgCacheStatus status =
        SearchTimerPreviewEpgCacheStatus::Unknown;
    std::shared_ptr<const std::vector<VdrEvent>> events;
};

class SearchTimerPreviewEpgCache
{
public:
    SearchTimerPreviewEpgCache() = default;

    // Status and ready event generation must be observed under one mutex.
    // The read owns its immutable payload across later invalidations.
    SearchTimerPreviewEpgCacheRead readForBackend(
        const std::string& backendId) const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        SearchTimerPreviewEpgCacheRead read;
        const auto* entry = findEntryForBackend(backendId);
        if (!entry) return read;
        read.status = entry->status;
        if (read.status == SearchTimerPreviewEpgCacheStatus::Ready)
            read.events = entry->events;
        return read;
    }

    SearchTimerPreviewEpgCacheStatus statusForBackend(
        const std::string& backendId) const
    {
        return readForBackend(backendId).status;
    }

    bool isReadyForBackend(const std::string& backendId) const
    {
        return statusForBackend(backendId) ==
            SearchTimerPreviewEpgCacheStatus::Ready;
    }

    // Thread-safe, lifetime-stable runtime read. A later refresh or
    // invalidation cannot change the contents of an already admitted preview.
    std::shared_ptr<const std::vector<VdrEvent>> sharedEventsForBackend(
        const std::string& backendId) const
    {
        return readForBackend(backendId).events;
    }

    // Compatibility for existing single-threaded callers and tests.
    // Concurrent runtime consumers must use sharedEventsForBackend().
    const std::vector<VdrEvent>* eventsForBackend(
        const std::string& backendId) const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto* entry = findEntryForBackend(backendId);
        return entry && entry->status == SearchTimerPreviewEpgCacheStatus::Ready
            && entry->events ? entry->events.get() : nullptr;
    }

    std::size_t readyEventCountForBackend(
        const std::string& backendId) const
    {
        const auto snapshot = sharedEventsForBackend(backendId);
        return snapshot ? snapshot->size() : 0;
    }

    void markWarming(const std::string& backendId)
    {
        retirePayload(backendId, SearchTimerPreviewEpgCacheStatus::Warming);
    }

    void updateReady(
        const std::string& backendId,
        const std::vector<VdrEvent>& events)
    {
        publishReady(backendId,
            std::make_shared<const std::vector<VdrEvent>>(events));
    }

    // The fetch owner may transfer its complete vector rather than copy
    // every event and description. Keep the published generation alive for
    // any following work, even if another thread invalidates/replaces it.
    std::shared_ptr<const std::vector<VdrEvent>> updateReadyOwned(
        const std::string& backendId,
        std::vector<VdrEvent>&& events)
    {
        return publishReady(backendId,
            std::make_shared<const std::vector<VdrEvent>>(std::move(events)));
    }

    void markStale(const std::string& backendId)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        entryForBackend(backendId).status =
            SearchTimerPreviewEpgCacheStatus::Stale;
    }

    void markUnavailable(const std::string& backendId)
    {
        retirePayload(backendId, SearchTimerPreviewEpgCacheStatus::Unavailable);
    }

    void clearBackend(const std::string& backendId)
    {
        decltype(entriesByBackend_)::node_type retired;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            retired = entriesByBackend_.extract(normalizeBackendId(backendId));
        }
        // Release the last generation and map node without the cache lock.
    }

    void clear()
    {
        decltype(entriesByBackend_) retired;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            retired.swap(entriesByBackend_);
        }
        // Destruct all retired generations outside the critical section.
    }

    std::vector<std::string> backendIds() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<std::string> ids;
        for (const auto& entry : entriesByBackend_)
            ids.push_back(entry.first);
        return ids;
    }

private:
    void retirePayload(const std::string& backendId, SearchTimerPreviewEpgCacheStatus status)
    {
        std::shared_ptr<const std::vector<VdrEvent>> retired;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            auto& entry = entryForBackend(backendId);
            entry.status = status;
            retired.swap(entry.events);
        }
        // The atomic status/payload transition is complete; destruction is
        // potentially proportional to the EPG size and must not hold mutex_.
    }

    std::shared_ptr<const std::vector<VdrEvent>> publishReady(
        const std::string& backendId,
        std::shared_ptr<const std::vector<VdrEvent>> immutable)
    {
        auto published = immutable;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            auto& entry = entryForBackend(backendId);
            entry.status = SearchTimerPreviewEpgCacheStatus::Ready;
            entry.events.swap(immutable);
        }
        // Destruction of the previous large generation happens outside
        // the cache mutex, unless an admitted reader still owns it.
        return published;
    }

    static std::string normalizeBackendId(const std::string& backendId)
    {
        return backendId.empty() ? "default" : backendId;
    }

    SearchTimerPreviewEpgCacheEntry& entryForBackend(
        const std::string& backendId)
    {
        return entriesByBackend_[normalizeBackendId(backendId)];
    }

    const SearchTimerPreviewEpgCacheEntry* findEntryForBackend(
        const std::string& backendId) const
    {
        const auto it = entriesByBackend_.find(normalizeBackendId(backendId));
        return it == entriesByBackend_.end() ? nullptr : &it->second;
    }

    mutable std::mutex mutex_;
    std::map<std::string, SearchTimerPreviewEpgCacheEntry> entriesByBackend_;
};
