#include "M3uCatalog.h"
#include <string_view>
#include <utility>
#include <unordered_map>

namespace vdrsuite::iptv {
namespace {
std::string_view trim(std::string_view s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == s.npos) return {};
    return s.substr(first, s.find_last_not_of(" \t\r\n") - first + 1);
}
bool starts(std::string_view s, std::string_view prefix) {
    return s.substr(0, prefix.size()) == prefix;
}
std::size_t delimiter(std::string_view s) {
    char quote = 0;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        if (quote) { if (c == quote) quote = 0; }
        else if (c == '"' || c == '\'') quote = c;
        else if (c == ',') return i;
    }
    return s.npos;
}
Attributes attributes(std::string_view s) {
    Attributes out;
    while (!(s = trim(s)).empty()) {
        const auto end = s.find_first_of("= \t");
        if (end == s.npos) break;
        std::string key(s.substr(0, end));
        s = trim(s.substr(end));
        if (s.empty() || s.front() != '=') continue;
        s = trim(s.substr(1));
        if (s.empty()) break;
        std::string_view value;
        if (s.front() == '"' || s.front() == '\'') {
            const auto close = s.find(s.front(), 1);
            if (close == s.npos) break;
            value = s.substr(1, close - 1);
            s.remove_prefix(close + 1);
        } else {
            const auto space = s.find_first_of(" \t");
            value = s.substr(0, space);
            s.remove_prefix(value.size());
        }
        if (!key.empty()) out[std::move(key)] = std::string(value);
    }
    return out;
}
}
M3uCatalog parseM3u(std::istream& input, const M3uLimits& limits,
                    const M3uCancellationCheck& cancellation) {
    M3uCatalog result;
    M3uEntry pending;
    bool waiting = false, first = true;
    std::size_t bytes = 0;
    // Bound allocations while reading, not after an unbounded getline.
    const auto cancelled = [&]() {
        if (cancellation && cancellation()) result.cancelled = true;
        return result.cancelled;
    };
    const auto readLine = [&](std::string& line) {
        line.clear();
        if (cancelled()) return false;
        for (char ch; input.get(ch);) {
            if (bytes % 4096 == 0 && cancelled()) return false;
            if (bytes == limits.maxBytes ||
                (ch != '\n' && line.size() == limits.maxLineBytes)) {
                result.limitExceeded = true;
                return false;
            }
            ++bytes;
            if (ch == '\n') return true;
            line.push_back(ch);
        }
        return !line.empty();
    };
    for (std::string line; readLine(line);) {
        auto s = trim(line);
        if (first) {
            first = false;
            if (starts(s, "\xef\xbb\xbf")) s = trim(s.substr(3));
        }
        if (s.empty()) continue;
        if (s == "#EXTM3U" || starts(s, "#EXTM3U ") || starts(s, "#EXTM3U\t")) {
            result.header = true;
            result.defaults = attributes(s.substr(7));
        } else if (starts(s, "#EXT-X-")) {
            result.hls = true;
        } else if (starts(s, "#EXTINF:")) {
            if (waiting) ++result.incomplete;
            pending = {};
            waiting = true;
            const auto body = trim(s.substr(8));
            const auto comma = delimiter(body);
            pending.attributes = attributes(body.substr(0, comma));
            if (comma != body.npos) pending.name = std::string(trim(body.substr(comma + 1)));
            if (pending.name.empty()) pending.name = pending.attributes["tvg-name"];
            auto group = pending.attributes.find("group-title");
            if (group != pending.attributes.end()) pending.group = group->second;
        } else if (waiting && starts(s, "#EXTGRP:")) {
            if (pending.group.empty()) pending.group = std::string(trim(s.substr(8)));
        } else if (waiting && (starts(s, "#EXTVLCOPT:") || starts(s, "#KODIPROP:"))) {
            // Preserve per-entry properties as inert source metadata. They are
            // never interpreted as executable options or sent to a client here.
            const bool kodi = starts(s, "#KODIPROP:");
            const auto option = s.substr(kodi ? 10 : 11);
            const auto equals = option.find('=');
            if (equals != option.npos) {
                const auto key = trim(option.substr(0, equals));
                if (!key.empty()) pending.attributes[std::string(kodi ? "kodi:" : "vlc:") + std::string(key)] = std::string(option.substr(equals + 1));
            }
        } else if (waiting && s.front() != '#') {
            pending.url = std::string(s);
            if (pending.name.empty()) ++result.incomplete;
            else {
                if (result.entries.size() == limits.maxEntries) {
                    result.limitExceeded = true;
                    break;
                }
                result.entries.push_back(std::move(pending));
            }
            waiting = false;
        }
    }
    if (waiting) ++result.incomplete;
    result.readError = input.bad() || (input.fail() && !input.eof());
    if (result.readError || result.limitExceeded || result.cancelled) {
        result.entries.clear();
        result.defaults.clear();
    } else if (result.hls) {
        result.entries.clear(); // HLS segment lists are not channel catalogs.
    }
    return result;
}
namespace {
std::string_view tvgId(const M3uEntry& entry) {
    const auto it = entry.attributes.find("tvg-id");
    return it == entry.attributes.end() ? std::string_view{} : trim(it->second);
}
struct HintOccurrence {
    std::size_t index = 0;
    std::size_t count = 0;
};
using HintIndex = std::unordered_map<std::string_view, HintOccurrence>;
HintIndex hintIndex(const M3uCatalog& catalog) {
    HintIndex index;
    for (std::size_t i = 0; i < catalog.entries.size(); ++i) {
        const auto id = tvgId(catalog.entries[i]);
        if (id.empty()) continue;
        auto& occurrence = index[id];
        occurrence.index = i;
        ++occurrence.count;
    }
    return index;
}
}
std::vector<M3uMatch> matchM3uIdentityHints(std::string_view previousSource,
    const M3uCatalog& previous, std::string_view currentSource,
    const M3uCatalog& current) {
    const bool sameSource = !currentSource.empty() && previousSource == currentSource;
    const auto oldIndex = sameSource ? hintIndex(previous) : HintIndex{};
    const auto newIndex = hintIndex(current);
    std::vector<M3uMatch> matches;
    matches.reserve(current.entries.size());
    for (const auto& entry : current.entries) {
        const auto id = tvgId(entry);
        if (id.empty()) {
            matches.push_back({M3uMatchState::noHint, std::nullopt});
            continue;
        }
        const auto old = oldIndex.find(id);
        if (newIndex.at(id).count != 1 ||
            (old != oldIndex.end() && old->second.count != 1)) {
            matches.push_back({M3uMatchState::ambiguous, std::nullopt});
        } else if (old == oldIndex.end()) {
            matches.push_back({M3uMatchState::unmatched, std::nullopt});
        } else {
            matches.push_back({M3uMatchState::candidate, old->second.index});
        }
    }
    return matches;
}
}
