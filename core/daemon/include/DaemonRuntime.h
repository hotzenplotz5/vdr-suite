#pragma once

#include <optional>

#include "ApiRouter.h"
#include "DaemonMediaCheckRuntime.h"
#include "DaemonMediaShrinkPlanRuntime.h"
#include "RecordingCacheRefreshQueue.h"
#include "RecordingPresentationChangeQueue.h"
#include "BackendAccessPolicy.h"
#include "BackendAgentHttpServer.h"
#include "BackendAgentLifecycle.h"
#include "BackendAgentCommandDelivery.h"
#include "BackendAgentCommandReservation.h"
#include "BackendAgentNativeTimerCreateActivation.h"
#include "BackendAgentNativeTimerCreateReservation.h"
#include "BackendRuntimeContext.h"
#include "BackendPollingCoordinator.h"
#include "BackendRegistry.h"
#include "BackendRegistryService.h"
#include "BackendRegistryJsonSerializer.h"
#include "BackendRegistryController.h"
#include "BackendRegistryCapabilityResolver.h"
#include "VdrCapabilitySet.h"
#include "CapabilityResolver.h"
#include "CapabilityReportService.h"
#include "CapabilityReportJsonSerializer.h"
#include "CapabilityReportBuilder.h"
#include "CapabilityController.h"
#include "DashboardController.h"
#include "DashboardFacade.h"
#include "DashboardJsonSerializer.h"
#include "EpgArtworkPublicJsonSerializer.h"
#include "EpgArtworkRepository.h"
#include "EpgCacheController.h"
#include "EpgCacheServiceRegistry.h"
#include "EpgController.h"
#include "EpgEventRepository.h"
#include "EpgQueryService.h"
#include "EpgSearchResultJsonSerializer.h"
#include "EmbeddedBackendLifecycle.h"
#include "EpgSearchService.h"
#include "FirstAdminBootstrapRepository.h"
#include "EpgSearchNativeFuzzyCapabilityDetector.h"
#include "EpgSearchNativeFuzzyCapabilityFreshnessPolicy.h"
#include "EpgSearchNativeFuzzyCapabilityRepository.h"
#include "EpgSearchNativeFuzzyStartupRestoreService.h"
#include "EpgSearchNativeFuzzyStaleProbeAdministrationController.h"
#include "EpgSearchNativeFuzzyStaleProbeAdministrationService.h"
#include "EpgSearchNativeFuzzyOperatorRefreshController.h"
#include "EpgSearchNativeFuzzyOperatorRefreshService.h"
#include "ConsoleRuntimeLogger.h"
#include "AccountabilityEventRepository.h"
#include "CredentialVerifierRepository.h"
#include "Database.h"
#include "IHttpClient.h"
#include "ISearchTimerDiscoveryProvider.h"
#include "HumanAccountReadService.h"
#include "HumanAccountRepository.h"
#include "IVdrAdapter.h"
#include "IHttpServer.h"
#include "JobDashboardService.h"
#include "JobRepository.h"
#include "JobsController.h"
#include "LiveTransportController.h"
#include "LiveTransportService.h"
#include "MetadataController.h"
#include "MetadataRepository.h"
#include "MutationOperationReadService.h"
#include "MutationOperationRepository.h"
#include "MediaShrinkReviewRepository.h"
#include "NativeTimerCreateAdmissionService.h"
#include "NativeTimerDeleteDispatchService.h"
#include "NativeTimerModifyDispatchService.h"
#include "NativeTimerModifyReadbackVerificationService.h"
#include "NativeTimerModifyOperationCompletionService.h"
#include "BackendAgentNativeTimerModifyAssignment.h"
#include "NativeTimerDeleteOperationCompletionService.h"
#include "NativeTimerAbsenceReadbackVerificationService.h"
#include "BackendAgentNativeTimerDeleteAssignment.h"
#include "NativeTimerCreateDispatchService.h"
#include "NativeTimerCreateOperationCompletionService.h"
#include "NativeTimerCreateOperationPreparationService.h"
#include "NativeTimerCreateReadbackVerificationService.h"
#include "NativeTimerBindingRepository.h"
#include "TimerIntentRepository.h"
#include "TimerAssignmentFulfillmentService.h"
#include "TimerAssignmentReadService.h"
#include "TimerAssignmentRepository.h"
#include "PollingService.h"
#include "PersonSearchService.h"
#include "PersonResolutionJsonSerializer.h"
#include "PersonQueryResultJsonSerializer.h"
#include "PersonController.h"
#include "RecordingDashboardService.h"
#include "RecordingRepository.h"
#include "PublicRecordingIdentityRepository.h"
#include "PublicSearchTimerIdentityRepository.h"
#include "RecordingActionBackendExecutorAdapterRegistry.h"
#include "RecordingActionExecutionController.h"
#include "RecordingActionExecutionResultJsonSerializer.h"
#include "RecordingActionExecutionService.h"
#include "RecordingActionPreviewController.h"
#include "RecordingActionRequestPreviewResultJsonSerializer.h"
#include "RecordingActionRequestPreviewService.h"
#include "RecordingActionValidationController.h"
#include "RecordingActionValidationRequestParser.h"
#include "RecordingActionValidationResultJsonSerializer.h"
#include "RecordingActionValidationService.h"
#include "RecordingsController.h"
#include "RecordingPersonSearchService.h"
#include "RecordingPersonSearchResultJsonSerializer.h"
#include "RecordingPersonSearchController.h"
#include "RuntimeConfig.h"
#include "RuntimeDiagnosticsController.h"
#include "RuntimeDiagnosticsJsonSerializer.h"
#include "RuntimeDiagnosticsService.h"
#include "SearchTimerController.h"
#include "SearchTimerDiscoveryController.h"
#include "SearchTimerDiscoveryJsonSerializer.h"
#include "SearchTimerDiscoveryService.h"
#include "SearchTimerAutomationDryRunResultJsonSerializer.h"
#include "SearchTimerAutomationPreviewController.h"
#include "SearchTimerAutomationReadOnlyService.h"
#include "RestfulApiSearchTimerCommandExecutor.h"
#include "SearchTimerCreateRequestParser.h"
#include "SearchTimerCreateResultJsonSerializer.h"
#include "SearchTimerCreateService.h"
#include "SearchTimerDeleteRequestParser.h"
#include "SearchTimerDeleteResultJsonSerializer.h"
#include "SearchTimerDeleteService.h"
#include "SearchTimerPreviewEpgCache.h"
#include "SearchTimerPreviewEpgCacheRefreshController.h"
#include "SearchTimerPreviewEpgCacheRefreshServiceRegistry.h"
#include "SearchTimerRuntimeMutationPolicyExecutor.h"
#include "SearchTimerUpdateRequestParser.h"
#include "SearchTimerUpdateResultJsonSerializer.h"
#include "SearchTimerUpdateService.h"
#include "SearchTimerResultJsonSerializer.h"
#include "SearchTimerService.h"
#include "SecurityIdentityProvisioningRepository.h"
#include "SecurityIdentityRepository.h"
#include "SnapshotAccessService.h"
#include "SnapshotChangeFeed.h"
#include "SnapshotChangeFeedController.h"
#include "SnapshotChangeFeedJsonSerializer.h"
#include "SnapshotChangeFeedService.h"
#include "SseLiveTransport.h"
#include "DeviceLiveEventHub.h"
#include "VdrSnapshotReadJsonSerializer.h"
#include "VdrSnapshotReadService.h"
#include "SnapshotCache.h"
#include "SnapshotCacheService.h"
#include "VdrConfig.h"
#include "VdrController.h"
#include "VdrRecordingCacheRepository.h"
#include "VdrRecordingFolderController.h"
#include "VdrChannelMoveController.h"
#include "VdrChannelMoveExecutionService.h"
#include "VdrChannelMoveExecutorAdapterRegistry.h"
#include "VdrChannelMoveRequestParser.h"
#include "VdrChannelMoveResultJsonSerializer.h"
#include "SvdrpChannelMoveExecutor.h"
#include "VdrRecordingQueryController.h"
#include "VdrRecordingQueryResultJsonSerializer.h"
#include "VdrRecordingQueryService.h"
#include "VdrTimerActionController.h"
#include "VdrTimerActionExecutionService.h"
#include "VdrTimerActionExecutorAdapterRegistry.h"
#include "VdrTimerActionRequestParser.h"
#include "VdrTimerActionResultJsonSerializer.h"
#include "VdrTimerActionService.h"
#include "VdrOverviewJsonSerializer.h"
#include "VdrOverviewService.h"
#include "VdrService.h"
#include "VdrSnapshotBuilder.h"
#include "SimpleHttpListener.h"
#include "HttpListenerWakeup.h"
#include "MediaImportOperationFence.h"
#include "MediaShrinkOperationFence.h"
#include "BackendAgentMediaImportCatalog.h"
#include "AddonActivationIntentRepository.h"
#include "IptvCatalogRepository.h"
#include "IptvRefreshOperationRuntime.h"
#include "IptvVodAcquisitionRuntime.h"
#include "../../../addons/iptv/include/IptvNativeRelay.h"
#include "../../../addons/iptv/include/M3uSourceRuntime.h"
#include "SecurityPermissionGrantRepository.h"

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <chrono>
#include <functional>
#include <thread>
#include <memory>
#include <string>
#include <map>
#include <set>
#include <vector>

