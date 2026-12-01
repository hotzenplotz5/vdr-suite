#include "DaemonRuntimeRecordingCut.h"
#include "RecordingEditingReconciliationSchedule.h"

#include "BackendAccessPolicy.h"
#include "BackendAgentCommandDelivery.h"
#include "BackendAgentLifecycle.h"
#include "BackendAgentRecordingCutAssignment.h"
#include "BackendAgentRecordingCutPayload.h"
#include "BackendRegistryService.h"
#include "DaemonRecordingCutReconciliation.h"
#include "RecordingCutApiRuntime.h"
#include "SuiteBridgeRecordingCutStateResolver.h"
#include "VdrRecordingNativeIdentity.h"

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <utility>
#include <string>
#include <thread>

namespace
{
std::mutex recordingCutReconciliationMutex;
std::condition_variable recordingCutReconciliationCv;
bool recordingCutReconciliationStopRequested = false;
std::thread recordingCutReconciliationThread;
const std::vector<std::unique_ptr<BackendRuntimeContext>>*
    recordingCutReconciliationRuntimeContexts = nullptr;
BackendAgentCommandRepository* recordingCutReconciliationCommands = nullptr;
std::set<std::string> recordingCutReconciliationRequests;
std::set<std::string> recordingCutChangedBackends;
std::function<void()> recordingCutChangedWakeup;

std::int64_t nowSeconds()
{
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

bool exactReplayRequest(
    const RecordingCutStartRequest& request,
    const BackendAgentCommandAssignment& assignment,
    const vdrsuite::agent::BackendAgentRecordingCutPayload& payload)
{
    return backendAgentCommandValidAssignment(assignment) &&
        assignment.commandType ==
            vdrsuite::agent::kBackendAgentRecordingCutCommandType &&
        assignment.verificationPolicy == "readback_required" &&
        assignment.operationId == request.operationId &&
        assignment.backendId == request.backendId &&
        payload.operationRevision == request.operationRevision &&
        payload.recordingKey == request.recordingKey &&
        payload.expectedMarksRevision == request.expectedMarksRevision &&
        payload.backendId == request.backendId &&
        payload.backendGeneration == assignment.backendGeneration;
}

RequestSecurityContext systemContext()
{
    RequestSecurityContext context;
    context.requestId = backendAgentGenerateOpaqueId("req_cut_", 8);
    context.correlationId = context.requestId;
    context.authenticationState = AuthenticationState::Authenticated;
    context.actor = ActorIdentity{
        "system:recording-cut-runtime",
        ActorType::System,
        "Recording cut control-plane runtime",
        true};
    context.permissionGrantResolution = PermissionGrantResolutionState::Resolved;
    return context;
}

SuiteBridgeRecordingCutStateResolver* recordingCutStateResolverForBackend(
    const std::vector<std::unique_ptr<BackendRuntimeContext>>& runtimeContexts,
    const std::string& backendId)
{
    for (const auto& backendRuntimeContext : runtimeContexts)
    {
        if (!backendRuntimeContext || backendRuntimeContext->backendId != backendId)
            continue;
        if (!backendRuntimeContext->suiteBridgeAgentRuntime)
            return nullptr;

        const auto health = backendRuntimeContext->suiteBridgeAgentRuntime->health();
        if (!health.running || !health.observation.hasDiscovery ||
            !health.observation.discovery.capabilityAvailable(
                "recording-cut-state"))
        {
            return nullptr;
        }

        return backendRuntimeContext->ensureRecordingCutStateResolver();
    }
    return nullptr;
}

void reconcileRecordingCutsOnce(
    const std::vector<std::unique_ptr<BackendRuntimeContext>>& runtimeContexts,
    BackendAgentCommandRepository& commands,
    const BackendRuntimeContext& context,
    RecordingEditingReconciliationSchedule& schedule)
{
    const auto& backendId = context.backendId;
    bool querySucceeded = false;
    const auto candidates = commands.recordingCutReconciliationCandidates(backendId, &querySucceeded);
    if (!querySucceeded) { schedule.schedule(backendId, nowSeconds() + 5); return; }
    if (candidates.empty()) return;
    const auto* bridge = context.suiteBridgeAgentRuntime.get();
    const auto observation = bridge ? bridge->health().observation : vdrsuite::agent::SuiteBridgeObservationSnapshot{};
    const bool nativeHintsAvailable = observation.hasBaseline &&
        observation.state == vdrsuite::agent::SuiteBridgeObservationState::SnapshotCurrent &&
        !observation.baseline.counterOverflow && observation.baseline.recordingHandler.has_value();
    for (const auto& candidate : candidates)
    {
        SuiteBridgeRecordingCutStateResolver* const resolver =
            recordingCutStateResolverForBackend(
                runtimeContexts,
                candidate.assignment.backendId);
        if (resolver == nullptr) { schedule.schedule(backendId, nowSeconds() + 5); continue; }

        const VdrRecordingNativeCutState state =
            resolver->resolve(candidate.recordingKey);
        if (!daemonRecordingCutResultMatches(
                candidate.recordingKey,
                candidate.editedRecordingKey,
                state))
        {
            if (!nativeHintsAvailable || state.availability == VdrRecordingNativeCutStateAvailability::TransportError ||
                state.availability == VdrRecordingNativeCutStateAvailability::InvalidPayload)
                schedule.schedule(backendId, nowSeconds() + 5);
            continue;
        }

        BackendAgentRecordingCutVerification verification;
        std::string reasonCode;
        if (commands.verifyRecordingCutResult(
            candidate.assignment.commandId,
            candidate.assignment.requestFingerprint,
            candidate.recordingKey,
            candidate.expectedMarksRevision,
            candidate.editedRecordingKey,
            nowSeconds(),
            verification,
            reasonCode))
            notifyDaemonRecordingCutChanged(backendId);
        else if (!nativeHintsAvailable || reasonCode == "recording_cut_readback_repository_error" ||
                 reasonCode.find("provider") != std::string::npos)
            schedule.schedule(backendId, nowSeconds() + 5);
    }
}

void stopRecordingCutReconciliation()
{
    {
        std::lock_guard<std::mutex> lock(recordingCutReconciliationMutex);
        recordingCutReconciliationStopRequested = true;
    }
    recordingCutReconciliationCv.notify_all();
    if (recordingCutReconciliationThread.joinable())
        recordingCutReconciliationThread.join();

    std::lock_guard<std::mutex> lock(recordingCutReconciliationMutex);
    recordingCutReconciliationRuntimeContexts = nullptr;
    recordingCutReconciliationCommands = nullptr;
    recordingCutReconciliationRequests.clear();
    recordingCutChangedBackends.clear();
    recordingCutChangedWakeup = {};
}

void startRecordingCutReconciliation(
    const std::vector<std::unique_ptr<BackendRuntimeContext>>& runtimeContexts,
    BackendAgentCommandRepository& commands,
    std::function<void()> onChanged)
{
    stopRecordingCutReconciliation();
    {
        std::lock_guard<std::mutex> lock(recordingCutReconciliationMutex);
        recordingCutReconciliationStopRequested = false;
        recordingCutReconciliationRuntimeContexts = &runtimeContexts;
        recordingCutReconciliationCommands = &commands;
        recordingCutChangedWakeup = std::move(onChanged);
        for (const auto& context : runtimeContexts)
            if (context)
                recordingCutReconciliationRequests.insert(context->backendId);
    }

    recordingCutReconciliationThread = std::thread([]() {
        RecordingEditingReconciliationSchedule schedule;
        std::unique_lock<std::mutex> lock(recordingCutReconciliationMutex);
        while (!recordingCutReconciliationStopRequested)
        {
            const auto* runtimeContexts = recordingCutReconciliationRuntimeContexts;
            auto* commands = recordingCutReconciliationCommands;
            const auto requested = schedule.take(recordingCutReconciliationRequests, nowSeconds());
            lock.unlock();
            if (runtimeContexts && commands && !requested.empty())
            {
                for (const auto& context : *runtimeContexts)
                {
                    if (!context || requested.count(context->backendId) == 0) continue;
                    reconcileRecordingCutsOnce(*runtimeContexts, *commands, *context, schedule);
                    if (context->embeddedCutRuntime)
                    {
                        const auto result = context->embeddedCutRuntime->reconcileAccepted(nowSeconds());
                        if (result.changed) notifyDaemonRecordingCutChanged(context->backendId);
                        schedule.schedule(context->backendId, result.nextCheckAt);
                        const auto* bridge = context->suiteBridgeAgentRuntime.get();
                        const auto observation = bridge ? bridge->health().observation : vdrsuite::agent::SuiteBridgeObservationSnapshot{};
                        if (result.pending && (!observation.hasBaseline ||
                            observation.state != vdrsuite::agent::SuiteBridgeObservationState::SnapshotCurrent ||
                            observation.baseline.counterOverflow || !observation.baseline.recordingHandler))
                            schedule.schedule(context->backendId, nowSeconds() + 5);
                    }
                }
            }
            lock.lock();
            schedule.wait(recordingCutReconciliationCv, lock, [] {
                return recordingCutReconciliationStopRequested || !recordingCutReconciliationRequests.empty();
            });
        }
    });
}
}

void notifyDaemonRecordingCutChanged(const std::string& backendId)
{
    if (backendId.empty()) return;
    std::function<void()> wakeup;
    {
        std::lock_guard<std::mutex> lock(recordingCutReconciliationMutex);
        if (recordingCutReconciliationStopRequested || !recordingCutReconciliationRuntimeContexts) return;
        if (recordingCutChangedBackends.empty()) wakeup = recordingCutChangedWakeup;
        recordingCutChangedBackends.insert(backendId);
    }
    if (wakeup) wakeup();
}

void requestDaemonRecordingCutReconciliation(const std::string& backendId)
{
    if (backendId.empty()) return;
    {
        std::lock_guard<std::mutex> lock(recordingCutReconciliationMutex);
        if (recordingCutReconciliationStopRequested ||
            !recordingCutReconciliationRuntimeContexts) return;
        recordingCutReconciliationRequests.insert(backendId);
    }
    recordingCutReconciliationCv.notify_one();
}

std::set<std::string> takeDaemonRecordingCutChanges()
{
    std::lock_guard<std::mutex> lock(recordingCutReconciliationMutex);
    auto changed = std::move(recordingCutChangedBackends);
    recordingCutChangedBackends.clear();
    return changed;
}

std::string daemonRecordingCutDeleteBlockReason(
    VdrRecordingCacheRepository& recordingCacheRepository,
    const std::vector<std::unique_ptr<BackendRuntimeContext>>& backendRuntimeContexts,
    const std::string& backendId,
    const std::string& recordingId)
{
    if (recordingId.empty())
        return "recording_identity_unavailable_delete_blocked";

    const std::string normalizedBackendId =
        backendId.empty() ? "default" : backendId;

    const auto recordings =
        recordingCacheRepository.findAllForBackend(
            normalizedBackendId);

    const VdrRecording* selected = nullptr;
    std::size_t matches = 0U;
    for (const auto& recording : recordings)
    {
        if (recording.backendId != normalizedBackendId ||
            recording.id != recordingId)
        {
            continue;
        }

        selected = &recording;
        ++matches;
    }

    if (matches != 1U || selected == nullptr ||
        selected->backendNativeId.empty())
    {
        return "recording_identity_unavailable_delete_blocked";
    }

    const std::string recordingKey =
        VdrRecordingNativeIdentity::keyForNativeId(
            selected->backendNativeId);
    if (!VdrRecordingNativeIdentity::isValidKey(recordingKey))
        return "recording_identity_unavailable_delete_blocked";

    for (const auto& context : backendRuntimeContexts)
    {
        if (!context ||
            context->backendId != normalizedBackendId)
        {
            continue;
        }

        if (context->embeddedCutRuntime)
        {
            // The embedded local owner has a durable operation journal.
            // Do not mix it with transient RCUT handler/destination facts:
            // the journal is the destructive-action truth for this path.
            return context->embeddedCutRuntime->deleteBlockReason(
                recordingKey);
        }

        if (!context->suiteBridgeAgentRuntime)
            return "recording_cut_state_unavailable_delete_blocked";

        const auto health =
            context->suiteBridgeAgentRuntime->health();
        if (!health.running ||
            !health.observation.hasDiscovery ||
            !health.observation.discovery.capabilityAvailable(
                "recording-cut-state"))
        {
            return "recording_cut_state_unavailable_delete_blocked";
        }

        SuiteBridgeRecordingCutStateResolver* const resolver =
            context->ensureRecordingCutStateResolver();
        if (resolver == nullptr)
            return "recording_cut_state_unavailable_delete_blocked";

        const VdrRecordingNativeCutState state =
            resolver->resolve(recordingKey);

        if (state.availability ==
                VdrRecordingNativeCutStateAvailability::TransportError ||
            state.availability ==
                VdrRecordingNativeCutStateAvailability::InvalidPayload)
        {
            return "recording_cut_state_unavailable_delete_blocked";
        }

        if (daemonRecordingCutStateBlocksSourceDelete(state))
            return "recording_cut_active_delete_blocked";

        return std::string();
    }

    return "recording_cut_state_unavailable_delete_blocked";
}

bool configureDaemonRecordingCutRuntime(
    VdrRecordingCacheRepository& recordingCacheRepository,
    const std::vector<std::unique_ptr<BackendRuntimeContext>>& backendRuntimeContexts,
    BackendRegistryService& backendRegistryService,
    BackendAccessPolicy& backendAccessPolicy,
    BackendAgentRepository& backendAgentRepository,
    BackendAgentCommandRepository& backendAgentCommandRepository,
    std::function<void()> onChanged)
{
    VdrRecordingCacheRepository* const recordingCache =
        &recordingCacheRepository;
    const auto* const runtimeContexts = &backendRuntimeContexts;
    BackendRegistryService* const registry = &backendRegistryService;
    BackendAccessPolicy* const accessPolicy = &backendAccessPolicy;
    BackendAgentRepository* const agents = &backendAgentRepository;
    BackendAgentCommandRepository* const commands =
        &backendAgentCommandRepository;

    if (!commands->ensureRecordingCutReconciliationSchema())
        return false;

    const bool configured = RecordingCutApiRuntime::instance().configure(
        [recordingCache](const std::string& backendId) {
            return recordingCache->findAllForBackend(backendId);
        },
        [runtimeContexts](const std::string& backendId) {
            for (const auto& backendRuntimeContext : *runtimeContexts)
            {
                if (!backendRuntimeContext ||
                    backendRuntimeContext->backendId != backendId)
                {
                    continue;
                }

                if (!backendRuntimeContext->suiteBridgeAgentRuntime)
                {
                    return RecordingCutBackendAccess{
                        RecordingCutBackendAvailability::CapabilityUnavailable,
                        nullptr};
                }

                const auto health =
                    backendRuntimeContext->suiteBridgeAgentRuntime->health();
                if (!health.running || !health.observation.hasDiscovery ||
                    !health.observation.discovery.capabilityAvailable(
                        "recording-cut-state"))
                {
                    return RecordingCutBackendAccess{
                        RecordingCutBackendAvailability::CapabilityUnavailable,
                        nullptr};
                }

                SuiteBridgeRecordingCutStateResolver* resolver =
                    backendRuntimeContext->ensureRecordingCutStateResolver();
                if (resolver == nullptr)
                {
                    return RecordingCutBackendAccess{
                        RecordingCutBackendAvailability::CapabilityUnavailable,
                        nullptr};
                }

                return RecordingCutBackendAccess{
                    RecordingCutBackendAvailability::Available,
                    resolver};
            }

            return RecordingCutBackendAccess{
                RecordingCutBackendAvailability::BackendNotFound,
                nullptr};
        },
        [registry, accessPolicy](const std::string& backendId) {
            const BackendAccessDecision decision =
                accessPolicy->canWriteToBackend(*registry, backendId);
            RecordingCutBackendWriteAccess access;
            access.allowed = decision.allowed;
            if (decision.allowed)
            {
                access.statusCode = 200;
                access.reasonCode = "recording_cut_backend_write_allowed";
            }
            else if (!decision.backendFound)
            {
                access.statusCode = 404;
                access.reasonCode = "backend_not_found";
            }
            else if (decision.readOnly)
            {
                access.statusCode = 403;
                access.reasonCode = "backend_read_only";
            }
            else
            {
                access.statusCode = 409;
                access.reasonCode = "backend_write_unavailable";
            }
            return access;
        },
        [agents, commands, runtimeContexts](const RecordingCutStartRequest& request) {
            RecordingCutDispatchResult dispatch;
            const auto existing = commands->findAssignmentForOperation(
                request.backendId,
                request.operationId,
                vdrsuite::agent::kBackendAgentRecordingCutCommandType);
            vdrsuite::agent::BackendAgentRecordingCutPayload existingPayload;
            if (existing.has_value())
            {
                std::string reasonCode;
                if (!vdrsuite::agent::backendAgentRecordingCutParsePayload(
                        existing->payload, existingPayload, reasonCode) ||
                    !exactReplayRequest(request, *existing, existingPayload))
                {
                    dispatch.reasonCode = "recording_cut_assignment_conflict";
                    return dispatch;
                }

                const auto verification =
                    commands->recordingCutVerificationForOperation(
                        request.backendId,
                        request.operationId);
                if (verification.present)
                {
                    if (verification.commandId != existing->commandId ||
                        verification.requestFingerprint !=
                            existing->requestFingerprint ||
                        verification.recordingKey != request.recordingKey ||
                        verification.expectedMarksRevision !=
                            request.expectedMarksRevision ||
                        !VdrRecordingNativeIdentity::isValidKey(
                            verification.editedRecordingKey))
                    {
                        dispatch.reasonCode =
                            "recording_cut_verification_conflict";
                        return dispatch;
                    }
                    dispatch.accepted = true;
                    dispatch.replayed = true;
                    dispatch.verified = true;
                    dispatch.reasonCode = "recording_cut_verified_replayed";
                    dispatch.commandId = existing->commandId;
                    dispatch.requestFingerprint = existing->requestFingerprint;
                    dispatch.editedRecordingKey =
                        verification.editedRecordingKey;
                    return dispatch;
                }
            }
            else
            {
                /*
                 * The configured local SuiteBridge backend owns its mutation
                 * directly in the daemon. Existing legacy Control-Plane
                 * assignments above remain on their original replay path.
                 */
                for (const auto& context : *runtimeContexts)
                {
                    if (!context ||
                        context->backendId != request.backendId ||
                        !context->suiteBridgeAgentRuntime)
                    {
                        continue;
                    }

                    if (!context->embeddedCutRuntime)
                    {
                        dispatch.reasonCode =
                            "recording_cut_journal_unavailable";
                        return dispatch;
                    }

                    const auto result = context->embeddedCutRuntime->dispatch(request);
                    if ((result.accepted && !result.verified) || result.reasonCode == "recording_cut_journal_unavailable")
                        requestDaemonRecordingCutReconciliation(request.backendId);
                    return result;
                }
            }

            if (!existing.has_value() && request.replayOnly)
            {
                dispatch.reasonCode = "recording_cut_assignment_not_found";
                return dispatch;
            }

            const auto agent = agents->findAgentForBackend(request.backendId);
            if (!agent.has_value())
            {
                dispatch.reasonCode = "active_agent_lease_required";
                return dispatch;
            }

            const std::int64_t now = nowSeconds();
            vdrsuite::agent::BackendAgentRecordingCutAssignmentRequest
                assignmentRequest;
            assignmentRequest.operationId = request.operationId;
            assignmentRequest.operationRevision = request.operationRevision;
            assignmentRequest.recordingKey = request.recordingKey;
            assignmentRequest.expectedMarksRevision =
                request.expectedMarksRevision;
            assignmentRequest.backendId = request.backendId;
            assignmentRequest.backendGeneration = agent->backendGeneration;
            assignmentRequest.controlPlaneClaimedAt = existing.has_value()
                ? existingPayload.controlPlaneClaimedAt
                : now;

            vdrsuite::agent::BackendAgentRecordingCutAssignmentService
                assignmentService(*commands, *agents);
            const auto assigned = assignmentService.assign(
                systemContext(),
                assignmentRequest,
                now,
                now + 300);
            dispatch.accepted = assigned.accepted;
            dispatch.replayed = assigned.replayed;
            dispatch.reasonCode = assigned.reasonCode;
            if (request.replayOnly && assigned.accepted && !assigned.replayed)
            {
                dispatch.accepted = false;
                dispatch.reasonCode = "recording_cut_replay_probe_invalid";
                return dispatch;
            }
            if (assigned.accepted)
            {
                dispatch.commandId = assigned.assignment.commandId;
                dispatch.requestFingerprint =
                    assigned.assignment.requestFingerprint;
            }
            return dispatch;
        },
        [runtimeContexts, commands](
            const std::string& backendId,
            const std::string& recordingKey) {
            for (const auto& context : *runtimeContexts)
            {
                if (!context ||
                    context->backendId != backendId)
                {
                    continue;
                }

                if (context->embeddedCutRuntime)
                    return context->embeddedCutRuntime->operationState(
                        recordingKey);
                break;
            }

            for (const auto& candidate :
                    commands->recordingCutReconciliationCandidates())
            {
                if (candidate.assignment.backendId == backendId &&
                    candidate.recordingKey == recordingKey)
                {
                    return std::string("accepted");
                }
            }

            return std::string("none");
        },
        [runtimeContexts, commands](const std::string& backendId,
            const std::string& recordingKey, const std::string& operationId) {
            RecordingCutDispatchResult result;
            const auto existing = commands->findAssignmentForOperation(
                backendId, operationId, vdrsuite::agent::kBackendAgentRecordingCutCommandType);
            if (!existing) {
                for (const auto& context : *runtimeContexts) {
                    if (context && context->backendId == backendId && context->embeddedCutRuntime)
                    {
                        const auto result = context->embeddedCutRuntime->readOperation(recordingKey, operationId);
                        if ((result.accepted && !result.verified) || result.reasonCode == "recording_cut_journal_unavailable")
                            requestDaemonRecordingCutReconciliation(backendId);
                        return result;
                    }
                }
                result.reasonCode = "recording_cut_assignment_not_found";
                return result;
            }
            vdrsuite::agent::BackendAgentRecordingCutPayload payload;
            std::string reason;
            if (!backendAgentCommandValidAssignment(*existing) ||
                !vdrsuite::agent::backendAgentRecordingCutParsePayload(existing->payload, payload, reason) ||
                payload.backendId != backendId || payload.recordingKey != recordingKey ||
                payload.backendGeneration != existing->backendGeneration) {
                result.reasonCode = "recording_cut_assignment_not_found";
                return result;
            }
            const auto verification = commands->recordingCutVerificationForOperation(backendId, operationId);
            if (verification.present) {
                if (verification.commandId != existing->commandId ||
                    verification.requestFingerprint != existing->requestFingerprint ||
                    verification.recordingKey != recordingKey ||
                    verification.expectedMarksRevision != payload.expectedMarksRevision ||
                    !vdrsuite::agent::backendAgentRecordingCutRevisionTokenValid(verification.editedRecordingKey)) {
                    result.reasonCode = "recording_cut_verification_conflict";
                    return result;
                }
                result.verified = true;
                result.editedRecordingKey = verification.editedRecordingKey;
            } else {
                const auto receipt = commands->resultForCommand(existing->commandId);
                if (receipt && receipt->requestFingerprint == existing->requestFingerprint &&
                    receipt->resultCategory == "rejected" &&
                    receipt->dispatchState == "not_started" &&
                    receipt->verificationState == "verified" && receipt->retryClassification == "none") {
                    result.reasonCode = "recording_cut_rejected";
                    return result;
                }
            }
            result.accepted = result.replayed = true;
            result.commandId = existing->commandId;
            result.requestFingerprint = existing->requestFingerprint;
            return result;
        });

    if (!configured) return false;
    startRecordingCutReconciliation(
        backendRuntimeContexts,
        backendAgentCommandRepository,
        std::move(onChanged));
    return true;
}

void resetDaemonRecordingCutRuntime()
{
    stopRecordingCutReconciliation();
    RecordingCutApiRuntime::instance().reset();
}
