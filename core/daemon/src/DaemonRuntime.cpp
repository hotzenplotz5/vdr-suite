#include "DaemonRuntime.h"

#include "ContinueWatchingApiRuntime.h"
#include "DaemonRuntimeRecordingEditing.h"
#include "DaemonHbbtvRuntime.h"
#include "DaemonLegacyOsdRuntime.h"
#include "DaemonTeletextRuntime.h"
#include "GenreBrowserApiRuntime.h"
#include "EpgMetadataMaterializationQueue.h"
#include "GlobalSearchApiRuntime.h"
#include "LiveRemoteApiRuntime.h"
#include "RecordingMediaHttpRuntime.h"
#include "PublicApiRuntime.h"
#include "SeriesArtworkSettingsApiRuntime.h"

#include <chrono>
#include <exception>
#include <iostream>
#include <string>

std::atomic<bool> DaemonRuntime::shutdownRequested_(false);

DaemonRuntime::DaemonRuntime()
    : initialized_(false),
      externalVdrChangeHint_(false),
      epgCacheWarmupStopRequested_(false),
      epgCacheDirtyHint_(false),
      recordingCacheWarmupStopRequested_(false),
      recordingPresentationChangeQueue_([this] { recordingCompletionWakeup_.notify(); })
{
}

int DaemonRuntime::run()
{
    if (!initialized_) {
        std::cerr << "vdr-suite-daemon runtime not initialized" << std::endl;
        return 1;
    }
    if (!httpServer_ || !apiRouter_ || !vdrRecordingQueryService_ || !vdrRecordingCacheRepository_) {
        std::cerr << "HTTP/API runtime unavailable for Media Gateway" << std::endl;
        return 1;
    }
    if (!backendRegistryService_ || !vdrSnapshotReadService_ ||
        !embeddedBackendLifecycleService_ ||
        !backendAgentLifecycleService_ ||
        !configureDaemonTeletextRuntime(
            database_,
            *backendRegistryService_,
            *vdrSnapshotReadService_,
            *embeddedBackendLifecycleService_,
            *backendAgentLifecycleService_,
            backendRuntimeContexts_)) {
        std::cerr << "Teletext control-plane runtime unavailable" << std::endl;
        return 1;
    }
    if (!backendRegistryService_ || !vdrSnapshotReadService_ ||
        !embeddedBackendLifecycleService_ ||
        !backendAgentLifecycleService_ ||
        !configureDaemonHbbtvRuntime(
            database_,
            config_.databasePath(),
            *backendRegistryService_,
            *vdrSnapshotReadService_,
            *embeddedBackendLifecycleService_,
            *backendAgentLifecycleService_,
            backendRuntimeContexts_)) {
        std::cerr << "HbbTV discovery control-plane runtime unavailable" << std::endl;
        return 1;
    }
    if (!backendAgentLifecycleService_ ||
        !backendAgentIdentityRepository_ ||
        !backendAgentRepository_ ||
        !backendAgentCommandRepository_ ||
        !backendAgentCommandDeliveryService_ ||
        !backendRegistryService_ ||
        !backendAccessPolicy_ ||
        !configureDaemonLegacyOsdRuntime(
            database_,
            *backendAgentIdentityRepository_,
            *backendAgentLifecycleService_,
            *backendAgentRepository_,
            *backendAgentCommandRepository_,
            *backendAgentCommandDeliveryService_,
            *backendRegistryService_,
            *backendAccessPolicy_)) {
        std::cerr
            << "Legacy OSD view-session runtime unavailable"
            << std::endl;
        return 1;
    }
    if (!ContinueWatchingApiRuntime::instance().configure(
            database_,
            *vdrRecordingCacheRepository_,
            [this](const std::string& backendId, const std::string& nativeId)
            {
                if (!publicRecordingIdentities_) return std::string{};
                return publicRecordingIdentities_->resolveOrCreate(backendId, nativeId)
                    .value_or(std::string{});
            },
            [this](const VdrRecording& recording, const ManualRecordingMetadataAssignment& manual)
            {
                return resolveContinueWatchingPreferredArtwork(recording, manual);
            })) {
        std::cerr << "Continue Watching runtime unavailable" << std::endl;
        return 1;
    }
    if (!backendRegistryService_ || !backendAccessPolicy_ || !backendAgentRepository_ ||
        !backendAgentCommandRepository_ ||
        !configureDaemonRecordingEditingRuntime(*vdrRecordingCacheRepository_, backendRuntimeContexts_,
            *backendRegistryService_, *backendAccessPolicy_, *backendAgentRepository_,
            *backendAgentCommandRepository_,
            [this] { recordingCompletionWakeup_.notify(); })) {
        std::cerr << "Recording editing runtime unavailable" << std::endl; return 1;
    }
    // Recover finished, already durably recorded HEVC stages without a
    // browser GET and without blocking the HTTP/Agent control-plane thread.
    mediaShrinkRecoveryStopRequested_.store(false);
    mediaShrinkRecoveryThread_ = std::thread([this]() {
        runMediaShrinkRecoveryWorker();
    });
    const auto stopMediaShrinkRecovery = [this] {
        {
            std::lock_guard<std::mutex> lock(mediaShrinkRecoveryWaitMutex_);
            mediaShrinkRecoveryStopRequested_.store(true);
        }
        mediaShrinkRecoveryChanged_.notify_all();
        if (mediaShrinkRecoveryThread_.joinable())
            mediaShrinkRecoveryThread_.join();
    };

    auto lastVdrPoll = std::chrono::steady_clock::now();
    auto lastMediaImportPoll =
        std::chrono::steady_clock::now() - std::chrono::minutes(1);
    auto lastDurableBatchProgress =
        std::chrono::steady_clock::now() - std::chrono::seconds(3);
    int runtimeExit = 1;
    providerPollingAsync_ = true;
    try {
    runtimeExit = runRecordingMediaHttpRuntime(
        database_,
        *apiRouter_,
        *vdrRecordingQueryService_,
        httpServer_,
        httpListener_,
        config_.httpListenHost(),
        config_.httpListenPort(),
        []() {
            return shutdownRequested_.load();
        },
        [this, lastVdrPoll, lastMediaImportPoll,
         lastDurableBatchProgress]() mutable {
            // The serial HTTP owner must identify slow completion work even
            // when the optional verbose Core performance trace is disabled.
            auto phaseStarted = std::chrono::steady_clock::now();
            const auto reportPhase = [&phaseStarted](const char* phase) {
                const auto finished = std::chrono::steady_clock::now();
                const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                    finished - phaseStarted).count();
                if (ms >= 250)
                    std::cerr << ("CORE_TICK_STALL phase=" + std::string(phase) +
                        " duration_ms=" + std::to_string(ms) + "\n");
                phaseStarted = finished;
            };
            publishCompletedRecordingRefreshes();
            reportPhase("recording_refresh_publish");
            publishCompletedEpgMetadata();
            reportPhase("epg_metadata_publish");
            publishRecordingPresentationChanges();
            reportPhase("recording_presentation_publish");
            // The serial owner allocates all SnapshotChangeFeed sequences.
            const bool feedReady = snapshotChangeFeed_ && snapshotChangeFeedService_ &&
                liveTransportService_ && snapshotCacheService_;
            const auto publishChanges = [this, feedReady](const auto& backends, VdrChangeType type) {
                if (!feedReady) return;
                for (const auto& backendId : backends) {
                    snapshotChangeFeedService_->appendChanges(
                        *snapshotChangeFeed_, snapshotCacheService_->generation(),
                        {VdrChangeEvent(type)}, backendId);
                    liveTransportService_->publishChangeFeedEntry(snapshotChangeFeed_->entries().back());
                }
            };
            if (feedReady)
                publishChanges(EpgMetadataMaterializationQueue::instance().takeCompletedBackends(),
                    VdrChangeType::EpgMetadataChanged);
            // Progress invalidates backend-scoped views; clients read their own actor state.
            publishChanges(ContinueWatchingApiRuntime::instance().takePendingProgressBackends(),
                VdrChangeType::ContinueWatchingChanged);
            reportPhase("metadata_history_change_publish");
            publishMediaImportChanges();
            reportPhase("media_import_change_publish");
            if (mediaCheckRuntime_ && feedReady)
                publishChanges(mediaCheckRuntime_->takeCompletedBackends(), VdrChangeType::MediaCheckCompleted);
            reportPhase("media_check_change_publish");
            const auto now = std::chrono::steady_clock::now();
            // Core owns continuation of already-confirmed, durably reserved
            // per-source imports. No browser/SSE connection drives dispatch.
            // This uses the existing daemon lifecycle tick, not a new worker.
            if (now - lastDurableBatchProgress >= std::chrono::seconds(2)) {
                lastDurableBatchProgress = now;
                try { progressDurableMediaImportBatches(); }
                catch (...) {
                    std::cerr << "Durable Media Import batch progression failed"
                              << std::endl;
                }
                reportPhase("media_import_batch_progress");
                try { progressDurableMediaShrinkAutoPublish(); }
                catch (...) {
                    std::cerr << "Durable HEVC auto-publication progression failed"
                              << std::endl;
                }
                reportPhase("hevc_auto_publish");
            }
            if (now - lastMediaImportPoll >= std::chrono::minutes(1)) {
                lastMediaImportPoll = now;
                try {
                    pollScheduledMediaImport();
                } catch (...) {
                    // A failed optional automation can never terminate the
                    // daemon's HTTP / recording service.
                    std::cerr << "Media Import automation failed closed"
                              << std::endl;
                }
                reportPhase("scheduled_media_import");
            }
            publishPendingHbbtvPresentationChanges();
            reportPhase("hbbtv_publish");
            publishPendingMusicChanges();
            reportPhase("music_publish");
            publishPendingSuiteBridgeRecordingHints();
            reportPhase("suitebridge_hint_publish");
            // Every completion wake drains on the serial owner, independently
            // of the five-second maintenance/provider scheduling cadence.
            publishCompletedVdrPolls();
            reportPhase("provider_completion_publish");
            const bool externalHint = externalVdrChangeHint_.exchange(false);

            if (!externalHint &&
                std::chrono::duration_cast<std::chrono::seconds>(
                    now - lastVdrPoll).count() < 5) {
                return;
            }

            lastVdrPoll = now;
            pollVdrAndUpdateChangeFeed();
            reportPhase("vdr_poll");
        }, recordingCompletionWakeup_,
        [this](const std::string& backendId) {
            if (!snapshotChangeFeed_ || !snapshotChangeFeedService_ ||
                !liveTransportService_ || !snapshotCacheService_) return;
            snapshotChangeFeedService_->appendChanges(
                *snapshotChangeFeed_,
                snapshotCacheService_->generation(),
                {VdrChangeEvent(VdrChangeType::RecordingIndexChanged)},
                backendId);
            liveTransportService_->publishChangeFeedEntry(
                snapshotChangeFeed_->entries().back());
        }, musicMediaSessionRuntime_, deviceLiveEventHub_,
        [this](const auto& evidence) { return consumeNativeReplayEvidence(evidence); });
    } catch (...) {
        stopProviderPolling();
        stopMediaShrinkRecovery();
        throw;
    }
    stopProviderPolling();
    stopMediaShrinkRecovery();
    return runtimeExit;
}
