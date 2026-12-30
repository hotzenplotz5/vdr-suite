#include "MediaImportOperationFence.h"

#include "AddonActivationIntentRepository.h"
#include "AuthorizationService.h"
#include "BackendAccessPolicy.h"
#include "BackendAgentCommandDelivery.h"
#include "BackendAgentLifecycle.h"
#include "BackendRegistryService.h"
#include "MediaToolsAgentExecutor.h"
#include "AddonMediaImportMaintenanceRead.h"
#include "MediaImportRecordingEvidence.h"
#include "MutationOperationRepository.h"
#include "SecurityIdentityRepository.h"
#include "SecurityPermissionGrantRepository.h"

#include <algorithm>
#include <utility>
#include <filesystem>
#include <system_error>
#include <limits>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace vdrsuite::addons {
namespace {
bool exactReceipt(const BackendAgentCommandAssignment& a,
                  const BackendAgentCommandReceipt& r)
{
    return r.commandId == a.commandId &&
        r.requestFingerprint == a.requestFingerprint &&
        r.jobId == a.jobId && r.attemptId == a.attemptId &&
        r.claimEpoch == a.claimEpoch && r.backendId == a.backendId &&
        r.agentId == a.agentId && r.agentInstanceId == a.agentInstanceId &&
        r.backendGeneration == a.backendGeneration &&
        r.receiptCategory == "accepted";
}

bool denied(std::string& reason, const char* code)
{
    reason = code;
    return false;
}
} // namespace

MediaImportOperationFence::MediaImportOperationFence(
    vdrsuite::operations::MutationOperationRepository& operations,
    SecurityIdentityRepository& identities,
    SecurityPermissionGrantRepository& grants,
    BackendAgentRepository& agents,
    BackendAgentCommandRepository& commands,
    BackendRegistryService& backendRegistry,
    BackendAccessPolicy& backendAccess,
    const AddonActivationIntentRepository& activationIntents,
    std::function<std::string(const std::string&, std::int64_t)> trustedProviderCheck)
    : operations_(operations), identities_(identities), grants_(grants),
      agents_(agents), commands_(commands),
      backendRegistry_(backendRegistry), backendAccess_(backendAccess),
      activationIntents_(activationIntents),
      trustedProviderCheck_(std::move(trustedProviderCheck))
{
}

bool MediaImportOperationFence::check(
    const BackendAgentCommandAssignment& assignment,
    const BackendAgentCommandReceipt& receipt,
    std::int64_t now, std::string& reason) const
{
    if (!backendAgentCommandValidReceipt(receipt) ||
        !exactReceipt(assignment, receipt) ||
        receipt.receivedAt > now)
        return denied(reason, "media_import_invalid_receipt_fence");
    return checkCore(assignment, now, true, reason);
}

bool MediaImportOperationFence::checkCandidate(
    const BackendAgentCommandAssignment& assignment,
    std::int64_t now, std::string& reason) const
{
    return checkCore(assignment, now, false, reason);
}

bool MediaImportOperationFence::actorBackendAllowed(
    const std::string& actorId, const std::string& backendId,
    std::int64_t now, std::string& reason) const
{
    // Shared by authenticated API discovery and immutable operation dispatch.
    const auto actor = identities_.findActor(actorId);
    if (!actor || !actor->active || actor->revoked ||
        (actor->type != ActorType::User &&
         actor->type != ActorType::Service))
        return denied(reason, "media_import_actor_revoked");

    const auto grants = grants_.findActiveGrantsForActor(actorId);
    if (!grants.available)
        return denied(reason, "media_import_grants_unavailable");

    RequestSecurityContext context;
    context.authenticationState = AuthenticationState::Authenticated;
    context.actor = {actor->actorId, actor->type, actor->displayName, true};
    context.permissionGrantResolution = PermissionGrantResolutionState::Resolved;
    context.grants = grants.grants;
    const AuthorizationService auth;
    if (!auth.authorize(context, {
            "addons.media.import", backendId, "media.import"
        }).allowed)
        return denied(reason, "media_import_permission_denied");

    const auto backend = backendAccess_.canWriteToBackend(
        backendRegistry_, backendId);
    if (!backend.backendFound || !backend.allowed || backend.readOnly)
        return denied(reason, "media_import_backend_unavailable");

    auto* database = const_cast<Database*>(operations_.databaseIdentity());
    if (database == nullptr ||
        !mediaImportAdmissionUnfrozen(*database))
        return denied(reason, "media_import_maintenance_frozen");

    // A previously issued per-actor grant must never revive a disabled
    // add-on. Reuse the one audited per-backend desired-state repository.
    // This is an additional necessary gate, NEVER sufficient permission.
    const auto intent = activationIntents_.readForAdmission(
        "rectools", backendId);
    if (intent.status != IntentStatus::ok ||
        (intent.intent.revision > 0 && !intent.intent.desiredEnabled))
        return denied(reason, "media_import_activation_disabled");

    // The administrator's explicit desiredEnabled decision persists across
    // Agent reconnects and a verified worker replacement. An old activation
    // binding must NOT become a second authorization authority: the live
    // command capability and Core's independent root-handler verification
    // already establish the current executable provider.
    //
    // A real administrator disable above still wins, as do actor grants,
    // backend write access and the package maintenance freeze.
    const auto activeAgent = agents_.findAgentForBackend(backendId);
    if (!activeAgent || activeAgent->revoked || activeAgent->incompatible ||
        activeAgent->agentId.empty() || activeAgent->agentInstanceId.empty() ||
        activeAgent->backendGeneration == 0 ||
        activeAgent->leaseExpiresAt < now ||
        !commands_.hasCapability(
            backendId, activeAgent->agentId, activeAgent->agentInstanceId,
            activeAgent->backendGeneration,
            vdrsuite::mediatools::kMediaImportCommandType))
        return denied(reason, "media_import_capability_agent_unavailable");
    if (!trustedProviderCheck_ || trustedProviderCheck_(backendId, now).empty())
        return denied(reason, "media_import_provider_untrusted");

    reason = "media_import_actor_backend_authorized";
    return true;
}

