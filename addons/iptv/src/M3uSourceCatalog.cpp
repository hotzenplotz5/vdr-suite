#include "M3uSourceCatalog.h"
#include <utility>

namespace vdrsuite::iptv {
namespace {
M3uRefreshResult outcome(const M3uCatalog& result) {
    if (result.cancelled) return M3uRefreshResult::cancelled;
    if (result.readError) return M3uRefreshResult::readError;
    if (result.limitExceeded) return M3uRefreshResult::limitExceeded;
    if (result.hls) return M3uRefreshResult::mediaManifest;
    if (result.entries.empty()) return M3uRefreshResult::emptyCatalog;
    return M3uRefreshResult::published;
}
}

M3uRefresh M3uSourceCatalog::beginRefresh() {
    auto ticket = std::make_shared<M3uRefreshTicket>();
    std::lock_guard<std::mutex> guard(mutex_);
    if (active_) active_->cancelled_ = true;
    active_ = ticket;
    return ticket;
}

void M3uSourceCatalog::cancelRefresh() {
    std::lock_guard<std::mutex> guard(mutex_);
    if (active_) active_->cancelled_ = true;
    active_.reset();
}

M3uRefreshResult M3uSourceCatalog::finishRefresh(const M3uRefresh& ticket, M3uCatalog result) {
    const auto status = outcome(result);
    std::shared_ptr<const M3uCatalog> candidate;
    if (status == M3uRefreshResult::published)
        candidate = std::make_shared<M3uCatalog>(std::move(result));
    // Hold the mutex only for the generation check and publication. A large
    // superseded snapshot is destroyed outside the critical section.
    {
        std::lock_guard<std::mutex> guard(mutex_);
        if (!ticket || ticket != active_) return M3uRefreshResult::stale;
        active_.reset();
        if (candidate) candidate.swap(snapshot_);
    }
    return status;
}

std::shared_ptr<const M3uCatalog> M3uSourceCatalog::snapshot() const {
    std::lock_guard<std::mutex> guard(mutex_);
    return snapshot_;
}

} // namespace vdrsuite::iptv
