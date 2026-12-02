#pragma once

#include "DashboardController.h"
#include <functional>
#include <optional>
#include <string>

// Existing explicit cache refresh only. Called by the serial request owner:
// nullopt means pending; cancellation never publishes acquired provider data.
using DeferredCacheRefresh = std::function<std::optional<ApiResponse>(bool cancelled)>;
using CacheRefreshScheduler = std::function<bool(const std::string&, std::function<void()>)>;