bool MediaImportOperationFence::mayBrowseSources(
    const std::string& actorId, const std::string& backendId,
    std::string& reason) const
{
    reason.clear();
    if (actorId.empty() || backendId.empty() ||
        actorId == "*" || backendId == "*")
        return denied(reason, "media_import_browse_invalid_context");
    const auto actor = identities_.findActor(actorId);
    if (!actor || !actor->active || actor->revoked ||
        (actor->type != ActorType::User &&
         actor->type != ActorType::Service))
        return denied(reason, "media_import_actor_revoked");

    const auto grants = grants_.findActiveGrantsForActor(actorId);
    if (!grants.available)
        return denied(reason, "media_import_grants_unavailable");

    RequestSecurityContext context;
    context.authenticationState = AuthenticationState::Authenticated;
    context.actor = {actor->actorId, actor->type, actor->displayName, true};
    context.permissionGrantResolution = PermissionGrantResolutionState::Resolved;
    context.grants = grants.grants;
    const AuthorizationService auth;
    if (!auth.authorize(context, {
            "addons.media.import", backendId, "media.import"
        }).allowed)
        return denied(reason, "media_import_permission_denied");

    const auto backend = backendRegistry_.getBackend(backendId);
    if (!backend || !backend->enabled)
        return denied(reason, "media_import_backend_unavailable");

    reason = "media_import_browse_authorized";
    return true;
}

bool MediaImportOperationFence::explicitlyDisabledForBrowse(
    const std::string& actorId, const std::string& backendId) const
{
    std::string reason;
    if (!mayBrowseSources(actorId, backendId, reason)) return false;
    const auto intent = activationIntents_.readForAdmission("rectools", backendId);
    return intent.status == IntentStatus::ok &&
           intent.intent.revision > 0 && !intent.intent.desiredEnabled;
}

bool MediaImportOperationFence::effectiveMediaImportCapability(
    const std::string& actorId, const std::string& backendId,
    std::int64_t now, std::string& reason) const
{
    reason.clear();
    if (now <= 0 || actorId.empty() || backendId.empty() ||
        backendId == "*" || actorId == "*")
        return denied(reason, "media_import_capability_invalid_context");
    const auto agent = agents_.findAgentForBackend(backendId);
    if (!agent || agent->revoked || agent->incompatible ||
        agent->agentId.empty() || agent->agentInstanceId.empty() ||
        agent->backendGeneration == 0 || agent->leaseExpiresAt < now ||
        !commands_.hasCapability(
            backendId, agent->agentId, agent->agentInstanceId,
            agent->backendGeneration,
            vdrsuite::mediatools::kMediaImportCommandType))
        return denied(reason, "media_import_capability_agent_unavailable");
    if (!actorBackendAllowed(actorId, backendId, now, reason)) return false;
    reason = "media_import_effective_capability_available";
    return true;
}

bool MediaImportOperationFence::checkCore(
    const BackendAgentCommandAssignment& assignment,
    std::int64_t now, bool requireDispatching, std::string& reason) const
{
    reason.clear();
    std::string sourceId;
    vdrsuite::mediatools::MediaImportDecision choice;
    if (now <= 0 || !backendAgentCommandValidAssignment(assignment) ||
        assignment.commandType != vdrsuite::mediatools::kMediaImportCommandType ||
        assignment.verificationPolicy != "reconciliation_required" ||
        !vdrsuite::mediatools::parseMediaImportSelection(
            assignment.payload, sourceId, choice) ||
        assignment.payloadVersion !=
            vdrsuite::mediatools::mediaImportSelectionVersion(choice, assignment.payload) ||
        assignment.deadline <= now || assignment.assignedAt > now)
        return denied(reason, "media_import_invalid_assignment_fence");

    // A live Agent identity, instance, generation and explicitly published
    // capability are necessary, but never sufficient for authorization.
    const auto agent = agents_.findAgentForBackend(assignment.backendId);
    if (!agent || agent->revoked || agent->incompatible ||
        agent->agentId != assignment.agentId ||
        agent->agentInstanceId != assignment.agentInstanceId ||
        agent->backendGeneration != assignment.backendGeneration ||
        agent->leaseExpiresAt < now ||
        !commands_.hasCapability(
            assignment.backendId, assignment.agentId,
            assignment.agentInstanceId, assignment.backendGeneration,
            assignment.commandType))
        return denied(reason, "media_import_agent_fenced");

    const auto operation = operations_.findById(assignment.operationId);
    if (!operation.ok())
        return denied(reason, "media_import_operation_missing");
    const auto& op = operation.operation;
    // Operation requestFingerprint is the *logical API request* fingerprint;
    // the Agent command fingerprint is independently computed and validated.
    using OperationState = vdrsuite::operations::MutationOperationState;
    if ((requireDispatching
            ? op.state != OperationState::dispatching
            : (op.state != OperationState::accepted &&
               op.state != OperationState::dispatching)) ||
        op.actionFamily != "media.import" ||
        op.resourceType != "MediaImportSource" ||
        op.resourceId != sourceId ||
        op.verificationPolicy !=
            vdrsuite::operations::MutationOperationVerificationPolicy::
                reconciliationRequired ||
        op.backendId != assignment.backendId ||
        op.backendGeneration != assignment.backendGeneration ||
        op.requestedAt > assignment.assignedAt ||
        op.deadline == 0 || op.deadline < assignment.deadline ||
        op.deadline <= now || !op.resultReference.empty() ||
        op.actorId.empty() || op.requestFingerprint.empty())
        return denied(reason, "media_import_operation_fenced");

    // The original source token is read from the immutable ADR-0042 payload,
    // NOT from a caller-selected pathname, and must exactly match the Agent
    // assignment. The operation repository owns idempotency/revisions.
    const auto payload = operations_.findPayloadByOperationId(op.operationId);
    if (!payload.ok() || payload.payload.payloadType != "addon.media.import" ||
        payload.payload.payloadVersion != assignment.payloadVersion ||
        payload.payload.payload != assignment.payload ||
        payload.payload.payloadFingerprint.empty())
        return denied(reason, "media_import_payload_conflict");

    if (!actorBackendAllowed(op.actorId, assignment.backendId, now, reason))
        return false;
    const auto reference = vdrsuite::mediatools::mediaImportHistoricalReference(assignment.payload);
    if (!reference.empty()) {
        const auto originalSelection = historicalRetrySelection(
            op.actorId, op.backendId, op.resourceId, reference, now, op.operationId);
        if (originalSelection.empty() ||
            vdrsuite::mediatools::mediaImportHistoricalSelectionJson(originalSelection, reference)
                != assignment.payload)
            return denied(reason, "media_import_historical_retry_fenced");
    }
    reason = "media_import_operation_and_grant_verified";
    return true;
}


