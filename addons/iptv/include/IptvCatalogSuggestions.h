// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "IptvCatalogMatch.h"

#include <chrono>
#include <optional>

namespace vdrsuite::iptv {

constexpr const char* iptvOrgApiUrl = "https://iptv-org.github.io/api";

// rows: one JSON object per requested row, "" for none. results: search hits.
struct CatalogView {
    std::string state = "disabled";
    std::vector<std::string> rows;
    std::string results = "[]";
    std::vector<std::string> logos;  // served path per row, "" for none
    bool pending = false;            // logos are queued for download
};
// Optional logo cache behind the catalog.
class ICatalogLogos {
public:
    virtual ~ICatalogLogos() = default;
    // Memory and one stat. Returns the opaque cached PNG name, or "" and queues it.
    virtual std::string served(const std::string& sourceUrl) = 0;
    virtual std::optional<std::string> read(const std::string& name) = 0;
    virtual bool pending() const = 0;
    // Without permission nothing is queued or downloaded: the queue is dropped,
    // a running batch stops and cached catalog logos are removed.
    virtual void allow(bool allowed) = 0;
    // Network, background thread only. True while more work is queued.
    virtual bool fetch(const OrgCancellation& cancellation) = 0;
};
// Read-only metadata discovery, independent of correction or playback.
// The offset counts matching channels in upstream ID order.
struct CatalogBrowseQuery {
    std::string text, country, language, category;
    std::size_t offset = 0;
};
struct CatalogBrowseView {
    std::string state = "disabled", results = "[]";
    std::string facets = R"({"countries":[],"languages":[],"categories":[]})";
    std::optional<std::size_t> nextOffset;
};

struct CatalogName {
    std::string channel, feed;
};

// Seam between the source owner and the optional catalog, so that targets
// without the catalog neither link it nor the external transport.
class ICatalogSuggestions {
public:
    virtual ~ICatalogSuggestions() = default;
    // Idempotent. A change drops the loaded data and cancels a running load.
    // logos: the user's separate consent; logo data never affects the catalog.
    virtual void configure(bool enabled, const std::string& countries, bool logos) = 0;
    // True when consented logo data is missing and may be requested again.
    virtual bool logosDue() const { return false; }
    // Network. Call on an existing background thread only.
    virtual void refreshIfStale(const OrgCancellation& cancellation) = 0;
    // Due work is requested by an already authorized existing read owner.
    virtual bool refreshDue() const { return false; }
    // Changes only when a new catalog projection is published.
    virtual std::uint64_t contentRevision() const { return 0; }
    // "disabled", "loading", "unavailable" or "ready".
    virtual std::string state() const = 0;
    // Memory only. One JSON object per input; nullopt while not ready.
    virtual std::optional<std::vector<std::string>> suggest(
        const std::vector<CatalogMatchInput>& inputs) const = 0;
    // Names of "Channel.cc" or "Channel.cc@Feed"; nullopt when not loaded.
    virtual std::optional<CatalogName> lookup(const std::string& id) const = 0;
    // Catalog logo URL, only for a manual or strong identity.
    virtual std::optional<std::string> logo(const CatalogMatchInput& input) const = 0;
    // JSON array of at most 20 channels for a manual correction.
    virtual std::string search(const std::string& query) const = 0;
    virtual CatalogBrowseView browse(const CatalogBrowseQuery&) const {
        CatalogBrowseView view; view.state = state(); return view;
    }
};

class CatalogSuggestions final : public ICatalogSuggestions {
public:
    using Clock = std::function<std::chrono::steady_clock::time_point()>;
    // Starts disabled.
    explicit CatalogSuggestions(OrgReader reader, Clock clock = {}, std::string cacheRoot = {}, OrgConditionalReader conditional = {});
    void configure(bool enabled, const std::string& countries, bool logos = false) override;
    bool logosDue() const override;
    bool refreshDue() const override;
    std::uint64_t contentRevision() const override;
    // At most one load per 24 h, after a failure at most one attempt per hour.
    void refreshIfStale(const OrgCancellation& cancellation) override;
    std::string state() const override;
    std::optional<std::vector<std::string>> suggest(
        const std::vector<CatalogMatchInput>& inputs) const override;
    std::optional<CatalogName> lookup(const std::string& id) const override;
    std::optional<std::string> logo(const CatalogMatchInput& input) const override;
    std::string search(const std::string& query) const override;
    CatalogBrowseView browse(const CatalogBrowseQuery& query) const override;

private:
    std::shared_ptr<const CatalogMatcher> matcher() const;
    void loadLogos(const OrgCancellation& cancellation);
    bool logosDueLocked() const;
    OrgReader reader_;
    OrgConditionalReader conditional_;
    Clock clock_;
    std::string cacheRoot_;
    mutable std::mutex mutex_;
    bool enabled_ = false, failed_ = false, cacheAttempted_ = false;
    std::string countries_;
    std::uint64_t config_ = 0, contentRevision_ = 0;
    std::shared_ptr<const CatalogMatcher> matcher_;
    std::chrono::steady_clock::time_point next_{}, logoNext_{};
    bool logos_ = false;
    std::uint64_t logoConfig_ = 0;
    std::map<std::string, std::string> logoIndex_;
};

// The public iptv-org API; nothing is requested until configured as enabled.
std::shared_ptr<ICatalogSuggestions> makeIptvCatalogSuggestions(const std::string& cacheRoot = {});

}  // namespace vdrsuite::iptv
