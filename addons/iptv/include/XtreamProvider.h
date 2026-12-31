// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "IptvVodCatalog.h"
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
// VOD catalog only; no stream URL is built and direct_source is ignored.
// Movies and series come from the lists, episodes per series on demand.
std::optional<VodCatalog> fetchXtreamVod(const std::string& privateExport,
    const std::string& sourceId,const XtreamAccount& account,const M3uLimits& limits={},
    const M3uCancellationCheck& stop={});
std::optional<std::vector<VodEpisode>> fetchXtreamEpisodes(const std::string& privateExport,
    const std::string& sourceId,const XtreamAccount& account,std::uint64_t seriesId,
    const M3uCancellationCheck& stop={});
// Backend-only locator construction. The item must come from the current
// provider catalog, not request data. This does not open a stream.
std::optional<std::string> xtreamVodLocator(const std::string& privateExport,
    const std::string& type,const VodItem& item);
bool validXtreamExport(const std::string& url);
std::optional<XtreamAccount> inspectXtream(const std::string& privateExport,
    const std::function<bool()>& cancelled = {});
}