class VdrRecordingArtworkService;
class MusicMediaSessionRuntime;
class MediaByteSessionRuntime;
class LiveMediaSessionController;

struct PublicMediaImportAdmissionRequest;
struct PublicMediaImportAdmissionResult;

class DaemonRuntime
{
public:
    DaemonRuntime();

    bool initialize();
    int run();
    void shutdown();

private:
    static void handleSignal(int signalNumber);
    void pollVdrAndUpdateChangeFeed();
    std::optional<std::string> providerPollGeneration(const std::string& backendId) const;
    bool consumeNativeReplayEvidence(const vdrsuite::agent::native_replay::Observation& evidence);
    void publishCompletedVdrPolls();
    void stopProviderPolling();
    std::vector<VdrChangeEvent> collectVdrPollingChanges(BackendRuntimeContext& context);
    void collectSuiteBridgeRecordingChanges(
        BackendRuntimeContext& backendRuntimeContext,
        const vdrsuite::agent::SuiteBridgeObservationSnapshot& observation,
        std::vector<VdrChangeEvent>& readyChanges);
    void publishPendingSuiteBridgeRecordingHints();
    void publishMediaImportChanges();
    void pollScheduledMediaImport();
    void runMediaToolsMaintenance(
        std::chrono::steady_clock::time_point now,
        std::chrono::steady_clock::time_point& lastDurableBatchProgress,
        std::chrono::steady_clock::time_point& lastMediaImportPoll,
        const std::function<void(const char*)>& reportPhase);
    void progressDurableMediaImportBatches();
    // Continue only Stage operations with explicit durable autoPublish=true.
    // Reuses the existing verified Publish operation; no second encoder job.
    void progressDurableMediaShrinkAutoPublish();
    // Passive recovery of completed private HEVC stages after a lost Agent
    // result or daemon restart. This never invokes an encoding worker.
    void runMediaShrinkRecoveryWorker();
    PublicMediaImportAdmissionResult admitMediaImport(
        const PublicMediaImportAdmissionRequest& request);
    // Core-owned backend-specific approval + live authenticated Agent digest.
    // Fail closed on missing/revoked root approval or stale observation.
    bool trustedMediaToolsProvider(const std::string& backendId,
                                   std::int64_t now) const;
    std::string trustedMediaToolsHandlerDigest(const std::string& backendId,
                                               std::int64_t now) const;
    void publishCompletedEpgMetadata();
    void startEpgCacheWarmupWorker();
    void stopEpgCacheWarmupWorker();
    void runEpgCacheWarmupWorker();
    void refreshEpgCacheForAllBackends(const std::string& reason);
    void startRecordingCacheWarmupWorker();
    void stopRecordingCacheWarmupWorker();
    void runRecordingCacheWarmupWorker();
    // Unverified Agent receipts are not success. Only a subsequent,
    // Core-owned local filesystem readback can bind a durable HEVC review.
    bool tryReconcileMediaShrinkStage(
        const BackendAgentCommandAssignment& assignment,
        const BackendAgentCommandResult& result,
        std::int64_t now, std::string* diagnostic = nullptr);

