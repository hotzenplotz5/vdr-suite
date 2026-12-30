#include "AccountabilityEventRepository.h"
#include "BackendAgentCommandDelivery.h"
#include "BackendAgentPhaseTiming.h"
#include "BrowserLiveEventSubscription.h"
#include "BackendAgentLifecycle.h"
#include "BackendAgentNativeTimerModifyExecutor.h"
#include "BackendAgentNativeTimerModifyLocalState.h"
#include "BackendAgentNativeTimerModifyPayload.h"
#include "MediaImportOperationFence.h"
#include "MediaImportOperationAdmission.h"
#include "AddonActivationIntentRepository.h"
#include "MediaImportRecordingEvidence.h"
#include "MediaToolsAgentExecutor.h"
#include "BackendAgentMediaImportAssignment.h"
#include "MutationOperationRepository.h"
#include "SecurityIdentityRepository.h"
#include "SecurityPermissionGrantRepository.h"
#include "BackendRegistry.h"
#include "BackendRegistryService.h"
#include "BackendAccessPolicy.h"
#include "Database.h"

#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <sqlite3.h>
#include <thread>

namespace
{
int sqlCount(sqlite3* connection, const char* statement)
{
    sqlite3_stmt* query = nullptr;
    assert(sqlite3_prepare_v2(connection, statement, -1, &query, nullptr)
        == SQLITE_OK);
    assert(sqlite3_step(query) == SQLITE_ROW);
    const int result = sqlite3_column_int(query, 0);
    sqlite3_finalize(query);
    return result;
}

RequestSecurityContext context(ActorType type,const std::string& actor)
{
    RequestSecurityContext c;c.requestId="req_test";c.correlationId="corr_test";c.authenticationState=AuthenticationState::Authenticated;c.actor=ActorIdentity{actor,type,"test",true};c.device=DeviceIdentity{"dev_test",true};c.credential=CredentialIdentity{"cred_test",true,false,false};c.permissionGrantResolution=PermissionGrantResolutionState::Resolved;return c;
}
}
int main()
{
    Database db;assert(db.open(":memory:"));AccountabilityEventRepository accountability(db);BackendAgentRepository agents(db);BackendAgentCommandRepository commands(db);assert(accountability.ensureSchema());assert(agents.ensureSchema());assert(commands.ensureSchema());
    assert(db.execute("INSERT INTO backend_agents(agent_id,backend_id,actor_id,device_id,credential_id,credential_generation,agent_instance_id,backend_generation,protocol_version,software_version,heartbeat_sequence,capability_revision,last_connected_at,last_heartbeat_at,lease_expires_at,created_at,updated_at) VALUES('agt_test','default','actor_agent','dev_agent','cred_agent',1,'inst_test',7,'vdr-suite-agent/1','test',2,1,100,100,1000,1,1);"));
    BackendAgentCommandDeliveryService service(commands,agents,accountability);std::string reason;
    auto unsupported=service.assignProbe(context(ActorType::System,"system_admin"),"default",100,500,reason);assert(!unsupported.has_value()&&reason=="command_capability_required");
    BackendAgentCommandPollRequest poll;poll.backendId="default";poll.agentInstanceId="inst_test";poll.backendGeneration=7;poll.supportedCommandTypes={"probe.noop"};auto capabilityPoll=service.poll(context(ActorType::Agent,"actor_agent"),poll,101);assert(capabilityPoll.accepted&&!capabilityPoll.assignment.present);
    auto stream=service.subscribeCommandHints(context(ActorType::Agent,"actor_agent"),poll,101,reason);
    assert(stream);
    std::string hint;
    const auto noWait=std::chrono::milliseconds(0);
    assert(stream->next(hint,noWait)&&hint=="event: command-ready\ndata: {}\n\n");
    auto wrongScope=poll; wrongScope.backendGeneration=6;
    assert(!service.subscribeCommandHints(context(ActorType::Agent,"actor_agent"),wrongScope,101,reason));
    assert(!service.subscribeCommandHints(context(ActorType::System,"system_admin"),poll,101,reason));
    assert(!service.subscribeCommandHints(context(ActorType::Agent,"actor_agent"),poll,1001,reason));
    // Repository fan-out is isolated even if a previous generation's stream
    // is still draining; only the exact assignment scope receives the hint.
    auto oldStream=commands.subscribeCommandHints(wrongScope,"agt_test");
    assert(oldStream->next(hint,noWait)&&!hint.empty());
    auto assignment=service.assignProbe(context(ActorType::System,"system_admin"),"default",102,500,reason);assert(assignment.has_value());assert(assignment->requestFingerprint==backendAgentCommandFingerprint(*assignment));
    assert(stream->next(hint,noWait)&&hint=="event: command-ready\ndata: {}\n\n");
    assert(commands.findAssignment(assignment->commandId).has_value());
    assert(oldStream->next(hint,noWait)&&hint.empty());
    auto reconnect=service.subscribeCommandHints(context(ActorType::Agent,"actor_agent"),poll,102,reason);
    assert(reconnect&&reconnect->next(hint,noWait)&&!hint.empty());
    auto polled=service.poll(context(ActorType::Agent,"actor_agent"),poll,103);assert(polled.accepted&&polled.assignment.present&&polled.assignment.commandId==assignment->commandId);
    auto duplicatePoll=service.poll(context(ActorType::Agent,"actor_agent"),poll,102);assert(duplicatePoll.assignment.present&&duplicatePoll.assignment.commandId==assignment->commandId);
    BackendAgentCommandReceipt receipt;receipt.commandId=assignment->commandId;receipt.requestFingerprint=assignment->requestFingerprint;receipt.jobId=assignment->jobId;receipt.attemptId=assignment->attemptId;receipt.claimEpoch=1;receipt.backendId="default";receipt.agentId="agt_test";receipt.agentInstanceId="inst_test";receipt.backendGeneration=7;receipt.receiptCategory="accepted";receipt.receivedAt=103;receipt.reasonCode="durably_recorded";auto receiptResult=service.receipt(context(ActorType::Agent,"actor_agent"),receipt,103);assert(receiptResult.accepted&&!receiptResult.replayed);auto receiptReplay=service.receipt(context(ActorType::Agent,"actor_agent"),receipt,104);assert(receiptReplay.accepted&&receiptReplay.replayed);
    BackendAgentCommandResult result;result.commandId=assignment->commandId;result.requestFingerprint=assignment->requestFingerprint;result.jobId=assignment->jobId;result.attemptId=assignment->attemptId;result.claimEpoch=1;result.backendId="default";result.agentId="agt_test";result.agentInstanceId="inst_test";result.backendGeneration=7;result.dispatchState="effect_reported";result.verificationState="not_required";result.resultCategory="succeeded";result.errorCategory="none";result.retryClassification="none";result.boundedDiagnostics="probe.noop completed without native side effect";result.completedAt=105;auto resultAck=service.result(context(ActorType::Agent,"actor_agent"),result,105);assert(resultAck.accepted&&!resultAck.replayed);auto resultReplay=service.result(context(ActorType::Agent,"actor_agent"),result,106);assert(resultReplay.accepted&&resultReplay.replayed);
    auto summary=service.summaryForBackend("default");assert(summary.present&&summary.state=="completed"&&summary.resultCategory=="succeeded"&&summary.deliveryCount==2&&summary.receiptReplayCount==1&&summary.resultReplayCount==1);
    assert(stream->next(hint,noWait)&&hint.empty());
    assert(service.requestReplay(context(ActorType::System,"system_admin"),"default",assignment->commandId,107,reason));
    assert(stream->next(hint,noWait)&&!hint.empty());
    assert(oldStream->next(hint,noWait)&&hint.empty());
    auto replayPoll=service.poll(context(ActorType::Agent,"actor_agent"),poll,108);assert(replayPoll.assignment.present&&replayPoll.assignment.commandId==assignment->commandId);summary=service.summaryForBackend("default");assert(summary.deliveryCount==3);
    // Exact threshold and phase names, without logging request data.
    std::ostringstream phaseLog;
    const auto phaseNow = std::chrono::steady_clock::now();
    reportSlowBackendAgentPhase("authentication",
        phaseNow - std::chrono::milliseconds(100), phaseLog);
    assert(phaseLog.str().empty());
    reportSlowBackendAgentPhase("authentication",
        phaseNow - std::chrono::milliseconds(1500), phaseLog);
    reportSlowBackendAgentPhase("command_poll.sql_transaction",
        phaseNow - std::chrono::milliseconds(1500), phaseLog);
    assert(phaseLog.str().find("phase=authentication duration_ms=") != std::string::npos);
    assert(phaseLog.str().find("phase=command_poll.sql_transaction duration_ms=") != std::string::npos);

    std::atomic<bool> pollStarted{false};
    std::atomic<bool> pollFinished{false};
    BackendAgentCommandPollResult concurrentPoll;
    std::ostringstream slowPollLog;
    auto* previousErrorBuffer = std::cerr.rdbuf(slowPollLog.rdbuf());
    auto transactionLease=db.acquireTransactionLease();
    assert(db.execute("BEGIN IMMEDIATE;"));
    std::thread pollThread([&] {
        pollStarted.store(true);
        concurrentPoll=service.poll(
            context(ActorType::Agent,"actor_agent"),poll,109);
        pollFinished.store(true);
    });
    while(!pollStarted.load())std::this_thread::yield();
    std::this_thread::sleep_for(std::chrono::milliseconds(1250));
    const bool pollBlocked=!pollFinished.load();
    assert(db.execute("COMMIT;"));
    transactionLease.unlock();
    pollThread.join();
    std::cerr.rdbuf(previousErrorBuffer);
    assert(
        pollBlocked&&pollFinished.load()&&
        concurrentPoll.accepted);
    assert(slowPollLog.str().find(
        "BACKEND_AGENT_PHASE_SLOW phase=command_poll.lease_wait duration_ms=")
        != std::string::npos);
    assert(slowPollLog.str().find("phase=command_poll.sql_transaction")
        == std::string::npos);
    // A fast, empty poll is read-only: do not let another writer's lease
    // delay it when the durable command journal has no pending assignments.
    BackendAgentCommandPollRequest idlePoll = poll;
    idlePoll.refreshCapabilities = false;
    idlePoll.supportedCommandTypes.clear();
    auto idleLease = db.acquireTransactionLease();
    std::atomic<bool> idleFinished{false};
    BackendAgentCommandPollResult idleResult;
    std::thread idleThread([&] {
        idleResult = commands.poll(idlePoll, "agt_test", 109);
        idleFinished.store(true);
    });
    const auto idleDeadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(650);
    while (!idleFinished.load() &&
           std::chrono::steady_clock::now() < idleDeadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    const bool idleCompletedWithoutLease = idleFinished.load();
    idleLease.unlock();
    idleThread.join();
    assert(idleCompletedWithoutLease);
    assert(idleResult.accepted && !idleResult.assignment.present);

    // A real replay still takes the transaction lease and is delivered.
    assert(service.requestReplay(
        context(ActorType::System, "system_admin"), "default",
        assignment->commandId, 110, reason));
    auto pendingReplay = commands.poll(idlePoll, "agt_test", 110);
    assert(pendingReplay.accepted &&
           pendingReplay.assignment.present &&
           pendingReplay.assignment.commandId == assignment->commandId);

    BackendAgentCommandPollRequest stale=poll;stale.backendGeneration=6;assert(!service.poll(context(ActorType::Agent,"actor_agent"),stale,109).accepted);
    // A native UPDATE was received under generation 7. The Agent persisted
    // its uncertain result locally; heartbeat advanced the Agent to
    // generation 8 before the result could be delivered. The old command
    // identity/evidence must be accepted once, without opening stale polling,
    // receipts, or success results.
    using namespace vdrsuite::agent;
    BackendAgentNativeTimerModifyPayload modify;
    modify.kind = BackendAgentNativeTimerModifyKind::update;
    modify.operationRevision = "1";
    modify.timerAssignmentId = "assignment_historical_modify";
    modify.expectedAssignmentRevision = "1";
    modify.expectedIntentRevision = "1";
    modify.assignmentEpoch = 1;
    modify.nativeTimerBindingId = "binding_historical_modify";
    modify.expectedBindingRevision = "1";
    modify.backendId = "default";
    modify.backendGeneration = 7;
    modify.backendNativeTimerId = "native_historical_modify";
    modify.expectedCurrentFingerprint = "sha256:" + std::string(64, 'a');
    modify.specification.channelId = "S19.2E-1-1019-10301";
    modify.specification.title = "Test MODIFY";
    modify.specification.day = "2026-11-20";
    modify.specification.startTime = "1200";
    modify.specification.endTime = "1230";
    modify.expectedSpecificationFingerprint =
        backendAgentNativeTimerCreateSpecificationFingerprint(modify.specification);
    modify.controlPlaneClaimedAt = 110;
    auto& provider = modify.localProviderSelection;
    provider.backendId = "default";
    provider.authorityDomain = "vdr.timer";
    provider.providerId = "suitebridge:local";
    provider.providerKind = "suitebridge";
    provider.ownershipGeneration = 1;
    provider.providerInstanceEpoch = "pie_historical";
    provider.providerGeneration = 1;
    provider.capabilityRevision = 1;
    provider.requiredCapability = "vdr.timer.update";

    BackendAgentCommandAssignment historical;
    historical.present = true;
    historical.requestId = "req_historical_modify";
    historical.correlationId = historical.requestId;
    historical.operationId = "op_historical_modify";
    historical.jobId = "job_historical_modify";
    historical.attemptId = "att_historical_modify";
    historical.claimEpoch = 1;
    historical.commandId = "cmd_historical_modify";
    historical.backendId = "default";
    historical.agentId = "agt_test";
    historical.agentInstanceId = "inst_test";
    historical.backendGeneration = 7;
    historical.commandType = kBackendAgentNativeTimerUpdateCommandType;
    historical.payloadVersion = kBackendAgentNativeTimerModifyPayloadVersion;
    historical.payload = backendAgentNativeTimerModifyPayload(modify);
    historical.verificationPolicy = "readback_required";
    historical.assignedAt = 110;
    historical.deadline = 700;
    historical.requestFingerprint = backendAgentCommandFingerprint(historical);
    assert(!historical.payload.empty());
    // Receipt for a native timer command requires live matching ownership
    // and provider facts. The historical-generation scenario below must
    // begin with a valid provider fence before advancing the generation.
    assert(db.execute(
        "INSERT INTO backend_agent_local_provider_ownership "
        "(backend_id,authority_domain,provider_id,provider_kind,"
        "ownership_generation,allowed_capabilities,active,updated_at) "
        "VALUES('default','vdr.timer','suitebridge:local','suitebridge',"
        "1,'vdr.timer.update',1,109);"));
    assert(db.execute(
        "INSERT INTO backend_agent_local_provider_facts "
        "(backend_id,agent_id,agent_instance_id,backend_generation,"
        "provider_id,provider_kind,provider_instance_epoch,"
        "provider_generation,capability_revision,available,"
        "capabilities,observed_at) VALUES "
        "('default','agt_test','inst_test',7,'suitebridge:local',"
        "'suitebridge','pie_historical',1,1,1,'vdr.timer.update',109);"));
    assert(commands.insertAssignment(historical, &provider));

    BackendAgentCommandReceipt received;
    received.commandId = historical.commandId;
    received.requestFingerprint = historical.requestFingerprint;
    received.jobId = historical.jobId;
    received.attemptId = historical.attemptId;
    received.claimEpoch = historical.claimEpoch;
    received.backendId = historical.backendId;
    received.agentId = historical.agentId;
    received.agentInstanceId = historical.agentInstanceId;
    received.backendGeneration = historical.backendGeneration;
    received.receiptCategory = "accepted";
    received.receivedAt = 111;
    received.reasonCode = "durably_recorded";
    assert(service.receipt(context(ActorType::Agent,"actor_agent"), received,111).accepted);

    BackendAgentNativeTimerModifyLocalState starting;
    assert(backendAgentNativeTimerModifyPrepareLocalStarting(
        historical, 112, starting, reason));
    const auto recovery = backendAgentNativeTimerModifyRecoverLocalState(
        starting, "default", "agt_test", "inst_test", 7, 113);
    assert(recovery.decision ==
        BackendAgentNativeTimerModifyRecoveryDecision::reconcileOnly);
    BackendAgentCommandResult uncertain;
    uncertain.commandId = historical.commandId;
    uncertain.requestFingerprint = historical.requestFingerprint;
    uncertain.jobId = historical.jobId;
    uncertain.attemptId = historical.attemptId;
    uncertain.claimEpoch = historical.claimEpoch;
    uncertain.backendId = historical.backendId;
    uncertain.agentId = historical.agentId;
    uncertain.agentInstanceId = historical.agentInstanceId;
    uncertain.backendGeneration = historical.backendGeneration;
    uncertain.dispatchState = "starting";
    uncertain.verificationState = "outcome_unknown";
    uncertain.resultCategory = "outcome_unknown";
    uncertain.errorCategory = "executor_unknown";
    uncertain.retryClassification = "reconcile_only";
    uncertain.boundedDiagnostics = "native Timer modify outcome unknown";
    uncertain.resultEvidence = backendAgentNativeTimerModifyResultEvidence(
        recovery.evidence, historical, reason);
    uncertain.completedAt = recovery.evidence.completedAt;
    assert(!uncertain.resultEvidence.empty());

    assert(db.execute("UPDATE backend_agents SET agent_instance_id='inst_new',"
        "backend_generation=8 WHERE agent_id='agt_test';"));
    assert(!service.poll(context(ActorType::Agent,"actor_agent"),poll,115).accepted);
    assert(!service.receipt(
        context(ActorType::Agent,"actor_agent"),received,115).accepted);
    assert(!service.result(context(ActorType::Agent,"actor_agent"),result,115).accepted);
    assert(!service.result(
        context(ActorType::Agent,"different_actor"),uncertain,115).accepted);
    const auto staleAccepted =
        service.result(context(ActorType::Agent,"actor_agent"),uncertain,115);
    assert(staleAccepted.accepted && !staleAccepted.replayed);
    const auto staleReplayed =
        service.result(context(ActorType::Agent,"actor_agent"),uncertain,116);
    assert(staleReplayed.accepted && staleReplayed.replayed);
    const auto staleSummary = service.summaryForBackend("default");
    assert(staleSummary.present &&
        staleSummary.commandId == historical.commandId &&
        staleSummary.state == "waiting_reconciliation" &&
        staleSummary.resultCategory == "outcome_unknown");
    assert(sqlCount(db.handle(),
        "SELECT count(*) FROM backend_agent_command_results "
        "WHERE command_id='cmd_historical_modify'") == 1);
    std::cout << "HISTORICAL_MODIFY_RESULT_GENERATION_RECOVERY=PASS\\n";

    // Media Import: generation 7 has a durable receipt and an explicit
    // pre-dispatch fenced rejection. Generation 8 may ACK that exact old
    // failure, never an old success, a started import, or a foreign actor.
    auto rejectedImport = historical;
    rejectedImport.commandId = "cmd_historical_import_rejected";
    rejectedImport.requestId = "req_historical_import_rejected";
    rejectedImport.correlationId = rejectedImport.requestId;
    rejectedImport.operationId = "op_historical_import_rejected";
    rejectedImport.jobId = "job_historical_import_rejected";
    rejectedImport.attemptId = "att_historical_import_rejected";
    rejectedImport.commandType = "addon.media.import";
    rejectedImport.payloadVersion = 1;
    rejectedImport.payload = "{\"sourceId\":\"source_historical_123456\"}";
    rejectedImport.verificationPolicy = "reconciliation_required";
    rejectedImport.requestFingerprint =
        backendAgentCommandFingerprint(rejectedImport);
    assert(backendAgentCommandValidAssignment(rejectedImport));
    assert(commands.insertAssignment(rejectedImport));
    assert(db.execute(
        "INSERT INTO backend_agent_command_receipts "
        "(command_id,receipt_identity,receipt_category,reason_code,received_at) "
        "VALUES('cmd_historical_import_rejected','fixture_old_receipt',"
        "'accepted','durably_recorded',111);"));
    BackendAgentCommandResult noDispatch;
    noDispatch.commandId = rejectedImport.commandId;
    noDispatch.requestFingerprint = rejectedImport.requestFingerprint;
    noDispatch.jobId = rejectedImport.jobId;
    noDispatch.attemptId = rejectedImport.attemptId;
    noDispatch.claimEpoch = rejectedImport.claimEpoch;
    noDispatch.backendId = rejectedImport.backendId;
    noDispatch.agentId = rejectedImport.agentId;
    noDispatch.agentInstanceId = rejectedImport.agentInstanceId;
    noDispatch.backendGeneration = rejectedImport.backendGeneration;
    noDispatch.dispatchState = "not_started";
    noDispatch.verificationState = "outcome_unknown";
    noDispatch.resultCategory = "rejected";
    noDispatch.errorCategory = "fenced";
    noDispatch.retryClassification = "none";
    noDispatch.boundedDiagnostics = "Fenced before native dispatch";
    noDispatch.completedAt = 120;
    assert(backendAgentCommandValidResult(noDispatch));
    bool appliedOldImport = false;
    service.setMediaImportResultApply(
        [&](const BackendAgentCommandAssignment& original,
            const BackendAgentCommandResult& oldResult, std::string& applyReason) {
            assert(original.commandId == rejectedImport.commandId);
            assert(oldResult.commandId == original.commandId);
            appliedOldImport = true;
            applyReason = "historical_failed_before_dispatch";
            return true;
        });
    auto unsafeStarted = noDispatch;
    unsafeStarted.dispatchState = "starting";
    assert(!service.result(
        context(ActorType::Agent, "actor_agent"), unsafeStarted, 900).accepted);
    auto unsafeSuccess = noDispatch;
    unsafeSuccess.resultCategory = "succeeded";
    assert(!service.result(
        context(ActorType::Agent, "actor_agent"), unsafeSuccess, 900).accepted);
    assert(!service.result(
        context(ActorType::Agent, "foreign_actor"), noDispatch, 900).accepted);
    assert(!appliedOldImport);
    const auto acceptedOldImport =
        service.result(context(ActorType::Agent, "actor_agent"), noDispatch, 900);
    assert(acceptedOldImport.accepted && !acceptedOldImport.replayed);
    assert(appliedOldImport);
    assert(service.result(context(ActorType::Agent, "actor_agent"),
        noDispatch, 901).accepted);
    assert(sqlCount(db.handle(),
        "SELECT count(*) FROM backend_agent_command_results "
        "WHERE command_id='cmd_historical_import_rejected'") == 1);
    std::cout << "HISTORICAL_MEDIA_IMPORT_NOT_STARTED_RECOVERY=PASS\\n";

    // HEVC Stage: generation 7 completed the durable receipt but restarted
    // before publishing its result. Generation 8 may submit only a result
    // for that exact original command. No old poll, receipt or execution is
    // allowed, and a "starting" result MUST remain outcome_unknown.
    auto oldShrink = rejectedImport;
    oldShrink.commandId = "cmd_historical_hevc_stage";
    oldShrink.requestId = "req_historical_hevc_stage";
    oldShrink.correlationId = oldShrink.requestId;
    oldShrink.operationId = "op_historical_hevc_stage";
    oldShrink.jobId = "job_historical_hevc_stage";
    oldShrink.attemptId = "att_historical_hevc_stage";
    oldShrink.commandType = "addon.media.shrink.stage";
    oldShrink.payload =
        R"({"recordingId":"rec_0123456789abcdef0123456789abcdef","encoder":"software","maxHeight":0,"nightMode":false})";
    oldShrink.verificationPolicy = "readback_required";
    oldShrink.requestFingerprint = backendAgentCommandFingerprint(oldShrink);
    assert(backendAgentCommandValidAssignment(oldShrink));
    assert(commands.insertAssignment(oldShrink));
    assert(db.execute(
        "INSERT INTO backend_agent_command_receipts "
        "(command_id,receipt_identity,receipt_category,reason_code,received_at) "
        "VALUES('cmd_historical_hevc_stage','fixture_hevc_receipt',"
        "'accepted','durably_recorded',111);"));
    auto oldShrinkResult = noDispatch;
    oldShrinkResult.commandId = oldShrink.commandId;
    oldShrinkResult.requestFingerprint = oldShrink.requestFingerprint;
    oldShrinkResult.jobId = oldShrink.jobId;
    oldShrinkResult.attemptId = oldShrink.attemptId;
    oldShrinkResult.dispatchState = "starting";
    oldShrinkResult.resultCategory = "outcome_unknown";
    oldShrinkResult.errorCategory = "executor_unknown";
    oldShrinkResult.retryClassification = "reconcile_only";
    oldShrinkResult.resultEvidence.clear();
    oldShrinkResult.boundedDiagnostics = "HEVC historical execution uncertain";
    assert(backendAgentCommandValidResult(oldShrinkResult));
    bool appliedOldShrink = false;
    service.setMediaShrinkResultApply(
        [&](const BackendAgentCommandAssignment& original,
            const BackendAgentCommandResult& candidate, std::string& applyReason) {
            assert(original.commandId == oldShrink.commandId);
            assert(candidate.commandId == original.commandId);
            assert(candidate.dispatchState == "starting");
            appliedOldShrink = true;
            applyReason = "historical_hevc_uncertain";
            return true;
        });
    assert(!service.result(
        context(ActorType::Agent, "foreign_actor"), oldShrinkResult, 900).accepted);
    auto invalidHevcSuccess = oldShrinkResult;
    invalidHevcSuccess.resultCategory = "succeeded";
    assert(!service.result(
        context(ActorType::Agent, "actor_agent"), invalidHevcSuccess, 900).accepted);
    auto invalidHevcEvidence = oldShrinkResult;
    invalidHevcEvidence.resultEvidence = "shk_0123456789abcdef0123456789abcdef";
    assert(!service.result(
        context(ActorType::Agent, "actor_agent"), invalidHevcEvidence, 900).accepted);
    assert(!appliedOldShrink);
    const auto oldShrinkAck = service.result(
        context(ActorType::Agent, "actor_agent"), oldShrinkResult, 900);
    assert(oldShrinkAck.accepted && !oldShrinkAck.replayed && appliedOldShrink);
    const auto oldShrinkReplay = service.result(
        context(ActorType::Agent, "actor_agent"), oldShrinkResult, 901);
    assert(oldShrinkReplay.accepted && oldShrinkReplay.replayed);
    assert(sqlCount(db.handle(),
        "SELECT COUNT(*) FROM backend_agent_command_results "
        "WHERE command_id='cmd_historical_hevc_stage' AND "
        "result_category='outcome_unknown' AND "
        "dispatch_state='starting' AND result_evidence='';") == 1);
    std::cout << "HISTORICAL_HEVC_RESULT_NO_REEXECUTION=PASS\\n";

    assert(service.armFault(context(ActorType::System,"system_admin"),"default","receipt",110,reason));
    // P7 reconstructed pre-result-evidence schema (private in-memory DB).
    // The real command/result roundtrip above persisted this older-style row.
    assert(sqlCount(db.handle(),
        "SELECT count(*) FROM backend_agent_command_results "
        "WHERE dispatch_state='effect_reported' "
        "AND result_category='succeeded' "
        "AND bounded_diagnostics='probe.noop completed without native side effect';") == 1);
    assert(db.execute(
        "ALTER TABLE backend_agent_command_results "
        "DROP COLUMN result_evidence;"
        // Historical dormant-capability trigger name: initializer must clear it.
        "CREATE TRIGGER trg_backend_agent_timer_delete_dormant_capability "
        "AFTER INSERT ON backend_agent_command_results "
        "BEGIN SELECT 1; END;"));
    assert(sqlCount(db.handle(),
        "SELECT count(*) FROM pragma_table_info("
        "'backend_agent_command_results') WHERE name='result_evidence';") == 0);
    assert(sqlCount(db.handle(),
        "SELECT count(*) FROM sqlite_master WHERE name="
        "'trg_backend_agent_timer_delete_dormant_capability';") == 1);
    assert(commands.ensureSchema());  // actual C++ ALTER + retired trigger cleanup
    assert(commands.ensureSchema());  // idempotence
    assert(sqlCount(db.handle(),
        "SELECT count(*) FROM pragma_table_info("
        "'backend_agent_command_results') WHERE name='result_evidence';") == 1);
    assert(sqlCount(db.handle(),
        "SELECT count(*) FROM backend_agent_command_results "
        "WHERE dispatch_state='effect_reported' "
        "AND result_category='succeeded' "
        "AND bounded_diagnostics='probe.noop completed without native side effect' "
        "AND result_evidence='';") == 1);
    assert(sqlCount(db.handle(),
        "SELECT count(*) FROM sqlite_master WHERE name IN ("
        "'trg_backend_agent_timer_delete_dormant_capability',"
        "'trg_backend_agent_recording_marks_modify_dormant_capability',"
        "'trg_backend_agent_recording_cut_dormant_capability');") == 0);
    assert(sqlCount(db.handle(),
        "SELECT count(*) FROM pragma_foreign_key_check;") == 0);

    // Exercise SQLite online backup API only between isolated memory databases.
    Database snapshot;
    assert(snapshot.open(":memory:"));
    sqlite3_backup* backup =
        sqlite3_backup_init(snapshot.handle(), "main", db.handle(), "main");
    assert(backup != nullptr);
    assert(sqlite3_backup_step(backup, -1) == SQLITE_DONE);
    assert(sqlite3_backup_finish(backup) == SQLITE_OK);
    BackendAgentCommandRepository restored(snapshot);
    assert(restored.ensureSchema());
    assert(sqlCount(snapshot.handle(),
        "SELECT count(*) FROM backend_agent_command_results "
        "WHERE result_category='succeeded' AND result_evidence='';") == 1);
    assert(sqlCount(snapshot.handle(),
        "SELECT count(*) FROM pragma_foreign_key_check;") == 0);

    // The historical Timer MODIFY scenario above deliberately advanced the
    // live Agent to instance inst_new / generation 8. Start a fresh, valid
    // instance-7 fixture before exercising the independent Media Tools gates;
    // otherwise the generic Agent identity check denies the receipt first.
    assert(db.execute(
        "UPDATE backend_agents SET agent_instance_id='inst_test',"
        "backend_generation=7 WHERE agent_id='agt_test';"));

    // A6: even a valid reserved add-on command and Agent receipt cannot
    // bypass the server-side operation/grant authority. In this fixture the
    // sole positive authorization is explicitly injected by trusted code.
    auto media = *assignment;
    media.requestId = "req_media";
    media.correlationId = "corr_media";
    media.operationId = "op_media";
    media.jobId = "job_media";
    media.attemptId = "att_media";
    media.claimEpoch = 3;
    media.commandId = "cmd_media";
    media.commandType = "addon.media.import";
    media.payloadVersion = 1;
    media.payload = "{\"sourceId\":\"local_media_source_123456\"}";
    media.verificationPolicy = "reconciliation_required";
    media.assignedAt = 111;
    media.deadline = 500;
    media.requestFingerprint = backendAgentCommandFingerprint(media);
    assert(backendAgentCommandValidAssignment(media));
    // The shared Agent wire format knows stage/publish without granting any
    // execution authority. Only canonical path-free payloads are valid.
    auto shrink = media;
    shrink.commandId = "cmd_shrink_shape";
    shrink.commandType = "addon.media.shrink.stage";
    shrink.payload =
        "{\"recordingId\":\"rec_0123456789abcdef0123456789abcdef\","
        "\"encoder\":\"software\",\"maxHeight\":720,\"nightMode\":false}";
    shrink.verificationPolicy = "readback_required";
    shrink.requestFingerprint = backendAgentCommandFingerprint(shrink);
    assert(backendAgentCommandValidAssignment(shrink));
    shrink.payload += "/tmp/evil";
    shrink.requestFingerprint = backendAgentCommandFingerprint(shrink);
    assert(!backendAgentCommandValidAssignment(shrink));
    shrink = media;
    shrink.commandId = "cmd_shrink_publish_shape";
    // Do not reserve the Media Import fixture's unique job/attempt/epoch.
    shrink.jobId = "job_shrink_publish_shape";
    shrink.attemptId = "att_shrink_publish_shape";
    shrink.commandType = "addon.media.shrink.publish";
    shrink.payload =
        "{\"reviewId\":\"shk_0123456789abcdef0123456789abcdef\","
        "\"revision\":1}";
    shrink.verificationPolicy = "reconciliation_required";
    shrink.requestFingerprint = backendAgentCommandFingerprint(shrink);
    assert(backendAgentCommandValidAssignment(shrink));
    shrink.verificationPolicy = "readback_required";
    shrink.requestFingerprint = backendAgentCommandFingerprint(shrink);
    assert(!backendAgentCommandValidAssignment(shrink));
    // Wire validity must not turn into permission. The server denies both
    // HEVC operations until the canonical Core fence is explicitly installed.
    shrink.verificationPolicy = "reconciliation_required";
    shrink.requestFingerprint = backendAgentCommandFingerprint(shrink);
    assert(backendAgentCommandValidAssignment(shrink));
    assert(commands.insertAssignment(shrink));
    auto shrinkReceipt = receipt;
    shrinkReceipt.commandId = shrink.commandId;
    shrinkReceipt.requestFingerprint = shrink.requestFingerprint;
    shrinkReceipt.jobId = shrink.jobId;
    shrinkReceipt.attemptId = shrink.attemptId;
    shrinkReceipt.claimEpoch = shrink.claimEpoch;
    shrinkReceipt.receivedAt = 112;
    const auto shrinkDenied = service.receipt(
        context(ActorType::Agent, "actor_agent"), shrinkReceipt, 112);
    assert(!shrinkDenied.accepted &&
        shrinkDenied.reasonCode == "media_shrink_server_fence_unavailable");
    assert(sqlCount(db.handle(),
        "SELECT COUNT(*) FROM backend_agent_command_receipts "
        "WHERE command_id='cmd_shrink_publish_shape';") == 0);
    bool allowShrink = false;
    service.setMediaShrinkReceiptFenceCheck(
        [&](const BackendAgentCommandAssignment& reserved,
            const BackendAgentCommandReceipt& actual,
            std::string& gateReason) {
            assert(reserved.commandId == shrink.commandId);
            assert(actual.requestFingerprint == reserved.requestFingerprint);
            gateReason = allowShrink ? "canonical_core_checked" :
                "shrink_separate_grant_missing";
            return allowShrink;
        });
    const auto deniedGrant = service.receipt(
        context(ActorType::Agent, "actor_agent"), shrinkReceipt, 113);
    assert(!deniedGrant.accepted &&
        deniedGrant.reasonCode == "shrink_separate_grant_missing");
    allowShrink = true;
    const auto shrinkAccepted = service.receipt(
        context(ActorType::Agent, "actor_agent"), shrinkReceipt, 114);
    assert(shrinkAccepted.accepted);
    allowShrink = false;
    assert(!service.receipt(context(ActorType::Agent, "actor_agent"),
                            shrinkReceipt, 115).accepted);
    assert(sqlCount(db.handle(),
        "SELECT COUNT(*) FROM backend_agent_command_receipts "
        "WHERE command_id='cmd_shrink_publish_shape';") == 1);

    assert(commands.insertAssignment(media));
    auto mediaReceipt = receipt;
    mediaReceipt.commandId = media.commandId;
    mediaReceipt.requestFingerprint = media.requestFingerprint;
    mediaReceipt.jobId = media.jobId;
    mediaReceipt.attemptId = media.attemptId;
    mediaReceipt.claimEpoch = media.claimEpoch;
    mediaReceipt.receivedAt = 112;

    const auto defaultDeny = service.receipt(
        context(ActorType::Agent, "actor_agent"), mediaReceipt, 112);
    assert(!defaultDeny.accepted &&
           defaultDeny.reasonCode == "media_import_server_fence_unavailable");
    assert(sqlCount(db.handle(),
        "SELECT COUNT(*) FROM backend_agent_command_receipts "
        "WHERE command_id='cmd_media';") == 0);

    int grantChecks = 0;
    bool grantAvailable = false;
    service.setMediaImportReceiptFenceCheck(
        [&](const BackendAgentCommandAssignment& reserved,
            const BackendAgentCommandReceipt& actual, std::string& gateReason) {
            ++grantChecks;
            assert(reserved.commandId == media.commandId);
            assert(reserved.operationId == media.operationId);
            assert(reserved.backendGeneration == media.backendGeneration);
            assert(reserved.claimEpoch == actual.claimEpoch);
            assert(reserved.requestFingerprint == actual.requestFingerprint);
            gateReason = grantAvailable ? "media_import_operation_validated" :
                "media_import_effective_grant_denied";
            return grantAvailable;
        });
    const auto denied = service.receipt(
        context(ActorType::Agent, "actor_agent"), mediaReceipt, 113);
    assert(!denied.accepted &&
           denied.reasonCode == "media_import_effective_grant_denied");
    assert(sqlCount(db.handle(),
        "SELECT COUNT(*) FROM backend_agent_command_receipts "
        "WHERE command_id='cmd_media';") == 0);
    grantAvailable = true;
    const auto acceptedMedia = service.receipt(
        context(ActorType::Agent, "actor_agent"), mediaReceipt, 114);
    assert(acceptedMedia.accepted && !acceptedMedia.replayed);
    const auto replayedMedia = service.receipt(
        context(ActorType::Agent, "actor_agent"), mediaReceipt, 115);
    assert(replayedMedia.accepted && replayedMedia.replayed);
    grantAvailable = false;
    const auto revokedMedia = service.receipt(
        context(ActorType::Agent, "actor_agent"), mediaReceipt, 116);
    assert(!revokedMedia.accepted);
    assert(grantChecks == 4);
    assert(sqlCount(db.handle(),
        "SELECT COUNT(*) FROM backend_agent_command_receipts "
        "WHERE command_id='cmd_media';") == 1);

    // A6: use the REAL persisted operation, immutable payload and effective
    // human-grant authorities behind the existing Agent receipt callback.
    vdrsuite::operations::MutationOperationRepository operations(db);
    SecurityIdentityRepository identities(db);
    SecurityPermissionGrantRepository mediaGrants(db);
    assert(operations.ensureSchema() && identities.ensureSchema() &&
           mediaGrants.ensureSchema());
    assert(db.execute(
        "INSERT INTO security_actors(actor_id,actor_type,display_name) "
        "VALUES('human_media','user','Media tester');"));

    vdrsuite::operations::MutationOperation op;
    op.operationId = media.operationId;
    op.idempotencyKey = "idem_media";
    op.actorId = "human_media";
    op.backendId = "default";
    op.backendGeneration = 7;
    op.resourceType = "MediaImportSource";
    op.resourceId = "local_media_source_123456";
    op.expectedRevision = "1";
    op.actionFamily = "media.import";
    op.requestFingerprint = "logical_api_request_fingerprint";
    op.requestedAt = 100;
    op.deadline = 500;
    op.verificationPolicy =
        vdrsuite::operations::MutationOperationVerificationPolicy::
            reconciliationRequired;
    op.updatedAt = op.requestedAt;
    vdrsuite::operations::MutationOperationPayload payload;
    payload.operationId = op.operationId;
    payload.payloadType = "addon.media.import";
    payload.payloadVersion = 1;
    payload.payload = media.payload;
    payload.payloadFingerprint = "logical_payload_fingerprint";
    const auto reserved = operations.reserveWithPayload(op, payload);
    assert(reserved.ok());
    const auto dispatching = operations.transition(
        op.operationId, reserved.operation.operationRevision,
        vdrsuite::operations::MutationOperationState::accepted,
        vdrsuite::operations::MutationOperationState::dispatching,
        "", 110);
    assert(dispatching.ok());

    BackendRegistry registry;
    BackendNode writable;
    writable.backendId = "default";
    writable.accessMode = "read-write";
    registry.addBackend(writable);
    BackendRegistryService backendRegistry(registry);
    BackendAccessPolicy backendAccess;
    vdrsuite::addons::AddonActivationIntentRepository activation(db);
    assert(activation.ensureSchema());
    // The independent Core-approved handler digest is mandatory at every
    // reservation/receipt. This fixture starts with an exact approved pin.
    std::string approvedDigest(64, 'a');
    vdrsuite::addons::MediaImportOperationFence coreFence(
        operations, identities, mediaGrants, agents, commands,
        backendRegistry, backendAccess, activation,
        [&approvedDigest](const std::string& backendId, std::int64_t) {
            return backendId == "default" ? approvedDigest : std::string{};
        });
    BackendAgentCommandPollRequest importPoll = poll;
    importPoll.supportedCommandTypes = {"probe.noop", "addon.media.import"};
    assert(service.poll(
        context(ActorType::Agent, "actor_agent"), importPoll, 117).accepted);

    std::string fenceReason;
    assert(!coreFence.check(media, mediaReceipt, 118, fenceReason) &&
           fenceReason == "media_import_permission_denied");
    assert(!coreFence.effectiveMediaImportCapability(
        "human_media", "default", 118, fenceReason) &&
        fenceReason == "media_import_permission_denied");
    // The verified administrator-installed provider is enabled by default
    // at revision zero. The independently approved handler digest and
    // authenticated Agent are supplied by the Core fixture, not inferred
    // from an arbitrary file or a role.admin grant.
    assert(mediaGrants.ensureGrant("human_media", "role.admin", "*"));
    assert(coreFence.check(media, mediaReceipt, 118, fenceReason) &&
           fenceReason == "media_import_operation_and_grant_verified");
    // Explicit later administrator overrides remain audited and lease-bound.
    RequestSecurityContext admin = context(ActorType::User, "admin_media");
    admin.grants.push_back({"role.admin", "*"});
    vdrsuite::addons::RuntimeEvidence trusted;
    trusted.moduleId = "rectools";
    trusted.packageName = "vdr-suite-addon-media-tools";
    trusted.backendId = "default";
    // Must match the enrolled Agent used by this real command-delivery fixture.
    trusted.agentId = "agt_test";
    trusted.agentInstanceId = "inst_test";
    trusted.backendGeneration = 7;
    trusted.installed = true;
    trusted.manifestValid = true;
    trusted.packageTrusted = true;
    trusted.versionCompatible = true;
    trusted.handlerRegistered = true;
    trusted.handlerHealthy = true;
    trusted.approvedHandlerSha256 = approvedDigest;
    auto access = backendAccess.canWriteToBackend(backendRegistry, "default");
    const auto activated = activation.update(
        admin, {"rectools", "default", true, 0}, access, trusted);
    assert(activated.status == vdrsuite::addons::IntentStatus::ok);
    assert(coreFence.check(media, mediaReceipt, 118, fenceReason));
    // A previous Agent binding is not a second permission decision when
    // the current Agent, command capability and approved native handler
    // have already been verified independently.
    assert(db.execute(
        "UPDATE addon_activation_agent_bindings "
        "SET agent_id='agt_previous' "
        "WHERE module_id='rectools' AND backend_id='default';"));
    assert(coreFence.effectiveMediaImportCapability(
        "human_media", "default", 118, fenceReason));
    assert(coreFence.check(media, mediaReceipt, 118, fenceReason));
    assert(mediaGrants.revokeGrant("human_media", "role.admin", "*"));
    assert(!coreFence.check(media, mediaReceipt, 118, fenceReason) &&
           fenceReason == "media_import_permission_denied");
    assert(mediaGrants.ensureGrant(
        "human_media", "addons.media.import", "other-backend"));
    assert(!coreFence.check(media, mediaReceipt, 118, fenceReason));
    assert(mediaGrants.ensureGrant(
        "human_media", "addons.media.import", "default"));
    // The explicit, revision-bound approval above is still required.
    assert(coreFence.check(media, mediaReceipt, 118, fenceReason) &&
           fenceReason == "media_import_operation_and_grant_verified");

    // An independently verified new handler must not be blocked by an
    // obsolete activation pin. Core still rejects absent provider proof.
    approvedDigest = std::string(64, 'b');
    assert(coreFence.check(media, mediaReceipt, 118, fenceReason));
    approvedDigest.clear();
    assert(!coreFence.check(media, mediaReceipt, 118, fenceReason) &&
           fenceReason == "media_import_provider_untrusted");
    approvedDigest = std::string(64, 'a');
    assert(coreFence.check(media, mediaReceipt, 118, fenceReason));
    assert(fenceReason == "media_import_operation_and_grant_verified");
    assert(coreFence.effectiveMediaImportCapability(
        "human_media", "default", 118, fenceReason));
    assert(fenceReason == "media_import_effective_capability_available");
    assert(!coreFence.effectiveMediaImportCapability(
        "human_media", "wrong-backend", 118, fenceReason));
    assert(!coreFence.effectiveMediaImportCapability(
        "human_media", "default", 1001, fenceReason));
    // A dead Agent lease must not remove an authenticated source browser.
    assert(coreFence.mayBrowseSources("human_media", "default", fenceReason));
    assert(!coreFence.explicitlyDisabledForBrowse("human_media", "default"));
    assert(fenceReason == "media_import_browse_authorized");
    assert(!coreFence.mayBrowseSources("missing_media_actor", "default", fenceReason) &&
           fenceReason == "media_import_actor_revoked");
    assert(!coreFence.effectiveMediaImportCapability(
        "admin_media", "default", 118, fenceReason));

    // Real persisted marker decisions use the SAME Core Operation + Agent
    // receipt/result journal as native imports, with no VDR recording claim.
    service.setMediaImportReceiptFenceCheck(
        [&](const BackendAgentCommandAssignment& candidate,
            const BackendAgentCommandReceipt& receipt,
            std::string& checked) {
            return coreFence.check(candidate, receipt, 119, checked);
        });
    service.setMediaImportResultApply(
        [&](const BackendAgentCommandAssignment& candidate,
            const BackendAgentCommandResult& result,
            std::string& checked) {
            return coreFence.applyResult(candidate, result, 120, checked);
        });
    for (const std::string decision : {"desktop", "skip"})
    {
        const std::string token = "local_marker_" + decision + "_123456";
        const std::string json = "{\"sourceId\":\"" + token +
            "\",\"videoDecision\":\"" + decision + "\"}";
        const unsigned version = decision == "desktop" ? 3U : 4U;
        auto markerOp = op;
        markerOp.operationId = "op_marker_" + decision;
        markerOp.idempotencyKey = "idem_marker_" + decision;
        markerOp.resourceId = token;
        markerOp.requestFingerprint = "logical_marker_" + decision;
        markerOp.expectedRevision = "selection-v" + std::to_string(version);
        auto markerPayload = payload;
        markerPayload.operationId = markerOp.operationId;
        markerPayload.payloadVersion = version;
        markerPayload.payload = json;
        markerPayload.payloadFingerprint = markerOp.requestFingerprint;
        const auto planned = operations.reserveWithPayload(
            markerOp, markerPayload);
        assert(planned.ok());
        const auto running = operations.transition(
            markerOp.operationId, planned.operation.operationRevision,
            vdrsuite::operations::MutationOperationState::accepted,
            vdrsuite::operations::MutationOperationState::dispatching, "", 110);
        assert(running.ok());

        auto command = media;
        command.operationId = markerOp.operationId;
        command.commandId = "cmd_marker_" + decision;
        command.requestId = "req_marker_" + decision;
        command.correlationId = command.requestId;
        command.jobId = "job_marker_" + decision;
        command.attemptId = "attempt_marker_" + decision;
        command.payload = json;
        command.payloadVersion = version;
        command.requestFingerprint = backendAgentCommandFingerprint(command);
        assert(backendAgentCommandValidAssignment(command));
        assert(commands.insertAssignment(command));

        auto acceptedReceipt = mediaReceipt;
        acceptedReceipt.commandId = command.commandId;
        acceptedReceipt.requestFingerprint = command.requestFingerprint;
        acceptedReceipt.jobId = command.jobId;
        acceptedReceipt.attemptId = command.attemptId;
        acceptedReceipt.receivedAt = 119;
        assert(service.receipt(
            context(ActorType::Agent, "actor_agent"),
            acceptedReceipt, 119).accepted);

        BackendAgentCommandResult result;
        result.commandId = command.commandId;
        result.requestFingerprint = command.requestFingerprint;
        result.jobId = command.jobId;
        result.attemptId = command.attemptId;
        result.claimEpoch = command.claimEpoch;
        result.backendId = command.backendId;
        result.agentId = command.agentId;
        result.agentInstanceId = command.agentInstanceId;
        result.backendGeneration = command.backendGeneration;
        result.dispatchState = "accepted_by_executor";
        result.verificationState = "verified";
        result.resultCategory = "succeeded";
        result.errorCategory = "none";
        result.retryClassification = "none";
        result.boundedDiagnostics = "marker fsynced and identity rechecked";
        result.resultEvidence = "media-tools-mark:" + decision + ":" + token;
        result.completedAt = 120;
        assert(backendAgentCommandValidResult(result));
        const auto completion = service.result(
            context(ActorType::Agent, "actor_agent"), result, 120);
        assert(completion.accepted);
        const auto stored = operations.findById(markerOp.operationId);
        assert(stored.ok());
        assert(stored.operation.state ==
            vdrsuite::operations::MutationOperationState::succeeded);
        assert(service.result(context(ActorType::Agent, "actor_agent"),
                              result, 120).accepted);
        assert(operations.findById(markerOp.operationId)
                   .operation.operationRevision ==
               stored.operation.operationRevision);
    }

    const auto disabled = activation.update(
        admin, {"rectools", "default", false, 1}, access, {});
    assert(disabled.status == vdrsuite::addons::IntentStatus::ok);
    assert(!coreFence.check(media, mediaReceipt, 118, fenceReason) &&
           fenceReason == "media_import_activation_disabled");
    assert(!coreFence.effectiveMediaImportCapability(
        "human_media", "default", 118, fenceReason) &&
           fenceReason == "media_import_activation_disabled");
    assert(coreFence.mayBrowseSources("human_media", "default", fenceReason) &&
           fenceReason == "media_import_browse_authorized");
    assert(coreFence.explicitlyDisabledForBrowse("human_media", "default"));
    assert(!coreFence.explicitlyDisabledForBrowse("missing_media_actor", "default"));
    assert(!coreFence.explicitlyDisabledForBrowse("human_media", "other-backend"));
    assert(activation.update(
        admin, {"rectools", "default", true, 2}, access, trusted).status ==
        vdrsuite::addons::IntentStatus::ok);
    assert(coreFence.check(media, mediaReceipt, 118, fenceReason));

    service.setMediaImportReceiptFenceCheck(
        [&](const BackendAgentCommandAssignment& original,
            const BackendAgentCommandReceipt& incoming,
            std::string& checkedReason) {
            return coreFence.check(original, incoming, 119, checkedReason);
        });
    const auto verifiedReplay = service.receipt(
        context(ActorType::Agent, "actor_agent"), mediaReceipt, 119);
    assert(verifiedReplay.accepted && verifiedReplay.replayed);
    assert(mediaGrants.revokeGrant(
        "human_media", "addons.media.import", "default"));
    assert(!coreFence.check(media, mediaReceipt, 120, fenceReason));
    assert(!coreFence.effectiveMediaImportCapability(
        "human_media", "default", 120, fenceReason));
    assert(!coreFence.mayBrowseSources("human_media", "default", fenceReason) &&
           fenceReason == "media_import_permission_denied");
    const auto revokedRealGrant = service.receipt(
        context(ActorType::Agent, "actor_agent"), mediaReceipt, 120);
    assert(!revokedRealGrant.accepted);

    assert(mediaGrants.ensureGrant(
        "human_media", "addons.media.import", "default"));
    auto tampered = media;
    tampered.payload = "{\"sourceId\":\"different_token\"}";
    tampered.requestFingerprint = backendAgentCommandFingerprint(tampered);
    assert(!coreFence.check(tampered, mediaReceipt, 120, fenceReason));
    assert(!coreFence.check(media, mediaReceipt, 501, fenceReason));
    assert(identities.revokeActor("human_media"));
    assert(!coreFence.check(media, mediaReceipt, 120, fenceReason));

    // Applying the durable Agent result uses ADR-0042's CAS transition.
    // A remux process exit never implies successful recording reconciliation.
    service.setMediaImportResultApply(
        [&](const BackendAgentCommandAssignment& original,
            const BackendAgentCommandResult& outcome,
            std::string& appliedReason) {
            return coreFence.applyResult(original, outcome, 121, appliedReason);
        });
    BackendAgentCommandResult mediaOutcome;
    mediaOutcome.commandId = media.commandId;
    mediaOutcome.requestFingerprint = media.requestFingerprint;
    mediaOutcome.jobId = media.jobId;
    mediaOutcome.attemptId = media.attemptId;
    mediaOutcome.claimEpoch = media.claimEpoch;
    mediaOutcome.backendId = media.backendId;
    mediaOutcome.agentId = media.agentId;
    mediaOutcome.agentInstanceId = media.agentInstanceId;
    mediaOutcome.backendGeneration = media.backendGeneration;
    mediaOutcome.dispatchState = "accepted_by_executor";
    mediaOutcome.verificationState = "outcome_unknown";
    mediaOutcome.resultCategory = "outcome_unknown";
    mediaOutcome.errorCategory = "none";
    mediaOutcome.retryClassification = "reconcile_only";
    mediaOutcome.boundedDiagnostics = "recording reconciliation pending";
    // Simulate the real yaVDR provider: the VDR cache reports a relative
    // display path and an absolute backend-native path via a video-root
    // symlink; the importer hashes the resolved video.00 destination.
    char recordRootTemplate[] = "/tmp/vdr-suite-import-identity-XXXXXX";
    assert(::mkdtemp(recordRootTemplate) != nullptr);
    const std::filesystem::path recordRoot(recordRootTemplate);
    const auto importedDirectory =
        recordRoot / "video.00/Imported/2026-10-21.18.00.00-0.rec";
    assert(std::filesystem::create_directories(importedDirectory));
    std::filesystem::create_directory_symlink(
        "video.00", recordRoot / "video");
    const std::string nativeImportedPath =
        (recordRoot / "video/Imported/2026-10-21.18.00.00-0.rec").string();
    assert(std::filesystem::canonical(nativeImportedPath) == importedDirectory);
    const auto sourceProof = vdrsuite::mediatools::mediaImportSourceEvidence(
        "/srv/import/Film.mp4", 17, 42, 2048, 100, 1234);
    mediaOutcome.resultEvidence =
        vdrsuite::mediatools::mediaImportResultEvidence(
            vdrsuite::mediatools::recordingPathEvidence(
                importedDirectory.string()),
            sourceProof);
    std::string recordingPart, sourcePart;
    assert(vdrsuite::mediatools::parseMediaImportResultEvidence(
        mediaOutcome.resultEvidence, recordingPart, sourcePart));
    assert(sourcePart == sourceProof);
    mediaOutcome.completedAt = 121;
    assert(backendAgentCommandValidResult(mediaOutcome));
    auto mediaApplied = service.result(
        context(ActorType::Agent, "actor_agent"), mediaOutcome, 121);
    assert(mediaApplied.accepted);
    const auto resultOperation = operations.findById(media.operationId);
    assert(resultOperation.ok());
    assert(resultOperation.operation.state ==
        vdrsuite::operations::MutationOperationState::outcomeUnknown);
    assert(resultOperation.operation.resultReference ==
        "agent.media.import:" + media.commandId);
    auto duplicateMediaOutcome = service.result(
        context(ActorType::Agent, "actor_agent"), mediaOutcome, 122);
    assert(duplicateMediaOutcome.accepted && duplicateMediaOutcome.replayed);
    assert(operations.findById(media.operationId).operation.operationRevision ==
           resultOperation.operation.operationRevision);
    auto fakeSuccess = mediaOutcome;
    fakeSuccess.dispatchState = "effect_reported";
    fakeSuccess.resultCategory = "succeeded";
    fakeSuccess.verificationState = "verified";
    fakeSuccess.retryClassification = "none";
    assert(!coreFence.applyResult(media, fakeSuccess, 123, fenceReason));

    // Provider-readback, NOT Agent exit, is the only path to succeeded.
    VdrRecordingCacheStatus readback;
    readback.backendId = "default";
    readback.state = "ready";
    readback.startedAt = "1970-01-01 00:02:04"; // after Agent result at 121
    readback.finishedAt = "1970-01-01 00:02:06";
    readback.totalCount = 1;
    VdrRecording imported;
    imported.id = "rec-imported";
    imported.backendId = "default";
    imported.backendNativeId = nativeImportedPath;
    imported.path = "/Imported/2026-10-21.18.00.00-0.rec";
    imported.title = "Imported";
    // Neither uncanonicalized field matches the Agent proof; only the
    // existing native path's filesystem-resolved identity does.
    assert(vdrsuite::mediatools::recordingPathEvidence(imported.path) !=
           recordingPart);
    assert(vdrsuite::mediatools::recordingPathEvidence(imported.backendNativeId) !=
           recordingPart);
    assert(vdrsuite::mediatools::recordingPathEvidence(
               std::filesystem::canonical(imported.backendNativeId).string()) ==
           recordingPart);
    std::vector<VdrRecording> actualRecordings{imported};
    auto readbackStatus = readback;
    // A published but unconfirmed import asks for a VDR re-read, throttled.
    assert(!coreFence.recordingReadbackDue("other-backend", 1000));
    assert(coreFence.recordingReadbackDue("default", 1000));
    assert(!coreFence.recordingReadbackDue("default", 1030));
    assert(coreFence.recordingReadbackDue("default", 1061));
    readbackStatus.state = "stale";
    assert(coreFence.reconcileRecordingCache(
        "default", readbackStatus, actualRecordings, 128) == 0);
    readbackStatus = readback;
    readbackStatus.startedAt = "1970-01-01 00:02:01"; // not newer
    assert(coreFence.reconcileRecordingCache(
        "default", readbackStatus, actualRecordings, 128) == 0);
    auto wrongRecording = imported;
    wrongRecording.path = "/Other/2026-10-21.18.00.00-0.rec";
    wrongRecording.backendNativeId =
        (recordRoot / "video/Other/2026-10-21.18.00.00-0.rec").string();
    assert(coreFence.reconcileRecordingCache(
        "default", readback, {wrongRecording}, 128) == 0);
    assert(coreFence.reconcileRecordingCache(
        "wrong-backend", readback, actualRecordings, 128) == 0);
    assert(coreFence.reconcileRecordingCache(
        "default", readback, {imported, imported}, 128) == 0);
    assert(operations.findById(media.operationId).operation.state ==
        vdrsuite::operations::MutationOperationState::outcomeUnknown);
    assert(!commands.findAssignmentForOperation(
        "default", media.operationId,
        vdrsuite::mediatools::kMediaImportReadbackCommandType));
    assert(coreFence.reconcileRecordingCache(
        "default", readback, actualRecordings, 128) == 1);
    const auto reconciledOp = operations.findById(media.operationId);
    assert(reconciledOp.ok() && reconciledOp.operation.state ==
        vdrsuite::operations::MutationOperationState::succeeded);
    const auto notice = commands.findAssignmentForOperation(
        "default", media.operationId,
        vdrsuite::mediatools::kMediaImportReadbackCommandType);
    assert(notice.has_value());
    assert(notice->operationId == media.operationId);
    assert(notice->backendGeneration == media.backendGeneration);
    assert(notice->verificationPolicy == "none");
    assert(notice->deadline == 128 + 24 * 3600 &&
           "cleanup notice must survive Agent reconnect beyond ten minutes");
    std::string noticeSource, originalCommand, noticeEvidence, noticeSourceProof;
    assert(vdrsuite::mediatools::parseMediaImportReadbackPayload(
        notice->payload, noticeSource, originalCommand,
        noticeEvidence, noticeSourceProof));
    assert(notice->payloadVersion == 2);
    assert(noticeSource == op.resourceId &&
           originalCommand == media.commandId &&
           noticeEvidence == recordingPart && noticeSourceProof == sourceProof);
    auto readbackPoll = importPoll;
    // The installed Agent advertises both operations from the same reviewed
    // import executor. Publishing readback must not erase the ordinary import
    // capability needed by the following independent reservation test.
    readbackPoll.supportedCommandTypes = {
        "probe.noop", vdrsuite::mediatools::kMediaImportCommandType,
        vdrsuite::mediatools::kMediaImportReadbackCommandType};
    const auto delivered = service.poll(
        context(ActorType::Agent, "actor_agent"), readbackPoll, 129);
    assert(delivered.accepted && delivered.assignment.present);
    assert(delivered.assignment.commandId == notice->commandId);
    auto noticeReceipt = mediaReceipt;
    noticeReceipt.commandId = notice->commandId;
    noticeReceipt.requestFingerprint = notice->requestFingerprint;
    noticeReceipt.jobId = notice->jobId;
    noticeReceipt.attemptId = notice->attemptId;
    noticeReceipt.claimEpoch = notice->claimEpoch;
    noticeReceipt.receivedAt = 130;
    assert(service.receipt(
        context(ActorType::Agent, "actor_agent"), noticeReceipt, 130).accepted);
    BackendAgentCommandResult noticeResult;
    noticeResult.commandId = notice->commandId;
    noticeResult.requestFingerprint = notice->requestFingerprint;
    noticeResult.jobId = notice->jobId;
    noticeResult.attemptId = notice->attemptId;
    noticeResult.claimEpoch = notice->claimEpoch;
    noticeResult.backendId = notice->backendId;
    noticeResult.agentId = notice->agentId;
    noticeResult.agentInstanceId = notice->agentInstanceId;
    noticeResult.backendGeneration = notice->backendGeneration;
    noticeResult.dispatchState = "effect_reported";
    noticeResult.verificationState = "verified";
    noticeResult.resultCategory = "succeeded";
    noticeResult.errorCategory = "none";
    noticeResult.retryClassification = "none";
    noticeResult.boundedDiagnostics =
        "VDR readback notice durably received; no source cleanup";
    noticeResult.completedAt = 131;
    int cleanupNotifications = 0;
    service.setMediaImportCleanupPublished(
        [&](const std::string& operationId) {
            assert(operationId == media.operationId);
            ++cleanupNotifications;
        });
    assert(service.result(
        context(ActorType::Agent, "actor_agent"), noticeResult, 131).accepted);
    assert(cleanupNotifications == 1 &&
           "durable cleanup result publishes exactly one Operation hint");
    const auto readbackReplay = service.result(
        context(ActorType::Agent, "actor_agent"), noticeResult, 132);
    assert(readbackReplay.accepted && readbackReplay.replayed);
    assert(cleanupNotifications == 1 &&
           "idempotent result replay must not emit a second hint");
    assert(sqlCount(db.handle(),
        "SELECT COUNT(*) FROM backend_agent_commands "
        "WHERE command_type='addon.media.import.readback';") == 1);
    assert(coreFence.reconcileRecordingCache(
        "default", readback, actualRecordings, 129) == 0);
    assert(operations.findById(media.operationId).operation.operationRevision ==
           reconciledOp.operation.operationRevision);
    const auto completedReplay = service.result(
        context(ActorType::Agent, "actor_agent"), mediaOutcome, 130);
    assert(completedReplay.accepted && completedReplay.replayed);
    assert(operations.findById(media.operationId).operation.operationRevision ==
           reconciledOp.operation.operationRevision);
    // The synthetic root was only used for path-identity reconciliation;
    // the journal/operation state and the readback notice remain durable.
    assert(std::filesystem::remove_all(recordRoot) > 0);


    // A6: the actual Agent command reservation uses only the existing
    // persistent ADR-0042 operation + Agent command table, including replay.
    assert(db.execute(
        "INSERT INTO security_actors(actor_id,actor_type,display_name) "
        "VALUES('human_assign','user','Assignment tester');"));
    assert(mediaGrants.ensureGrant(
        "human_assign", "addons.media.import", "default"));
    auto queued = op;
    queued.operationId = "op_media_assign";
    queued.idempotencyKey = "idem_media_assign";
    queued.actorId = "human_assign";
    queued.resourceId = "queued_token";
    queued.requestFingerprint = "logical_queued_request";
    queued.requestedAt = 125;
    queued.updatedAt = queued.requestedAt;
    auto queuedPayload = payload;
    queuedPayload.operationId = queued.operationId;
    queuedPayload.payload = "{\"sourceId\":\"queued_token\"}";
    queuedPayload.payloadFingerprint = "logical_queued_payload";
    assert(operations.reserveWithPayload(queued, queuedPayload).ok());

    vdrsuite::agent::BackendAgentMediaImportAssignmentService assigner(
        operations, commands, agents, coreFence);
    const auto authorized = assigner.assign(
        context(ActorType::System, "system_admin"), queued.operationId, 130);
    assert(authorized.accepted && !authorized.replayed);
    assert(backendAgentCommandValidAssignment(authorized.assignment));
    assert(authorized.assignment.payload == queuedPayload.payload);
    assert(authorized.assignment.claimEpoch == 1);
    assert(operations.findById(queued.operationId).operation.state ==
        vdrsuite::operations::MutationOperationState::dispatching);
    const auto replayed = assigner.assign(
        context(ActorType::System, "system_admin"), queued.operationId, 131);
    assert(replayed.accepted && replayed.replayed &&
           replayed.assignment.commandId == authorized.assignment.commandId);
    assert(!assigner.assign(
        context(ActorType::User, "human_assign"), queued.operationId, 132
        ).accepted);


    // A7.3: the public admission Core only reserves an immutable opaque
    // selection and correctly handles identical requests and revocations.
    vdrsuite::addons::MediaImportOperationAdmissionService admission(
        operations, agents, coreFence);
    vdrsuite::addons::MediaImportOperationAdmissionRequest apiInput;
    apiInput.actorId = "human_assign";
    apiInput.backendId = "default";
    apiInput.sourceId = "opaque_source_123456";
    apiInput.idempotencyKey = "media_import_key_1";
    apiInput.now = 140;
    const auto apiCreated = admission.admit(apiInput);
    assert(apiCreated.status ==
        vdrsuite::addons::MediaImportOperationAdmissionStatus::accepted);
    assert(apiCreated.operation.state ==
        vdrsuite::operations::MutationOperationState::accepted);
    assert(apiCreated.operation.resourceId == apiInput.sourceId);
    assert(apiCreated.operation.deadline == apiInput.now + 24 * 3600);
    const auto directAssigned = assigner.assign(
        context(ActorType::System, "system_admin"),
        apiCreated.operation.operationId, apiInput.now + 1);
    assert(directAssigned.accepted && !directAssigned.replayed);
    assert(directAssigned.assignment.deadline == apiCreated.operation.deadline);
    const auto apiPayload = operations.findPayloadByOperationId(
        apiCreated.operation.operationId);
    assert(apiPayload.ok());
    assert(apiPayload.payload.payload ==
        "{\"sourceId\":\"opaque_source_123456\"}");
    const auto apiReplay = admission.admit(apiInput);
    assert(apiReplay.status ==
        vdrsuite::addons::MediaImportOperationAdmissionStatus::replayed);
    assert(apiReplay.operation.operationId ==
        apiCreated.operation.operationId);
    // MT.EVENT1: direct import and explicitly approved local encoding share
    // the authoritative Core deadline, without an Agent-specific 600s cap.
    apiInput.idempotencyKey = "media_import_local_encode_1";
    apiInput.approveVideoReencode = true;
    const auto encodeCreated = admission.admit(apiInput);
    assert(encodeCreated.status ==
        vdrsuite::addons::MediaImportOperationAdmissionStatus::accepted);
    assert(encodeCreated.operation.deadline == apiInput.now + 24 * 3600);
    const auto encodeAssigned = assigner.assign(
        context(ActorType::System, "system_admin"),
        encodeCreated.operation.operationId, apiInput.now + 1);
    assert(encodeAssigned.accepted && !encodeAssigned.replayed);
    assert(encodeAssigned.assignment.deadline == encodeCreated.operation.deadline);
    const auto encodeReplay = admission.admit(apiInput);
    assert(encodeReplay.status ==
        vdrsuite::addons::MediaImportOperationAdmissionStatus::replayed);
    assert(encodeReplay.operation.operationId ==
        encodeCreated.operation.operationId);
    apiInput.approveVideoReencode = false;
    apiInput.idempotencyKey = "media_import_key_2";
    apiInput.sourceId = "../traversal";
    assert(admission.admit(apiInput).status ==
        vdrsuite::addons::MediaImportOperationAdmissionStatus::invalid);
    apiInput.sourceId = "opaque_source_123456";
    apiInput.actorId = "unprivileged_actor";
    assert(admission.admit(apiInput).status ==
        vdrsuite::addons::MediaImportOperationAdmissionStatus::forbidden);
    apiInput.actorId = "human_assign";

    // Crash after the Core operation CAS but before command persistence:
    // the same operation can complete its reservation with no new DB/queue.
    queued.operationId = "op_media_crash";
    queued.idempotencyKey = "idem_media_crash";
    queued.requestFingerprint = "logical_crash_request";
    queuedPayload.operationId = queued.operationId;
    queuedPayload.payloadFingerprint = "logical_crash_payload";
    const auto crashReserved = operations.reserveWithPayload(
        queued, queuedPayload);
    assert(crashReserved.ok());
    assert(operations.transition(
        queued.operationId, crashReserved.operation.operationRevision,
        vdrsuite::operations::MutationOperationState::accepted,
        vdrsuite::operations::MutationOperationState::dispatching,
        "", 129).ok());
    const auto recovered = assigner.assign(
        context(ActorType::System, "system_admin"), queued.operationId, 133);
    assert(recovered.accepted && !recovered.replayed);
    assert(assigner.assign(
        context(ActorType::System, "system_admin"), queued.operationId, 134
        ).replayed);



    // Uncertain source deletion: only a newer live observation containing the
    // exact content-identity ID closes it. Nothing is replayed.
    {
        using State = vdrsuite::operations::MutationOperationState;
        const std::string sourceId = "scan_0123456789abcdef0123456789abcdef";
        const auto stuck = [&](const std::string& key,
                               const std::string& id,
                               const std::string& decision,
                               const std::string& diagnostics = "interrupted",
                               bool rejected = false) {
            apiInput.idempotencyKey = key;
            apiInput.sourceId = id;
            apiInput.videoDecision = decision;
            const auto created = admission.admit(apiInput);
            assert(created.status ==
                vdrsuite::addons::MediaImportOperationAdmissionStatus::accepted);
            const auto assigned = assigner.assign(
                context(ActorType::System, "system_admin"),
                created.operation.operationId, 141);
            assert(assigned.accepted);
            const auto& a = assigned.assignment;
            service.setMediaImportReceiptFenceCheck(
                [](const BackendAgentCommandAssignment&,
                   const BackendAgentCommandReceipt&, std::string&) {
                    return true;
                });
            auto ack = mediaReceipt;
            ack.commandId = a.commandId;
            ack.requestFingerprint = a.requestFingerprint;
            ack.jobId = a.jobId;
            ack.attemptId = a.attemptId;
            ack.claimEpoch = a.claimEpoch;
            ack.receivedAt = 142;
            assert(service.receipt(
                context(ActorType::Agent, "actor_agent"), ack, 142).accepted);
            auto unknown = mediaOutcome;
            unknown.commandId = a.commandId;
            unknown.requestFingerprint = a.requestFingerprint;
            unknown.jobId = a.jobId;
            unknown.attemptId = a.attemptId;
            unknown.claimEpoch = a.claimEpoch;
            unknown.dispatchState = "starting";
            unknown.errorCategory = "executor_unknown";
            unknown.resultEvidence.clear();
            unknown.completedAt = 150;
            unknown.boundedDiagnostics = diagnostics;
            if (rejected) {
                unknown.resultCategory = "rejected";
                unknown.errorCategory = "fenced";
                unknown.retryClassification = "none";
            }
            service.setMediaImportResultApply(
                [&](const BackendAgentCommandAssignment& original,
                    const BackendAgentCommandResult& outcome,
                    std::string& applied) {
                    return coreFence.applyResult(original, outcome, 150, applied);
                });
            assert(service.result(
                context(ActorType::Agent, "actor_agent"), unknown, 150).accepted);
            assert(operations.findById(a.operationId).operation.state ==
                (rejected ? State::failedVerified : State::outcomeUnknown));
            return std::make_pair(a.operationId, unknown);
        };
        const auto deletion = stuck("stuck_delete_1", sourceId, "delete_duplicate");
        // A marker rename is not a deletion; a fixed ID is not content bound.
        const std::string otherId = "scan_fedcba9876543210fedcba9876543210";
        const auto marker = stuck("stuck_marker_1", otherId, "skip");
        const std::string fixedId = "local-media-import";
        const auto fixed = stuck("stuck_fixed_01", fixedId, "delete_duplicate");
        const auto state = [&](const std::string& id) {
            return operations.findById(id).operation.state;
        };
        // EIO/fsync uncertainty is never closed, even with the file visible.
        const std::string ioId = "scan_11111111111111111111111111111111";
        const auto io = stuck("stuck_io_00001", ioId, "delete_duplicate",
            "media_import_failure:source_removal_uncertain");
        assert(coreFence.reconcileUnremovedSources("default", {ioId}, 160) == 0);
        assert(state(io.first) == State::outcomeUnknown);
        // The Agent's "rejected" shape becomes failed_verified.
        const auto refused = stuck("refused_delete1",
            "scan_22222222222222222222222222222222", "delete_duplicate",
            "Media import rejected without effect", true);
        assert(state(refused.first) == State::failedVerified);
        assert(std::string(vdrsuite::operations::mutationOperationStateName(
            state(refused.first))) == "failed_verified");
        // Absent, not newer, or another backend: stays uncertain.
        assert(coreFence.reconcileUnremovedSources(
            "default", {"scan_ffffffffffffffffffffffffffffffff"}, 160) == 0);
        assert(coreFence.reconcileUnremovedSources(
            "default", {sourceId}, 150) == 0);
        assert(coreFence.reconcileUnremovedSources(
            "other-backend", {sourceId}, 160) == 0);
        assert(state(deletion.first) == State::outcomeUnknown);
        assert(coreFence.reconcileUnremovedSources(
            "default", {sourceId, otherId, fixedId}, 160) == 1);
        assert(state(deletion.first) == State::failedVerified);
        assert(state(marker.first) == State::outcomeUnknown);
        assert(state(fixed.first) == State::outcomeUnknown);
        assert(coreFence.reconcileUnremovedSources(
            "default", {sourceId}, 161) == 0);
        // A re-sent Agent result after a lost ACK must not loop or reopen.
        const auto assignment = commands.findAssignment(deletion.second.commandId);
        std::string replayReason;
        assert(assignment && coreFence.applyResult(
            *assignment, deletion.second, 170, replayReason));
        assert(state(deletion.first) == State::failedVerified);
    }

    // Failed direct import: closed only by the Agent's newer "unpublished"
    // proof; an unproven or published source stays locked. No replay.
    {
        using State = vdrsuite::operations::MutationOperationState;
        const std::string id = "scan_33333333333333333333333333333333";
        apiInput.idempotencyKey = "stuck_import_01";
        apiInput.sourceId = id;
        apiInput.videoDecision.clear();
        apiInput.approveVideoReencode = false;
        const auto created = admission.admit(apiInput);
        assert(created.status ==
            vdrsuite::addons::MediaImportOperationAdmissionStatus::accepted);
        const auto assigned = assigner.assign(
            context(ActorType::System, "system_admin"),
            created.operation.operationId, 171);
        assert(assigned.accepted);
        const auto& a = assigned.assignment;
        auto ack = mediaReceipt;
        ack.commandId = a.commandId;
        ack.requestFingerprint = a.requestFingerprint;
        ack.jobId = a.jobId;
        ack.attemptId = a.attemptId;
        ack.claimEpoch = a.claimEpoch;
        ack.receivedAt = 172;
        assert(service.receipt(
            context(ActorType::Agent, "actor_agent"), ack, 172).accepted);
        auto unknown = mediaOutcome;
        unknown.commandId = a.commandId;
        unknown.requestFingerprint = a.requestFingerprint;
        unknown.jobId = a.jobId;
        unknown.attemptId = a.attemptId;
        unknown.claimEpoch = a.claimEpoch;
        unknown.dispatchState = "starting";
        unknown.errorCategory = "executor_unknown";
        unknown.resultEvidence = vdrsuite::mediatools::mediaImportFailureEvidence(
            vdrsuite::mediatools::mediaImportArchiveProof("original archive"),
            vdrsuite::mediatools::mediaImportSourceEvidence(
                "/source/movie.mkv", 1, 2, 3, 4, 5));
        unknown.boundedDiagnostics = "media_import_failure:index_missing_or_empty";
        unknown.completedAt = 180;
        service.setMediaImportResultApply(
            [&](const BackendAgentCommandAssignment& original,
                const BackendAgentCommandResult& outcome, std::string& applied) {
                return coreFence.applyResult(original, outcome, 180, applied);
            });
        assert(service.result(
            context(ActorType::Agent, "actor_agent"), unknown, 180).accepted);
        const auto state = [&] {
            return operations.findById(a.operationId).operation.state;
        };
        assert(state() == State::outcomeUnknown);
        const auto generation = a.backendGeneration;
        const auto candidates =
            coreFence.unpublishedImportCandidates("default", generation);
        assert(candidates.size() == 1);
        const auto token = candidates.front();
        std::string proofSource, archive;
        assert(vdrsuite::mediatools::parseMediaImportArchiveProbe(
            token, proofSource, archive));
        assert(proofSource == id && archive == unknown.resultEvidence);
        assert(coreFence.unpublishedImportCandidates(
            "default", generation + 1).empty());
        const auto close = [&](const std::string& proof, std::uint64_t gen,
                               std::int64_t at) {
            return coreFence.reconcileUnpublishedImports(
                "default", gen, {proof}, at);
        };
        // Bare source, other revision/command, old clock or other generation.
        std::string stale = token;
        stale.insert(stale.find('|') + 1, "9");
        std::string otherCommand = token;
        otherCommand.insert(otherCommand.rfind('|'), "x");
        assert(close(id, generation, 190) == 0);
        assert(close(stale, generation, 190) == 0);
        assert(close(otherCommand, generation, 190) == 0);
        assert(close(token, generation + 1, 190) == 0);
        assert(close(token, generation, 180) == 0);
        assert(coreFence.reconcileUnpublishedImports(
            "other", generation, {token}, 190) == 0);
        assert(coreFence.reconcileUnremovedSources("default", {id}, 190) == 0);
        assert(state() == State::outcomeUnknown);
        // The original identity and revision remain in the token after a
        // Generation switch; a different Agent cannot issue the proof.
        assert(db.execute("UPDATE backend_agents SET agent_instance_id='inst_after_restart',"
                          "backend_generation=8 WHERE agent_id='agt_test';"));
        assert(close(token, generation, 190) == 0);
        // Lost ACK: old exact result is delivered, not executed again.
        assert(service.result(context(ActorType::Agent, "actor_agent"), unknown, 190).accepted);
        const auto nextGeneration =
            coreFence.unpublishedImportCandidates("default", generation + 1);
        assert(nextGeneration.size() == 1 && nextGeneration.front() != token);
        const auto freshToken = nextGeneration.front();
        assert(close(token, generation + 1, 190) == 0);
        assert(db.execute("UPDATE backend_agents SET agent_id='agt_other' "
                          "WHERE agent_id='agt_test';"));
        assert(coreFence.unpublishedImportCandidates("default", generation + 1).empty());
        assert(close(freshToken, generation + 1, 190) == 0);
        assert(db.execute("UPDATE backend_agents SET agent_id='agt_test',"
                          "agent_instance_id='inst_changed' WHERE agent_id='agt_other';"));
        assert(close(freshToken, generation + 1, 190) == 0);
        assert(db.execute("UPDATE backend_agents SET agent_instance_id='inst_after_restart' "
                          "WHERE agent_id='agt_test';"));
        assert(close(freshToken, generation + 1, 190) == 1);
        assert(state() == State::failedVerified);
        assert(close(freshToken, generation + 1, 191) == 0); // replayed proof
        assert(db.execute("UPDATE backend_agents SET agent_instance_id='inst_test',"
                          "backend_generation=7 WHERE agent_id='agt_test';"));
        std::string replayReason;
        assert(coreFence.applyResult(a, unknown, 200, replayReason));
        assert(state() == State::failedVerified);
        // A new explicit import of the same source is a new Operation.
        apiInput.idempotencyKey = "retry_import_01";
        const auto retried = admission.admit(apiInput);
        assert(retried.status ==
            vdrsuite::addons::MediaImportOperationAdmissionStatus::accepted);
        assert(retried.operation.operationId != a.operationId);

        // P1.1/P1.3: lock-stage failures, lost feedback across an Agent
        // restart and abort without a result. Parallel independent sources.
        {
            const auto attempt = [&](char suffix) {
                apiInput.sourceId = "scan_" + std::string(32, suffix);
                apiInput.idempotencyKey = std::string("p1_attempt_") + suffix;
                const auto next = admission.admit(apiInput);
                const auto sent = assigner.assign(
                    context(ActorType::System, "system_admin"),
                    next.operation.operationId, 201);
                assert(sent.accepted);
                const auto& b = sent.assignment;
                auto received = ack;
                received.commandId = b.commandId;
                received.requestFingerprint = b.requestFingerprint;
                received.jobId = b.jobId;
                received.attemptId = b.attemptId;
                received.claimEpoch = b.claimEpoch;
                received.receivedAt = 202;
                assert(service.receipt(context(ActorType::Agent, "actor_agent"),
                    received, 202).accepted);
                auto out = unknown;
                out.commandId = b.commandId;
                out.requestFingerprint = b.requestFingerprint;
                out.jobId = b.jobId;
                out.attemptId = b.attemptId;
                out.claimEpoch = b.claimEpoch;
                out.completedAt = 203;
                return std::make_pair(b, out);
            };
            service.setMediaImportResultApply(
                [&](const BackendAgentCommandAssignment& original,
                    const BackendAgentCommandResult& outcome, std::string& why) {
                    return coreFence.applyResult(original, outcome, 203, why);
                });
            const auto send = [&](const BackendAgentCommandResult& value) {
                return service.result(
                    context(ActorType::Agent, "actor_agent"), value, 203);
            };
            const auto stateOf = [&](const std::string& id) {
                return operations.findById(id).operation.state;
            };
            char suffix = 'a';
            for (const char* reason : {"import_lock_busy",
                     "import_lock_permission_denied", "import_lock_read_only"}) {
                auto locked = attempt(suffix++);
                locked.second.boundedDiagnostics =
                    std::string("media_import_failure:") + reason;
                assert(send(locked.second).accepted);
                assert(stateOf(locked.first.operationId) == State::failedVerified);
                assert(send(locked.second).accepted); // lost ACK replay
            }
            // Without the Worker's receipt the code alone proves nothing.
            auto bare = attempt('d');
            bare.second.boundedDiagnostics = "media_import_failure:import_lock_busy";
            bare.second.resultEvidence.clear();
            assert(send(bare.second).accepted);
            assert(stateOf(bare.first.operationId) == State::outcomeUnknown);
            assert(coreFence.reconcileNotStartedImports("default", 250) == 0);

            // Stored by an older Core as unresolved: settled once, same backend only.
            auto stored = attempt('e');
            stored.second.boundedDiagnostics = "media_import_failure:import_lock_busy";
            service.setMediaImportResultApply(
                [&](const BackendAgentCommandAssignment&,
                    const BackendAgentCommandResult&, std::string&) { return true; });
            assert(send(stored.second).accepted);
            const auto pendingOp =
                operations.findById(stored.first.operationId).operation;
            assert(operations.transition(pendingOp.operationId,
                pendingOp.operationRevision, State::dispatching,
                State::outcomeUnknown,
                "agent.media.import:" + stored.first.commandId, 203).ok());
            assert(coreFence.reconcileNotStartedImports("other", 250) == 0);
            assert(coreFence.reconcileNotStartedImports("default", 250) == 1);
            assert(coreFence.reconcileNotStartedImports("default", 251) == 0);
            assert(stateOf(stored.first.operationId) == State::failedVerified);
            service.setMediaImportResultApply(
                [&](const BackendAgentCommandAssignment& original,
                    const BackendAgentCommandResult& outcome, std::string& why) {
                    return coreFence.applyResult(original, outcome, 203, why);
                });

            auto lost = attempt('f');
            lost.second.dispatchState = "accepted_by_executor";
            lost.second.errorCategory = "none";
            lost.second.resultEvidence.clear();
            lost.second.boundedDiagnostics =
                "Media import requires recording reconciliation";
            auto aborted = attempt('0');
            aborted.second.resultEvidence.clear();
            aborted.second.boundedDiagnostics =
                "Media import recovered after start; reconcile recording";
            assert(db.execute("UPDATE backend_agents SET agent_instance_id='inst_after_restart',"
                              "backend_generation=8,lease_expires_at=999 "
                              "WHERE agent_id='agt_test';"));
            auto forged = lost.second;
            forged.jobId += "x";
            assert(!send(forged).accepted);
            assert(db.execute("UPDATE backend_agents SET agent_id='agt_other' "
                              "WHERE agent_id='agt_test';"));
            assert(!send(lost.second).accepted);
            assert(db.execute("UPDATE backend_agents SET agent_id='agt_test' "
                              "WHERE agent_id='agt_other';"));
            assert(send(lost.second).accepted);
            assert(send(aborted.second).accepted);
            assert(stateOf(lost.first.operationId) == State::outcomeUnknown);
            assert(stateOf(aborted.first.operationId) == State::outcomeUnknown);
            assert(db.execute("UPDATE backend_agents SET agent_instance_id='inst_test',"
                              "backend_generation=7 WHERE agent_id='agt_test';"));
        }

        // Independent source histories: no old failure is automatically
        // closed without archive-bound positive evidence from its execution.
        char sourceSuffix = '4';
        for (const char* failure : {"worker_failed", "worker_signaled", "worker_interrupted",
                 "worker_time_limit", "publication_uncertain", "pre_publication_failed"}) {
            apiInput.sourceId = "scan_" + std::string(32, sourceSuffix++);
            apiInput.idempotencyKey = std::string("uncertain_") + failure;
            const auto next = admission.admit(apiInput);
            const auto again = assigner.assign(
                context(ActorType::System, "system_admin"),
                next.operation.operationId, 201);
            assert(again.accepted);
            const auto& b = again.assignment;
            auto received = ack;
            received.commandId = b.commandId;
            received.requestFingerprint = b.requestFingerprint;
            received.jobId = b.jobId;
            received.attemptId = b.attemptId;
            received.claimEpoch = b.claimEpoch;
            received.receivedAt = 202;
            assert(service.receipt(context(ActorType::Agent, "actor_agent"),
                received, 202).accepted);
            auto lost = unknown;
            lost.commandId = b.commandId;
            lost.requestFingerprint = b.requestFingerprint;
            lost.jobId = b.jobId;
            lost.attemptId = b.attemptId;
            lost.claimEpoch = b.claimEpoch;
            lost.completedAt = 203;
            lost.resultEvidence.clear(); // historical result without an archive proof
            lost.boundedDiagnostics =
                std::string("media_import_failure:") + failure;
            service.setMediaImportResultApply(
                [&](const BackendAgentCommandAssignment& original,
                    const BackendAgentCommandResult& outcome, std::string& why) {
                    return coreFence.applyResult(original, outcome, 203, why);
                });
            assert(service.result(context(ActorType::Agent, "actor_agent"),
                lost, 203).accepted);
            assert(operations.findById(b.operationId).operation.state ==
                State::outcomeUnknown);
            assert(coreFence.unpublishedImportCandidates(
                "default", generation).empty());
            const auto prior = operations.findById(b.operationId).operation;
            const auto ref = prior.operationId + ":" + prior.operationRevision;
            auto retry = apiInput;
            retry.now = 204;
            retry.idempotencyKey = "historical_controlled";
            using Admission = vdrsuite::addons::MediaImportOperationAdmissionStatus;
            // Direct admission of the unresolved source may not bypass recovery.
            assert(admission.admit(retry).status == Admission::conflict);
            retry.historicalRetry = ref;
            // The six legacy failure modes are deliberately NOT automatic
            // proof. All require a separate explicitly authorized retry.
            assert(!coreFence.historicalRetrySelection(retry.actorId, retry.backendId,
                retry.sourceId, ref, retry.now).empty());
            assert(coreFence.historicalRetrySelection("unprivileged_actor", retry.backendId,
                retry.sourceId, ref, retry.now).empty());
            assert(coreFence.historicalRetrySelection(retry.actorId, "another-backend",
                retry.sourceId, ref, retry.now).empty());
            auto wrong = retry;
            wrong.historicalRetry += "9";
            assert(admission.admit(wrong).status == Admission::conflict);
            wrong = retry;
            wrong.approveVideoReencode = true;
            assert(admission.admit(wrong).status == Admission::conflict);
            wrong = retry;
            wrong.sourceId = "scan_" + std::string(32, 'f');
            assert(admission.admit(wrong).status == Admission::conflict);
            const auto recovery = admission.admit(retry);
            assert(recovery.status == Admission::accepted);
            assert(recovery.operation.operationId != prior.operationId);
            const auto payload = operations.findPayloadByOperationId(recovery.operation.operationId);
            assert(payload.ok() && payload.payload.payloadVersion == 10);
            assert(vdrsuite::mediatools::mediaImportHistoricalReference(payload.payload.payload) == ref);
            const auto replay = admission.admit(retry);
            assert(replay.status == Admission::replayed &&
                replay.operation.operationId == recovery.operation.operationId);
            retry.idempotencyKey += "_two";
            assert(admission.admit(retry).status == Admission::conflict);
            const auto recoveryAssignment = assigner.assign(
                context(ActorType::System, "system_admin"),
                recovery.operation.operationId, 205);
            assert(recoveryAssignment.accepted);
            assert(operations.findById(prior.operationId).operation.state == State::outcomeUnknown);
            assert(operations.findById(prior.operationId).operation.operationRevision ==
                prior.operationRevision);
            if (std::string(failure) == "worker_failed") {
                const auto& c = recoveryAssignment.assignment;
                auto retryReceipt = ack;
                retryReceipt.commandId = c.commandId;
                retryReceipt.requestFingerprint = c.requestFingerprint;
                retryReceipt.jobId = c.jobId;
                retryReceipt.attemptId = c.attemptId;
                retryReceipt.claimEpoch = c.claimEpoch;
                retryReceipt.receivedAt = 206;
                assert(service.receipt(context(ActorType::Agent, "actor_agent"),
                    retryReceipt, 206).accepted);
                char rootTemplate[] = "/tmp/vdr-suite-historical-XXXXXX";
                assert(::mkdtemp(rootTemplate));
                const auto recordingDir = std::filesystem::path(rootTemplate) / "new.rec";
                assert(std::filesystem::create_directory(recordingDir));
                auto recovered = mediaOutcome;
                recovered.commandId = c.commandId;
                recovered.requestFingerprint = c.requestFingerprint;
                recovered.jobId = c.jobId;
                recovered.attemptId = c.attemptId;
                recovered.claimEpoch = c.claimEpoch;
                recovered.completedAt = 207;
                // Even if an Agent erroneously includes cleanup evidence,
                // the Core readback notice for a historical retry cannot delete.
                recovered.resultEvidence = vdrsuite::mediatools::mediaImportResultEvidence(
                    vdrsuite::mediatools::recordingPathEvidence(recordingDir.string()), sourceProof);
                service.setMediaImportResultApply(
                    [&](const BackendAgentCommandAssignment& original,
                        const BackendAgentCommandResult& outcome, std::string& why) {
                        return coreFence.applyResult(original, outcome, 207, why);
                    });
                assert(service.result(context(ActorType::Agent, "actor_agent"),
                    recovered, 207).accepted);
                auto newReadback = readback;
                newReadback.startedAt = "1970-01-01 00:03:28";
                newReadback.finishedAt = "1970-01-01 00:03:29";
                auto newRecording = imported;
                newRecording.backendNativeId = recordingDir.string();
                newRecording.path = recordingDir.string();
                assert(coreFence.reconcileRecordingCache(
                    "default", newReadback, {newRecording}, 210) == 1);
                const auto notification = commands.findAssignmentForOperation(
                    "default", c.operationId, vdrsuite::mediatools::kMediaImportReadbackCommandType);
                assert(notification && notification->payloadVersion == 1);
                std::string selected, command, proof, cleanup;
                assert(vdrsuite::mediatools::parseMediaImportReadbackPayload(
                    notification->payload, selected, command, proof, cleanup) && cleanup.empty());
                assert(operations.findById(prior.operationId).operation.state == State::outcomeUnknown);
                assert(operations.findById(c.operationId).operation.state == State::succeeded);
                assert(coreFence.historicalRetrySelection(retry.actorId, retry.backendId,
                    retry.sourceId, ref, 211).empty());
                std::filesystem::remove_all(rootTemplate);
            }

            // MPERM duplicate cleanup: a later confirmed import releases the
            // deletion only if the old worker demonstrably ended.
            const auto step = [&](const std::string& operationId, State to,
                                  std::int64_t at) {
                const auto now = operations.findById(operationId).operation;
                assert(operations.transition(operationId, now.operationRevision,
                    now.state, to, now.resultReference, at).ok());
            };
            auto deletion = apiInput;
            deletion.now = 220;
            deletion.videoDecision = "delete_duplicate";
            deletion.idempotencyKey = std::string("cleanup_") + failure;
            if (std::string(failure) != "worker_failed") {
                assert(admission.admit(deletion).status == Admission::conflict);
                step(recovery.operation.operationId, State::executedUnverified, 211);
                step(recovery.operation.operationId, State::succeeded, 212);
            }
            if (std::string(failure) == "worker_interrupted") {
                assert(admission.admit(deletion).status == Admission::conflict);
                continue;
            }
            auto importAgain = deletion;
            importAgain.videoDecision.clear();
            assert(admission.admit(importAgain).status == Admission::conflict);
            const auto cleanup = admission.admit(deletion);
            assert(cleanup.status == Admission::accepted);
            assert(operations.findById(prior.operationId).operation.state ==
                State::outcomeUnknown);
            // An uncertain deletion keeps the source locked.
            step(cleanup.operation.operationId, State::dispatching, 221);
            step(cleanup.operation.operationId, State::outcomeUnknown, 222);
            deletion.now = 223;
            deletion.idempotencyKey += "_again";
            assert(admission.admit(deletion).status == Admission::conflict);
        }
        std::cout << "HISTORICAL_IMPORT_RETRY_LEDGER_AND_CLEANUP=PASS\n";
        std::cout << "MPERM_DUPLICATE_DELETE_ADMISSION=PASS\n";
    }

    // Poll isolation: a long SQLite statement on the main daemon handle
    // must not stall an idle command poll on its separate connection. The
    // authenticated Agent binding is checked via the existing read handle.
    {
        const std::string path =
            "/tmp/vdr-suite-backend-agent-poll-isolation-test.sqlite";
        std::filesystem::remove(path);
        std::filesystem::remove(path + "-wal");
        std::filesystem::remove(path + "-shm");

        Database mainDatabase, authReadDatabase, pollDatabase;
        assert(mainDatabase.open(path));
        assert(mainDatabase.execute("PRAGMA journal_mode=WAL;"));
        AccountabilityEventRepository audit(mainDatabase);
        BackendAgentRepository mainAgents(mainDatabase);
        BackendAgentCommandRepository mainCommands(mainDatabase);
        assert(audit.ensureSchema());
        assert(mainAgents.ensureSchema());
        assert(mainCommands.ensureSchema());
        assert(mainDatabase.execute(
            "INSERT INTO backend_agents("
            "agent_id,backend_id,actor_id,device_id,credential_id,"
            "credential_generation,agent_instance_id,backend_generation,"
            "protocol_version,software_version,heartbeat_sequence,"
            "capability_revision,last_connected_at,last_heartbeat_at,"
            "lease_expires_at,created_at,updated_at) VALUES("
            "'agt_isolation','default','actor_agent','dev_agent',"
            "'cred_agent',1,'inst_isolation',7,'vdr-suite-agent/1',"
            "'test',2,1,100,100,1000,1,1);"));

        assert(authReadDatabase.open(path));
        assert(authReadDatabase.execute("PRAGMA query_only=ON;"));
        assert(pollDatabase.open(path));
        BackendAgentRepository readAgents(authReadDatabase);
        BackendAgentCommandRepository pollCommands(pollDatabase);
        BackendAgentCommandDeliveryService isolated(
            mainCommands, readAgents, audit, &pollCommands);

        std::atomic<bool> mainQueryStarted{false};
        assert(sqlite3_create_function_v2(mainDatabase.handle(),
            "slow_main_connection", 0, SQLITE_UTF8,
            &mainQueryStarted,
            [](sqlite3_context* ctx, int, sqlite3_value**) {
                static_cast<std::atomic<bool>*>(
                    sqlite3_user_data(ctx))->store(true);
                std::this_thread::sleep_for(std::chrono::milliseconds(950));
                sqlite3_result_int(ctx, 1);
            }, nullptr, nullptr, nullptr) == SQLITE_OK);

        std::thread slowMainQuery([&]() {
            assert(mainDatabase.execute("SELECT slow_main_connection();"));
        });
        while (!mainQueryStarted.load()) std::this_thread::yield();

        BackendAgentCommandPollRequest fastPoll;
        fastPoll.backendId = "default";
        fastPoll.agentInstanceId = "inst_isolation";
        fastPoll.backendGeneration = 7;
        fastPoll.refreshCapabilities = false;
        const auto pollStarted = std::chrono::steady_clock::now();
        const auto result = isolated.poll(
            context(ActorType::Agent, "actor_agent"), fastPoll, 101);
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - pollStarted).count();
        slowMainQuery.join();
        assert(result.accepted && !result.assignment.present);
        assert(elapsed < 600);

        pollDatabase.close();
        authReadDatabase.close();
        mainDatabase.close();
        std::filesystem::remove(path);
        std::filesystem::remove(path + "-wal");
        std::filesystem::remove(path + "-shm");
    }

    std::cout << "P7_AGENT_RESULT_EVIDENCE_MIGRATION=PASS\n";
    std::cout<<"Backend Agent command delivery tests passed"<<std::endl;return 0;
}