bool MediaImportOperationFence::applyResult(
    const BackendAgentCommandAssignment& assignment,
    const BackendAgentCommandResult& result,
    std::int64_t now, std::string& reason) const
{
    reason.clear();
    std::string recordingProof, sourceProof;
    const bool recordedPath = vdrsuite::mediatools::parseMediaImportResultEvidence(
        result.resultEvidence, recordingProof, sourceProof);
    const bool archiveFailure =
        vdrsuite::mediatools::validMediaImportFailureEvidence(result.resultEvidence) &&
        vdrsuite::mediatools::mediaImportPrePublicationDiagnostic(result.boundedDiagnostics) &&
        result.dispatchState == "starting" &&
        result.verificationState == "outcome_unknown" &&
        result.resultCategory == "outcome_unknown" &&
        result.errorCategory == "executor_unknown" &&
        result.retryClassification == "reconcile_only";
    if (now <= 0 || !backendAgentCommandValidAssignment(assignment) ||
        !backendAgentCommandValidResult(result) ||
        assignment.commandType != vdrsuite::mediatools::kMediaImportCommandType ||
        assignment.verificationPolicy != "reconciliation_required" ||
        result.commandId != assignment.commandId ||
        result.requestFingerprint != assignment.requestFingerprint ||
        result.jobId != assignment.jobId ||
        result.attemptId != assignment.attemptId ||
        result.claimEpoch != assignment.claimEpoch ||
        result.backendId != assignment.backendId ||
        result.agentId != assignment.agentId ||
        result.agentInstanceId != assignment.agentInstanceId ||
        result.backendGeneration != assignment.backendGeneration ||
        result.completedAt < assignment.assignedAt ||
        result.completedAt > now ||
        (!result.resultEvidence.empty() &&
         !recordedPath && !archiveFailure &&
         result.resultEvidence.compare(0, 17, "media-tools-mark:") != 0))
        return denied(reason, "media_import_result_fence_invalid");

    // The existing command/result journal, not the callback argument, is
    // the authoritative persisted Agent outcome.
    const auto durable = commands_.resultForCommand(result.commandId);
    if (!durable || backendAgentCommandResultIdentity(*durable) !=
                        backendAgentCommandResultIdentity(result))
        return denied(reason, "media_import_result_not_durable");

    const auto operation = operations_.findById(assignment.operationId);
    if (!operation.ok())
        return denied(reason, "media_import_result_operation_missing");
    const auto& op = operation.operation;
    std::string sourceId;
    vdrsuite::mediatools::MediaImportDecision choice;
    const auto payload = operations_.findPayloadByOperationId(op.operationId);
    if (op.backendId != assignment.backendId ||
        op.backendGeneration != assignment.backendGeneration ||
        op.actionFamily != "media.import" ||
        op.resourceType != "MediaImportSource" ||
        op.verificationPolicy !=
            vdrsuite::operations::MutationOperationVerificationPolicy::
                reconciliationRequired ||
        !vdrsuite::mediatools::parseMediaImportSelection(
            assignment.payload, sourceId, choice) ||
        assignment.payloadVersion !=
            vdrsuite::mediatools::mediaImportSelectionVersion(choice, assignment.payload) ||
        op.resourceId != sourceId || !payload.ok() ||
        payload.payload.payloadType != "addon.media.import" ||
        payload.payload.payloadVersion != assignment.payloadVersion ||
        payload.payload.payload != assignment.payload)
        return denied(reason, "media_import_result_operation_conflict");

    if (archiveFailure &&
        choice != vdrsuite::mediatools::MediaImportDecision::import &&
        choice != vdrsuite::mediatools::MediaImportDecision::local)
        return denied(reason, "media_import_archive_proof_choice_invalid");

    using State = vdrsuite::operations::MutationOperationState;
    State target = State::outcomeUnknown;
    // The authenticated backend Agent verifies a source rename with fsync
    // and readback. This is a source-marker outcome, NOT a VDR recording.
    const bool markerVerified =
        (choice == vdrsuite::mediatools::MediaImportDecision::desktop ||
         choice == vdrsuite::mediatools::MediaImportDecision::skip ||
         choice == vdrsuite::mediatools::MediaImportDecision::duplicate ||
         choice == vdrsuite::mediatools::MediaImportDecision::deleteDuplicate ||
         choice == vdrsuite::mediatools::MediaImportDecision::release) &&
        result.dispatchState == "accepted_by_executor" &&
        result.verificationState == "verified" &&
        result.resultCategory == "succeeded" &&
        result.errorCategory == "none" &&
        result.retryClassification == "none" &&
        result.resultEvidence ==
            vdrsuite::mediatools::mediaImportMarkerEvidence(sourceId, choice);
    // Lock contention or an inaccessible lock file never started the import.
    // Permission errors also prevent the later archive scan, so waiting for it
    // would leave the operation unresolved forever.
    const bool notStarted = archiveFailure &&
        vdrsuite::mediatools::mediaImportNotStartedDiagnostic(
            result.boundedDiagnostics);
    if (markerVerified)
        target = State::executedUnverified;
    else if (notStarted)
        target = State::failedVerified;
    else if (result.resultCategory == "outcome_unknown" &&
        result.verificationState == "outcome_unknown" &&
        result.retryClassification == "reconcile_only" &&
        (result.dispatchState == "starting" ||
         result.dispatchState == "accepted_by_executor"))
        target = State::outcomeUnknown;
    else if (result.resultCategory == "rejected" &&
             result.verificationState == "outcome_unknown" &&
             result.retryClassification == "none" &&
             result.dispatchState == "not_started" &&
             (result.errorCategory == "expired" ||
              result.errorCategory == "fenced"))
        target = State::failedBeforeDispatch;
    else if (result.resultCategory == "rejected" &&
             result.verificationState == "outcome_unknown" &&
             result.retryClassification == "none" &&
             result.dispatchState == "starting" &&
             result.errorCategory == "fenced")
        target = State::failedVerified;
    else
        return denied(reason, "media_import_result_requires_reconciliation");

    const std::string reference = "agent.media.import:" + assignment.commandId;
    if (((!markerVerified && op.state == target) ||
         (markerVerified && op.state == State::succeeded)) &&
        op.resultReference == reference)
    {
        reason = "media_import_result_already_applied";
        return true;
    }
    // Agent result ACK may be lost after the native cache independently
    // finished reconciliation. Exact replay must not roll succeeded back or
    // strand the Agent in an endless 409 acknowledgement loop.
    if (op.state == State::succeeded &&
        op.resultReference == reference &&
        target == State::outcomeUnknown &&
        recordedPath)
    {
        reason = "media_import_result_already_verified";
        return true;
    }
    // Same lost-ACK case after a source observation closed this operation.
    if ((choice == vdrsuite::mediatools::MediaImportDecision::deleteDuplicate ||
         choice == vdrsuite::mediatools::MediaImportDecision::import ||
         choice == vdrsuite::mediatools::MediaImportDecision::local) &&
        op.state == State::failedVerified &&
        op.resultReference == reference && target == State::outcomeUnknown)
    {
        reason = "media_import_result_already_verified";
        return true;
    }
    if (markerVerified && op.state == State::executedUnverified &&
        op.resultReference == reference) {
        const auto finished = operations_.transition(
            op.operationId, op.operationRevision, State::executedUnverified,
            State::succeeded, reference, now);
        if (finished.ok()) {
            if (operationChanged_)
                operationChanged_(op.backendId, op.operationId);
            reason = "media_import_marker_verified";
            return true;
        }
        return denied(reason, "media_import_marker_transition_failed");
    }
    // Replay of a result an older Core recorded as unresolved.
    const bool replayedNotStarted = notStarted &&
        op.state == State::outcomeUnknown && op.resultReference == reference;
    if (op.state != State::dispatching && !replayedNotStarted)
        return denied(reason, "media_import_result_state_conflict");

    const auto applied = operations_.transition(
        op.operationId, op.operationRevision, op.state,
        target, reference, now);
    if (applied.status ==
            vdrsuite::operations::MutationOperationRepositoryStatus::ok ||
        applied.status ==
            vdrsuite::operations::MutationOperationRepositoryStatus::
                idempotentReplay)
    {
        if (markerVerified) {
            // Preserve the canonical dispatching -> executed_unverified ->
            // succeeded lifecycle. Replay completes an interrupted second CAS.
            const auto current = operations_.findById(op.operationId);
            if (!current.ok())
                return denied(reason, "media_import_marker_missing");
            const auto finished = operations_.transition(
                op.operationId, current.operation.operationRevision,
                State::executedUnverified, State::succeeded, reference, now);
            if (!finished.ok())
                return denied(reason, "media_import_marker_transition_failed");
        }
        if (operationChanged_)
            operationChanged_(op.backendId, op.operationId);
        reason = markerVerified
            ? "media_import_marker_verified" : "media_import_result_applied";
        return true;
    }
    return denied(reason, "media_import_result_transition_failed");
}