    using RecordingArtworkWarmHints = std::function<void(
        const std::string&, const std::vector<VdrRecording>&,
        const std::vector<std::string>&)>;
    void refreshRecordingCacheForAllBackends(
        const std::string& reason, const std::string& backendId,
        const RecordingArtworkWarmHints& artworkWarmHints);
    void publishCompletedRecordingRefreshes();
    void publishRecordingPresentationChanges();
    VdrRecordingNativeMetadataRecord readNativeRecordingArtwork(
        const std::string& backendId, const std::string& nativeId,
        bool includePeople) const;
    std::string resolveContinueWatchingPreferredArtwork(
        const VdrRecording& recording, const ManualRecordingMetadataAssignment& manual);
    void publishPendingHbbtvPresentationChanges();
    void publishPendingMusicChanges();
    void publishPendingIptvChanges();
    static bool musicPayloadAvailable();
    static bool weatherPayloadAvailable();
    void appendWeatherReadbackCandidates(
        std::vector<BackendPollingCoordinator::ReadbackCandidate>& candidates);
    void notifyWeatherChanged(const std::string& backendId);
    void publishWeatherChange(const std::string& backendId);
    std::unique_ptr<BackendRuntimeContext> createBackendRuntimeContext(
        const BackendNode& backend);

    bool initialized_;
    std::atomic<bool> externalVdrChangeHint_;
    std::atomic<bool> hbbtvPresentationChangedHint_{false};
    std::atomic<bool> musicEventRefreshHint_{true};
    std::atomic<bool> iptvCatalogChangedHint_{false};
    std::atomic<bool> suiteBridgeRecordingHint_{false};
    std::string hbbtvPresentationChangedBackendId_;
    std::atomic<bool> epgCacheWarmupStopRequested_;
    std::atomic<bool> epgCacheDirtyHint_;
    std::atomic<bool> recordingCacheWarmupStopRequested_;
    std::atomic<bool> mediaShrinkRecoveryStopRequested_{false};
    std::mutex mediaShrinkRecoveryWaitMutex_;
    std::condition_variable mediaShrinkRecoveryChanged_;
    HttpListenerWakeup recordingCompletionWakeup_;
    RecordingCacheRefreshQueue recordingCacheRefreshQueue_{
        [this] { recordingCompletionWakeup_.notify(); }};
    RecordingPresentationChangeQueue recordingPresentationChangeQueue_;
    std::thread epgCacheWarmupThread_;
    std::thread recordingCacheWarmupThread_;
    std::thread mediaShrinkRecoveryThread_;

