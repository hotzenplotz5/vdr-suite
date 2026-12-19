// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "M3uCatalog.h"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include <functional>

namespace vdrsuite::iptv {
struct XtreamCategory {
    std::uint64_t id;
    std::string name;
};
struct XtreamAccount {
    enum class State { Unknown, Active, Disabled, Banned, Expired, Denied };
    State state = State::Unknown;
    std::optional<std::uint64_t> expiresAt, activeConnections, maxConnections;
    bool ts = false, hls = false;
    std::optional<std::vector<XtreamCategory>> liveCategories;
};
// Blocking, backend-only. Pass a private export from an explicitly selected
// Xtream source. Never guess provider type from an arbitrary M3U URL.
std::optional<M3uCatalog> fetchXtreamLive(const std::string& url,const XtreamAccount& account,
    const M3uLimits& limits,const M3uCancellationCheck& stop);
bool validXtreamExport(const std::string& url);
std::optional<XtreamAccount> inspectXtream(const std::string& privateExport,
    const std::function<bool()>& cancelled = {});
}
