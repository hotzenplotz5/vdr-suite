#pragma once

#include "DashboardController.h"
#include <functional>
#include <future>
#include <memory>
#include <utility>
#include <optional>
#include <string>

// Existing explicit cache refresh only. Called by the serial request owner:
// nullopt means pending; cancellation never publishes acquired provider data.
using DeferredCacheRefresh = std::function<std::optional<ApiResponse>(bool cancelled)>;
using CacheRefreshScheduler = std::function<bool(const std::string&, std::function<void()>)>;

// Read-only provider result. Acquisition runs on the same backend worker;
// completion (which may project Core state) is invoked on the request owner.
using DeferredProviderRead = std::function<std::optional<ApiResponse>(bool cancelled)>;

template <typename Result, typename Acquire, typename Complete>
bool tryDeferProviderRead(const CacheRefreshScheduler& scheduler,
    const std::string& backendId, Acquire acquire, Complete complete,
    DeferredProviderRead& deferred)
{
    if (!scheduler) return false;
    auto task = std::make_shared<std::packaged_task<Result()>>(std::move(acquire));
    auto future = std::make_shared<std::future<Result>>(task->get_future());
    DeferredProviderRead next = [future, complete = std::move(complete)](bool cancelled) mutable
        -> std::optional<ApiResponse> {
        if (!cancelled && future->wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return std::nullopt;
        if (!cancelled) {
            try { return complete(future->get()); }
            catch (...) {}
        }
        return ApiResponse{503, "application/json",
            "{\"error\":\"native provider unavailable\"}", {}};
    };
    if (!scheduler(backendId, [task] { (*task)(); })) return false;
    deferred = std::move(next);
    return true;
}
