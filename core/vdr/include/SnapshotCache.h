#ifndef SNAPSHOT_CACHE_H
#define SNAPSHOT_CACHE_H

#include "VdrSnapshot.h"

#include <map>
#include <string>
#include <vector>

class SnapshotCache {
public:
    SnapshotCache();

    bool hasSnapshot() const;
    const VdrSnapshot& snapshot() const;
    void update(const VdrSnapshot& snapshot);
    void clear();

    bool hasSnapshotForBackend(const std::string& backendId) const;
    const VdrSnapshot* snapshotForBackend(const std::string& backendId) const;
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
                                const Domain& value)
    {
        auto& scoped = snapshotsByBackend_[backendId];
        scoped.backendId = backendId;
        scoped.*member = value;
        if (hasSnapshot_ && snapshot_.backendId == backendId)
            snapshot_.*member = value;
        else
            snapshot_ = scoped;
        hasSnapshot_ = true;
    }

    bool hasSnapshot_;
    VdrSnapshot snapshot_;
    std::map<std::string, VdrSnapshot> snapshotsByBackend_;
};

#endif
