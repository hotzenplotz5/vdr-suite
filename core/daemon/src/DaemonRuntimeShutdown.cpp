#include "DaemonRuntime.h"

#include "ContinueWatchingApiRuntime.h"
#include "DaemonHbbtvRuntime.h"
#include "DaemonLegacyOsdRuntime.h"
#include "DaemonRuntimeRecordingEditing.h"
#include "DaemonSqliteShutdownCancellation.h"
#include "DaemonTeletextRuntime.h"
#include "GenreBrowserApiRuntime.h"
#include "GlobalSearchApiRuntime.h"
#include "LiveRemoteApiRuntime.h"
#include "ManualRecordingMetadataApiRuntime.h"
#include "SeriesArtworkSettingsApiRuntime.h"

#include <chrono>
#include <iostream>

void DaemonRuntime::shutdown()
{
    if (!initialized_) {
        return;
    }

    stopProviderPolling();

    recordingCacheWarmupStopRequested_.store(true);
    epgCacheWarmupStopRequested_.store(true);
    {
        DaemonSqliteShutdownCancellation sqliteCancellation(
            database_.handle());
        DaemonSqliteShutdownCancellation epgSqliteCancellation(
            epgEventDatabase_.handle());
        stopRecordingCacheWarmupWorker();
        stopEpgCacheWarmupWorker();
    }

    for (const auto& backendRuntimeContext : backendRuntimeContexts_) {
        if (!backendRuntimeContext) {
            continue;
        }

        if (backendRuntimeContext->musicRuntime) {
            backendRuntimeContext->musicRuntime->stopEvents();
        }

        if (backendRuntimeContext->hbbtvLocalControlTransport) {
            backendRuntimeContext->hbbtvLocalControlTransport
                ->stopHbbtvPresentationEvents();
        }

        if (backendRuntimeContext->eventStreamClient) {
            backendRuntimeContext->eventStreamClient->stop();
        }

        if (backendRuntimeContext->suiteBridgeAgentRuntime) {
            backendRuntimeContext->suiteBridgeAgentRuntime->stop();
            if (embeddedBackendLifecycleService_) {
                const std::int64_t lifecycleNow =
                    std::chrono::duration_cast<std::chrono::seconds>(
                        std::chrono::system_clock::now()
                            .time_since_epoch()).count();
                embeddedBackendLifecycleService_->stopBackend(
                    backendRuntimeContext->backendId,
                    lifecycleNow);
            }
        }
    }

    httpListener_.reset();
    httpServer_.reset();
    iptvVodAcquisition_.reset();
    iptvRefreshOperations_.reset();
    iptvNativeRelay_.reset();
    PublicApiRuntime::instance().resetRecordingArtworkLookup();
    recordingArtworkService_.reset();
    apiRouter_.reset();
    MediaCheckApiRuntime::instance().registerHandlers({}, {}, {});
    mediaCheckRuntime_.reset();
    MediaShrinkPlanApiRuntime::instance().registerHandlers({}, {});
    mediaShrinkPlanRuntime_.reset();
    ManualRecordingMetadataApiRuntime::instance().reset();
    PublicApiRuntime::instance().resetTimerCreateAdmission();
    PublicApiRuntime::instance().resetNativeTimersLookup();
    PublicApiRuntime::instance().resetEpgTimerIntentSubmit();
    PublicApiRuntime::instance().resetEpgTimerIntentReplayLookup();
    PublicApiRuntime::instance().resetEpgTimerIntentObservationLookup();
    PublicApiRuntime::instance().resetEpgEventDetailLookup();
    PublicApiRuntime::instance().resetEpgWindowLookup();
    PublicApiRuntime::instance().resetBackendCollectionLookup();
    PublicApiRuntime::instance().resetChannelCollectionLookup();
    PublicApiRuntime::instance().resetRecordingCollectionLookup();
    PublicApiRuntime::instance().resetEpgGenreLookup();
    PublicApiRuntime::instance().resetTimerAssignmentCollectionLookup();
    PublicApiRuntime::instance().resetSearchTimerCreate();
    PublicApiRuntime::instance().resetSearchTimerNativeVersionLookup();
    PublicApiRuntime::instance().resetSearchTimerNativeMutation();
    PublicApiRuntime::instance().resetSearchTimerCollectionLookup();
    PublicApiRuntime::instance().resetTimerAssignmentLookup();
    PublicApiRuntime::instance().resetOperationLookup();
    PublicApiRuntime::instance().resetMediaImportRecentLookup();
    resetDaemonLegacyOsdRuntime();
    resetDaemonHbbtvRuntime();
    resetDaemonTeletextRuntime();
    embeddedBackendLifecycleService_.reset();
    resetDaemonRecordingEditingRuntime();
    ContinueWatchingApiRuntime::instance().reset();
    SeriesArtworkSettingsApiRuntime::instance().reset();
    GlobalSearchApiRuntime::instance().reset();
    GenreBrowserApiRuntime::instance().reset();
    LiveRemoteApiRuntime::instance().reset();

    std::cout << "HTTP server runtime stopped" << std::endl;

    liveTransportController_.reset();
    liveTransportService_.reset();
    liveTransport_.reset();
    snapshotChangeFeedController_.reset();
    runtimeDiagnosticsController_.reset();
    runtimeDiagnosticsJsonSerializer_.reset();
    epgSearchNativeFuzzyOperatorRefreshController_.reset();
    epgSearchNativeFuzzyOperatorRefreshService_.reset();
    epgSearchNativeFuzzyStaleProbeAdministrationController_.reset();
    epgSearchNativeFuzzyStaleProbeAdministrationService_.reset();
    epgSearchNativeFuzzyStartupRestoreService_.reset();
    epgSearchNativeFuzzyCapabilityFreshnessPolicy_.reset();
    epgSearchNativeFuzzyCapabilityDetector_.reset();
    epgSearchNativeFuzzyCapabilityRepository_.reset();
    epgCacheController_.reset();
    searchTimerPreviewEpgCacheRefreshController_.reset();
    searchTimerAutomationPreviewController_.reset();
    searchTimerAutomationDryRunResultJsonSerializer_.reset();
    searchTimerAutomationReadOnlyService_.reset();
    searchTimerRuntimeMutationPolicyExecutor_.reset();
    searchTimerCommandExecutor_.reset();
    searchTimerDeleteRequestParser_.reset();
    searchTimerDeleteResultJsonSerializer_.reset();
    searchTimerDeleteService_.reset();
    searchTimerUpdateRequestParser_.reset();
    searchTimerUpdateResultJsonSerializer_.reset();
    searchTimerUpdateService_.reset();
    searchTimerCreateRequestParser_.reset();
    searchTimerCreateResultJsonSerializer_.reset();
    searchTimerCreateService_.reset();
    searchTimerDiscoveryController_.reset();
    searchTimerDiscoveryJsonSerializer_.reset();
    searchTimerDiscoveryService_.reset();
    searchTimerDiscoveryProvider_.reset();
    searchTimerController_.reset();
    searchTimerResultJsonSerializer_.reset();
    searchTimerService_.reset();
    epgController_.reset();
    epgSearchResultJsonSerializer_.reset();
    epgSearchService_.reset();
    epgQueryService_.reset();
    vdrTimerActionController_.reset();
    recordingPersonSearchController_.reset();
    recordingPersonSearchResultJsonSerializer_.reset();
    recordingPersonSearchService_.reset();
    personController_.reset();
    personQueryResultJsonSerializer_.reset();
    personSearchService_.reset();
    personResolutionJsonSerializer_.reset();
    vdrTimerActionExecutorAdapterRegistry_.reset();
    vdrTimerActionRequestParser_.reset();
    vdrTimerActionResultJsonSerializer_.reset();
    vdrTimerActionExecutionService_.reset();
    vdrTimerActionService_.reset();
    recordingActionExecutionController_.reset();
    recordingActionBackendExecutorAdapterRegistry_.reset();
    recordingActionExecutionResultJsonSerializer_.reset();
    recordingActionExecutionService_.reset();
    recordingActionValidationController_.reset();
    recordingActionValidationRequestParser_.reset();
    recordingActionValidationResultJsonSerializer_.reset();
    recordingActionValidationService_.reset();
    capabilityController_.reset();
    capabilityReportJsonSerializer_.reset();
    capabilityReportService_.reset();
    capabilityReportBuilder_.reset();
    capabilityResolver_.reset();
    capabilitySet_.reset();
    backendRegistryController_.reset();
    backendRegistryJsonSerializer_.reset();
    backendAgentNativeTimerCreateActivationService_.reset();
    backendAgentNativeTimerCreateReservationService_.reset();
    backendAgentCommandReservationRepository_.reset();
    backendAgentLifecycleService_.reset();
    backendAgentAuthReadRepository_.reset();
    backendAgentAuthReadVerifierRepository_.reset();
    backendAgentAuthReadIdentityRepository_.reset();
    backendAgentAuthReadDatabase_.close();
    backendAgentCommandDeliveryService_.reset();
    backendAgentHeartbeatRepository_.reset();
    backendAgentHeartbeatAccountabilityRepository_.reset();
    backendAgentHeartbeatDatabase_.close();
    backendAgentCommandPollRepository_.reset();
    backendAgentCommandPollDatabase_.close();
    backendAgentRepository_.reset();
    backendAgentAccountabilityRepository_.reset();
    backendAgentCredentialVerifierRepository_.reset();
    backendAgentProvisioningRepository_.reset();
    backendAgentIdentityRepository_.reset();
    backendRegistryService_.reset();
    vdrRecordingQueryController_.reset();
    vdrRecordingFolderController_.reset();
    vdrRecordingQueryResultJsonSerializer_.reset();
    vdrRecordingQueryService_.reset();
    vdrRecordingCacheRepository_.reset();
    recordingCacheStatusReadDatabase_.close();
    vdrController_.reset();
    vdrOverviewJsonSerializer_.reset();
    vdrOverviewService_.reset();
    snapshotChangeFeedJsonSerializer_.reset();
    snapshotChangeFeedService_.reset();
    snapshotChangeFeed_.reset();
    backendPollingCoordinator_.reset();
    backendRuntimeContexts_.clear();
    nativeTimerSnapshotRefreshPendingBackends_.clear();
    epgCacheServiceRegistry_.reset();
    epgEventRepository_.reset();
    epgEventDatabase_.close();
    searchTimerPreviewEpgCacheRefreshServiceRegistry_.reset();
    searchTimerPreviewEpgCache_.reset();
    vdrSnapshotReadJsonSerializer_.reset();
    vdrSnapshotReadService_.reset();
    snapshotAccessService_.reset();
    snapshotCacheService_.reset();
    snapshotCache_.reset();
    metadataController_.reset();
    recordingsController_.reset();
    jobsController_.reset();
    dashboardController_.reset();
    dashboardJsonSerializer_.reset();
    dashboardFacade_.reset();
    recordingDashboardService_.reset();
    jobDashboardService_.reset();
    metadataRepository_.reset();
    recordingRepository_.reset();
    publicRecordingIdentities_.reset();
    jobRepository_.reset();
    nativeTimerCreateOperationCompletionService_.reset();
    nativeTimerCreateReadbackVerificationService_.reset();
    nativeTimerCreateDispatchService_.reset();
    nativeTimerCreateAdmissionService_.reset();
    nativeTimerCreateOperationPreparationService_.reset();
    timerAssignmentFulfillmentService_.reset();
    nativeTimerBindingRepository_.reset();
    timerAssignmentReadService_.reset();
    timerAssignmentRepository_.reset();
    timerIntentRepository_.reset();
    mutationOperationReadService_.reset();
    mediaShrinkReviewRepository_.reset();
    mutationOperationRepository_.reset();

    std::cout << "API router runtime stopped" << std::endl;
    std::cout << "REST controller runtime stopped" << std::endl;
    std::cout << "dashboard runtime stopped" << std::endl;

    iptvSourceRuntime_.reset();
    iptvCatalogRepository_.reset();
    database_.close();

    std::cout << "database closed" << std::endl;
    std::cout << "vdr-suite-daemon runtime shutting down" << std::endl;

    initialized_ = false;
}
