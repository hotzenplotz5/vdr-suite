#include "VdrSnapshotBuilder.h"

#include "ISearchTimerDataSource.h"
#include "SearchTimerQuery.h"
#include "SearchTimerResult.h"
#include "VdrService.h"

#include <chrono>
#include <string>

VdrSnapshotBuilder::VdrSnapshotBuilder(
    VdrService& vdrService,
    IRuntimeLogger* logger,
    IRuntimeMeasurementSink* measurementSink,
    ISearchTimerDataSource* searchTimerDataSource)
    : VdrSnapshotBuilder(
          vdrService,
          "default",
          logger,
          measurementSink,
          searchTimerDataSource)
{
}

VdrSnapshotBuilder::VdrSnapshotBuilder(
    VdrService& vdrService,
    const std::string& backendId,
    IRuntimeLogger* logger,
    IRuntimeMeasurementSink* measurementSink,
    ISearchTimerDataSource* searchTimerDataSource)
    : vdrService_(vdrService),
      backendId_(backendId),
      logger_(logger),
      measurementSink_(measurementSink),
      searchTimerDataSource_(searchTimerDataSource)
{
}

void VdrSnapshotBuilder::log(RuntimeLogLevel level, const std::string& message) const
{
    if (logger_ == nullptr) {
        return;
    }

    logger_->write(RuntimeLogEntry{level, "VdrSnapshotBuilder", message});
}

void VdrSnapshotBuilder::recordMeasurement(const RuntimeMeasurement& measurement) const
{
    if (measurementSink_ == nullptr) {
        return;
    }

    measurementSink_->recordMeasurement(measurement);
}

VdrStatus VdrSnapshotBuilder::buildStatus() const
{
    const auto started = std::chrono::steady_clock::now();
    auto result = vdrService_.getStatus();
    const auto finished = std::chrono::steady_clock::now();
    const auto durationMs = std::chrono::duration_cast<std::chrono::milliseconds>(finished - started).count();

    log(RuntimeLogLevel::Info, "Build status finished (" + std::to_string(durationMs) + " ms)");

    RuntimeMeasurement measurement;
    measurement.component = "VdrSnapshotBuilder";
    measurement.operation = "Build status";
    measurement.durationMs = durationMs;
    recordMeasurement(measurement);

    return result;
}

std::vector<VdrRecording> VdrSnapshotBuilder::buildRecordings() const
{
    const auto started = std::chrono::steady_clock::now();
    auto result = vdrService_.getRecordings();

    for (VdrRecording& recording : result) {
        if (recording.backendId.empty()) {
            recording.backendId = backendId_;
        }
    }

    const auto finished = std::chrono::steady_clock::now();
    const auto durationMs = std::chrono::duration_cast<std::chrono::milliseconds>(finished - started).count();

    log(RuntimeLogLevel::Info, "Build recordings finished (" + std::to_string(durationMs) + " ms)");

    RuntimeMeasurement measurement;
    measurement.component = "VdrSnapshotBuilder";
    measurement.operation = "Build recordings";
    measurement.durationMs = durationMs;
    measurement.itemCount = result.size();
    recordMeasurement(measurement);

    return result;
}

std::vector<VdrTimer> VdrSnapshotBuilder::buildTimers() const
{
    const auto started = std::chrono::steady_clock::now();
    auto result = vdrService_.getTimers();
    const auto finished = std::chrono::steady_clock::now();
    const auto durationMs = std::chrono::duration_cast<std::chrono::milliseconds>(finished - started).count();

    log(RuntimeLogLevel::Info, "Build timers finished (" + std::to_string(durationMs) + " ms)");

    RuntimeMeasurement measurement;
    measurement.component = "VdrSnapshotBuilder";
    measurement.operation = "Build timers";
    measurement.durationMs = durationMs;
    measurement.itemCount = result.size();
    recordMeasurement(measurement);

    return result;
}

