#ifndef I_SNAPSHOT_ACCESS_SERVICE_H
#define I_SNAPSHOT_ACCESS_SERVICE_H

#include "SearchTimerPreviewEpgCache.h"
#include "VdrSnapshot.h"

#include <string>
#include <vector>

class ISnapshotAccessService {
public:
    virtual ~ISnapshotAccessService() = default;

    virtual bool hasSnapshot() const = 0;
    virtual const VdrSnapshot* snapshot() const = 0;

    virtual bool hasSnapshotForBackend(const std::string& backendId) const = 0;
    virtual const VdrSnapshot* snapshotForBackend(const std::string& backendId) const = 0;
    virtual std::vector<VdrSnapshot> snapshots() const = 0;

    // Compatibility for non-runtime access implementations. The concrete
    // cache owner projects counts directly without copying domain vectors.
    virtual std::vector<VdrSnapshotSummary> snapshotSummaries() const
    {
        const auto all = snapshots();
        std::vector<VdrSnapshotSummary> result;
        result.reserve(all.size());
        for (const auto& snapshot : all)
            result.push_back(VdrSnapshotSummary::fromSnapshot(&snapshot));
        return result;
    }

    virtual SearchTimerPreviewEpgCache& searchTimerPreviewEpgCache()
    {
        static SearchTimerPreviewEpgCache fallbackCache;
        return fallbackCache;
    }

    virtual const SearchTimerPreviewEpgCache& searchTimerPreviewEpgCache() const
    {
        static SearchTimerPreviewEpgCache fallbackCache;
        return fallbackCache;
    }
};

#endif
