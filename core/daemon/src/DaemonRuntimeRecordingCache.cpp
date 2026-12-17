#include "DaemonRuntime.h"

#include "DaemonCacheRefreshExecutionGate.h"
#include "RecordingInventoryCompleteness.h"
#include "GenreBrowserApiRuntime.h"
#include "VdrRecordingCacheRepository.h"
#include "VdrRecordingDuration.h"
#include "VdrRecordingArtworkIdentity.h"
#include "VdrRecordingArtworkService.h"
#include "ArtworkPreviewCache.h"
#include "MediaShrinkAgentCommand.h"
#include "MediaImport.h"
#include "MediaImportRecordingEvidence.h"
#include "MediaToolsAgentExecutor.h"
#include <filesystem>
#include <fstream>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <exception>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

namespace
{
std::int64_t recordingMetadataEpochSeconds()
{
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

// MT.META6: consume the already-committed import snapshot on the EXISTING
// VDR cache refresh, AFTER the normal readback established Core success.
// This is not a worker, a second scraper, or another media operation.
// A missing/failed metadata assignment never rolls back a verified recording.
bool assignFrozenMetadataAfterImport(
    const std::string& backendId,
    const std::vector<VdrRecording>& recordings,
    vdrsuite::operations::MutationOperationRepository& operations,
    BackendAgentCommandRepository& commands,
    MetadataRepository& metadata,
    const std::string& nativeVideoRoot,
    bool& nativeInfoChanged)
{
    using State = vdrsuite::operations::MutationOperationState;
    const auto succeeded = operations.listByActionFamilyAndStates(
        "media.import", {State::succeeded}, 256);
    if (!succeeded.ok()) return false;
    // The path digest is a pure function of the exact string. Reuse it only
    // within this inventory pass, including digests of canonical path strings.
    // Keep filesystem canonicalization itself fresh and all existing proof,
    // ambiguity and native writer checks unchanged.
    std::map<std::string, std::string> pathEvidence;
    const auto evidenceFor = [&pathEvidence](const std::string& path)
        -> const std::string& {
        const auto found = pathEvidence.find(path);
        if (found != pathEvidence.end()) return found->second;
        return pathEvidence.emplace(
            path, vdrsuite::mediatools::recordingPathEvidence(path)).first->second;
    };
    bool changed = false;
    for (const auto& op : succeeded.operations) {
        if (op.backendId != backendId || op.resourceType != "MediaImportSource")
            continue;
        const auto assignment = commands.findAssignmentForOperation(
            backendId, op.operationId,
            vdrsuite::mediatools::kMediaImportCommandType);
        if (!assignment || assignment->operationId != op.operationId ||
            assignment->backendGeneration != op.backendGeneration ||
            assignment->backendId != backendId ||
            assignment->commandType != vdrsuite::mediatools::kMediaImportCommandType)
            continue;
        const std::string frozen =
            vdrsuite::mediatools::mediaImportSelectionMetadata(
                assignment->payload);
        if (frozen.compare(0, 3, "v2|") != 0) continue;
        vdrsuite::mediatools::ImportConfirmedMetadata selected;
        if (!vdrsuite::mediatools::parseFrozenImportMetadata(frozen, selected) ||
            selected.externalId.empty())
            continue;
        const auto result = commands.resultForCommand(assignment->commandId);
        std::string proof, sourceProof;
        if (!result || result->commandId != assignment->commandId ||
            result->backendId != backendId ||
            result->backendGeneration != op.backendGeneration ||
            result->requestFingerprint != assignment->requestFingerprint ||
            result->claimEpoch != assignment->claimEpoch ||
            result->dispatchState != "accepted_by_executor" ||
            !vdrsuite::mediatools::parseMediaImportResultEvidence(
                result->resultEvidence, proof, sourceProof))
            continue;

        // Match the *proven* native .rec, not a browser-supplied folder,
        // a fuzzy filename, or "latest recording". Providers may report
        // a configured VDR video-root alias rather than its physical path.
        const VdrRecording* matched = nullptr;
        bool ambiguous = false;
        for (const auto& rec : recordings) {
            if (rec.backendId != backendId || rec.backendNativeId.empty() ||
                rec.title.empty() || rec.id.empty())
                continue;
            bool same = evidenceFor(rec.backendNativeId) == proof ||
                evidenceFor(rec.path) == proof;
            if (!same) {
                const std::filesystem::path native(rec.backendNativeId);
                if (native.is_absolute() && native.extension() == ".rec" &&
                    native.lexically_normal() == native) {
                    std::error_code error;
                    const auto canonical =
                        std::filesystem::canonical(native, error);
                    same = !error &&
                        evidenceFor(canonical.string()) == proof;
                }
            }
            if (!same) continue;
            if (matched != nullptr) {
                ambiguous = true;
                break;
            }
            matched = &rec;
        }
        if (ambiguous || matched == nullptr) continue;

        // Respect an already selected manual choice. When it matches the
        // immutable import snapshot exactly, its native info may still need
        // repair after an older daemon crash or installation.
        const auto existing = metadata.getManualRecordingMetadataReadOnly(
            backendId, matched->backendNativeId, false);
        if (existing.found &&
            (existing.providerId != "tmdb" ||
             existing.externalNamespace != selected.externalNamespace ||
             existing.externalId != selected.externalId ||
             existing.mediaType != selected.mediaType ||
             existing.title != selected.title ||
             existing.seasonNumber != selected.seasonNumber ||
             existing.episodeNumber != selected.episodeNumber))
            continue;

        ManualRecordingMetadataSelection selection;
        selection.backendId = backendId;
        selection.resourceKey = matched->backendNativeId;
        selection.providerId = "tmdb";
        selection.externalNamespace = selected.externalNamespace;
        selection.externalId = selected.externalId;
        selection.mediaType = selected.mediaType;
        selection.title = selected.title;
        selection.overview = selected.overview;
        selection.posterReference = selected.posterReference;
        selection.seasonNumber = selected.seasonNumber;
        selection.episodeNumber = selected.episodeNumber;
        selection.actorRef = op.actorId;
        ManualRecordingMetadataAssignment saved = existing;
        if (!existing.found)
        {
            if (metadata.assignManualRecordingMetadata(selection, saved)) {
                changed = true;
                std::cout << "Media Import TMDb assignment saved: backend="
                          << backendId << ", operation=" << op.operationId
                          << ", nativeId=" << matched->backendNativeId
                          << std::endl;
            } else {
                // Poster unavailability must not undo a successful video import.
                std::cerr << "Media Import TMDb assignment pending: backend="
                          << backendId << ", operation=" << op.operationId
                          << std::endl;
                continue;
            }
        }

        // This is the original, already-confirmed TMDb result. Do not issue
        // another search or depend on the browser's metadata/assign request.
        if (!nativeVideoRoot.empty() && saved.found)
        {
            try {
                const bool updated =
                    vdrsuite::mediatools::updateConfirmedNativeVdrInfo(
                        nativeVideoRoot, matched->backendNativeId, selected);
                if (updated) {
                    nativeInfoChanged = true;
                    changed = true;
                    std::cout << "Media Import frozen native info corrected: backend="
                              << backendId << ", operation=" << op.operationId
                              << std::endl;
                }
            } catch (const std::exception& error) {
                std::cerr << "Media Import frozen native info pending: "
                          << error.what() << std::endl;
            }
        }
    }
    return changed;
}

// Legacy imports did not freeze the series title. Their exact selected TMDb
// episode/movie fields are already persistent, however. Apply those fields
// to the original importer-owned info and leave T intact for episodes until
// an actual series title is available; never guess one from the filename.
// This is the same private atomic writer as the existing metadata/assign flow.
bool repairSelectedLegacyImportInfo(
    const std::string& backendId,
    const std::vector<VdrRecording>& recordings,
    MetadataRepository& metadata,
    const std::string& nativeVideoRoot)
{
    if (nativeVideoRoot.empty()) return false;
    // Fetch only the selected assignments once rather than opening every
    // native info file on a backend with thousands of recordings.
    const auto selectedAssignments =
        metadata.getManualRecordingMetadataForBackend(backendId, false);
    if (selectedAssignments.empty()) return false;
    bool changed = false;
    for (const auto& rec : recordings)
    {
        if (rec.backendId != backendId || rec.backendNativeId.empty() ||
            rec.id.empty())
            continue;
        const auto found = selectedAssignments.find(rec.backendNativeId);
        if (found == selectedAssignments.end()) continue;
        const auto& assigned = found->second;
        if (!assigned.found || assigned.providerId != "tmdb" ||
            (assigned.mediaType != "episode" &&
             assigned.mediaType != "movie") ||
            assigned.title.empty())
            continue;

        // Only the exact previous Media Tools import marker authorizes this
        // legacy correction. Other VDR recordings are not touched.
        std::ifstream info(std::filesystem::path(rec.backendNativeId) / "info");
        if (!info) continue;
        bool legacyImport = false;
        std::string line;
        while (std::getline(info, line))
        {
            if (line == "S Imported via VDR-Suite Media Tools" ||
                line == "S Imported via VDR-Suite Media Tools\r")
            {
                legacyImport = true;
                break;
            }
        }
        if (!legacyImport) continue;

        vdrsuite::mediatools::ImportConfirmedMetadata confirmed;
        confirmed.mediaType = assigned.mediaType;
        confirmed.title = assigned.title;
        confirmed.overview = assigned.overview;
        confirmed.seasonNumber = assigned.seasonNumber;
        confirmed.episodeNumber = assigned.episodeNumber;

        try {
            if (vdrsuite::mediatools::updateConfirmedNativeVdrInfo(
                    nativeVideoRoot, rec.backendNativeId, confirmed))
            {
                changed = true;
                std::cout << "Media Import selected legacy info corrected: backend="
                          << backendId << ", nativeId=" << rec.backendNativeId
                          << std::endl;
            }
        } catch (const std::exception& error) {
            std::cerr << "Media Import selected legacy info pending: "
                      << error.what() << std::endl;
        }
    }
    return changed;
}

bool recordingMetadataCapabilityAvailable(
    const BackendRuntimeContext& context)
{
    if (!context.suiteBridgeAgentRuntime) {
        return false;
    }

    const vdrsuite::agent::SuiteBridgeEmbeddedAgentHealth health =
        context.suiteBridgeAgentRuntime->health();

    return health.running &&
        health.observation.hasDiscovery &&
        health.observation.discovery.capabilityAvailable(
            "recording-metadata");
}

bool runRecordingMetadataEnrichment(
    BackendRuntimeContext& context,
    DaemonCacheRefreshExecutionGate::Lease& refreshLease,
    const std::vector<VdrRecording>& recordings,
    std::atomic<bool>& stopRequested,
    const std::string& reason,
    std::vector<std::string>* committedRecordingNativeIds = nullptr)
{
    if (!context.recordingMetadataEnrichmentService) {
        return false;
    }

    const std::int64_t now = recordingMetadataEpochSeconds();

    const std::size_t queued =
        context.recordingMetadataEnrichmentService->reconcileInventory(
            recordings,
            now);

    if (stopRequested.load() || queued == 0) {
        return false;
    }

    if (!recordingMetadataCapabilityAvailable(context)) {
        if (reason != "periodic") {
            std::cout
                << "Recording metadata enrichment deferred: reason="
                << reason
                << ", backend="
                << context.backendId
                << ", queued="
                << queued
                << ", capability=unavailable"
                << std::endl;
        }

        return false;
    }

    const VdrRecordingNativeMetadataEnrichmentStatus before =
        context.recordingMetadataEnrichmentService->status();

    const int processed =
        context.recordingMetadataEnrichmentService->processBatch(
            now, 0, committedRecordingNativeIds,
            [&](const auto& resolve) {
                return DaemonCacheRefreshExecutionGate::runOutsideLease(
                    refreshLease, resolve);
            });

    const VdrRecordingNativeMetadataEnrichmentStatus status =
        context.recordingMetadataEnrichmentService->status();

    const bool presentationChanged =
        status.resolvedFound > before.resolvedFound ||
        status.resolvedNotFound > before.resolvedNotFound;

    std::cout
        << "Recording metadata enrichment finished: reason="
        << reason
        << ", backend="
        << context.backendId
        << ", queued="
        << queued
        << ", processed="
        << processed
        << ", remaining="
        << status.queuedCount
        << ", presentationChanged="
        << (presentationChanged ? "true" : "false")
        << std::endl;

    return presentationChanged;
}
}

void DaemonRuntime::startRecordingCacheWarmupWorker()
{
    if (recordingCacheWarmupThread_.joinable()) {
        return;
    }

    recordingCacheWarmupStopRequested_.store(false);

    if (vdrRecordingCacheRepository_) {
        for (const auto& backendRuntimeContext : backendRuntimeContexts_) {
            if (!backendRuntimeContext) {
                continue;
            }

            const auto startedAt =
                std::chrono::steady_clock::now();

            const bool warmed =
                vdrRecordingCacheRepository_->warmBrowseSnapshotForBackend(
                    backendRuntimeContext->backendId);

            const auto elapsedMilliseconds =
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - startedAt).count();

            std::cout
                << "Recording browse snapshot startup warmup: backend="
                << backendRuntimeContext->backendId
                << ", warmed="
                << (warmed ? "true" : "false")
                << ", elapsedMs="
                << elapsedMilliseconds
                << std::endl;
        }
    }

