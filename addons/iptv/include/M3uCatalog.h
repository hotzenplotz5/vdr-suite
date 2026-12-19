#pragma once

#include <functional>
#include <istream>
#include <map>
#include <string>
#include <string_view>
#include <optional>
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
    bool cancelled = false;
};
// Parse source metadata only; no network, persistence, native binding or URL resolution.
// Read errors, cancellation and exceeded limits never return a partial catalog.
// Cancellation is cooperative; the transport must also cancel blocking reads.
using M3uCancellationCheck = std::function<bool()>;
M3uCatalog parseM3u(std::istream& input, const M3uLimits& limits = {},
                    const M3uCancellationCheck& cancellation = {});

// A tvg-id is a provider/EPG hint, not a durable public identity. Only
// unambiguous hints within the same source can propose an existing binding.
// Callers retain authority for stable IDs and must not auto-bind ambiguity.
enum class M3uMatchState { noHint, unmatched, ambiguous, candidate };
struct M3uMatch {
    M3uMatchState state = M3uMatchState::noHint;
    std::optional<std::size_t> previousIndex;
};
std::vector<M3uMatch> matchM3uIdentityHints(std::string_view previousSource,
    const M3uCatalog& previous, std::string_view currentSource,
    const M3uCatalog& current);
}
