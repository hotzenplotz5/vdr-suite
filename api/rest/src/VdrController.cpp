#include "VdrController.h"

#include "VdrOverviewJsonSerializer.h"
#include "VdrOverviewService.h"
#include "VdrSnapshotReadJsonSerializer.h"
#include "VdrCapabilitySet.h"
#include "CapabilityResolver.h"
#include "VdrSnapshotReadService.h"
#include "VdrService.h"

#include <memory>
#include <utility>

VdrController::VdrController(
    VdrOverviewService& overviewService,
    VdrOverviewJsonSerializer& jsonSerializer,
    VdrSnapshotReadService& snapshotReadService,
    VdrSnapshotReadJsonSerializer& snapshotReadJsonSerializer,
    VdrService* liveService)
    : overviewService_(overviewService),
      jsonSerializer_(jsonSerializer),
      snapshotReadService_(snapshotReadService),
      snapshotReadJsonSerializer_(snapshotReadJsonSerializer),
      liveService_(liveService)
{
}

ApiResponse VdrController::getOverview()
{
    ApiResponse response;

    const auto overview =
        overviewService_.getOverview();

    response.statusCode = 200;
    response.contentType = "application/json";
    response.body =
        jsonSerializer_.serialize(overview);

    return response;
}

ApiResponse VdrController::getStatus()
{
    ApiResponse response;

    response.statusCode = 200;
    response.contentType = "application/json";
    response.body =
        snapshotReadJsonSerializer_.serializeStatus(
            snapshotReadService_.getStatus());

    return response;
}

ApiResponse VdrController::getStatusForBackend(
    const std::string& backendId)
{
    ApiResponse response;

    response.statusCode = 200;
    response.contentType = "application/json";
    response.body =
        snapshotReadJsonSerializer_.serializeStatus(
            snapshotReadService_.getStatusForBackend(backendId));

    return response;
}

ApiResponse VdrController::getHealth()
{
    ApiResponse response;
    const auto summary = snapshotReadService_.getSummary();

    response.statusCode = 200;
    response.contentType = "application/json";
    response.body =
        snapshotReadJsonSerializer_.serializeHealth(
            summary.available,
            summary.status,
            summary.channelCount,
            summary.eventCount,
            summary.timerCount,
            summary.recordingCount);

    return response;
}

ApiResponse VdrController::getHealthForBackend(
    const std::string& backendId)
{
    ApiResponse response;
    const auto summary = snapshotReadService_.getSummaryForBackend(backendId);

    response.statusCode = 200;
    response.contentType = "application/json";
    response.body =
        snapshotReadJsonSerializer_.serializeHealth(
            summary.available,
            summary.status,
            summary.channelCount,
            summary.eventCount,
            summary.timerCount,
            summary.recordingCount,
            backendId);

    return response;
}

ApiResponse VdrController::getCapabilities()
{
    ApiResponse response;

    const VdrCapabilitySet capabilities =
        VdrCapabilitySet::snapshotReadOnly();

    const CapabilityResolver resolver(capabilities);

    VdrCapabilitySet resolvedCapabilities;
    resolvedCapabilities.snapshotRead =
        resolver.supports("snapshot.read");
    resolvedCapabilities.statusRead =
        resolver.supports("status.read");
    resolvedCapabilities.healthRead =
        resolver.supports("health.read");
    resolvedCapabilities.recordingsRead =
        resolver.supports("recordings.read");
    resolvedCapabilities.timersRead =
        resolver.supports("timers.read");
    resolvedCapabilities.channelsRead =
        resolver.supports("channels.read");
    resolvedCapabilities.eventsRead =
        resolver.supports("events.read");

    response.statusCode = 200;
    response.contentType = "application/json";
    response.body =
        snapshotReadJsonSerializer_.serializeCapabilities(
            resolvedCapabilities);

    return response;
}


ApiResponse VdrController::getSnapshots()
{
    ApiResponse response;

    response.statusCode = 200;
    response.contentType = "application/json";
    response.body =
        snapshotReadJsonSerializer_.serializeSnapshotSummaries(
            snapshotReadService_.getSummaries());

    return response;
}