    recordingCacheWarmupThread_ = std::thread([this]() {
        runRecordingCacheWarmupWorker();
    });
}

void DaemonRuntime::stopRecordingCacheWarmupWorker()
{
    recordingCacheWarmupStopRequested_.store(true);
    recordingCacheRefreshQueue_.notifyStop();

    if (recordingCacheWarmupThread_.joinable()) {
        recordingCacheWarmupThread_.join();
    }
}

void DaemonRuntime::runRecordingCacheWarmupWorker()
{
    try {
        const int initialDelaySeconds = 1;

        std::cout
            << "Recording cache warmup worker scheduled after "
            << initialDelaySeconds
            << " seconds"
            << std::endl;

        const auto waitForStop = [this](int seconds) -> bool {
            for (int elapsed = 0; elapsed < seconds; ++elapsed) {
                if (recordingCacheWarmupStopRequested_.load()) {
                    return true;
                }

                std::this_thread::sleep_for(std::chrono::seconds(1));
            }

            return recordingCacheWarmupStopRequested_.load();
        };

        if (waitForStop(initialDelaySeconds)) {
            return;
        }

        // Best-effort, memory-only scheduling on the existing recording worker.
        // Do not hold the shared cache-refresh lease while converting images.
        // Recent/new recordings win; this is not another inventory authority.
        constexpr std::size_t MaxWarmCandidates = 128;
        constexpr std::size_t InitialPerBackend = 64;
        using WarmCandidate = std::pair<std::string, std::string>;
        std::deque<WarmCandidate> pendingArtwork;
        std::map<std::string, std::set<std::string>> knownInventory;
        ArtworkPreviewCache artworkPreviews;
        const auto enqueueArtwork = [&](const std::string& backend, const std::string& nativeId) {
            if (backend.empty() || nativeId.empty()) return;
            WarmCandidate candidate{backend, nativeId};
            const auto pending = std::find(pendingArtwork.begin(), pendingArtwork.end(), candidate);
            if (pending != pendingArtwork.end()) pendingArtwork.erase(pending);
            pendingArtwork.push_front(std::move(candidate));
            if (pendingArtwork.size() > MaxWarmCandidates) pendingArtwork.pop_back();
        };
        const RecordingArtworkWarmHints scheduleInventory = [&](
            const std::string& backend, const std::vector<VdrRecording>& recordings,
            const std::vector<std::string>& committedMetadataIds) {
            if (recordingCacheWarmupStopRequested_.load()) return;
            const bool initial = knownInventory.find(backend) == knownInventory.end();
            auto& known = knownInventory[backend];
            std::set<std::string> current;
            std::vector<const VdrRecording*> added;
            for (const auto& recording : recordings) {
                if (recording.backendNativeId.empty()) continue;
                current.insert(recording.backendNativeId);
                if (!known.count(recording.backendNativeId)) added.push_back(&recording);
            }
            known = std::move(current);
            std::stable_sort(added.begin(), added.end(), [](const auto* a, const auto* b) {
                return a->startTime > b->startTime;
            });
            const auto limit = std::min(added.size(), initial ? InitialPerBackend : MaxWarmCandidates);
            // push_front reverses insertion order; newest should be processed first.
            for (std::size_t i = limit; i > 0; --i)
                enqueueArtwork(backend, added[i - 1]->backendNativeId);
            // Include metadata that became available in this very refresh.
            for (const auto& nativeId : committedMetadataIds)
                if (known.count(nativeId)) enqueueArtwork(backend, nativeId);
        };
        const auto warmOneArtwork = [&]() {
            if (pendingArtwork.empty() || recordingCacheWarmupStopRequested_.load() ||
                !vdrRecordingFolderController_ || !vdrRecordingCacheRepository_) return;
            const auto candidate = std::move(pendingArtwork.front());
            pendingArtwork.pop_front();
            const auto started = std::chrono::steady_clock::now();
            try {
                VdrRecording recording;
                if (!vdrRecordingCacheRepository_->findByBackendNativeId(
                        candidate.first, candidate.second, recording)) return;
                // The existing internal image reader preserves manual/native
                // metadata precedence, allowed roots, image type and size.
                auto image = vdrRecordingFolderController_->getMetadataImage(
                    candidate.first, candidate.second, "poster", 0);
                bool prepared = false;
                if (image.statusCode == 200) {
                    prepared = artworkPreviews.prewarmHome(image.contentType, image.body);
                } else if (recordingArtworkService_) {
                    const auto* preferred = VdrRecordingArtworkIdentity::preferredArtwork(recording);
                    if (preferred) {
                        const auto local = recordingArtworkService_->loadPath(
                            VdrRecordingArtworkIdentity::publicUrl(recording, *preferred));
                        if (local.found())
                            prepared = artworkPreviews.prewarmHome(local.contentType, local.content);
                    }
                }
                if (prepared) {
                    std::cout << "ARTWORK_PREWARM backend=" << candidate.first
                              << " elapsedMs=" << std::chrono::duration_cast<std::chrono::milliseconds>(
                                     std::chrono::steady_clock::now() - started).count()
                              << std::endl;
                }
            } catch (...) {
                // Optional preview work must not stop inventory or metadata refresh.
                std::cerr << "ARTWORK_PREWARM skipped after optional image error" << std::endl;
            }
        };

        refreshRecordingCacheForAllBackends("startup", "", scheduleInventory);

        auto lastMetadataRefresh = std::chrono::steady_clock::now();
        auto nextMaintenance = lastMetadataRefresh + std::chrono::seconds(1);

        while (!recordingCacheWarmupStopRequested_.load()) {
            // With no queued inventory/retry or artwork work, only the
            // existing metadata refresh deadline requires a wakeup. A new
            // deferred request wakes this idle wait to restore the normal
            // one-second maintenance cadence, not to bypass that cadence.
            const bool idle = pendingArtwork.empty() &&
                !recordingCacheRefreshQueue_.hasPending();
            const bool metadataBacklog = std::any_of(
                backendRuntimeContexts_.begin(), backendRuntimeContexts_.end(),
                [](const auto& context) {
                    return context && !context->recordingInventoryDeferred &&
                        context->recordingMetadataEnrichmentService &&
                        context->recordingMetadataEnrichmentService->status().queuedCount > 0 &&
                        recordingMetadataCapabilityAvailable(*context);
                });
            const auto metadataInterval =
                RecordingCacheRefreshQueue::metadataRefreshInterval(metadataBacklog);
            const auto deadline = idle
                ? lastMetadataRefresh + metadataInterval
                : nextMaintenance;
            recordingCacheRefreshQueue_.waitUntil(
                deadline, recordingCacheWarmupStopRequested_, idle);
            if (recordingCacheWarmupStopRequested_.load()) return;

            const auto metadataNow = std::chrono::steady_clock::now();
            const bool maintenanceDue = metadataNow >= deadline;
            if (idle && !maintenanceDue)
                nextMaintenance = metadataNow + std::chrono::seconds(1);

            const bool metadataDue = maintenanceDue &&
                metadataNow - lastMetadataRefresh >= metadataInterval;

            if (metadataDue && vdrRecordingCacheRepository_) {
                auto refreshLease =
                    DaemonCacheRefreshExecutionGate::acquire();
                if (recordingCacheWarmupStopRequested_.load()) {
                    return;
                }

                for (const auto& backendRuntimeContext :
                     backendRuntimeContexts_) {
                    if (recordingCacheWarmupStopRequested_.load()) {
                        return;
                    }

                    if (!backendRuntimeContext ||
                        backendRuntimeContext->recordingInventoryDeferred ||
                        !backendRuntimeContext
                             ->recordingMetadataEnrichmentService) {
                        continue;
                    }

                    const std::vector<VdrRecording> recordings =
                        vdrRecordingCacheRepository_->findAllForBackend(
                            backendRuntimeContext->backendId);

                    std::vector<std::string> committedMetadataIds;
                    if (runRecordingMetadataEnrichment(
                            *backendRuntimeContext,
                            refreshLease,
                            recordings,
                            recordingCacheWarmupStopRequested_,
                            "periodic", &committedMetadataIds)) {
                        for (const auto& nativeId : committedMetadataIds)
                            recordingPresentationChangeQueue_.request(
                                backendRuntimeContext->backendId, nativeId);
                    }

                    // Committed metadata may make a previously missing cover
                    // available. Schedule its current bytes, not old references.
                    try {
                        for (const auto& nativeId : committedMetadataIds)
                            enqueueArtwork(backendRuntimeContext->backendId, nativeId);
                    } catch (...) {
                        std::cerr << "ARTWORK_PREWARM skipped optional metadata scheduling" << std::endl;
                    }

                    GenreBrowserApiRuntime::instance()
                        .refreshRecordingIndex(
                            backendRuntimeContext->backendId);
                }

            }
            // Pace batches from completion, even when provider I/O was slow.
            // Idle or unavailable providers keep the ordinary maintenance cadence.
            if (metadataDue)
                lastMetadataRefresh = std::chrono::steady_clock::now();

            for (const auto& backendId : recordingCacheRefreshQueue_.takePending(
                     std::chrono::steady_clock::now(), !maintenanceDue)) {
                refreshRecordingCacheForAllBackends(
                    "event-stream-dirty-hint", backendId, scheduleInventory);
            }

            // Fresh hints must not accelerate scheduled readback retries
            // or the existing optional artwork conversion cadence.
            if (maintenanceDue) {
                warmOneArtwork();
                nextMaintenance = std::chrono::steady_clock::now() +
                    std::chrono::seconds(1);
            }
        }
    }
    catch (const std::exception& error) {
        std::cerr
            << "Recording cache warmup worker stopped after exception: "
            << error.what()
            << std::endl;
    }
    catch (...) {
        std::cerr
            << "Recording cache warmup worker stopped after unknown exception"
            << std::endl;
    }
}

