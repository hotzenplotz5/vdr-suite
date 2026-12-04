#include "DaemonRuntimeRecordingMarks.h"
#include "RecordingEditingReconciliationSchedule.h"

#include "BackendAccessPolicy.h"
#include "BackendAgentCommandDelivery.h"
#include "BackendAgentLifecycle.h"
#include "BackendAgentRecordingMarksModifyAssignment.h"
#include "BackendAgentRecordingMarksModifyPayload.h"
#include "BackendRegistryService.h"
#include "RecordingMarksApiRuntime.h"

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

namespace
{
std::mutex recordingMarksReconciliationMutex;
std::condition_variable recordingMarksReconciliationCv;
bool recordingMarksReconciliationStopRequested = false;
std::thread recordingMarksReconciliationThread;
const std::vector<std::unique_ptr<BackendRuntimeContext>>*
    recordingMarksReconciliationRuntimeContexts = nullptr;
BackendAgentCommandRepository* recordingMarksReconciliationCommands = nullptr;
std::set<std::string> recordingMarksReconciliationRequests;
std::set<std::string> recordingMarksChangedBackends;
std::function<void()> recordingMarksChangedWakeup;

std::int64_t nowSeconds()
{
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

vdrsuite::agent::BackendAgentRecordingMarksModifyKind mutationKind(
    RecordingMarksMutationKind kind)
{
    using AgentKind =
        vdrsuite::agent::BackendAgentRecordingMarksModifyKind;
    switch (kind)
    {
    case RecordingMarksMutationKind::Add: return AgentKind::add;
    case RecordingMarksMutationKind::Delete: return AgentKind::deleteMark;
    case RecordingMarksMutationKind::Move: return AgentKind::move;
    case RecordingMarksMutationKind::Reset: return AgentKind::reset;
    case RecordingMarksMutationKind::Replace: return AgentKind::replace;
    }
    return AgentKind::add;
}

bool exactReplayRequest(
    const RecordingMarksMutationRequest& request,
    const BackendAgentCommandAssignment& assignment,
    const vdrsuite::agent::BackendAgentRecordingMarksModifyPayload& payload)
{
    return backendAgentCommandValidAssignment(assignment) &&
        assignment.commandType ==
            vdrsuite::agent::kBackendAgentRecordingMarksModifyCommandType &&
        assignment.verificationPolicy == "readback_required" &&
        assignment.operationId == request.operationId &&
        assignment.backendId == request.backendId &&
        payload.kind == mutationKind(request.kind) &&
        payload.operationRevision == request.operationRevision &&
        payload.recordingKey == request.recordingKey &&
        payload.expectedMarksRevision == request.expectedMarksRevision &&
        payload.sourceFrame == request.sourceFrame &&
        payload.targetFrame == request.targetFrame &&
        payload.replacementFrames == request.replacementFrames &&
        payload.backendId == request.backendId &&
        payload.backendGeneration == assignment.backendGeneration;
}

RequestSecurityContext systemContext()
{
    RequestSecurityContext context;
    context.requestId = backendAgentGenerateOpaqueId("req_marks_", 8);
    context.correlationId = context.requestId;
    context.authenticationState = AuthenticationState::Authenticated;
    context.actor = ActorIdentity{
        "system:recording-marks-runtime",
        ActorType::System,
        "Recording marks control-plane runtime",
        true};
    context.permissionGrantResolution = PermissionGrantResolutionState::Resolved;
    return context;
}

SuiteBridgeRecordingMarksResolver* recordingMarksResolverForBackend(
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
        if (!health.running ||
            !health.observation.hasDiscovery ||
            !health.observation.discovery.capabilityAvailable("recording-marks"))
        {
            return nullptr;
        }
        return backendRuntimeContext->ensureRecordingMarksResolver();
    }
    return nullptr;
}

void reconcileRecordingMarksMutationsOnce(
    const std::vector<std::unique_ptr<BackendRuntimeContext>>& runtimeContexts,
    BackendAgentCommandRepository& commands,
    const BackendRuntimeContext& context,
    RecordingEditingReconciliationSchedule& schedule)
{
    const auto& backendId = context.backendId;
    bool querySucceeded = false;
    const auto candidates = commands.recordingMarksModifyReconciliationCandidates(backendId, &querySucceeded);
    if (!querySucceeded) { schedule.schedule(backendId, nowSeconds() + 5); return; }
    if (candidates.empty()) return;
    const auto* bridge = context.suiteBridgeAgentRuntime.get();
    const auto observation = bridge ? bridge->health().observation : vdrsuite::agent::SuiteBridgeObservationSnapshot{};
    const bool nativeHintsAvailable = observation.hasBaseline &&
        observation.state == vdrsuite::agent::SuiteBridgeObservationState::SnapshotCurrent &&
        !observation.baseline.counterOverflow;
    for (const auto& candidate : candidates)
    {
        SuiteBridgeRecordingMarksResolver* const resolver =
            recordingMarksResolverForBackend(
                runtimeContexts,
                candidate.assignment.backendId);
        if (resolver == nullptr) { schedule.schedule(backendId, nowSeconds() + 5); continue; }

        const VdrRecordingNativeMarks nativeMarks =
            resolver->resolve(candidate.recordingKey);
        if (nativeMarks.availability !=
                VdrRecordingNativeMarksAvailability::Available ||
            !nativeMarks.found ||
            nativeMarks.recordingKey != candidate.recordingKey ||
            !vdrsuite::agent::backendAgentRecordingMarksModifyRevisionTokenValid(
                nativeMarks.marksRevision) ||
            nativeMarks.marksRevision == candidate.expectedMarksRevision)
        {
            if (!nativeHintsAvailable || nativeMarks.availability == VdrRecordingNativeMarksAvailability::TransportError ||
                nativeMarks.availability == VdrRecordingNativeMarksAvailability::InvalidPayload ||
                nativeMarks.availability == VdrRecordingNativeMarksAvailability::NativeUnreadable)
                schedule.schedule(backendId, nowSeconds() + 5);
            continue;
        }

        BackendAgentRecordingMarksModifyVerification verification;
        std::string reasonCode;
        if (commands.verifyRecordingMarksModifyReadback(
            candidate.assignment.commandId,
            candidate.assignment.requestFingerprint,
            candidate.recordingKey,
            candidate.expectedMarksRevision,
            nativeMarks.marksRevision,
            nowSeconds(),
            verification,
            reasonCode))
            notifyDaemonRecordingMarksChanged(backendId);
        else if (!nativeHintsAvailable || reasonCode == "recording_marks_modify_readback_repository_error" ||
                 reasonCode.find("provider") != std::string::npos)
            schedule.schedule(backendId, nowSeconds() + 5);
    }
}

void stopRecordingMarksReconciliation()
{
    {
        std::lock_guard<std::mutex> lock(recordingMarksReconciliationMutex);
        recordingMarksReconciliationStopRequested = true;
    }
    recordingMarksReconciliationCv.notify_all();
    if (recordingMarksReconciliationThread.joinable())
        recordingMarksReconciliationThread.join();

    std::lock_guard<std::mutex> lock(recordingMarksReconciliationMutex);
    recordingMarksReconciliationRuntimeContexts = nullptr;
    recordingMarksReconciliationCommands = nullptr;
    recordingMarksReconciliationRequests.clear();
    recordingMarksChangedBackends.clear();
    recordingMarksChangedWakeup = {};
}

void startRecordingMarksReconciliation(
    const std::vector<std::unique_ptr<BackendRuntimeContext>>& runtimeContexts,
    BackendAgentCommandRepository& commands,
    std::function<void()> onChanged)
{
    stopRecordingMarksReconciliation();
    {
        std::lock_guard<std::mutex> lock(recordingMarksReconciliationMutex);
        recordingMarksReconciliationStopRequested = false;
        recordingMarksReconciliationRuntimeContexts = &runtimeContexts;
        recordingMarksReconciliationCommands = &commands;
        recordingMarksChangedWakeup = std::move(onChanged);
        for (const auto& context : runtimeContexts)
            if (context) recordingMarksReconciliationRequests.insert(context->backendId);
    }

    recordingMarksReconciliationThread = std::thread([]() {
        RecordingEditingReconciliationSchedule schedule;
        std::unique_lock<std::mutex> lock(recordingMarksReconciliationMutex);
        while (!recordingMarksReconciliationStopRequested)
        {
            const auto* runtimeContexts = recordingMarksReconciliationRuntimeContexts;
            auto* commands = recordingMarksReconciliationCommands;
            const auto requested = schedule.take(recordingMarksReconciliationRequests, nowSeconds());
            lock.unlock();
            if (runtimeContexts && commands && !requested.empty())
            {
                for (const auto& context : *runtimeContexts)
                {
                    if (!context || requested.count(context->backendId) == 0) continue;
                    reconcileRecordingMarksMutationsOnce(*runtimeContexts, *commands, *context, schedule);
                    if (context->embeddedMarksRuntime)
                    {
                        const auto result = context->embeddedMarksRuntime->reconcilePending(nowSeconds());
                        if (result.changed) notifyDaemonRecordingMarksChanged(context->backendId);
                        schedule.schedule(context->backendId, result.nextCheckAt);
                        const auto* bridge = context->suiteBridgeAgentRuntime.get();
                        const auto observation = bridge ? bridge->health().observation : vdrsuite::agent::SuiteBridgeObservationSnapshot{};
                        if (result.pending && (!observation.hasBaseline ||
                            observation.state != vdrsuite::agent::SuiteBridgeObservationState::SnapshotCurrent ||
                            observation.baseline.counterOverflow))
                            schedule.schedule(context->backendId, nowSeconds() + 5);
                    }
                }
            }
            lock.lock();
            schedule.wait(recordingMarksReconciliationCv, lock, [] {
                return recordingMarksReconciliationStopRequested || !recordingMarksReconciliationRequests.empty();
            });
        }
    });
}
}

