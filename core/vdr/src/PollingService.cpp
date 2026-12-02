#include "PollingService.h"

#include "VdrService.h"
#include "VdrSnapshotBuilder.h"

#include <chrono>
#include <exception>
#include <string>
#include <utility>

namespace {

long long elapsedMilliseconds(const std::chrono::steady_clock::time_point& started)
{
    const auto finished = std::chrono::steady_clock::now();
    return std::chrono::duration_cast<std::chrono::milliseconds>(finished - started).count();
}

} // namespace

PollingService::PollingService(
    VdrSnapshotBuilder& snapshotBuilder,
    VdrService& vdrService,
    SnapshotCacheService& snapshotCacheService,
    IRuntimeLogger* logger,
    IRuntimeMeasurementSink* measurementSink)
    : PollingService(
          snapshotBuilder,
          vdrService,
          snapshotCacheService,
          "default",
          logger,
          measurementSink)
{
}

PollingService::PollingService(
    VdrSnapshotBuilder& snapshotBuilder,
    VdrService& vdrService,
    SnapshotCacheService& snapshotCacheService,
    const std::string& backendId,
    IRuntimeLogger* logger,
    IRuntimeMeasurementSink* measurementSink)
    : PollingService(
          snapshotBuilder,
          vdrService,
          snapshotCacheService,
          backendId,
          DomainRefreshPolicy(),
          logger,
          measurementSink)
{
}

PollingService::PollingService(
    VdrSnapshotBuilder& snapshotBuilder,
    VdrService& vdrService,
    SnapshotCacheService& snapshotCacheService,
    const std::string& backendId,
    DomainRefreshPolicy refreshPolicy,
    IRuntimeLogger* logger,
    IRuntimeMeasurementSink* measurementSink)
    : snapshotBuilder_(snapshotBuilder),
      vdrService_(vdrService),
      snapshotCacheService_(snapshotCacheService),
      backendId_(backendId),
      logger_(logger),
      measurementSink_(measurementSink),
      changeDetectionService_(),
      snapshotRefreshPlanner_(refreshPolicy),
      hasChangeState_(false)
{
}

void PollingService::log(RuntimeLogLevel level, const std::string& message) const
{
    if (logger_ == nullptr) {
        return;
    }

    logger_->write(RuntimeLogEntry{level, "PollingService", message});
}

void PollingService::recordMeasurement(const RuntimeMeasurement& measurement) const
{
    if (measurementSink_ == nullptr) {
        return;
    }

    measurementSink_->recordMeasurement(measurement);
}

