// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "IptvOrgCatalog.h"

#include <unordered_map>

// Read-only channel suggestions against one catalog snapshot. Nothing is bound,
// stored or changed; a candidate is an upstream channel ID, never a Suite ID.
namespace vdrsuite::iptv {

struct CatalogMatchInput {
    std::string name;         // playlist title
    std::string hint;         // private tvg-id, may be empty
    std::string country;      // ISO code, empty or "ZZ" when unknown
    std::string explicitKey;  // XMLTV key the user mapped manually, if any
};

enum class CatalogMatchState {
    manual,     // the user's mapping wins; nothing else is proposed
    strong,     // exact XMLTV ID, corroborated by name and country
    suggested,  // one candidate with weaker or partly conflicting evidence
    weak,       // one candidate by name only, country unknown
    ambiguous,  // unresolved; never a choice
    none
};

struct CatalogCandidate {
    const OrgChannel* channel = nullptr;
    const OrgFeed* feed = nullptr;
    bool byXmltvId = false, byName = false;
};

struct CatalogMatch {
    CatalogMatchState state = CatalogMatchState::none;
    std::vector<CatalogCandidate> candidates;  // at most 5
    std::size_t total = 0;
};

// Comparison key: ASCII case, German umlauts, common accents, separators,
// country prefixes and stream status tags. "+1" and regional words remain.
std::string catalogNameKey(std::string_view name, bool ignoreQuality);

class CatalogMatcher final {
public:
    explicit CatalogMatcher(std::shared_ptr<const OrgSnapshot> snapshot);
    CatalogMatch match(const CatalogMatchInput& input) const;
    // Only valid on a matcher built from a snapshot.
    const OrgSnapshot& snapshot() const { return *snapshot_; }

private:
    struct Ref {
        const OrgChannel* channel;
        const OrgFeed* feed;
    };
    std::vector<CatalogCandidate> byName(const std::string& name, const std::string& country) const;
    std::shared_ptr<const OrgSnapshot> snapshot_;
    std::unordered_multimap<std::string, Ref> names_;
    std::unordered_multimap<std::string, const OrgChannel*> lowerIds_;
};

}  // namespace vdrsuite::iptv
