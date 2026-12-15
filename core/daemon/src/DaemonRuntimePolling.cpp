#include "DaemonRuntime.h"
#include "DaemonRuntimeRecordingCut.h"
#include "DaemonRuntimeRecordingMarks.h"

#include "NativeTimerCreateProductiveRuntime.h"
#include "NativeTimerDeleteProductiveRuntime.h"
#include "NativeTimerModifyProductiveRuntime.h"
#include "RestfulApiNativeTimerModifyReadbackReader.h"
#include "NativeTimerModifyReadbackVerificationService.h"
#include "NativeTimerBindingReadbackService.h"
#include "NativeTimerAbsenceReadbackExpectation.h"
#include "RestfulApiNativeTimerInventoryReader.h"
#include "VdrManagedTimerCreateReadbackEvidenceBuilder.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <type_traits>
#include <vector>

void DaemonRuntime::collectSuiteBridgeRecordingChanges(
    BackendRuntimeContext& backendRuntimeContext,
    const vdrsuite::agent::SuiteBridgeObservationSnapshot& observation,
    std::vector<VdrChangeEvent>& readyChanges)
{
    if (!observation.hasBaseline) {
        backendRuntimeContext.recordingEditingSnapshotCurrent = false;
        backendRuntimeContext.recordingHandlerSnapshotCurrent = false;
        return;
    }
    const bool snapshotCurrent =
        observation.state == vdrsuite::agent::SuiteBridgeObservationState::SnapshotCurrent;

    const bool editingCurrent = snapshotCurrent && !observation.baseline.counterOverflow;
    if (editingCurrent && (!backendRuntimeContext.recordingEditingSnapshotCurrent ||
        backendRuntimeContext.recordingEditingEpoch != observation.baseline.counterEpoch)) {
        requestDaemonRecordingCutReconciliation(backendRuntimeContext.backendId);
        requestDaemonRecordingMarksReconciliation(backendRuntimeContext.backendId);
    }
    backendRuntimeContext.recordingEditingSnapshotCurrent = editingCurrent;
    backendRuntimeContext.recordingEditingEpoch = observation.baseline.counterEpoch;

    if (backendRuntimeContext.recordingListChangeTracker.observe(
            observation.baseline.counterEpoch,
            observation.baseline.recordingList,
            snapshotCurrent,
            observation.baseline.counterOverflow)) {
        // SuiteBridge is an additional native dirty hint only.
        // Cache completion remains the sole publication authority.
        recordingCacheRefreshQueue_.request(backendRuntimeContext.backendId);
        requestDaemonRecordingCutReconciliation(backendRuntimeContext.backendId);
        requestDaemonRecordingMarksReconciliation(backendRuntimeContext.backendId);
    }

    if (backendRuntimeContext.recordingMarksChangeTracker.observe(
            observation.baseline.counterEpoch,
            observation.baseline.marksModified,
            snapshotCurrent,
            observation.baseline.counterOverflow)) {
        readyChanges.emplace_back(VdrChangeType::RecordingMarksChanged);
        requestDaemonRecordingMarksReconciliation(backendRuntimeContext.backendId);
    }

    const bool handlerCurrent = snapshotCurrent &&
        !observation.baseline.counterOverflow &&
        observation.baseline.recordingHandler.has_value();
    if (observation.baseline.recordingHandler) {
        const bool changed = backendRuntimeContext.recordingHandlerChangeTracker.observe(
            observation.baseline.counterEpoch,
            *observation.baseline.recordingHandler,
            snapshotCurrent,
            observation.baseline.counterOverflow);
        if (handlerCurrent &&
            (changed || !backendRuntimeContext.recordingHandlerSnapshotCurrent ||
             backendRuntimeContext.recordingHandlerEpoch != observation.baseline.counterEpoch)) {
            readyChanges.emplace_back(VdrChangeType::RecordingCutChanged);
            requestDaemonRecordingCutReconciliation(backendRuntimeContext.backendId);
        }
        backendRuntimeContext.recordingHandlerEpoch = observation.baseline.counterEpoch;
    }
    backendRuntimeContext.recordingHandlerSnapshotCurrent = handlerCurrent;
}

void DaemonRuntime::publishPendingSuiteBridgeRecordingHints()
{
    if (!snapshotChangeFeed_ || !snapshotChangeFeedService_ ||
        !snapshotCacheService_ || !liveTransportService_) return;
    const bool nativeHint = suiteBridgeRecordingHint_.exchange(false);
    const auto completedCuts = takeDaemonRecordingCutChanges();
    const auto completedMarks = takeDaemonRecordingMarksChanges();
    if (!nativeHint && completedCuts.empty() && completedMarks.empty()) return;

    // Same Core thread, same trackers and feed, no additional VDR poll.
    for (const auto& backendRuntimeContext : backendRuntimeContexts_) {
        std::vector<VdrChangeEvent> readyChanges;
        if (nativeHint && backendRuntimeContext->suiteBridgeAgentRuntime) {
            const auto health = backendRuntimeContext->suiteBridgeAgentRuntime->health();
            collectSuiteBridgeRecordingChanges(
                *backendRuntimeContext, health.observation, readyChanges);
        }
        if (completedCuts.count(backendRuntimeContext->backendId) != 0 &&
            std::none_of(readyChanges.begin(), readyChanges.end(), [](const auto& change) {
                return change.type() == VdrChangeType::RecordingCutChanged;
            }))
            readyChanges.emplace_back(VdrChangeType::RecordingCutChanged);
        if (completedMarks.count(backendRuntimeContext->backendId) != 0 &&
            std::none_of(readyChanges.begin(), readyChanges.end(), [](const auto& change) {
                return change.type() == VdrChangeType::RecordingMarksChanged;
            }))
            readyChanges.emplace_back(VdrChangeType::RecordingMarksChanged);
        if (readyChanges.empty()) continue;
        const int previousLatestSequenceNumber =
            snapshotChangeFeed_->latestSequenceNumber();
        snapshotChangeFeedService_->appendChanges(
            *snapshotChangeFeed_, snapshotCacheService_->generation(),
            readyChanges, backendRuntimeContext->backendId);
        for (const auto& entry : snapshotChangeFeed_->entries()) {
            if (entry.sequenceNumber() > previousLatestSequenceNumber)
                liveTransportService_->publishChangeFeedEntry(entry);
        }
    }
}

