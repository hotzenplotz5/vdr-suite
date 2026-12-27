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
    virtual void configure(bool enabled, const std::string& countries) = 0;
    // Network. Call on an existing background thread only.
    virtual void refreshIfStale(const OrgCancellation& cancellation) = 0;
    // "disabled", "loading", "unavailable" or "ready".
    virtual std::string state() const = 0;
    // Memory only. One JSON object per input; nullopt while not ready.
    virtual std::optional<std::vector<std::string>> suggest(
        const std::vector<CatalogMatchInput>& inputs) const = 0;
    // Names of "Channel.cc" or "Channel.cc@Feed"; nullopt when not loaded.
    virtual std::optional<CatalogName> lookup(const std::string& id) const = 0;
    // JSON array of at most 20 channels for a manual correction.
    virtual std::string search(const std::string& query) const = 0;
};

class CatalogSuggestions final : public ICatalogSuggestions {
public:
    using Clock = std::function<std::chrono::steady_clock::time_point()>;
    // Starts disabled.
    explicit CatalogSuggestions(OrgReader reader, Clock clock = {});
    void configure(bool enabled, const std::string& countries) override;
    // At most one load per 24 h, after a failure at most one attempt per hour.
    void refreshIfStale(const OrgCancellation& cancellation) override;
    std::string state() const override;
    std::optional<std::vector<std::string>> suggest(
        const std::vector<CatalogMatchInput>& inputs) const override;
    std::optional<CatalogName> lookup(const std::string& id) const override;
    std::string search(const std::string& query) const override;

private:
    std::shared_ptr<const CatalogMatcher> matcher() const;
    OrgReader reader_;
    Clock clock_;
    mutable std::mutex mutex_;
    bool enabled_ = false, failed_ = false;
    std::string countries_;
    std::uint64_t config_ = 0;
    std::shared_ptr<const CatalogMatcher> matcher_;
    std::chrono::steady_clock::time_point next_{};
};

// The public iptv-org API; nothing is requested until configured as enabled.
std::shared_ptr<ICatalogSuggestions> makeIptvCatalogSuggestions();

}  // namespace vdrsuite::iptv
