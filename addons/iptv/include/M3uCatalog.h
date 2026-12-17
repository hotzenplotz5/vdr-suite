#pragma once

#include <istream>
#include <map>
#include <string>
#include <vector>

namespace vdrsuite::iptv {
using Attributes = std::map<std::string, std::string>;
struct M3uEntry {
    std::string name, url, group;
    Attributes attributes;
};
struct M3uLimits {
    std::size_t maxBytes = 64 * 1024 * 1024;
    std::size_t maxLineBytes = 64 * 1024;
    std::size_t maxEntries = 250000;
};
struct M3uCatalog {
    Attributes defaults;
    std::vector<M3uEntry> entries;
    std::size_t incomplete = 0;
    bool header = false;
    bool hls = false;
    bool readError = false;
    bool limitExceeded = false;
};
// Parse source metadata only; no network, persistence, native binding or URL resolution.
// Read errors and exceeded limits never return a partial catalog.
M3uCatalog parseM3u(std::istream& input, const M3uLimits& limits = {});
}