ApiResponse VdrController::getSnapshotSummary()
{
    ApiResponse response;
    const auto summary = snapshotReadService_.getSummary();

    response.statusCode = 200;
    response.contentType = "application/json";
    response.body =
        snapshotReadJsonSerializer_.serializeSnapshotSummary(
            summary.available,
            summary.channelCount,
            summary.eventCount,
            summary.timerCount,
            summary.recordingCount,
            "default",
            summary.status.diskFreeMb);

    return response;
}

ApiResponse VdrController::getSnapshotSummaryForBackend(
    const std::string& backendId)
{
    ApiResponse response;
    const auto summary = snapshotReadService_.getSummaryForBackend(backendId);

    response.statusCode = 200;
    response.contentType = "application/json";
    response.body =
        snapshotReadJsonSerializer_.serializeSnapshotSummary(
            summary.available,
            summary.channelCount,
            summary.eventCount,
            summary.timerCount,
            summary.recordingCount,
            backendId,
            summary.status.diskFreeMb);

    return response;
}

ApiResponse VdrController::getRecordings()
{
    ApiResponse response;

    response.statusCode = 200;
    response.contentType = "application/json";
    response.body =
        snapshotReadJsonSerializer_.serializeRecordings(
            snapshotReadService_.getRecordings());

    return response;
}

ApiResponse VdrController::getTimers()
{
    ApiResponse response;

    response.statusCode = 200;
    response.contentType = "application/json";
    response.body =
        snapshotReadJsonSerializer_.serializeTimers(
            snapshotReadService_.getTimers());

    return response;
}

void VdrController::setLiveReadScheduler(LiveReadScheduler scheduler)
{
    liveReadScheduler_ = std::move(scheduler);
}

bool VdrController::tryDeferLiveRead(bool conflicts, std::shared_future<std::string>& body)
{
    // Do not move the snapshot fallback onto a provider thread.
    if (!liveService_ || !liveReadScheduler_) return false;
    auto task = std::make_shared<std::packaged_task<std::string()>>(
        [this, conflicts] {
            return conflicts ? getLiveTimerConflicts().body : getLiveTimers().body;
        });
    auto result = task->get_future().share();
    if (!liveReadScheduler_([task] { (*task)(); })) return false;
    body = std::move(result);
    return true;
}

ApiResponse VdrController::getLiveTimers()
{
    if (liveService_ == nullptr)
    {
        return getTimers();
    }

    ApiResponse response;

    response.statusCode = 200;
    response.contentType = "application/json";
    response.body =
        snapshotReadJsonSerializer_.serializeTimers(
            liveService_->getTimers());

    return response;
}

ApiResponse VdrController::getLiveTimerConflicts()
{
    VdrTimerConflictReport report;

    if (liveService_ == nullptr)
    {
        report.source = "restfulapi-epgsearch";
        report.available = false;
        report.error = "live VDR service unavailable";
    }
    else
    {
        report = liveService_->getTimerConflictReport();
    }

    ApiResponse response;

    response.statusCode = 200;
    response.contentType = "application/json";
    response.body =
        snapshotReadJsonSerializer_.serializeTimerConflictReport(
            report);

    return response;
}

ApiResponse VdrController::getSearchTimers()
{
    ApiResponse response;

    response.statusCode = 200;
    response.contentType = "application/json";
    response.body =
        snapshotReadJsonSerializer_.serializeSearchTimers(
            snapshotReadService_.getSearchTimers());

    return response;
}

ApiResponse VdrController::getChannels()
{
    ApiResponse response;

    response.statusCode = 200;
    response.contentType = "application/json";
    response.body =
        snapshotReadJsonSerializer_.serializeChannels(
            snapshotReadService_.getChannels());

    return response;
}

ApiResponse VdrController::getEvents()
{
    ApiResponse response;

    response.statusCode = 200;
    response.contentType = "application/json";
    response.body =
        snapshotReadJsonSerializer_.serializeEvents(
            snapshotReadService_.getEvents());

    return response;
}