void DaemonRuntime::refreshRecordingCacheForAllBackends(
    const std::string& reason, const std::string& backendId,
    const RecordingArtworkWarmHints& artworkWarmHints)
{
    auto refreshLease = DaemonCacheRefreshExecutionGate::acquire();
    if (recordingCacheWarmupStopRequested_.load()) {
        return;
    }

    if (!vdrRecordingCacheRepository_) {
        std::cout
            << "Recording cache warmup skipped: repository unavailable"
            << std::endl;
        return;
    }

    if (backendRuntimeContexts_.empty()) {
        std::cout
            << "Recording cache warmup skipped: no VDR backend configured"
            << std::endl;
        return;
    }

    for (const auto& backendRuntimeContext : backendRuntimeContexts_) {
        if (recordingCacheWarmupStopRequested_.load()) {
            return;
        }

        if (!backendRuntimeContext || !backendRuntimeContext->service ||
            (!backendId.empty() && backendRuntimeContext->backendId != backendId)) {
            continue;
        }

        std::cout
            << "Recording cache warmup started: reason="
            << reason
            << ", backend="
            << backendRuntimeContext->backendId
            << std::endl;

        vdrRecordingCacheRepository_->markRefreshStarted(
            backendRuntimeContext->backendId);

        try {
            // Compare exact previous local identities, never a count threshold.
            // A still existing .rec missing from VDR's response is positive
            // evidence that replacing the inventory would discard live data.
            const auto previousIds = backendRuntimeContext->recordingInventoryLocal
                ? vdrRecordingCacheRepository_->findNativeIdsForBackend(
                    backendRuntimeContext->backendId)
                : std::set<std::string>{};
            bool incomplete = false;
            // Keep provider and filesystem waits outside the shared cache lease.
            auto recordings = DaemonCacheRefreshExecutionGate::runOutsideLease(
                refreshLease, [&] {
                    auto current = backendRuntimeContext->service->getRecordingsForRefresh();
                    if (!previousIds.empty()) {
                        std::set<std::string> currentIds;
                        for (const auto& recording : current)
                            currentIds.insert(recording.backendNativeId);
                        incomplete = recordingInventoryMissingExistingLocalPath(
                            previousIds, currentIds,
                            backendRuntimeContext->nativeRecordingInfoRoot);
                    }
                    return current;
                });
            if (recordingCacheWarmupStopRequested_.load()) return;

            if (incomplete) {
                // Leave the previous committed snapshot readable in its
                // existing warming state. No fresh readback or SSE completion
                // is published until VDR returns the missing recordings.
                backendRuntimeContext->recordingInventoryDeferred = true;
                recordingCacheRefreshQueue_.failed(backendRuntimeContext->backendId);
                std::cout << "Recording cache warmup deferred: backend="
                          << backendRuntimeContext->backendId
                          << ", reason=incomplete-local-inventory"
                          << ", received=" << recordings.size()
                          << ", retained=" << previousIds.size() << std::endl;
                continue;
            }

            backendRuntimeContext->recordingInventoryDeferred = false;
            vdrsuite::recording::normalizeForCatalog(recordings);

            const bool stored =
                vdrRecordingCacheRepository_->replaceRecordingsForBackend(
                    backendRuntimeContext->backendId,
                    recordings);

            bool genreIndexed = false;
            if (stored) {
                const bool ready = vdrRecordingCacheRepository_->markRefreshFinished(
                    backendRuntimeContext->backendId,
                    static_cast<int>(recordings.size()));
                if (ready && mediaImportOperationFence_)
                {
                    // Only a successfully committed, fresh native provider
                    // inventory can verify an unverified import operation.
                    const auto cacheStatus =
                        vdrRecordingCacheRepository_->statusForBackend(
                            backendRuntimeContext->backendId);
                    const auto committedRecordings =
                        vdrRecordingCacheRepository_->findAllForBackend(
                            backendRuntimeContext->backendId);
                    const auto verified =
                        mediaImportOperationFence_->reconcileRecordingCache(
                            backendRuntimeContext->backendId, cacheStatus,
                            committedRecordings, recordingMetadataEpochSeconds());
                    if (verified != 0)
                        std::cout << "Media Import readback verified: backend="
                                  << backendRuntimeContext->backendId
                                  << ", operations=" << verified << std::endl;
                }
                if (ready && metadataRepository_ &&
                    mutationOperationRepository_ &&
                    backendAgentCommandRepository_) {
                    // Includes a newly succeeded operation AND one recovered
                    // after daemon restart. The original provider response
                    // remains in the existing immutable Operation payload.
                    const auto nativeRecordings =
                        vdrRecordingCacheRepository_->findAllForBackend(
                            backendRuntimeContext->backendId);
                    bool nativeInfoChanged = false;
                    const bool assigned = assignFrozenMetadataAfterImport(
                        backendRuntimeContext->backendId,
                        nativeRecordings,
                        *mutationOperationRepository_,
                        *backendAgentCommandRepository_,
                        *metadataRepository_,
                        backendRuntimeContext->nativeRecordingInfoRoot,
                        nativeInfoChanged);
                    const bool legacyCorrected = repairSelectedLegacyImportInfo(
                        backendRuntimeContext->backendId,
                        nativeRecordings,
                        *metadataRepository_,
                        backendRuntimeContext->nativeRecordingInfoRoot);
                    if (assigned || legacyCorrected)
                        recordingPresentationChangeQueue_.request(
                            backendRuntimeContext->backendId);
                    if (nativeInfoChanged || legacyCorrected)
                        recordingCacheRefreshQueue_.request(
                            backendRuntimeContext->backendId, 2);
                }
                // The existing native Recording refresh is the independent
                // evidence for a completed HEVC Publish. A private candidate,
                // an Agent result and a new VDR Recording are three different
                // states; only a genuinely refreshed provider inventory can
                // complete the Core operation.
                if (ready && mutationOperationRepository_ &&
                    backendAgentCommandRepository_ &&
                    mediaShrinkReviewRepository_ &&
                    mediaShrinkPlanRuntime_ && publicRecordingIdentities_) {
                    using State = vdrsuite::operations::MutationOperationState;
                    const auto pending =
                        mutationOperationRepository_->listByActionFamilyAndStates(
                            "media.shrink.publish", {State::outcomeUnknown}, 128);
                    if (pending.ok()) {
                        // Only eligible unknown Publish operations need a native
                        // inventory. Load it once, after their identity checks.
                        std::optional<std::vector<VdrRecording>> nativeRecordings;
                        for (const auto& op : pending.operations) {
                            if (op.backendId != backendRuntimeContext->backendId ||
                                op.resourceType != "MediaShrinkReview" ||
                                !vdrsuite::mediatools::shrinkOpaqueId(
                                    op.resourceId, "shk_") ||
                                op.resultReference.rfind("agent.media.shrink:", 0) != 0)
                                continue;
                            const auto commandId = op.resultReference.substr(19);
                            const auto assignment =
                                backendAgentCommandRepository_->findAssignment(
                                    commandId);
                            const auto result =
                                backendAgentCommandRepository_->resultForCommand(
                                    commandId);
                            if (!assignment || !result ||
                                assignment->operationId != op.operationId ||
                                assignment->backendId != op.backendId ||
                                assignment->backendGeneration != op.backendGeneration ||
                                assignment->commandType !=
                                    vdrsuite::mediatools::kMediaShrinkPublishCommandType ||
                                result->commandId != assignment->commandId ||
                                result->resultCategory != "outcome_unknown" ||
                                result->dispatchState != "accepted_by_executor" ||
                                result->resultEvidence != op.resourceId) {
                                std::cerr << "HEVC_PUBLISH_PENDING operation="
                                          << op.operationId
                                          << " reason=agent_result_binding" << std::endl;
                                continue;
                            }
                            const auto review = mediaShrinkReviewRepository_->find(
                                op.actorId, op.backendId, op.resourceId);
                            if (!review.ok() || review.review.state != "publishing" ||
                                review.review.revision != 2 ||
                                review.review.publishOperationId != op.operationId ||
                                // A later Publish may use a newer backend
                                // generation than its verified Stage review.
                                review.review.backendGeneration >
                                    op.backendGeneration ||
                                review.review.sourceFingerprint !=
                                    op.expectedResourceFingerprint) {
                                std::cerr << "HEVC_PUBLISH_PENDING operation="
                                          << op.operationId
                                          << " reason=review_binding" << std::endl;
                                continue;
                            }
                            const auto source = mediaShrinkPlanRuntime_->
                                trustedSourcePaths(op.backendId,
                                    review.review.recordingId,
                                    op.expectedResourceFingerprint,
                                    false, false);
                            if (!source) {
                                std::cerr << "HEVC_PUBLISH_PENDING operation="
                                          << op.operationId
                                          << " reason=source_resolution" << std::endl;
                                continue;
                            }
                            if (!nativeRecordings)
                                nativeRecordings.emplace(
                                    vdrRecordingCacheRepository_->findAllForBackend(
                                        backendRuntimeContext->backendId));
                            // Publish originally used _HEVC before the
                            // sibling title changed to .shrink. Read back
                            // either actual native VDR directory; prefer the
                            // current target if both exist.
                            namespace fs = std::filesystem;
                            const fs::path publishedRelative =
                                fs::path(source->relativeRecording.parent_path()
                                    .string() + ".shrink") /
                                source->relativeRecording.filename();
                            const fs::path legacyPublishedRelative =
                                fs::path(source->relativeRecording.parent_path()
                                    .string() + "_HEVC") /
                                source->relativeRecording.filename();
                            fs::path matchedRelative;
                            fs::path publishedNative;
                            std::string matchedNative;
                            for (const fs::path& candidateRelative :
                                 {publishedRelative, legacyPublishedRelative}) {
                                publishedNative = source->videoRoot / candidateRelative;
                                for (const auto& recording : *nativeRecordings) {
                                    // RESTfulAPI path is usually relative_file_name;
                                    // only backendNativeId is the absolute VDR .rec
                                    // directory read from provider file_name.
                                    if (recording.backendId != op.backendId ||
                                        recording.backendNativeId.empty() ||
                                        recording.title.empty())
                                        continue;
                                    const fs::path native(recording.backendNativeId);
                                    if (!native.is_absolute() ||
                                        native.extension() != ".rec")
                                        continue;
                                    std::error_code pathError;
                                    // RESTfulAPI and the local Agent may use
                                    // different aliases for the SAME configured
                                    // VDR directory. Compare actual filesystem
                                    // identity, independent of distro/mount name.
                                    const bool sameDirectory =
                                        native == publishedNative ||
                                        fs::equivalent(native, publishedNative,
                                                       pathError);
                                    if (sameDirectory) {
                                        // Multiple RESTfulAPI entries can name
                                        // this exact same directory via aliases.
                                        // They are not multiple physical results.
                                        // Prefer the configured-root spelling,
                                        // otherwise choose deterministically.
                                        if (matchedNative.empty() ||
                                            native == publishedNative ||
                                            (fs::path(matchedNative) != publishedNative &&
                                             recording.backendNativeId < matchedNative))
                                            matchedNative = recording.backendNativeId;
                                    }
                                }
                                if (!matchedNative.empty()) {
                                    matchedRelative = candidateRelative;
                                    break;
                                }
                            }
                            if (matchedNative.empty()) {
                                std::cerr << "HEVC_PUBLISH_PENDING operation="
                                          << op.operationId
                                          << " reason=native_inventory_missing" << std::endl;
                                continue;
                            }
                            try {
                                const auto published = vdrsuite::mediatools::
                                    inspectShrink(source->videoRoot,
                                                  matchedRelative);
                                if (published.segments.empty()) {
                                    std::cerr << "HEVC_PUBLISH_PENDING operation="
                                              << op.operationId
                                              << " reason=published_segments_missing" << std::endl;
                                    continue;
                                }
                                vdrsuite::mediatools::NativeProcessRunner probe(
                                    std::chrono::seconds(120));
                                // The recording worker is still the sole owner of
                                // this reconciliation. Only the external read-only
                                // probe runs outside the cache-write lease, so EPG
                                // work can progress during its potentially long wait.
                                const auto codec = DaemonCacheRefreshExecutionGate::
                                    runOutsideLease(refreshLease, [&] {
                                        return probe.run({
                                            "/usr/bin/ffprobe", "-v", "error",
                                            "-select_streams", "v:0",
                                            "-show_entries", "stream=codec_name",
                                            "-of", "default=nw=1:nk=1",
                                            (publishedNative / "00001.ts").string()
                                        }, true);
                                    });
                                // MPEG-TS program tables can cause FFprobe to
                                // report the same video codec multiple times.
                                // Reuse the existing strict multi-stream parser.
                                if (codec.exitCode != 0 ||
                                    vdrsuite::mediatools::parseProbedVideoCodec(
                                        codec.output) != "hevc") {
                                    std::cerr << "HEVC_PUBLISH_PENDING operation="
                                              << op.operationId
                                              << " reason=hevc_codec_readback" << std::endl;
                                    continue;
                                }
                                // Recheck the existing native inventory and the
                                // probed segment after reacquiring the lease. A
                                // stale probe cannot confirm a replacement file.
                                VdrRecording currentNative;
                                std::error_code identityError;
                                if (!vdrRecordingCacheRepository_->findByBackendNativeId(
                                        op.backendId, matchedNative, currentNative) ||
                                    currentNative.title.empty() ||
                                    !fs::equivalent(fs::path(matchedNative), publishedNative,
                                                    identityError)) {
                                    std::cerr << "HEVC_PUBLISH_PENDING operation="
                                              << op.operationId
                                              << " reason=native_inventory_missing" << std::endl;
                                    continue;
                                }
                                const auto currentPublished = vdrsuite::mediatools::
                                    inspectShrink(source->videoRoot, matchedRelative);
                                if (currentPublished.segments.empty()) continue;
                                const auto& before = published.segments.front();
                                const auto& after = currentPublished.segments.front();
                                if (before.filename != after.filename ||
                                    before.device != after.device || before.inode != after.inode ||
                                    before.bytes != after.bytes || before.seconds != after.seconds ||
                                    before.nanoseconds != after.nanoseconds) {
                                    std::cerr << "HEVC_PUBLISH_PENDING operation="
                                              << op.operationId
                                              << " reason=hevc_codec_readback" << std::endl;
                                    continue;
                                }
                                const auto publicId = publicRecordingIdentities_->
                                    resolveOrCreate(op.backendId, matchedNative);
                                if (!publicId ||
                                    !vdrsuite::mediatools::shrinkOpaqueId(
                                        *publicId, "rec_")) {
                                    std::cerr << "HEVC_PUBLISH_PENDING operation="
                                              << op.operationId
                                              << " reason=public_recording_identity" << std::endl;
                                    continue;
                                }
                                const auto transition =
                                    mutationOperationRepository_->transition(
                                        op.operationId, op.operationRevision,
                                        op.state, State::succeeded,
                                        *publicId, recordingMetadataEpochSeconds());
                                if (!transition.ok()) {
                                    std::cerr << "HEVC_PUBLISH_PENDING operation="
                                              << op.operationId
                                              << " reason=operation_transition" << std::endl;
                                    continue;
                                }
                                const auto completed =
                                    mediaShrinkReviewRepository_->completePublication(
                                        op.actorId, op.backendId,
                                        op.resourceId, 2);
                                if (!completed.ok())
                                    std::cerr << "HEVC_PUBLISH_PENDING operation="
                                              << op.operationId
                                              << " reason=review_completion" << std::endl;
                                if (completed.ok()) {
                                    std::cout << "HEVC Publish reconciled: backend="
                                              << op.backendId << std::endl;
                                    // Same SSE subscription as the original
                                    // one-click Stage. No browser polling.
                                    if (deviceLiveEventHub_)
                                        deviceLiveEventHub_->publishOperation(
                                            review.review.stageOperationId);
                                }
                            } catch (...) {
                                // Keep outcomeUnknown for later independent
                                // readback; never re-dispatch the mutation.
                                std::cerr << "HEVC_PUBLISH_PENDING operation="
                                          << op.operationId
                                          << " reason=published_media_inspection" << std::endl;
                            }
                        }
                    }

                    // A process crash can occur after the authoritative
                    // Publish operation reached succeeded but before the
                    // separate review row advanced to published. Reconcile
                    // only this exact durable operation/review binding, with
                    // no second filesystem move or Agent dispatch.
                    const auto succeeded =
                        mutationOperationRepository_->listByActionFamilyAndStates(
                            "media.shrink.publish", {State::succeeded}, 128);
                    if (succeeded.ok()) {
                        for (const auto& op : succeeded.operations) {
                            if (op.backendId != backendRuntimeContext->backendId ||
                                op.resourceType != "MediaShrinkReview" ||
                                !vdrsuite::mediatools::shrinkOpaqueId(
                                    op.resourceId, "shk_") ||
                                !vdrsuite::mediatools::shrinkOpaqueId(
                                    op.resultReference, "rec_"))
                                continue;
                            const auto review =
                                mediaShrinkReviewRepository_->find(
                                    op.actorId, op.backendId, op.resourceId);
                            if (review.ok() &&
                                review.review.state == "publishing" &&
                                review.review.revision == 2 &&
                                review.review.publishOperationId == op.operationId) {
                                const auto completed =
                                    mediaShrinkReviewRepository_->completePublication(
                                        op.actorId, op.backendId,
                                        op.resourceId, 2);
                                if (completed.ok() && deviceLiveEventHub_)
                                    deviceLiveEventHub_->publishOperation(
                                        review.review.stageOperationId);
                            }
                        }
                    }
                }
                recordingCacheRefreshQueue_.completed(backendRuntimeContext->backendId);

                std::vector<std::string> committedMetadataIds;
                if (runRecordingMetadataEnrichment(
                        *backendRuntimeContext,
                        refreshLease,
                        recordings,
                        recordingCacheWarmupStopRequested_,
                        reason, &committedMetadataIds)) {
                    for (const auto& nativeId : committedMetadataIds)
                        recordingPresentationChangeQueue_.request(
                            backendRuntimeContext->backendId, nativeId);
                }

                genreIndexed = GenreBrowserApiRuntime::instance()
                    .refreshRecordingIndex(
                        backendRuntimeContext->backendId);
                // The actual committed inventory and enrichment IDs already
                // exist here. Hand off only bounded hints: never reread the
                // whole catalog or decode while holding this refresh lease.
                if (ready && artworkWarmHints) {
                    try {
                        artworkWarmHints(backendRuntimeContext->backendId,
                            recordings, committedMetadataIds);
                    } catch (...) {
                        std::cerr << "ARTWORK_PREWARM skipped optional inventory scheduling" << std::endl;
                    }
                }
            }
            else {
                recordingCacheRefreshQueue_.failed(backendRuntimeContext->backendId);
                vdrRecordingCacheRepository_->markRefreshFailed(
                    backendRuntimeContext->backendId,
                    "repository replace failed");
            }

            std::cout
                << "Recording cache warmup finished: backend="
                << backendRuntimeContext->backendId
                << ", stored="
                << (stored ? "true" : "false")
                << ", recordings="
                << recordings.size()
                << ", genreIndexed="
                << (genreIndexed ? "true" : "false")
                << std::endl;
        }
        catch (const std::exception& error) {
            recordingCacheRefreshQueue_.failed(backendRuntimeContext->backendId);
            // A timeout during the already observed partial scan must not
            // hide the previous readable inventory.
            if (!backendRuntimeContext->recordingInventoryDeferred)
                vdrRecordingCacheRepository_->markRefreshFailed(
                    backendRuntimeContext->backendId,
                    error.what());

            std::cerr
                << "Recording cache warmup failed: backend="
                << backendRuntimeContext->backendId
                << ", error="
                << error.what()
                << std::endl;
        }
        catch (...) {
            recordingCacheRefreshQueue_.failed(backendRuntimeContext->backendId);
            if (!backendRuntimeContext->recordingInventoryDeferred)
                vdrRecordingCacheRepository_->markRefreshFailed(
                    backendRuntimeContext->backendId,
                    "unknown exception");

            std::cerr
                << "Recording cache warmup failed after unknown exception: backend="
                << backendRuntimeContext->backendId
                << std::endl;
        }
    }
}

