#pragma once

#include "DashboardController.h"

#include <string>
#include <functional>
#include <future>

class VdrOverviewService;
class VdrOverviewJsonSerializer;
class VdrSnapshotReadService;
class VdrSnapshotReadJsonSerializer;
class VdrService;

class VdrController
{
public:
    VdrController(
        VdrOverviewService& overviewService,
        VdrOverviewJsonSerializer& jsonSerializer,
        VdrSnapshotReadService& snapshotReadService,
        VdrSnapshotReadJsonSerializer& snapshotReadJsonSerializer,
        VdrService* liveService = nullptr);

    ApiResponse getOverview();
    ApiResponse getStatus();
    ApiResponse getStatusForBackend(const std::string& backendId);
    ApiResponse getHealth();
    ApiResponse getHealthForBackend(const std::string& backendId);
    ApiResponse getSnapshotSummary();
    ApiResponse getSnapshots();
    ApiResponse getSnapshotSummaryForBackend(const std::string& backendId);
    ApiResponse getCapabilities();
    ApiResponse getRecordings();
    ApiResponse getTimers();
    ApiResponse getLiveTimers();
    ApiResponse getLiveTimerConflicts();
    using LiveReadScheduler = std::function<bool(std::function<void()>)>;
    void setLiveReadScheduler(LiveReadScheduler scheduler);
    bool tryDeferLiveRead(bool conflicts, std::shared_future<std::string>& body);
    ApiResponse getSearchTimers();
    ApiResponse getChannels();
    ApiResponse getEvents();

private:
    VdrOverviewService& overviewService_;
    VdrOverviewJsonSerializer& jsonSerializer_;
    VdrSnapshotReadService& snapshotReadService_;
    VdrSnapshotReadJsonSerializer& snapshotReadJsonSerializer_;
    VdrService* liveService_;
    LiveReadScheduler liveReadScheduler_;
};
