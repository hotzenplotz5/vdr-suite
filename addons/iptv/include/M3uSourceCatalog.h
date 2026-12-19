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
    bool cancelled() const noexcept {
        if (cancelled_.load()) return true;
        try { return externalCancellation_ && externalCancellation_(); }
        catch (...) { return true; }
    }
private:
    friend class M3uSourceCatalog;
    std::atomic<bool> cancelled_{false};
    M3uCancellationCheck externalCancellation_;
};

using M3uRefresh = std::shared_ptr<const M3uRefreshTicket>;

enum class M3uRefreshResult {
    published, stale, cancelled, readError, limitExceeded, mediaManifest, emptyCatalog
};

enum class M3uContentKind { unknown, live, radio, vod };
M3uContentKind classifyM3uEntry(const M3uEntry& entry);

struct M3uBrowseRow {
    // Position in this immutable view only. Not a public/durable channel ID.
    std::size_t position;
    std::string name, group;
    M3uContentKind kind;
};

// A search/group selection is evaluated once per view, not once per page.
// This backend-internal projection never returns URLs or raw attributes.
class M3uBrowseView final {
public:
    std::size_t total() const noexcept { return positions_.size(); }
    const std::map<std::string, std::size_t>& groups() const noexcept { return groups_; }
    std::vector<M3uBrowseRow> page(std::size_t offset, std::size_t limit = 50) const;
private:
    friend class M3uSourceCatalog;
    M3uBrowseView(std::shared_ptr<const M3uCatalog> snapshot, std::string_view search,
                  const std::optional<std::string>& group);
    std::shared_ptr<const M3uCatalog> snapshot_;
    std::vector<std::size_t> positions_;
    std::map<std::string, std::size_t> groups_;
};

class M3uSourceCatalog final {
public:
    // Beginning a new refresh (including after a source configuration change)
    // invalidates any older outstanding result. Readers retain the last good
    // immutable snapshot until a complete replacement is published.
    // Optional worker-owned, cheap thread-safe cancellation predicate. It
    // must not acquire the catalog mutex or perform provider/DB I/O.
    M3uRefresh beginRefresh(M3uCancellationCheck cancellation = {});
    void cancelRefresh();
    M3uRefreshResult finishRefresh(const M3uRefresh& ticket, M3uCatalog result);
    std::shared_ptr<const M3uCatalog> snapshot() const;
    M3uBrowseView browse(std::string_view search = {},
        const std::optional<std::string>& group = std::nullopt) const;
    // Backend-only selection. Pin the selected entry's lifetime; a stale or
    // foreign view must never resolve to a different stream by position.
    std::shared_ptr<const M3uEntry> resolve(const M3uBrowseView& view,
                                           std::size_t position) const;

private:
    mutable std::mutex mutex_;
    std::shared_ptr<M3uRefreshTicket> active_;
    std::shared_ptr<const M3uCatalog> snapshot_;
};

} // namespace vdrsuite::iptv
