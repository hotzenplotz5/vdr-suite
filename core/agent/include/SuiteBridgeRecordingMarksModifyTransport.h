#pragma once

#include "BackendAgentRecordingMarksModifyTransport.h"
#include "SuiteBridgeSvdrpTransport.h"

namespace vdrsuite::agent
{

class SuiteBridgeRecordingMarksModifyTransport final :
    public IBackendAgentRecordingMarksModifyTransport
{
public:
    explicit SuiteBridgeRecordingMarksModifyTransport(
        SuiteBridgeSvdrpTransportConfig config = {});

    bool discoverProvider(
        BackendAgentLocalProviderFacts& facts,
        std::string& reasonCode) override;

    BackendAgentRecordingMarksModifyTransportReply modifyMarks(
        const BackendAgentRecordingMarksModifyTransportRequest& request) override;
    BackendAgentRecordingMarksModifyTransportReply lookupOperation(
        const BackendAgentRecordingMarksModifyTransportRequest& request) override;

private:
    BackendAgentRecordingMarksModifyTransportReply send(
        const BackendAgentRecordingMarksModifyTransportRequest& request, bool lookupOnly);
    SuiteBridgeSvdrpTransport transport_;
};

}
