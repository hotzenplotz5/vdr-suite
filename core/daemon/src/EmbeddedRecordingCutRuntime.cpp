#include "EmbeddedRecordingCutRuntime.h"

#include "BackendAgentLifecycle.h"
#include "BackendAgentRecordingCutPayload.h"
#include "DaemonRecordingCutReconciliation.h"
#include "VdrRecordingNativeIdentity.h"

#include <chrono>
#include <sstream>
#include <utility>
#include <vector>

namespace
{
using namespace vdrsuite::agent;

std::string identity(const RecordingCutStartRequest& request)
{
    std::ostringstream value;

    for (const auto& field : {
            request.backendId,
            request.recordingKey,
            request.operationId,
            request.operationRevision,
            request.expectedMarksRevision})
    {
        value << field.size() << ':' << field;
    }

    return value.str();
}

RecordingCutDispatchResult failure(
    const std::string& reason)
{
    RecordingCutDispatchResult result;
    result.reasonCode = reason;
    return result;
}

std::int64_t currentUnixSeconds()
{
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

bool editedKeyFromEvidence(
    const std::string& evidence,
    const std::string& commandId,
    std::string& editedRecordingKey)
{
    const std::string prefix = "ncut:vdr:queued:";
    const std::string suffix = ":" + commandId;

    editedRecordingKey.clear();

    if (evidence.size() !=
            prefix.size() + 32U + suffix.size() ||
        evidence.compare(
            0,
            prefix.size(),
            prefix) != 0 ||
        evidence.compare(
            evidence.size() - suffix.size(),
            suffix.size(),
            suffix) != 0)
    {
        return false;
    }

    editedRecordingKey =
        evidence.substr(prefix.size(), 32U);

    return
        backendAgentRecordingCutRevisionTokenValid(
            editedRecordingKey);
}
}

EmbeddedRecordingCutRuntime::EmbeddedRecordingCutRuntime(
    Database& database,
    std::string backendId,
    IBackendAgentRecordingCutTransport& transport,
    IVdrRecordingNativeCutStateResolver& resolver)
    : repository_(database),
      backendId_(std::move(backendId)),
      transport_(transport),
      resolver_(resolver)
{
}

bool EmbeddedRecordingCutRuntime::ensureSchema()
{
    return repository_.ensureSchema();
}

EmbeddedRecordingCutReconciliationResult EmbeddedRecordingCutRuntime::reconcileAccepted(
    std::int64_t now)
{
    std::unique_lock<std::mutex> lock(mutex_);
    EmbeddedRecordingCutReconciliationResult result;
    const auto schedule = [&result](std::int64_t deadline) {
        if (result.nextCheckAt == 0 || deadline < result.nextCheckAt)
            result.nextCheckAt = deadline;
    };
    std::vector<EmbeddedRecordingCutRecord> records;
    if (!repository_.listForBackend(backendId_, records, true))
    {
        schedule(now + 5);
        return result;
    }

    bool snapshotMayHaveChanged = false;
    for (auto& record : records)
    {
        if (snapshotMayHaveChanged)
        {
            const auto operationId = record.operationId;
            if (!repository_.find(backendId_, operationId, record))
            {
                schedule(now + 5);
                continue;
            }
            if (!record.found || (record.state != "accepted" && record.state != "starting" &&
                record.state != "unknown" && record.state != "uncertain")) continue;
        }
        BackendAgentRecordingCutPayload payload;
        std::string reason;
        if (!backendAgentRecordingCutParsePayload(record.payload, payload, reason) ||
            payload.backendId != backendId_ ||
            !VdrRecordingNativeIdentity::isValidKey(payload.recordingKey))
            continue;

        if (record.state != "accepted")
        {
            // Recover only an exact terminal native ledger entry. Release the
            // runtime mutex before using its existing read-only operation owner.
            const auto previousState = record.state;
            const auto operationId = record.operationId;
            lock.unlock();
            const auto readback = readOperation(payload.recordingKey, operationId);
            lock.lock();
            snapshotMayHaveChanged = true;
            if (readback.reasonCode == "recording_cut_lookup_retry" ||
                readback.reasonCode == "recording_cut_journal_unavailable")
                schedule(now + 5);
            if (!repository_.find(backendId_, operationId, record))
            {
                schedule(now + 5);
                continue;
            }
            if (!record.found) continue;
            if (record.state != previousState) result.changed = true;
            if (record.state != "accepted") continue;
        }
        if (!VdrRecordingNativeIdentity::isValidKey(record.editedRecordingKey))
            continue;

        const auto native = resolver_.resolve(payload.recordingKey);
        if (daemonRecordingCutResultMatches(
                payload.recordingKey, record.editedRecordingKey, native))
            record.state = "verified";
        else if (daemonRecordingCutAcceptedStartExpired(
                     payload.recordingKey, record.editedRecordingKey,
                     payload.controlPlaneClaimedAt, now, native))
            record.state = "failed";
        else
        {
            result.pending = true;
            // The one-shot start grace also covers a canceled/failed queue
            // entry whose last native event arrived before the grace elapsed.
            const auto deadline = payload.controlPlaneClaimedAt +
                DaemonRecordingCutStartGraceSeconds;
            if (deadline > now)
                schedule(deadline);
            // Recover a failed transport read, not a healthy running cut.
            if (native.availability == VdrRecordingNativeCutStateAvailability::TransportError ||
                native.availability == VdrRecordingNativeCutStateAvailability::InvalidPayload)
                schedule(now + 5);
            continue;
        }

        if (repository_.update(record))
            result.changed = true;
        else
            schedule(now + 5);
    }
    return result;
}

std::string EmbeddedRecordingCutRuntime::operationState(
    const std::string& recordingKey)
{
    std::lock_guard<std::mutex> lock(mutex_);

    if (!VdrRecordingNativeIdentity::isValidKey(recordingKey))
        return "identity_unavailable";

    std::vector<EmbeddedRecordingCutRecord> records;
    if (!repository_.listForBackend(backendId_, records))
        return "journal_unavailable";

    std::string terminalState;

    for (auto& record : records)
    {
        BackendAgentRecordingCutPayload payload;
        std::string reason;
        if (!backendAgentRecordingCutParsePayload(
                record.payload,
                payload,
                reason))
        {
            return "journal_invalid";
        }

        if (payload.recordingKey != recordingKey)
            continue;

        if (record.state == "rejected" ||
            record.state == "failed")
        {
            terminalState = record.state;
            continue;
        }

        if ((record.state == "accepted" || record.state == "verified") &&
            VdrRecordingNativeIdentity::isValidKey(
                record.editedRecordingKey))
        {
            const auto native =
                resolver_.resolve(recordingKey);

            if (daemonRecordingCutResultMatches(
                    recordingKey,
                    record.editedRecordingKey,
                    native))
            {
                if (record.state != "verified")
                {
                    record.state = "verified";
                    if (!repository_.update(record))
                        return "journal_unavailable";
                }
                terminalState = "verified";
                continue;
            }

            if (record.state == "verified" &&
                daemonRecordingCutVerifiedResultWasRemoved(
                    recordingKey,
                    record.editedRecordingKey,
                    native))
            {
                terminalState = "verified";
                continue;
            }

            if (record.state == "accepted" &&
                daemonRecordingCutAcceptedStartExpired(
                    recordingKey,
                    record.editedRecordingKey,
                    payload.controlPlaneClaimedAt,
                    currentUnixSeconds(),
                    native))
            {
                record.state = "failed";
                if (!repository_.update(record))
                    return "journal_unavailable";
                terminalState = "failed";
                continue;
            }

            // Older versions could persist verification while the cutter ran.
            if (record.state == "verified")
            {
                record.state = "accepted";
                if (!repository_.update(record))
                    return "journal_unavailable";
            }
        }

        if (record.state == "starting" ||
            record.state == "accepted" ||
            record.state == "unknown" ||
            record.state == "uncertain")
        {
            return record.state;
        }

        return "journal_invalid";
    }

    return terminalState.empty()
        ? "none"
        : terminalState;
}

std::string EmbeddedRecordingCutRuntime::deleteBlockReason(
    const std::string& recordingKey)
{
    const std::string state =
        operationState(recordingKey);

    if (state == "starting" ||
        state == "accepted" ||
        state == "unknown" ||
        state == "uncertain")
    {
        return "recording_cut_operation_pending_delete_blocked";
    }

    if (state == "identity_unavailable")
        return "recording_identity_unavailable_delete_blocked";
    if (state == "journal_unavailable")
        return "recording_cut_journal_unavailable_delete_blocked";
    if (state == "journal_invalid")
        return "recording_cut_journal_invalid_delete_blocked";

    return std::string();
}

RecordingCutDispatchResult EmbeddedRecordingCutRuntime::readOperation(
    const std::string& recordingKey, const std::string& operationId)
{
    RecordingCutStartRequest request;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        EmbeddedRecordingCutRecord record;
        if (!repository_.find(backendId_, operationId, record))
            return failure("recording_cut_journal_unavailable");
        BackendAgentRecordingCutPayload payload;
        std::string reason;
        if (!record.found)
            return failure("recording_cut_assignment_not_found");
        if (!backendAgentRecordingCutParsePayload(record.payload, payload, reason))
            return failure("recording_cut_journal_invalid");
        if (payload.backendId != backendId_ || payload.recordingKey != recordingKey)
            return failure("recording_cut_assignment_not_found");
        request.backendId = backendId_;
        request.recordingKey = recordingKey;
        request.operationId = operationId;
        request.operationRevision = payload.operationRevision;
        request.expectedMarksRevision = payload.expectedMarksRevision;
        request.replayOnly = true;
        request.readbackOnly = true;
    }
    // Existing operation identity is immutable. Dispatch's readback-only
    // branch can reconcile native evidence but cannot execute a command.
    return dispatch(request);
}