namespace {
std::int64_t sqliteUtcSeconds(const std::string& timestamp)
{
    if (timestamp.size() != 19) return 0;
    std::tm parsed{};
    std::istringstream in(timestamp);
    in >> std::get_time(&parsed, "%Y-%m-%d %H:%M:%S");
    if (in.fail() || in.peek() != std::char_traits<char>::eof())
        return 0;
    const auto unixTime = ::timegm(&parsed);
    return unixTime > 0 ? static_cast<std::int64_t>(unixTime) : 0;
}

// Provider recording.path is normally a recording-relative display path
// (e.g. /Serien/Andor/...rec), NOT the absolute .rec path emitted by the
// importer. backendNativeId is the provider's full recording identity;
// it can contain an alias of the configured VDR video root. The importing
// Agent hashes the installed native destination, so compare all observed
// provider and canonical filesystem forms, regardless of distribution.
// Never infer a root from a title, construct a path from browser data, or
// treat an unmatched recording as confirmation.
bool recordingIdentityMatches(
    const VdrRecording& recording, const std::string& evidence)
{
    using vdrsuite::mediatools::recordingPathEvidence;
    if (recordingPathEvidence(recording.path) == evidence ||
        recordingPathEvidence(recording.backendNativeId) == evidence)
        return true;

    // Canonicalize only a complete native recording identity that exists
    // locally. For a remote backend, canonical() fails harmlessly and only
    // the literal provider identities can match; no filesystem mutation.
    const std::filesystem::path native(recording.backendNativeId);
    if (!native.is_absolute() || native.extension() != ".rec" ||
        native.lexically_normal() != native)
        return false;
    std::error_code error;
    const auto canonical = std::filesystem::canonical(native, error);
    return !error && recordingPathEvidence(canonical.string()) == evidence;
}

bool exactRecordingIdentity(
    const std::vector<VdrRecording>& recordings,
    const std::string& backendId, const std::string& evidence)
{
    std::size_t matches = 0;
    for (const auto& recording : recordings)
    {
        if (recording.backendId != backendId ||
            recording.id.empty() || recording.backendNativeId.empty() ||
            recording.title.empty())
            continue;
        if (recordingIdentityMatches(recording, evidence))
            ++matches;
        if (matches > 1) return false;
    }
    return matches == 1;
}
}