    RuntimeConfig config_;
    ConsoleRuntimeLogger runtimeLogger_;
    RuntimeDiagnosticsService runtimeDiagnosticsService_;
    Database database_;
    std::unique_ptr<vdrsuite::iptv::IptvCatalogRepository> iptvCatalogRepository_;
    std::unique_ptr<vdrsuite::iptv::M3uSourceRuntime> iptvSourceRuntime_;
    // EPG cache persistence owns a separate handle to the same state file.
    Database epgEventDatabase_;
    Database recordingCacheStatusReadDatabase_;
    // Authentication reads use their own SQLite handle: the main runtime
    // connection is also used by background cache / metadata writers.
    Database backendAgentAuthReadDatabase_;
    // Polls have a dedicated SQLite handle, separate from the main cache
    // writers. Both handles still share the existing database transaction lease.
    Database backendAgentCommandPollDatabase_;
    // Heartbeat read/write operations must not use the cache worker's sqlite3 handle.
    Database backendAgentHeartbeatDatabase_;
    std::unique_ptr<vdrsuite::operations::MutationOperationRepository>
        mutationOperationRepository_;
    std::unique_ptr<vdrsuite::operations::MutationOperationReadService>
        mutationOperationReadService_;
    std::unique_ptr<vdrsuite::addons::MediaShrinkReviewRepository>
        mediaShrinkReviewRepository_;
    std::unique_ptr<vdrsuite::timers::TimerIntentRepository>
        timerIntentRepository_;
    std::unique_ptr<vdrsuite::timers::TimerAssignmentRepository>
        timerAssignmentRepository_;
    std::unique_ptr<vdrsuite::timers::TimerAssignmentReadService>
        timerAssignmentReadService_;
    std::unique_ptr<vdrsuite::timers::NativeTimerBindingRepository>
        nativeTimerBindingRepository_;
    std::string nativeTimerRefreshCursor_;
    // Owner-only tickets: a newer verified operation cannot be acknowledged
    // by an older outstanding native snapshot read.
    std::uint64_t nativeTimerSnapshotRefreshSequence_ = 0;
    std::map<std::string, std::uint64_t> nativeTimerSnapshotRefreshPendingBackends_;
    std::unique_ptr<vdrsuite::timers::TimerAssignmentFulfillmentService>
        timerAssignmentFulfillmentService_;
    std::unique_ptr<vdrsuite::timers::NativeTimerCreateOperationPreparationService>
        nativeTimerCreateOperationPreparationService_;
    std::unique_ptr<vdrsuite::timers::NativeTimerCreateAdmissionService>
        nativeTimerCreateAdmissionService_;
    std::unique_ptr<vdrsuite::timers::NativeTimerCreateDispatchService>
        nativeTimerCreateDispatchService_;
    std::unique_ptr<vdrsuite::timers::NativeTimerDeleteDispatchService>
        nativeTimerDeleteDispatchService_;
    std::unique_ptr<vdrsuite::timers::NativeTimerModifyDispatchService>
        nativeTimerModifyDispatchService_;
    std::unique_ptr<vdrsuite::timers::NativeTimerModifyReadbackVerificationService>
        nativeTimerModifyReadbackVerificationService_;
    std::unique_ptr<vdrsuite::timers::NativeTimerModifyOperationCompletionService>
        nativeTimerModifyOperationCompletionService_;
    std::unique_ptr<vdrsuite::agent::BackendAgentNativeTimerModifyAssignmentService>
        backendAgentNativeTimerModifyAssignmentService_;
    std::unique_ptr<vdrsuite::timers::NativeTimerAbsenceReadbackVerificationService>
        nativeTimerAbsenceReadbackVerificationService_;
    std::unique_ptr<vdrsuite::timers::NativeTimerDeleteOperationCompletionService>
        nativeTimerDeleteOperationCompletionService_;
    std::unique_ptr<vdrsuite::agent::BackendAgentNativeTimerDeleteAssignmentService>
        backendAgentNativeTimerDeleteAssignmentService_;
    std::unique_ptr<vdrsuite::timers::NativeTimerCreateReadbackVerificationService>
        nativeTimerCreateReadbackVerificationService_;
    std::unique_ptr<vdrsuite::timers::NativeTimerCreateOperationCompletionService>
        nativeTimerCreateOperationCompletionService_;