RecordingCutDispatchResult EmbeddedRecordingCutRuntime::dispatch(
    const RecordingCutStartRequest& request)
{
    std::lock_guard<std::mutex> lock(mutex_);

    if (request.backendId != backendId_)
        return failure("recording_cut_backend_conflict");

    const std::string requestIdentity =
        identity(request);

    BackendAgentRecordingCutPayload payload;
    BackendAgentRecordingCutCommand command;
    EmbeddedRecordingCutRecord record;

    std::string encoded;
    std::string state;
    std::string evidence;
    std::string editedRecordingKey;
    std::string reason;

    if (!repository_.find(
            backendId_,
            request.operationId,
            record))
    {
        return failure(
            "recording_cut_journal_unavailable");
    }

    const bool replayed = record.found;

    if (replayed)
    {
        if (record.requestIdentity != requestIdentity)
            return failure(
                "recording_cut_assignment_conflict");

        command.commandId = record.commandId;
        command.requestFingerprint =
            record.fingerprint;
        command.agentInstanceId =
            record.instanceId;

        encoded = record.payload;
        state = record.state;
        evidence = record.evidence;
        editedRecordingKey =
            record.editedRecordingKey;

        if (!backendAgentRecordingCutParsePayload(
                encoded,
                payload,
                reason))
        {
            return failure(
                "recording_cut_journal_invalid");
        }
    }
    else
    {
        if (request.replayOnly || request.readbackOnly)
            return failure(
                "recording_cut_assignment_not_found");

        BackendAgentLocalProviderFacts facts;

        if (!transport_.discoverProvider(
                facts,
                reason) ||
            !facts.available)
        {
            return failure(
                "recording_cut_suitebridge_capability_unavailable");
        }

        BackendAgentLocalProviderOwnership ownership;
        ownership.backendId = backendId_;
        ownership.authorityDomain =
            kBackendAgentRecordingCutAuthorityDomain;
        ownership.providerId =
            kBackendAgentRecordingCutProviderId;
        ownership.providerKind =
            kBackendAgentRecordingCutProviderKind;
        ownership.ownershipGeneration = 1;
        ownership.allowedCapabilities = {
            kBackendAgentRecordingCutCapability};

        payload.localProviderSelection =
            backendAgentLocalProviderSelect(
                ownership,
                facts,
                kBackendAgentRecordingCutCapability,
                reason);

        payload.operationRevision =
            request.operationRevision;
        payload.recordingKey =
            request.recordingKey;
        payload.expectedMarksRevision =
            request.expectedMarksRevision;
        payload.backendId = backendId_;
        payload.backendGeneration = 1;
        payload.controlPlaneClaimedAt =
            std::chrono::duration_cast<
                std::chrono::seconds>(
                std::chrono::system_clock::now()
                    .time_since_epoch())
                .count();

        encoded =
            backendAgentRecordingCutPayload(payload);

        if (encoded.empty())
            return failure(
                "invalid_recording_cut_assignment_request");

        command.commandId =
            backendAgentGenerateOpaqueId(
                "embedded_cut_",
                12);

        command.agentInstanceId =
            backendAgentGenerateOpaqueId(
                "embedded_",
                12);

        BackendAgentCommandAssignment fingerprintInput;
        fingerprintInput.commandId =
            command.commandId;
        fingerprintInput.operationId =
            request.operationId;
        fingerprintInput.backendId =
            backendId_;
        fingerprintInput.payload = encoded;

        command.requestFingerprint =
            backendAgentCommandFingerprint(
                fingerprintInput);

        state = "starting";
    }

    command.operationId =
        request.operationId;
    command.operationRevision =
        payload.operationRevision;
    command.recordingKey =
        payload.recordingKey;
    command.expectedMarksRevision =
        payload.expectedMarksRevision;
    command.jobId =
        command.commandId;
    command.attemptId =
        command.commandId;
    command.claimEpoch = 1;
    command.backendId =
        backendId_;

    // Protocol identity of the daemon-local executor.
    // This is not an external Backend-Agent lease.
    command.agentId =
        "embedded-suitebridge";

    command.backendGeneration =
        payload.backendGeneration;
    command.controlPlaneClaimedAt =
        payload.controlPlaneClaimedAt;
    command.localProviderSelection =
        payload.localProviderSelection;

    if (!backendAgentRecordingCutValidCommand(
            command,
            reason))
    {
        return failure(
            "invalid_recording_cut_assignment_request");
    }

    if (!replayed)
    {
        record.requestIdentity =
            requestIdentity;
        record.commandId =
            command.commandId;
        record.fingerprint =
            command.requestFingerprint;
        record.payload =
            encoded;
        record.instanceId =
            command.agentInstanceId;
        record.state =
            state;

        if (!repository_.insert(record))
            return failure(
                "recording_cut_journal_unavailable");
    }

    auto persist = [&]() {
        record.state = state;
        record.evidence = evidence;
        record.editedRecordingKey =
            editedRecordingKey;

        return repository_.update(record);
    };

    bool lookupRetry = false;
    if (request.readbackOnly && (state == "starting" || state == "unknown" || state == "uncertain"))
    {
        BackendAgentRecordingCutTransportRequest wire;
        wire.command = command;
        wire.localStartingPersistedAt = payload.controlPlaneClaimedAt;
        const auto reply = transport_.lookupOperation(wire);
        std::string recoveredKey;
        if (reply.disposition == BackendAgentRecordingCutTransportDisposition::acceptedUnverified &&
            editedKeyFromEvidence(reply.evidenceReference, command.commandId, recoveredKey) &&
            recoveredKey != request.recordingKey)
        {
            evidence = reply.evidenceReference;
            editedRecordingKey = recoveredKey;
            state = "accepted";
            if (!persist()) return failure("recording_cut_journal_unavailable");
        }
        else if (reply.disposition == BackendAgentRecordingCutTransportDisposition::rejectedWithoutEffect)
        {
            // Only LOOKUP's exact terminal callback rejection can prove this.
            evidence = reply.evidenceReference;
            state = "rejected";
            if (!persist()) return failure("recording_cut_journal_unavailable");
        }
        else lookupRetry = reply.evidenceReference == "suitebridge:ncut:lookup-pending" ||
            reply.evidenceReference == "suitebridge:ncut:transport-outcome-unknown";
    }
    if (!request.readbackOnly && (state == "starting" ||
        state == "unknown"))
    {
        BackendAgentRecordingCutTransportRequest wire;
        wire.command = command;
        wire.localStartingPersistedAt =
            payload.controlPlaneClaimedAt;

        const auto reply =
            transport_.startCut(wire);

        evidence =
            reply.evidenceReference;

        if (replayed &&
            reply.disposition ==
                BackendAgentRecordingCutTransportDisposition::
                    rejectedWithoutEffect)
        {
            /*
             * After an unknown outcome a rejection cannot prove
             * that the original native command had no effect.
             */
            state = "uncertain";
        }
        else if (
            reply.disposition ==
            BackendAgentRecordingCutTransportDisposition::
                rejectedWithoutEffect)
        {
            state = "rejected";
        }
        else if (
            reply.disposition ==
            BackendAgentRecordingCutTransportDisposition::
                acceptedUnverified)
        {
            if (editedKeyFromEvidence(
                    evidence,
                    command.commandId,
                    editedRecordingKey) &&
                editedRecordingKey !=
                    request.recordingKey)
            {
                state = "accepted";
            }
            else
            {
                editedRecordingKey.clear();
                state = "unknown";
            }
        }
        else
        {
            state = "unknown";
        }

        if (!persist())
            return failure(
                "recording_cut_journal_unavailable");
    }

    if (state == "rejected")
        return failure(
            "recording_cut_rejected");

    if (state == "failed")
        return failure(
            "recording_cut_not_running");

    if (state == "accepted" || state == "verified")
    {
        const auto native =
            resolver_.resolve(
                request.recordingKey);

        if (daemonRecordingCutResultMatches(
                request.recordingKey,
                editedRecordingKey,
                native))
        {
            if (state != "verified")
            {
                state = "verified";
                if (!persist())
                    return failure(
                        "recording_cut_journal_unavailable");
            }
        }
        else if (state == "verified" &&
                 daemonRecordingCutVerifiedResultWasRemoved(
                     request.recordingKey,
                     editedRecordingKey,
                     native))
        {
            // A deliberately removed derived Recording is terminal history.
        }
        else if (state == "accepted" &&
                 daemonRecordingCutAcceptedStartExpired(
                     request.recordingKey,
                     editedRecordingKey,
                     payload.controlPlaneClaimedAt,
                     currentUnixSeconds(),
                     native))
        {
            state = "failed";
            if (!persist())
                return failure(
                    "recording_cut_journal_unavailable");
            return failure(
                "recording_cut_not_running");
        }
        else if (state == "verified")
        {
            state = "accepted";
            if (!persist())
                return failure("recording_cut_journal_unavailable");
        }
    }

    if (state != "accepted" &&
        !(request.readbackOnly && state == "starting") &&
        state != "unknown" &&
        state != "uncertain" &&
        state != "verified")
    {
        return failure(
            "recording_cut_journal_invalid");
    }

    RecordingCutDispatchResult result;
    result.accepted = true;
    result.replayed = replayed;
    result.verified =
        state == "verified";
    result.commandId =
        command.commandId;
    result.requestFingerprint =
        command.requestFingerprint;

    if (result.verified)
        result.editedRecordingKey =
            editedRecordingKey;

    result.reasonCode =
        result.verified
            ? "recording_cut_verified_replayed"
            : (lookupRetry ? "recording_cut_lookup_retry" : "recording_cut_pending");

    return result;
}
