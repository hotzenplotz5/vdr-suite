#include "EmbeddedRecordingCutRuntime.h"

#include "BackendAgentRecordingCut.h"

#include <cassert>
#include <chrono>
#include <cstdio>
#include <iostream>
#include <map>
#include <sqlite3.h>

using namespace vdrsuite::agent;

namespace
{
const std::string sourceKey(32, 'a');
const std::string marksRevision(32, 'b');
const std::string editedKey(32, 'd');

struct Resolver final :
    IVdrRecordingNativeCutStateResolver
{
    bool complete = false;
    int handlerUsage = 0;

    VdrRecordingNativeCutState resolve(
        const std::string& requested) override
    {
        VdrRecordingNativeCutState state;
        state.availability =
            VdrRecordingNativeCutStateAvailability::
                Available;
        state.found = true;
        state.handlerUsage = handlerUsage;
        state.recordingKey = requested;
        state.marksReadable = true;
        state.marksRevision = marksRevision;
        state.marksFilePresent = true;
        state.markCount = 2;
        state.sequenceCount = 1;
        state.editedRecordingKey = editedKey;

        if (complete)
        {
            state.ready = false;
            state.reason =
                "edited-destination-exists";
            state.editedDestinationExists = true;
            state.editedRecordingFound = true;
        }
        else
        {
            state.ready = true;
            state.reason = "ready";
        }

        return state;
    }
};

struct Transport final :
    IBackendAgentRecordingCutTransport
{
    bool available = true;
    bool reject = false;
    bool loseReply = false;
    bool stale = false;
    bool lookupEnabled = false;
    int lookups = 0;

    int calls = 0;
    int effects = 0;

    std::map<
        std::string,
        BackendAgentRecordingCutTransportReply>
        ledger;

    bool discoverProvider(
        BackendAgentLocalProviderFacts& facts,
        std::string&) override
    {
        facts = {
            kBackendAgentRecordingCutProviderId,
            kBackendAgentRecordingCutProviderKind,
            "epoch-1",
            1,
            2,
            available,
            {kBackendAgentRecordingCutCapability}};

        return available;
    }

    BackendAgentRecordingCutTransportReply lookupOperation(
        const BackendAgentRecordingCutTransportRequest& request) override
    {
        ++lookups;
        const auto existing = ledger.find(request.command.commandId);
        return lookupEnabled && !stale && existing != ledger.end()
            ? existing->second : BackendAgentRecordingCutTransportReply{};
    }

    BackendAgentRecordingCutTransportReply
    startCut(
        const BackendAgentRecordingCutTransportRequest&
            request) override
    {
        ++calls;

        if (stale)
        {
            return {
                BackendAgentRecordingCutTransportDisposition::
                    rejectedWithoutEffect,
                "ncut:vdr:stale:" +
                    request.command.commandId};
        }

        std::string reason;

        assert(
            backendAgentRecordingCutValidCommand(
                request.command,
                reason));

        assert(
            request.localStartingPersistedAt > 0);

        assert(
            request.command.requestFingerprint.rfind(
                "fp1_",
                0) == 0);

        const auto existing =
            ledger.find(
                request.command.commandId);

        if (existing != ledger.end())
            return existing->second;

        BackendAgentRecordingCutTransportReply reply;

        if (reject)
        {
            reply.disposition =
                BackendAgentRecordingCutTransportDisposition::
                    rejectedWithoutEffect;

            reply.evidenceReference =
                "ncut:vdr:cut-queue-rejected:" +
                request.command.commandId;
        }
        else
        {
            ++effects;

            reply.disposition =
                BackendAgentRecordingCutTransportDisposition::
                    acceptedUnverified;

            reply.evidenceReference =
                "ncut:vdr:queued:" +
                editedKey + ":" +
                request.command.commandId;
        }

        ledger.emplace(
            request.command.commandId,
            reply);

        if (loseReply)
            return {};

        return reply;
    }
};

RecordingCutStartRequest request(
    const std::string& operationId)
{
    RecordingCutStartRequest value;
    value.backendId = "default";
    value.operationId = operationId;
    value.operationRevision = "1";
    value.recordingKey = sourceKey;
    value.expectedMarksRevision =
        marksRevision;

    return value;
}
}

