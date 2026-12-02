#pragma once

#include "EmbeddedRecordingMarksRepository.h"
#include "RecordingMarksApiRuntime.h"
#include "BackendAgentRecordingMarksModifyTransport.h"

#include <cstdint>
#include <mutex>
#include <string>

struct EmbeddedRecordingMarksReconciliationResult
{
    bool changed = false;
    bool pending = false;
    std::int64_t nextCheckAt = 0;
};

// Durable control-plane journal for the configured embedded SuiteBridge path.
// Only the native provider changes marks; this journal stores command evidence.
class EmbeddedRecordingMarksRuntime
{
public:
    EmbeddedRecordingMarksRuntime(Database& database, std::string backendId,
        vdrsuite::agent::IBackendAgentRecordingMarksModifyTransport& transport,
        IVdrRecordingNativeMarksResolver& resolver);
    bool ensureSchema();
    EmbeddedRecordingMarksReconciliationResult reconcilePending(std::int64_t now);
    RecordingMarksMutationDispatchResult readOperation(const std::string& recordingKey,
        const std::string& operationId);
    RecordingMarksMutationDispatchResult dispatch(const RecordingMarksMutationRequest& request);

private:
    EmbeddedRecordingMarksRepository repository_;
    std::string backendId_;
    vdrsuite::agent::IBackendAgentRecordingMarksModifyTransport& transport_;
    IVdrRecordingNativeMarksResolver& resolver_;
    std::mutex mutex_;
};