std::vector<SearchTimer> VdrSnapshotBuilder::buildSearchTimers() const
{
    const auto started = std::chrono::steady_clock::now();

    std::vector<SearchTimer> result;

    if (searchTimerDataSource_ != nullptr) {
        SearchTimerQuery query = SearchTimerQuery::all();

        result = searchTimerDataSource_->list(query).items();
    }

    const auto finished = std::chrono::steady_clock::now();
    const auto durationMs = std::chrono::duration_cast<std::chrono::milliseconds>(finished - started).count();

    log(RuntimeLogLevel::Info, "Build search timers finished (" + std::to_string(durationMs) + " ms)");

    RuntimeMeasurement measurement;
    measurement.component = "VdrSnapshotBuilder";
    measurement.operation = "Build search timers";
    measurement.durationMs = durationMs;
    measurement.itemCount = result.size();
    recordMeasurement(measurement);

    return result;
}

std::vector<VdrChannel> VdrSnapshotBuilder::buildChannels() const
{
    const auto started = std::chrono::steady_clock::now();
    auto result = vdrService_.getChannels();
    const auto finished = std::chrono::steady_clock::now();
    const auto durationMs = std::chrono::duration_cast<std::chrono::milliseconds>(finished - started).count();

    log(RuntimeLogLevel::Info, "Build channels finished (" + std::to_string(durationMs) + " ms)");

    RuntimeMeasurement measurement;
    measurement.component = "VdrSnapshotBuilder";
    measurement.operation = "Build channels";
    measurement.durationMs = durationMs;
    measurement.itemCount = result.size();
    recordMeasurement(measurement);

    return result;
}

std::vector<VdrEvent> VdrSnapshotBuilder::buildEvents() const
{
    const auto started = std::chrono::steady_clock::now();
    auto result = vdrService_.getEvents();
    const auto finished = std::chrono::steady_clock::now();
    const auto durationMs = std::chrono::duration_cast<std::chrono::milliseconds>(finished - started).count();

    log(RuntimeLogLevel::Info, "Build events finished (" + std::to_string(durationMs) + " ms)");

    RuntimeMeasurement measurement;
    measurement.component = "VdrSnapshotBuilder";
    measurement.operation = "Build events";
    measurement.durationMs = durationMs;
    measurement.itemCount = result.size();
    recordMeasurement(measurement);

    return result;
}

std::vector<VdrEvent> VdrSnapshotBuilder::buildEvents(const VdrEventQuery& query) const
{
    return buildSelectiveEvents(query, false);
}

std::vector<VdrEvent> VdrSnapshotBuilder::buildEventsForRefresh(const VdrEventQuery& query) const
{
    return buildSelectiveEvents(query, true);
}

std::vector<VdrEvent> VdrSnapshotBuilder::buildSelectiveEvents(const VdrEventQuery& query, bool refresh) const
{
    const auto started = std::chrono::steady_clock::now();
    auto result = refresh ? vdrService_.getEventsForRefresh(query) : vdrService_.getEvents(query);
    const auto finished = std::chrono::steady_clock::now();
    const auto durationMs = std::chrono::duration_cast<std::chrono::milliseconds>(finished - started).count();

    log(RuntimeLogLevel::Info, "Build selective events finished (" + std::to_string(durationMs) + " ms)");

    RuntimeMeasurement measurement;
    measurement.component = "VdrSnapshotBuilder";
    measurement.operation = "Build selective events";
    measurement.durationMs = durationMs;
    measurement.itemCount = result.size();
    recordMeasurement(measurement);

    return result;
}

VdrSnapshot VdrSnapshotBuilder::buildSnapshot() const
{
    VdrSnapshot snapshot = buildSnapshotWithoutEvents();
    snapshot.events = buildEvents();

    return snapshot;
}

VdrSnapshot VdrSnapshotBuilder::buildSnapshotWithoutEvents() const
{
    VdrSnapshot snapshot;

    snapshot.backendId = backendId_;

    snapshot.status = buildStatus();
    snapshot.recordings = buildRecordings();
    snapshot.timers = buildTimers();
    snapshot.searchTimers = buildSearchTimers();
    snapshot.channels = buildChannels();

    return snapshot;
}
