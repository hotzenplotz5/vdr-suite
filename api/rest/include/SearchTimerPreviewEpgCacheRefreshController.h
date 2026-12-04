#pragma once

#include "DashboardController.h"
#include "DeferredCacheRefresh.h"

#include <string>

class SearchTimerPreviewEpgCacheRefreshServiceRegistry;

class SearchTimerPreviewEpgCacheRefreshController
{
public:
    explicit SearchTimerPreviewEpgCacheRefreshController(
        SearchTimerPreviewEpgCacheRefreshServiceRegistry& registry);

    ApiResponse refreshBackend(
        const std::string& backendId,
        int from,
        int timespan,
        int start,
        int limit,
        int channelEventLimit,
        const CacheRefreshScheduler& scheduler = {},
        DeferredCacheRefresh* deferred = nullptr);

private:
    SearchTimerPreviewEpgCacheRefreshServiceRegistry& registry_;
};
