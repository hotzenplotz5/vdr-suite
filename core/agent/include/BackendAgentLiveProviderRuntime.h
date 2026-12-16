#pragma once

#include "BackendAgentLiveProviderAuthority.h"
#include "SuiteBridgeLiveSourceTransport.h"

#include <string>

class BackendAgentCommandRepository;
class BackendAgentRepository;

namespace vdrsuite::agent
{

struct BackendAgentLiveProviderPreparation
{
    bool valid = false;
    std::string reasonCode;
    BackendAgentLiveProviderPin pin;
    BackendAgentLocalProviderFacts providerFacts;
    SuiteBridgeLiveOpenMode mode = SuiteBridgeLiveOpenMode::LocalView;
};

struct BackendAgentLiveProviderOpenResult
{
    bool opened = false;
    std::string reasonCode;
    std::string unixSocketPath;
};

enum class BackendAgentLiveProviderLiveness
{
    Current,
    Terminal,
    Indeterminate
};

struct BackendAgentLiveProviderStatus
{
    BackendAgentLiveProviderLiveness liveness =
        BackendAgentLiveProviderLiveness::Terminal;
    bool receiverAttached = false;
    std::string state;
    std::string reasonCode;
};

// Optional, request-local diagnostics; -1 means the phase was not reached.
struct BackendAgentLiveProviderTimings
{
    long long agentLookupMs = -1;
    long long cursorMs = -1;
    long long channelsMs = -1;
    long long discoveryMs = -1;
    long long ownershipMs = -1;
    long long authorityMs = -1;
};

class BackendAgentLiveProviderRuntime
{
public:
    BackendAgentLiveProviderRuntime(
        BackendAgentRepository& agentRepository,
        BackendAgentCommandRepository& commandRepository,
        ISuiteBridgeLiveSourceTransport& transport);

    BackendAgentLiveProviderPreparation prepare(
        const std::string& backendId,
        const std::string& channelId,
        SuiteBridgeLiveOpenMode mode = SuiteBridgeLiveOpenMode::LocalView) const;

    bool current(
        const BackendAgentLiveProviderPreparation& preparation,
        std::string& reasonCode,
        BackendAgentLiveProviderTimings* timings = nullptr) const;

    BackendAgentLiveProviderOpenResult open(
        const BackendAgentLiveProviderPreparation& preparation,
        const std::string& leaseId) const;

    BackendAgentLiveProviderStatus status(
        const BackendAgentLiveProviderPreparation& preparation,
        const std::string& leaseId) const;

    bool close(
        const BackendAgentLiveProviderPreparation& preparation,
        const std::string& leaseId,
        std::string& reasonCode) const;

private:
    bool discoverFacts(
        BackendAgentLocalProviderFacts& facts,
        std::string& reasonCode,
        BackendAgentLiveProviderLiveness* liveness = nullptr) const;

    BackendAgentLiveProviderLiveness currentLiveness(
        const BackendAgentLiveProviderPreparation& preparation,
        std::string& reasonCode,
        BackendAgentLiveProviderTimings* timings = nullptr) const;

    BackendAgentRepository& agentRepository_;
    BackendAgentCommandRepository& commandRepository_;
    ISuiteBridgeLiveSourceTransport& transport_;
    BackendAgentLiveProviderAuthority authority_;
};

}