void DaemonRuntime::publishCompletedRecordingRefreshes()
{
    if (!snapshotChangeFeed_ || !snapshotChangeFeedService_ ||
        !liveTransportService_ || !snapshotCacheService_) return;

    // Feed and transport remain owned by the HTTP/polling thread.
    for (const auto& backendId : recordingCacheRefreshQueue_.takeCompleted()) {
        snapshotChangeFeedService_->appendChanges(
            *snapshotChangeFeed_, snapshotCacheService_->generation(),
            {VdrChangeEvent(VdrChangeType::RecordingsChanged)}, backendId);
        liveTransportService_->publishChangeFeedEntry(
            snapshotChangeFeed_->entries().back());
    }
}


void DaemonRuntime::publishRecordingPresentationChanges()
{
    if (!snapshotChangeFeed_ || !snapshotChangeFeedService_ ||
        !liveTransportService_ || !snapshotCacheService_) return;

    // Manual metadata commit already changed the canonical Recording read
    // presentation. Do not reread VDR or rewrite the Recording cache here:
    // publish only the existing backend-scoped recordings invalidation.
    for (const auto& change :
         recordingPresentationChangeQueue_.takePendingChanges()) {
        snapshotChangeFeedService_->appendChanges(
            *snapshotChangeFeed_,
            snapshotCacheService_->generation(),
            {VdrChangeEvent(VdrChangeType::RecordingsChanged)},
            change.backendId,
            change.recordingNativeIds);
        liveTransportService_->publishChangeFeedEntry(
            snapshotChangeFeed_->entries().back());
    }
}

