#include "DaemonRuntime.h"

#include "DaemonCacheRefreshExecutionGate.h"
#include "GenreBrowserApiRuntime.h"
#include "EpgMetadataMaterializationQueue.h"
#include "VdrChannelCacheRepository.h"
#include "VdrEventQuery.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <exception>
#include <iostream>
#include <thread>
#include <unordered_map>
#include <utility>

namespace
{
constexpr std::int64_t GenreWindowSeconds = 48 * 60 * 60;
constexpr std::size_t EpgTypeSnapshotPageSize = 64;
constexpr int InitialEpgTypeSnapshotPages = 32;
constexpr int PeriodicEpgTypeSnapshotPages = 1;
constexpr int PeriodicEpgContinuationSeconds = 1;
constexpr int PeriodicGenreEnrichmentBatchSize = 8;
constexpr int EpgTypeSnapshotRefreshSeconds = 15 * 60;

std::int64_t epgGenreEpochSeconds()
{
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

bool processEpgTypeSnapshotPages(
    BackendRuntimeContext& context,
    DaemonCacheRefreshExecutionGate::Lease& refreshLease,
    int maximumPages)
{
    if (!context.epgTypeSnapshotTransport ||
        !context.epgTypeSnapshotSupported ||
        context.epgTypeSnapshotComplete ||
        context.epgTypeSnapshotUntil <= context.epgTypeSnapshotFrom ||
        maximumPages <= 0 ||
        std::chrono::steady_clock::now() < context.epgTypeSnapshotRetryAt)
    {
        return true;
    }

    const auto scheduleRetry = [&context] {
        context.epgTypeSnapshotRetryAt = std::chrono::steady_clock::now() +
            context.epgTypeSnapshotRetryDelay;
        context.epgTypeSnapshotRetryDelay = std::min(
            context.epgTypeSnapshotRetryDelay * 2, std::chrono::seconds(120));
    };

    for (int pageIndex = 0; pageIndex < maximumPages; ++pageIndex)
    {
        // Only this EPG worker advances the cursor. Let recording refresh
        // commit while waiting for VDR, then validate and persist under lease.
        const auto page = DaemonCacheRefreshExecutionGate::runOutsideLease(refreshLease, [&] {
            return context.epgTypeSnapshotTransport->requestEpgTypeSnapshot(
                context.epgTypeSnapshotFrom,
                context.epgTypeSnapshotUntil,
                context.epgTypeSnapshotOffset,
                EpgTypeSnapshotPageSize);
        });

        if (!page.transportSucceeded)
        {
            if (page.replyCode == 500 ||
                page.replyCode == 501 ||
                page.replyCode == 502)
            {
                context.epgTypeSnapshotSupported = false;
                std::cout
                    << "EPG type snapshot unavailable: backend="
                    << context.backendId
                    << ", reply="
                    << page.replyCode
                    << std::endl;
            }
            else
            {
                std::cerr
                    << "EPG type snapshot transport failed: backend="
                    << context.backendId
                    << ", offset="
                    << context.epgTypeSnapshotOffset
                    << ", reply="
                    << page.replyCode
                    << std::endl;
            }
            scheduleRetry();
            return false;
        }

        if (!page.payloadValid ||
            (page.scanned == 0 && !page.done) ||
            page.nextOffset < context.epgTypeSnapshotOffset)
        {
            std::cerr
                << "EPG type snapshot payload invalid: backend="
                << context.backendId
                << ", offset="
                << context.epgTypeSnapshotOffset
                << std::endl;
            scheduleRetry();
            return false;
        }

        const bool applied = GenreBrowserApiRuntime::instance()
            .applyEpgTypeSnapshot(context.backendId, page.items);
        if (!applied)
        {
            std::cerr
                << "EPG type snapshot persistence failed: backend="
                << context.backendId
                << ", offset="
                << context.epgTypeSnapshotOffset
                << ", scanned="
                << page.scanned
                << std::endl;
            scheduleRetry();
            return false;
        }

        context.epgTypeSnapshotRetryAt = {};
        context.epgTypeSnapshotRetryDelay = std::chrono::seconds(5);
        context.epgTypeSnapshotOffset = page.nextOffset;
        context.epgTypeSnapshotComplete = page.done;

        std::cout
            << "EPG type snapshot page finished: backend="
            << context.backendId
            << ", scanned="
            << page.scanned
            << ", classified="
            << page.items.size()
            << ", nextOffset="
            << page.nextOffset
            << ", done="
            << (page.done ? "true" : "false")
            << ", applied="
            << (applied ? "true" : "false")
            << std::endl;

        if (page.done)
        {
            break;
        }
    }

    return true;
}
}

void DaemonRuntime::startEpgCacheWarmupWorker()
{
    if (epgCacheWarmupThread_.joinable()) {
        return;
    }

    if (snapshotCacheService_) {
        VdrChannelCacheRepository channelCache(database_);
        if (!channelCache.ensureSchema()) {
            std::cerr
                << "failed to initialize persistent VDR channel cache"
                << std::endl;
        }
        else {
            for (const auto& backendRuntimeContext : backendRuntimeContexts_) {
                if (!backendRuntimeContext) {
                    continue;
                }

                const VdrSnapshot* snapshot =
                    snapshotCacheService_->cache().snapshotForBackend(
                        backendRuntimeContext->backendId);
                if (snapshot == nullptr) {
                    continue;
                }

                if (!channelCache.replaceChannelsForBackend(
                        backendRuntimeContext->backendId,
                        snapshot->channels)) {
                    std::cerr
                        << "failed to persist VDR channel snapshot: backend="
                        << backendRuntimeContext->backendId
                        << std::endl;
                }
                else {
                    std::cout
                        << "VDR channel snapshot persisted: backend="
                        << backendRuntimeContext->backendId
                        << ", channels="
                        << snapshot->channels.size()
                        << std::endl;
                }
            }
        }
    }

    epgCacheWarmupStopRequested_.store(false);
    epgCacheDirtyHint_.store(false);

    epgCacheWarmupThread_ = std::thread([this]() {
        runEpgCacheWarmupWorker();
    });
}

void DaemonRuntime::stopEpgCacheWarmupWorker()
{
    epgCacheWarmupStopRequested_.store(true);
    EpgMetadataMaterializationQueue::instance().notifyStop();

    if (epgCacheWarmupThread_.joinable()) {
        epgCacheWarmupThread_.join();
    }
}

void DaemonRuntime::runEpgCacheWarmupWorker()
{
    try {
        const int initialDelaySeconds = 20;
        const int dirtyDebounceSeconds = 120;
        const int failureRetrySeconds = 120;

        std::cout
            << "EPG cache warmup worker scheduled after "
            << initialDelaySeconds
            << " seconds"
            << std::endl;

        auto& metadataQueue = EpgMetadataMaterializationQueue::instance();
        const auto waitForStop = [this, &metadataQueue](int seconds) -> bool {
            return metadataQueue.waitForStop(std::chrono::seconds(seconds),
                                             epgCacheWarmupStopRequested_);
        };

        if (waitForStop(initialDelaySeconds)) {
            return;
        }

        while (!epgCacheWarmupStopRequested_.load()) {
            try {
                refreshEpgCacheForAllBackends("startup");
                break;
            }
            catch (const std::exception& error) {
                std::cerr
                    << "EPG cache startup refresh failed; retrying: "
                    << error.what()
                    << std::endl;
            }
            catch (...) {
                std::cerr
                    << "EPG cache startup refresh failed; retrying after "
                    << failureRetrySeconds
                    << " seconds"
                    << std::endl;
            }

            if (waitForStop(failureRetrySeconds)) {
                return;
            }
        }

        if (epgCacheWarmupStopRequested_.load()) {
            return;
        }

        auto lastRefresh = std::chrono::steady_clock::now();
        auto lastEpgContinuation = lastRefresh;
        auto nextDemand = lastRefresh;

        using SnapshotCompletionTime =
            std::chrono::steady_clock::time_point;
        std::unordered_map<std::string, SnapshotCompletionTime>
            epgTypeSnapshotCompletedAt;
        std::unordered_map<std::string, SnapshotCompletionTime> enrichmentDue;

        const auto continuationDeadline = [&] {
            auto due = SnapshotCompletionTime::max();
            for (const auto& context : backendRuntimeContexts_)
            {
                if (!context) continue;
                const auto enrichment = enrichmentDue.find(context->backendId);
                due = std::min(due, enrichment == enrichmentDue.end()
                    ? lastEpgContinuation : enrichment->second);
                if (!context->epgTypeSnapshotTransport ||
                    !context->epgTypeSnapshotSupported) continue;
                const auto completed = epgTypeSnapshotCompletedAt.find(context->backendId);
                const bool valid = context->epgTypeSnapshotFrom > 0 &&
                    context->epgTypeSnapshotUntil > context->epgTypeSnapshotFrom;
                due = std::min(due, std::max(context->epgTypeSnapshotRetryAt,
                    !valid || !context->epgTypeSnapshotComplete ||
                    completed == epgTypeSnapshotCompletedAt.end()
                    ? lastEpgContinuation : completed->second +
                        std::chrono::seconds(EpgTypeSnapshotRefreshSeconds)));
            }
            // Keep the existing one-second pacing only while work is due.
            return std::max(due, lastEpgContinuation +
                std::chrono::seconds(PeriodicEpgContinuationSeconds));
        };

        for (const auto& backendRuntimeContext :
             backendRuntimeContexts_)
        {
            if (backendRuntimeContext &&
                backendRuntimeContext->epgTypeSnapshotComplete)
            {
                epgTypeSnapshotCompletedAt[
                    backendRuntimeContext->backendId] =
                        lastRefresh;
            }
        }

        while (!epgCacheWarmupStopRequested_.load()) {
            metadataQueue.waitUntil(
                continuationDeadline(), nextDemand, epgCacheWarmupStopRequested_,
                &epgCacheDirtyHint_,
                lastRefresh + std::chrono::seconds(dirtyDebounceSeconds));
            if (epgCacheWarmupStopRequested_.load()) return;
            for (const auto& backend : metadataQueue.takeStoredBackends())
                enrichmentDue.erase(backend);

            if (std::chrono::steady_clock::now() >= nextDemand &&
                metadataQueue.hasQueuedRequests()) {
                auto refreshLease =
                    DaemonCacheRefreshExecutionGate::acquire();
                if (epgCacheWarmupStopRequested_.load()) {
                    return;
                }

                const int processed = GenreBrowserApiRuntime::instance()
                    .processRequestedEpgMetadata(4);
                if (processed > 0) {
                    nextDemand = std::chrono::steady_clock::now() + std::chrono::seconds(1);
                    recordingCompletionWakeup_.notify();
                    std::cout
                        << "EPG metadata demand materialization finished: requests="
                        << processed
                        << std::endl;
                }
            }

            const auto now = std::chrono::steady_clock::now();
            if (now >= continuationDeadline()) {
                auto refreshLease =
                    DaemonCacheRefreshExecutionGate::acquire();
                if (epgCacheWarmupStopRequested_.load()) {
                    return;
                }

                const std::int64_t fromTime = epgGenreEpochSeconds();
                for (const auto& backendRuntimeContext : backendRuntimeContexts_) {
                    if (epgCacheWarmupStopRequested_.load()) {
                        return;
                    }
                    if (!backendRuntimeContext) {
                        continue;
                    }

                    if (backendRuntimeContext->epgTypeSnapshotTransport &&
                        backendRuntimeContext->epgTypeSnapshotSupported)
                    {
                        const bool snapshotStateInvalid =
                            backendRuntimeContext->epgTypeSnapshotFrom <= 0 ||
                            backendRuntimeContext->epgTypeSnapshotUntil <=
                                backendRuntimeContext->epgTypeSnapshotFrom;

                        const auto completedAt =
                            epgTypeSnapshotCompletedAt.find(
                                backendRuntimeContext->backendId);

                        const bool completedSnapshotRefreshDue =
                            backendRuntimeContext->epgTypeSnapshotComplete &&
                            (completedAt ==
                                 epgTypeSnapshotCompletedAt.end() ||
                             std::chrono::duration_cast<
                                 std::chrono::seconds>(
                                     now - completedAt->second).count() >=
                                 EpgTypeSnapshotRefreshSeconds);

                        const bool initializePeriodicSnapshot =
                            snapshotStateInvalid ||
                            completedSnapshotRefreshDue;

                        if (initializePeriodicSnapshot)
                        {
                            backendRuntimeContext->epgTypeSnapshotFrom =
                                fromTime;
                            backendRuntimeContext->epgTypeSnapshotUntil =
                                fromTime + GenreWindowSeconds;
                            backendRuntimeContext->epgTypeSnapshotOffset = 0;
                            backendRuntimeContext->epgTypeSnapshotComplete =
                                false;

                            epgTypeSnapshotCompletedAt.erase(
                                backendRuntimeContext->backendId);
                        }

                        const bool snapshotWasComplete =
                            backendRuntimeContext
                                ->epgTypeSnapshotComplete;

                        processEpgTypeSnapshotPages(
                            *backendRuntimeContext, refreshLease,
                            PeriodicEpgTypeSnapshotPages);

                        if (!snapshotWasComplete &&
                            backendRuntimeContext
                                ->epgTypeSnapshotComplete)
                        {
                            epgTypeSnapshotCompletedAt[
                                backendRuntimeContext->backendId] =
                                    std::chrono::steady_clock::now();
                        }
                    }

                    const auto due = enrichmentDue.find(backendRuntimeContext->backendId);
                    if (due == enrichmentDue.end() || now >= due->second)
                    {
                        std::int64_t nextEpoch = 0;
                        const bool success =
                            GenreBrowserApiRuntime::instance().continueEpgEnrichment(
                                backendRuntimeContext->backendId,
                                fromTime,
                                fromTime + GenreWindowSeconds,
                                PeriodicGenreEnrichmentBatchSize,
                                &nextEpoch);
                        const auto completed = std::chrono::steady_clock::now();
                        enrichmentDue[backendRuntimeContext->backendId] =
                            nextEpoch == 0 ? SnapshotCompletionTime::max() :
                            completed + std::chrono::seconds(
                                std::max<std::int64_t>(0, nextEpoch - epgGenreEpochSeconds()));
                        if (!success)
                            std::cerr << "EPG Genre continuation failed: backend="
                                      << backendRuntimeContext->backendId << std::endl;
                    }
                }
                lastEpgContinuation = std::chrono::steady_clock::now();
            }

            if (!epgCacheDirtyHint_.load()) {
                continue;
            }

            const auto secondsSinceLastRefresh =
                std::chrono::duration_cast<std::chrono::seconds>(
                    now - lastRefresh).count();

            if (secondsSinceLastRefresh < dirtyDebounceSeconds) {
                continue;
            }

            if (!epgCacheDirtyHint_.exchange(false)) {
                continue;
            }

            try {
                refreshEpgCacheForAllBackends("event-stream-dirty-hint");
            }
            catch (const std::exception& error) {
                epgCacheDirtyHint_.store(true);

                std::cerr
                    << "EPG cache refresh failed; retrying: "
                    << error.what()
                    << std::endl;

                if (waitForStop(failureRetrySeconds)) {
                    return;
                }

                continue;
            }
            catch (...) {
                epgCacheDirtyHint_.store(true);

                std::cerr
                    << "EPG cache refresh failed; retrying after "
                    << failureRetrySeconds
                    << " seconds"
                    << std::endl;

                if (waitForStop(failureRetrySeconds)) {
                    return;
                }

                continue;
            }

            const auto refreshCompletedAt =
                std::chrono::steady_clock::now();

            for (const auto& backendRuntimeContext :
                 backendRuntimeContexts_)
            {
                if (!backendRuntimeContext)
                {
                    continue;
                }

                if (backendRuntimeContext->epgTypeSnapshotComplete)
                {
                    epgTypeSnapshotCompletedAt[
                        backendRuntimeContext->backendId] =
                            refreshCompletedAt;
                }
                else
                {
                    epgTypeSnapshotCompletedAt.erase(
                        backendRuntimeContext->backendId);
                }
            }

            lastRefresh = refreshCompletedAt;
            lastEpgContinuation = lastRefresh;
        }
    }
    catch (const std::exception& error) {
        std::cerr
            << "EPG cache warmup worker stopped after exception: "
            << error.what()
            << std::endl;
    }
    catch (...) {
        std::cerr
            << "EPG cache warmup worker stopped after unknown exception"
            << std::endl;
    }
}

void DaemonRuntime::refreshEpgCacheForAllBackends(const std::string& reason)
{
    auto refreshLease = DaemonCacheRefreshExecutionGate::acquire();
    if (epgCacheWarmupStopRequested_.load()) {
        return;
    }

    if (backendRuntimeContexts_.empty()) {
        std::cout
            << "EPG cache warmup skipped: no VDR backend configured"
            << std::endl;
        return;
    }

    constexpr std::int64_t PastOverlapSeconds = 3 * 60 * 60;
    const std::int64_t currentEpoch = epgGenreEpochSeconds();

    VdrEventQuery query;
    query.from = currentEpoch - PastOverlapSeconds;
    query.timespan = static_cast<int>(
        GenreWindowSeconds + PastOverlapSeconds);
    query.channelEventLimit = 160;

    // This background writer must not participate in the Core connection's
    // transaction. Use a short-lived connection to the same configured file
    // for the existing channel-cache persistence only.
    Database channelDatabase;
    const bool channelCacheReady = channelDatabase.open(config_.databasePath());
    if (!channelCacheReady)
        std::cerr << "EPG channel cache connection unavailable" << std::endl;
    VdrChannelCacheRepository channelCache(channelDatabase);

    for (const auto& backendRuntimeContext : backendRuntimeContexts_) {
        if (epgCacheWarmupStopRequested_.load()) {
            return;
        }

        if (!backendRuntimeContext || !backendRuntimeContext->epgCacheService) {
            continue;
        }

        bool channelsStored = false;
        std::size_t channelCount = 0;
        if (channelCacheReady && snapshotCacheService_) {
            const auto channels = snapshotCacheService_->cache()
                .copyChannelsForBackend(backendRuntimeContext->backendId);
            if (channels) {
                channelCount = channels->size();
                // The copy's synchronization has already ended here.
                channelsStored = channelCache.replaceChannelsForBackend(
                    backendRuntimeContext->backendId, *channels);
            }
        }

        std::cout
            << "EPG cache warmup started: reason="
            << reason
            << ", backend="
            << backendRuntimeContext->backendId
            << ", timespan="
            << query.timespan
            << ", channelEventLimit="
            << query.channelEventLimit
            << ", channelsStored="
            << (channelsStored ? "true" : "false")
            << ", channels="
            << channelCount
            << std::endl;

        // The network acquisition has no cache side effects. Keep the existing
        // shared lease for persistence and Genre, not the native provider wait.
        auto acquired = DaemonCacheRefreshExecutionGate::runOutsideLease(refreshLease, [&] {
            return backendRuntimeContext->epgCacheService->acquireBackendWindow(query);
        });
        if (epgCacheWarmupStopRequested_.load()) return;
        const EpgCacheRefreshResult result =
            backendRuntimeContext->epgCacheService->completeBackendWindow(
                backendRuntimeContext->backendId, query, std::move(acquired), true);

        bool genreIndexed = false;
        if (result.stored && !epgCacheWarmupStopRequested_.load()) {
            const std::int64_t fromTime = epgGenreEpochSeconds();
            genreIndexed = GenreBrowserApiRuntime::instance().refreshEpgIndex(
                backendRuntimeContext->backendId,
                fromTime,
                fromTime + GenreWindowSeconds,
                1024);

            if (backendRuntimeContext->epgTypeSnapshotTransport &&
                backendRuntimeContext->epgTypeSnapshotSupported)
            {
                const bool initializeSnapshot =
                    backendRuntimeContext->epgTypeSnapshotComplete ||
                    backendRuntimeContext->epgTypeSnapshotFrom <= 0 ||
                    backendRuntimeContext->epgTypeSnapshotUntil <=
                        backendRuntimeContext->epgTypeSnapshotFrom;
                if (initializeSnapshot)
                {
                    backendRuntimeContext->epgTypeSnapshotFrom = fromTime;
                    backendRuntimeContext->epgTypeSnapshotUntil =
                        fromTime + GenreWindowSeconds;
                    backendRuntimeContext->epgTypeSnapshotOffset = 0;
                    backendRuntimeContext->epgTypeSnapshotComplete = false;
                }

                processEpgTypeSnapshotPages(
                    *backendRuntimeContext, refreshLease,
                    InitialEpgTypeSnapshotPages);
            }
        }

        std::cout
            << "EPG cache warmup finished: backend="
            << backendRuntimeContext->backendId
            << ", accepted="
            << (result.accepted ? "true" : "false")
            << ", fetched="
            << (result.fetched ? "true" : "false")
            << ", stored="
            << (result.stored ? "true" : "false")
            << ", events="
            << result.eventCount
            << ", genreIndexed="
            << (genreIndexed ? "true" : "false")
            << std::endl;
    }
}

void DaemonRuntime::publishCompletedEpgMetadata()
{
    if (!snapshotChangeFeed_ || !snapshotChangeFeedService_ ||
        !liveTransportService_ || !snapshotCacheService_) return;
    for (const auto& backendId :
         EpgMetadataMaterializationQueue::instance().takeCompletedBackends()) {
        snapshotChangeFeedService_->appendChanges(
            *snapshotChangeFeed_, snapshotCacheService_->generation(),
            {VdrChangeEvent(VdrChangeType::EpgMetadataChanged)}, backendId);
        liveTransportService_->publishChangeFeedEntry(
            snapshotChangeFeed_->entries().back());
    }
}