int main()
{
    Database database;
    assert(database.open(":memory:"));

    Resolver resolver;
    Transport transport;

    EmbeddedRecordingCutRuntime runtime(
        database,
        "default",
        transport,
        resolver);

    assert(runtime.ensureSchema());

    // A native hint and the existing start grace reconcile a persisted cut
    // without browser reads, operation replay or a second dispatch.
    {
        Database backgroundDb;
        assert(backgroundDb.open(":memory:"));
        Resolver backgroundResolver;
        Transport backgroundTransport;
        EmbeddedRecordingCutRuntime background(
            backgroundDb, "default", backgroundTransport, backgroundResolver);
        assert(background.ensureSchema());
        auto queued = request("background-cut");
        assert(background.dispatch(queued).accepted);
        const auto now = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        auto first = background.reconcileAccepted(now);
        assert(!first.changed);
        assert(first.nextCheckAt > now);
        backgroundResolver.handlerUsage = 36;
        backgroundResolver.complete = true;
        const auto running = background.reconcileAccepted(first.nextCheckAt + 3600);
        assert(!running.changed);
        assert(running.nextCheckAt == 0);
        EmbeddedRecordingCutRepository journal(backgroundDb);
        EmbeddedRecordingCutRecord row;
        assert(journal.find("default", queued.operationId, row));
        assert(row.state == "accepted");
        backgroundResolver.handlerUsage = 0;
        const auto completed = background.reconcileAccepted(first.nextCheckAt + 3601);
        assert(completed.changed && completed.nextCheckAt == 0);
        assert(journal.find("default", queued.operationId, row));
        assert(row.state == "verified");
        assert(!background.reconcileAccepted(first.nextCheckAt + 3602).changed);
        assert(backgroundTransport.effects == 1);

        backgroundResolver.complete = false;
        auto canceled = request("background-canceled");
        assert(background.dispatch(canceled).accepted);
        const auto failure = background.reconcileAccepted(first.nextCheckAt + 3600);
        assert(failure.changed);
        assert(journal.find("default", canceled.operationId, row));
        assert(row.state == "failed");
        assert(backgroundTransport.effects == 2);
    }

    // Lost native reply: the background owner consults the exact ledger,
    // never EXEC. A provider restart/miss cannot prove success or rejection.
    {
        Database db;
        assert(db.open(":memory:"));
        Resolver native;
        Transport wire;
        wire.lookupEnabled = true;
        wire.loseReply = true;
        EmbeddedRecordingCutRuntime runtime(db, "default", wire, native);
        assert(runtime.ensureSchema());
        auto lost = request("lookup-lost-cut");
        assert(runtime.dispatch(lost).accepted);
        assert(wire.calls == 1 && wire.effects == 1);
        native.complete = true;
        auto recovered = runtime.reconcileAccepted(0);
        assert(recovered.changed && recovered.nextCheckAt == 0);
        assert(runtime.readOperation(sourceKey, lost.operationId).verified);
        assert(wire.lookups == 1 && wire.calls == 1 && wire.effects == 1);

        native.complete = false;
        auto missing = request("lookup-missing-cut");
        assert(runtime.dispatch(missing).accepted);
        wire.stale = true;
        recovered = runtime.reconcileAccepted(0);
        assert(!recovered.changed && recovered.nextCheckAt == 0);
        assert(!runtime.readOperation(sourceKey, missing.operationId).verified);
        assert(wire.calls == 2 && wire.effects == 2);
    }

    auto cut = request("cut-one");

    auto result =
        runtime.dispatch(cut);

    assert(result.accepted);
    assert(!result.replayed);
    assert(!result.verified);
    assert(transport.calls == 1);
    assert(transport.effects == 1);
    assert(runtime.readOperation(sourceKey, cut.operationId).accepted);
    assert(!runtime.readOperation(sourceKey, cut.operationId).verified);
    assert(!runtime.readOperation(std::string(32, 'f'), cut.operationId).accepted);
    assert(!runtime.readOperation(sourceKey, "missing").accepted);
    assert(transport.calls == 1);

    result = runtime.dispatch(cut);

    assert(result.accepted);
    assert(result.replayed);
    assert(!result.verified);
    assert(transport.calls == 1);
    assert(transport.effects == 1);
    assert(
        runtime.deleteBlockReason(sourceKey) ==
        "recording_cut_operation_pending_delete_blocked");
    assert(runtime.deleteBlockReason(std::string(32, 'f')).empty());

    resolver.complete = true;
    resolver.handlerUsage = 36;
    assert(!runtime.dispatch(cut).verified);
    assert(runtime.operationState(sourceKey) == "accepted");
    assert(runtime.deleteBlockReason(sourceKey) == "recording_cut_operation_pending_delete_blocked");
    assert(transport.calls == 1);
    resolver.handlerUsage = 0;

    // Delete safety itself reconciles an accepted cut to verified once
    // native readback proves the exact edited Recording. Browser timing is
    // therefore not part of the destructive-action safety boundary.
    assert(runtime.deleteBlockReason(sourceKey).empty());

    result = runtime.dispatch(cut);

    assert(result.accepted);
    assert(result.replayed);
    assert(result.verified);
    assert(result.editedRecordingKey == editedKey);
    assert(transport.calls == 1);

    // A confirmed and unchanged cut is a read, not a journal mutation.
    // Both the canonical state route and exact operation replay must retain
    // native readback without rewriting the same persisted terminal state.
    const int verifiedChanges = sqlite3_total_changes(database.handle());
    assert(runtime.operationState(sourceKey) == "verified");
    assert(runtime.readOperation(sourceKey, cut.operationId).verified);
    assert(runtime.dispatch(cut).verified);
    assert(runtime.deleteBlockReason(sourceKey).empty());
    assert(sqlite3_total_changes(database.handle()) == verifiedChanges);
    assert(transport.calls == 1);

    // Deleting the already verified derived Recording later must not resurrect
    // this historical cut as pending or block deletion of the source.
    resolver.complete = false;
    resolver.handlerUsage = 0;
    assert(runtime.operationState(sourceKey) == "verified");
    assert(runtime.deleteBlockReason(sourceKey).empty());
    result = runtime.dispatch(cut);
    assert(result.accepted);
    assert(result.replayed);
    assert(result.verified);
    assert(result.editedRecordingKey == editedKey);
    resolver.complete = true;

    // Revalidate persisted verification from older daemon versions, including replay.
    resolver.handlerUsage = 36;
    assert(!runtime.dispatch(cut).verified);
    assert(runtime.operationState(sourceKey) == "accepted");
    resolver.handlerUsage = 0;
    assert(runtime.operationState(sourceKey) == "verified");
    resolver.handlerUsage = 36;
    assert(runtime.operationState(sourceKey) == "accepted");
    resolver.handlerUsage = 0;
    assert(runtime.dispatch(cut).verified);
    assert(transport.calls == 1);

    auto conflict = cut;
    conflict.expectedMarksRevision =
        std::string(32, 'c');

    assert(
        runtime.dispatch(conflict).reasonCode ==
        "recording_cut_assignment_conflict");

    assert(transport.calls == 1);

    auto probe =
        request("missing-replay");

    probe.replayOnly = true;

    assert(
        runtime.dispatch(probe).reasonCode ==
        "recording_cut_assignment_not_found");

    resolver.complete = false;
    transport.available = false;

    assert(
        !runtime.dispatch(
            request("no-provider")).accepted);

    transport.available = true;
    transport.reject = true;

    auto rejected =
        request("rejected");

    assert(
        runtime.dispatch(rejected).reasonCode ==
        "recording_cut_rejected");

    const int rejectedCalls =
        transport.calls;

    assert(
        !runtime.dispatch(rejected).accepted);

    assert(
        transport.calls ==
        rejectedCalls);

    transport.reject = false;
    transport.loseReply = true;

    auto lost =
        request("lost-reply");

    result =
        runtime.dispatch(lost);

    assert(result.accepted);
    assert(!result.verified);
    assert(
        runtime.deleteBlockReason(sourceKey) ==
        "recording_cut_operation_pending_delete_blocked");

    const int effectsAfterLostReply =
        transport.effects;
    const int callsAfterLostReply = transport.calls;
    assert(runtime.readOperation(sourceKey, lost.operationId).accepted);
    assert(!runtime.readOperation(sourceKey, lost.operationId).verified);
    assert(transport.calls == callsAfterLostReply);
    assert(transport.effects == effectsAfterLostReply);

    transport.loseReply = false;
    resolver.complete = true;

    {
        EmbeddedRecordingCutRuntime restarted(
            database,
            "default",
            transport,
            resolver);

        result =
            restarted.dispatch(lost);

        assert(result.accepted);
        assert(result.replayed);
        assert(result.verified);

        assert(
            transport.effects ==
            effectsAfterLostReply);
    }

    resolver.complete = false;
    transport.loseReply = true;

    auto uncertain =
        request("provider-restart");

    result =
        runtime.dispatch(uncertain);

    assert(result.accepted);
    assert(!result.verified);

    transport.loseReply = false;
    transport.stale = true;

    result =
        runtime.dispatch(uncertain);

    assert(result.accepted);
    assert(result.replayed);
    assert(!result.verified);

    const int uncertainCalls =
        transport.calls;

    result =
        runtime.dispatch(uncertain);

    assert(result.accepted);
    assert(!result.verified);

    assert(
        transport.calls ==
        uncertainCalls);

    transport.stale = false;

    const std::string filename =
        ".build/embedded-cut-restart-test.db";

    std::remove(filename.c_str());

    {
        Database disk;
        assert(disk.open(filename));

        Resolver diskResolver;
        Transport diskTransport;

        EmbeddedRecordingCutRuntime diskRuntime(
            disk,
            "default",
            diskTransport,
            diskResolver);

        assert(diskRuntime.ensureSchema());

        auto diskRequest =
            request("disk-restart");

        assert(
            diskRuntime.dispatch(
                diskRequest).accepted);

        assert(diskTransport.effects == 1);
    }

    {
        Database reopened;
        assert(reopened.open(filename));

        Resolver diskResolver;
        diskResolver.complete = true;

        Transport diskTransport;

        EmbeddedRecordingCutRuntime recovered(
            reopened,
            "default",
            diskTransport,
            diskResolver);

        auto diskRequest =
            request("disk-restart");

        const auto recoveredJournal = recovered.reconcileAccepted(0);
        assert(recoveredJournal.changed);
        EmbeddedRecordingCutRepository persisted(reopened);
        EmbeddedRecordingCutRecord saved;
        assert(persisted.find("default", diskRequest.operationId, saved));
        assert(saved.state == "verified");

        const auto recoveredResult =
            recovered.dispatch(
                diskRequest);

        assert(recoveredResult.accepted);
        assert(recoveredResult.replayed);
        assert(recoveredResult.verified);

        /*
         * Persisted accepted state reconciles through VDR
         * readback. No second native cut may be issued.
         */
        assert(diskTransport.effects == 0);

        reopened.close();
    }

    std::remove(filename.c_str());

    assert(database.execute(
        "DROP TABLE "
        "embedded_recording_cut_commands;"));

    assert(
        !runtime.dispatch(
            request("database-failure")).accepted);

    std::cout
        << "embedded cut: durable journal, exact replay, "
           "lost-reply recovery, restart readback and "
           "fail-closed provider restart ok\n";
}