VdrRecordingNativeMetadataRecord DaemonRuntime::readNativeRecordingArtwork(
    const std::string& backendId, const std::string& nativeId,
    bool includePeople) const
{
    for (const auto& context : backendRuntimeContexts_)
        if (context && context->backendId == backendId && context->recordingMetadataRepository)
            return context->recordingMetadataRepository->findArtworkByBackendNativeId(
                backendId, nativeId, includePeople);
    return {};
}

std::string DaemonRuntime::resolveContinueWatchingPreferredArtwork(
    const VdrRecording& recording, const ManualRecordingMetadataAssignment& manual)
{
    // Same preferred-artwork identity as the public metadata
    // and binary image owner, not a second artwork store.
    const bool selected = manual.found && manual.relationshipLocked;
    auto id = VdrRecordingFolderController::publicSearchPreferredArtworkId(
        recording, selected ? manual.posterReference : std::string{},
        0, 0, selected, manual.revision);
    if (!id.empty() || selected || !vdrRecordingFolderController_)
        return id;
    const auto native = readNativeRecordingArtwork(
        recording.backendId, recording.backendNativeId, false);
    const auto images = VdrRecordingFolderController::publicMetadataArtwork(recording, manual, native);
    for (const auto& image : images)
        if (image.kind == "gallery" && image.orientation == "portrait") return image.artworkId;
    for (const auto& image : images)
        if (image.kind == "preferred") return image.artworkId;
    return std::string{};
}
