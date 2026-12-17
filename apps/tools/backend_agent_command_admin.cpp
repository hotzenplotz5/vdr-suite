#include "AccountabilityEventRepository.h"
#include "BackendAgentCommandDelivery.h"
#include "BackendAgentLifecycle.h"
#include "BackendAgentNativeTimerCreate.h"
#include "BackendAgentNativeTimerModify.h"
#include "BackendAgentNativeTimerDelete.h"
#include "BackendAgentRecordingCut.h"
#include "BackendAgentRecordingMarksModify.h"
#include "Database.h"
#include "MediaShrinkAgentExecutor.h"
#include "MediaShrinkReviewRepository.h"
#include "MutationOperationRepository.h"
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace
{
RequestSecurityContext administrator(const std::string& backendId)
{
    RequestSecurityContext context;
    context.requestId = backendAgentGenerateOpaqueId("req_", 8);
    context.correlationId = context.requestId;
    context.authenticationState = AuthenticationState::Authenticated;
    context.actor = ActorIdentity{
        "system:backend-agent-command-admin",
        ActorType::System,
        "Backend Agent command administration utility",
        true};
    context.device = DeviceIdentity{"device:backend-agent-command-admin", true};
    context.credential = CredentialIdentity{
        "credential:backend-agent-command-admin", true, false, false};
    context.grants.push_back(PermissionGrant{"role.admin", backendId});
    context.permissionGrantResolution = PermissionGrantResolutionState::Resolved;
    return context;
}

std::string escape(const std::string& value)
{
    std::ostringstream output;
    for (unsigned char character : value)
    {
        if (character == '\\') output << "\\\\";
        else if (character == '"') output << "\\\"";
        else if (character >= 0x20U) output << static_cast<char>(character);
    }
    return output.str();
}

void printOwnershipStatus(
    BackendAgentCommandRepository& commands,
    const std::string& backendId,
    const std::string& authorityDomain)
{
    const auto status = commands.localProviderOwnershipStatus(backendId, authorityDomain);
    std::cout << "{\"present\":" << (status.present ? "true" : "false")
              << ",\"active\":" << (status.active ? "true" : "false");
    if (status.present)
    {
        const auto& ownership = status.ownership;
        std::cout << ",\"authorityDomain\":\"" << escape(ownership.authorityDomain)
                  << "\",\"providerId\":\"" << escape(ownership.providerId)
                  << "\",\"providerKind\":\"" << escape(ownership.providerKind)
                  << "\",\"ownershipGeneration\":" << ownership.ownershipGeneration
                  << ",\"allowedCapabilities\":[";
        for (std::size_t index = 0; index < ownership.allowedCapabilities.size(); ++index)
        {
            if (index != 0) std::cout << ',';
            std::cout << '"' << escape(ownership.allowedCapabilities[index]) << '"';
        }
        std::cout << ']';
    }
    std::cout << "}" << std::endl;
}

void usage()
{
    std::cerr
        << "usage: vdr-suite-backend-agent-command-admin "
           "[--database PATH] [--backend ID] "
           "(--status | --provider-ownership-status | --live-provider-ownership-status | "
           "--timer-provider-ownership-status | "
           "--recording-marks-provider-ownership-status | "
           "--recording-cut-provider-ownership-status | "
           "--set-native-probe-owner | --clear-native-probe-owner | "
           "--set-live-owner | --clear-live-owner | "
           "--set-timer-create-owner | --set-timer-crud-owner | --clear-timer-owner | "
           "--set-recording-marks-owner | --clear-recording-marks-owner | "
           "--set-recording-cut-owner | --clear-recording-cut-owner | "
           "--enqueue-probe | --enqueue-native-probe [--deadline-seconds N] | "
           "--replay COMMAND_ID | --arm-lost-receipt-response | "
           "--arm-lost-result-response | --close-hevc-stage-recovery OPERATION_ID | "
           "--reopen-hevc-stage-recovery OPERATION_ID)"
        << std::endl;
}
}

