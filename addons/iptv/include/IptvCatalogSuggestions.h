// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "IptvCatalogMatch.h"

#include <chrono>
#include <optional>

namespace vdrsuite::iptv {

// Seam between the source owner and the optional catalog, so that targets
// without the catalog neither link it nor the external transport.
class ICatalogSuggestions {
public:
    virtual ~ICatalogSuggestions() = default;
    // Network. Call on the existing background source worker only.
    virtual void refreshIfStale(const OrgCancellation& cancellation) = 0;
    // Memory only. One JSON object per input; nullopt before the first load.
    virtual std::optional<std::vector<std::string>> suggest(
        const std::vector<CatalogMatchInput>& inputs) const = 0;
};

class CatalogSuggestions final : public ICatalogSuggestions {
public:
    using Clock = std::function<std::chrono::steady_clock::time_point()>;
    CatalogSuggestions(OrgReader reader, std::set<std::string> countries, Clock clock = {});
    // At most one load per 24 h, after a failure at most one attempt per hour.
    void refreshIfStale(const OrgCancellation& cancellation) override;
    std::optional<std::vector<std::string>> suggest(
        const std::vector<CatalogMatchInput>& inputs) const override;

private:
    OrgReader reader_;
    OrgOptions options_;
    Clock clock_;
    OrgCatalog catalog_;
    mutable std::mutex mutex_;
    std::shared_ptr<const CatalogMatcher> matcher_;
    std::chrono::steady_clock::time_point next_{};
};

// Opt-in: null unless baseUrl is an HTTPS URL. countries is a comma list.
std::shared_ptr<ICatalogSuggestions> makeIptvCatalogSuggestions(
    const std::string& baseUrl, const std::string& countries);

}  // namespace vdrsuite::iptv
