#pragma once

#include "BackendAgentRecordingCutTransport.h"
#include "SuiteBridgeSvdrpTransport.h"

namespace vdrsuite::agent
{

class SuiteBridgeRecordingCutTransport final :
    public IBackendAgentRecordingCutTransport
{
public:
    explicit SuiteBridgeRecordingCutTransport(
        SuiteBridgeSvdrpTransportConfig config = {});

    bool discoverProvider(
        BackendAgentLocalProviderFacts& facts,
        std::string& reasonCode) override;

    BackendAgentRecordingCutTransportReply startCut(
        const BackendAgentRecordingCutTransportRequest& request) override;
    BackendAgentRecordingCutTransportReply lookupOperation(
        const BackendAgentRecordingCutTransportRequest& request) override;

private:
    BackendAgentRecordingCutTransportReply send(
        const BackendAgentRecordingCutTransportRequest& request, bool lookupOnly);
    SuiteBridgeSvdrpTransport transport_;
};

}