PollingService::PollObservation PollingService::collectPoll(
    bool hasBaseline, const VdrChangeState& baseline) const
{
    const auto pollStarted = std::chrono::steady_clock::now();
    PollObservation observation;
    observation.changeState = vdrService_.getChangeState();

    if (hasBaseline && !observation.changeState.readAvailable) {
        // HTTP errors return the historical empty state from the adapter,
        // not a real observation of counters reset to zero. Preserve the
        // last baseline and let the existing cadence recover. Initial
        // startup remains unchanged for providers without this endpoint.
        RuntimeMeasurement measurement;
        measurement.component = "PollingService";
        measurement.operation = "Unavailable change state";
        measurement.durationMs = elapsedMilliseconds(pollStarted);
        recordMeasurement(measurement);
        return observation;
    }

    observation.available = true;
    if (!hasBaseline) {
        const auto initialPollStarted = std::chrono::steady_clock::now();
        observation.startup = true;
        observation.snapshot = snapshotBuilder_.buildStartupSnapshot();
        RuntimeMeasurement initialPollMeasurement;
        initialPollMeasurement.component = "PollingService";
        initialPollMeasurement.operation = "Initial snapshot poll";
        initialPollMeasurement.durationMs = elapsedMilliseconds(initialPollStarted);
        recordMeasurement(initialPollMeasurement);

        return observation;
    }

    const auto changeDetectionStarted = std::chrono::steady_clock::now();
    observation.changes = changeDetectionService_.detectChanges(baseline, observation.changeState);

    RuntimeMeasurement changeDetectionMeasurement;
    changeDetectionMeasurement.component = "PollingService";
    changeDetectionMeasurement.operation = "Detect changes";
    changeDetectionMeasurement.durationMs = elapsedMilliseconds(changeDetectionStarted);
    changeDetectionMeasurement.itemCount = observation.changes.size();
    recordMeasurement(changeDetectionMeasurement);

    const auto updatePlanStarted = std::chrono::steady_clock::now();
    observation.plan = snapshotRefreshPlanner_.createPlan(observation.changes);

    RuntimeMeasurement updatePlanMeasurement;
    updatePlanMeasurement.component = "PollingService";
    updatePlanMeasurement.operation = "Create update plan";
    updatePlanMeasurement.durationMs = elapsedMilliseconds(updatePlanStarted);
    updatePlanMeasurement.itemCount = observation.changes.size();
    recordMeasurement(updatePlanMeasurement);

    if (observation.plan.requiresFullSnapshot()) {
        const auto fullRefreshStarted = std::chrono::steady_clock::now();
        observation.snapshot = snapshotBuilder_.buildSnapshot();

        RuntimeMeasurement fullRefreshMeasurement;
        fullRefreshMeasurement.component = "PollingService";
        fullRefreshMeasurement.operation = "Full snapshot refresh";
        fullRefreshMeasurement.durationMs = elapsedMilliseconds(fullRefreshStarted);
        recordMeasurement(fullRefreshMeasurement);

        return observation;
    }

    if (observation.plan.hasRefreshWork()) {
        const auto partialRefreshStarted = std::chrono::steady_clock::now();

        if (observation.plan.shouldRefreshStatus()) {
            const auto refreshStarted = std::chrono::steady_clock::now();
            observation.snapshot.status = snapshotBuilder_.buildStatus();

            RuntimeMeasurement measurement;
            measurement.component = "PollingService";
            measurement.operation = "Status refresh";
            measurement.durationMs = elapsedMilliseconds(refreshStarted);
            recordMeasurement(measurement);
        }

        if (observation.plan.shouldRefreshRecordings()) {
            const auto refreshStarted = std::chrono::steady_clock::now();
            observation.snapshot.recordings = snapshotBuilder_.buildRecordings();

            RuntimeMeasurement measurement;
            measurement.component = "PollingService";
            measurement.operation = "Recordings refresh";
            measurement.durationMs = elapsedMilliseconds(refreshStarted);
            recordMeasurement(measurement);
        }

        if (observation.plan.shouldRefreshTimers()) {
            const auto refreshStarted = std::chrono::steady_clock::now();
            observation.snapshot.timers = snapshotBuilder_.buildTimers();

            RuntimeMeasurement measurement;
            measurement.component = "PollingService";
            measurement.operation = "Timers refresh";
            measurement.durationMs = elapsedMilliseconds(refreshStarted);
            recordMeasurement(measurement);
        }

        if (observation.plan.shouldRefreshChannels()) {
            const auto refreshStarted = std::chrono::steady_clock::now();
            observation.snapshot.channels = snapshotBuilder_.buildChannels();

            RuntimeMeasurement measurement;
            measurement.component = "PollingService";
            measurement.operation = "Channels refresh";
            measurement.durationMs = elapsedMilliseconds(refreshStarted);
            recordMeasurement(measurement);
        }

        if (observation.plan.shouldRefreshEvents()) {
            const auto refreshStarted = std::chrono::steady_clock::now();
            observation.snapshot.events = snapshotBuilder_.buildEvents();

            RuntimeMeasurement measurement;
            measurement.component = "PollingService";
            measurement.operation = "Events refresh";
            measurement.durationMs = elapsedMilliseconds(refreshStarted);
            recordMeasurement(measurement);
        }

        if (observation.plan.hasSelectiveEventRefresh()) {
            const auto refreshStarted = std::chrono::steady_clock::now();
            observation.selectiveEvents = snapshotBuilder_.buildEvents(
                observation.plan.selectiveEventQuery());

            RuntimeMeasurement measurement;
            measurement.component = "PollingService";
            measurement.operation = "Selective events merge refresh";
            measurement.durationMs = elapsedMilliseconds(refreshStarted);
            measurement.itemCount = observation.selectiveEvents.size();
            recordMeasurement(measurement);
        }

        RuntimeMeasurement partialRefreshMeasurement;
        partialRefreshMeasurement.component = "PollingService";
        partialRefreshMeasurement.operation = "Partial refresh";
        partialRefreshMeasurement.durationMs = elapsedMilliseconds(partialRefreshStarted);
        recordMeasurement(partialRefreshMeasurement);

    }

    return observation;
}