    std::unique_ptr<JobRepository> jobRepository_;
    std::unique_ptr<RecordingRepository> recordingRepository_;
    std::unique_ptr<PublicRecordingIdentityRepository> publicRecordingIdentities_;
    std::shared_ptr<VdrRecordingArtworkService> recordingArtworkService_;
    std::unique_ptr<PublicSearchTimerIdentityRepository> publicSearchTimerIdentities_;
    std::unique_ptr<MetadataRepository> metadataRepository_;
    std::unique_ptr<HumanAccountRepository> humanAccountRepository_;
    std::unique_ptr<FirstAdminBootstrapRepository> firstAdminBootstrapRepository_;
    std::unique_ptr<HumanAccountReadService> humanAccountReadService_;

    std::unique_ptr<JobDashboardService> jobDashboardService_;
    std::unique_ptr<RecordingDashboardService> recordingDashboardService_;
    std::unique_ptr<DashboardFacade> dashboardFacade_;

    std::unique_ptr<DashboardJsonSerializer> dashboardJsonSerializer_;
    std::unique_ptr<DashboardController> dashboardController_;
    std::unique_ptr<JobsController> jobsController_;
    std::unique_ptr<RecordingsController> recordingsController_;
    std::unique_ptr<MetadataController> metadataController_;