void DaemonRuntime::stopProviderPolling()
{
    providerPollingAsync_ = false;
    if (backendPollingCoordinator_) backendPollingCoordinator_->stop();
}

std::optional<std::string> DaemonRuntime::providerPollGeneration(const std::string& backendId) const
{
    if (!backendAgentRepository_) return std::string{};
    const auto started = std::chrono::steady_clock::now();
    std::optional<BackendAgentRecord> agent;
    const bool available = backendAgentRepository_->tryFindAgentForBackend(backendId, agent);
    const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - started).count();
    if (elapsed >= 250000)
        std::cerr << ("CORE_PROVIDER_GENERATION duration_us=" +
            std::to_string(elapsed) + "\n");
    if (!available) return std::nullopt;
    if (!agent) return std::string{};
    return agent->agentId + "\n" + agent->agentInstanceId + "\n" +
        std::to_string(agent->backendGeneration) +
        (agent->revoked ? ":revoked" : ":active") +
        (agent->incompatible ? ":incompatible" : ":compatible");
}

std::vector<VdrChangeEvent> DaemonRuntime::collectVdrPollingChanges(
    BackendRuntimeContext& context)
{
    std::vector<VdrChangeEvent> readyChanges;
    for (const auto& change : context.pollingService->changeEvents()) {
        if (change.type() == VdrChangeType::RecordingsChanged) {
            // Polling is also recovery when backend SSE is absent. Publish
            // recordings only after the existing folder cache has committed.
            recordingCacheRefreshQueue_.request(context.backendId);
        } else {
            readyChanges.push_back(change);
        }
    }
    return readyChanges;
}

void DaemonRuntime::publishCompletedVdrPolls()
{
    if (!providerPollingAsync_ || !backendPollingCoordinator_ ||
        !snapshotChangeFeed_ || !snapshotChangeFeedService_ ||
        !snapshotCacheService_ || !liveTransportService_) return;
    const auto completed = backendPollingCoordinator_->publishCompleted(
        [this](const std::string& id) { return providerPollGeneration(id); });
    backendPollingCoordinator_->publishCompletedReadbacks(
        [this](const std::string& id) { return providerPollGeneration(id); });
    for (const auto& context : backendRuntimeContexts_) {
        if (!context || std::find(completed.begin(), completed.end(),
                context->backendId) == completed.end()) continue;
        const auto changes = collectVdrPollingChanges(*context);
        if (changes.empty()) continue;
        const int previousLatestSequenceNumber = snapshotChangeFeed_->latestSequenceNumber();
        snapshotChangeFeedService_->appendChanges(
            *snapshotChangeFeed_, snapshotCacheService_->generation(),
            changes, context->backendId);
        for (const auto& entry : snapshotChangeFeed_->entries()) {
            if (entry.sequenceNumber() > previousLatestSequenceNumber)
                liveTransportService_->publishChangeFeedEntry(entry);
        }
    }
}