void notifyDaemonRecordingMarksChanged(const std::string& backendId)
{
    if (backendId.empty()) return;
    std::function<void()> wakeup;
    {
        std::lock_guard<std::mutex> lock(recordingMarksReconciliationMutex);
        if (recordingMarksReconciliationStopRequested || !recordingMarksReconciliationRuntimeContexts) return;
        if (recordingMarksChangedBackends.empty()) wakeup = recordingMarksChangedWakeup;
        recordingMarksChangedBackends.insert(backendId);
    }
    if (wakeup) wakeup();
}

void requestDaemonRecordingMarksReconciliation(const std::string& backendId)
{
    if (backendId.empty()) return;
    {
        std::lock_guard<std::mutex> lock(recordingMarksReconciliationMutex);
        if (recordingMarksReconciliationStopRequested || !recordingMarksReconciliationRuntimeContexts) return;
        recordingMarksReconciliationRequests.insert(backendId);
    }
    recordingMarksReconciliationCv.notify_one();
}

std::set<std::string> takeDaemonRecordingMarksChanges()
{
    std::lock_guard<std::mutex> lock(recordingMarksReconciliationMutex);
    auto changed = std::move(recordingMarksChangedBackends);
    recordingMarksChangedBackends.clear();
    return changed;
}

bool configureDaemonRecordingMarksRuntime(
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

    if (!commands->ensureRecordingMarksModifyReconciliationSchema())
        return false;

    const bool configured = RecordingMarksApiRuntime::instance().configure(
        [recordingCache](const std::string& backendId) {
            return recordingCache->findAllForBackend(backendId);
        },
        [runtimeContexts](const std::string& backendId) {
            for (const auto& backendRuntimeContext : *runtimeContexts) {
                if (!backendRuntimeContext ||
                    backendRuntimeContext->backendId != backendId)
                {
                    continue;
                }

                if (!backendRuntimeContext->suiteBridgeAgentRuntime) {
                    return RecordingMarksBackendAccess{
                        RecordingMarksBackendAvailability::CapabilityUnavailable,
                        nullptr};
                }

                const auto health =
                    backendRuntimeContext->suiteBridgeAgentRuntime->health();
                if (!health.running ||
                    !health.observation.hasDiscovery ||
                    !health.observation.discovery.capabilityAvailable(
                        "recording-marks"))
                {
                    return RecordingMarksBackendAccess{
                        RecordingMarksBackendAvailability::CapabilityUnavailable,
                        nullptr};
                }

                SuiteBridgeRecordingMarksResolver* resolver =
                    backendRuntimeContext->ensureRecordingMarksResolver();
                if (resolver == nullptr) {
                    return RecordingMarksBackendAccess{
                        RecordingMarksBackendAvailability::CapabilityUnavailable,
                        nullptr};
                }

                return RecordingMarksBackendAccess{
                    RecordingMarksBackendAvailability::Available,
                    resolver};
            }
            return RecordingMarksBackendAccess{
                RecordingMarksBackendAvailability::BackendNotFound,
                nullptr};
        },
        [registry, accessPolicy](const std::string& backendId) {
            const BackendAccessDecision decision =
                accessPolicy->canWriteToBackend(*registry, backendId);
            RecordingMarksBackendWriteAccess access;
            access.allowed = decision.allowed;
            if (decision.allowed)
            {
                access.statusCode = 200;
                access.reasonCode = "recording_marks_backend_write_allowed";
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
        [agents, commands, runtimeContexts](const RecordingMarksMutationRequest& request) {
            RecordingMarksMutationDispatchResult dispatch;
            const auto existing = commands->findAssignmentForOperation(
                request.backendId,
                request.operationId,
                vdrsuite::agent::kBackendAgentRecordingMarksModifyCommandType);
            vdrsuite::agent::BackendAgentRecordingMarksModifyPayload existingPayload;
            if (existing.has_value())
            {
                std::string reasonCode;
                if (!vdrsuite::agent::backendAgentRecordingMarksModifyParsePayload(
                        existing->payload, existingPayload, reasonCode) ||
                    !exactReplayRequest(request, *existing, existingPayload))
                {
                    dispatch.reasonCode =
                        "recording_marks_modify_assignment_conflict";
                    return dispatch;
                }

                const auto verification =
                    commands->recordingMarksModifyVerificationForOperation(
                        request.backendId, request.operationId);
                if (verification.present)
                {
                    if (verification.commandId != existing->commandId ||
                        verification.requestFingerprint !=
                            existing->requestFingerprint ||
                        verification.recordingKey != request.recordingKey ||
                        verification.expectedMarksRevision !=
                            request.expectedMarksRevision)
                    {
                        dispatch.reasonCode =
                            "recording_marks_modify_verification_conflict";
                        return dispatch;
                    }
                    dispatch.accepted = true;
                    dispatch.replayed = true;
                    dispatch.verified = true;
                    dispatch.reasonCode =
                        "recording_marks_modify_verified_replayed";
                    dispatch.commandId = existing->commandId;
                    dispatch.requestFingerprint = existing->requestFingerprint;
                    dispatch.canonicalMarksRevision =
                        verification.canonicalMarksRevision;
                    return dispatch;
                }

                if (commands->recordingMarksModifyRejectedForOperation(
                        request.backendId,
                        request.operationId,
                        existing->commandId,
                        existing->requestFingerprint))
                {
                    dispatch.reasonCode = "recording_marks_modify_rejected";
                    return dispatch;
                }
            }
            else
            {
                for (const auto& context : *runtimeContexts)
                {
                    if (!context || context->backendId != request.backendId ||
                        !context->suiteBridgeAgentRuntime) continue;
                    if (!context->embeddedMarksRuntime)
                    {
                        dispatch.reasonCode = "recording_marks_modify_journal_unavailable";
                        return dispatch;
                    }
                    const auto result = context->embeddedMarksRuntime->dispatch(request);
                    if ((result.accepted && !result.verified) || result.reasonCode == "recording_marks_modify_journal_unavailable")
                        requestDaemonRecordingMarksReconciliation(request.backendId);
                    return result;
                }
            }
            if (!existing.has_value() && request.replayOnly)
            {
                dispatch.reasonCode =
                    "recording_marks_modify_assignment_not_found";
                return dispatch;
            }

            const auto agent = agents->findAgentForBackend(request.backendId);
            if (!agent.has_value())
            {
                dispatch.reasonCode = "active_agent_lease_required";
                return dispatch;
            }

            const std::int64_t now = nowSeconds();
            vdrsuite::agent::BackendAgentRecordingMarksModifyAssignmentRequest
                assignmentRequest;
            assignmentRequest.kind = mutationKind(request.kind);
            assignmentRequest.operationId = request.operationId;
            assignmentRequest.operationRevision = request.operationRevision;
            assignmentRequest.recordingKey = request.recordingKey;
            assignmentRequest.expectedMarksRevision =
                request.expectedMarksRevision;
            assignmentRequest.sourceFrame = request.sourceFrame;
            assignmentRequest.targetFrame = request.targetFrame;
            assignmentRequest.replacementFrames = request.replacementFrames;
            assignmentRequest.backendId = request.backendId;
            assignmentRequest.backendGeneration = agent->backendGeneration;
            assignmentRequest.controlPlaneClaimedAt = existing.has_value()
                ? existingPayload.controlPlaneClaimedAt
                : now;

            vdrsuite::agent::BackendAgentRecordingMarksModifyAssignmentService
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
                dispatch.reasonCode =
                    "recording_marks_modify_replay_probe_invalid";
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
        [runtimeContexts, commands](const std::string& backendId,
            const std::string& recordingKey, const std::string& operationId) {
            RecordingMarksMutationDispatchResult result;
            const auto existing = commands->findAssignmentForOperation(
                backendId, operationId, vdrsuite::agent::kBackendAgentRecordingMarksModifyCommandType);
            if (!existing) {
                for (const auto& context : *runtimeContexts) {
                    if (context && context->backendId == backendId && context->embeddedMarksRuntime)
                    {
                        const auto result = context->embeddedMarksRuntime->readOperation(recordingKey, operationId);
                        if (result.reasonCode == "recording_marks_modify_lookup_retry" || result.reasonCode == "recording_marks_modify_journal_unavailable")
                            requestDaemonRecordingMarksReconciliation(backendId);
                        return result;
                    }
                }
                result.reasonCode = "recording_marks_modify_assignment_not_found";
                return result;
            }
            vdrsuite::agent::BackendAgentRecordingMarksModifyPayload payload;
            std::string reason;
            if (!backendAgentCommandValidAssignment(*existing) ||
                !vdrsuite::agent::backendAgentRecordingMarksModifyParsePayload(existing->payload, payload, reason) ||
                payload.backendId != backendId || payload.recordingKey != recordingKey ||
                payload.backendGeneration != existing->backendGeneration) {
                result.reasonCode = "recording_marks_modify_assignment_not_found";
                return result;
            }
            const auto verification = commands->recordingMarksModifyVerificationForOperation(backendId, operationId);
            if (verification.present) {
                if (verification.commandId != existing->commandId ||
                    verification.requestFingerprint != existing->requestFingerprint ||
                    verification.recordingKey != recordingKey ||
                    verification.expectedMarksRevision != payload.expectedMarksRevision ||
                    !vdrsuite::agent::backendAgentRecordingMarksModifyRevisionTokenValid(verification.canonicalMarksRevision)) {
                    result.reasonCode = "recording_marks_modify_verification_conflict";
                    return result;
                }
                result.verified = true;
                result.canonicalMarksRevision = verification.canonicalMarksRevision;
            } else {
                if (commands->recordingMarksModifyRejectedForOperation(
                    backendId, operationId, existing->commandId, existing->requestFingerprint)) {
                    result.reasonCode = "recording_marks_modify_rejected";
                    return result;
                }
            }
            result.accepted = result.replayed = true;
            result.commandId = existing->commandId;
            result.requestFingerprint = existing->requestFingerprint;
            return result;
        });

    if (!configured) return false;
    startRecordingMarksReconciliation(backendRuntimeContexts, backendAgentCommandRepository, std::move(onChanged));
    return true;
}

void resetDaemonRecordingMarksRuntime()
{
    stopRecordingMarksReconciliation();
    RecordingMarksApiRuntime::instance().reset();
}