    BackendRegistry backendRegistry_;
    std::unique_ptr<BackendRegistryService> backendRegistryService_;
    std::unique_ptr<SecurityIdentityRepository> backendAgentIdentityRepository_;
    std::unique_ptr<SecurityIdentityProvisioningRepository> backendAgentProvisioningRepository_;
    std::unique_ptr<CredentialVerifierRepository> backendAgentCredentialVerifierRepository_;
    std::unique_ptr<AccountabilityEventRepository> backendAgentAccountabilityRepository_;
    std::unique_ptr<BackendAgentRepository> backendAgentRepository_;
    // Read-only counterparts for the HTTP Basic authentication path only.
    std::unique_ptr<BackendAgentRepository> backendAgentAuthReadRepository_;
    std::unique_ptr<BackendAgentRepository> backendAgentHeartbeatRepository_;
    std::unique_ptr<AccountabilityEventRepository> backendAgentHeartbeatAccountabilityRepository_;
    std::unique_ptr<CredentialVerifierRepository> backendAgentAuthReadVerifierRepository_;
    std::unique_ptr<SecurityIdentityRepository> backendAgentAuthReadIdentityRepository_;
    std::unique_ptr<BackendAgentCommandRepository> backendAgentCommandRepository_;
    std::unique_ptr<BackendAgentCommandRepository> backendAgentCommandPollRepository_;
    std::unique_ptr<BackendAgentCommandReservationRepository>
        backendAgentCommandReservationRepository_;
    std::unique_ptr<vdrsuite::agent::BackendAgentNativeTimerCreateReservationService>
        backendAgentNativeTimerCreateReservationService_;
    std::unique_ptr<vdrsuite::agent::BackendAgentNativeTimerCreateActivationService>
        backendAgentNativeTimerCreateActivationService_;
    std::unique_ptr<BackendAgentLifecycleService> backendAgentLifecycleService_;
    std::unique_ptr<EmbeddedBackendLifecycleService> embeddedBackendLifecycleService_;
    std::unique_ptr<BackendAgentCommandDeliveryService> backendAgentCommandDeliveryService_;
    std::unique_ptr<SecurityPermissionGrantRepository> mediaImportGrantRepository_;
    std::unique_ptr<vdrsuite::addons::AddonActivationIntentRepository>
        mediaImportActivationIntents_;
    std::unique_ptr<vdrsuite::addons::MediaImportOperationFence> mediaImportOperationFence_;
    std::unique_ptr<vdrsuite::addons::MediaShrinkOperationFence> mediaShrinkOperationFence_;
    std::unique_ptr<BackendAgentMediaImportCatalog> mediaImportCatalog_;
    std::unique_ptr<BackendAccessPolicy> backendAccessPolicy_;
    std::unique_ptr<BackendRegistryJsonSerializer> backendRegistryJsonSerializer_;
    std::unique_ptr<BackendRegistryController> backendRegistryController_;
    VdrConfig vdrConfig_;
    std::vector<std::unique_ptr<BackendRuntimeContext>> backendRuntimeContexts_;
    std::unique_ptr<BackendPollingCoordinator> backendPollingCoordinator_;
    bool providerPollingAsync_ = false;
    std::unique_ptr<SearchTimerPreviewEpgCache> searchTimerPreviewEpgCache_;
    std::unique_ptr<SearchTimerPreviewEpgCacheRefreshServiceRegistry> searchTimerPreviewEpgCacheRefreshServiceRegistry_;
    std::unique_ptr<SearchTimerPreviewEpgCacheRefreshController> searchTimerPreviewEpgCacheRefreshController_;
    std::unique_ptr<EpgEventRepository> epgEventRepository_;
    std::unique_ptr<EpgArtworkRepository> epgArtworkRepository_;
    std::unique_ptr<EpgArtworkPublicJsonSerializer> epgArtworkPublicJsonSerializer_;
    std::unique_ptr<VdrRecordingCacheRepository> vdrRecordingCacheRepository_;
    std::unique_ptr<EpgCacheServiceRegistry> epgCacheServiceRegistry_;
    std::unique_ptr<EpgCacheController> epgCacheController_;
    std::unique_ptr<SnapshotCache> snapshotCache_;
    std::unique_ptr<SnapshotCacheService> snapshotCacheService_;
    std::unique_ptr<SnapshotAccessService> snapshotAccessService_;
    std::unique_ptr<VdrSnapshotReadService> vdrSnapshotReadService_;
    std::unique_ptr<VdrSnapshotReadJsonSerializer> vdrSnapshotReadJsonSerializer_;
    std::unique_ptr<SnapshotChangeFeed> snapshotChangeFeed_;
    std::unique_ptr<SnapshotChangeFeedService> snapshotChangeFeedService_;
    std::unique_ptr<SnapshotChangeFeedJsonSerializer> snapshotChangeFeedJsonSerializer_;
    std::unique_ptr<SnapshotChangeFeedController> snapshotChangeFeedController_;
    std::shared_ptr<DeviceLiveEventHub> deviceLiveEventHub_;
    std::unique_ptr<SseLiveTransport> liveTransport_;
    std::unique_ptr<LiveTransportService> liveTransportService_;
    std::unique_ptr<LiveTransportController> liveTransportController_;
    std::unique_ptr<VdrOverviewService> vdrOverviewService_;
    std::unique_ptr<VdrOverviewJsonSerializer> vdrOverviewJsonSerializer_;
    std::unique_ptr<VdrController> vdrController_;
    std::unique_ptr<VdrRecordingQueryService> vdrRecordingQueryService_;
    std::unique_ptr<VdrRecordingQueryResultJsonSerializer> vdrRecordingQueryResultJsonSerializer_;
    std::unique_ptr<VdrRecordingQueryController> vdrRecordingQueryController_;
    std::unique_ptr<VdrRecordingFolderController> vdrRecordingFolderController_;
    std::unique_ptr<VdrCapabilitySet> capabilitySet_;
    std::unique_ptr<ICapabilityResolver> capabilityResolver_;
    std::unique_ptr<CapabilityReportBuilder> capabilityReportBuilder_;
    std::unique_ptr<CapabilityReportService> capabilityReportService_;
    std::unique_ptr<CapabilityReportJsonSerializer> capabilityReportJsonSerializer_;
    std::unique_ptr<CapabilityController> capabilityController_;
    std::unique_ptr<EpgSearchNativeFuzzyCapabilityRepository> epgSearchNativeFuzzyCapabilityRepository_;
    std::unique_ptr<EpgSearchNativeFuzzyCapabilityDetector> epgSearchNativeFuzzyCapabilityDetector_;
    std::unique_ptr<EpgSearchNativeFuzzyCapabilityFreshnessPolicy> epgSearchNativeFuzzyCapabilityFreshnessPolicy_;
    std::unique_ptr<EpgSearchNativeFuzzyStartupRestoreService> epgSearchNativeFuzzyStartupRestoreService_;
    std::unique_ptr<EpgSearchNativeFuzzyStaleProbeAdministrationService> epgSearchNativeFuzzyStaleProbeAdministrationService_;
    std::unique_ptr<EpgSearchNativeFuzzyStaleProbeAdministrationController> epgSearchNativeFuzzyStaleProbeAdministrationController_;
    std::unique_ptr<EpgSearchNativeFuzzyOperatorRefreshService> epgSearchNativeFuzzyOperatorRefreshService_;
    std::unique_ptr<EpgSearchNativeFuzzyOperatorRefreshController> epgSearchNativeFuzzyOperatorRefreshController_;
    std::unique_ptr<EpgQueryService> epgQueryService_;
    std::unique_ptr<EpgSearchService> epgSearchService_;
    std::unique_ptr<EpgSearchResultJsonSerializer> epgSearchResultJsonSerializer_;
    std::unique_ptr<EpgController> epgController_;
    std::unique_ptr<SearchTimerService> searchTimerService_;
    std::unique_ptr<SearchTimerResultJsonSerializer> searchTimerResultJsonSerializer_;
    std::unique_ptr<SearchTimerController> searchTimerController_;
    std::unique_ptr<ISearchTimerDiscoveryProvider> searchTimerDiscoveryProvider_;
    std::unique_ptr<SearchTimerDiscoveryService> searchTimerDiscoveryService_;
    std::unique_ptr<SearchTimerDiscoveryJsonSerializer> searchTimerDiscoveryJsonSerializer_;
    std::unique_ptr<SearchTimerDiscoveryController> searchTimerDiscoveryController_;
    std::unique_ptr<SearchTimerAutomationReadOnlyService> searchTimerAutomationReadOnlyService_;
    std::unique_ptr<SearchTimerAutomationDryRunResultJsonSerializer> searchTimerAutomationDryRunResultJsonSerializer_;
    std::unique_ptr<SearchTimerAutomationPreviewController> searchTimerAutomationPreviewController_;
    std::unique_ptr<SearchTimerCreateService> searchTimerCreateService_;
    std::unique_ptr<SearchTimerCreateResultJsonSerializer> searchTimerCreateResultJsonSerializer_;
    std::unique_ptr<SearchTimerCreateRequestParser> searchTimerCreateRequestParser_;
    std::unique_ptr<SearchTimerUpdateService> searchTimerUpdateService_;
    std::unique_ptr<SearchTimerUpdateResultJsonSerializer> searchTimerUpdateResultJsonSerializer_;
    std::unique_ptr<SearchTimerUpdateRequestParser> searchTimerUpdateRequestParser_;
    std::unique_ptr<SearchTimerDeleteService> searchTimerDeleteService_;
    std::unique_ptr<SearchTimerDeleteResultJsonSerializer> searchTimerDeleteResultJsonSerializer_;
    std::unique_ptr<SearchTimerDeleteRequestParser> searchTimerDeleteRequestParser_;
    std::unique_ptr<RestfulApiSearchTimerCommandExecutor> searchTimerCommandExecutor_;
    std::unique_ptr<SearchTimerRuntimeMutationPolicyExecutor> searchTimerRuntimeMutationPolicyExecutor_;
    std::unique_ptr<PersonResolutionJsonSerializer> personResolutionJsonSerializer_;
    std::unique_ptr<PersonSearchService> personSearchService_;
    std::unique_ptr<PersonQueryResultJsonSerializer> personQueryResultJsonSerializer_;
    std::unique_ptr<PersonController> personController_;
    std::unique_ptr<RecordingPersonSearchService> recordingPersonSearchService_;
    std::unique_ptr<RecordingPersonSearchResultJsonSerializer> recordingPersonSearchResultJsonSerializer_;
    std::unique_ptr<RecordingPersonSearchController> recordingPersonSearchController_;