std::size_t MediaImportOperationFence::reconcileUnremovedSources(
    const std::string& backendId,
    const std::vector<std::string>& observedSourceIds,
    std::int64_t observedAt) const
{
    using State = vdrsuite::operations::MutationOperationState;
    if (backendId.empty() || backendId == "*" || observedSourceIds.empty() ||
        observedAt <= 0)
        return 0;
    const auto pending = operations_.listByActionFamilyAndStates(
        "media.import", {State::outcomeUnknown}, 256);
    if (!pending.ok()) return 0;

    std::size_t closed = 0;
    static const std::string prefix = "agent.media.import:";
    for (const auto& op : pending.operations)
    {
        // Only content-identity IDs; a fixed configured ID could name a
        // replaced file. The observation must be strictly newer than Core's
        // receipt of the uncertain result (one clock, no Agent timestamps).
        if (op.backendId != backendId ||
            op.resourceType != "MediaImportSource" ||
            op.resourceId.compare(0, 5, "scan_") != 0 ||
            observedAt <= op.updatedAt ||
            std::find(observedSourceIds.begin(), observedSourceIds.end(),
                      op.resourceId) == observedSourceIds.end() ||
            op.resultReference.compare(0, prefix.size(), prefix) != 0)
            continue;
        const auto commandId = op.resultReference.substr(prefix.size());
        if (!backendAgentCommandSafeIdentifier(commandId)) continue;
        const auto assignment = commands_.findAssignment(commandId);
        const auto result = commands_.resultForCommand(commandId);
        if (!assignment || !result ||
            assignment->commandId != result->commandId ||
            assignment->operationId != op.operationId ||
            assignment->backendId != backendId ||
            assignment->backendGeneration != op.backendGeneration ||
            assignment->commandType !=
                vdrsuite::mediatools::kMediaImportCommandType ||
            result->requestFingerprint != assignment->requestFingerprint ||
            result->backendGeneration != assignment->backendGeneration ||
            result->claimEpoch != assignment->claimEpoch ||
            result->resultCategory != "outcome_unknown" ||
            result->verificationState != "outcome_unknown" ||
            result->retryClassification != "reconcile_only" ||
            (result->dispatchState != "starting" &&
             result->dispatchState != "accepted_by_executor") ||
            !result->resultEvidence.empty() ||
            // A reported I/O uncertainty stays for explicit investigation.
            result->boundedDiagnostics ==
                "media_import_failure:source_removal_uncertain")
            continue;

        const auto payload = operations_.findPayloadByOperationId(op.operationId);
        std::string sourceId;
        vdrsuite::mediatools::MediaImportDecision choice;
        if (!payload.ok() ||
            payload.payload.payloadType != "addon.media.import" ||
            payload.payload.payload != assignment->payload ||
            !vdrsuite::mediatools::parseMediaImportSelection(
                assignment->payload, sourceId, choice) ||
            choice != vdrsuite::mediatools::MediaImportDecision::deleteDuplicate ||
            sourceId != op.resourceId)
            continue;

        const auto finished = operations_.transition(
            op.operationId, op.operationRevision, State::outcomeUnknown,
            State::failedVerified, op.resultReference, observedAt);
        if (!finished.ok()) continue;
        ++closed;
        if (operationChanged_)
            operationChanged_(op.backendId, op.operationId);
    }
    return closed;
}

std::optional<BackendAgentCommandResult>
MediaImportOperationFence::boundImportResult(
    const vdrsuite::operations::MutationOperation& op) const
{
    static const std::string prefix = "agent.media.import:";
    if (op.resourceType != "MediaImportSource" ||
        op.resourceId.compare(0, 5, "scan_") != 0 ||
        op.resultReference.compare(0, prefix.size(), prefix) != 0)
        return std::nullopt;
    const auto commandId = op.resultReference.substr(prefix.size());
    if (!backendAgentCommandSafeIdentifier(commandId)) return std::nullopt;
    const auto assignment = commands_.findAssignment(commandId);
    const auto result = commands_.resultForCommand(commandId);
    // "accepted_by_executor" means the worker published; only the recording
    // readback may finish that. Here the worker did not report success.
    if (!assignment || !result ||
        assignment->commandId != result->commandId ||
        assignment->operationId != op.operationId ||
        assignment->backendId != op.backendId ||
        assignment->backendGeneration != op.backendGeneration ||
        assignment->commandType != vdrsuite::mediatools::kMediaImportCommandType ||
        result->requestFingerprint != assignment->requestFingerprint ||
        result->backendGeneration != assignment->backendGeneration ||
        result->backendId != assignment->backendId ||
        result->agentId != assignment->agentId ||
        result->agentInstanceId != assignment->agentInstanceId ||
        result->jobId != assignment->jobId ||
        result->attemptId != assignment->attemptId ||
        result->claimEpoch != assignment->claimEpoch ||
        result->resultCategory != "outcome_unknown" ||
        result->verificationState != "outcome_unknown" ||
        result->retryClassification != "reconcile_only" ||
        result->dispatchState != "starting" ||
        result->errorCategory != "executor_unknown" ||
        result->completedAt > op.updatedAt)
        return std::nullopt;
    const auto payload = operations_.findPayloadByOperationId(op.operationId);
    std::string sourceId;
    vdrsuite::mediatools::MediaImportDecision choice;
    if (!payload.ok() ||
        payload.payload.payloadType != "addon.media.import" ||
        payload.payload.payload != assignment->payload ||
        payload.payload.payloadVersion != assignment->payloadVersion ||
        !vdrsuite::mediatools::parseMediaImportSelection(
            assignment->payload, sourceId, choice) ||
        (choice != vdrsuite::mediatools::MediaImportDecision::import &&
         choice != vdrsuite::mediatools::MediaImportDecision::local) ||
        sourceId != op.resourceId)
        return std::nullopt;
    return result;
}

bool MediaImportOperationFence::uncertainImport(
    const vdrsuite::operations::MutationOperation& op) const
{
    const auto result = boundImportResult(op);
    return result &&
        vdrsuite::mediatools::validMediaImportFailureEvidence(result->resultEvidence) &&
        vdrsuite::mediatools::mediaImportPrePublicationDiagnostic(
            result->boundedDiagnostics);
}

