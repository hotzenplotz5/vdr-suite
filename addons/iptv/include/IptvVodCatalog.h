// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../../../core/addons/include/IptvSearchFold.h"
#include "M3uSourceCatalog.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>

// IPTV.8a: in-memory VOD catalog projection. No network, persistence, playback
// or private locators. IDs are scoped by the opaque source ID.
namespace vdrsuite::iptv {
struct VodTitle {
    std::string title, language, quality;
    int year = 0;
};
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

namespace vod_detail {
inline std::string lower(std::string s) {
    for (auto& c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return s;
}
inline std::string squeeze(const std::string& value) {
    std::string out;
    bool space = false;
    for (unsigned char c : value) {
        if (c <= 32) { space = !out.empty(); continue; }
        if (space) out += ' ';
        space = false;
        out += static_cast<char>(c);
    }
    return out;
}
inline void trimSeparators(std::string& s) {
    while (!s.empty() && std::string(" -:|._").find(s.back()) != std::string::npos) s.pop_back();
    while (!s.empty() && std::string(" -:|._").find(s.front()) != std::string::npos) s.erase(0, 1);
}
inline bool digit(char c) { return c >= '0' && c <= '9'; }
inline int yearOf(const std::string& s) {
    if (s.size() < 4 || !std::all_of(s.begin(), s.begin() + 4, digit)) return 0;
    const int y = std::stoi(s.substr(0, 4));
    return y >= 1900 && y <= 2099 ? y : 0;
}
// FNV-1a: a compact non-secret key, not a security digest.
inline std::string key(const std::string& value) {
    std::uint64_t h = 14695981039346656037ULL;
    for (unsigned char c : value) { h ^= c; h *= 1099511628211ULL; }
    char out[17];
    std::snprintf(out, sizeof out, "%016llx", static_cast<unsigned long long>(h));
    return out;
}
}

// Only unambiguous decorations are removed: a bracketed or "XX - " language
// tag from a fixed set, a trailing bracketed year and trailing quality tokens.
inline VodTitle normalizeVodTitle(const std::string& raw) {
    using namespace vod_detail;
    static const std::set<std::string> languages = {
        "DE","EN","FR","IT","ES","TR","PL","NL","PT","RU","AR","GR","MULTI"};
    VodTitle result;
    auto s = squeeze(raw);
    for (const auto& tag : languages) {
        const std::string forms[] = {"|" + tag + "|", "[" + tag + "]", tag + " - ", tag + ": ", tag + " | "};
        const auto match = std::find_if(std::begin(forms), std::end(forms),
            [&](const std::string& f) { return s.rfind(f, 0) == 0; });
        if (match == std::end(forms)) continue;
        result.language = lower(tag);
        s.erase(0, match->size());
        break;
    }
    trimSeparators(s);
    for (;;) {
        const auto space = s.rfind(' ');
        if (space == std::string::npos) break;
        auto token = lower(s.substr(space + 1));
        if (token.size() > 2 && (token.front() == '[' || token.front() == '('))
            token = token.substr(1, token.size() - 2);
        if (token == "4k" || token == "uhd" || token == "fhd" || token == "hd" || token == "sd" ||
            token == "1080p" || token == "720p" || token == "2160p") {
            if (result.quality.empty()) result.quality = token;
        } else if (!result.year && s.size() - space == 7 &&
                   ((s[space + 1] == '(' && s.back() == ')') || (s[space + 1] == '[' && s.back() == ']')) &&
                   yearOf(token)) {
            result.year = yearOf(token);
        } else break;
        s.erase(space);
        trimSeparators(s);
    }
    result.title = s;
    return result;
}

// "Show S01E02 name", "Show S1 E2" or "Show 1x02". False without a marker.
inline bool splitVodEpisode(const std::string& name, std::string& series,
                            int& season, int& episode, std::string& title) {
    using namespace vod_detail;
    const auto s = squeeze(name);
    const auto number = [&](std::size_t& at, std::size_t max, int& out) {
        std::size_t n = 0;
        out = 0;
        while (at < s.size() && digit(s[at]) && n < max) { out = out * 10 + s[at++] - '0'; ++n; }
        return n > 0 && (at == s.size() || !digit(s[at]));
    };
    for (std::size_t i = 1; i < s.size(); ++i) {
        if (std::string(" -._|").find(s[i - 1]) == std::string::npos) continue;
        std::size_t at = i;
        if (s[at] == 's' || s[at] == 'S') {
            ++at;
            if (!number(at, 2, season)) continue;
            while (at < s.size() && std::string(" ._-").find(s[at]) != std::string::npos) ++at;
            if (at >= s.size() || (s[at] != 'e' && s[at] != 'E')) continue;
            ++at;
        } else {
            if (!number(at, 2, season) || at >= s.size() || (s[at] != 'x' && s[at] != 'X')) continue;
            ++at;
        }
        if (!number(at, 4, episode)) continue;
        series = s.substr(0, i);
        title = s.substr(at);
        trimSeparators(series);
        trimSeparators(title);
        return !series.empty();
    }
    return false;
}

// Uses only the existing explicit VOD classification. The URL never decides
// content type; a numeric /movie/ or /series/ file name serves as provider ID.
inline VodCatalog vodFromM3u(const std::string& sourceId, const M3uCatalog& input) {
    using namespace vod_detail;
    VodCatalog out;
    std::map<std::string, VodItem> shows;
    struct Row { VodEpisode item; bool episode; std::string identity, locator; };
    std::vector<Row> rows;
    std::map<std::string, std::size_t> uses;
    for (std::size_t i = 0; i < input.entries.size(); ++i) {
        const auto& entry = input.entries[i];
        if (classifyM3uEntry(entry) != M3uContentKind::vod) continue;
        const auto path = entry.url.substr(0, entry.url.find_first_of("?#"));
        const auto file = path.substr(path.rfind('/') + 1);
        const auto stem = file.substr(0, file.rfind('.'));
        Row row{{}, false, {}, path};
        auto& item = row.item;
        std::string series, episodeTitle;
        row.episode = splitVodEpisode(entry.name, series, item.season, item.episode, episodeTitle);
        const auto type = entry.attributes.find("tvg-type");
        if (!row.episode && type != entry.attributes.end() && lower(type->second) == "series") {
            ++out.skipped;
            continue;
        }
        const auto name = normalizeVodTitle(row.episode ? series : entry.name);
        if (name.title.empty()) { ++out.skipped; continue; }
        item.category = squeeze(entry.group);
        item.language = name.language;
        item.quality = name.quality;
        item.year = name.year;
        item.sourceIndex = static_cast<std::int64_t>(i);
        if (file.find('.') != std::string::npos) item.container = lower(file.substr(file.rfind('.') + 1));
        const auto work = lower(name.title) + '\n' + std::to_string(name.year) + '\n' + name.language;
        const bool providerNumber = !stem.empty() && stem.size() <= 18 &&
            std::all_of(stem.begin(), stem.end(), digit) &&
            path.find(row.episode ? "/series/" : "/movie/") != std::string::npos;
        if (providerNumber) item.providerId = std::stoull(stem);
        if (row.episode) {
            item.seriesId = "vod_" + sourceId + "_s_" + key(work);
            auto& show = shows[item.seriesId];
            if (show.id.empty()) {
                show = item;
                show.id = item.seriesId;
                show.title = name.title;
                show.quality.clear();
                show.container.clear();
                show.providerId = 0;
                show.sourceIndex = -1;
            }
            item.title = normalizeVodTitle(episodeTitle).title;
        } else item.title = name.title;
        row.identity = std::string(row.episode ? "e" : "m") + (providerNumber ? "_p" + stem :
            "_t" + key(work + '\n' + name.quality + '\n' +
                std::to_string(item.season) + 'x' + std::to_string(item.episode)));
        ++uses[row.identity];
        rows.push_back(std::move(row));
    }
    std::set<std::string> ids;
    for (auto& row : rows) {
        row.item.id = "vod_" + sourceId + '_' + row.identity;
        // Equal titles are never merged. The path (without query) separates
        // them; exact repeats of the same path are one entry.
        if (uses[row.identity] > 1) row.item.id += '_' + key(row.locator);
        if (!ids.insert(row.item.id).second) { ++out.skipped; continue; }
        if (row.episode) out.episodes.push_back(std::move(row.item));
        else out.movies.push_back(std::move(row.item));
    }
    for (auto& [id, show] : shows) out.series.push_back(std::move(show));
    return out;
}

struct VodQuery {
    std::string search, category; // case-folded search; exact category
    std::size_t offset = 0, limit = 50; // limit is capped at 100
};
template<class T> struct VodPage {
    std::vector<T> items;
    std::size_t total = 0;
    std::optional<std::size_t> nextOffset;
};
namespace vod_detail {
template<class T, class Keep, class Less>
VodPage<T> page(const std::vector<T>& rows, const VodQuery& q, Keep keep, Less less) {
    std::vector<const T*> selected;
    const auto search = foldSearch(q.search);
    for (const auto& row : rows)
        if (keep(row) && (q.category.empty() || row.category == q.category) &&
            (search.empty() || foldSearch(row.title).find(search) != std::string::npos))
            selected.push_back(&row);
    std::sort(selected.begin(), selected.end(), [&](const T* a, const T* b) { return less(*a, *b); });
    VodPage<T> result;
    result.total = selected.size();
    const auto limit = std::min<std::size_t>(q.limit, 100);
    std::size_t i = q.offset;
    for (; i < selected.size() && result.items.size() < limit; ++i) result.items.push_back(*selected[i]);
    if (limit && i < selected.size()) result.nextOffset = i;
    return result;
}
inline bool byTitle(const VodItem& a, const VodItem& b) {
    return std::make_tuple(foldSearch(a.title), a.year, a.id) < std::make_tuple(foldSearch(b.title), b.year, b.id);
}
}
// Offsets are valid only for the same catalog snapshot.
inline VodPage<VodItem> pageVodMovies(const VodCatalog& c, const VodQuery& q) {
    return vod_detail::page(c.movies, q, [](const VodItem&) { return true; }, vod_detail::byTitle);
}
inline VodPage<VodItem> pageVodSeries(const VodCatalog& c, const VodQuery& q) {
    return vod_detail::page(c.series, q, [](const VodItem&) { return true; }, vod_detail::byTitle);
}
inline std::vector<int> vodSeasons(const VodCatalog& c, const std::string& seriesId) {
    std::set<int> seasons;
    for (const auto& e : c.episodes) if (e.seriesId == seriesId) seasons.insert(e.season);
    return {seasons.begin(), seasons.end()};
}
inline VodPage<VodEpisode> pageVodEpisodes(const VodCatalog& c, const std::string& seriesId,
                                           int season, const VodQuery& q) {
    return vod_detail::page(c.episodes, q,
        [&](const VodEpisode& e) { return e.seriesId == seriesId && e.season == season; },
        [](const VodEpisode& a, const VodEpisode& b) {
            return std::tie(a.episode, a.id) < std::tie(b.episode, b.id);
        });
}
}