    std::unique_ptr<RecordingActionValidationService> recordingActionValidationService_;
    std::unique_ptr<RecordingActionValidationResultJsonSerializer> recordingActionValidationResultJsonSerializer_;
    std::unique_ptr<RecordingActionValidationRequestParser> recordingActionValidationRequestParser_;
    std::unique_ptr<RecordingActionValidationController> recordingActionValidationController_;
    std::unique_ptr<RecordingActionExecutionService> recordingActionExecutionService_;
    std::unique_ptr<RecordingActionExecutionResultJsonSerializer> recordingActionExecutionResultJsonSerializer_;
    std::unique_ptr<RecordingActionBackendExecutorAdapterRegistry> recordingActionBackendExecutorAdapterRegistry_;
    std::unique_ptr<RecordingActionExecutionController> recordingActionExecutionController_;
    std::unique_ptr<RecordingActionRequestPreviewService> recordingActionRequestPreviewService_;
    std::unique_ptr<RecordingActionRequestPreviewResultJsonSerializer> recordingActionRequestPreviewResultJsonSerializer_;
    std::unique_ptr<RecordingActionPreviewController> recordingActionPreviewController_;

    std::unique_ptr<VdrTimerActionService> vdrTimerActionService_;
    std::unique_ptr<VdrTimerActionExecutionService> vdrTimerActionExecutionService_;
    std::unique_ptr<VdrTimerActionResultJsonSerializer> vdrTimerActionResultJsonSerializer_;
    std::unique_ptr<VdrTimerActionRequestParser> vdrTimerActionRequestParser_;
    std::unique_ptr<VdrTimerActionExecutorAdapterRegistry> vdrTimerActionExecutorAdapterRegistry_;
    std::unique_ptr<VdrTimerActionController> vdrTimerActionController_;

