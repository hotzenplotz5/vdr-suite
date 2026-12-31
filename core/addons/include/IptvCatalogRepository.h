#pragma once

#include "IptvVodTypes.h"
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>
#include <utility>

class Database;

namespace vdrsuite::iptv {
// Exact XMLTV channel key, optionally with one regional feed. Keep this
// grammar aligned with extepg.py and the guide editor.
inline bool validXmltvGuideId(const std::string& key) {
    if (key.empty() || key.size() > 128 ||
        key.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-@") != key.npos)
        return false;
    const auto startsId = [](char c) { return c != '.' && c != '-' && c != '@'; };
    const auto at = key.find('@');
    return startsId(key.front()) && (at == key.npos ||
        (at + 1 < key.size() && startsId(key[at + 1]) && key.find('@', at + 1) == key.npos));
}
struct SourceMetadata {
    std::string backendId, sourceId, name, kind;
    std::int64_t revision = 0, activeRevision = 0;
    std::string activeGeneration;
};
struct CatalogRow {
    std::string entryId, name, group, kind, providerHint;
    std::int64_t position = 0;
    std::string classification = "ZZot:xx:";
    int verifiedTid = 0;
};

struct CatalogGroup {
    std::string name;
    std::int64_t count = 0;
};

// Core-owned metadata only. The caller owns authorization, private locator
// storage and entry identity reconciliation. No URLs, credentials or raw
// provider options belong in this repository. No network I/O under its lease.
struct IptvFacet { std::string tag, group, correction; std::int64_t count; };
struct PlaylistSchedule {
    std::string source,actor;
    std::int64_t revision=0,activation=0,version=0,due=0,hours=0;
};
// Optional public channel catalog, per backend. countries: "" is all.
struct IptvCatalogConfig {
    bool enabled=false;
    std::string countries;
    std::int64_t version=0;
    bool logos=false;  // separate, explicit consent to download logos
};
// A user's channel mapping. Keyed by what survives refreshes and source edits
// (not by entry ID or URL); hintKey is a digest, the raw tvg-id is not stored.
struct IptvCatalogMapping {
    std::string name,group,kind,hintKey;
    std::string channelId,feedId,channelName;
};
struct IptvSelection {
    PlaylistSchedule schedule;
    std::string choices="*|*|*";
    std::int64_t version=0;
    std::vector<IptvFacet> facets;
    std::string guide="0|0|";
    std::int64_t guideVersion=0;
};
class IptvCatalogRepository final {
public:
    explicit IptvCatalogRepository(Database& db) : db_(db) {}
    bool ensureSchema();
    bool saveSchedule(const SourceMetadata&,const PlaylistSchedule&);
    std::optional<PlaylistSchedule> nextSchedule(const std::string& backend,std::int64_t time);
    bool scheduleCurrent(const std::string& backend,const PlaylistSchedule&);
    void deferSchedule(const std::string& backend,const PlaylistSchedule&,std::int64_t next);
    IptvCatalogConfig catalogConfig(const std::string& backend);
    bool saveCatalogConfig(const std::string& backend,std::int64_t version,bool enabled,const std::string& countries,bool logos=false);
    std::vector<IptvCatalogMapping> catalogMappings(const SourceMetadata& source);
    // An empty channelId removes the mapping of that key.
    bool saveCatalogMapping(const SourceMetadata& source,const IptvCatalogMapping& mapping);
    bool saveGuide(const SourceMetadata&, std::int64_t version, const std::string& settings);
    std::optional<IptvSelection> selection(const SourceMetadata& source);
    bool saveSelection(const SourceMetadata& expected, std::int64_t version,
        const std::string& choices, const std::vector<std::pair<std::string,std::string>>& corrections);
    std::optional<SourceMetadata> create(const std::string& backend,
        const std::string& name, const std::string& kind);
    // Internal source owner allocates an opaque ID, durably prepares its
    // private definition, then publishes metadata. No file I/O under the lease.
    std::optional<std::string> allocateSourceId();
    std::optional<SourceMetadata> createPrepared(const std::string& backend,
        const std::string& sourceId, const std::string& name, const std::string& kind);
    std::optional<SourceMetadata> read(const std::string& backend, const std::string& source);
    std::optional<std::vector<SourceMetadata>> list(const std::string& backend);
    bool update(const SourceMetadata& expected, const std::string& name, const std::string& kind);
    std::optional<std::string> begin(const SourceMetadata& expected);
    bool append(const SourceMetadata& expected, const std::string& generation,
        const std::vector<CatalogRow>& rows);
    // Metadata publication only. The production owner must first durably
    // prepare matching private locator material; this is not playback admission.
    // Optional guard runs under the existing DB lease, immediately before
    // publication. It may read same-DB admission state, but must not do I/O
    // outside that database, wait on a worker or take unrelated locks.
    bool publish(const SourceMetadata& expected, const std::string& generation,
        std::int64_t expectedCount, const std::function<bool()>& mayPublish = {});
    // Playback resolution is stricter than browse: stale configuration and
    // old catalog generations must not admit new streams.
    std::optional<CatalogRow> resolveActive(const SourceMetadata& expected, const std::string& entryId);
    bool abandon(const SourceMetadata& expected, const std::string& generation);
    // Owner has retired this generation's session/read bindings. Remove only
    // inactive, non-pending metadata in bounded batches; never private files.
    std::optional<std::int64_t> pruneInactive(const SourceMetadata& source, const std::string& generation);
    std::optional<std::vector<CatalogRow>> page(const SourceMetadata& source,
        const std::optional<std::string>& group, std::int64_t after = -1,
        std::int64_t limit = 50, const std::string& search = {}, bool filtered = false,
        const std::vector<std::string>& entryIds = {}, std::int64_t* total = nullptr,
        bool nativeOnly = false);
    // Group names use exact binary ordering for the generation-scoped cursor.
    std::optional<std::vector<CatalogGroup>> groups(const SourceMetadata& source,
        const std::optional<std::string>& after = {}, std::int64_t limit = 50,
        const std::string& search = {}, bool filtered = false);
    // Independent VOD metadata generation; no private URLs or locators.
    std::optional<VodState> vodState(const SourceMetadata& source);
    // Optional source-owner preparation runs outside the DB lease. Only
    // publish the generation after its private data is durably prepared.
    bool publishVod(const SourceMetadata& source, const VodState& expected,
        const VodCatalog& catalog, bool carryEpisodes = false,
        const std::function<bool()>& mayPublish = {},
        const std::function<bool(const std::string&)>& prepareGeneration = {});
    std::optional<VodPage<VodItem>> vodPage(const SourceMetadata&,const VodState&,
        const std::string& type,const VodQuery&);
    std::optional<VodPage<VodEpisode>> vodEpisodes(const SourceMetadata&,const VodState&,
        const std::string& seriesId,int season,const VodQuery&);
    std::optional<std::vector<int>> vodSeasons(const SourceMetadata&,const VodState&,const std::string& seriesId);
    std::optional<VodItem> vodSeries(const SourceMetadata&,const VodState&,const std::string& seriesId);
    // Playback admission uses the exact current VOD generation and revision;
    // unlike browse, it must never accept a last-good row after source edits.
    std::optional<VodItem> vodPlayable(const SourceMetadata&,const VodState&,
        const std::string& type,const std::string& id);
    bool saveVodEpisodes(const SourceMetadata&,const VodState&,const std::string& seriesId,
        const std::vector<VodEpisode>& episodes,const std::function<bool()>& mayPublish = {});
private:
    Database& db_;
};
} // namespace vdrsuite::iptv
