// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>

namespace vdrsuite::iptv {

// The browser's live-channel reference pins the source catalog generation.
// Neither the provider URL nor credentials are accepted in this identity.
struct PlaybackIdentity {
    std::string sourceId;
    std::string generation;
    std::string entryId;
};

inline std::optional<PlaybackIdentity> parsePlaybackIdentity(std::string_view value) {
    constexpr std::string_view prefix = "iptv:";
    constexpr std::size_t hexSize = 32;
    constexpr std::size_t generationStart = prefix.size() + hexSize + 1;
    constexpr std::size_t entryStart = generationStart + hexSize + 1;
    constexpr std::string_view entryPrefix = "iptv_";
    if (value.size() != entryStart + entryPrefix.size() + hexSize ||
        value.substr(0, prefix.size()) != prefix ||
        value[generationStart - 1] != ':' || value[entryStart - 1] != ':' ||
        value.substr(entryStart, entryPrefix.size()) != entryPrefix) return {};
    const auto hex = [](std::string_view part) {
        return std::all_of(part.begin(), part.end(), [](char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        });
    };
    const auto source = value.substr(prefix.size(), hexSize);
    const auto generation = value.substr(generationStart, hexSize);
    const auto entry = value.substr(entryStart);
    if (!hex(source) || !hex(generation) || !hex(entry.substr(entryPrefix.size()))) return {};
    return PlaybackIdentity{std::string(source), std::string(generation), std::string(entry)};
}

// This lookup result never crosses the public HTTP boundary.
struct PlaybackLocator {
    int status = 503;
    std::string reason = "iptv_stream_unavailable";
    std::string privateUrl;
};

} // namespace vdrsuite::iptv
