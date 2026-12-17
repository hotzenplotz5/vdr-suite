#pragma once

#include "M3uCatalog.h"

#include <atomic>
#include <memory>
#include <mutex>

namespace vdrsuite::iptv {

// Internal, per-source refresh lifecycle. The owning backend supplies the
// authorized source and transport; this class does not schedule or fetch.
class M3uRefreshTicket final {
public:
    bool cancelled() const noexcept { return cancelled_.load(); }
private:
    friend class M3uSourceCatalog;
    std::atomic<bool> cancelled_{false};
};

using M3uRefresh = std::shared_ptr<const M3uRefreshTicket>;

enum class M3uRefreshResult {
    published, stale, cancelled, readError, limitExceeded, mediaManifest, emptyCatalog
};

class M3uSourceCatalog final {
public:
    // Beginning a new refresh (including after a source configuration change)
    // invalidates any older outstanding result. Readers retain the last good
    // immutable snapshot until a complete replacement is published.
    M3uRefresh beginRefresh();
    void cancelRefresh();
    M3uRefreshResult finishRefresh(const M3uRefresh& ticket, M3uCatalog result);
    std::shared_ptr<const M3uCatalog> snapshot() const;

private:
    mutable std::mutex mutex_;
    std::shared_ptr<M3uRefreshTicket> active_;
    std::shared_ptr<const M3uCatalog> snapshot_;
};

} // namespace vdrsuite::iptv
