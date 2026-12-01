#pragma once

#include "BackendRuntimeContext.h"
#include "VdrRecordingCacheRepository.h"

#include <functional>
#include <memory>
#include <set>
#include <vector>

class BackendAccessPolicy;
class BackendAgentCommandRepository;
class BackendAgentRepository;
class BackendRegistryService;

bool configureDaemonRecordingMarksRuntime(
    VdrRecordingCacheRepository& recordingCacheRepository,
    const std::vector<std::unique_ptr<BackendRuntimeContext>>& backendRuntimeContexts,
    BackendRegistryService& backendRegistryService,
    BackendAccessPolicy& backendAccessPolicy,
    BackendAgentRepository& backendAgentRepository,
    BackendAgentCommandRepository& backendAgentCommandRepository,
    std::function<void()> onChanged);

void requestDaemonRecordingMarksReconciliation(const std::string& backendId);
void notifyDaemonRecordingMarksChanged(const std::string& backendId);
std::set<std::string> takeDaemonRecordingMarksChanges();
void resetDaemonRecordingMarksRuntime();
