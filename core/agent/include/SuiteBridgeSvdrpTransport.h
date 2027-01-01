#pragma once

#include "BackendAgentNativeProbe.h"
#include "EpgsearchStockRule.h"
#include "ISuiteBridgeLocalTransport.h"
#include "ISuiteBridgeLegacyOsdInputTransport.h"
#include "ISuiteBridgeArtworkTransport.h"
#include "ISuiteBridgeEpgTypeSnapshotTransport.h"
#include "ISuiteBridgeHbbtvTransport.h"
#include "ISuiteBridgeMetadataTransport.h"
#include "ISuiteBridgeRecordingCutStateTransport.h"
#include "ISuiteBridgeRecordingMarksTransport.h"
#include "ISuiteBridgeRecordingMetadataTransport.h"
#include "ISuiteBridgeTeletextTransport.h"
#include "SuiteBridgeLiveSourceTransport.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <sstream>
#include <atomic>
#include <string>

namespace vdrsuite::agent
{

struct BackendAgentNativeTimerCreateTransportRequest;
struct BackendAgentNativeTimerCreateSpecification;
struct BackendAgentNativeTimerDeleteTransportRequest;
struct BackendAgentNativeTimerModifyTransportRequest;
struct BackendAgentRecordingMarksModifyTransportRequest;
struct BackendAgentRecordingCutTransportRequest;
enum class BackendAgentNativeTimerModifyKind;

struct SuiteBridgeSvdrpTransportConfig
{
    std::string host = "127.0.0.1";
    int port = 6419;
    std::chrono::milliseconds connectTimeout{1000};
    std::chrono::milliseconds ioTimeout{1000};
    std::chrono::milliseconds operationTimeout{3000};
};

class SuiteBridgeSvdrpTransport final :
    public ISuiteBridgeLocalTransport,
    public ::ISuiteBridgeArtworkTransport,
    public ::ISuiteBridgeEpgTypeSnapshotTransport,
    public ::ISuiteBridgeHbbtvTransport,
    public ::ISuiteBridgeMetadataTransport,
    public ::ISuiteBridgeRecordingCutStateTransport,
    public ::ISuiteBridgeRecordingMarksTransport,
    public ::ISuiteBridgeRecordingMetadataTransport,
    public ::ISuiteBridgeTeletextTransport,
    public IBackendAgentNativeProbeTransport,
    public ISuiteBridgeLiveSourceTransport,
    public ISuiteBridgeLegacyOsdInputTransport
{
public:
    static constexpr std::size_t MaximumGreetingBytes = 1024;
    static constexpr std::size_t MaximumReplyBytes = 131072;
    static constexpr std::size_t MaximumReplyLines = 64;

    explicit SuiteBridgeSvdrpTransport(
        SuiteBridgeSvdrpTransportConfig config = {});

    SuiteBridgeCommandReply execute(
        SuiteBridgeLocalCommand command) override;

    ::SuiteBridgeArtworkCommandReply requestArtwork(
        const std::string& channelId,
        const std::string& eventId) override;

    ::SuiteBridgeEpgTypeSnapshotTransportPage requestEpgTypeSnapshot(
        std::int64_t fromTime,
        std::int64_t untilTime,
        std::uint64_t offset,
        std::size_t limit) override;

    ::SuiteBridgeMetadataCommandReply requestMetadata(
        const std::string& channelId,
        const std::string& eventId) override;

    ::SuiteBridgeRecordingCutStateCommandReply requestRecordingCutState(
        const std::string& recordingKey) override;

    ::SuiteBridgeRecordingMarksCommandReply requestRecordingMarks(
        const std::string& recordingKey) override;

    ::SuiteBridgeRecordingMetadataCommandReply requestRecordingMetadata(
        const std::string& recordingKey) override;

    ::SuiteBridgeHbbtvCommandReply discoverHbbtv(
        const std::string& channelId) override;

    ::SuiteBridgeHbbtvCommandReply controlHbbtv(
        const ::SuiteBridgeHbbtvRuntimeRequest& request) override;

    ::SuiteBridgeHbbtvCommandReply readHbbtvPresentation(
        const ::SuiteBridgeHbbtvPresentationRequest& request) override;

    ::SuiteBridgeHbbtvCommandReply readHbbtvMedia(
        const ::SuiteBridgeHbbtvMediaRequest& request) override;

    ::SuiteBridgeTeletextCommandReply discoverTeletext() override;

    ::SuiteBridgeTeletextCommandReply requestTeletextPage(
        const ::SuiteBridgeTeletextPageRequest& request) override;

    bool legacyOsdInputAvailable() override;

    SuiteBridgeCommandReply executeLegacyOsdInput(
        const LegacyOsdInputCommand& request,
        const std::string& requestFingerprint) override
    {
        if (!legacyOsdInputCommandValid(request) ||
            !safeNativeToken(requestFingerprint))
        {
            return {SuiteBridgeTransportStatus::Failed, 0, {},
                "invalid typed Legacy OSD input request"};
        }
        std::ostringstream wire;
        wire << "PLUG suitebridge OSDINPUT 1 "
             << request.inputCommandId << ' '
             << requestFingerprint << ' '
             << request.backendGeneration << ' '
             << request.osdSurfaceId << ' '
             << request.osdEpoch << ' '
             << request.controllerLeaseId << ' '
             << request.controllerLeaseEpoch << ' '
             << request.leaseRevision << ' '
             << legacyOsdInputActionName(request.action) << ' '
             << request.deadline << "\r\n";
        return executeRequest(wire.str());
    }

    SuiteBridgeCommandReply discoverNativeProbe() override
    {
        return executeRequest("PLUG suitebridge NCAP 1\r\n");
    }

    SuiteBridgeCommandReply executeNativeProbe(
        const SuiteBridgeNativeProbeRequest& request) override
    {
        if (!safeNativeToken(request.commandId) ||
            !safeNativeToken(request.requestFingerprint) ||
            !safeNativeToken(request.operationId) ||
            !safeNativeToken(request.jobId) ||
            !safeNativeToken(request.attemptId) || request.claimEpoch == 0 ||
            !safeNativeToken(request.backendId) ||
            !safeNativeToken(request.agentId) ||
            !safeNativeToken(request.agentInstanceId) ||
            request.backendGeneration == 0 ||
            !safeNativeToken(request.pluginInstanceEpoch) ||
            !safeNativeToken(request.probeNonce))
        {
            return {SuiteBridgeTransportStatus::Failed, 0, {},
                "invalid typed native probe request"};
        }
        std::ostringstream wire;
        wire << "PLUG suitebridge NPROBE EXEC vdr-suite-native/1 "
             << "vdr.native.probe 1 "
             << request.commandId << ' ' << request.requestFingerprint << ' '
             << request.operationId << ' ' << request.jobId << ' '
             << request.attemptId << ' ' << request.claimEpoch << ' '
             << request.backendId << ' ' << request.agentId << ' '
             << request.agentInstanceId << ' ' << request.backendGeneration << ' '
             << request.pluginInstanceEpoch << " 1 " << request.probeNonce
             << "\r\n";
        return executeRequest(wire.str());
    }

    SuiteBridgeCommandReply readNativeProbe(
        const SuiteBridgeNativeProbeReadbackRequest& request) override
    {
        if (!safeNativeToken(request.commandId) ||
            !safeNativeToken(request.requestFingerprint) ||
            !safeNativeToken(request.pluginInstanceEpoch) ||
            request.nativeExecutionSequence == 0)
        {
            return {SuiteBridgeTransportStatus::Failed, 0, {},
                "invalid typed native probe readback request"};
        }
        std::ostringstream wire;
        wire << "PLUG suitebridge NPROBE READ 1 "
             << request.commandId << ' ' << request.requestFingerprint << ' '
             << request.pluginInstanceEpoch << ' '
             << request.nativeExecutionSequence << "\r\n";
        return executeRequest(wire.str());
    }

    SuiteBridgeCommandReply discoverLiveSource() override
    {
        return executeRequest("PLUG suitebridge NLCAP 1\r\n");
    }

    SuiteBridgeCommandReply openLiveSource(
        const SuiteBridgeLiveSourceOpenRequest& request) override
    {
        if (!safeNativeToken(request.leaseId) ||
            !safeNativeToken(request.channelId) ||
            !safeNativeToken(request.pluginInstanceEpoch))
        {
            return {SuiteBridgeTransportStatus::Failed, 0, {},
                "invalid typed live source open request"};
        }
        std::vector<std::string> fields{
            request.leaseId, request.channelId, request.pluginInstanceEpoch};
        if (request.mode == SuiteBridgeLiveOpenMode::Independent)
            fields.emplace_back("independent");
        else if (request.mode != SuiteBridgeLiveOpenMode::LocalView)
            return {SuiteBridgeTransportStatus::Failed, 0, {},
                "invalid typed live source mode"};
        return executeRequest("PLUG suitebridge NLIVE " +
            suiteBridgeLiveOpenOptions(fields) + "\r\n");
    }

    SuiteBridgeCommandReply closeLiveSource(
        const SuiteBridgeLiveSourceLeaseRequest& request) override
    {
        return executeLiveLeaseRequest("CLOSE", request);
    }

    SuiteBridgeCommandReply statusLiveSource(
        const SuiteBridgeLiveSourceLeaseRequest& request) override
    {
        return executeLiveLeaseRequest("STATUS", request);
    }

    // Native VAAPIVideo command; only fixed options or a native channel token.
    // No generic PLUG/SVDRP pass-through.
    SuiteBridgeCommandReply pictureInPicture(const std::string& option)
    {
        static const std::string verbs[] = {"on","off","up","down","corner","swap","show"};
        const bool verb = std::find(std::begin(verbs),std::end(verbs),option) != std::end(verbs);
        const bool number = !option.empty() && std::all_of(option.begin(),option.end(),
            [](char c){ return c >= '0' && c <= '9'; });
        if (!option.empty() && !verb &&
            (!safeNativeToken(option) || (!number && option.find('-') == std::string::npos)))
            return {SuiteBridgeTransportStatus::Failed, 0, {}, "invalid PiP option"};
        return executeRequest("PLUG vaapivideo PIP" +
            (option.empty() ? std::string{} : " " + option) + "\r\n");
    }

    // Standard epgsearch commands, independent of the SuiteBridge plugin.
    SuiteBridgeCommandReply readStockSearchTimer(const std::string& nativeId)
    {
        if (!EpgsearchStockRule::nativeIdValid(nativeId)) return {};
        return executeRequest("PLUG epgsearch LSTS " + nativeId + "\r\n");
    }

    SuiteBridgeCommandReply editStockSearchTimer(
        const std::string& nativeId, const std::string& settings)
    {
        if (!EpgsearchStockRule::parse(nativeId, settings) ||
            settings.size() > 8192U) return {};
        return executeRequest("PLUG epgsearch EDIS " + settings + "\r\n");
    }

    SuiteBridgeCommandReply toggleStockSearchTimer(
        const std::string& nativeId, bool active)
    {
        if (!EpgsearchStockRule::nativeIdValid(nativeId)) return {};
        return executeRequest("PLUG epgsearch MODS " + nativeId +
            (active ? " ON\r\n" : " OFF\r\n"));
    }

    SuiteBridgeCommandReply deleteStockSearchTimer(const std::string& nativeId)
    {
        if (!EpgsearchStockRule::nativeIdValid(nativeId)) return {};
        // No DELT: deleting a rule must not delete its recording timers.
        return executeRequest("PLUG epgsearch DELS " + nativeId + "\r\n");
    }

    SuiteBridgeCommandReply discoverNativeTimerCreateContract();
    // Read-only VDR-local Setup.MarginStart/Stop, scoped to this backend.
    SuiteBridgeCommandReply inspectNativeTimerMarginsContract();
    SuiteBridgeCommandReply inspectNativeTimerClockContract(
        std::int64_t start, std::int64_t stop);
    SuiteBridgeCommandReply inspectNativeTimerPreviewContract(
        const BackendAgentNativeTimerCreateSpecification& specification,
        const std::string& providerInstanceEpoch,
        std::int64_t start, std::int64_t stop);
    SuiteBridgeCommandReply executeNativeTimerCreateContract(
        const BackendAgentNativeTimerCreateTransportRequest& request);

    SuiteBridgeCommandReply discoverNativeTimerDeleteContract();
    SuiteBridgeCommandReply executeNativeTimerDeleteContract(
        const BackendAgentNativeTimerDeleteTransportRequest& request);

    SuiteBridgeCommandReply discoverNativeTimerModifyContract(
        BackendAgentNativeTimerModifyKind kind);
    SuiteBridgeCommandReply executeNativeTimerModifyContract(
        const BackendAgentNativeTimerModifyTransportRequest& request);

    SuiteBridgeCommandReply discoverRecordingMarksModifyContract();
    SuiteBridgeCommandReply executeRecordingMarksModifyContract(
        const BackendAgentRecordingMarksModifyTransportRequest& request, bool lookupOnly = false);

    SuiteBridgeCommandReply discoverRecordingCutContract();
    SuiteBridgeCommandReply executeRecordingCutContract(
        const BackendAgentRecordingCutTransportRequest& request, bool lookupOnly = false);

private:
    static bool safeNativeToken(const std::string& value)
    {
        return !value.empty() && value.size() <= 128 &&
            std::all_of(value.begin(), value.end(), [](unsigned char character) {
                return std::isalnum(character) != 0 || character == '-' ||
                    character == '_' || character == '.' || character == ':';
            });
    }

    SuiteBridgeCommandReply executeLiveLeaseRequest(
        const char* operation,
        const SuiteBridgeLiveSourceLeaseRequest& request)
    {
        if (operation == nullptr ||
            !safeNativeToken(request.leaseId) ||
            !safeNativeToken(request.pluginInstanceEpoch))
        {
            return {SuiteBridgeTransportStatus::Failed, 0, {},
                "invalid typed live source lease request"};
        }
        std::ostringstream wire;
        wire << "PLUG suitebridge NLIVE " << operation << " 1 "
             << request.leaseId << ' ' << request.pluginInstanceEpoch
             << "\r\n";
        return executeRequest(wire.str());
    }

    SuiteBridgeCommandReply executeRequest(
        const std::string& requestText);

    // Only the optional background-provider compatibility path shares the
    // missing-plugin retry state. Native commands and discovery remain independent.
    SuiteBridgeCommandReply executeProviderRequest(const std::string& requestText);
    // Low 3 bits: backoff exponent; upper bits: monotonic deadline in ms.
    std::atomic<std::uint64_t> providerRetryState_{0};
    SuiteBridgeSvdrpTransportConfig config_;
};

}