bool MediaImportOperationFence::endedImportSuperseded(
    const vdrsuite::operations::MutationOperation& pending,
    const std::vector<vdrsuite::operations::MutationOperation>& history) const
{
    using State = vdrsuite::operations::MutationOperationState;
    if (pending.state != State::outcomeUnknown) return false;
    const auto result = boundImportResult(pending);
    // Only results the Agent records after it has reaped (or never started)
    // the worker. "worker_interrupted" (waitpid failed) and a result
    // synthesized after an Agent restart do not prove that it ended.
    if (!result ||
        (result->boundedDiagnostics != "media_import_failure:worker_failed" &&
         result->boundedDiagnostics != "media_import_failure:worker_signaled" &&
         result->boundedDiagnostics != "media_import_failure:worker_time_limit" &&
         result->boundedDiagnostics != "media_import_failure:publication_uncertain" &&
         !vdrsuite::mediatools::mediaImportPrePublicationDiagnostic(
             result->boundedDiagnostics)))
        return false;
    // A later import of the same source that Core confirmed by VDR readback.
    for (const auto& newer : history) {
        if (newer.state != State::succeeded ||
            newer.requestedAt <= pending.updatedAt ||
            newer.backendId != pending.backendId ||
            newer.resourceId != pending.resourceId)
            continue;
        const auto payload = operations_.findPayloadByOperationId(newer.operationId);
        std::string sourceId;
        vdrsuite::mediatools::MediaImportDecision choice;
        if (payload.ok() &&
            payload.payload.payloadType == "addon.media.import" &&
            vdrsuite::mediatools::parseMediaImportSelection(
                payload.payload.payload, sourceId, choice) &&
            sourceId == pending.resourceId &&
            (choice == vdrsuite::mediatools::MediaImportDecision::import ||
             choice == vdrsuite::mediatools::MediaImportDecision::local))
            return true;
    }
    return false;
}

std::string MediaImportOperationFence::historicalRetrySelection(
    const std::string& actorId, const std::string& backendId,
    const std::string& sourceId, const std::string& reference,
    std::int64_t now, const std::string& retryOperationId) const
{
    using namespace vdrsuite::mediatools;
    using State = vdrsuite::operations::MutationOperationState;
    if (!validMediaImportHistoricalReference(reference) ||
        sourceId.size() != 37 || sourceId.rfind("scan_", 0) != 0 ||
        !std::all_of(sourceId.begin() + 5, sourceId.end(),
            [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }))
        return {};
    std::string reason;
    if (!effectiveMediaImportCapability(actorId, backendId, now, reason)) return {};
    const auto previous = operations_.findById(reference.substr(0, 35));
    if (!previous.ok()) return {};
    const auto& op = previous.operation;
    static const std::string prefix = "agent.media.import:";
    if (op.actorId != actorId || op.backendId != backendId ||
        op.resourceId != sourceId || op.resourceType != "MediaImportSource" ||
        op.actionFamily != "media.import" || op.state != State::outcomeUnknown ||
        op.operationRevision != reference.substr(36) || op.updatedAt > now ||
        op.resultReference.rfind(prefix, 0) != 0) return {};
    const auto commandId = op.resultReference.substr(prefix.size());
    const auto original = commands_.findAssignment(commandId);
    const auto result = commands_.resultForCommand(commandId);
    const auto live = agents_.findAgentForBackend(backendId);
    if (!original || !result || !live ||
        !backendAgentCommandValidAssignment(*original) ||
        !backendAgentCommandValidResult(*result) ||
        original->operationId != op.operationId ||
        original->commandId != commandId || result->commandId != commandId ||
        original->backendId != backendId || result->backendId != backendId ||
        original->backendGeneration != op.backendGeneration ||
        result->backendGeneration != original->backendGeneration ||
        original->agentId != result->agentId || original->agentId != live->agentId ||
        original->agentInstanceId != result->agentInstanceId ||
        live->backendGeneration < original->backendGeneration ||
        (live->backendGeneration == original->backendGeneration &&
         live->agentInstanceId != original->agentInstanceId) ||
        original->commandType != kMediaImportCommandType ||
        original->requestFingerprint != result->requestFingerprint ||
        original->jobId != result->jobId || original->attemptId != result->attemptId ||
        original->claimEpoch != result->claimEpoch ||
        result->dispatchState != "starting" ||
        result->verificationState != "outcome_unknown" ||
        result->resultCategory != "outcome_unknown" ||
        result->errorCategory != "executor_unknown" ||
        result->retryClassification != "reconcile_only" ||
        !result->resultEvidence.empty() || result->completedAt > op.updatedAt ||
        (result->boundedDiagnostics != "media_import_failure:worker_failed" &&
         result->boundedDiagnostics != "media_import_failure:worker_signaled" &&
         result->boundedDiagnostics != "media_import_failure:worker_interrupted" &&
         result->boundedDiagnostics != "media_import_failure:worker_time_limit" &&
         result->boundedDiagnostics != "media_import_failure:publication_uncertain" &&
         result->boundedDiagnostics != "Media import recovered after start; reconcile recording" &&
         !mediaImportPrePublicationDiagnostic(result->boundedDiagnostics)))
        return {};
    const auto payload = operations_.findPayloadByOperationId(op.operationId);
    std::string originalSource;
    MediaImportDecision originalChoice;
    if (!payload.ok() || payload.payload.payloadType != "addon.media.import" ||
        payload.payload.payload != original->payload ||
        payload.payload.payloadVersion != original->payloadVersion ||
        !mediaImportHistoricalReference(original->payload).empty() ||
        !parseMediaImportSelection(original->payload, originalSource, originalChoice) ||
        originalSource != sourceId ||
        original->payloadVersion != mediaImportSelectionVersion(originalChoice, original->payload) ||
        payload.payload.payloadFingerprint != op.requestFingerprint ||
        (originalChoice != MediaImportDecision::import && originalChoice != MediaImportDecision::local))
        return {};

    // This read is inside BEGIN IMMEDIATE at admission, and rechecked for
    // the exact reserved retry at assignment/receipt. Never bypass another
    // unresolved operation, running attempt or a more recent success.
    const auto history = operations_.listMediaImportSourceOperations(backendId, sourceId);
    if (!history.ok()) return {};
    for (const auto& other : history.operations) {
        if (other.operationId == op.operationId || other.operationId == retryOperationId)
            continue;
        if (!vdrsuite::operations::mutationOperationStateTerminal(other.state) ||
            (other.state == State::succeeded && other.requestedAt >= op.requestedAt))
            return {};
    }
    return original->payload;
}

