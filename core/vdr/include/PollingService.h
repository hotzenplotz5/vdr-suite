#ifndef POLLING_SERVICE_H
#define POLLING_SERVICE_H

#include "ChangeDetectionService.h"
#include "DomainRefreshPolicy.h"
#include "IRuntimeLogger.h"
#include "IRuntimeMeasurementSink.h"
#include "RuntimeLogEntry.h"
#include "RuntimeLogLevel.h"
#include "RuntimeMeasurement.h"
#include "SnapshotCacheService.h"
#include "SnapshotRefreshPlanner.h"
#include "SnapshotUpdatePlan.h"
#include "VdrChangeEvent.h"
#include "VdrChangeState.h"
#include "VdrSnapshot.h"

#include <string>
#include <vector>

class VdrService;
class VdrSnapshotBuilder;
class PollingService {

public:
    PollingService(
        VdrSnapshotBuilder& snapshotBuilder,
        VdrService& vdrService,
        SnapshotCacheService& snapshotCacheService,
        IRuntimeLogger* logger = nullptr,
        IRuntimeMeasurementSink* measurementSink = nullptr);

    PollingService(
        VdrSnapshotBuilder& snapshotBuilder,
        VdrService& vdrService,
        SnapshotCacheService& snapshotCacheService,
        const std::string& backendId,
        IRuntimeLogger* logger = nullptr,
        IRuntimeMeasurementSink* measurementSink = nullptr);

    PollingService(
        VdrSnapshotBuilder& snapshotBuilder,
        VdrService& vdrService,
        SnapshotCacheService& snapshotCacheService,
        const std::string& backendId,
        DomainRefreshPolicy refreshPolicy,
        IRuntimeLogger* logger = nullptr,
        IRuntimeMeasurementSink* measurementSink = nullptr);

    void poll();

    const VdrSnapshot& snapshot() const;
    const std::vector<VdrChangeEvent>& changeEvents() const;
    const SnapshotUpdatePlan& lastUpdatePlan() const;

    // beginPoll/publishPoll are serial owner calls. collectPoll only reads
    // provider data and the request value, not the live snapshot or baseline.
    struct PollRequest {
        bool hasBaseline = false;
        VdrChangeState baseline;
        SnapshotCache::Revision revision;
        std::uint64_t ticket = 0;
        bool refreshAfterGenerationChange = false;
    };

    // Only acquired provider values, never a cache or change-feed reference.
    struct PollObservation {
        PollRequest request;
        VdrChangeState changeState;
        bool available = false;
        bool startup = false;
        std::vector<VdrChangeEvent> changes;
        SnapshotUpdatePlan plan;
        VdrSnapshot snapshot;
        std::vector<VdrEvent> selectiveEvents;
    };

    PollRequest beginPoll();
    PollObservation collectPoll(PollRequest request) const;
    bool publishPoll(PollObservation observation);
    void failPoll(const PollRequest& request, const std::string& error);

private:
    std::uint64_t pollTicket_ = 0;
    std::uint64_t completedTicket_ = 0;
    VdrSnapshotBuilder& snapshotBuilder_;
    VdrService& vdrService_;
    SnapshotCacheService& snapshotCacheService_;
    std::string backendId_;
    IRuntimeLogger* logger_;
    IRuntimeMeasurementSink* measurementSink_;

    void log(RuntimeLogLevel level, const std::string& message) const;
    void recordMeasurement(const RuntimeMeasurement& measurement) const;
    ChangeDetectionService changeDetectionService_;
    SnapshotRefreshPlanner snapshotRefreshPlanner_;
    VdrChangeState lastChangeState_;
    bool hasChangeState_;
    std::vector<VdrChangeEvent> changeEvents_;
    SnapshotUpdatePlan lastUpdatePlan_;
};

#endif
