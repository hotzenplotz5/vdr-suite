#include "SnapshotCache.h"

#include <utility>

SnapshotCache::SnapshotCache()
    : hasSnapshot_(false)
{
}

SnapshotCache::Revision SnapshotCache::revisionForBackend(const std::string& backendId) const
{
    const auto it = revisionsByBackend_.find(backendId);
    auto result = it == revisionsByBackend_.end() ? Revision{} : it->second;
    result.reset = resetRevision_;
    return result;
}

void SnapshotCache::markFullRevision(const std::string& backendId)
{
    Revision revision;
    revision.full = ++revisionClock_;
    revisionsByBackend_[backendId] = revision;
}

bool SnapshotCache::hasSnapshot() const
{
    return hasSnapshot_;
}

const VdrSnapshot& SnapshotCache::snapshot() const
{
    return snapshot_;
}

void SnapshotCache::update(const VdrSnapshot& snapshot)
{
    snapshot_ = snapshot;
    hasSnapshot_ = true;

    const std::string backendId =
        snapshot.backendId.empty()
            ? "default"
            : snapshot.backendId;

    VdrSnapshot scoped = snapshot_;
    scoped.backendId = backendId;
    {
        std::lock_guard<std::mutex> lock(channelCopyMutex_);
        snapshotsByBackend_[backendId] = std::move(scoped);
    }
    markFullRevision(backendId);
}

void SnapshotCache::clear()
{
    snapshot_ = VdrSnapshot{};
    hasSnapshot_ = false;
    {
        std::lock_guard<std::mutex> lock(channelCopyMutex_);
        snapshotsByBackend_.clear();
    }
    revisionsByBackend_.clear();
    resetRevision_ = ++revisionClock_;
}

bool SnapshotCache::hasSnapshotForBackend(
    const std::string& backendId) const
{
    return snapshotsByBackend_.find(backendId) != snapshotsByBackend_.end();
}

const VdrSnapshot* SnapshotCache::snapshotForBackend(
    const std::string& backendId) const
{
    const auto it = snapshotsByBackend_.find(backendId);

    if (it == snapshotsByBackend_.end())
    {
        return nullptr;
    }

    return &it->second;
}

std::optional<std::vector<VdrChannel>> SnapshotCache::copyChannelsForBackend(
    const std::string& backendId) const
{
    std::lock_guard<std::mutex> lock(channelCopyMutex_);
    const auto it = snapshotsByBackend_.find(backendId);
    if (it == snapshotsByBackend_.end()) return std::nullopt;
    return it->second.channels;
}

void SnapshotCache::updateForBackend(
    const std::string& backendId,
    const VdrSnapshot& snapshot)
{
    VdrSnapshot backendSnapshot = snapshot;
    backendSnapshot.backendId = backendId;

    snapshot_ = backendSnapshot;
    {
        std::lock_guard<std::mutex> lock(channelCopyMutex_);
        snapshotsByBackend_[backendId] = std::move(backendSnapshot);
    }
    hasSnapshot_ = true;
    markFullRevision(backendId);
}

void SnapshotCache::clearBackend(
    const std::string& backendId)
{
    {
        std::lock_guard<std::mutex> lock(channelCopyMutex_);
        snapshotsByBackend_.erase(backendId);
    }
    markFullRevision(backendId);

    if (snapshot_.backendId == backendId)
    {
        snapshot_ = VdrSnapshot{};
        hasSnapshot_ = false;
    }
}

std::vector<std::string> SnapshotCache::backendIds() const
{
    std::vector<std::string> ids;

    for (const auto& entry : snapshotsByBackend_)
    {
        ids.push_back(entry.first);
    }

    return ids;
}
