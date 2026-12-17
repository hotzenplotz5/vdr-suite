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
struct M3uCatalog {
    Attributes defaults;
    std::vector<M3uEntry> entries;
    std::size_t incomplete = 0;
    bool header = false;
    bool hls = false;
    bool readError = false;
};
// Parse source metadata only; no network, persistence, native binding or URL resolution.
M3uCatalog parseM3u(std::istream& input);
}