std::string MediaImportOperationFence::unpublishedProofToken(
    const vdrsuite::operations::MutationOperation& op,
    std::uint64_t currentGeneration, std::int64_t observedAt) const
{
    using namespace vdrsuite::mediatools;
    if (!uncertainImport(op)) return {};
    static const std::string prefix = "agent.media.import:";
    const auto commandId = op.resultReference.substr(prefix.size());
    const auto original = commands_.findAssignment(commandId);
    const auto result = commands_.resultForCommand(commandId);
    const auto live = agents_.findAgentForBackend(op.backendId);
    if (!original || !result || !live ||
        live->revoked || live->incompatible ||
        live->backendId != original->backendId ||
        live->agentId != original->agentId ||
        live->agentInstanceId.empty() ||
        live->backendGeneration != currentGeneration ||
        currentGeneration < original->backendGeneration ||
        (currentGeneration == original->backendGeneration &&
         live->agentInstanceId != original->agentInstanceId) ||
        (observedAt > 0 && live->leaseExpiresAt < observedAt))
        return {};

    // Length-prefixed identity avoids ambiguous concatenation. The original
    // assignment/result stay immutable; only the proof generation is current.
    std::string binding;
    for (const auto& part : {op.operationId, op.operationRevision, commandId,
             original->backendId, original->agentId, original->agentInstanceId,
             std::to_string(original->backendGeneration),
             original->requestFingerprint, backendAgentCommandResultIdentity(*result),
             live->agentId, live->agentInstanceId, std::to_string(currentGeneration),
             op.resourceId, result->resultEvidence})
        binding += std::to_string(part.size()) + ":" + part;
    const auto token = "v2|" + mediaImportProofDigest(binding) + "|" +
        op.resourceId + "|" + result->resultEvidence;
    std::string source, proof;
    return parseMediaImportArchiveProbe(token, source, proof) ? token : std::string{};
}

std::vector<std::string> MediaImportOperationFence::unpublishedImportCandidates(
    const std::string& backendId, std::uint64_t backendGeneration) const
{
    std::vector<std::string> all;
    const auto pending = operations_.listByActionFamilyAndStates("media.import",
        {vdrsuite::operations::MutationOperationState::outcomeUnknown}, 256);
    if (!pending.ok()) return all;
    for (const auto& op : pending.operations) {
        if (op.backendId != backendId) continue;
        const auto token = unpublishedProofToken(op, backendGeneration, 0);
        if (!token.empty()) all.push_back(token);
    }
    if (all.size() <= 16U) return all;
    const auto start = proofRotation_.fetch_add(16U) % all.size();
    std::vector<std::string> page;
    for (std::size_t i = 0; i < 16U; ++i)
        page.push_back(all[(start + i) % all.size()]);
    return page;
}

std::size_t MediaImportOperationFence::reconcileUnpublishedImports(
    const std::string& backendId, std::uint64_t backendGeneration,
    const std::vector<std::string>& provenTokens, std::int64_t observedAt) const
{
    using State = vdrsuite::operations::MutationOperationState;
    if (backendId.empty()) return 0;
    // Settle stored results which already confirm that nothing was started.
    std::size_t closed = reconcileNotStartedImports(backendId, observedAt);
    if (provenTokens.empty()) return closed;
    const auto pending = operations_.listByActionFamilyAndStates(
        "media.import", {State::outcomeUnknown}, 256);
    if (!pending.ok()) return closed;
    for (const auto& op : pending.operations) {
        if (op.backendId != backendId || observedAt <= op.updatedAt)
            continue;
        const auto token = unpublishedProofToken(op, backendGeneration, observedAt);
        if (token.empty() || std::find(provenTokens.begin(), provenTokens.end(),
                                       token) == provenTokens.end())
            continue;
        // Compare-and-swap on the revision named in the token.
        if (!operations_.transition(op.operationId, op.operationRevision,
                State::outcomeUnknown, State::failedVerified,
                op.resultReference, observedAt).ok())
            continue;
        ++closed;
        if (operationChanged_) operationChanged_(op.backendId, op.operationId);
    }
    return closed;
}

std::size_t MediaImportOperationFence::reconcileNotStartedImports(
    const std::string& backendId, std::int64_t now) const
{
    using State = vdrsuite::operations::MutationOperationState;
    const auto pending = operations_.listByActionFamilyAndStates(
        "media.import", {State::outcomeUnknown}, 256);
    if (!pending.ok()) return 0;
    std::size_t closed = 0;
    for (const auto& op : pending.operations) {
        if (op.backendId != backendId || now < op.updatedAt) continue;
        const auto result = boundImportResult(op);
        if (!result ||
            !vdrsuite::mediatools::validMediaImportFailureEvidence(
                result->resultEvidence) ||
            !vdrsuite::mediatools::mediaImportNotStartedDiagnostic(
                result->boundedDiagnostics) ||
            !operations_.transition(op.operationId, op.operationRevision,
                State::outcomeUnknown, State::failedVerified,
                op.resultReference, now).ok())
            continue;
        ++closed;
        if (operationChanged_) operationChanged_(op.backendId, op.operationId);
    }
    return closed;
}

bool MediaImportOperationFence::recordingReadbackDue(
    const std::string& backendId, std::int64_t now) const
{
    using State = vdrsuite::operations::MutationOperationState;
    std::lock_guard<std::mutex> lock(readbackMutex_);
    const auto last = readbackNudgedAt_.find(backendId);
    if (last != readbackNudgedAt_.end() && now >= last->second &&
        now - last->second < 60) return false;
    const auto pending = operations_.listByActionFamilyAndStates(
        "media.import", {State::outcomeUnknown, State::executedUnverified}, 256);
    if (!pending.ok()) return false;
    for (const auto& op : pending.operations) {
        if (op.backendId != backendId ||
            op.resultReference.compare(0, 19, "agent.media.import:") != 0)
            continue;
        const auto result = commands_.resultForCommand(
            op.resultReference.substr(19));
        if (result && result->dispatchState == "accepted_by_executor" &&
            vdrsuite::mediatools::validMediaImportResultRecordingEvidence(
                result->resultEvidence)) {
            readbackNudgedAt_[backendId] = now;
            return true;
        }
    }
    return false;
}