int main(int argc, char** argv)
{
    std::string databasePath = "/var/lib/vdr-suite/vdr-suite.db";
    std::string backendId = "default";
    std::string replayId;
    std::string recoveryId;
    int deadlineSeconds = 300;
    enum class Action
    {
        None,
        Status,
        ProviderOwnershipStatus,
        LiveProviderOwnershipStatus,
        TimerProviderOwnershipStatus,
        RecordingMarksProviderOwnershipStatus,
        RecordingCutProviderOwnershipStatus,
        SetNativeProbeOwner,
        ClearNativeProbeOwner,
        SetLiveOwner,
        ClearLiveOwner,
        SetTimerCreateOwner,
        SetTimerCrudOwner,
        ClearTimerOwner,
        SetRecordingMarksOwner,
        ClearRecordingMarksOwner,
        SetRecordingCutOwner,
        ClearRecordingCutOwner,
        EnqueueLegacyProbe,
        EnqueueNativeProbe,
        Replay,
        CloseRecovery,
        ReopenRecovery,
        FaultReceipt,
        FaultResult
    };
    Action action = Action::None;

    for (int index = 1; index < argc; ++index)
    {
        const std::string argument = argv[index];
        if (argument == "--database" && index + 1 < argc) databasePath = argv[++index];
        else if (argument == "--backend" && index + 1 < argc) backendId = argv[++index];
        else if (argument == "--deadline-seconds" && index + 1 < argc) deadlineSeconds = std::atoi(argv[++index]);
        else if (argument == "--status") action = action == Action::None ? Action::Status : Action::None;
        else if (argument == "--provider-ownership-status")
            action = action == Action::None ? Action::ProviderOwnershipStatus : Action::None;
        else if (argument == "--live-provider-ownership-status")
            action = action == Action::None ? Action::LiveProviderOwnershipStatus : Action::None;
        else if (argument == "--timer-provider-ownership-status")
            action = action == Action::None ? Action::TimerProviderOwnershipStatus : Action::None;
        else if (argument == "--recording-marks-provider-ownership-status")
            action = action == Action::None ? Action::RecordingMarksProviderOwnershipStatus : Action::None;
        else if (argument == "--recording-cut-provider-ownership-status")
            action = action == Action::None ? Action::RecordingCutProviderOwnershipStatus : Action::None;
        else if (argument == "--set-native-probe-owner")
            action = action == Action::None ? Action::SetNativeProbeOwner : Action::None;
        else if (argument == "--clear-native-probe-owner")
            action = action == Action::None ? Action::ClearNativeProbeOwner : Action::None;
        else if (argument == "--set-live-owner")
            action = action == Action::None ? Action::SetLiveOwner : Action::None;
        else if (argument == "--clear-live-owner")
            action = action == Action::None ? Action::ClearLiveOwner : Action::None;
        else if (argument == "--set-timer-create-owner")
            action = action == Action::None ? Action::SetTimerCreateOwner : Action::None;
        else if (argument == "--set-timer-crud-owner")
            action = action == Action::None ? Action::SetTimerCrudOwner : Action::None;
        else if (argument == "--clear-timer-owner")
            action = action == Action::None ? Action::ClearTimerOwner : Action::None;
        else if (argument == "--set-recording-marks-owner")
            action = action == Action::None ? Action::SetRecordingMarksOwner : Action::None;
        else if (argument == "--clear-recording-marks-owner")
            action = action == Action::None ? Action::ClearRecordingMarksOwner : Action::None;
        else if (argument == "--set-recording-cut-owner")
            action = action == Action::None ? Action::SetRecordingCutOwner : Action::None;
        else if (argument == "--clear-recording-cut-owner")
            action = action == Action::None ? Action::ClearRecordingCutOwner : Action::None;
        else if (argument == "--enqueue-probe")
            action = action == Action::None ? Action::EnqueueLegacyProbe : Action::None;
        else if (argument == "--enqueue-native-probe")
            action = action == Action::None ? Action::EnqueueNativeProbe : Action::None;
        else if (argument == "--replay" && index + 1 < argc)
        {
            action = action == Action::None ? Action::Replay : Action::None;
            replayId = argv[++index];
        }
        else if ((argument == "--close-hevc-stage-recovery" ||
                  argument == "--reopen-hevc-stage-recovery") && index + 1 < argc)
        {
            action = action == Action::None
                ? (argument == "--close-hevc-stage-recovery"
                    ? Action::CloseRecovery : Action::ReopenRecovery)
                : Action::None;
            recoveryId = argv[++index];
        }
        else if (argument == "--arm-lost-receipt-response")
            action = action == Action::None ? Action::FaultReceipt : Action::None;
        else if (argument == "--arm-lost-result-response")
            action = action == Action::None ? Action::FaultResult : Action::None;
        else
        {
            usage();
            return 64;
        }
    }

    if (action == Action::None || !backendAgentCommandSafeIdentifier(backendId) ||
        deadlineSeconds < 30 || deadlineSeconds > 3600 ||
        (action == Action::Replay && !backendAgentCommandSafeIdentifier(replayId)))
    {
        usage();
        return 64;
    }

    const bool recovery = action == Action::CloseRecovery ||
                          action == Action::ReopenRecovery;
    if (recovery && (::geteuid() != 0 ||
        !vdrsuite::mediatools::shrinkOpaqueId(recoveryId, "op_")))
    {
        std::cerr << "HEVC recovery administration requires root and an exact operation ID" << std::endl;
        return 64;
    }

    Database database;
    if (!database.open(databasePath))
    {
        std::cerr << "failed to open Backend Agent database" << std::endl;
        return 74;
    }
    AccountabilityEventRepository accountability(database);
    BackendAgentRepository agents(database);
    BackendAgentCommandRepository commands(database);
    if (recovery)
    {
        using namespace vdrsuite::operations;
        MutationOperationRepository operations(database);
        vdrsuite::addons::MediaShrinkReviewRepository reviews(database, operations);
        const auto selected = operations.findById(recoveryId);
        const auto assignment = commands.findAssignmentForOperation(
            backendId, recoveryId, vdrsuite::mediatools::kMediaShrinkStageCommandType);
        const auto payload = operations.findPayloadByOperationId(recoveryId);
        if (!selected.ok() || !assignment || !payload.ok())
        {
            std::cerr << "original_stage_assignment_unavailable" << std::endl;
            return 1;
        }
        const auto& op = selected.operation;
        const auto result = commands.resultForCommand(assignment->commandId);
        const auto now = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        vdrsuite::mediatools::MediaShrinkAgentSelection selection;
        if (op.backendId != backendId || op.operationId != recoveryId ||
            op.actionFamily != "media.shrink.stage" ||
            op.resourceType != "Recording" || op.state != MutationOperationState::outcomeUnknown ||
            op.backendGeneration != assignment->backendGeneration ||
            assignment->operationId != op.operationId ||
            assignment->backendId != backendId || assignment->deadline > now ||
            !backendAgentCommandValidAssignment(*assignment) ||
            payload.payload.payloadType != assignment->commandType ||
            payload.payload.payloadVersion != assignment->payloadVersion ||
            payload.payload.payload != assignment->payload ||
            !vdrsuite::mediatools::parseMediaShrinkAgentSelection(
                assignment->commandType, assignment->payload, selection) ||
            selection.recordingId != op.resourceId ||
            !result || !backendAgentCommandValidResult(*result) ||
            result->commandId != assignment->commandId ||
            result->requestFingerprint != assignment->requestFingerprint ||
            result->jobId != assignment->jobId ||
            result->attemptId != assignment->attemptId ||
            result->claimEpoch != assignment->claimEpoch ||
            result->backendId != assignment->backendId ||
            result->agentId != assignment->agentId ||
            result->agentInstanceId != assignment->agentInstanceId ||
            result->backendGeneration != assignment->backendGeneration ||
            result->completedAt < assignment->assignedAt ||
            result->completedAt > now ||
            result->errorCategory != "executor_unknown" ||
            !vdrsuite::mediatools::shrinkUnknownStageAllowsPrivateReadback(*result))
        {
            std::cerr << "stage_not_eligible_for_administrative_recovery_disposition" << std::endl;
            return 1;
        }
        const bool closed = action == Action::CloseRecovery;
        const std::string original = "agent.media.shrink:" + assignment->commandId;
        const auto stopped = vdrsuite::addons::mediaShrinkRecoveryClosedReference(
            assignment->commandId);
        if (op.resultReference != original && op.resultReference != stopped)
        {
            std::cerr << "stage_reference_mismatch" << std::endl;
            return 1;
        }
        // Audit the explicit request before the canonical Operations CAS.
        // Never fabricate a verified execution result.
        const auto context = administrator(backendId);
        AccountabilityEvent event;
        event.eventId = backendAgentGenerateOpaqueId("evt_", 12);
        event.classes = "accountability,backend-agent-command";
        event.eventType = "media.shrink.recovery.administration";
        event.severity = "info";
        event.occurredAt = std::to_string(now);
        event.actorId = context.actor.actorId;
        event.actorType = actorTypeName(context.actor.type);
        event.authenticationState = authenticationStateName(context.authenticationState);
        event.permission = "role.admin";
        event.backendId = backendId;
        event.operationId = recoveryId;
        event.requestId = context.requestId;
        event.correlationId = context.correlationId;
        event.action = closed ? "media.shrink.recovery.close" : "media.shrink.recovery.reopen";
        event.decision = "allow";
        event.reasonCode = "explicit_local_operator_disposition";
        event.outcome = "requested";
        if (!accountability.append(event) ||
            !reviews.setStageRecoveryClosed(backendId, recoveryId,
                op.operationRevision, assignment->commandId, closed, now))
        {
            std::cerr << "recovery_disposition_not_committed" << std::endl;
            return 1;
        }
        std::cout << "{\"operationId\":\"" << escape(recoveryId)
                  << "\",\"state\":\"outcome_unknown\",\"recoveryClosed\":"
                  << (closed ? "true" : "false") << "}" << std::endl;
        return 0;
    }
    const bool statusOnly =
        action == Action::Status ||
        action == Action::ProviderOwnershipStatus ||
        action == Action::LiveProviderOwnershipStatus ||
        action == Action::TimerProviderOwnershipStatus ||
        action == Action::RecordingMarksProviderOwnershipStatus ||
        action == Action::RecordingCutProviderOwnershipStatus;
    if (!statusOnly &&
        (!accountability.ensureSchema() || !agents.ensureSchema() || !commands.ensureSchema()))
    {
        std::cerr << "failed to initialize Backend Agent command repositories" << std::endl;
        return 74;
    }
    BackendAgentCommandDeliveryService service(commands, agents, accountability);
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();

    if (action == Action::Status)
    {
        const auto summary = service.summaryForBackend(backendId);
        std::cout << "{\"present\":" << (summary.present ? "true" : "false");
        if (summary.present)
        {
            std::cout
                << ",\"commandId\":\"" << escape(summary.commandId)
                << "\",\"commandType\":\"" << escape(summary.commandType)
                << "\",\"state\":\"" << escape(summary.state)
                << "\",\"receiptCategory\":\"" << escape(summary.receiptCategory)
                << "\",\"resultCategory\":\"" << escape(summary.resultCategory)
                << "\",\"dispatchState\":\"" << escape(summary.dispatchState)
                << "\",\"verificationState\":\"" << escape(summary.verificationState)
                << "\",\"backendGeneration\":" << summary.backendGeneration
                << ",\"claimEpoch\":" << summary.claimEpoch
                << ",\"deliveryCount\":" << summary.deliveryCount
                << ",\"receiptReplayCount\":" << summary.receiptReplayCount
                << ",\"resultReplayCount\":" << summary.resultReplayCount
                << ",\"deadline\":" << summary.deadline;
        }
        std::cout << "}" << std::endl;
        return 0;
    }

    if (action == Action::ProviderOwnershipStatus)
    {
        printOwnershipStatus(commands, backendId, "vdr.native");
        return 0;
    }
    if (action == Action::LiveProviderOwnershipStatus)
    {
        printOwnershipStatus(commands, backendId, "vdr.live");
        return 0;
    }
    if (action == Action::TimerProviderOwnershipStatus)
    {
        printOwnershipStatus(
            commands,
            backendId,
            vdrsuite::agent::kBackendAgentNativeTimerCreateAuthorityDomain);
        return 0;
    }
    if (action == Action::RecordingMarksProviderOwnershipStatus)
    {
        printOwnershipStatus(
            commands,
            backendId,
            vdrsuite::agent::kBackendAgentRecordingMarksModifyAuthorityDomain);
        return 0;
    }
    if (action == Action::RecordingCutProviderOwnershipStatus)
    {
        printOwnershipStatus(
            commands,
            backendId,
            vdrsuite::agent::kBackendAgentRecordingCutAuthorityDomain);
        return 0;
    }

    if (action == Action::SetNativeProbeOwner ||
        action == Action::SetLiveOwner ||
        action == Action::SetTimerCreateOwner ||
        action == Action::SetTimerCrudOwner ||
        action == Action::SetRecordingMarksOwner ||
        action == Action::SetRecordingCutOwner)
    {
        const bool live = action == Action::SetLiveOwner;
        const bool timerCrud = action == Action::SetTimerCrudOwner;
        const bool timerCreate = action == Action::SetTimerCreateOwner || timerCrud;
        const bool recordingMarks = action == Action::SetRecordingMarksOwner;
        const bool recordingCut = action == Action::SetRecordingCutOwner;
        const std::string authorityDomain = recordingCut
            ? vdrsuite::agent::kBackendAgentRecordingCutAuthorityDomain
            : (recordingMarks
                ? vdrsuite::agent::kBackendAgentRecordingMarksModifyAuthorityDomain
                : (timerCreate
                    ? vdrsuite::agent::kBackendAgentNativeTimerCreateAuthorityDomain
                    : (live ? "vdr.live" : "vdr.native")));
        const std::string providerId = recordingCut
            ? vdrsuite::agent::kBackendAgentRecordingCutProviderId
            : (recordingMarks
                ? vdrsuite::agent::kBackendAgentRecordingMarksModifyProviderId
                : (timerCreate
                    ? vdrsuite::agent::kBackendAgentNativeTimerCreateProviderId
                    : "suitebridge:local"));
        const std::string providerKind = recordingCut
            ? vdrsuite::agent::kBackendAgentRecordingCutProviderKind
            : (recordingMarks
                ? vdrsuite::agent::kBackendAgentRecordingMarksModifyProviderKind
                : (timerCreate
                    ? vdrsuite::agent::kBackendAgentNativeTimerCreateProviderKind
                    : "suitebridge"));
        const std::string capability = recordingCut
            ? vdrsuite::agent::kBackendAgentRecordingCutCapability
            : (recordingMarks
                ? vdrsuite::agent::kBackendAgentRecordingMarksModifyCapability
                : (timerCreate
                    ? vdrsuite::agent::kBackendAgentNativeTimerCreateCapability
                    : (live ? "vdr.live.stream" : "vdr.native.probe")));

        vdrsuite::agent::BackendAgentLocalProviderOwnership ownership;
        std::string reason;
        // Explicit operator opt-in: never turn observed capabilities into
        // ownership automatically. Preserve CREATE when authorizing CRUD.
        const std::vector<std::string> capabilities = timerCrud
            ? std::vector<std::string>{
                vdrsuite::agent::kBackendAgentNativeTimerCreateCapability,
                vdrsuite::agent::kBackendAgentNativeTimerUpdateCapability,
                vdrsuite::agent::kBackendAgentNativeTimerToggleCapability,
                vdrsuite::agent::kBackendAgentNativeTimerDeleteCapability}
            : std::vector<std::string>{capability};
        if (!commands.setLocalProviderOwnership(
                backendId,
                authorityDomain,
                providerId,
                providerKind,
                capabilities,
                now,
                ownership,
                reason))
        {
            std::cerr << reason << std::endl;
            return 1;
        }
        std::cout << "{\"accepted\":true,\"reasonCode\":\"" << escape(reason)
                  << "\",\"authorityDomain\":\"" << escape(ownership.authorityDomain)
                  << "\",\"providerId\":\"" << escape(ownership.providerId)
                  << "\",\"providerKind\":\"" << escape(ownership.providerKind)
                  << "\",\"ownershipGeneration\":" << ownership.ownershipGeneration
                  << "}" << std::endl;
        return 0;
    }

    if (action == Action::ClearNativeProbeOwner ||
        action == Action::ClearLiveOwner ||
        action == Action::ClearTimerOwner ||
        action == Action::ClearRecordingMarksOwner ||
        action == Action::ClearRecordingCutOwner)
    {
        const bool live = action == Action::ClearLiveOwner;
        const bool timer = action == Action::ClearTimerOwner;
        const bool recordingMarks = action == Action::ClearRecordingMarksOwner;
        const bool recordingCut = action == Action::ClearRecordingCutOwner;
        const std::string authorityDomain = recordingCut
            ? vdrsuite::agent::kBackendAgentRecordingCutAuthorityDomain
            : (recordingMarks
                ? vdrsuite::agent::kBackendAgentRecordingMarksModifyAuthorityDomain
                : (timer
                    ? vdrsuite::agent::kBackendAgentNativeTimerCreateAuthorityDomain
                    : (live ? "vdr.live" : "vdr.native")));
        std::string reason;
        if (!commands.clearLocalProviderOwnership(
                backendId, authorityDomain, now, reason))
        {
            std::cerr << reason << std::endl;
            return 1;
        }
        std::cout << "{\"accepted\":true,\"reasonCode\":\""
                  << escape(reason) << "\"}" << std::endl;
        return 0;
    }

    std::string reason;
    const auto context = administrator(backendId);
    if (action == Action::EnqueueLegacyProbe || action == Action::EnqueueNativeProbe)
    {
        const auto assignment = action == Action::EnqueueNativeProbe
            ? service.assignNativeProbe(context, backendId, now, now + deadlineSeconds, reason)
            : service.assignProbe(context, backendId, now, now + deadlineSeconds, reason);
        if (!assignment)
        {
            std::cerr << reason << std::endl;
            return 1;
        }
        std::cout
            << "{\"commandId\":\"" << escape(assignment->commandId)
            << "\",\"operationId\":\"" << escape(assignment->operationId)
            << "\",\"jobId\":\"" << escape(assignment->jobId)
            << "\",\"attemptId\":\"" << escape(assignment->attemptId)
            << "\",\"claimEpoch\":" << assignment->claimEpoch
            << ",\"requestFingerprint\":\"" << escape(assignment->requestFingerprint)
            << "\"}" << std::endl;
        return 0;
    }

    const bool accepted = action == Action::Replay
        ? service.requestReplay(context, backendId, replayId, now, reason)
        : service.armFault(
            context,
            backendId,
            action == Action::FaultReceipt ? "receipt" : "result",
            now,
            reason);
    if (!accepted)
    {
        std::cerr << reason << std::endl;
        return 1;
    }
    std::cout << "{\"accepted\":true,\"reasonCode\":\""
              << escape(reason) << "\"}" << std::endl;
    return 0;
}