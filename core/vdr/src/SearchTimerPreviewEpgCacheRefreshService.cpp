#include "SearchTimerPreviewEpgCacheRefreshService.h"

#include "SearchTimerPreviewEpgCacheChangeInvalidator.h"
#include "VdrSnapshotBuilder.h"
#include "VdrService.h"

#include <string>
#include <utility>
#include <vector>

SearchTimerPreviewEpgCacheRefreshService::SearchTimerPreviewEpgCacheRefreshService(
    SearchTimerPreviewEpgCache& cache,
    VdrSnapshotBuilder& snapshotBuilder)
    : cache_(cache),
      loadEvents_([&snapshotBuilder](const VdrEventQuery& query) {
          return snapshotBuilder.buildEventsForRefresh(query);
      })
{
    SearchTimerPreviewEpgCacheChangeInvalidator::registerRuntimeCache(cache_);
}

SearchTimerPreviewEpgCacheRefreshService::SearchTimerPreviewEpgCacheRefreshService(
    SearchTimerPreviewEpgCache& cache,
    VdrService& epgService)
    : cache_(cache),
      loadEvents_([&epgService](const VdrEventQuery& query) {
          return epgService.getEventsForRefresh(query);
      })
{
    SearchTimerPreviewEpgCacheChangeInvalidator::registerRuntimeCache(cache_);
}

SearchTimerPreviewEpgCacheRefreshResult
SearchTimerPreviewEpgCacheRefreshService::refreshBackend(
    const SearchTimerPreviewEpgCacheRefreshRequest& request)
{
    beginRefresh(request);
    try {
        return completeRefresh(request, acquireRefreshEvents(request));
    } catch (...) {
        return failRefresh(request);
    }
}

void SearchTimerPreviewEpgCacheRefreshService::beginRefresh(
    const SearchTimerPreviewEpgCacheRefreshRequest& request)
{
    cache_.markWarming(normalizeBackendId(request.backendId));
}

std::vector<VdrEvent> SearchTimerPreviewEpgCacheRefreshService::acquireRefreshEvents(
    const SearchTimerPreviewEpgCacheRefreshRequest& request) const
{
    return loadEvents_(request.toEventQuery());
}

SearchTimerPreviewEpgCacheRefreshResult SearchTimerPreviewEpgCacheRefreshService::completeRefresh(
    const SearchTimerPreviewEpgCacheRefreshRequest& request, std::vector<VdrEvent> events)
{
    const std::string backendId = normalizeBackendId(request.backendId);
    const auto published = cache_.updateReadyOwned(backendId, std::move(events));
    return {backendId, "ready", true, published->size()};
}

SearchTimerPreviewEpgCacheRefreshResult SearchTimerPreviewEpgCacheRefreshService::failRefresh(
    const SearchTimerPreviewEpgCacheRefreshRequest& request)
{
    const std::string backendId = normalizeBackendId(request.backendId);
    cache_.markUnavailable(backendId);
    return {backendId, "unavailable", false, 0};
}

std::string SearchTimerPreviewEpgCacheRefreshService::normalizeBackendId(
    const std::string& backendId)
{
    if (backendId.empty()) {
        return "default";
    }

    return backendId;
}