    std::unique_ptr<VdrChannelMoveExecutionService> vdrChannelMoveExecutionService_;
    std::unique_ptr<VdrChannelMoveResultJsonSerializer> vdrChannelMoveResultJsonSerializer_;
    std::unique_ptr<VdrChannelMoveRequestParser> vdrChannelMoveRequestParser_;
    std::unique_ptr<VdrChannelMoveExecutorAdapterRegistry> vdrChannelMoveExecutorAdapterRegistry_;
    std::unique_ptr<VdrChannelMoveController> vdrChannelMoveController_;

    std::unique_ptr<RuntimeDiagnosticsJsonSerializer> runtimeDiagnosticsJsonSerializer_;
    std::unique_ptr<RuntimeDiagnosticsController> runtimeDiagnosticsController_;

    std::unique_ptr<ApiRouter> apiRouter_;
    std::unique_ptr<IHttpServer> httpServer_;
    MusicMediaSessionRuntime* musicMediaSessionRuntime_ = nullptr;
    MediaByteSessionRuntime* mediaByteSessionRuntime_ = nullptr;
    LiveMediaSessionController* liveMediaSessionController_ = nullptr;
    std::unique_ptr<SimpleHttpListener> httpListener_;
    std::unique_ptr<DaemonMediaCheckRuntime> mediaCheckRuntime_;
    std::unique_ptr<DaemonMediaShrinkPlanRuntime> mediaShrinkPlanRuntime_;
    std::unique_ptr<vdrsuite::iptv::IptvNativeRelay> iptvNativeRelay_;
    std::unique_ptr<vdrsuite::iptv::IptvRefreshOperationRuntime> iptvRefreshOperations_;
    std::unique_ptr<vdrsuite::iptv::IptvVodAcquisitionRuntime> iptvVodAcquisition_;

    static std::atomic<bool> shutdownRequested_;
};
