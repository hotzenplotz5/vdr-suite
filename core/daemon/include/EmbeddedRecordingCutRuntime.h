#pragma once

#include "BackendAgentRecordingCutTransport.h"
#include "EmbeddedRecordingCutRepository.h"
#include "IVdrRecordingNativeCutStateResolver.h"
#include "RecordingCutApiRuntime.h"

#include <cstdint>
#include <mutex>
#include <string>

struct EmbeddedRecordingCutReconciliationResult
{
    bool changed = false;
    bool pending = false;
    // Zero means no scheduled readback; await a native hint.
    std::int64_t nextCheckAt = 0;
};

class EmbeddedRecordingCutRuntime
{
public:
    EmbeddedRecordingCutRuntime(
        Database& database,
        std::string backendId,
        vdrsuite::agent::IBackendAgentRecordingCutTransport& transport,
        IVdrRecordingNativeCutStateResolver& resolver);

    bool ensureSchema();
    RecordingCutDispatchResult readOperation(const std::string& recordingKey,
        const std::string& operationId);

    EmbeddedRecordingCutReconciliationResult reconcileAccepted(std::int64_t now);

    RecordingCutDispatchResult dispatch(
        const RecordingCutStartRequest& request);

    std::string operationState(
        const std::string& recordingKey);

    std::string deleteBlockReason(
        const std::string& recordingKey);

private:
    EmbeddedRecordingCutRepository repository_;
    std::string backendId_;
    vdrsuite::agent::IBackendAgentRecordingCutTransport& transport_;
    IVdrRecordingNativeCutStateResolver& resolver_;
    std::mutex mutex_;
};