std::size_t MediaImportOperationFence::reconcileRecordingCache(
    const std::string& backendId,
    const VdrRecordingCacheStatus& cacheStatus,
    const std::vector<VdrRecording>& recordings,
    std::int64_t now) const
{
    using State = vdrsuite::operations::MutationOperationState;
    if (backendId.empty() || backendId == "*" || cacheStatus.backendId != backendId ||
        cacheStatus.state != "ready" || !cacheStatus.lastError.empty() ||
        now <= 0)
        return 0;
    const auto refreshStarted = sqliteUtcSeconds(cacheStatus.startedAt);
    const auto refreshFinished = sqliteUtcSeconds(cacheStatus.finishedAt);
    if (refreshStarted <= 0 || refreshFinished < refreshStarted ||
        refreshFinished > now)
        return 0;

    // This is a bounded read of the existing operation repository after the
    // provider cache transaction has completed, never a worker queue.
    const auto pending = operations_.listByActionFamilyAndStates(
        "media.import", {State::outcomeUnknown, State::executedUnverified}, 256);
    if (!pending.ok()) return 0;

    std::size_t verified = 0;
    static const std::string prefix = "agent.media.import:";
    for (const auto& op : pending.operations)
    {
        if (op.backendId != backendId ||
            op.resultReference.compare(0, prefix.size(), prefix) != 0)
            continue;
        const auto commandId = op.resultReference.substr(prefix.size());
        if (!backendAgentCommandSafeIdentifier(commandId)) continue;
        const auto assignment = commands_.findAssignment(commandId);
        const auto result = commands_.resultForCommand(commandId);
        std::string recordingProof, sourceProof;
        if (!assignment || !result ||
            assignment->commandId != result->commandId ||
            assignment->operationId != op.operationId ||
            assignment->backendId != backendId ||
            assignment->backendGeneration != op.backendGeneration ||
            assignment->commandType !=
                vdrsuite::mediatools::kMediaImportCommandType ||
            result->requestFingerprint != assignment->requestFingerprint ||
            result->backendGeneration != assignment->backendGeneration ||
            result->claimEpoch != assignment->claimEpoch ||
            result->resultCategory != "outcome_unknown" ||
            result->dispatchState != "accepted_by_executor" ||
            result->verificationState != "outcome_unknown" ||
            result->retryClassification != "reconcile_only" ||
            !vdrsuite::mediatools::parseMediaImportResultEvidence(
                result->resultEvidence, recordingProof, sourceProof) ||
            // A cache snapshot that started before completion cannot prove
            // this import, even if it contains an older matching directory.
            refreshStarted <= result->completedAt)
            continue;

        const auto payload = operations_.findPayloadByOperationId(op.operationId);
        std::string sourceId;
        vdrsuite::mediatools::MediaImportDecision choice;
        if (!payload.ok() ||
            payload.payload.payloadType != "addon.media.import" ||
            payload.payload.payload != assignment->payload ||
            !vdrsuite::mediatools::parseMediaImportSelection(
                assignment->payload, sourceId, choice) ||
            payload.payload.payloadVersion !=
                vdrsuite::mediatools::mediaImportSelectionVersion(choice, assignment->payload) ||
            assignment->payloadVersion != payload.payload.payloadVersion ||
            op.resourceId != sourceId ||
            op.resourceType != "MediaImportSource" ||
            op.verificationPolicy !=
                vdrsuite::operations::MutationOperationVerificationPolicy::
                    reconciliationRequired ||
            !exactRecordingIdentity(
                recordings, backendId, recordingProof))
            continue;

        // Reserve the notification BEFORE transitioning to succeeded, so
        // a crash cannot lose the Core->Agent signal. Poll is independently
        // fenced to 'succeeded', hence a failed CAS never releases it.
        // Only a source-bound notice permits Agent-local cleanup.
        if (choice != vdrsuite::mediatools::MediaImportDecision::import &&
            choice != vdrsuite::mediatools::MediaImportDecision::local)
            continue;
        if (now > std::numeric_limits<std::int64_t>::max() - 24 * 3600 ||
            !commands_.ensureMediaImportAssignmentSchema())
            continue;
        if (!vdrsuite::mediatools::mediaImportHistoricalReference(assignment->payload).empty())
            sourceProof.clear(); // never authorize source cleanup for a historical retry
        const auto notificationPayload = vdrsuite::mediatools::mediaImportReadbackPayload(
            sourceId, commandId, recordingProof, sourceProof);
        const auto existing = commands_.findAssignmentForOperation(
            backendId, op.operationId,
            vdrsuite::mediatools::kMediaImportReadbackCommandType);
        if (existing)
        {
            if (existing->payload != notificationPayload ||
                existing->agentId != assignment->agentId ||
                existing->agentInstanceId != assignment->agentInstanceId ||
                existing->backendGeneration != assignment->backendGeneration)
                continue;
        }
        else
        {
            BackendAgentCommandAssignment notice;
            notice.present = true;
            notice.requestId = backendAgentGenerateOpaqueId("req_", 8);
            notice.correlationId = notice.requestId;
            notice.operationId = op.operationId;
            notice.jobId = backendAgentGenerateOpaqueId("job_", 12);
            notice.attemptId = backendAgentGenerateOpaqueId("att_", 12);
            notice.claimEpoch = 1;
            notice.commandId = backendAgentGenerateOpaqueId("cmd_", 12);
            notice.backendId = backendId;
            notice.agentId = assignment->agentId;
            notice.agentInstanceId = assignment->agentInstanceId;
            notice.backendGeneration = assignment->backendGeneration;
            notice.commandType =
                vdrsuite::mediatools::kMediaImportReadbackCommandType;
            notice.payloadVersion = sourceProof.empty() ? 1 : 2;
            notice.payload = notificationPayload;
            notice.verificationPolicy = "none";
            notice.assignedAt = now;
            // Cleanup is a distinct result delivery, not a six-hundred-second
            // Agent decision about whether the completed import may finish.
            notice.deadline = now + 24 * 3600;
            notice.requestFingerprint = backendAgentCommandFingerprint(notice);
            if (!backendAgentCommandValidAssignment(notice) ||
                (!commands_.insertAssignment(notice) &&
                 !commands_.findAssignmentForOperation(
                     backendId, op.operationId,
                     vdrsuite::mediatools::kMediaImportReadbackCommandType)))
                continue;
        }
        // Do not reinterpret successful ffmpeg execution as a verified
        // recording. This CAS happens ONLY after committed provider readback.
        const auto committed = operations_.transition(
            op.operationId, op.operationRevision, op.state,
            State::succeeded, op.resultReference, now);
        if (committed.ok()) {
            ++verified;
            if (operationChanged_)
                operationChanged_(op.backendId, op.operationId);
        }
    }
    return verified;
}

} // namespace vdrsuite::addons
