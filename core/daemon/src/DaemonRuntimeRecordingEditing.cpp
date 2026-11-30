#include "DaemonRuntimeRecordingEditing.h"

#include "DaemonRuntimeRecordingCut.h"
#include "DaemonRuntimeRecordingMarks.h"

#include <utility>

bool configureDaemonRecordingEditingRuntime(
    VdrRecordingCacheRepository& recordingCacheRepository,
    const std::vector<std::unique_ptr<BackendRuntimeContext>>& backendRuntimeContexts,
    BackendRegistryService& backendRegistryService,
    BackendAccessPolicy& backendAccessPolicy,
    BackendAgentRepository& backendAgentRepository,
    BackendAgentCommandRepository& backendAgentCommandRepository,
    std::function<void()> onCutChanged)
{
    if (!configureDaemonRecordingMarksRuntime(
            recordingCacheRepository,
            backendRuntimeContexts,
            backendRegistryService,
            backendAccessPolicy,
            backendAgentRepository,
            backendAgentCommandRepository,
            onCutChanged))
        return false;

    if (!configureDaemonRecordingCutRuntime(
            recordingCacheRepository,
            backendRuntimeContexts,
            backendRegistryService,
            backendAccessPolicy,
            backendAgentRepository,
            backendAgentCommandRepository,
            std::move(onCutChanged)))
    {
        resetDaemonRecordingMarksRuntime();
        return false;
    }
    return true;
}

void resetDaemonRecordingEditingRuntime()
{
    resetDaemonRecordingCutRuntime();
    resetDaemonRecordingMarksRuntime();
}