void PollingService::publishPoll(PollObservation observation)
{
    if (!observation.available) return;

    if (observation.startup || observation.plan.requiresFullSnapshot()) {
        snapshotCacheService_.updateSnapshotForBackend(backendId_, observation.snapshot);
    } else {
        const auto& plan = observation.plan;
        const auto& snapshot = observation.snapshot;
        if (plan.shouldRefreshStatus())
            snapshotCacheService_.updateStatusForBackend(backendId_, snapshot.status);
        if (plan.shouldRefreshRecordings())
            snapshotCacheService_.updateRecordingsForBackend(backendId_, snapshot.recordings);
        if (plan.shouldRefreshTimers())
            snapshotCacheService_.updateTimersForBackend(backendId_, snapshot.timers);
        if (plan.shouldRefreshChannels())
            snapshotCacheService_.updateChannelsForBackend(backendId_, snapshot.channels);
        if (plan.shouldRefreshEvents())
            snapshotCacheService_.updateEventsForBackend(backendId_, snapshot.events);
        if (plan.hasSelectiveEventRefresh())
            snapshotCacheService_.mergeEventsForBackend(backendId_, observation.selectiveEvents);
    }

    if (observation.startup || observation.plan.hasRefreshWork()) {
        lastChangeState_ = std::move(observation.changeState);
        hasChangeState_ = true;
    }
    changeEvents_ = std::move(observation.changes);
    lastUpdatePlan_ = std::move(observation.plan);
}

void PollingService::poll()
{
    const auto pollStarted = std::chrono::steady_clock::now();

    // Change events are the output of THIS cycle, not a retained queue.
    changeEvents_.clear();
    lastUpdatePlan_ = SnapshotUpdatePlan();

    try {
        // Acquire every requested domain before touching the shared cache.
        // A provider exception cannot publish an incomplete observation.
        auto observation = collectPoll(hasChangeState_, lastChangeState_);
        if (!observation.available) return;
        publishPoll(std::move(observation));

        RuntimeMeasurement pollMeasurement;
        pollMeasurement.component = "PollingService";
        pollMeasurement.operation = "Poll cycle";
        pollMeasurement.durationMs = elapsedMilliseconds(pollStarted);
        recordMeasurement(pollMeasurement);
    }
    catch (const std::exception& error) {
        changeEvents_.clear();
        lastUpdatePlan_ = SnapshotUpdatePlan();
        log(
            RuntimeLogLevel::Warning,
            "Poll cycle failed for backend " + backendId_ +
                "; preserving last snapshot and retrying: " + error.what());
    }
}

const VdrSnapshot& PollingService::snapshot() const
{
    return snapshotCacheService_.cache().snapshot();
}

const std::vector<VdrChangeEvent>& PollingService::changeEvents() const
{
    return changeEvents_;
}

const SnapshotUpdatePlan& PollingService::lastUpdatePlan() const
{
    return lastUpdatePlan_;
}
