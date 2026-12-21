#include "M3uSourceCatalog.h"
#include <utility>
#include <algorithm>

namespace vdrsuite::iptv {
namespace {
char asciiLower(char ch) {
    return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch + ('a' - 'A')) : ch;
}
bool containsFolded(std::string_view text, std::string_view query) {
    return query.empty() || std::search(text.begin(), text.end(), query.begin(), query.end(),
        [](char a, char b) { return asciiLower(a) == asciiLower(b); }) != text.end();
}
std::optional<bool> flag(const M3uEntry& entry, const char* name) {
    const auto it = entry.attributes.find(name);
    if (it == entry.attributes.end()) return std::nullopt;
    auto value = it->second;
    std::transform(value.begin(), value.end(), value.begin(), asciiLower);
    if (value == "true" || value == "1") return true;
    if (value == "false" || value == "0") return false;
    return std::nullopt;
}
M3uRefreshResult outcome(const M3uCatalog& result) {
    if (result.cancelled) return M3uRefreshResult::cancelled;
    if (result.readError) return M3uRefreshResult::readError;
    if (result.limitExceeded) return M3uRefreshResult::limitExceeded;
    if (result.hls) return M3uRefreshResult::mediaManifest;
    if (result.entries.empty()) return M3uRefreshResult::emptyCatalog;
    return M3uRefreshResult::published;
}
}

M3uContentKind classifyM3uEntry(const M3uEntry& entry) {
    const auto media = flag(entry, "media");
    const auto radio = flag(entry, "radio");
    if (media == true && radio == true) return M3uContentKind::unknown;
    if (media == true) return M3uContentKind::vod;
    if (radio == true) return M3uContentKind::radio;
    if (media == false) return M3uContentKind::live;
    // Only explicit content types, never infer from a genre or URL.
    auto hint=entry.attributes.find("tvg-type");
    if(hint==entry.attributes.end())hint=entry.attributes.find("stream-type");
    if(hint!=entry.attributes.end()){
        auto type=hint->second;
        std::transform(type.begin(),type.end(),type.begin(),asciiLower);
        if(type=="live"||type=="tv")return M3uContentKind::live;
        if(type=="radio"&&radio!=false)return M3uContentKind::radio;
        if(type=="movie"||type=="vod"||type=="series")return M3uContentKind::vod;
    }
    // Without an explicit source/content hint a URL alone cannot establish
    // live versus VOD (including .m3u8).
    return M3uContentKind::unknown;
}

M3uBrowseView::M3uBrowseView(std::shared_ptr<const M3uCatalog> snapshot,
    std::string_view search, const std::optional<std::string>& group)
    : snapshot_(std::move(snapshot)) {
    if (!snapshot_) return;
    for (std::size_t i = 0; i < snapshot_->entries.size(); ++i) {
        const auto& entry = snapshot_->entries[i];
        if (!containsFolded(entry.name, search) && !containsFolded(entry.group, search)) continue;
        ++groups_[entry.group];
        if (!group || *group == entry.group) positions_.push_back(i);
    }
}

std::vector<M3uBrowseRow> M3uBrowseView::page(std::size_t offset, std::size_t limit) const {
    std::vector<M3uBrowseRow> rows;
    if (!snapshot_ || offset >= positions_.size()) return rows;
    const auto count = std::min({limit, std::size_t{100}, positions_.size() - offset});
    rows.reserve(count);
    for (std::size_t i = offset; i < offset + count; ++i) {
        const auto& entry = snapshot_->entries[positions_[i]];
        rows.push_back({i, entry.name, entry.group, classifyM3uEntry(entry)});
    }
    return rows;
}

M3uRefresh M3uSourceCatalog::beginRefresh(M3uCancellationCheck cancellation) {
    auto ticket = std::make_shared<M3uRefreshTicket>();
    ticket->externalCancellation_ = std::move(cancellation);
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
        if (ticket->cancelled()) return M3uRefreshResult::cancelled;
        if (candidate) candidate.swap(snapshot_);
    }
    return status;
}

std::shared_ptr<const M3uCatalog> M3uSourceCatalog::snapshot() const {
    std::lock_guard<std::mutex> guard(mutex_);
    return snapshot_;
}

M3uBrowseView M3uSourceCatalog::browse(std::string_view search,
    const std::optional<std::string>& group) const {
    return M3uBrowseView(snapshot(), search, group);
}

std::shared_ptr<const M3uEntry> M3uSourceCatalog::resolve(const M3uBrowseView& view,
    std::size_t position) const {
    std::lock_guard<std::mutex> guard(mutex_);
    if (!snapshot_ || view.snapshot_ != snapshot_ || position >= view.positions_.size()) return {};
    return std::shared_ptr<const M3uEntry>(snapshot_, &snapshot_->entries[view.positions_[position]]);
}

} // namespace vdrsuite::iptv
