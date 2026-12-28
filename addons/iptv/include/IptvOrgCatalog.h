// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// Optional, read-only adapter for the public iptv-org JSON API. It never
// touches user playlists, VDR, SQLite or activation, and nothing is fetched
// unless a backend owner calls it. No upstream data is bundled.
// The existing external HTTPS transport (core/http).
class IExternalArtworkHttpTransport;

namespace vdrsuite::iptv {

struct OrgFeed {
    std::string id, name;
    std::vector<std::string> altNames, languages, broadcastArea;
    bool main = false;
};
// An empty feed field below means "channel level".
struct OrgLogo {
    std::string feed, url, format;
    bool inUse = false;
};
struct OrgStream {
    std::string feed, title, url, referrer, userAgent, quality;
};
// An EPG provider mapping (grabber site), not programme data.
struct OrgGuide {
    std::string feed, site, siteId, lang;
};
struct OrgChannel {
    // id is the upstream channel identity and XMLTV ID, not a Suite or VDR ID.
    std::string id, name, country, replacedBy;
    std::vector<std::string> altNames, categories;
    bool closed = false, nsfw = false;
    std::vector<OrgFeed> feeds;
    // Upstream feed IDs listed more than once. Neither record is retained, nor
    // any logo, stream or guide that refers to such an ID.
    std::set<std::string> ambiguousFeeds;
    std::vector<OrgLogo> logos;
    std::vector<OrgStream> streams;
    std::vector<OrgGuide> guides;
};

enum class OrgDocument { channels, feeds, logos, streams, guides };
constexpr std::size_t orgDocumentCount = 5;
constexpr std::array<const char*, orgDocumentCount> orgDocumentNames{
    "channels.json", "feeds.json", "logos.json", "streams.json", "guides.json"};

struct OrgOptions {
    // ISO 3166-1 codes of the channels to retain; empty retains all countries.
    std::set<std::string> countries;
    bool includeNsfw = false;
    // Documents that are not wanted are neither fetched nor parsed. guides is
    // opt-in: it is by far the largest and its published size is unverified.
    bool logos = true, streams = true, guides = false;
    // Also the response limit of the existing external HTTPS transport.
    std::size_t maxDocumentBytes = 32 * 1024 * 1024;
    std::size_t maxRecords = 500000;  // per document, before filtering
    bool wants(OrgDocument document) const;
};

struct OrgXmltvMatch {
    const OrgChannel* channel = nullptr;
    const OrgFeed* feed = nullptr;  // null without or with an unknown @feed
    bool unknownFeed = false, ambiguousFeed = false;
};

class OrgSnapshot final {
public:
    const std::vector<OrgChannel>& channels() const noexcept { return channels_; }
    const OrgChannel* channel(std::string_view id) const;
    // "Channel.cc" or "Channel.cc@Feed".
    OrgXmltvMatch xmltv(std::string_view id) const;
    // Explicit, same-country replacement chain only; no guessing a feed.
    // Empty when a chain is absent, cyclic, incomplete or ambiguous.
    OrgXmltvMatch replacement(std::string_view id) const;
    // Exact name or alternative name (ASCII case and blank folding only).
    // Returns EVERY candidate; more than one means unresolved, never a choice.
    std::vector<const OrgChannel*> named(std::string_view name,
                                        std::string_view country = {}) const;
    // Logo in use for the feed, otherwise the channel-level one.
    static const OrgLogo* logo(const OrgChannel& channel, std::string_view feed = {});
    // Records dropped for missing required fields, duplicates, ambiguous feed
    // references or unsafe URLs. An empty channels() is a valid filter result.
    std::size_t rejected() const noexcept { return rejected_; }
private:
    friend struct OrgParser;
    std::vector<OrgChannel> channels_;  // sorted by id
    std::multimap<std::string, std::size_t> names_;
    std::size_t rejected_ = 0;
};

enum class OrgRefreshResult {
    published, stale, cancelled, readError, limitExceeded, invalidDocument, emptyCatalog, notModified
};
using OrgCancellation = std::function<bool()>;
// Fills one document. Returns published on success, otherwise the failure.
using OrgReader = std::function<OrgRefreshResult(OrgDocument, std::string& body)>;

struct OrgValidators {
    std::string etag, lastModified;
    bool empty() const { return etag.empty() && lastModified.empty(); }
};
using OrgConditionalReader = std::function<OrgRefreshResult(
    OrgDocument, const OrgValidators&, std::string&, OrgValidators&)>;

class OrgCatalog final {
public:
    // Reads the wanted documents one at a time and publishes only a complete
    // replacement. Any failure keeps the previous snapshot. A newer refresh or
    // cancel() makes an older one stale. Run on a background owner only.
    OrgRefreshResult refresh(const OrgReader& reader, const OrgOptions& options = {},
                             const OrgCancellation& cancellation = {});
    void cancel();
    std::shared_ptr<const OrgSnapshot> snapshot() const;  // null before success
private:
    mutable std::mutex mutex_;
    std::uint64_t sequence_ = 0;
    std::shared_ptr<const OrgSnapshot> snapshot_;
};

// logos.json on its own, so that it can never affect the channel catalog.
// Fills "Channel" or "Channel@Feed" -> URL for channels of the snapshot.
OrgRefreshResult orgLogoIndex(const std::string& body, const OrgSnapshot& snapshot,
                              const OrgCancellation& cancellation,
                              std::map<std::string, std::string>& index);

// Reads <baseUrl>/<document> through the existing external HTTPS transport,
// which owns the SSRF contract: allowed hosts only, HTTPS, no redirects, no
// private addresses, at most 32 MiB and 30 s per document. It cannot abort a
// running transfer; cancellation takes effect between documents. There is no
// default URL. The transport must outlive the reader.
OrgConditionalReader iptvOrgConditionalHttpReader(IExternalArtworkHttpTransport& transport, std::string baseUrl);
OrgReader iptvOrgHttpReader(IExternalArtworkHttpTransport& transport, std::string baseUrl);

}  // namespace vdrsuite::iptv
