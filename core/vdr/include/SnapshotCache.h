#ifndef SNAPSHOT_CACHE_H
#define SNAPSHOT_CACHE_H

#include "VdrSnapshot.h"

#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

class SnapshotCache {
public:
    // Internal owner-side revision, separate from the public SSE generation.
    // Whole-snapshot replacement/reset invalidates every domain; a scoped
    // update only invalidates observations that would overwrite that domain.
    struct Revision {
        std::uint64_t reset = 0;
        std::uint64_t full = 0;
        std::uint64_t status = 0;
        std::uint64_t recordings = 0;
        std::uint64_t timers = 0;
        std::uint64_t channels = 0;
        std::uint64_t events = 0;
        std::uint64_t searchTimers = 0;
    };

    SnapshotCache();
    Revision revisionForBackend(const std::string& backendId) const;

    bool hasSnapshot() const;
    const VdrSnapshot& snapshot() const;
    void update(const VdrSnapshot& snapshot);
    void clear();

    bool hasSnapshotForBackend(const std::string& backendId) const;
    // The existing pointer/reference accessors remain Core-owner-only.
    // EPG persistence may copy just the channels off-owner, never borrow
    // mutable snapshot storage or retain the lock across I/O.
    const VdrSnapshot* snapshotForBackend(const std::string& backendId) const;
    std::optional<std::vector<VdrChannel>> copyChannelsForBackend(
        const std::string& backendId) const;
    void updateForBackend(const std::string& backendId, const VdrSnapshot& snapshot);
    void clearBackend(const std::string& backendId);
    std::vector<std::string> backendIds() const;

private:
    friend class SnapshotCacheService;

    // Preserve the legacy last-updated-backend view without copying
    // unrelated vectors on every same-backend partial update.
    // The existing SnapshotCacheService remains the serial owner.
    template <typename Domain>
    void updateDomainForBackend(const std::string& backendId,
                                Domain VdrSnapshot::*member,
                                const Domain& value,
                                std::uint64_t Revision::*revision)
    {
        // Map insertion/replacement and channel writes synchronize with
        // the one off-owner channel-copy API. Other fields are disjoint;
        // never hold its lock while copying a large unrelated domain.
        std::unique_lock<std::mutex> channelLock(channelCopyMutex_);
        auto& scoped = snapshotsByBackend_[backendId];
        if (revision != &Revision::channels)
            channelLock.unlock();
        scoped.backendId = backendId;
        scoped.*member = value;
        if (channelLock.owns_lock())
            channelLock.unlock();
        if (hasSnapshot_ && snapshot_.backendId == backendId)
            snapshot_.*member = value;
        else
            snapshot_ = scoped;
        hasSnapshot_ = true;
        revisionsByBackend_[backendId].*revision = ++revisionClock_;
    }

    void markFullRevision(const std::string& backendId);
    std::uint64_t revisionClock_ = 0;
    std::uint64_t resetRevision_ = 0;
    std::map<std::string, Revision> revisionsByBackend_;
    bool hasSnapshot_;
    VdrSnapshot snapshot_;
    mutable std::mutex channelCopyMutex_;
    std::map<std::string, VdrSnapshot> snapshotsByBackend_;
};

#endif
