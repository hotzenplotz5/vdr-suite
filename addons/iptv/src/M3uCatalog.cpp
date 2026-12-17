#include "M3uCatalog.h"
#include <string_view>
#include <utility>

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
M3uCatalog parseM3u(std::istream& input, const M3uLimits& limits) {
    M3uCatalog result;
    M3uEntry pending;
    bool waiting = false, first = true;
    std::size_t bytes = 0;
    // Bound allocations while reading, not after an unbounded getline.
    const auto readLine = [&](std::string& line) {
        line.clear();
        for (char ch; input.get(ch);) {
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
    if (result.readError || result.limitExceeded) {
        result.entries.clear();
        result.defaults.clear();
    } else if (result.hls) {
        result.entries.clear(); // HLS segment lists are not channel catalogs.
    }
    return result;
}
}