void DaemonRuntime::pollVdrAndUpdateChangeFeed()
{
    // Keep Core ownership of native mutation readback and publication.
    // During listener runtime only the ordinary snapshot provider reads
    // are acquired by independent backend workers.
    auto stageStarted = std::chrono::steady_clock::now();
    static const bool trace = [] {
        const char* value = std::getenv("VDR_SUITE_CORE_PERF_TRACE");
        return value && value[0] == '1' && value[1] == '\0';
    }();
    const auto reportSlowStage = [&stageStarted](const char* stage) {
        const auto now = std::chrono::steady_clock::now();
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            now - stageStarted);
        if (elapsed >= std::chrono::seconds(2))
            std::cerr << ("VDR_POLL_STALL phase=" + std::string(stage) +
                " duration_ms=" + std::to_string(elapsed.count()) + "\n");
        if (trace)
            std::cerr << ("CORE_PERF phase=lifecycle." + std::string(stage) +
                " duration_us=" + std::to_string(std::chrono::duration_cast<
                    std::chrono::microseconds>(now - stageStarted).count()) + "\n");
        stageStarted = now;
    };

    if (providerPollingAsync_) {
        backendPollingCoordinator_->requestAll(
            [this](const std::string& id) { return providerPollGeneration(id); },
            [this] { recordingCompletionWakeup_.notify(); });
    } else {
        backendPollingCoordinator_->pollAll();
    }
    reportSlowStage("backend_poll");

    using ReadbackLane = BackendPollingCoordinator::ReadbackLane;
    std::vector<BackendPollingCoordinator::ReadbackCandidate> readbackCandidates;
    if (providerPollingAsync_) appendWeatherReadbackCandidates(readbackCandidates);

    // Refresh unchanged, verified managed bindings well before the existing
    // five-minute public API mutation gate expires. Never use cached
    // snapshots or trigger discovery, reconciliation or a backend write.
    // The repository atomically blocks revision churn for any nonterminal
    // timer mutation, including accepted work not yet dispatched.
    if (nativeTimerBindingRepository_ && backendAgentRepository_)
    {
        const auto now = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        if (now > 210)
        {
            vdrsuite::timers::NativeTimerBindingRepositoryListResult candidates;
            bool available = true;
            if (providerPollingAsync_) {
                available = nativeTimerBindingRepository_->tryListManagedForFreshness(
                    nativeTimerRefreshCursor_, now - 180, 4, candidates);
            } else {
                candidates = nativeTimerBindingRepository_->listManagedForFreshness(
                    nativeTimerRefreshCursor_, now - 180, 4);
            }
            // Contention is not an empty page: preserve the cursor and retry
            // on the existing tick, without waiting on the listener thread.
            if (available && candidates.ok())
            {
                if (candidates.bindings.empty())
                    nativeTimerRefreshCursor_.clear();
                using Request = vdrsuite::vdr::NativeTimerModifyReadRequest;
                using Result = vdrsuite::vdr::NativeTimerModifyReadResult;
                struct PassiveRequest {
                    Request request;
                    std::string bindingId;
                    std::string bindingRevision;
                };

                // Select and copy the existing bounded batch on the Core.
                // Neither the worker nor its input owns a repository or cache.
                std::map<std::string, std::vector<PassiveRequest>> batches;
                for (const auto& binding : candidates.bindings)
                {
                    std::optional<BackendAgentRecord> agent;
                    if (providerPollingAsync_) {
                        if (!backendAgentRepository_->tryFindAgentForBackend(
                                binding.backendId, agent))
                            break; // Retry this binding, not the next cursor.
                    } else {
                        agent = backendAgentRepository_->findAgentForBackend(binding.backendId);
                    }
                    nativeTimerRefreshCursor_ = binding.nativeTimerBindingId;
                    if (!agent || agent->revoked || agent->incompatible ||
                        agent->leaseExpiresAt < now ||
                        agent->backendGeneration < binding.backendGeneration)
                        continue;

                    Request request;
                    request.backendId = binding.backendId;
                    request.backendGeneration = agent->backendGeneration;
                    request.backendNativeTimerId = binding.backendNativeTimerId;
                    request.notBefore = now;
                    batches[binding.backendId].push_back(
                        {std::move(request), binding.nativeTimerBindingId, binding.bindingRevision});
                }

                for (auto& [backendId, batch] : batches)
                {
                    for (const auto& context : backendRuntimeContexts_)
                    {
                        if (!context || !context->httpClient ||
                            context->backendId != backendId)
                            continue;
                        auto acquire = [this, http = context->httpClient.get(),
                                        requests = std::move(batch)]() mutable
                            -> BackendPollingCoordinator::ReadbackPublication
                        {
                            // Only provider I/O and copied request data here.
                            // The validated pair is reused only in this batch,
                            // never as CREATE/UPDATE/DELETE verification.
                            vdrsuite::vdr::RestfulApiNativeTimerModifyReadbackReader reader(*http);
                            vdrsuite::vdr::RestfulApiNativeTimerModifyReadbackReader::PassiveInventory inventory;
                            std::vector<std::pair<PassiveRequest, Result>> observations;
                            for (auto& item : requests)
                            {
                                auto& request = item.request;
                                request.observedAt = std::chrono::duration_cast<
                                    std::chrono::seconds>(std::chrono::system_clock::now()
                                        .time_since_epoch()).count();
                                try {
                                    auto observed = reader.readPassive(request, inventory);
                                    if (observed.ok())
                                        observations.emplace_back(std::move(item), std::move(observed));
                                } catch (const std::exception& error) {
                                    std::cerr << "[WARNING] Native Timer passive readback unavailable: "
                                              << error.what() << std::endl;
                                } catch (...) {
                                    std::cerr << "[WARNING] Native Timer passive readback failed" << std::endl;
                                }
                            }

                            // This action is only constructed by the worker.
                            // The existing Core completion drain invokes it.
                            return [this, observations = std::move(observations)] {
                                vdrsuite::timers::NativeTimerBindingReadbackService service(
                                    *nativeTimerBindingRepository_);
                                for (const auto& [item, observed] : observations)
                                {
                                    const auto& request = item.request;
                                    const auto finish = std::chrono::duration_cast<
                                        std::chrono::seconds>(std::chrono::system_clock::now()
                                            .time_since_epoch()).count();
                                    const auto stillAgent = backendAgentRepository_
                                        ->findAgentForBackend(request.backendId);
                                    if (!observed.ok() ||
                                        finish < observed.observation.observedAt ||
                                        finish - observed.observation.observedAt > 30 ||
                                        !stillAgent || stillAgent->revoked ||
                                        stillAgent->incompatible ||
                                        stillAgent->leaseExpiresAt < finish ||
                                        stillAgent->backendGeneration != request.backendGeneration)
                                        continue;

                                    // Check the selected binding in the service's
                                    // own CAS read; a separate pre-check could
                                    // race an external writer. Existing repository
                                    // nonterminal operation fence remains intact.
                                    service.applyPresentObservation(
                                        observed.observation, true,
                                        item.bindingId, item.bindingRevision);
                                }
                            };
                        };

                        if (providerPollingAsync_) {
                            const auto stamp = providerPollGeneration(backendId);
                            if (stamp)
                                readbackCandidates.push_back({
                                    backendId, ReadbackLane::passiveFreshness, "passive",
                                    *stamp, std::move(acquire)});
                        } else {
                            // Preserve the established synchronous startup path
                            // and its non-fatal passive readback failure behavior.
                            try {
                                auto publish = acquire();
                                if (publish) publish();
                            } catch (const std::exception& error) {
                                std::cerr << "[WARNING] Native Timer passive readback unavailable for backend "
                                          << backendId << ": " << error.what() << std::endl;
                            } catch (...) {
                                std::cerr << "[WARNING] Native Timer passive readback failed for backend "
                                          << backendId << std::endl;
                            }
                        }
                        break;
                    }
                }
            }
        }
    }

    reportSlowStage("native_binding_refresh");

    using NativeCreateEvidence = vdrsuite::timers::NativeTimerCreateReadbackEvidence;
    using CreateContinuation = std::function<void(const NativeCreateEvidence&)>;
    std::map<std::string, std::optional<NativeCreateEvidence>> nativeCreateReadbackCache;
    std::map<std::pair<std::string, std::uint64_t>,
        std::shared_ptr<std::vector<CreateContinuation>>> createContinuations;

    // Plan from the existing durable operation owner. No native mutation,
    // database query, cache access or lifecycle transition occurs in acquire().
    // The acquired evidence is delivered once, on the Core completion drain.
    const auto queueMutationReadback =
        [this, &readbackCandidates, &createContinuations](
            const std::string& backendId, std::uint64_t backendGeneration,
            const auto& expectation, auto acquire, auto advance)
    {
        using Evidence = typename decltype(acquire())::value_type;
        using State = vdrsuite::operations::MutationOperationState;
        const auto operation =
            mutationOperationRepository_->findById(expectation.operationId);
        if (!operation.ok() || operation.operation.backendId != backendId ||
            (operation.operation.state != State::executedUnverified &&
             operation.operation.state != State::outcomeUnknown))
            return;

        const auto stamp = providerPollGeneration(backendId);
        if (!stamp) return; // Durable verification remains pending.
        const auto continuation =
            [this, backendId, backendGeneration, expectation, advance,
             revision = operation.operation.operationRevision](const Evidence& evidence)
        {
            const auto agent = backendAgentRepository_->findAgentForBackend(backendId);
            const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            if (!agent || agent->revoked || agent->incompatible ||
                agent->backendGeneration != backendGeneration ||
                evidence.backendId != backendId ||
                evidence.backendGeneration != backendGeneration ||
                evidence.observedAt < expectation.readbackNotBefore ||
                now < evidence.observedAt || now - evidence.observedAt > 30)
                return;

            // Re-enter only this already-dispatched operation at its selected
            // durable revision. The normal verifier/CAS owns all decisions.
            advance([&](const auto& current) -> std::optional<Evidence> {
                if (current.operationId != expectation.operationId ||
                    current.operationState != expectation.operationState ||
                    current.readbackNotBefore != expectation.readbackNotBefore)
                    return std::nullopt;
                return evidence;
            }, expectation.operationId, revision);
        };

        if constexpr (std::is_same_v<Evidence, NativeCreateEvidence>) {
            // Preserve the existing one-inventory-per-backend/generation
            // CREATE reuse. Each consumer still has its exact own revision.
            auto& group = createContinuations[{backendId, backendGeneration}];
            if (!group) {
                group = std::make_shared<std::vector<CreateContinuation>>();
                readbackCandidates.push_back({
                    backendId, ReadbackLane::mutationVerification,
                    "create:" + std::to_string(backendGeneration), *stamp,
                    [acquire, group]() -> BackendPollingCoordinator::ReadbackPublication {
                        auto evidence = acquire();
                        if (!evidence) return {};
                        return [group, evidence = std::move(*evidence)] {
                            for (const auto& consume : *group) consume(evidence);
                        };
                    }});
            }
            group->push_back(continuation);
        } else {
            readbackCandidates.push_back({
                backendId, ReadbackLane::mutationVerification,
                "operation:" + expectation.operationId, *stamp,
                [acquire, continuation]() -> BackendPollingCoordinator::ReadbackPublication {
                    auto evidence = acquire();
                    if (!evidence) return {};
                    return [continuation, evidence = std::move(*evidence)] {
                        continuation(evidence);
                    };
                }});
        }
    };

    const auto advanceCreate = [this](
        const vdrsuite::daemon::NativeTimerCreateReadbackAcquirer& readback,
        const std::string& operationId, const std::string& revision)
    {
        if (!mutationOperationRepository_ || !backendAgentCommandRepository_ ||
            !backendAgentNativeTimerCreateReservationService_ ||
            !nativeTimerCreateDispatchService_ ||
            !backendAgentNativeTimerCreateActivationService_ ||
            !nativeTimerCreateReadbackVerificationService_ ||
            !timerAssignmentFulfillmentService_ ||
            !nativeTimerCreateOperationCompletionService_)
            return;
        const auto summary = vdrsuite::daemon::advanceNativeTimerCreateRuntimeOnce(
            *mutationOperationRepository_, *backendAgentCommandRepository_,
            *backendAgentNativeTimerCreateReservationService_,
            *nativeTimerCreateDispatchService_,
            *backendAgentNativeTimerCreateActivationService_,
            *nativeTimerCreateReadbackVerificationService_,
            *timerAssignmentFulfillmentService_,
            *nativeTimerCreateOperationCompletionService_,
            readback,
            std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count(),
            operationId, revision);
        for (const auto& backendId : summary.completedBackends)
            nativeTimerSnapshotRefreshPendingBackends_[backendId] =
                ++nativeTimerSnapshotRefreshSequence_;
        if (!operationId.empty() && !summary.completedBackends.empty())
            externalVdrChangeHint_.store(true);
    };

    const auto acquireNativeCreateReadback =
        [this, &nativeCreateReadbackCache, &queueMutationReadback, advanceCreate](
            const vdrsuite::timers::NativeTimerCreateReadbackExpectation& expectation)
            -> std::optional<NativeCreateEvidence>
    {
        const std::string cacheKey = expectation.backendId + ":" +
            std::to_string(expectation.backendGeneration);
        if (!providerPollingAsync_) {
            const auto cached = nativeCreateReadbackCache.find(cacheKey);
            if (cached != nativeCreateReadbackCache.end()) return cached->second;
        }

        std::optional<NativeCreateEvidence> evidence;
        const auto agent = backendAgentRepository_
            ? backendAgentRepository_->findAgentForBackend(expectation.backendId)
            : std::nullopt;
        if (!agent || agent->revoked || agent->incompatible ||
            agent->backendGeneration != expectation.backendGeneration)
            return std::nullopt;

        for (const auto& context : backendRuntimeContexts_)
        {
            if (!context || context->backendId != expectation.backendId ||
                !context->httpClient || !context->service)
                continue;
            const auto acquire =
                [http = context->httpClient.get(), service = context->service.get(),
                 backendId = expectation.backendId, generation = expectation.backendGeneration]()
                -> std::optional<NativeCreateEvidence>
            {
                const auto observedAt = std::chrono::duration_cast<std::chrono::seconds>(
                    std::chrono::system_clock::now().time_since_epoch()).count();
                if (observedAt <= 0) return std::nullopt;
                const auto timers = service->getTimers();
                vdrsuite::vdr::RestfulApiNativeTimerInventoryReader reader(*http);
                vdrsuite::vdr::RestfulApiNativeTimerInventoryReadRequest request;
                request.backendId = backendId;
                request.backendGeneration = generation;
                request.observedAt = observedAt;
                const auto inventory = reader.read(request);
                if (!inventory.ok()) return std::nullopt;
                const auto built = VdrManagedTimerCreateReadbackEvidenceBuilder::build(
                    inventory.evidence, timers);
                if (!built.ok()) return std::nullopt;
                return built.evidence;
            };
            if (providerPollingAsync_) {
                queueMutationReadback(expectation.backendId, expectation.backendGeneration,
                    expectation, acquire, advanceCreate);
                return std::nullopt;
            }
            try { evidence = acquire(); }
            catch (const std::exception& error) {
                std::cerr << "[WARNING] Native Timer CREATE readback unavailable for backend "
                          << expectation.backendId << ": " << error.what() << std::endl;
            } catch (...) {
                std::cerr << "[WARNING] Native Timer CREATE readback unavailable for backend "
                          << expectation.backendId << ": unknown exception" << std::endl;
            }
            break;
        }
        if (!providerPollingAsync_)
            nativeCreateReadbackCache.emplace(cacheKey, evidence);
        return evidence;
    };
    advanceCreate(acquireNativeCreateReadback, {}, {});

    reportSlowStage("native_timer_create");

    // Phase-64 native DELETE remains a durable Agent operation. Its strict
    // absence inventory is never substituted by a cached Timer vector.
    const auto advanceDelete = [this](
        const vdrsuite::daemon::NativeDeleteReadbackAcquirer& readback,
        const std::string& operationId, const std::string& revision)
    {
        if (!mutationOperationRepository_ || !backendAgentCommandRepository_ ||
            !backendAgentRepository_ || !nativeTimerBindingRepository_ ||
            !backendAgentNativeTimerDeleteAssignmentService_ ||
            !nativeTimerDeleteDispatchService_ ||
            !nativeTimerAbsenceReadbackVerificationService_ ||
            !nativeTimerDeleteOperationCompletionService_)
            return;
        const auto summary = vdrsuite::daemon::advanceNativeTimerDeleteRuntimeOnce(
            *mutationOperationRepository_, *backendAgentCommandRepository_,
            *backendAgentRepository_, *nativeTimerBindingRepository_,
            *backendAgentNativeTimerDeleteAssignmentService_,
            *nativeTimerDeleteDispatchService_,
            *nativeTimerAbsenceReadbackVerificationService_,
            *nativeTimerDeleteOperationCompletionService_,
            readback,
            std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count(),
            operationId, revision);
        for (const auto& backendId : summary.completedBackends)
            nativeTimerSnapshotRefreshPendingBackends_[backendId] =
                ++nativeTimerSnapshotRefreshSequence_;
        if (!operationId.empty() && !summary.completedBackends.empty())
            externalVdrChangeHint_.store(true);
    };
    const vdrsuite::daemon::NativeDeleteReadbackAcquirer acquireDelete =
        [this, &queueMutationReadback, advanceDelete](
            const vdrsuite::timers::NativeTimerAbsenceReadbackExpectation& expectation)
            -> std::optional<vdrsuite::timers::NativeTimerInventoryEvidence>
    {
        const auto agent = backendAgentRepository_->findAgentForBackend(expectation.backendId);
        if (!agent || agent->revoked || agent->incompatible ||
            agent->backendGeneration != expectation.backendGeneration)
            return std::nullopt;
        for (const auto& context : backendRuntimeContexts_)
        {
            if (!context || !context->httpClient ||
                context->backendId != expectation.backendId) continue;
            const auto acquire = [http = context->httpClient.get(), expectation]()
                -> std::optional<vdrsuite::timers::NativeTimerInventoryEvidence>
            {
                const auto observedAt = std::chrono::duration_cast<std::chrono::seconds>(
                    std::chrono::system_clock::now().time_since_epoch()).count();
                if (observedAt < expectation.readbackNotBefore) return std::nullopt;
                vdrsuite::vdr::RestfulApiNativeTimerInventoryReader reader(*http);
                vdrsuite::vdr::RestfulApiNativeTimerInventoryReadRequest request;
                request.backendId = expectation.backendId;
                request.backendGeneration = expectation.backendGeneration;
                request.observedAt = observedAt;
                const auto inventory = reader.read(request);
                if (!inventory.ok() || inventory.evidence.completeness !=
                    vdrsuite::timers::NativeTimerInventoryCompleteness::complete)
                    return std::nullopt;
                return inventory.evidence;
            };
            if (providerPollingAsync_) {
                queueMutationReadback(expectation.backendId, expectation.backendGeneration,
                    expectation, acquire, advanceDelete);
                return std::nullopt;
            }
            return acquire();
        }
        return std::nullopt;
    };
    advanceDelete(acquireDelete, {}, {});

    reportSlowStage("native_timer_delete");

    // UPDATE/TOGGLE use the same durable owner and exact current native
    // fields. An old uncertain operation may be reconciled against a newer
    // Agent generation, but positive verification remains generation-fenced.
    const auto advanceModify = [this](
        const vdrsuite::daemon::NativeModifyReadbackAcquirer& readback,
        const std::string& operationId, const std::string& revision)
    {
        if (!mutationOperationRepository_ || !backendAgentCommandRepository_ ||
            !backendAgentRepository_ || !timerIntentRepository_ ||
            !timerAssignmentRepository_ || !nativeTimerBindingRepository_ ||
            !backendAgentNativeTimerModifyAssignmentService_ ||
            !nativeTimerModifyDispatchService_ ||
            !nativeTimerModifyReadbackVerificationService_ ||
            !nativeTimerModifyOperationCompletionService_)
            return;
        const auto summary = vdrsuite::daemon::advanceNativeTimerModifyRuntimeOnce(
            *mutationOperationRepository_, *backendAgentCommandRepository_,
            *backendAgentRepository_, *timerIntentRepository_,
            *timerAssignmentRepository_, *nativeTimerBindingRepository_,
            *backendAgentNativeTimerModifyAssignmentService_,
            *nativeTimerModifyDispatchService_,
            *nativeTimerModifyReadbackVerificationService_,
            *nativeTimerModifyOperationCompletionService_,
            readback,
            std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count(),
            operationId, revision);
        for (const auto& backendId : summary.completedBackends)
            nativeTimerSnapshotRefreshPendingBackends_[backendId] =
                ++nativeTimerSnapshotRefreshSequence_;
        if (!operationId.empty() && !summary.completedBackends.empty())
            externalVdrChangeHint_.store(true);
    };
    const vdrsuite::daemon::NativeModifyReadbackAcquirer acquireModify =
        [this, &queueMutationReadback, advanceModify](
            const vdrsuite::timers::NativeTimerModifyReadbackExpectation& expectation)
            -> std::optional<vdrsuite::timers::NativeTimerObservation>
    {
        const auto& target = expectation.payload;
        const auto observedAt = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        static std::int64_t nextUnknownReadbackTraceAt = 0;
        const bool traceReadback =
            expectation.operationState ==
                vdrsuite::timers::NativeTimerReadbackOperationState::outcomeUnknown &&
            observedAt >= nextUnknownReadbackTraceAt;
        if (traceReadback) nextUnknownReadbackTraceAt = observedAt + 60;
        const auto agent = backendAgentRepository_->findAgentForBackend(target.backendId);
        if (!agent || agent->revoked || agent->incompatible ||
            agent->backendGeneration < target.backendGeneration ||
            (agent->backendGeneration != target.backendGeneration &&
             expectation.operationState !=
                 vdrsuite::timers::NativeTimerReadbackOperationState::outcomeUnknown))
        {
            if (traceReadback)
                std::cerr << "NATIVE_MODIFY_READBACK stage=agent_generation"
                          << " available=" << (agent ? 1 : 0)
                          << " generation=" << (agent ? agent->backendGeneration : 0)
                          << " expected=" << target.backendGeneration << std::endl;
            return std::nullopt;
        }
        if (observedAt < expectation.readbackNotBefore) {
            if (traceReadback)
                std::cerr << "NATIVE_MODIFY_READBACK stage=observation_time"
                          << " now=" << observedAt
                          << " not_before=" << expectation.readbackNotBefore << std::endl;
            return std::nullopt;
        }
        for (const auto& context : backendRuntimeContexts_)
        {
            if (!context || !context->httpClient || context->backendId != target.backendId)
                continue;
            vdrsuite::vdr::NativeTimerModifyReadRequest request;
            request.backendId = target.backendId;
            request.backendGeneration = agent->backendGeneration;
            request.backendNativeTimerId = target.backendNativeTimerId;
            request.notBefore = expectation.readbackNotBefore;
            request.allowIdentityChange =
                target.kind == vdrsuite::timers::NativeTimerModifyKind::update;
            if (request.allowIdentityChange)
                request.expectedSpecification = target.expectedSpecification;

            const auto acquire = [http = context->httpClient.get(), request, traceReadback]()
                -> std::optional<vdrsuite::timers::NativeTimerObservation>
            {
                auto liveRequest = request;
                liveRequest.observedAt = std::chrono::duration_cast<std::chrono::seconds>(
                    std::chrono::system_clock::now().time_since_epoch()).count();
                vdrsuite::vdr::RestfulApiNativeTimerModifyReadbackReader reader(*http);
                const auto read = reader.read(liveRequest);
                if (traceReadback)
                    std::cerr << "NATIVE_MODIFY_READBACK stage=reader"
                              << " status=" << static_cast<int>(read.status)
                              << " backend=" << request.backendId << std::endl;
                if (read.ok()) return read.observation;
                return std::nullopt;
            };
            if (providerPollingAsync_) {
                queueMutationReadback(target.backendId, agent->backendGeneration,
                    expectation, acquire, advanceModify);
                return std::nullopt;
            }
            return acquire();
        }
        if (traceReadback)
            std::cerr << "NATIVE_MODIFY_READBACK stage=no_http_context"
                      << " backend=" << target.backendId << std::endl;
        return std::nullopt;
    };
    advanceModify(acquireModify, {}, {});

    reportSlowStage("native_timer_modify");

    // RESTfulAPI's change-state counter can remain unchanged for a
    // SuiteBridge-originated native mutation. Once its durable operation
    // succeeded, refresh the legacy snapshot explicitly; otherwise Public v1
    // compares a new verified binding with an old cached Timer and returns
    // 503 indefinitely. Retain the exact affected backends until each
    // has succeeded; unrelated or already refreshed providers need no read.
    std::set<std::string> refreshedNativeTimerBackends;
    if (!nativeTimerSnapshotRefreshPendingBackends_.empty() &&
        snapshotCacheService_ && backendAgentRepository_)
    {
        for (const auto& context : backendRuntimeContexts_)
        {
            if (!context || !context->httpClient || !context->service ||
                !nativeTimerSnapshotRefreshPendingBackends_.count(context->backendId))
                continue;
            const auto agent =
                backendAgentRepository_->findAgentForBackend(context->backendId);
            if (!agent || agent->revoked || agent->incompatible ||
                agent->backendGeneration == 0)
            {
                continue;
            }
            try
            {
                const auto backendId = context->backendId;
                const auto ticket = nativeTimerSnapshotRefreshPendingBackends_.at(backendId);
                const auto revision =
                    snapshotCacheService_->cache().revisionForBackend(backendId);
                const auto backendGeneration = agent->backendGeneration;
                struct AcquiredTimers {
                    std::int64_t observedAt = 0;
                    std::vector<VdrTimer> timers;
                };

                // Worker reads only the native provider, not the live snapshot,
                // Agent repository or operation state.
                const auto acquire =
                    [http = context->httpClient.get(), service = context->service.get(),
                     backendId, backendGeneration]() -> std::optional<AcquiredTimers>
                {
                    vdrsuite::vdr::RestfulApiNativeTimerInventoryReader reader(*http);
                    vdrsuite::vdr::RestfulApiNativeTimerInventoryReadRequest request;
                    request.backendId = backendId;
                    request.backendGeneration = backendGeneration;
                    request.observedAt = std::chrono::duration_cast<
                        std::chrono::seconds>(std::chrono::system_clock::now()
                            .time_since_epoch()).count();
                    const auto inventory = reader.read(request);
                    if (!inventory.ok()) return std::nullopt;

                    auto timers = service->getTimers();
                    std::set<std::string> liveIds;
                    for (const auto& timer : timers)
                        liveIds.insert(timer.id);
                    const std::set<std::string> inventoryIds(
                        inventory.evidence.backendNativeTimerIds.begin(),
                        inventory.evidence.backendNativeTimerIds.end());
                    if (timers.size() != inventoryIds.size() || liveIds != inventoryIds)
                        return std::nullopt;
                    return AcquiredTimers{request.observedAt, std::move(timers)};
                };

                // Invoked only by the serial owner, after acquisition. Do not
                // acknowledge a later operation or overwrite a newer Timer
                // domain/full snapshot/reset with the older observation.
                const auto publish =
                    [this, backendId, backendGeneration, ticket, revision](
                        const AcquiredTimers& result) -> bool
                {
                    const auto pending =
                        nativeTimerSnapshotRefreshPendingBackends_.find(backendId);
                    if (pending == nativeTimerSnapshotRefreshPendingBackends_.end() ||
                        pending->second != ticket)
                        return false;
                    const auto stillAgent =
                        backendAgentRepository_->findAgentForBackend(backendId);
                    const auto now = std::chrono::duration_cast<
                        std::chrono::seconds>(std::chrono::system_clock::now()
                            .time_since_epoch()).count();
                    if (!stillAgent || stillAgent->revoked || stillAgent->incompatible ||
                        stillAgent->backendGeneration != backendGeneration ||
                        now < result.observedAt || now - result.observedAt > 30)
                        return false;
                    const auto current =
                        snapshotCacheService_->cache().revisionForBackend(backendId);
                    if (current.reset != revision.reset ||
                        current.full != revision.full ||
                        current.timers != revision.timers)
                        return false;
                    snapshotCacheService_->updateTimersForBackend(backendId, result.timers);
                    nativeTimerSnapshotRefreshPendingBackends_.erase(backendId);
                    return true;
                };

                if (providerPollingAsync_) {
                    const auto stamp = providerPollGeneration(backendId);
                    if (!stamp) continue;
                    readbackCandidates.push_back({
                        backendId, ReadbackLane::explicitSnapshot, "snapshot",
                        *stamp,
                        [this, acquire, publish, backendId]()
                            -> BackendPollingCoordinator::ReadbackPublication {
                            auto result = acquire();
                            if (!result) return {};
                            return [this, publish, backendId, result = std::move(*result)] {
                                if (!publish(result)) return;
                                const int previous = snapshotChangeFeed_->latestSequenceNumber();
                                snapshotChangeFeedService_->appendChanges(
                                    *snapshotChangeFeed_, snapshotCacheService_->generation(),
                                    {VdrChangeEvent(VdrChangeType::TimersChanged)}, backendId);
                                for (const auto& entry : snapshotChangeFeed_->entries()) {
                                    if (entry.sequenceNumber() > previous)
                                        liveTransportService_->publishChangeFeedEntry(entry);
                                }
                            };
                        }});
                } else {
                    const auto result = acquire();
                    if (result && publish(*result))
                        refreshedNativeTimerBackends.insert(backendId);
                }
            }
            catch (const std::exception& error)
            {
                std::cerr << "[WARNING] Native Timer snapshot refresh unavailable "
                          << "for backend " << context->backendId << ": "
                          << error.what() << std::endl;
            }
            catch (...)
            {
                std::cerr << "[WARNING] Native Timer snapshot refresh failed "
                          << "for backend " << context->backendId << std::endl;
            }
        }
    }

    if (providerPollingAsync_)
        backendPollingCoordinator_->requestReadbacks(
            std::move(readbackCandidates), [this] { recordingCompletionWakeup_.notify(); });
    reportSlowStage("timer_snapshot_refresh");

    for (const auto& backendRuntimeContext : backendRuntimeContexts_) {
        const int previousLatestSequenceNumber =
            snapshotChangeFeed_->latestSequenceNumber();

        // In listener mode only the completion drain consumes provider hints.
        // Do not republish a previous cycle's changeEvents on maintenance ticks.
        std::vector<VdrChangeEvent> readyChanges;
        if (!providerPollingAsync_)
            readyChanges = collectVdrPollingChanges(*backendRuntimeContext);

        if (backendRuntimeContext->suiteBridgeAgentRuntime) {
            const auto health =
                backendRuntimeContext->suiteBridgeAgentRuntime->health();
            const auto& observation = health.observation;

            if (embeddedBackendLifecycleService_) {
                const std::int64_t lifecycleNow =
                    std::chrono::duration_cast<std::chrono::seconds>(
                        std::chrono::system_clock::now()
                            .time_since_epoch()).count();
                const bool healthy =
                    health.running &&
                    observation.state ==
                        vdrsuite::agent::SuiteBridgeObservationState::SnapshotCurrent;
                embeddedBackendLifecycleService_->maintainBackend(
                    backendRuntimeContext->backendId,
                    healthy,
                    lifecycleNow);
            }

            collectSuiteBridgeRecordingChanges(
                *backendRuntimeContext, observation, readyChanges);
        }

        if (refreshedNativeTimerBackends.count(
                backendRuntimeContext->backendId) != 0 &&
            std::none_of(
                readyChanges.begin(), readyChanges.end(),
                [](const VdrChangeEvent& event) {
                    return event.type() == VdrChangeType::TimersChanged;
                }))
        {
            readyChanges.emplace_back(VdrChangeType::TimersChanged);
        }

        snapshotChangeFeedService_->appendChanges(
            *snapshotChangeFeed_,
            snapshotCacheService_->generation(),
            readyChanges,
            backendRuntimeContext->backendId);

        for (const auto& entry : snapshotChangeFeed_->entries()) {
            if (entry.sequenceNumber() > previousLatestSequenceNumber) {
                liveTransportService_->publishChangeFeedEntry(entry);
            }
        }
    }
    reportSlowStage("change_feed");
}
