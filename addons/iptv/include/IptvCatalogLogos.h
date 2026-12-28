// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "IptvCatalogSuggestions.h"

#include <atomic>
#include <deque>
#include <map>
#include <optional>

class IExternalArtworkHttpTransport;

// Fills missing IPTV logos in protected IPTV state, served only by the
// authorized IPTV API. Nothing is bundled; local logos keep precedence.
namespace vdrsuite::iptv {

class CatalogLogos final : public ICatalogLogos {
public:
    // Returns a bounded PNG for a raster input file, empty on failure.
    using Convert = std::function<std::string(const std::string& file, const std::string& codec)>;
    using Clock = std::function<std::chrono::steady_clock::time_point()>;
    CatalogLogos(std::string cacheRoot, std::shared_ptr<IExternalArtworkHttpTransport> transport,
                 Convert convert = {}, Clock clock = {});
    std::string served(const std::string& sourceUrl) override;
    void allow(bool allowed) override;  // starts without permission
    std::optional<std::string> read(const std::string& name) override;
    bool pending() const override;
    bool fetch(const OrgCancellation& cancellation) override;

    static constexpr std::size_t batch = 10, maximumQueued = 200, maximumFiles = 2000;

private:
    bool store(const std::string& url, const std::string& name, std::uint64_t permission);
    bool current(std::uint64_t permission) const;
    std::string directory_;
    std::shared_ptr<IExternalArtworkHttpTransport> transport_;
    Convert convert_;
    Clock clock_;
    mutable std::mutex mutex_;
    std::optional<bool> allowed_;  // unknown until the stored consent is applied
    std::uint64_t permission_ = 0;
    bool cleanupPending_ = true;
    std::deque<std::pair<std::string, std::string>> queue_;  // url, file name
    std::set<std::string> queued_;
    std::map<std::string, std::chrono::steady_clock::time_point> failures_;
};

std::shared_ptr<ICatalogLogos> makeIptvCatalogLogos(const std::string& cacheRoot);

}  // namespace vdrsuite::iptv
