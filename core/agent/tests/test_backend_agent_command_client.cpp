#include "BackendAgentClient.h"
#include "BackendAgentCommand.h"
#include "BackendAgentCommandClient.h"
#include "BackendAgentCommandStateStore.h"
#include "BackendAgentCommandJson.h"
#include "BackendAgentNativeTimerCreateExecutor.h"
#include "BackendAgentNativeTimerDeleteExecutor.h"
#include "BackendAgentNativeTimerModifyExecutor.h"
#include "ISuiteBridgeLegacyOsdInputTransport.h"
#include "LegacyOsdInputDomain.h"
#include "MediaShrinkAgentCommand.h"
#include "MediaToolsAgentExecutor.h"
#include "MediaImportRecordingEvidence.h"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace
{
class NoTransport final : public IBackendAgentControlPlaneTransport
{
public:
    int calls = 0;
    BackendAgentTransportResponse postEnrollment(const std::string&,const std::string&,const std::string&,const std::string&) override
    {
        ++calls; return {};
    }
    BackendAgentTransportResponse postAuthenticated(const std::string&,const std::string&,const std::string&,const std::string&) override
    {
        ++calls; return {};
    }
};

class HistoricalMediaResultTransport final : public IBackendAgentControlPlaneTransport
{
public:
    bool acceptResult = false;
    std::vector<std::string> calls;
    BackendAgentCommandResult lastResult;
    bool parsedResult = false;
    BackendAgentTransportResponse postEnrollment(
        const std::string&, const std::string&, const std::string&,
        const std::string&) override { return {}; }
    BackendAgentTransportResponse postAuthenticated(
        const std::string&, const std::string&, const std::string& path,
        const std::string& body) override
    {
        calls.push_back(path);
        if (path == "/api/agent/v1/commands/result") {
            std::string reason;
            parsedResult = parseBackendAgentCommandResultJson(
                body, lastResult, reason);
            assert(parsedResult);
            return acceptResult
                ? BackendAgentTransportResponse{true, 200, R"({"outcome":"accepted"})", ""}
                : BackendAgentTransportResponse{true, 409, "", "command_generation_fenced"};
        }
        if (path == "/api/agent/v1/commands/poll")
            return {true, 200,
                R"({"hasAssignment":false,"reasonCode":"no_command_available"})",
                ""};
        assert(false && "Unexpected historical command transport");
        return {};
    }
};

BackendAgentCommandAssignment assignment()
{
    BackendAgentCommandAssignment value;
    value.present=true;value.requestId="req_restart";value.correlationId="corr_restart";
    value.operationId="op_restart";value.jobId="job_restart";value.attemptId="att_restart";
    value.claimEpoch=1;value.commandId="cmd_restart";value.backendId="default";
    value.agentId="agt_client";value.agentInstanceId="agi_old";value.backendGeneration=7;
    value.commandType="probe.noop";value.payloadVersion=1;value.payload="{}";
    value.verificationPolicy="none";value.assignedAt=100;value.deadline=500;
    value.requestFingerprint=backendAgentCommandFingerprint(value);
    assert(backendAgentCommandValidAssignment(value));
    return value;
}

void writeState(const std::string& path,bool resultAcknowledged)
{
    const auto value=assignment();
    std::ofstream out(path);
    out<<"version=1\nprotocol_version="<<value.protocolVersion
       <<"\nrequest_id="<<value.requestId<<"\ncorrelation_id="<<value.correlationId
       <<"\noperation_id="<<value.operationId<<"\njob_id="<<value.jobId
       <<"\nattempt_id="<<value.attemptId<<"\nclaim_epoch="<<value.claimEpoch
       <<"\ncommand_id="<<value.commandId<<"\nbackend_id="<<value.backendId
       <<"\nagent_id="<<value.agentId<<"\nagent_instance_id="<<value.agentInstanceId
       <<"\nbackend_generation="<<value.backendGeneration<<"\ncommand_type="<<value.commandType
       <<"\npayload_version="<<value.payloadVersion<<"\npayload="<<value.payload
       <<"\nrequest_fingerprint="<<value.requestFingerprint
       <<"\nverification_policy="<<value.verificationPolicy
       <<"\nassigned_at="<<value.assignedAt<<"\ndeadline="<<value.deadline
       <<"\nreceipt_category=accepted\nreceived_at=110\nreceipt_reason=durably_recorded"
       <<"\nreceipt_acknowledged=1\ndispatch_state=effect_reported\nresult_present=1"
       <<"\nresult_acknowledged="<<(resultAcknowledged?1:0)
       <<"\nverification_state=not_required\nresult_category=succeeded"
       <<"\nerror_category=none\nretry_classification=none"
       <<"\nbounded_diagnostics=probe.noop completed without native side effect"
       <<"\ncompleted_at=120\n";
    out.close();
    assert(chmod(path.c_str(),0600)==0);
}

using vdrsuite::agent::BackendAgentLocalProviderFacts;

BackendAgentLocalProviderFacts timerFacts(
    std::vector<std::string> capabilities,
    const std::string& epoch = "pie_timer_activation",
    bool available = true)
{
    BackendAgentLocalProviderFacts facts;
    facts.providerId = "suitebridge:local";
    facts.providerKind = "suitebridge";
    facts.providerInstanceEpoch = epoch;
    facts.providerGeneration = 1;
    facts.capabilityRevision = 1;
    facts.available = available;
    facts.capabilities = std::move(capabilities);
    return facts;
}

class PollTransport final : public IBackendAgentControlPlaneTransport
{
public:
    std::string requestBody;
    BackendAgentTransportResponse postEnrollment(
        const std::string&, const std::string&, const std::string&,
        const std::string&) override
    {
        return {};
    }
    BackendAgentTransportResponse postAuthenticated(
        const std::string&, const std::string&, const std::string& path,
        const std::string& body) override
    {
        assert(path == "/api/agent/v1/commands/poll");
        requestBody = body;
        return {
            true, 200,
            "{\"hasAssignment\":false,\"reasonCode\":\"no_command_available\"}",
            ""};
    }
};

class CreateTransport final
    : public vdrsuite::agent::IBackendAgentNativeTimerCreateTransport
{
public:
    BackendAgentLocalProviderFacts facts = timerFacts({"vdr.timer.create"});
    bool discoverProvider(
        BackendAgentLocalProviderFacts& value, std::string& reason) override
    {
        value = facts; reason = facts.available ? "enabled" : "disabled";
        return true;
    }
    vdrsuite::agent::BackendAgentNativeTimerCreateTransportReply createTimer(
        const vdrsuite::agent::BackendAgentNativeTimerCreateTransportRequest&)
        override
    {
        return {};
    }
};

class DeleteTransport final
    : public vdrsuite::agent::IBackendAgentNativeTimerDeleteTransport
{
public:
    BackendAgentLocalProviderFacts facts = timerFacts({"vdr.timer.delete"});
    bool discoverProvider(
        BackendAgentLocalProviderFacts& value, std::string& reason) override
    {
        value = facts; reason = facts.available ? "enabled" : "disabled";
        return true;
    }
    vdrsuite::agent::BackendAgentNativeTimerDeleteTransportReply deleteTimer(
        const vdrsuite::agent::BackendAgentNativeTimerDeleteTransportRequest&)
        override
    {
        return {};
    }
};

class ModifyTransport final
    : public vdrsuite::agent::IBackendAgentNativeTimerModifyTransport
{
public:
    BackendAgentLocalProviderFacts facts =
        timerFacts({"vdr.timer.update", "vdr.timer.toggle"});
    bool discoverProvider(
        BackendAgentLocalProviderFacts& value, std::string& reason) override
    {
        value = facts; reason = facts.available ? "enabled" : "disabled";
        return true;
    }
    vdrsuite::agent::BackendAgentNativeTimerModifyTransportReply modifyTimer(
        const vdrsuite::agent::BackendAgentNativeTimerModifyTransportRequest&)
        override
    {
        return {};
    }
};


class OsdInputTransport final
    : public vdrsuite::agent::ISuiteBridgeLegacyOsdInputTransport
{
public:
    bool available = true;
    int dispatches = 0;
    LegacyOsdInputCommand lastCommand;
    std::string lastFingerprint;
    vdrsuite::agent::SuiteBridgeCommandReply reply{
        vdrsuite::agent::SuiteBridgeTransportStatus::Success,
        900,
        "{\"resultCategory\":\"dispatched_unverified\"}",
        ""};

    bool legacyOsdInputAvailable() override
    {
        return available;
    }

    vdrsuite::agent::SuiteBridgeCommandReply executeLegacyOsdInput(
        const LegacyOsdInputCommand& command,
        const std::string& requestFingerprint) override
    {
        ++dispatches;
        lastCommand = command;
        lastFingerprint = requestFingerprint;
        return reply;
    }
};

class OsdInputCommandTransport final : public IBackendAgentControlPlaneTransport
{
public:
    BackendAgentCommandAssignment assignment;
    std::vector<std::string> calls;
    BackendAgentCommandResult result;

    BackendAgentTransportResponse postEnrollment(
        const std::string&, const std::string&, const std::string&,
        const std::string&) override
    {
        return {};
    }

    BackendAgentTransportResponse postAuthenticated(
        const std::string&, const std::string&,
        const std::string& path,
        const std::string& body) override
    {
        calls.push_back(path);
        if (path == "/api/agent/v1/commands/poll")
        {
            BackendAgentCommandPollRequest request;
            std::string reason;
            assert(parseBackendAgentCommandPollRequestJson(
                body, request, reason));
            assert(std::find(
                request.supportedCommandTypes.begin(),
                request.supportedCommandTypes.end(),
                kLegacyOsdInputCommandType) !=
                request.supportedCommandTypes.end());
            BackendAgentCommandPollResult poll;
            poll.accepted = true;
            poll.reasonCode = "command_assigned";
            poll.assignment = assignment;
            return {
                true, 200,
                serializeBackendAgentCommandPollResponseJson(poll),
                ""};
        }
        if (path == "/api/agent/v1/commands/receipt")
        {
            BackendAgentCommandReceipt receipt;
            std::string reason;
            assert(parseBackendAgentCommandReceiptJson(
                body, receipt, reason));
            assert(receipt.commandId == assignment.commandId);
            return {
                true, 200,
                "{\"outcome\":\"accepted\","
                "\"reasonCode\":\"command_receipt_accepted\"}",
                ""};
        }
        if (path == "/api/agent/v1/commands/result")
        {
            std::string reason;
            assert(parseBackendAgentCommandResultJson(
                body, result, reason));
            return {
                true, 200,
                "{\"outcome\":\"accepted\","
                "\"reasonCode\":\"command_result_accepted\"}",
                ""};
        }
        assert(false);
        return {};
    }
};

std::int64_t commandNow()
{
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

BackendAgentCommandAssignment osdInputAssignment(
    const std::string& suffix)
{
    const std::int64_t now = commandNow();
    LegacyOsdInputCommand input;
    input.inputCommandId = "input_" + suffix;
    input.legacyOsdSessionId = "los_input";
    input.sessionRevision = 7;
    input.viewerBindingId = "ovb_input";
    input.controllerLeaseId = "ocl_input";
    input.controllerLeaseEpoch = 3;
    input.leaseRevision = 2;
    input.actorId = "user:controller";
    input.clientInstanceId = "device:browser";
    input.backendId = "default";
    input.backendGeneration = 8;
    input.osdSurfaceId = "primary-native-osd";
    input.osdEpoch = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    input.action = LegacyOsdInputAction::Ok;
    input.deadline = now + 3;
    input.correlationId = "corr:input";

    BackendAgentCommandAssignment value;
    value.present = true;
    value.requestId = "req_input_" + suffix;
    value.correlationId = "corr_input_" + suffix;
    value.operationId = "osdi:input_" + suffix;
    value.jobId = "job_input_" + suffix;
    value.attemptId = "att_input_" + suffix;
    value.claimEpoch = 1;
    value.commandId = "cmd_input_" + suffix;
    value.backendId = "default";
    value.agentId = "agt_client";
    value.agentInstanceId = "agi_current";
    value.backendGeneration = 8;
    value.commandType = kLegacyOsdInputCommandType;
    value.payloadVersion = kLegacyOsdInputPayloadVersion;
    value.payload = legacyOsdInputCommandSerialize(input);
    value.verificationPolicy = "dispatch_only";
    value.assignedAt = now;
    value.deadline = input.deadline;
    value.requestFingerprint = backendAgentCommandFingerprint(value);
    assert(backendAgentCommandValidAssignment(value));
    return value;
}

BackendAgentCommandPollRequest capturePoll(
    const BackendAgentCommandClientConfig& config,
    const BackendAgentCommandClientContext& context,
    PollTransport& transport,
    std::string& reason)
{
    assert(pollBackendAgentCommand(config, context, transport, reason));
    BackendAgentCommandPollRequest request;
    assert(parseBackendAgentCommandPollRequestJson(
        transport.requestBody, request, reason));
    assert(request.refreshCapabilities);
    return request;
}

void testMediaToolsPollAcceptsReviewedShrinkTypes()
{
    using namespace vdrsuite::mediatools;
    BackendAgentCommandPollRequest poll;
    poll.backendId = "default";
    poll.agentInstanceId = "agi_media_tools";
    poll.backendGeneration = 8;
    poll.refreshCapabilities = true;
    poll.supportedCommandTypes = {
        "addon.media.import", kMediaImportReadbackCommandType,
        kMediaShrinkStageCommandType,
        kMediaShrinkPublishCommandType
    };
    std::string reason;
    BackendAgentCommandPollRequest parsed;
    const auto json = serializeBackendAgentCommandPollRequestJson(poll);
    assert(parseBackendAgentCommandPollRequestJson(json, parsed, reason));
    assert(parsed.supportedCommandTypes == poll.supportedCommandTypes);
    assert(parsed.refreshCapabilities);

    poll.supportedCommandTypes.push_back("addon.media.shrink.unknown");
    assert(!parseBackendAgentCommandPollRequestJson(
        serializeBackendAgentCommandPollRequestJson(poll), parsed, reason));
    assert(reason == "invalid_command_poll_payload");
    poll.supportedCommandTypes.pop_back();
    poll.supportedCommandTypes.push_back(kMediaShrinkStageCommandType);
    assert(!parseBackendAgentCommandPollRequestJson(
        serializeBackendAgentCommandPollRequestJson(poll), parsed, reason));
    assert(reason == "invalid_command_poll_payload");
}

void testReadbackCommandContract()
{
    using namespace vdrsuite::mediatools;
    const std::string source = "source_readback_123456";
    const std::string command = "cmd_original_readback";
    const std::string evidence = recordingPathEvidence(
        "/srv/vdr/Imported/2026-10-27.22.00.00-0.rec");
    const std::string payload =
        mediaImportReadbackPayload(source, command, evidence);
    std::string decodedSource, decodedCommand, decodedEvidence;
    assert(parseMediaImportReadbackPayload(
        payload, decodedSource, decodedCommand, decodedEvidence));
    assert(decodedSource == source && decodedCommand == command &&
           decodedEvidence == evidence);
    assert(!parseMediaImportReadbackPayload(
        mediaImportReadbackPayload(source, command, "not_verified"),
        decodedSource, decodedCommand, decodedEvidence));
    assert(!parseMediaImportReadbackPayload(
        payload + " ", decodedSource, decodedCommand, decodedEvidence));
    auto assignmentValue = assignment();
    assignmentValue.commandType = kMediaImportReadbackCommandType;
    assignmentValue.payloadVersion = 1;
    assignmentValue.payload = payload;
    assignmentValue.requestFingerprint =
        backendAgentCommandFingerprint(assignmentValue);
    assert(backendAgentCommandValidAssignment(assignmentValue));
    assignmentValue.verificationPolicy = "reconciliation_required";
    assignmentValue.requestFingerprint =
        backendAgentCommandFingerprint(assignmentValue);
    assert(!backendAgentCommandValidAssignment(assignmentValue));

    const auto sourceProof = mediaImportSourceEvidence(
        "/ci-only/media-in/Film.mp4", 17, 42, 2048, 100, 1234);
    const auto paired = mediaImportReadbackPayload(
        source, command, evidence, sourceProof);
    std::string decodedProof;
    assert(parseMediaImportReadbackPayload(
        paired, decodedSource, decodedCommand, decodedEvidence, decodedProof));
    assert(decodedProof == sourceProof && decodedEvidence == evidence);
    assignmentValue.verificationPolicy = "none";
    assignmentValue.payloadVersion = 2;
    assignmentValue.payload = paired;
    assignmentValue.requestFingerprint =
        backendAgentCommandFingerprint(assignmentValue);
    assert(backendAgentCommandValidAssignment(assignmentValue));
    assignmentValue.payloadVersion = 1;
    assignmentValue.requestFingerprint =
        backendAgentCommandFingerprint(assignmentValue);
    assert(!backendAgentCommandValidAssignment(assignmentValue));
    assert(!parseMediaImportReadbackPayload(
        paired + " ", decodedSource, decodedCommand, decodedEvidence, decodedProof));
}

// The production command-client composition must durably acknowledge the
// Core-readback notice, including a lost-result-ACK restart. It must never call
// the media import executor or touch any source file.
class ReadbackOnlyExecutor final : public vdrsuite::mediatools::IMediaImportAgentExecutor
{
public:
    int authorizationCalls = 0;
    int executionCalls = 0;
    int cleanupCalls = 0;
    vdrsuite::mediatools::MediaImportCleanupOutcome nextCleanup =
        vdrsuite::mediatools::MediaImportCleanupOutcome::removed;
    bool available() override { return true; }
    bool authorize(const BackendAgentCommandAssignment&,
                   const std::string&, std::uint64_t) override
    {
        ++authorizationCalls;
        return false;
    }
    vdrsuite::mediatools::MediaImportAgentOutcome execute(
        const BackendAgentCommandAssignment&) override
    {
        ++executionCalls;
        return vdrsuite::mediatools::MediaImportAgentOutcome::rejected;
    }
    vdrsuite::mediatools::MediaImportCleanupOutcome cleanupConfirmedSource(
        const std::string&, const std::string&) override
    {
        ++cleanupCalls;
        return nextCleanup;
    }
};

class ReadbackNoticeTransport final : public IBackendAgentControlPlaneTransport
{
public:
    BackendAgentCommandAssignment notice;
    int polls = 0;
    int receipts = 0;
    int results = 0;
    bool dropFirstResultAck = true;
    BackendAgentCommandResult lastResult;

    BackendAgentTransportResponse postEnrollment(
        const std::string&, const std::string&, const std::string&,
        const std::string&) override
    {
        return {};
    }
    BackendAgentTransportResponse postAuthenticated(
        const std::string&, const std::string&, const std::string& path,
        const std::string& body) override
    {
        if (path == "/api/agent/v1/commands/poll")
        {
            ++polls;
            BackendAgentCommandPollRequest request;
            std::string why;
            assert(parseBackendAgentCommandPollRequestJson(body, request, why));
            assert(std::find(request.supportedCommandTypes.begin(),
                request.supportedCommandTypes.end(),
                vdrsuite::mediatools::kMediaImportReadbackCommandType) !=
                request.supportedCommandTypes.end());
            BackendAgentCommandPollResult response;
            response.accepted = true;
            response.reasonCode = "command_assigned";
            response.assignment = notice;
            return {true, 200,
                serializeBackendAgentCommandPollResponseJson(response), ""};
        }
        if (path == "/api/agent/v1/commands/receipt")
        {
            ++receipts;
            BackendAgentCommandReceipt receipt;
            std::string why;
            assert(parseBackendAgentCommandReceiptJson(body, receipt, why));
            assert(receipt.commandId == notice.commandId);
            return {true, 200,
                "{\"outcome\":\"accepted\",\"reasonCode\":\"command_receipt_accepted\"}",
                ""};
        }
        if (path == "/api/agent/v1/commands/result")
        {
            ++results;
            std::string why;
            assert(parseBackendAgentCommandResultJson(body, lastResult, why));
            assert(lastResult.commandId == notice.commandId);
            if (dropFirstResultAck && results == 1)
                return {false, 0, "", "connection_lost_after_commit"};
            return {true, 200,
                "{\"outcome\":\"accepted\",\"reasonCode\":\"command_result_accepted\"}",
                ""};
        }
        assert(false);
        return {};
    }
};

class DeleteOutcomeExecutor final : public vdrsuite::mediatools::IMediaImportAgentExecutor
{
public:
    vdrsuite::mediatools::MediaImportAgentOutcome outcome =
        vdrsuite::mediatools::MediaImportAgentOutcome::rejected;
    std::string failure;
    std::string archiveEvidence;
    int executions = 0;
    bool available() override { return true; }
    bool authorize(const BackendAgentCommandAssignment&,
                   const std::string&, std::uint64_t) override { return true; }
    vdrsuite::mediatools::MediaImportAgentOutcome execute(
        const BackendAgentCommandAssignment&) override { ++executions; return outcome; }
    std::string takeFailureCode() override { return failure; }
    std::string takeFailureArchiveEvidence() override { return archiveEvidence; }
};

// Executor outcome -> durable wire result for a confirmed source deletion.
void testDeleteOutcomeResultMapping()
{
    using namespace vdrsuite::mediatools;
    const std::string path = "/tmp/vdr-suite-delete-outcome-state";
    const BackendAgentCommandClientContext context{
        "agt_client", "secret-material-at-least-thirty-two-bytes",
        "default", "agi_current", 8};
    for (const bool uncertain : {false, true}) {
        std::remove(path.c_str());
        DeleteOutcomeExecutor executor;
        if (uncertain) {
            executor.outcome = MediaImportAgentOutcome::unknown;
            executor.failure = "source_removal_uncertain";
        }
        BackendAgentCommandClientConfig config;
        config.statePath = path;
        config.mediaImportExecutor = &executor;
        config.commandTypes = {
            kMediaImportCommandType, kMediaImportReadbackCommandType};
        ReadbackNoticeTransport transport;
        transport.dropFirstResultAck = false;
        auto& a = transport.notice;
        a = assignment();
        a.agentInstanceId = context.agentInstanceId;
        a.backendGeneration = context.backendGeneration;
        a.commandType = kMediaImportCommandType;
        a.payload = mediaImportSelectionJson(
            "scan_0123456789abcdef0123456789abcdef",
            MediaImportDecision::deleteDuplicate);
        a.payloadVersion = mediaImportSelectionVersion(
            MediaImportDecision::deleteDuplicate, a.payload);
        a.verificationPolicy = "reconciliation_required";
        a.assignedAt = commandNow() - 1;
        a.deadline = commandNow() + 240;
        a.requestFingerprint = backendAgentCommandFingerprint(a);
        assert(backendAgentCommandValidAssignment(a));
        std::string reason;
        pollBackendAgentCommand(config, context, transport, reason);
        assert(transport.results == 1);
        const auto& r = transport.lastResult;
        assert(r.dispatchState == "starting");
        assert(r.verificationState == "outcome_unknown");
        assert(r.resultCategory == (uncertain ? "outcome_unknown" : "rejected"));
        assert(r.errorCategory == (uncertain ? "executor_unknown" : "fenced"));
        assert(r.retryClassification == (uncertain ? "reconcile_only" : "none"));
        assert(r.boundedDiagnostics == (uncertain
            ? "media_import_failure:source_removal_uncertain"
            : "Media import rejected without effect"));
    }
    std::remove(path.c_str());
}

// The proof travels through the actual Agent journal/result serialization
// and is replayed with the original identity after a lost ACK, not executed.
void testPrePublicationArchiveEvidence()
{
    using namespace vdrsuite::mediatools;
    const std::string path = "/tmp/vdr-suite-import-archive-proof-state";
    const BackendAgentCommandClientContext context{
        "agt_client", "secret-material-at-least-thirty-two-bytes",
        "default", "agi_current", 8};
    for (const std::string failure : {"worker_failed", "ffmpeg_failed", "index_missing_or_empty", "ffmpeg_permission_denied", "import_lock_permission_denied", "import_lock_read_only", "import_lock_open_failed", "import_lock_acquire_failed"}) {
        const bool proven = failure != "worker_failed";
        std::remove(path.c_str());
        DeleteOutcomeExecutor executor;
        executor.outcome = MediaImportAgentOutcome::unknown;
        executor.failure = failure;
        executor.archiveEvidence = mediaImportFailureEvidence(
            mediaImportArchiveProof("fixture archive"),
            mediaImportSourceEvidence("/ci-only/media-in/Film.mp4", 17, 42, 2048, 100, 1234));
        BackendAgentCommandClientConfig config;
        config.statePath = path;
        config.mediaImportExecutor = &executor;
        config.commandTypes = {kMediaImportCommandType, kMediaImportReadbackCommandType};
        ReadbackNoticeTransport transport;
        auto& a = transport.notice;
        a = assignment();
        a.agentInstanceId = context.agentInstanceId;
        a.backendGeneration = context.backendGeneration;
        a.commandType = kMediaImportCommandType;
        a.payload = mediaImportSelectionJson(
            "scan_0123456789abcdef0123456789abcdef", MediaImportDecision::import);
        a.payloadVersion = mediaImportSelectionVersion(MediaImportDecision::import, a.payload);
        a.verificationPolicy = "reconciliation_required";
        a.assignedAt = commandNow() - 1;
        a.deadline = commandNow() + 240;
        a.requestFingerprint = backendAgentCommandFingerprint(a);
        assert(backendAgentCommandValidAssignment(a));
        std::string reason;
        assert(!pollBackendAgentCommand(config, context, transport, reason));
        assert(executor.executions == 1 && transport.results == 1);
        const auto result = transport.lastResult;
        assert(result.resultEvidence == (proven ? executor.archiveEvidence : std::string{}));
        assert(result.boundedDiagnostics == "media_import_failure:" + executor.failure);
        vdrsuite::agent::commandstate::LocalState saved;
        assert(vdrsuite::agent::commandstate::load(path, saved, reason));
        assert(saved.resultPresent && !saved.resultAcknowledged);
        assert(saved.result.resultEvidence == result.resultEvidence);
        if (proven) {
            auto current = context;
            current.agentInstanceId = "agi_restarted";
            ++current.backendGeneration;
            DeleteOutcomeExecutor restarted;
            config.mediaImportExecutor = &restarted;
            assert(reconcileBackendAgentCommandState(config, current, transport, reason));
            assert(reason == "historical_media_import_archive_failure_reconciled");
            assert(transport.results == 2 && restarted.executions == 0);
            assert(backendAgentCommandResultIdentity(transport.lastResult) ==
                   backendAgentCommandResultIdentity(result));
        }
        std::remove(path.c_str());
    }
}

void testReadbackNoticeAgentRestartDoesNotExecuteImport()
{
    using namespace vdrsuite::mediatools;
    const std::string path = "/tmp/vdr-suite-readback-notification-state";
    std::remove(path.c_str());
    ReadbackOnlyExecutor executor;
    BackendAgentCommandClientConfig config;
    config.statePath = path;
    config.mediaImportExecutor = &executor;
    config.commandTypes = {kMediaImportCommandType, kMediaImportReadbackCommandType};
    const BackendAgentCommandClientContext context{
        "agt_client", "secret-material-at-least-thirty-two-bytes",
        "default", "agi_current", 8};
    ReadbackNoticeTransport transport;
    transport.notice = assignment();
    transport.notice.agentInstanceId = context.agentInstanceId;
    transport.notice.backendGeneration = context.backendGeneration;
    transport.notice.commandType = kMediaImportReadbackCommandType;
    transport.notice.payloadVersion = 1;
    transport.notice.payload = mediaImportReadbackPayload(
        "source_readback_123456", "cmd_original_readback",
        recordingPathEvidence("/srv/vdr/Imported/2026-10-27.22.00.00-0.rec"));
    transport.notice.verificationPolicy = "none";
    transport.notice.assignedAt = commandNow() - 1;
    transport.notice.deadline = commandNow() + 240;
    transport.notice.requestFingerprint =
        backendAgentCommandFingerprint(transport.notice);
    assert(backendAgentCommandValidAssignment(transport.notice));

    std::string reason;
    assert(!pollBackendAgentCommand(config, context, transport, reason));
    assert(transport.polls == 1 && transport.receipts == 1);
    assert(transport.results == 1);
    assert(transport.lastResult.resultCategory == "succeeded");
    assert(transport.lastResult.verificationState == "verified");
    assert(transport.lastResult.boundedDiagnostics.find("no source cleanup") !=
           std::string::npos);
    assert(executor.authorizationCalls == 0 && executor.executionCalls == 0 &&
           executor.cleanupCalls == 0);

    // New Agent process: use only the protected existing local state file,
    // not a fresh assignment or a second execution.
    ReadbackOnlyExecutor restartedExecutor;
    BackendAgentCommandClientConfig restartedConfig = config;
    restartedConfig.mediaImportExecutor = &restartedExecutor;
    assert(reconcileBackendAgentCommandState(
        restartedConfig, context, transport, reason));
    assert(transport.polls == 1 && transport.receipts == 1);
    assert(transport.results == 2);
    assert(restartedExecutor.authorizationCalls == 0 &&
           restartedExecutor.executionCalls == 0);
    assert(reconcileBackendAgentCommandState(
        restartedConfig, context, transport, reason));
    assert(transport.results == 2);
    std::remove(path.c_str());
}

void testReadbackCleanupResultIsDurable()
{
    using namespace vdrsuite::mediatools;
    const std::string path = "/tmp/vdr-suite-readback-cleanup-state";
    const BackendAgentCommandClientContext context{
        "agt_client", "secret-material-at-least-thirty-two-bytes",
        "default", "agi_current", 8};
    for (const auto& scenario : {
        MediaImportCleanupOutcome::removed,
        MediaImportCleanupOutcome::alreadyAbsent,
        MediaImportCleanupOutcome::notPerformed,
        MediaImportCleanupOutcome::failed})
    {
        std::remove(path.c_str());
        ReadbackOnlyExecutor executor;
        executor.nextCleanup = scenario;
        BackendAgentCommandClientConfig config;
        config.statePath = path;
        config.mediaImportExecutor = &executor;
        config.commandTypes = {kMediaImportCommandType, kMediaImportReadbackCommandType};
        ReadbackNoticeTransport transport;
        transport.notice = assignment();
        transport.notice.agentInstanceId = context.agentInstanceId;
        transport.notice.backendGeneration = context.backendGeneration;
        transport.notice.commandType = kMediaImportReadbackCommandType;
        transport.notice.payloadVersion = 2;
        transport.notice.payload = mediaImportReadbackPayload(
            "source_readback_123456", "cmd_original_readback",
            recordingPathEvidence("/srv/vdr/Imported/2026-10-27.22.00.00-0.rec"),
            mediaImportSourceEvidence(
                "/ci-only/media-in/Film.mp4", 17, 42, 2048, 100, 1234));
        transport.notice.verificationPolicy = "none";
        transport.notice.assignedAt = commandNow() - 1;
        transport.notice.deadline = commandNow() + 240;
        transport.notice.requestFingerprint =
            backendAgentCommandFingerprint(transport.notice);
        assert(backendAgentCommandValidAssignment(transport.notice));
        std::string reason;
        // The first result has reached the control plane, but its ACK is lost.
        assert(!pollBackendAgentCommand(config, context, transport, reason));
        assert(executor.cleanupCalls == 1 && executor.executionCalls == 0);
        assert(transport.results == 1);
        const auto result = transport.lastResult;
        vdrsuite::agent::commandstate::LocalState saved;
        assert(vdrsuite::agent::commandstate::load(path, saved, reason));
        assert(saved.resultPresent && !saved.resultAcknowledged);
        assert(saved.result.resultEvidence == result.resultEvidence);
        const char* suffix = scenario == MediaImportCleanupOutcome::removed
            ? "removed" : scenario == MediaImportCleanupOutcome::alreadyAbsent
                ? "already-absent" : scenario == MediaImportCleanupOutcome::failed
                    ? "failed" : "not-performed";
        assert(result.resultEvidence ==
            std::string("media-tools-cleanup:") + suffix);
        assert(result.resultCategory ==
            (scenario == MediaImportCleanupOutcome::failed
                ? "rejected" : "succeeded"));

        ReadbackOnlyExecutor restarted;
        BackendAgentCommandClientConfig recovered = config;
        recovered.mediaImportExecutor = &restarted;
        assert(reconcileBackendAgentCommandState(
            recovered, context, transport, reason));
        assert(transport.results == 2);
        assert(transport.lastResult.resultEvidence == result.resultEvidence);
        assert(restarted.cleanupCalls == 0 && restarted.executionCalls == 0);
        assert(reconcileBackendAgentCommandState(
            recovered, context, transport, reason));
        assert(transport.results == 2);
        std::remove(path.c_str());
    }

    // Reproduce interruption between durable "starting" and the cleanup
    // result. On restart the Agent must NOT issue a second unlink attempt.
    {
        std::remove(path.c_str());
        ReadbackOnlyExecutor executor;
        BackendAgentCommandClientConfig config;
        config.statePath = path;
        config.mediaImportExecutor = &executor;
        config.commandTypes = {
            kMediaImportCommandType, kMediaImportReadbackCommandType};
        ReadbackNoticeTransport transport;
        transport.notice = assignment();
        transport.notice.agentInstanceId = context.agentInstanceId;
        transport.notice.backendGeneration = context.backendGeneration;
        transport.notice.commandType = kMediaImportReadbackCommandType;
        transport.notice.payloadVersion = 2;
        transport.notice.payload = mediaImportReadbackPayload(
            "source_readback_123456", "cmd_original_readback",
            recordingPathEvidence("/srv/vdr/Imported/2026-10-27.22.00.00-0.rec"),
            mediaImportSourceEvidence(
                "/ci-only/media-in/Film.mp4", 17, 42, 2048, 100, 1234));
        transport.notice.verificationPolicy = "none";
        transport.notice.assignedAt = commandNow() - 1;
        transport.notice.deadline = commandNow() + 240;
        transport.notice.requestFingerprint =
            backendAgentCommandFingerprint(transport.notice);
        assert(backendAgentCommandValidAssignment(transport.notice));

        std::string reason;
        assert(!pollBackendAgentCommand(config, context, transport, reason));
        assert(executor.cleanupCalls == 1);
        vdrsuite::agent::commandstate::LocalState interrupted;
        assert(vdrsuite::agent::commandstate::load(path, interrupted, reason));
        // The isolated fixture is rewound to the persisted crash boundary.
        interrupted.dispatchState = "starting";
        interrupted.resultPresent = false;
        interrupted.resultAcknowledged = false;
        assert(vdrsuite::agent::commandstate::persist(path, interrupted, reason));

        ReadbackOnlyExecutor restarted;
        BackendAgentCommandClientConfig recovered = config;
        recovered.mediaImportExecutor = &restarted;
        assert(reconcileBackendAgentCommandState(
            recovered, context, transport, reason));
        assert(restarted.cleanupCalls == 0 && restarted.executionCalls == 0);
        assert(transport.lastResult.resultCategory == "outcome_unknown");
        assert(transport.lastResult.verificationState == "outcome_unknown");
        assert(transport.lastResult.retryClassification == "reconcile_only");
        assert(transport.lastResult.resultEvidence == "media-tools-cleanup:failed");
        assert(transport.lastResult.boundedDiagnostics.find("interrupted") !=
            std::string::npos);
        assert(reconcileBackendAgentCommandState(
            recovered, context, transport, reason));
        assert(restarted.cleanupCalls == 0);
        std::remove(path.c_str());
    }
}

void testAddonCommandsNeverSelfAdvertise()
{
    const std::string path = "/tmp/vdr-suite-addon-command-advertisement";
    std::remove(path.c_str());
    BackendAgentCommandClientConfig config;
    config.statePath = path;
    config.commandTypes = {
        "addon.media.import", vdrsuite::mediatools::kMediaImportReadbackCommandType,
        "addons.media.import", "probe.noop"
    };
    const BackendAgentCommandClientContext context{
        "agt_client", "secret-material-at-least-thirty-two-bytes",
        "default", "agi_current", 8};
    PollTransport transport;
    std::string reason;
    const auto request = capturePoll(config, context, transport, reason);
    assert(request.supportedCommandTypes ==
           std::vector<std::string>{"probe.noop"});
    assert(request.localProviders.empty());
    std::remove(path.c_str());
}

void testTimerAdvertisementActivation()
{
    const std::string path = "/tmp/vdr-suite-command-activation-state";
    std::remove(path.c_str());

    CreateTransport create;
    DeleteTransport remove;
    ModifyTransport modify;
    BackendAgentCommandClientConfig config;
    config.statePath = path;
    config.commandTypes = {
        "vdr.timer.create", "vdr.timer.update",
        "vdr.timer.toggle", "vdr.timer.delete"};
    config.nativeTimerCreateTransport = &create;
    config.nativeTimerDeleteTransport = &remove;
    config.nativeTimerModifyTransport = &modify;
    const BackendAgentCommandClientContext context{
        "agt_client", "secret-material-at-least-thirty-two-bytes",
        "default", "agi_current", 8};
    std::string reason;

    PollTransport enabledTransport;
    const auto enabled = capturePoll(config, context, enabledTransport, reason);
    assert(enabled.supportedCommandTypes == config.commandTypes);
    assert(enabled.localProviders.size() == 1);
    const auto& provider = enabled.localProviders.front();
    for (const std::string& capability : config.commandTypes)
        assert(std::find(
            provider.capabilities.begin(), provider.capabilities.end(),
            capability) != provider.capabilities.end());

    create.facts.available = false;
    PollTransport partialTransport;
    const auto partial = capturePoll(config, context, partialTransport, reason);
    assert(partial.supportedCommandTypes ==
        std::vector<std::string>({
            "vdr.timer.update", "vdr.timer.toggle", "vdr.timer.delete"}));
    assert(partial.localProviders.size() == 1);
    assert(std::find(
        partial.localProviders.front().capabilities.begin(),
        partial.localProviders.front().capabilities.end(),
        "vdr.timer.create") ==
        partial.localProviders.front().capabilities.end());

    create.facts.available = true;
    modify.facts.providerInstanceEpoch = "pie_timer_activation_replaced";
    PollTransport incoherentTransport;
    const auto incoherent =
        capturePoll(config, context, incoherentTransport, reason);
    assert(incoherent.supportedCommandTypes.empty());
    assert(incoherent.localProviders.empty());


    std::remove(path.c_str());
}

void testOsdInputAdvertisement()
{
    BackendAgentCommandPollRequest legacy;
    std::string legacyReason;
    assert(parseBackendAgentCommandPollRequestJson(
        "{\"protocolVersion\":\"vdr-suite-agent/1\","
        "\"backendId\":\"default\","
        "\"agentInstanceId\":\"agi_legacy\","
        "\"backendGeneration\":1,"
        "\"supportedCommandTypes\":[]}",
        legacy,
        legacyReason));
    assert(legacy.refreshCapabilities);

    const std::string path = "/tmp/vdr-suite-osd-input-advertisement-state";
    std::remove(path.c_str());
    OsdInputTransport input;
    BackendAgentCommandClientConfig config;
    config.statePath = path;
    config.commandTypes = {kLegacyOsdInputCommandType};
    config.legacyOsdInputTransport = &input;
    const BackendAgentCommandClientContext context{
        "agt_client", "secret-material-at-least-thirty-two-bytes",
        "default", "agi_current", 8};
    std::string reason;

    PollTransport enabledTransport;
    const auto enabled =
        capturePoll(config, context, enabledTransport, reason);
    assert(enabled.supportedCommandTypes ==
        std::vector<std::string>{kLegacyOsdInputCommandType});

    input.available = false;
    PollTransport disabledTransport;
    const auto disabled =
        capturePoll(config, context, disabledTransport, reason);
    assert(disabled.supportedCommandTypes.empty());
    std::remove(path.c_str());
}

void testOsdInputDispatchAndNoBlindRetry()
{
    const BackendAgentCommandClientContext context{
        "agt_client", "secret-material-at-least-thirty-two-bytes",
        "default", "agi_current", 8};

    {
        const std::string path =
            "/tmp/vdr-suite-osd-input-dispatch-state";
        std::remove(path.c_str());
        OsdInputTransport input;
        BackendAgentCommandClientConfig config;
        config.statePath = path;
        config.commandTypes = {kLegacyOsdInputCommandType};
        config.legacyOsdInputTransport = &input;

        OsdInputCommandTransport control;
        control.assignment = osdInputAssignment("success");
        std::string reason;
        assert(pollBackendAgentCommand(
            config, context, control, reason));
        assert(input.dispatches == 1);
        assert(input.lastCommand.inputCommandId == "input_success");
        assert(input.lastFingerprint ==
            control.assignment.requestFingerprint);
        assert(control.calls == std::vector<std::string>({
            "/api/agent/v1/commands/poll",
            "/api/agent/v1/commands/receipt",
            "/api/agent/v1/commands/result"}));
        assert(control.result.resultCategory == "succeeded");
        assert(control.result.dispatchState == "effect_reported");
        assert(control.result.verificationState == "not_required");

        assert(reconcileBackendAgentCommandState(
            config, context, control, reason));
        assert(input.dispatches == 1);
        assert(reason == "command_result_reconciled");
        std::remove(path.c_str());
    }

    {
        const std::string path =
            "/tmp/vdr-suite-osd-input-unknown-state";
        std::remove(path.c_str());
        OsdInputTransport input;
        input.reply.transportStatus =
            vdrsuite::agent::SuiteBridgeTransportStatus::Timeout;
        input.reply.replyCode = 0;
        input.reply.payload.clear();
        BackendAgentCommandClientConfig config;
        config.statePath = path;
        config.commandTypes = {kLegacyOsdInputCommandType};
        config.legacyOsdInputTransport = &input;

        OsdInputCommandTransport control;
        control.assignment = osdInputAssignment("unknown");
        std::string reason;
        assert(pollBackendAgentCommand(
            config, context, control, reason));
        assert(input.dispatches == 1);
        assert(control.result.resultCategory == "outcome_unknown");
        assert(control.result.dispatchState == "starting");
        assert(control.result.retryClassification == "reconcile_only");

        assert(reconcileBackendAgentCommandState(
            config, context, control, reason));
        assert(input.dispatches == 1);
        assert(reason == "command_result_reconciled");
        std::remove(path.c_str());
    }

    {
        const std::string path =
            "/tmp/vdr-suite-osd-input-rejected-state";
        std::remove(path.c_str());
        OsdInputTransport input;
        input.reply.replyCode = 451;
        BackendAgentCommandClientConfig config;
        config.statePath = path;
        config.commandTypes = {kLegacyOsdInputCommandType};
        config.legacyOsdInputTransport = &input;

        OsdInputCommandTransport control;
        control.assignment = osdInputAssignment("rejected");
        std::string reason;
        assert(pollBackendAgentCommand(
            config, context, control, reason));
        assert(input.dispatches == 1);
        assert(control.result.resultCategory == "rejected");
        assert(control.result.errorCategory == "executor_unknown");
        assert(control.result.retryClassification == "reconcile_only");
        std::remove(path.c_str());
    }
}
}

int main()
{
    testMediaToolsPollAcceptsReviewedShrinkTypes();
    testReadbackCommandContract();
    testDeleteOutcomeResultMapping();
    testPrePublicationArchiveEvidence();
    testReadbackNoticeAgentRestartDoesNotExecuteImport();
    testReadbackCleanupResultIsDurable();
    testAddonCommandsNeverSelfAdvertise();
    testTimerAdvertisementActivation();
    testOsdInputAdvertisement();
    testOsdInputDispatchAndNoBlindRetry();
    const std::string path="/tmp/vdr-suite-command-restart-state";
    std::remove(path.c_str());
    BackendAgentCommandClientConfig config{path,{"probe.noop"}};
    BackendAgentCommandClientContext current{"agt_client","secret-material-at-least-thirty-two-bytes","default","agi_new",8};
    NoTransport transport;
    std::string reason;

    writeState(path,true);
    assert(reconcileBackendAgentCommandState(config,current,transport,reason));
    assert(reason=="completed_command_state_retired");
    assert(access(path.c_str(),F_OK)!=0);
    assert(transport.calls==0);

    writeState(path,false);
    assert(!reconcileBackendAgentCommandState(config,current,transport,reason));
    assert(reason=="local_command_generation_fenced");
    assert(access(path.c_str(),F_OK)==0);
    assert(transport.calls==0);

    // A stale unacknowledged command blocks only command delivery. It must
    // stay byte-preserved and must never trigger a poll, native replay or
    // a network operation from the old generation.
    std::ifstream pendingBefore(path);
    const std::string oldInbox((std::istreambuf_iterator<char>(pendingBefore)),
                               std::istreambuf_iterator<char>());
    assert(pollBackendAgentCommand(config,current,transport,reason));
    assert(reason=="local_command_generation_quarantined");
    assert(transport.calls==0);
    assert(access(path.c_str(),F_OK)==0);
    std::ifstream pendingAfter(path);
    const std::string newInbox((std::istreambuf_iterator<char>(pendingAfter)),
                               std::istreambuf_iterator<char>());
    assert(newInbox == oldInbox);

    std::remove(path.c_str());

    // A durable Media Import rejection before native execution is the only
    // historical import allowed to send an old-generation result. A negative
    // Core ACK must preserve the exact local inbox for later reconciliation.
    const std::string mediaPath = "/tmp/vdr-suite-historical-media-result-state";
    std::remove(mediaPath.c_str());
    auto oldImport = assignment();
    oldImport.commandType = "addon.media.import";
    oldImport.payload = R"({"sourceId":"source_historical_123456"})";
    oldImport.verificationPolicy = "reconciliation_required";
    oldImport.requestFingerprint = backendAgentCommandFingerprint(oldImport);
    assert(backendAgentCommandValidAssignment(oldImport));
    vdrsuite::agent::commandstate::LocalState savedImport;
    savedImport.assignment = oldImport;
    savedImport.receipt.commandId = oldImport.commandId;
    savedImport.receipt.requestFingerprint = oldImport.requestFingerprint;
    savedImport.receipt.jobId = oldImport.jobId;
    savedImport.receipt.attemptId = oldImport.attemptId;
    savedImport.receipt.claimEpoch = oldImport.claimEpoch;
    savedImport.receipt.backendId = oldImport.backendId;
    savedImport.receipt.agentId = oldImport.agentId;
    savedImport.receipt.agentInstanceId = oldImport.agentInstanceId;
    savedImport.receipt.backendGeneration = oldImport.backendGeneration;
    savedImport.receipt.receiptCategory = "accepted";
    savedImport.receipt.receivedAt = 110;
    savedImport.receipt.reasonCode = "durably_recorded";
    savedImport.receiptAcknowledged = true;
    savedImport.dispatchState = "not_started";
    savedImport.resultPresent = true;
    savedImport.result.commandId = oldImport.commandId;
    savedImport.result.requestFingerprint = oldImport.requestFingerprint;
    savedImport.result.jobId = oldImport.jobId;
    savedImport.result.attemptId = oldImport.attemptId;
    savedImport.result.claimEpoch = oldImport.claimEpoch;
    savedImport.result.backendId = oldImport.backendId;
    savedImport.result.agentId = oldImport.agentId;
    savedImport.result.agentInstanceId = oldImport.agentInstanceId;
    savedImport.result.backendGeneration = oldImport.backendGeneration;
    savedImport.result.dispatchState = "not_started";
    savedImport.result.verificationState = "outcome_unknown";
    savedImport.result.resultCategory = "rejected";
    savedImport.result.errorCategory = "fenced";
    savedImport.result.retryClassification = "none";
    savedImport.result.boundedDiagnostics = "Fenced before native dispatch";
    savedImport.result.completedAt = 120;
    assert(vdrsuite::agent::commandstate::persist(mediaPath, savedImport, reason));
    BackendAgentCommandClientConfig mediaConfig{mediaPath, {"addon.media.import"}};
    HistoricalMediaResultTransport mediaTransport;
    assert(!reconcileBackendAgentCommandState(
        mediaConfig, current, mediaTransport, reason));
    assert(access(mediaPath.c_str(), F_OK) == 0);
    mediaTransport.acceptResult = true;
    assert(reconcileBackendAgentCommandState(
        mediaConfig, current, mediaTransport, reason));
    assert(reason == "historical_media_import_rejection_reconciled");
    vdrsuite::agent::commandstate::LocalState acknowledgedImport;
    assert(vdrsuite::agent::commandstate::load(
        mediaPath, acknowledgedImport, reason));
    assert(acknowledgedImport.resultAcknowledged);
    assert(pollBackendAgentCommand(mediaConfig, current, mediaTransport, reason));
    assert(access(mediaPath.c_str(), F_OK) != 0);
    assert(mediaTransport.calls == std::vector<std::string>({
        "/api/agent/v1/commands/result", "/api/agent/v1/commands/result",
        "/api/agent/v1/commands/poll"}));

    // No stale native-starting state may use that historical recovery path.
    savedImport.dispatchState = "starting";
    savedImport.result.dispatchState = "starting";
    assert(vdrsuite::agent::commandstate::persist(mediaPath, savedImport, reason));
    mediaTransport.calls.clear();
    assert(!reconcileBackendAgentCommandState(
        mediaConfig, current, mediaTransport, reason));
    assert(reason == "local_command_generation_fenced");
    assert(mediaTransport.calls.empty());
    std::remove(mediaPath.c_str());

    // Production incident: the Core received a HEVC Stage receipt, but the
    // Agent's generation changed before its outcome was acknowledged. The
    // saved "starting" journal is never executed again. Only a bounded
    // uncertainty report for the ORIGINAL command crosses generations.
    const std::string shrinkPath = "/tmp/vdr-suite-historical-hevc-result-state";
    std::remove(shrinkPath.c_str());
    auto oldShrink = oldImport;
    oldShrink.commandType =
        vdrsuite::mediatools::kMediaShrinkStageCommandType;
    oldShrink.payload =
        R"({"recordingId":"rec_0123456789abcdef0123456789abcdef","encoder":"software","maxHeight":0,"nightMode":false})";
    oldShrink.verificationPolicy = "readback_required";
    oldShrink.requestFingerprint = backendAgentCommandFingerprint(oldShrink);
    assert(backendAgentCommandValidAssignment(oldShrink));
    auto staleShrink = savedImport;
    staleShrink.assignment = oldShrink;
    staleShrink.receipt.requestFingerprint = oldShrink.requestFingerprint;
    staleShrink.dispatchState = "starting";
    staleShrink.resultPresent = false;
    staleShrink.resultAcknowledged = false;
    staleShrink.result = {};
    assert(vdrsuite::agent::commandstate::persist(
        shrinkPath, staleShrink, reason));
    BackendAgentCommandClientConfig shrinkConfig{
        shrinkPath, {vdrsuite::mediatools::kMediaShrinkStageCommandType}};
    HistoricalMediaResultTransport shrinkTransport;

    // Lost result ACK: preserve the original bound result and never poll.
    assert(!reconcileBackendAgentCommandState(
        shrinkConfig, current, shrinkTransport, reason));
    assert(shrinkTransport.parsedResult);
    assert(shrinkTransport.lastResult.commandId == oldShrink.commandId);
    assert(shrinkTransport.lastResult.backendGeneration == 7);
    assert(shrinkTransport.lastResult.dispatchState == "starting");
    assert(shrinkTransport.lastResult.resultCategory == "outcome_unknown");
    assert(shrinkTransport.lastResult.verificationState == "outcome_unknown");
    assert(shrinkTransport.lastResult.errorCategory == "executor_unknown");
    assert(shrinkTransport.lastResult.retryClassification == "reconcile_only");
    assert(shrinkTransport.lastResult.resultEvidence.empty());
    assert(shrinkTransport.calls ==
           std::vector<std::string>{"/api/agent/v1/commands/result"});
    vdrsuite::agent::commandstate::LocalState durableShrink;
    assert(vdrsuite::agent::commandstate::load(
        shrinkPath, durableShrink, reason));
    assert(durableShrink.resultPresent && !durableShrink.resultAcknowledged);
    assert(durableShrink.result.resultEvidence.empty());

    // Core ACK resumes capability publishing on the next normal poll while
    // the stale command is retired; never dispatch a replacement here.
    shrinkTransport.acceptResult = true;
    assert(reconcileBackendAgentCommandState(
        shrinkConfig, current, shrinkTransport, reason));
    assert(reason == "historical_media_shrink_result_reconciled");
    assert(pollBackendAgentCommand(
        shrinkConfig, current, shrinkTransport, reason));
    assert(access(shrinkPath.c_str(), F_OK) != 0);
    assert(shrinkTransport.calls ==
        std::vector<std::string>({
            "/api/agent/v1/commands/result",
            "/api/agent/v1/commands/result",
            "/api/agent/v1/commands/poll"}));

    // A receipt without a durable start fence is safe to report as
    // rejected/no-effect ONLY after the original deadline has expired.
    staleShrink.dispatchState = "not_started";
    staleShrink.resultPresent = false;
    staleShrink.resultAcknowledged = false;
    assert(vdrsuite::agent::commandstate::persist(
        shrinkPath, staleShrink, reason));
    shrinkTransport.calls.clear();
    assert(reconcileBackendAgentCommandState(
        shrinkConfig, current, shrinkTransport, reason));
    assert(shrinkTransport.lastResult.dispatchState == "not_started");
    assert(shrinkTransport.lastResult.resultCategory == "rejected");
    assert(shrinkTransport.lastResult.errorCategory == "fenced");
    assert(shrinkTransport.lastResult.resultEvidence.empty());
    std::remove(shrinkPath.c_str());

    // Without an acknowledged old receipt, no historical result may cross
    // the generation fence.
    staleShrink.dispatchState = "starting";
    staleShrink.receiptAcknowledged = false;
    assert(vdrsuite::agent::commandstate::persist(
        shrinkPath, staleShrink, reason));
    shrinkTransport.calls.clear();
    assert(!reconcileBackendAgentCommandState(
        shrinkConfig, current, shrinkTransport, reason));
    assert(reason == "local_command_generation_fenced");
    assert(shrinkTransport.calls.empty());
    std::remove(shrinkPath.c_str());

    // Media Import: worker abort / lost feedback, then re-registration. The
    // original command is only reported; no executor is even configured.
    const std::string importPath = "/tmp/vdr-suite-p1-import-restart-state";
    std::remove(importPath.c_str());
    BackendAgentCommandClientConfig importConfig{importPath, {"addon.media.import"}};
    HistoricalMediaResultTransport importTransport;
    auto aborted = staleShrink;
    aborted.assignment = oldImport;
    aborted.receipt.requestFingerprint = oldImport.requestFingerprint;
    aborted.receiptAcknowledged = true;
    aborted.dispatchState = "starting";
    aborted.resultPresent = false;
    aborted.resultAcknowledged = false;
    aborted.result = {};
    assert(vdrsuite::agent::commandstate::persist(importPath, aborted, reason));
    // Core unreachable: durable, delivery paused, heartbeat not suppressed.
    assert(!reconcileBackendAgentCommandState(
        importConfig, current, importTransport, reason));
    assert(reason == "local_command_generation_fenced");
    importTransport.acceptResult = true;
    assert(reconcileBackendAgentCommandState(
        importConfig, current, importTransport, reason));
    assert(reason == "historical_media_import_result_reconciled");
    assert(importTransport.lastResult.backendGeneration == 7);
    assert(importTransport.lastResult.resultCategory == "outcome_unknown");
    assert(importTransport.lastResult.retryClassification == "reconcile_only");
    assert(importTransport.lastResult.resultEvidence.empty());
    assert(pollBackendAgentCommand(importConfig, current, importTransport, reason));
    assert(access(importPath.c_str(), F_OK) != 0);

    // Another backend or another Agent identity never receives it.
    assert(vdrsuite::agent::commandstate::persist(importPath, aborted, reason));
    importTransport.calls.clear();
    for (const bool otherBackend : {true, false}) {
        auto foreign = current;
        (otherBackend ? foreign.backendId : foreign.agentId) = "other_identity";
        assert(!reconcileBackendAgentCommandState(
            importConfig, foreign, importTransport, reason));
    }
    assert(importTransport.calls.empty());
    std::remove(importPath.c_str());

    // Source cleanup notice across a restart: report only, never clean again.
    using vdrsuite::mediatools::kMediaImportReadbackCommandType;
    using vdrsuite::mediatools::mediaImportReadbackPayload;
    using vdrsuite::mediatools::recordingPathEvidence;
    auto notice = oldImport;
    notice.commandType = kMediaImportReadbackCommandType;
    notice.payloadVersion = 1;
    notice.payload = mediaImportReadbackPayload(
        "source_readback_123456", "cmd_original_readback",
        recordingPathEvidence("/srv/vdr/Imported/2026-10-27.22.00.00-0.rec"));
    notice.verificationPolicy = "none";
    notice.requestFingerprint = backendAgentCommandFingerprint(notice);
    assert(backendAgentCommandValidAssignment(notice));
    BackendAgentCommandClientConfig noticeConfig{
        importPath, {kMediaImportReadbackCommandType}};
    for (const char* phase : {"not_started", "starting"}) {
        auto pending = aborted;
        pending.assignment = notice;
        pending.receipt.requestFingerprint = notice.requestFingerprint;
        pending.dispatchState = phase;
        assert(vdrsuite::agent::commandstate::persist(importPath, pending, reason));
        assert(reconcileBackendAgentCommandState(
            noticeConfig, current, importTransport, reason));
        assert(importTransport.lastResult.dispatchState == phase);
        assert(importTransport.lastResult.resultEvidence ==
               (std::string(phase) == "starting" ? "media-tools-cleanup:failed" : ""));
        std::remove(importPath.c_str());
    }
    return 0;
}
