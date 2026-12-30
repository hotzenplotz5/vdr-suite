// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace vdrsuite::iptv {
struct VodItem {
    std::string id, title, category, language, quality, plot, container;
    int year = 0;
    int rating = -1; // tenths of 0..10, -1 unknown
    std::uint64_t providerId = 0; // 0: none (M3U title identity)
    std::int64_t sourceIndex = -1; // M3U entry of this exact snapshot
};
struct VodEpisode : VodItem {
    std::string seriesId;
    int season = 0, episode = 0;
};
struct VodCatalog {
    std::vector<VodItem> movies, series;
    std::vector<VodEpisode> episodes;
    std::size_t skipped = 0; // unusable or unassignable rows
};

struct VodQuery {
    std::string search, category; // case-folded search; exact category
    std::size_t offset = 0, limit = 50; // limit is capped at 100
};
template<class T> struct VodPage {
    std::vector<T> items;
    std::size_t total = 0;
    std::optional<std::size_t> nextOffset;
};
struct VodState {
    std::int64_t revision = 0;
    std::string generation;
};
}
