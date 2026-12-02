#ifndef VDR_SNAPSHOT_BUILDER_H
#define VDR_SNAPSHOT_BUILDER_H

#include "IRuntimeLogger.h"
#include "IRuntimeMeasurementSink.h"
#include "RuntimeLogLevel.h"
#include "RuntimeMeasurement.h"
#include "SearchTimer.h"
#include "VdrChannel.h"
#include "VdrEvent.h"
#include "VdrEventQuery.h"
#include "VdrRecording.h"
#include "VdrSnapshot.h"
#include "VdrStatus.h"
#include "VdrTimer.h"

#include <string>
#include <vector>

class ISearchTimerDataSource;
class VdrService;

class VdrSnapshotBuilder {
public:
    explicit VdrSnapshotBuilder(
        VdrService& vdrService,
        IRuntimeLogger* logger = nullptr,
        IRuntimeMeasurementSink* measurementSink = nullptr,
        ISearchTimerDataSource* searchTimerDataSource = nullptr);

    explicit VdrSnapshotBuilder(
        VdrService& vdrService,
        const std::string& backendId,
        IRuntimeLogger* logger,
        IRuntimeMeasurementSink* measurementSink,
        ISearchTimerDataSource* searchTimerDataSource = nullptr);

    VdrStatus buildStatus() const;
    std::vector<VdrRecording> buildRecordings() const;
    std::vector<VdrTimer> buildTimers() const;
    std::vector<SearchTimer> buildSearchTimers() const;
    std::vector<VdrChannel> buildChannels() const;
    std::vector<VdrEvent> buildEvents() const;
    std::vector<VdrEvent> buildEvents(const VdrEventQuery& query) const;
    std::vector<VdrEvent> buildEventsForRefresh(const VdrEventQuery& query) const;

    VdrSnapshot buildStartupSnapshot() const
    {
        VdrSnapshot snapshot;

        snapshot.backendId = backendId_;
        snapshot.status = buildStatus();
        snapshot.timers = buildTimers();
        snapshot.searchTimers = buildSearchTimers();
        snapshot.channels = buildChannels();

        return snapshot;
    }

    VdrSnapshot buildSnapshot() const;
    VdrSnapshot buildSnapshotWithoutEvents() const;

private:
    VdrService& vdrService_;
    std::string backendId_;
    IRuntimeLogger* logger_;
    IRuntimeMeasurementSink* measurementSink_;
    ISearchTimerDataSource* searchTimerDataSource_;

    std::vector<VdrEvent> buildSelectiveEvents(const VdrEventQuery& query, bool refresh) const;
    void log(RuntimeLogLevel level, const std::string& message) const;
    void recordMeasurement(const RuntimeMeasurement& measurement) const;
};

#endif
