#pragma once

#include "BackendAgentCommand.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

class IBackendAgentControlPlaneTransport;
namespace vdrsuite::agent
{
class IBackendAgentNativeProbeTransport;
class IBackendAgentNativeTimerDeleteTransport;
class IBackendAgentNativeTimerCreateTransport;
class IBackendAgentNativeTimerModifyTransport;
class IBackendAgentRecordingMarksModifyTransport;
class IBackendAgentRecordingCutTransport;
class ISuiteBridgeLegacyOsdInputTransport;

// Production-only default binding for the native recording-cut transport.
// Tests may continue to inject an explicit per-config transport below. The
// shipped Agent sets this binding only after constructing the loopback
// SuiteBridge transport and capability advertisement remains discovery-gated.
inline IBackendAgentRecordingCutTransport* RecordingCutDefaultTransport = nullptr;
}

namespace vdrsuite::mediatools {
class IMediaImportAgentExecutor;
class IMediaShrinkAgentExecutor;
}

struct BackendAgentCommandClientConfig
{
    std::string statePath;
    std::vector<std::string> commandTypes;
    vdrsuite::agent::IBackendAgentNativeProbeTransport* nativeProbeTransport = nullptr;
    vdrsuite::agent::IBackendAgentNativeTimerDeleteTransport* nativeTimerDeleteTransport = nullptr;
    vdrsuite::agent::IBackendAgentNativeTimerCreateTransport* nativeTimerCreateTransport = nullptr;
    vdrsuite::agent::IBackendAgentNativeTimerModifyTransport* nativeTimerModifyTransport = nullptr;
    vdrsuite::agent::ISuiteBridgeLegacyOsdInputTransport* legacyOsdInputTransport = nullptr;
    vdrsuite::agent::IBackendAgentRecordingCutTransport* recordingCutTransport =
        vdrsuite::agent::RecordingCutDefaultTransport;
    vdrsuite::mediatools::IMediaImportAgentExecutor* mediaImportExecutor = nullptr;
    vdrsuite::mediatools::IMediaShrinkAgentExecutor* mediaShrinkExecutor = nullptr;
    std::function<void(const std::string&)> performanceLog{};
};

struct BackendAgentCommandAvailabilitySnapshot
{
    std::vector<std::string> commandTypes;
    std::vector<vdrsuite::agent::BackendAgentLocalProviderFacts> localProviders;
};

struct BackendAgentCommandClientContext
{
    std::string agentId;
    std::string credentialSecret;
    std::string backendId;
    std::string agentInstanceId;
    std::uint64_t backendGeneration = 0;
};

bool reconcileBackendAgentCommandState(
    const BackendAgentCommandClientConfig& config,
    const BackendAgentCommandClientContext& context,
    IBackendAgentControlPlaneTransport& transport,
    std::string& reasonCode);

BackendAgentCommandAvailabilitySnapshot discoverBackendAgentCommandAvailability(
    const BackendAgentCommandClientConfig& config);

bool pollBackendAgentCommandWithAvailability(
    const BackendAgentCommandClientConfig& config,
    const BackendAgentCommandClientContext& context,
    IBackendAgentControlPlaneTransport& transport,
    const BackendAgentCommandAvailabilitySnapshot& availability,
    bool refreshCapabilities,
    std::string& reasonCode,
    bool* assignmentRead = nullptr);

bool pollBackendAgentCommand(
    const BackendAgentCommandClientConfig& config,
    const BackendAgentCommandClientContext& context,
    IBackendAgentControlPlaneTransport& transport,
    std::string& reasonCode);

void setBackendAgentNativeProbeTransport(
    vdrsuite::agent::IBackendAgentNativeProbeTransport* transport);

void setBackendAgentRecordingMarksModifyTransport(
    vdrsuite::agent::IBackendAgentRecordingMarksModifyTransport* transport);

inline void setBackendAgentRecordingCutTransport(
    vdrsuite::agent::IBackendAgentRecordingCutTransport* transport)
{
    vdrsuite::agent::RecordingCutDefaultTransport = transport;
}
