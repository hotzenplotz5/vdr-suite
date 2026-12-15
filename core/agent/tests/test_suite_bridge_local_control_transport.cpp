#include "SuiteBridgeLocalControlTransport.h"
#include "../../../addons/music/include/MusicMutationApi.h"
#include "../../../addons/weather/include/WeatherApi.h"

#include <algorithm>
#include <atomic>
#include <cassert>
#include <cstdlib>
#include <chrono>
#include <condition_variable>
#include <utility>
#include <cstdio>
#include <ctime>
#include <mutex>
#include <string>
#include <sys/socket.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>
#include <vector>

using namespace vdrsuite::agent;
using namespace vdrsuite::agent::control;

namespace
{

class SlowCompatibilityTransport final :
    public ISuiteBridgeLiveSourceTransport
{
public:
    std::timed_mutex lane;
    std::atomic<int> statusCalls{0};
    int openCalls = 0;
    SuiteBridgeLiveOpenMode lastOpenMode = SuiteBridgeLiveOpenMode::LocalView;

    SuiteBridgeCommandReply discoverLiveSource() override
    {
        return {SuiteBridgeTransportStatus::Success, 250, "{}", {}};
    }

    SuiteBridgeCommandReply openLiveSource(
        const SuiteBridgeLiveSourceOpenRequest& request) override
    {
        ++openCalls;
        lastOpenMode = request.mode;
        return {SuiteBridgeTransportStatus::Success, 250, "{}", {}};
    }

    SuiteBridgeCommandReply closeLiveSource(
        const SuiteBridgeLiveSourceLeaseRequest&) override
    {
        return {SuiteBridgeTransportStatus::Success, 250, "{}", {}};
    }

    SuiteBridgeCommandReply statusLiveSource(
        const SuiteBridgeLiveSourceLeaseRequest&) override
    {
        ++statusCalls;
        std::lock_guard<std::timed_mutex> guard(lane);
        return {SuiteBridgeTransportStatus::Success, 250, "{}", {}};
    }
};

class NativeProbeCompatibility final :
    public IBackendAgentNativeProbeTransport
{
public:
    std::atomic<int> executeCalls{0};

    SuiteBridgeCommandReply discoverNativeProbe() override
    {
        return {SuiteBridgeTransportStatus::Success, 900, "{}", {}};
    }

    SuiteBridgeCommandReply executeNativeProbe(
        const SuiteBridgeNativeProbeRequest&) override
    {
        ++executeCalls;
        return {SuiteBridgeTransportStatus::Success, 900, "{}", {}};
    }

    SuiteBridgeCommandReply readNativeProbe(
        const SuiteBridgeNativeProbeReadbackRequest&) override
    {
        return {SuiteBridgeTransportStatus::Success, 900, "{}", {}};
    }
};

class NativeProbeTimeoutTransport final :
    public IBackendAgentNativeProbeTransport
{
public:
    SuiteBridgeCommandReply discoverNativeProbe() override
    {
        return {SuiteBridgeTransportStatus::Timeout, 0, {}, "timeout"};
    }

    SuiteBridgeCommandReply executeNativeProbe(
        const SuiteBridgeNativeProbeRequest&) override
    {
        return {SuiteBridgeTransportStatus::Timeout, 0, {}, "timeout"};
    }

    SuiteBridgeCommandReply readNativeProbe(
        const SuiteBridgeNativeProbeReadbackRequest&) override
    {
        return {SuiteBridgeTransportStatus::Timeout, 0, {}, "timeout"};
    }
};

class LocalCompatibility final : public ISuiteBridgeLocalTransport
{
public:
    std::atomic<int> calls{0};

    SuiteBridgeCommandReply execute(
        SuiteBridgeLocalCommand) override
    {
        ++calls;
        return {
            SuiteBridgeTransportStatus::Success,
            900,
            "{\"osd_schema\":1,\"active\":false}",
            {}};
    }
};

class OsdInputCompatibility final :
    public ISuiteBridgeLegacyOsdInputTransport
{
public:
    std::atomic<int> executeCalls{0};

    bool legacyOsdInputAvailable() override
    {
        return true;
    }

    SuiteBridgeCommandReply executeLegacyOsdInput(
        const LegacyOsdInputCommand&,
        const std::string&) override
    {
        ++executeCalls;
        return {SuiteBridgeTransportStatus::Success, 900, "{}", {}};
    }
};

class OsdInputTimeoutTransport final :
    public ISuiteBridgeLegacyOsdInputTransport
{
public:
    bool legacyOsdInputAvailable() override
    {
        return true;
    }

    SuiteBridgeCommandReply executeLegacyOsdInput(
        const LegacyOsdInputCommand&,
        const std::string&) override
    {
        return {SuiteBridgeTransportStatus::Timeout, 0, {}, "timeout"};
    }
};


class HbbtvCompatibility final : public ISuiteBridgeHbbtvTransport
{
public:
    std::atomic<int> runtimeCalls{0};

    SuiteBridgeHbbtvCommandReply discoverHbbtv(
        const std::string&) override
    {
        return {
            true,
            SuiteBridgeHbbtvTransportStatus::Success,
            250,
            "{}"};
    }

    SuiteBridgeHbbtvCommandReply controlHbbtv(
        const SuiteBridgeHbbtvRuntimeRequest&) override
    {
        ++runtimeCalls;
        return {
            true,
            SuiteBridgeHbbtvTransportStatus::Success,
            250,
            "{}"};
    }
};

class HbbtvTimeoutTransport final : public ISuiteBridgeHbbtvTransport
{
public:
    SuiteBridgeHbbtvCommandReply discoverHbbtv(
        const std::string&) override
    {
        return {
            false,
            SuiteBridgeHbbtvTransportStatus::Timeout,
            0,
            {}};
    }

    SuiteBridgeHbbtvCommandReply controlHbbtv(
        const SuiteBridgeHbbtvRuntimeRequest&) override
    {
        return {
            false,
            SuiteBridgeHbbtvTransportStatus::Timeout,
            0,
            {}};
    }
};


class TeletextCompatibility final : public ISuiteBridgeTeletextTransport
{
public:
    std::atomic<int> pageCalls{0};

    SuiteBridgeTeletextCommandReply discoverTeletext() override
    {
        return {
            true,
            SuiteBridgeTeletextTransportStatus::Success,
            250,
            "{}"};
    }

    SuiteBridgeTeletextCommandReply requestTeletextPage(
        const SuiteBridgeTeletextPageRequest&) override
    {
        ++pageCalls;
        return {
            true,
            SuiteBridgeTeletextTransportStatus::Success,
            250,
            "{}"};
    }
};

class TeletextTimeoutTransport final : public ISuiteBridgeTeletextTransport
{
public:
    SuiteBridgeTeletextCommandReply discoverTeletext() override
    {
        return {
            false,
            SuiteBridgeTeletextTransportStatus::Timeout,
            0,
            {}};
    }

    SuiteBridgeTeletextCommandReply requestTeletextPage(
        const SuiteBridgeTeletextPageRequest&) override
    {
        return {
            false,
            SuiteBridgeTeletextTransportStatus::Timeout,
            0,
            {}};
    }
};


class EpgTypeSnapshotCompatibility final :
    public ISuiteBridgeEpgTypeSnapshotTransport
{
public:
    std::atomic<int> calls{0};

    SuiteBridgeEpgTypeSnapshotTransportPage requestEpgTypeSnapshot(
        std::int64_t,
        std::int64_t,
        std::uint64_t,
        std::size_t) override
    {
        ++calls;
        SuiteBridgeEpgTypeSnapshotTransportPage page;
        page.transportSucceeded = true;
        page.transportStatus = SuiteBridgeReadTransportStatus::Success;
        page.payloadValid = true;
        page.replyCode = 250;
        page.nextOffset = 1;
        page.scanned = 1;
        page.done = true;
        return page;
    }
};

class EpgTypeSnapshotTimeoutTransport final :
    public ISuiteBridgeEpgTypeSnapshotTransport
{
public:
    SuiteBridgeEpgTypeSnapshotTransportPage requestEpgTypeSnapshot(
        std::int64_t,
        std::int64_t,
        std::uint64_t,
        std::size_t) override
    {
        SuiteBridgeEpgTypeSnapshotTransportPage page;
        page.transportStatus = SuiteBridgeReadTransportStatus::Timeout;
        return page;
    }
};


class RecordingMetadataCompatibility final :
    public ISuiteBridgeRecordingMetadataTransport
{
public:
    std::atomic<int> calls{0};

    SuiteBridgeRecordingMetadataCommandReply requestRecordingMetadata(
        const std::string&) override
    {
        ++calls;
        SuiteBridgeRecordingMetadataCommandReply reply;
        reply.transportSucceeded = true;
        reply.replyCode = 250;
        reply.payload = "{}";
        reply.transportStatus = SuiteBridgeReadTransportStatus::Success;
        return reply;
    }
};

class RecordingMetadataTimeoutTransport final :
    public ISuiteBridgeRecordingMetadataTransport
{
public:
    SuiteBridgeRecordingMetadataCommandReply requestRecordingMetadata(
        const std::string&) override
    {
        SuiteBridgeRecordingMetadataCommandReply reply;
        reply.transportStatus = SuiteBridgeReadTransportStatus::Timeout;
        return reply;
    }
};

void serveOperation(
    const std::string& path,
    Operation expectedOperation,
    int replyCode,
    std::string payload,
    std::size_t expectedNewlines = 0,
    const std::string& expectedPayload = {},
    const std::vector<std::string>& morePayloads = {},
    std::chrono::milliseconds responseDelay = std::chrono::milliseconds(0))
{
    const int listener =
        socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    assert(listener >= 0);

    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    std::copy(path.begin(), path.end(), address.sun_path);
    address.sun_path[path.size()] = '\0';
    unlink(path.c_str());

    assert(bind(
        listener,
        reinterpret_cast<const sockaddr*>(&address),
        sizeof(address)) == 0);
    assert(listen(listener, 4) == 0);

    const int client = accept(listener, nullptr, nullptr);
    assert(client >= 0);

    std::vector<std::uint8_t> bytes(MaximumRequestFrameBytes + 1);
    const ssize_t received =
        recv(client, bytes.data(), bytes.size(), MSG_TRUNC);
    assert(received > 0);
    bytes.resize(static_cast<std::size_t>(received));

    Request request;
    std::string reason;
    assert(decodeRequest(bytes, request, reason));
    assert(request.operation == expectedOperation);
    if (!expectedPayload.empty()) {
        // Typed Music frames are binary; a length or ID byte may be 0x0a.
        // Exact byte equality is stronger than the legacy line-count check.
        assert(request.payload == expectedPayload);
    } else {
        assert(std::count(
            request.payload.begin(),
            request.payload.end(),
            '\n') == static_cast<std::ptrdiff_t>(expectedNewlines));
    }

    Response response;
    response.result =
        replyCode == 555
        ? Result::StaleRejected
        : replyCode == 900
        ? Result::Success
        : Result::NativeRejected;
    response.requestId = request.requestId;
    response.replyCode = replyCode;
    response.payload = std::move(payload);
    if (responseDelay.count()>0) std::this_thread::sleep_for(responseDelay);

    assert(encodeResponse(response, bytes));
    assert(send(client, bytes.data(), bytes.size(), 0) ==
        static_cast<ssize_t>(bytes.size()));
    for (const auto &part:morePayloads) {
        response.payload=part;
        assert(encodeResponse(response,bytes));
        assert(send(client,bytes.data(),bytes.size(),0)==static_cast<ssize_t>(bytes.size()));
    }

    close(client);
    close(listener);
    unlink(path.c_str());
}

void waitForSocket(const std::string& path)
{
    while (access(path.c_str(), F_OK) != 0)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
}

void sendPresentationEventResponse(
    int fd,
    std::uint64_t requestId,
    const std::string& payload)
{
    Response response;
    response.result = Result::Success;
    response.requestId = requestId;
    response.replyCode = 900;
    response.payload = payload;
    std::vector<std::uint8_t> bytes;
    assert(encodeResponse(response, bytes));
    assert(send(fd, bytes.data(), bytes.size(), MSG_NOSIGNAL) ==
        static_cast<ssize_t>(bytes.size()));
}

void servePresentationEventStream(const std::string& path,
    Operation operation = Operation::HbbtvPresentationSubscribe,bool legacyMusic=false)
{
    const int listener = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    assert(listener >= 0);
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    std::copy(path.begin(), path.end(), address.sun_path);
    address.sun_path[path.size()] = '\0';
    unlink(path.c_str());
    assert(bind(listener, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0);
    assert(listen(listener, 4) == 0);

    for (int connection = 0; connection < 2; ++connection) {
        const int client = accept(listener, nullptr, nullptr);
        assert(client >= 0);
        std::vector<std::uint8_t> bytes(MaximumRequestFrameBytes + 1);
        const ssize_t received = recv(client, bytes.data(), bytes.size(), MSG_TRUNC);
        assert(received > 0);
        assert(static_cast<std::size_t>(received) <= bytes.size());
        bytes.resize(static_cast<std::size_t>(received));
        Request request;
        std::string reason;
        assert(decodeRequest(bytes, request, reason));
        assert(request.operation == operation);
        if(operation==Operation::MusicSubscribe&&legacyMusic&&connection==0) {
            assert(request.payload==MusicDetailedSubscription);
            Response rejected;rejected.requestId=request.requestId;rejected.result=Result::ProtocolMismatch;
            assert(encodeResponse(rejected,bytes));
            assert(send(client,bytes.data(),bytes.size(),MSG_NOSIGNAL)==static_cast<ssize_t>(bytes.size()));
            close(client);continue;
        }
        if(operation==Operation::MusicSubscribe&&!legacyMusic)assert(request.payload==MusicDetailedSubscription);
        else assert(request.payload.empty());

        if (operation == Operation::StatusSubscribe || operation == Operation::MusicSubscribe) {
            const char *hint = operation == Operation::MusicSubscribe ? MusicChangedHint : StatusChangedHint;
            sendPresentationEventResponse(client, request.requestId, hint);
            if (connection != 0) {
                sendPresentationEventResponse(client, request.requestId,
                    operation==Operation::MusicSubscribe&&!legacyMusic?MusicPlaybackChangedHint:hint);
                char byte = 0;
                (void)recv(client, &byte, sizeof(byte), 0);
            }
            close(client);
            continue;
        }

        if (connection == 0) {
            sendPresentationEventResponse(client, request.requestId, "session-a\n1");
            close(client);
            continue;
        }

        // Reconnect starts with the current revision; the duplicate is ignored.
        sendPresentationEventResponse(client, request.requestId, "session-a\n3");
        sendPresentationEventResponse(client, request.requestId, "session-a\n3");
        sendPresentationEventResponse(client, request.requestId, "session-a\n4");
        sendPresentationEventResponse(client, request.requestId, "session-b\n1");
        char byte = 0;
        (void)recv(client, &byte, sizeof(byte), 0);
        close(client);
    }

    close(listener);
    unlink(path.c_str());
}

LegacyOsdInputCommand validOsdInput()
{
    LegacyOsdInputCommand command;
    command.inputCommandId = "osd-command-1";
    command.legacyOsdSessionId = "session-1";
    command.sessionRevision = 1;
    command.viewerBindingId = "viewer-1";
    command.controllerLeaseId = "lease-1";
    command.controllerLeaseEpoch = 1;
    command.leaseRevision = 1;
    command.actorId = "actor-1";
    command.clientInstanceId = "client-1";
    command.backendId = "backend-1";
    command.backendGeneration = 1;
    command.osdSurfaceId = "primary-native-osd";
    command.osdEpoch = "0123456789abcdef0123456789abcdef";
    command.action = LegacyOsdInputAction::Down;
    command.deadline =
        static_cast<std::int64_t>(std::time(nullptr) + 2);
    command.correlationId = "correlation-1";
    return command;
}

} // namespace

int main()
{
    unsetenv("VDR_SUITE_CONTROL_SOCKET_PATH");
    assert(suiteBridgeControlSocketPathFromEnvironment() ==
           "/run/vdr/vdr-suite-control/control.sock");
    setenv("VDR_SUITE_CONTROL_SOCKET_PATH",
           "/run/mld/vdr-suite-control.sock", 1);
    assert(suiteBridgeControlSocketPathFromEnvironment() ==
           "/run/mld/vdr-suite-control.sock");
    SuiteBridgeLocalControlTransportConfig envControl;
    assert(envControl.socketPath == "/run/mld/vdr-suite-control.sock");
    for (const char* unsafe : {
             "/tmp/control.sock",
             "/run/../etc/control.sock",
             "/run//control.sock",
             "relative/control.sock",
             "/run/mld/control.sock/"})
    {
        setenv("VDR_SUITE_CONTROL_SOCKET_PATH", unsafe, 1);
        assert(suiteBridgeControlSocketPathFromEnvironment().empty());
    }
    setenv("VDR_SUITE_CONTROL_SOCKET_PATH", "", 1);
    assert(suiteBridgeControlSocketPathFromEnvironment() ==
           "/run/vdr/vdr-suite-control/control.sock");
    unsetenv("VDR_SUITE_CONTROL_SOCKET_PATH");

    const std::string livePath =
        "/tmp/vdr-suite-local-control-client-" +
        std::to_string(getpid()) + ".sock";

    std::thread liveServer([&] {
        serveOperation(
            livePath,
            Operation::LiveStatus,
            250,
            "{\"state\":\"streaming\"}",
            1);
    });
    waitForSocket(livePath);

    SlowCompatibilityTransport compatibility;
    SuiteBridgeLocalControlTransportConfig liveConfig;
    liveConfig.socketPath = livePath;
    liveConfig.connectTimeout = std::chrono::milliseconds(100);
    liveConfig.ioTimeout = std::chrono::milliseconds(200);
    liveConfig.operationTimeout = std::chrono::milliseconds(300);
    SuiteBridgeLocalControlTransport liveDedicated(liveConfig);
    SuiteBridgePrioritizedLiveTransport liveRouted(
        liveDedicated,
        compatibility);

    compatibility.lane.lock();
    SuiteBridgeLiveSourceLeaseRequest liveRequest{"lease-1", "epoch-1"};
    const auto started = std::chrono::steady_clock::now();
    const auto liveReply = liveRouted.statusLiveSource(liveRequest);
    const auto elapsed =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - started);
    compatibility.lane.unlock();

    assert(liveReply.transportSucceeded());
    assert(liveReply.replyCode == 250);
    assert(elapsed < std::chrono::milliseconds(150));
    assert(compatibility.statusCalls.load() == 0);
    liveServer.join();

    SuiteBridgeLocalControlTransportConfig missingConfig;
    missingConfig.socketPath = livePath + ".missing";
    SuiteBridgeLocalControlTransport missing(missingConfig);
    SuiteBridgePrioritizedLiveTransport liveFallback(
        missing,
        compatibility);
    assert(liveFallback.statusLiveSource(liveRequest).transportSucceeded());
    assert(compatibility.statusCalls.load() == 1);

    SuiteBridgeLiveSourceOpenRequest openRequest{"lease-1","channel-1","epoch-1"};
    {
        std::thread server([&] {
            serveOperation(livePath, Operation::LiveOpen, 250, "legacy",
                2, "lease-1\nchannel-1\nepoch-1");
        });
        waitForSocket(livePath);
        assert(liveRouted.openLiveSource(openRequest).replyCode == 250);
        server.join();
    }
    openRequest.mode = SuiteBridgeLiveOpenMode::Independent;
    {
        // Old local-control provider rejects the four-field request.
        // A native rejection must not trigger compatibility fallback.
        std::thread server([&] {
            serveOperation(livePath, Operation::LiveOpen, 501,
                "live_open_payload_invalid", 3, "lease-1\nchannel-1\nepoch-1\nindependent");
        });
        waitForSocket(livePath);
        assert(liveRouted.openLiveSource(openRequest).replyCode == 501);
        server.join();
        assert(compatibility.openCalls == 0);
    }
    assert(liveFallback.openLiveSource(openRequest).replyCode == 250);
    assert(compatibility.openCalls == 1);
    assert(compatibility.lastOpenMode == SuiteBridgeLiveOpenMode::Independent);

    // Production private transport, not just the EvidenceStore unit fixture.
    const std::string replayPath =
        "/tmp/vdr-suite-native-replay-" + std::to_string(getpid()) + ".sock";
    SuiteBridgeLocalControlTransportConfig replayConfig = liveConfig;
    replayConfig.socketPath = replayPath;
    SuiteBridgeLocalControlTransport replayTransport(replayConfig);
    native_replay::Observation replay{"device_test","default",
        "rec_0123456789abcdef0123456789abcdef","/video/private.rec","native_op",
        120,3600,1,2};
    auto unavailable = replayTransport.consumeNativeReplayEvidence(replay);
    assert(std::string(nativeReplayEvidenceFailure(unavailable))=="socket_unavailable");
    std::string replayWire;
    assert(native_replay::encode(replay,replayWire));
    {
        std::thread bridge([&] {
            serveOperation(replayPath, Operation::NativeReplayEvidence, 900,
                "native_replay_evidence_matched",8,replayWire);
        });
        waitForSocket(replayPath);
        const auto matched = replayTransport.consumeNativeReplayEvidence(replay);
        assert(nativeReplayEvidenceFailure(matched)==nullptr);
        bridge.join();
    }
    {
        std::thread bridge([&] {
            serveOperation(replayPath, Operation::NativeReplayEvidence, 555,
                "native_replay_evidence_unmatched",8,replayWire);
        });
        waitForSocket(replayPath);
        const auto rejected = replayTransport.consumeNativeReplayEvidence(replay);
        assert(std::string(nativeReplayEvidenceFailure(rejected))=="sample_unmatched");
        bridge.join();
    }
    assert(std::string(nativeReplayEvidenceFailure(
        {SuiteBridgeTransportStatus::Timeout,0,{},"private diagnostic"}))=="socket_timeout");
    assert(std::string(nativeReplayEvidenceFailure(
        {SuiteBridgeTransportStatus::Failed,0,{},"private diagnostic"}))=="socket_or_protocol_failed");
    assert(std::string(nativeReplayEvidenceFailure(
        {SuiteBridgeTransportStatus::Success,900,"private payload",{}}))=="unexpected_bridge_reply");

    {
        namespace addon=vdrsuite::weatheraddon;
        const std::string config=R"({"city":"Hamburg","latitude":53.5694,"longitude":10.0372,"updateInterval":30,"apiKeyConfigured":true,"refreshPending":false})";
        const std::string point=R"({"timeStamp":123,"temperature":-2.5,"apparentTemperature":-3e0,"minTemperature":-4,"maxTemperature":1,"summary":"Wolken","icon":"cloudy","precipitationAmount":0,"precipitationProbability":0.1,"precipitationType":"","humidity":0.8,"windSpeed":12,"windBearing":270,"visibility":null,"cloudCover":0.5,"pressure":1024,"sunrise":100,"sunset":200})";
        const std::string snapshot="{\"schema\":1,\"config\":"+config+
            ",\"currentIsForecast\":false,\"current\":"+point+",\"hourly\":[],\"daily\":[]}";
        addon::Snapshot parsed;
        assert(addon::decodeSnapshot(snapshot,parsed)&&parsed.config&&parsed.current);
        assert(parsed.current->temperature==-2.5 && !parsed.current->visibility);
        assert(parsed.config->apiKeyConfigured && parsed.config->city=="Hamburg");
        assert(!addon::decodeSnapshot(snapshot+"{}",parsed));
        assert(!addon::decodeSnapshot(R"({"schema":1,"config":null,"currentIsForecast":true,"current":null,"hourly":[],"daily":[]})",parsed));
        assert(!addon::decodeSnapshot(R"({"schema":1,"config":{"apiKey":"secret"},"currentIsForecast":false,"current":null,"hourly":[],"daily":[]})",parsed));
        const std::string legacy=R"({"schema":1,"config":null,"currentIsForecast":false,"current":null,"hourly":[],"daily":[]})";
        assert(addon::decodeSnapshot(legacy,parsed)&&!parsed.config&&!parsed.current);
        addon::ConfigReply update;
        assert(addon::decodeConfigReply("{\"schema\":1,\"result\":1,\"config\":"+config+"}",update));
        assert(update.result==addon::ConfigResult::Applied && update.config.apiKeyConfigured);
        assert(!addon::decodeConfigReply("{\"schema\":1,\"result\":1,\"config\":"+config+",\"apiKey\":\"secret\"}",update));
        const std::string weatherPath="/tmp/vdr-suite-weather-control-"+std::to_string(getpid())+".sock";
        SuiteBridgeLocalControlTransportConfig weatherConfig;weatherConfig.socketPath=weatherPath;
        SuiteBridgeLocalControlTransport transport(weatherConfig);
        addon::WeatherRuntime runtime("backend-weather",transport);
        assert(runtime.backendId()=="backend-weather");
        assert(runtime.snapshot().status==addon::ReadStatus::Unavailable);
        std::thread provider([&] {serveOperation(weatherPath,Operation::WeatherSnapshot,900,snapshot);});
        waitForSocket(weatherPath);
        const auto read=runtime.snapshot();
        assert(read.status==addon::ReadStatus::Ready&&read.snapshot&&read.snapshot->current&&
               read.snapshot->current->temperature==-2.5);
        provider.join();
        assert(runtime.snapshot().status==addon::ReadStatus::Ready); // burst reuse, no socket
        runtime.invalidateCache();
        assert(runtime.snapshot().status==addon::ReadStatus::Unavailable);
        addon::Request q;
        assert(addon::parseRequest("/api/v1/addons/weather/forecast?backendId=backend-weather",q));
        assert(!addon::parseRequest("/api/v1/addons/weather/forecast?backendId=backend-weather&backendId=other",q));
        unsigned reads=0;
        auto get=[&]{++reads;return read;};
        assert(addon::readApi(q,false,get).statusCode==200&&reads==0);
        const auto forecast=addon::readApi(q,true,get);
        assert(forecast.statusCode==200&&reads==1&&forecast.body.find("apiKeyConfigured")==std::string::npos);
        assert(addon::parseRequest("/api/v1/addons/weather/settings?backendId=backend-weather",q));
        assert(addon::readApi(q,true,get).body.find("\"apiKeyConfigured\":true")!=std::string::npos);
        vdrsuite::agent::weather::ConfigUpdate change;
        assert(addon::parseUpdate(R"({"location":null,"updateInterval":30,"apiKey":""})",change));
        assert(!change.replaceApiKey&&change.setInterval);
        assert(!addon::parseUpdate(R"({"location":null,"updateInterval":30,"apiKey":"bad&secret"})",change));
        assert(addon::parseUpdate(R"({"location":{"city":"Hamburg","latitude":53.5694,"longitude":10.0372},"updateInterval":null,"apiKey":"fixtureKey123"})",change));
        unsigned writes=0;
        auto apply=[&](const auto &u) {
            ++writes;assert(u.replaceApiKey&&u.apiKey=="fixtureKey123");
            return addon::UpdateRead{addon::ReadStatus::Ready,false,update};
        };
        assert(addon::updateApi(q,false,change,apply).statusCode==404&&writes==0);
        const auto applied=addon::updateApi(q,true,change,apply);
        assert(applied.statusCode==200&&writes==1&&applied.body.find("fixtureKey123")==std::string::npos);
    }

    const std::string musicPath =
        "/tmp/vdr-suite-music-control-" + std::to_string(getpid()) + ".sock";
    std::thread musicServer([&] {
        serveOperation(musicPath, Operation::MusicSnapshot, 900,
            "{\"schema\":1,\"flags\":0,\"playback\":null}");
    });
    waitForSocket(musicPath);
    SuiteBridgeLocalControlTransportConfig musicConfig;
    musicConfig.socketPath = musicPath;
    SuiteBridgeLocalControlTransport musicTransport(musicConfig);
    const auto music = musicTransport.readMusicSnapshot();
    assert(music.transportSucceeded() && music.replyCode == 900);
    assert(music.payload == "{\"schema\":1,\"flags\":0,\"playback\":null}");
    musicServer.join();

    {
        namespace addon=vdrsuite::musicaddon;
        const std::string snapshot=R"({"schema":1,"flags":2047,"playback":{"mode":2,"sequence":18446744073709551615,"queueRevision":8,"libraryRevision":3,"trackId":17,"positionMs":1500,"durationMs":-1,"selected":1,"count":8,"loop":1,"shuffle":0,"stream":0,"scan":2,"title":"B\u00f6rse \"live\"","artist":"Artist"}})";
        addon::Snapshot parsed;
        assert(addon::decodeSnapshot(snapshot,parsed));
        assert(parsed.supports(addon::LibraryEnabled|addon::AlbumArtworkId));
        assert(parsed.playback && parsed.playback->sequence==UINT64_MAX &&
               parsed.playback->trackId==17 && parsed.playback->durationMs==-1 &&
               parsed.playback->title=="Börse \"live\"" && parsed.playback->loop);
        assert(!addon::decodeSnapshot(snapshot+"{}",parsed));
        assert(!addon::decodeSnapshot("{\"schema\":1,\"flags\":1,\"playback\":null}",parsed));
        assert(!addon::decodeSnapshot("{\"schema\":1,\"flags\":0,\"playback\":null,\"filename\":\"secret\"}",parsed));
        assert(addon::decodeSnapshot("{\"schema\":1,\"flags\":0,\"playback\":null}",parsed) && !parsed.playback);
        // Actual socket composition, not a second fake provider implementation.
        addon::MusicRuntime runtime("backend-music",musicConfig);
        assert(runtime.backendId()=="backend-music" && runtime.hintRevision()==0);
        auto missingSnapshot=runtime.snapshot();
        assert(missingSnapshot.status==addon::SnapshotStatus::Unavailable && !missingSnapshot.snapshot);
        std::thread provider([&] { serveOperation(musicPath,Operation::MusicSnapshot,900,snapshot); });
        waitForSocket(musicPath);
        const auto read=runtime.snapshot();
        assert(read.status==addon::SnapshotStatus::Ready && read.snapshot &&
               read.snapshot->playback && read.snapshot->playback->trackId==17 && read.hintRevision==0);
        provider.join();
        assert(!runtime.snapshot().snapshot); // unavailable never becomes fresh stale data
        std::thread malformed([&] {
            serveOperation(musicPath,Operation::MusicSnapshot,900,"{\"schema\":2,\"flags\":0,\"playback\":null}");
        });
        waitForSocket(musicPath);
        const auto bad=runtime.snapshot();
        assert(bad.status==addon::SnapshotStatus::Failed && !bad.snapshot);
        malformed.join();

        addon::ReadRequest request;
        assert(addon::parseReadRequest("/api/v1/addons/music/capabilities?backendId=backend-music",request));
        assert(!addon::parseReadRequest("/api/v1/addons/music/capabilities?backendId=backend-music&backendId=other",request));
        assert(!addon::parseReadRequest("/api/v1/addons/music/playback?backendId=../secret",request));
        unsigned reads=0;
        auto get=[&] { ++reads; return read; };
        auto disabled=addon::readMusicApi(request,false,get);
        assert(disabled.statusCode==200 && reads==0 &&
               disabled.body.find("\"enabled\":false")!=std::string::npos);
        auto capabilities=addon::readMusicApi(request,true,get);
        assert(capabilities.statusCode==200 && reads==1 &&
               capabilities.body.find("\"albumArtworkId\":true")!=std::string::npos);
        assert(addon::parseReadRequest("/api/v1/addons/music/playback?backendId=backend-music",request));
        assert(addon::readMusicApi(request,false,get).statusCode==404 && reads==1);
        auto playback=addon::readMusicApi(request,true,get);
        assert(playback.statusCode==200 && reads==2 &&
               playback.body.find("\"sequence\":\"18446744073709551615\"")!=std::string::npos &&
               playback.body.find("\"trackId\":\"17\"")!=std::string::npos &&
               playback.body.find("\"positionAnchorMs\":1500")!=std::string::npos &&
               playback.body.find("filename")==std::string::npos);
        assert(addon::readMusicApi(request,true,[&] {return missingSnapshot;}).statusCode==503);
        assert(addon::readMusicApi(request,true,[&] {return bad;}).statusCode==503);
        namespace native=vdrsuite::agent::music;
        const std::string base="/api/v1/addons/music/";
        assert(addon::parseReadRequest(base+"tracks?backendId=backend-music&search=B%C3%B6rse+live&favorites=1&limit=2&offset=8",request));
        assert(request.query.search=="Börse live" && request.query.flags==2 &&
               request.query.limit==2 && request.query.offset==8);
        assert(!addon::parseReadRequest(base+"albums?backendId=backend-music&source=%2Fprivate",request));
        assert(!addon::parseReadRequest(base+"tracks?backendId=backend-music&album=Ambiguous",request));
        assert(!addon::parseReadRequest(base+"tracks?backendId=backend-music&search=%00",request));
        assert(!addon::parseReadRequest(base+"tracks?backendId=backend-music&limit=13",request));
        assert(!addon::parseReadRequest(base+"artists?backendId=backend-music&search=x",request));
        assert(!addon::parseReadRequest(base+"tracks?backendId=backend-music&offset=2147483648",request));
        assert(!addon::parseReadRequest(base+"tracks?backendId=backend-music&playlistId=9223372036854775808",request));
        assert(addon::parseReadRequest(base+"tracks?backendId=backend-music&playlistId=9223372036854775807",request));
        assert(request.query.playlistId==INT64_MAX);
        assert(addon::parseReadRequest(base+"albums?backendId=backend-music&artist=B%C3%B6rse&limit=2",request));
        auto q=request.query; q.flags=native::ArtworkId;
        native::Page page; page.kind=native::Albums; page.status=0; page.flags=16|64;
        native::Row album; album.id=17; album.title="Cover \"Album\"";
        album.source="/private/native/source"; album.albumArtist="Börse";
        album.count=12; album.flags=64;
        page.rows.push_back(album);
        std::string wire,response;
        assert(native::encodeQuery(q,wire)&&native::encodePage(page,response));
        std::thread catalogProvider([&] {
            serveOperation(musicPath,Operation::MusicCatalogQuery,900,response,0,wire);
        });
        waitForSocket(musicPath);
        auto catalog=[&](const native::Query& query,native::Page& result) {
            return runtime.catalog(query,result);
        };
        assert(addon::readMusicApi(request,false,get,catalog).statusCode==404);
        auto albums=addon::readMusicApi(request,true,get,catalog);
        assert(albums.statusCode==200 &&
               albums.body.find("\"trackCount\":12")!=std::string::npos &&
               albums.body.find("\"artworkTrackId\":\"17\"")!=std::string::npos &&
               albums.body.find("\"more\":true")!=std::string::npos &&
               albums.body.find("/private")==std::string::npos &&
               albums.body.find("\"albumId\":null")!=std::string::npos);
        catalogProvider.join();
        assert(addon::readMusicApi(request,true,get,catalog).statusCode==503);
        // Current provider: duplicate release names in distinct source
        // groups have distinct stable IDs, independent of cover selection.
        auto aliasRead=read;
        aliasRead.snapshot->flags|=addon::AlbumSourceAlias;
        auto getAlias=[&] { return aliasRead; };
        q.flags|=native::AlbumSourceAlias;
        page.flags|=native::AlbumSourceAlias;
        auto first=album;
        first.flags|=native::AlbumSourceAlias;
        first.source="0123456789abcdef0123456789abcdef";
        auto second=first;
        second.source="abcdef0123456789abcdef0123456789";
        second.id=23; second.count=4;
        page.rows={first,second};
        const auto firstId=addon::albumIdentity(first),secondId=addon::albumIdentity(second);
        assert(!firstId.empty() && firstId!=secondId);
        auto changedCover=first; changedCover.id=91;
        assert(addon::albumIdentity(changedCover)==firstId);
        auto truncated=first; truncated.flags=32;
        assert(addon::albumIdentity(truncated).empty());
        auto badAlias=first; badAlias.source="/private";
        assert(addon::albumIdentity(badAlias).empty());
        assert(native::encodeQuery(q,wire)&&native::encodePage(page,response));
        std::thread aliasProvider([&] {
            serveOperation(musicPath,Operation::MusicCatalogQuery,900,response,0,wire);
        });
        waitForSocket(musicPath);
        auto aliased=addon::readMusicApi(request,true,getAlias,catalog);
        assert(aliased.statusCode==200 && aliased.body.find(firstId)!=std::string::npos &&
               aliased.body.find(secondId)!=std::string::npos && aliased.body.find("/private")==std::string::npos);
        aliasProvider.join();
        // New provider capabilities use the existing typed socket transport.
        auto discoveryRead=aliasRead;
        discoveryRead.snapshot->flags|=addon::GroupGenre|addon::RandomAlbumSample;
        auto getDiscovery=[&] { return discoveryRead; };
        assert(!addon::parseReadRequest(base+"tracks?backendId=backend-music&sample=1",request));
        assert(!addon::parseReadRequest(base+"albums?backendId=backend-music&sample=1&offset=1",request));
        assert(addon::parseReadRequest(base+"albums?backendId=backend-music&sample=1&limit=2",request));
        assert(addon::readMusicApi(request,true,getAlias,catalog).statusCode==409);
        auto sampleQuery=request.query; sampleQuery.flags|=native::ArtworkId|native::AlbumSourceAlias;
        auto samplePage=page; samplePage.flags&=~16U;
        assert(native::encodeQuery(sampleQuery,wire)&&native::encodePage(samplePage,response));
        std::thread sampleProvider([&] {
            serveOperation(musicPath,Operation::MusicCatalogQuery,900,response,0,wire);
        });
        waitForSocket(musicPath);
        const auto sample=addon::readMusicApi(request,true,getDiscovery,catalog);
        assert(sample.statusCode==200 && sample.body.find(firstId)!=std::string::npos &&
               sample.body.find(secondId)!=std::string::npos && sample.body.find("\"more\":false")!=std::string::npos);
        sampleProvider.join();
        assert(addon::parseReadRequest(base+"artists?backendId=backend-music&genre=Jazz",request));
        assert(addon::readMusicApi(request,true,getAlias,catalog).statusCode==409);
        native::Page artistPage;artistPage.kind=native::Artists;artistPage.status=0;
        native::Row artistRow;artistRow.title="Artist";artistRow.count=2;artistPage.rows={artistRow};
        assert(native::encodeQuery(request.query,wire)&&native::encodePage(artistPage,response));
        std::thread artistProvider([&] {
            serveOperation(musicPath,Operation::MusicCatalogQuery,900,response,0,wire);
        });
        waitForSocket(musicPath);
        assert(addon::readMusicApi(request,true,getDiscovery,catalog).statusCode==200);
        artistProvider.join();
        assert(!addon::parseReadRequest(base+"history?backendId=backend-music&actorId=other",request));
        assert(!addon::parseReadRequest(base+"history?backendId=backend-music&limit=13",request));
        assert(addon::parseReadRequest(base+"history?backendId=backend-music&limit=1",request));
        discoveryRead.snapshot->flags|=addon::ExactTrackQuery|addon::TrackHistoryQuery;
        native::Query historyQuery;historyQuery.kind=native::TrackHistory;historyQuery.trackId=71;historyQuery.limit=1;
        native::Page historyPage;historyPage.kind=historyQuery.kind;historyPage.status=0;
        auto historyRow=first;historyRow.id=71;historyRow.album=first.title;historyRow.title="Heard title";
        historyRow.flags=native::AlbumSourceAlias;historyPage.rows={historyRow};
        assert(native::encodeQuery(historyQuery,wire)&&native::encodePage(historyPage,response));
        std::thread historyProvider([&] {
            serveOperation(musicPath,Operation::MusicCatalogQuery,900,response,0,wire);
        });
        waitForSocket(musicPath);
        auto historyIds=[](unsigned limit)->std::optional<std::vector<std::string>> {
            assert(limit==1);return std::vector<std::string>{"71"};
        };
        assert(addon::readMusicApi(request,false,getDiscovery,catalog,{},historyIds).statusCode==404);
        const auto historyResponse=addon::readMusicApi(request,true,getDiscovery,catalog,{},historyIds);
        assert(historyResponse.statusCode==200 && historyResponse.body.find(firstId)!=std::string::npos &&
               historyResponse.body.find("Heard title")!=std::string::npos &&
               historyResponse.body.find("\"playbackMode\":\"local\"")!=std::string::npos);
        historyProvider.join();
        assert(historyResponse.body.find("nativeMatchProof")==std::string::npos);
        assert(!addon::parseReadRequest(base+"history?backendId=backend-music&nativeMatchTrackId=0",request));
        assert(addon::parseReadRequest(base+"history?backendId=backend-music&limit=1&nativeMatchTrackId=71",request));
        unsigned sourceReads=0;
        auto nativeSource=historyRow;
        nativeSource.flags=native::LocalSource;nativeSource.source="/private/music";nativeSource.relativePath="album/song.flac";
        auto matchCatalog=[&](const native::Query &q,native::Page &out){
            if(q.kind==native::TrackHistory){out=historyPage;}
            else {assert(q.kind==native::TrackSource&&q.trackId==71);++sourceReads;
                out={};out.kind=q.kind;out.status=0;out.rows={nativeSource};}
            return vdrsuite::agent::SuiteBridgeCommandReply{vdrsuite::agent::SuiteBridgeTransportStatus::Success,900,{},{}};
        };
        const auto proof=addon::MusicNativeMatch(71,nativeSource.source,nativeSource.relativePath,
            nativeSource.title,nativeSource.artist,nativeSource.album,nativeSource.albumArtist);
        assert(proof.size()==32&&proof!=addon::MusicNativeMatch(72,nativeSource.source,nativeSource.relativePath,
            nativeSource.title,nativeSource.artist,nativeSource.album,nativeSource.albumArtist));
        assert(proof!=addon::MusicNativeMatch(71,nativeSource.source,"other/song.flac",
            nativeSource.title,nativeSource.artist,nativeSource.album,nativeSource.albumArtist));
        auto matched=addon::readMusicApi(request,true,getDiscovery,matchCatalog,{},historyIds);
        assert(matched.statusCode==200&&sourceReads==1&&matched.body.find(proof)!=std::string::npos&&
               matched.body.find("/private/music")==std::string::npos&&matched.body.find("album/song.flac")==std::string::npos);
        request.nativeMatchTrackId=72;
        auto other=addon::readMusicApi(request,true,getDiscovery,matchCatalog,{},historyIds);
        assert(other.statusCode==200&&sourceReads==1&&other.body.find("nativeMatchProof")==std::string::npos);
        addon::MutationRequest heard;
        assert(addon::parseMutationRequest(base+"session?backendId=backend-music",
               R"({"action":"heard","sessionId":"ms_0123456789abcdef0123456789abcdef"})",heard));
        assert(heard.endpoint==addon::MutationEndpoint::SessionHeard);
        assert(!addon::parseMutationRequest(base+"session?backendId=backend-music",
               R"({"action":"heard","sessionId":"ms_0123456789abcdef0123456789abcdef","trackId":"71"})",heard));
        const auto albumUri=base+"tracks?backendId=backend-music&albumId=";
        assert(!addon::parseReadRequest(albumUri+"17",request));
        assert(!addon::parseReadRequest(albumUri+firstId+"&albumId="+secondId,request));
        assert(!addon::parseReadRequest(albumUri+firstId+"&source=/private",request));
        assert(!addon::parseReadRequest(albumUri+"a1."+first.source+".00.",request));
        assert(!addon::parseReadRequest(base+"albums?backendId=backend-music&albumId="+firstId,request));
        assert(addon::parseReadRequest(albumUri+firstId+"&limit=1&offset=2",request));
        assert(request.query.source==first.source && request.query.album==first.title &&
               request.query.albumArtist==first.albumArtist && request.query.flags==(1U|native::AlbumSourceAlias) &&
               request.query.limit==1 && request.query.offset==2);
        assert(addon::readMusicApi(request,true,get,catalog).statusCode==409);
        native::Page exact; exact.kind=native::Tracks; exact.status=0;
        native::Row exactTrack; exactTrack.id=71; exactTrack.source="/private/native/source";
        exactTrack.title="Exact track"; exactTrack.album=first.title; exactTrack.albumArtist=first.albumArtist;
        exact.rows={exactTrack};
        assert(native::encodeQuery(request.query,wire)&&native::encodePage(exact,response));
        std::thread tracksProvider([&] {
            serveOperation(musicPath,Operation::MusicCatalogQuery,900,response,0,wire);
        });
        waitForSocket(musicPath);
        const auto exactPage=addon::readMusicApi(request,true,getAlias,catalog);
        assert(exactPage.statusCode==200 && exactPage.body.find("Exact track")!=std::string::npos &&
               exactPage.body.find("/private")==std::string::npos);
        tracksProvider.join();
        assert(addon::parseReadRequest(albumUri+secondId,request) && request.query.source==second.source);
        auto queueRead=aliasRead; queueRead.snapshot->flags|=addon::QueuePage;
        const auto queueUri=base+"queue?backendId=backend-music";
        assert(!addon::parseReadRequest(queueUri+"&search=x",request));
        assert(addon::parseReadRequest(queueUri+"&limit=1&offset=1",request));
        assert(addon::readMusicApi(request,true,get,catalog).statusCode==503);
        native::Page queue; queue.kind=native::Queue; queue.status=0; queue.total=3;
        queue.selected=1; queue.queueRevision=UINT64_MAX; queue.flags=16;
        native::Row queued; queued.id=71; queued.number=2; queued.title="Second";
        queue.rows={queued};
        assert(native::encodeQuery(request.query,wire)&&native::encodePage(queue,response));
        std::thread queueProvider([&] {
            serveOperation(musicPath,Operation::MusicCatalogQuery,900,response,0,wire);
        });
        waitForSocket(musicPath);
        const auto queuePage=addon::readMusicApi(request,true,[&] {return queueRead;},catalog);
        assert(queuePage.statusCode==200 &&
               queuePage.body.find("\"queueRevision\":\"18446744073709551615\"")!=std::string::npos &&
               queuePage.body.find("\"position\":2")!=std::string::npos &&
               queuePage.body.find("\"count\":3")!=std::string::npos &&
               queuePage.body.find("\"selected\":1")!=std::string::npos);
        queueProvider.join();
        queued.number=3; queue.rows={queued};
        assert(native::encodePage(queue,response));
        native::Page rejectedQueue;
        assert(!native::decodePage(response,request.query,rejectedQueue));
        auto lyricsRead=queueRead; lyricsRead.snapshot->flags|=addon::LyricsPage;
        const auto lyricsUri=base+"lyrics?backendId=backend-music";
        assert(!addon::parseReadRequest(lyricsUri,request));
        assert(!addon::parseReadRequest(lyricsUri+"&trackId=0",request));
        assert(!addon::parseReadRequest(lyricsUri+"&trackId=71&search=x",request));
        assert(addon::parseReadRequest(lyricsUri+"&trackId=71&limit=1&offset=1",request));
        assert(addon::readMusicApi(request,true,get,catalog).statusCode==503);
        native::Page lyrics; lyrics.kind=native::Lyrics; lyrics.status=0; lyrics.lyricsTrackId=71;
        lyrics.lyricsRevision=99; lyrics.lyricsState=1;
        assert(native::encodeQuery(request.query,wire)&&native::encodePage(lyrics,response));
        std::thread pendingLyrics([&] {
            serveOperation(musicPath,Operation::MusicCatalogQuery,900,response,0,wire);
        });
        waitForSocket(musicPath);
        auto lyricState=addon::readMusicApi(request,true,[&] {return lyricsRead;},catalog);
        assert(lyricState.statusCode==200 && lyricState.body.find("\"state\":\"pending\"")!=std::string::npos);
        pendingLyrics.join();
        lyrics.lyricsState=2; lyrics.lyricsKind=2; lyrics.lyricsOrigin=1; lyrics.total=3; lyrics.flags=16;
        lyrics.lines={{1200,"Fixture line"}};
        assert(native::encodePage(lyrics,response));
        std::thread completedLyrics([&] {
            serveOperation(musicPath,Operation::MusicCatalogQuery,900,response,0,wire);
        });
        waitForSocket(musicPath);
        lyricState=addon::readMusicApi(request,true,[&] {return lyricsRead;},catalog);
        assert(lyricState.statusCode==200 && lyricState.body.find("\"kind\":\"timed\"")!=std::string::npos &&
               lyricState.body.find("\"timeMs\":1200")!=std::string::npos &&
               lyricState.body.find("Fixture line")!=std::string::npos);
        completedLyrics.join();
        lyrics.lyricsTrackId=72;
        assert(native::encodePage(lyrics,response));
        assert(!native::decodePage(response,request.query,rejectedQueue));
        assert(addon::parseReadRequest(base+"tracks?backendId=backend-music",request));
        native::Page tracks; tracks.kind=native::Tracks; tracks.status=0; tracks.flags=32;
        native::Row track; track.id=INT64_MAX; track.title=std::string("Bad")+char(0xff);
        track.source="/private"; track.favorite=1; track.flags=32;
        tracks.rows.push_back(track);
        const auto projected=addon::read_detail::catalogJson(request,tracks);
        assert(vdrsuite::agent::osd_json::validUtf8(projected) &&
               projected.find("\"trackId\":\"9223372036854775807\"")!=std::string::npos &&
               projected.find("\"truncated\":true")!=std::string::npos &&
               projected.find("/private")==std::string::npos);
    }

    const std::string nativePath =
        "/tmp/vdr-suite-native-probe-control-" +
        std::to_string(getpid()) + ".sock";

    std::thread nativeServer([&] {
        serveOperation(
            nativePath,
            Operation::NativeProbeExecute,
            900,
            "{\"nativeOperation\":\"vdr.native.probe\"}",
            11);
    });
    waitForSocket(nativePath);

    SuiteBridgeLocalControlTransportConfig nativeConfig;
    nativeConfig.socketPath = nativePath;
    SuiteBridgeLocalControlTransport nativeDedicated(nativeConfig);
    NativeProbeCompatibility nativeCompatibility;
    SuiteBridgePrioritizedNativeProbeTransport nativeRouted(
        nativeDedicated,
        nativeCompatibility);

    SuiteBridgeNativeProbeRequest probe;
    probe.commandId = "command-1";
    probe.requestFingerprint = "fingerprint-1";
    probe.operationId = "operation-1";
    probe.jobId = "job-1";
    probe.attemptId = "attempt-1";
    probe.claimEpoch = 1;
    probe.backendId = "backend-1";
    probe.agentId = "agent-1";
    probe.agentInstanceId = "instance-1";
    probe.backendGeneration = 1;
    probe.pluginInstanceEpoch = "epoch-1";
    probe.probeNonce = "nonce-1";

    const auto probeReply = nativeRouted.executeNativeProbe(probe);
    assert(probeReply.transportSucceeded());
    assert(probeReply.replyCode == 900);
    assert(nativeCompatibility.executeCalls.load() == 0);
    nativeServer.join();

    SuiteBridgeLocalControlTransportConfig nativeMissingConfig;
    nativeMissingConfig.socketPath = nativePath + ".missing";
    SuiteBridgeLocalControlTransport nativeMissing(nativeMissingConfig);
    SuiteBridgePrioritizedNativeProbeTransport nativeFallback(
        nativeMissing,
        nativeCompatibility);
    assert(nativeFallback.executeNativeProbe(probe).transportSucceeded());
    assert(nativeCompatibility.executeCalls.load() == 1);

    NativeProbeTimeoutTransport nativeTimeout;
    SuiteBridgePrioritizedNativeProbeTransport nativeNoReplay(
        nativeTimeout,
        nativeCompatibility);
    assert(nativeNoReplay.executeNativeProbe(probe).transportStatus ==
        SuiteBridgeTransportStatus::Timeout);
    assert(nativeCompatibility.executeCalls.load() == 1);

    const std::string osdSnapshotPath =
        "/tmp/vdr-suite-osd-snapshot-control-" +
        std::to_string(getpid()) + ".sock";

    std::thread osdSnapshotServer([&] {
        serveOperation(
            osdSnapshotPath,
            Operation::OsdSnapshot,
            900,
            "{\"osd_schema\":1,\"active\":false}");
    });
    waitForSocket(osdSnapshotPath);

    SuiteBridgeLocalControlTransportConfig osdConfig;
    osdConfig.socketPath = osdSnapshotPath;
    SuiteBridgeLocalControlTransport osdDedicated(osdConfig);
    LocalCompatibility osdCompatibility;
    SuiteBridgePrioritizedLocalTransport osdRead(
        osdDedicated,
        osdCompatibility);

    const auto osdSnapshotReply =
        osdRead.execute(SuiteBridgeLocalCommand::OsdSnapshot);
    assert(osdSnapshotReply.transportSucceeded());
    assert(osdSnapshotReply.replyCode == 900);
    assert(osdCompatibility.calls.load() == 0);
    osdSnapshotServer.join();

    SuiteBridgeLocalControlTransportConfig osdMissingConfig;
    osdMissingConfig.socketPath = osdSnapshotPath + ".missing";
    SuiteBridgeLocalControlTransport osdMissing(osdMissingConfig);
    SuiteBridgePrioritizedLocalTransport osdReadFallback(
        osdMissing,
        osdCompatibility);
    assert(osdReadFallback.execute(
        SuiteBridgeLocalCommand::OsdSnapshot).transportSucceeded());
    assert(osdCompatibility.calls.load() == 1);

    // VPATH 1 is handled by the SVDRP transport, never the local socket.
    const auto videoDirectoryReply =
        osdMissing.execute(SuiteBridgeLocalCommand::VideoDirectory);
    assert(videoDirectoryReply.transportStatus ==
        SuiteBridgeTransportStatus::Unavailable);
    assert(videoDirectoryReply.replyCode == 0);
    assert(videoDirectoryReply.payload.empty());
    assert(videoDirectoryReply.diagnostic ==
        "video directory discovery requires SVDRP transport");

    const std::string osdInputPath =
        "/tmp/vdr-suite-osd-input-control-" +
        std::to_string(getpid()) + ".sock";

    std::thread osdInputServer([&] {
        serveOperation(
            osdInputPath,
            Operation::OsdInput,
            900,
            "{\"nativeOperation\":\"legacy-osd.input\"}",
            9);
    });
    waitForSocket(osdInputPath);

    SuiteBridgeLocalControlTransportConfig osdInputConfig;
    osdInputConfig.socketPath = osdInputPath;
    SuiteBridgeLocalControlTransport osdInputDedicated(osdInputConfig);
    OsdInputCompatibility osdInputCompatibility;
    SuiteBridgePrioritizedLegacyOsdInputTransport osdInputRouted(
        osdCompatibility,
        osdInputDedicated,
        osdInputCompatibility);

    const LegacyOsdInputCommand osdCommand = validOsdInput();
    const auto osdInputReply =
        osdInputRouted.executeLegacyOsdInput(
            osdCommand,
            "fingerprint-1");
    assert(osdInputReply.transportSucceeded());
    assert(osdInputReply.replyCode == 900);
    assert(osdInputCompatibility.executeCalls.load() == 0);
    osdInputServer.join();

    SuiteBridgeLocalControlTransportConfig osdInputMissingConfig;
    osdInputMissingConfig.socketPath = osdInputPath + ".missing";
    SuiteBridgeLocalControlTransport osdInputMissing(
        osdInputMissingConfig);
    SuiteBridgePrioritizedLegacyOsdInputTransport osdInputFallback(
        osdCompatibility,
        osdInputMissing,
        osdInputCompatibility);
    assert(osdInputFallback.executeLegacyOsdInput(
        osdCommand,
        "fingerprint-1").transportSucceeded());
    assert(osdInputCompatibility.executeCalls.load() == 1);

    OsdInputTimeoutTransport osdInputTimeout;
    SuiteBridgePrioritizedLegacyOsdInputTransport osdInputNoReplay(
        osdCompatibility,
        osdInputTimeout,
        osdInputCompatibility);
    assert(osdInputNoReplay.executeLegacyOsdInput(
        osdCommand,
        "fingerprint-1").transportStatus ==
        SuiteBridgeTransportStatus::Timeout);
    assert(osdInputCompatibility.executeCalls.load() == 1);


    const std::string hbbtvPath =
        "/tmp/vdr-suite-hbbtv-control-" +
        std::to_string(getpid()) + ".sock";

    std::thread hbbtvServer([&] {
        serveOperation(
            hbbtvPath,
            Operation::HbbtvRuntime,
            250,
            "{\"state\":\"active\"}");
    });
    waitForSocket(hbbtvPath);

    SuiteBridgeLocalControlTransportConfig hbbtvConfig;
    hbbtvConfig.socketPath = hbbtvPath;
    SuiteBridgeLocalControlTransport hbbtvDedicated(hbbtvConfig);
    HbbtvCompatibility hbbtvCompatibility;
    SuiteBridgePrioritizedHbbtvTransport hbbtvRouted(
        hbbtvDedicated,
        hbbtvCompatibility);

    SuiteBridgeHbbtvRuntimeRequest hbbtvRequest;
    hbbtvRequest.operation = SuiteBridgeHbbtvRuntimeOperation::Status;
    hbbtvRequest.sessionId = "session-a";
    hbbtvRequest.channelId = "C-1-1051-10301";
    hbbtvRequest.applicationId = 1;
    hbbtvRequest.descriptorRevision = 2;

    const auto hbbtvReply = hbbtvRouted.controlHbbtv(hbbtvRequest);
    assert(hbbtvReply.transportSucceeded);
    assert(hbbtvReply.transportStatus ==
        SuiteBridgeHbbtvTransportStatus::Success);
    assert(hbbtvReply.replyCode == 250);
    assert(hbbtvCompatibility.runtimeCalls.load() == 0);
    hbbtvServer.join();

    SuiteBridgeLocalControlTransportConfig hbbtvMissingConfig;
    hbbtvMissingConfig.socketPath = hbbtvPath + ".missing";
    SuiteBridgeLocalControlTransport hbbtvMissing(hbbtvMissingConfig);
    SuiteBridgePrioritizedHbbtvTransport hbbtvFallback(
        hbbtvMissing,
        hbbtvCompatibility);
    assert(hbbtvFallback.controlHbbtv(hbbtvRequest).transportSucceeded);
    assert(hbbtvCompatibility.runtimeCalls.load() == 1);

    HbbtvTimeoutTransport hbbtvTimeout;
    SuiteBridgePrioritizedHbbtvTransport hbbtvNoReplay(
        hbbtvTimeout,
        hbbtvCompatibility);
    const auto hbbtvTimeoutReply =
        hbbtvNoReplay.controlHbbtv(hbbtvRequest);
    assert(!hbbtvTimeoutReply.transportSucceeded);
    assert(hbbtvTimeoutReply.transportStatus ==
        SuiteBridgeHbbtvTransportStatus::Timeout);
    assert(hbbtvCompatibility.runtimeCalls.load() == 1);

    SuiteBridgeHbbtvRuntimeRequest hbbtvInputRequest = hbbtvRequest;
    hbbtvInputRequest.operation = SuiteBridgeHbbtvRuntimeOperation::Input;
    hbbtvInputRequest.inputAction = SuiteBridgeHbbtvInputAction::Pause;

    HbbtvTimeoutTransport hbbtvInputDedicated;
    SuiteBridgePrioritizedHbbtvTransport hbbtvInputRouted(
        hbbtvInputDedicated,
        hbbtvCompatibility);
    const auto hbbtvInputReply =
        hbbtvInputRouted.controlHbbtv(hbbtvInputRequest);
    assert(hbbtvInputReply.transportSucceeded);
    assert(hbbtvInputReply.transportStatus ==
        SuiteBridgeHbbtvTransportStatus::Success);
    assert(hbbtvInputReply.replyCode == 250);
    assert(hbbtvCompatibility.runtimeCalls.load() == 2);

    const std::string hbbtvBatchPath =
        "/tmp/vdr-suite-hbbtv-batch-control-" +
        std::to_string(getpid()) + ".sock";
    std::string binaryBatch("HBP1", 4U);
    binaryBatch.append(53U, static_cast<char>(0));
    binaryBatch.append("qoi", 3U);
    std::thread hbbtvBatchServer([&] {
        serveOperation(
            hbbtvBatchPath, Operation::HbbtvPresentation, 250,
            binaryBatch, 0, "BATCH 2 session-a 9 0 98304");
    });
    waitForSocket(hbbtvBatchPath);
    SuiteBridgeLocalControlTransportConfig hbbtvBatchConfig;
    hbbtvBatchConfig.socketPath = hbbtvBatchPath;
    SuiteBridgeLocalControlTransport hbbtvBatchTransport(hbbtvBatchConfig);
    SuiteBridgeHbbtvPresentationRequest presentationRequest;
    presentationRequest.operation = SuiteBridgeHbbtvPresentationOperation::Chunk;
    presentationRequest.sessionId = "session-a";
    presentationRequest.frameRevision = 9;
    presentationRequest.offset = 0;
    const auto batchReply =
        hbbtvBatchTransport.readHbbtvPresentationBatch(presentationRequest, 98304);
    assert(batchReply.transportSucceeded && batchReply.replyCode == 250);
    assert(batchReply.payload == binaryBatch);
    hbbtvBatchServer.join();

    const std::string hbbtvOldPluginPath = hbbtvBatchPath + ".old";
    std::thread hbbtvOldPluginServer([&] {
        serveOperation(
            hbbtvOldPluginPath, Operation::HbbtvPresentation, 504,
            "hbbtv_presentation_operation_invalid", 0,
            "BATCH 2 session-a 9 0 98304");
    });
    waitForSocket(hbbtvOldPluginPath);
    SuiteBridgeLocalControlTransportConfig hbbtvOldPluginConfig;
    hbbtvOldPluginConfig.socketPath = hbbtvOldPluginPath;
    SuiteBridgeLocalControlTransport hbbtvOldPluginTransport(hbbtvOldPluginConfig);
    const auto unsupportedBatch =
        hbbtvOldPluginTransport.readHbbtvPresentationBatch(presentationRequest, 98304);
    assert(!unsupportedBatch.transportSucceeded);
    assert(unsupportedBatch.transportStatus == SuiteBridgeHbbtvTransportStatus::Unavailable);
    hbbtvOldPluginServer.join();


    const std::string teletextPath =
        "/tmp/vdr-suite-teletext-control-" +
        std::to_string(getpid()) + ".sock";

    std::thread teletextServer([&] {
        serveOperation(
            teletextPath,
            Operation::TeletextPage,
            250,
            "{\"result\":\"ok\"}");
    });
    waitForSocket(teletextPath);

    SuiteBridgeLocalControlTransportConfig teletextConfig;
    teletextConfig.socketPath = teletextPath;
    SuiteBridgeLocalControlTransport teletextDedicated(teletextConfig);
    TeletextCompatibility teletextCompatibility;
    SuiteBridgePrioritizedTeletextTransport teletextRouted(
        teletextDedicated,
        teletextCompatibility);

    SuiteBridgeTeletextPageRequest teletextRequest;
    teletextRequest.channelId = "C-1-1051-10301";
    teletextRequest.pageNumber = 100;
    teletextRequest.automaticSubpage = true;

    const auto teletextReply =
        teletextRouted.requestTeletextPage(teletextRequest);
    assert(teletextReply.transportSucceeded);
    assert(teletextReply.transportStatus ==
        SuiteBridgeTeletextTransportStatus::Success);
    assert(teletextCompatibility.pageCalls.load() == 0);
    teletextServer.join();

    SuiteBridgeLocalControlTransportConfig teletextMissingConfig;
    teletextMissingConfig.socketPath = teletextPath + ".missing";
    SuiteBridgeLocalControlTransport teletextMissing(
        teletextMissingConfig);
    SuiteBridgePrioritizedTeletextTransport teletextFallback(
        teletextMissing,
        teletextCompatibility);
    assert(teletextFallback.requestTeletextPage(
        teletextRequest).transportSucceeded);
    assert(teletextCompatibility.pageCalls.load() == 1);

    TeletextTimeoutTransport teletextTimeout;
    SuiteBridgePrioritizedTeletextTransport teletextNoReplay(
        teletextTimeout,
        teletextCompatibility);
    const auto teletextTimeoutReply =
        teletextNoReplay.requestTeletextPage(teletextRequest);
    assert(!teletextTimeoutReply.transportSucceeded);
    assert(teletextTimeoutReply.transportStatus ==
        SuiteBridgeTeletextTransportStatus::Timeout);
    assert(teletextCompatibility.pageCalls.load() == 1);


    const std::string epgTypeSnapshotPath =
        "/tmp/vdr-suite-epg-type-control-" +
        std::to_string(getpid()) + ".sock";

    std::thread epgTypeSnapshotServer([&] {
        serveOperation(
            epgTypeSnapshotPath,
            Operation::EpgTypeSnapshot,
            250,
            "1|1|1|1|C-1-1051-10301,42,100,200,S");
    });
    waitForSocket(epgTypeSnapshotPath);

    SuiteBridgeLocalControlTransportConfig epgTypeSnapshotConfig;
    epgTypeSnapshotConfig.socketPath = epgTypeSnapshotPath;
    SuiteBridgeLocalControlTransport epgTypeSnapshotDedicated(
        epgTypeSnapshotConfig);
    EpgTypeSnapshotCompatibility epgTypeSnapshotCompatibility;
    SuiteBridgePrioritizedEpgTypeSnapshotTransport epgTypeSnapshotRouted(
        epgTypeSnapshotDedicated,
        epgTypeSnapshotCompatibility);

    const auto epgTypeSnapshotReply =
        epgTypeSnapshotRouted.requestEpgTypeSnapshot(50, 250, 0, 64);
    assert(epgTypeSnapshotReply.transportSucceeded);
    assert(epgTypeSnapshotReply.transportStatus ==
        SuiteBridgeReadTransportStatus::Success);
    assert(epgTypeSnapshotReply.payloadValid);
    assert(epgTypeSnapshotReply.replyCode == 250);
    assert(epgTypeSnapshotReply.nextOffset == 1);
    assert(epgTypeSnapshotReply.scanned == 1);
    assert(epgTypeSnapshotReply.done);
    assert(epgTypeSnapshotReply.items.size() == 1);
    assert(epgTypeSnapshotReply.items[0].mediaType ==
        EpgScraperMediaType::Series);
    assert(epgTypeSnapshotCompatibility.calls.load() == 0);
    epgTypeSnapshotServer.join();

    SuiteBridgeLocalControlTransportConfig epgTypeSnapshotMissingConfig;
    epgTypeSnapshotMissingConfig.socketPath =
        epgTypeSnapshotPath + ".missing";
    SuiteBridgeLocalControlTransport epgTypeSnapshotMissing(
        epgTypeSnapshotMissingConfig);
    SuiteBridgePrioritizedEpgTypeSnapshotTransport epgTypeSnapshotFallback(
        epgTypeSnapshotMissing,
        epgTypeSnapshotCompatibility);
    const auto epgTypeSnapshotFallbackReply =
        epgTypeSnapshotFallback.requestEpgTypeSnapshot(50, 250, 0, 64);
    assert(epgTypeSnapshotFallbackReply.transportSucceeded);
    assert(epgTypeSnapshotCompatibility.calls.load() == 1);

    EpgTypeSnapshotTimeoutTransport epgTypeSnapshotTimeout;
    SuiteBridgePrioritizedEpgTypeSnapshotTransport epgTypeSnapshotNoReplay(
        epgTypeSnapshotTimeout,
        epgTypeSnapshotCompatibility);
    const auto epgTypeSnapshotTimeoutReply =
        epgTypeSnapshotNoReplay.requestEpgTypeSnapshot(50, 250, 0, 64);
    assert(!epgTypeSnapshotTimeoutReply.transportSucceeded);
    assert(epgTypeSnapshotTimeoutReply.transportStatus ==
        SuiteBridgeReadTransportStatus::Timeout);
    assert(epgTypeSnapshotCompatibility.calls.load() == 1);


    const std::string recordingMetadataPath =
        "/tmp/vdr-suite-recording-metadata-control-" +
        std::to_string(getpid()) + ".sock";

    std::thread recordingMetadataServer([&] {
        serveOperation(
            recordingMetadataPath,
            Operation::RecordingMetadata,
            250,
            "{\"found\":true}");
    });
    waitForSocket(recordingMetadataPath);

    SuiteBridgeLocalControlTransportConfig recordingMetadataConfig;
    recordingMetadataConfig.socketPath = recordingMetadataPath;
    SuiteBridgeLocalControlTransport recordingMetadataDedicated(
        recordingMetadataConfig);
    RecordingMetadataCompatibility recordingMetadataCompatibility;
    SuiteBridgePrioritizedRecordingMetadataTransport
        recordingMetadataRouted(
            recordingMetadataDedicated,
            recordingMetadataCompatibility);

    const std::string recordingKey =
        "0123456789abcdef0123456789abcdef";
    const auto recordingMetadataReply =
        recordingMetadataRouted.requestRecordingMetadata(recordingKey);
    assert(recordingMetadataReply.transportSucceeded);
    assert(recordingMetadataReply.transportStatus ==
        SuiteBridgeReadTransportStatus::Success);
    assert(recordingMetadataCompatibility.calls.load() == 0);
    recordingMetadataServer.join();

    const auto invalidLegacyWidth =
        recordingMetadataDedicated.requestRecordingMetadata(
            "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
    assert(!invalidLegacyWidth.transportSucceeded);

    SuiteBridgeLocalControlTransportConfig recordingMetadataMissingConfig;
    recordingMetadataMissingConfig.socketPath =
        recordingMetadataPath + ".missing";
    SuiteBridgeLocalControlTransport recordingMetadataMissing(
        recordingMetadataMissingConfig);
    SuiteBridgePrioritizedRecordingMetadataTransport
        recordingMetadataFallback(
            recordingMetadataMissing,
            recordingMetadataCompatibility);
    assert(recordingMetadataFallback.requestRecordingMetadata(
        recordingKey).transportSucceeded);
    assert(recordingMetadataCompatibility.calls.load() == 1);

    const std::string hbbtvEventPath =
        "/tmp/vdr-suite-hbbtv-presentation-events-" +
        std::to_string(getpid()) + ".sock";
    std::thread hbbtvEventServer([&] {
        servePresentationEventStream(hbbtvEventPath);
    });
    waitForSocket(hbbtvEventPath);

    SuiteBridgeLocalControlTransportConfig hbbtvEventConfig;
    hbbtvEventConfig.socketPath = hbbtvEventPath;
    hbbtvEventConfig.connectTimeout = std::chrono::milliseconds(100);
    hbbtvEventConfig.ioTimeout = std::chrono::milliseconds(200);
    hbbtvEventConfig.operationTimeout = std::chrono::milliseconds(300);
    SuiteBridgeLocalControlTransport hbbtvEventTransport(hbbtvEventConfig);

    std::mutex hbbtvEventMutex;
    std::condition_variable hbbtvEventChanged;
    std::vector<std::pair<std::string, std::uint64_t>> hbbtvEvents;
    assert(hbbtvEventTransport.startHbbtvPresentationEvents(
        [&](const std::string& sessionId, std::uint64_t revision) {
            std::lock_guard<std::mutex> guard(hbbtvEventMutex);
            hbbtvEvents.emplace_back(sessionId, revision);
            hbbtvEventChanged.notify_all();
        }));

    {
        std::unique_lock<std::mutex> lock(hbbtvEventMutex);
        assert(hbbtvEventChanged.wait_for(
            lock,
            std::chrono::seconds(3),
            [&] { return hbbtvEvents.size() >= 4; }));
    }

    assert((hbbtvEvents == std::vector<std::pair<std::string, std::uint64_t>>{
        {"session-a", 1},
        {"session-a", 3},
        {"session-a", 4},
        {"session-b", 1}}));
    hbbtvEventTransport.stopHbbtvPresentationEvents();
    hbbtvEventServer.join();

    const std::string statusPath = hbbtvEventPath + "-status";
    std::thread statusServer([&] {
        servePresentationEventStream(statusPath, Operation::StatusSubscribe);
    });
    waitForSocket(statusPath);
    hbbtvEventConfig.socketPath = statusPath;
    SuiteBridgeLocalControlTransport statusTransport(hbbtvEventConfig);
    int statusHints = 0;
    assert(statusTransport.startStatusEvents([&] {
        std::lock_guard<std::mutex> lock(hbbtvEventMutex);
        ++statusHints;
        hbbtvEventChanged.notify_all();
    }));
    {
        std::unique_lock<std::mutex> lock(hbbtvEventMutex);
        assert(hbbtvEventChanged.wait_for(lock, std::chrono::seconds(3),
            [&] { return statusHints >= 3; }));
    }
    statusTransport.stopStatusEvents();
    statusServer.join();
    assert(statusHints == 3);

    {
        namespace catalog = vdrsuite::agent::music;
        const std::string catalogPath = hbbtvEventPath + "-catalog";
        catalog::Query query;
        query.kind=catalog::Albums; query.flags=catalog::ArtworkId; query.artist="Artist";
        std::string request, response;
        assert(catalog::encodeQuery(query,request));
        catalog::Page expected; expected.kind=query.kind; expected.status=0;
        catalog::Row album; album.id=8; album.count=12; album.title="Album";
        expected.rows.push_back(album);
        assert(catalog::encodePage(expected,response));
        std::thread catalogServer([&] {
            serveOperation(catalogPath,Operation::MusicCatalogQuery,900,response,0,request);
        });
        waitForSocket(catalogPath);
        hbbtvEventConfig.socketPath=catalogPath;
        SuiteBridgeLocalControlTransport transport(hbbtvEventConfig);
        catalog::Page received;
        const auto reply=transport.queryMusicCatalog(query,received);
        assert(reply.transportSucceeded() && reply.replyCode==900);
        assert(received.rows.size()==1 && received.rows[0].count==12 && received.rows[0].id==8);
        catalogServer.join();
        query={}; query.kind=catalog::TrackSource; query.trackId=17; query.limit=1;
        assert(catalog::encodeQuery(query,request));
        expected={}; expected.kind=query.kind; expected.status=0;
        catalog::Row track; track.id=17; track.flags=catalog::LocalSource;
        track.source="/srv/music"; track.relativePath="album/track.flac";
        expected.rows.push_back(track);
        assert(catalog::encodePage(expected,response));
        auto wrong=query; wrong.trackId=18;
        assert(!catalog::decodePage(response,wrong,received));
        expected.rows[0].relativePath="../outside.flac";
        std::string invalid; assert(!catalog::encodePage(expected,invalid));
        query.source="/arbitrary"; assert(!catalog::encodeQuery(query,invalid)); query.source.clear();
        std::thread sourceServer([&] {
            serveOperation(catalogPath,Operation::MusicCatalogQuery,900,response,0,request);
        });
        waitForSocket(catalogPath);
        const auto sourceReply=transport.queryMusicCatalog(query,received);
        assert(sourceReply.transportSucceeded() && sourceReply.replyCode==900);
        assert(received.rows.size()==1 && received.rows[0].relativePath=="album/track.flac");
        sourceServer.join();
        query.kind=catalog::TrackAudio;
        expected.kind=query.kind; expected.rows={track};
        auto &gain=expected.rows[0];
        gain.flags|=catalog::TrackGain|catalog::TrackPeak|catalog::AlbumGain|catalog::AlbumPeak;
        gain.disc=-6250;gain.number=0;gain.durationMs=750000;gain.count=1250000;
        assert(catalog::encodeQuery(query,request)&&catalog::encodePage(expected,response));
        assert(catalog::decodePage(response,query,received) && received.rows[0].disc==-6250);
        gain.disc=-60001;assert(!catalog::encodePage(expected,invalid));gain.disc=-6250;
        gain.flags&=~catalog::TrackPeak;assert(!catalog::encodePage(expected,invalid));gain.flags|=catalog::TrackPeak;
        gain.durationMs=64000001;assert(!catalog::encodePage(expected,invalid));gain.durationMs=750000;
        std::thread gainServer([&] {
            serveOperation(catalogPath,Operation::MusicCatalogQuery,900,response,0,request);
        });
        waitForSocket(catalogPath);
        const auto gainReply=transport.queryMusicCatalog(query,received);
        assert(gainReply.transportSucceeded() && gainReply.replyCode==900);
        assert(received.rows.size()==1 && received.rows[0].number==0 && received.rows[0].count==1250000);
        gainServer.join();
        query.kind=catalog::TrackHistory;expected={};expected.kind=query.kind;expected.status=0;
        track={};track.id=17;track.title="Track";track.album="Sampler";track.albumArtist="Various Artists";
        track.source="0123456789abcdef0123456789abcdef";track.flags=catalog::AlbumSourceAlias;
        expected.rows={track};
        assert(catalog::encodeQuery(query,request)&&catalog::encodePage(expected,response));
        assert(catalog::decodePage(response,query,received) && received.rows[0].source==track.source);
        expected.rows[0].source="/private/music";assert(!catalog::encodePage(expected,invalid));
        expected.rows[0]=track;expected.rows[0].relativePath="private.flac";assert(!catalog::encodePage(expected,invalid));
        expected.rows[0]=track;expected.rows[0].flags|=catalog::LocalSource;assert(!catalog::encodePage(expected,invalid));
        std::thread historyServer([&] {
            serveOperation(catalogPath,Operation::MusicCatalogQuery,900,response,0,request);
        });
        waitForSocket(catalogPath);
        const auto historyReply=transport.queryMusicCatalog(query,received);
        assert(historyReply.transportSucceeded() && historyReply.replyCode==900);
        assert(received.rows.size()==1 && received.rows[0].source==track.source && received.rows[0].relativePath.empty());
        historyServer.join();
    }

    {
        namespace music = vdrsuite::agent::music;
        const std::string path = hbbtvEventPath + "-music-control";
        const music::Control request{music::Action::SetShuffle,1};
        std::string payload;
        assert(music::encodeControl(request,payload));
        std::thread provider([&] {
            serveOperation(path,Operation::MusicPlaybackControl,451,"1",0,payload);
        });
        waitForSocket(path);
        hbbtvEventConfig.socketPath=path;
        namespace addon=vdrsuite::musicaddon;
        addon::MusicRuntime runtime("default",hbbtvEventConfig);
        addon::MutationRequest api;
        const std::string uri="/api/v1/addons/music/control?backendId=default";
        assert(!addon::parseMutationRequest(uri,R"({"action":"next","action":"stop"})",api));
        assert(!addon::parseMutationRequest(uri,R"({"action":"seekRelative","seconds":0})",api));
        assert(!addon::parseMutationRequest(uri,R"({"action":"setShuffle","enabled":1})",api));
        assert(!addon::parseMutationRequest(uri,R"({"action":"next","backendId":"other"})",api));
        assert(!addon::parseMutationRequest(uri+"&backendId=other",R"({"action":"next"})",api));
        assert(addon::parseMutationRequest(uri,R"({"enabled":true,"action":"setShuffle"})",api));
        assert(addon::mutateMusicApi(api,false,&runtime).statusCode==404);
        assert(addon::mutateMusicApi(api,true,&runtime).statusCode==409);
        provider.join();
        assert(addon::mutateMusicApi(api,true,&runtime).body.find("music_outcome_unknown")!=std::string::npos);
        std::thread accepted([&] { serveOperation(path,Operation::MusicPlaybackControl,900,"0",0,payload); });
        waitForSocket(path);
        assert(addon::mutateMusicApi(api,true,&runtime).statusCode==202);
        accepted.join();
    }

    {
        namespace music = vdrsuite::agent::music;
        const std::string path = hbbtvEventPath + "-music-play";
        namespace addon=vdrsuite::musicaddon;
        music::Row album; album.source="0123456789abcdef0123456789abcdef";
        album.title="Same Album"; album.albumArtist=""; album.flags=music::AlbumSourceAlias;
        const std::string albumId=addon::albumIdentity(album);
        const music::Play request{music::PlayKind::AlbumAlias,true,0,album.source,album.title,album.albumArtist};
        std::string payload, response;
        assert(music::encodePlay(request,payload));
        assert(music::encodePlayResult({0,12},response));
        std::thread provider([&] {
            serveOperation(path,Operation::MusicCatalogPlay,900,response,0,payload);
        });
        waitForSocket(path);
        hbbtvEventConfig.socketPath=path;
        addon::MusicRuntime runtime("default",hbbtvEventConfig);
        addon::MutationRequest api;
        const std::string uri="/api/v1/addons/music/play?backendId=default";
        assert(!addon::parseMutationRequest(uri,R"({"kind":"album","albumId":"17","enqueue":false})",api));
        assert(!addon::parseMutationRequest(uri,R"({"kind":"track","trackId":17,"enqueue":false})",api));
        assert(addon::parseMutationRequest(uri,R"({"kind":"playlist","playlistId":"23","enqueue":true})",api));
        assert(addon::parseMutationRequest(uri,R"({"kind":"track","trackId":"9223372036854775807","enqueue":false})",api));
        assert(addon::parseMutationRequest(uri,"{\"kind\":\"album\",\"albumId\":\""+albumId+"\",\"enqueue\":true}",api));
        const auto queued=addon::mutateMusicApi(api,true,&runtime);
        assert(queued.statusCode==202 && queued.body.find("\"count\":12")!=std::string::npos &&
               queued.body.find("\"status\":\"queued\"")!=std::string::npos);
        provider.join();
    }

    {
        namespace music = vdrsuite::agent::music;
        const std::string path=hbbtvEventPath+"-music-artwork";
        std::string request;
        assert(music::encodeArtworkRequest(17,request));
        music::ArtworkResult expected{17,0,std::string("\x89PNG\r\n\x1a\n\0\0\0\x0dIHDR\0\0\2\0\0\0\2\0",24)};
        expected.png.resize(3*music::ArtworkChunkBytes+19,'x');
        expected.png[12345]='\0';
        std::vector<std::string> frames;
        for(std::size_t offset=0;offset<expected.png.size();offset+=music::ArtworkChunkBytes) {
            std::string part;
            assert(music::encodeArtworkChunk(expected,offset,part));
            frames.push_back(std::move(part));
        }
        for(bool truncated:{false,true}) {
            std::vector<std::string> more;
            if(!truncated) more.assign(frames.begin()+1,frames.end());
            std::thread provider([&] {
                // A cold native render can exceed the ordinary 300ms fixture deadline.
                serveOperation(path,Operation::MusicCatalogArtwork,900,frames.front(),0,request,more,
                    truncated?std::chrono::milliseconds(0):std::chrono::milliseconds(400));
            });
            waitForSocket(path);
            hbbtvEventConfig.socketPath=path;
            auto artworkConfig=hbbtvEventConfig;
            artworkConfig.musicArtworkTimeout=std::chrono::milliseconds(1500);
            namespace addon=vdrsuite::musicaddon;
            addon::MusicRuntime runtime("backend-music",artworkConfig);
            addon::ReadRequest api;
            const std::string uri="/api/v1/addons/music/artwork?backendId=backend-music";
            assert(!addon::parseReadRequest(uri,api));
            assert(!addon::parseReadRequest(uri+"&trackId=0",api));
            assert(!addon::parseReadRequest(uri+"&trackId=9223372036854775808",api));
            assert(!addon::parseReadRequest(uri+"&trackId=17&trackId=18",api));
            assert(!addon::parseReadRequest(uri+"&trackId=17&path=/private",api));
            assert(addon::parseReadRequest(uri+"&trackId=17",api));
            addon::SnapshotRead state;
            state.status=addon::SnapshotStatus::Ready;
            state.snapshot=addon::Snapshot{};
            state.snapshot->flags=addon::LibraryEnabled|addon::Artwork;
            unsigned reads=0;
            auto artwork=[&](std::int64_t id,music::ArtworkResult &image) {
                ++reads; return runtime.artwork(id,image);
            };
            auto snapshot=[&] { return state; };
            assert(addon::readMusicApi(api,false,snapshot,{},artwork).statusCode==404 && reads==0);
            const auto response=addon::readMusicApi(api,true,snapshot,{},artwork);
            assert(reads==1);
            if(truncated) assert(response.statusCode==503 && response.contentType=="application/json");
            else assert(response.statusCode==200 && response.contentType=="image/png" &&
                        response.body==expected.png && response.headers.at("Cache-Control")=="no-store");
            provider.join();
        }
    }

    {
        namespace music=vdrsuite::agent::music;
        const std::string path=hbbtvEventPath+"-music-edit";
        const music::Edit edit{music::EditKind::Favorite,true,17,0,{}};
        std::string payload;
        assert(music::encodeEdit(edit,payload));
        std::thread provider([&] {
            serveOperation(path,Operation::MusicCatalogEdit,900,"0",0,payload);
        });
        waitForSocket(path);
        hbbtvEventConfig.socketPath=path;
        namespace addon=vdrsuite::musicaddon;
        addon::MusicRuntime runtime("default",hbbtvEventConfig);
        addon::MutationRequest api;
        const std::string uri="/api/v1/addons/music/edit?backendId=default";
        assert(!addon::parseMutationRequest(uri,R"({"action":"deletePlaylist","playlistId":"0"})",api));
        assert(!addon::parseMutationRequest(uri,R"({"action":"createPlaylist","name":"Mix","trackId":"2"})",api));
        for(const std::string &body:{
            std::string(R"({"action":"createPlaylist","name":"Mix"})"),
            std::string(R"({"action":"appendTrack","trackId":"17","name":"Mix"})"),
            std::string(R"({"action":"renamePlaylist","playlistId":"2","name":"New"})"),
            std::string(R"({"action":"deletePlaylist","playlistId":"2"})"),
            std::string(R"({"action":"removeTrack","playlistId":"2","trackId":"17"})"),
            std::string(R"({"action":"moveUp","playlistId":"2","trackId":"17"})"),
            std::string(R"({"action":"moveDown","playlistId":"2","trackId":"17"})")})
            assert(addon::parseMutationRequest(uri,body,api));
        assert(addon::parseMutationRequest(uri,R"({"action":"setFavorite","trackId":"17","favorite":true})",api));
        const auto completed=addon::mutateMusicApi(api,true,&runtime);
        assert(completed.statusCode==200 && completed.body.find("\"status\":\"completed\"")!=std::string::npos);
        provider.join();
    }
    {
        namespace music=vdrsuite::agent::music;
        const std::string path=hbbtvEventPath+"-music-scan";
        std::string payload;
        assert(music::encodeScan(music::ScanAction::Full,payload));
        std::thread provider([&] {
            serveOperation(path,Operation::MusicCatalogScan,451,"3",0,payload);
        });
        waitForSocket(path);
        hbbtvEventConfig.socketPath=path;
        namespace addon=vdrsuite::musicaddon;
        addon::MusicRuntime runtime("default",hbbtvEventConfig);
        addon::MutationRequest api;
        const std::string uri="/api/v1/addons/music/scan?backendId=default";
        assert(!addon::parseMutationRequest(uri,R"({"action":"full","path":"/private"})",api));
        const std::string sessionUri="/api/v1/addons/music/session?backendId=default";
        assert(addon::parseMutationRequest(sessionUri,R"({"action":"create","trackId":"9223372036854775807"})",api));
        assert(api.endpoint==addon::MutationEndpoint::SessionCreate && api.sessionTrackId==INT64_MAX);
        assert(addon::parseMutationRequest(sessionUri,R"({"action":"stop","sessionId":"ms_fixture"})",api));
        assert(api.endpoint==addon::MutationEndpoint::SessionStop && api.sessionId=="ms_fixture");
        assert(!addon::parseMutationRequest(sessionUri,R"({"action":"create","trackId":"17","path":"/private"})",api));
        assert(!addon::parseMutationRequest(sessionUri,R"({"action":"create","trackId":"0"})",api));
        assert(!addon::parseMutationRequest(sessionUri,R"({"action":"stop","sessionId":"../outside"})",api));
        assert(addon::parseMutationRequest(uri,R"({"action":"cancel"})",api));
        assert(addon::parseMutationRequest(uri,R"({"action":"incremental"})",api));
        assert(addon::parseMutationRequest(uri,R"({"action":"full"})",api));
        const auto busy=addon::mutateMusicApi(api,true,&runtime);
        assert(busy.statusCode==503 && busy.body.find("music_native_busy")!=std::string::npos);
        provider.join();
    }

    const std::string musicEventPath = hbbtvEventPath + "-music";
    std::thread musicEventServer([&] {
        servePresentationEventStream(musicEventPath, Operation::MusicSubscribe);
    });
    waitForSocket(musicEventPath);
    hbbtvEventConfig.socketPath = musicEventPath;
    vdrsuite::musicaddon::MusicRuntime musicEvents("backend-music",hbbtvEventConfig);
    int musicHints = 0;
    assert(musicEvents.startEvents([&] {
        std::lock_guard<std::mutex> lock(hbbtvEventMutex);
        ++musicHints;
        hbbtvEventChanged.notify_all();
    }));
    {
        std::unique_lock<std::mutex> lock(hbbtvEventMutex);
        assert(hbbtvEventChanged.wait_for(lock, std::chrono::seconds(3),
            [&] { return musicHints >= 3; }));
    }
    musicEvents.stopEvents();
    musicEventServer.join();
    assert(musicHints == 3 && musicEvents.hintRevision()==3);
    assert(musicEvents.catalogHintRevision()==2);
    // New daemon to old bridge: explicit frame rejection downgrades once;
    // legacy hints remain conservative and the subscription stays live.
    std::thread legacyMusicServer([&]{
        servePresentationEventStream(musicEventPath,Operation::MusicSubscribe,true);
    });
    waitForSocket(musicEventPath);
    vdrsuite::musicaddon::MusicRuntime legacyMusicEvents("backend-music",hbbtvEventConfig);
    int legacyMusicHints=0;
    assert(legacyMusicEvents.startEvents([&]{
        std::lock_guard<std::mutex> lock(hbbtvEventMutex);
        ++legacyMusicHints;hbbtvEventChanged.notify_all();
    }));
    {
        std::unique_lock<std::mutex> lock(hbbtvEventMutex);
        assert(hbbtvEventChanged.wait_for(lock,std::chrono::seconds(3),[&]{return legacyMusicHints>=2;}));
    }
    legacyMusicEvents.stopEvents();legacyMusicServer.join();
    assert(legacyMusicHints==2&&legacyMusicEvents.catalogHintRevision()==2);

    RecordingMetadataTimeoutTransport recordingMetadataTimeout;
    SuiteBridgePrioritizedRecordingMetadataTransport
        recordingMetadataNoReplay(
            recordingMetadataTimeout,
            recordingMetadataCompatibility);
    const auto recordingMetadataTimeoutReply =
        recordingMetadataNoReplay.requestRecordingMetadata(recordingKey);
    assert(!recordingMetadataTimeoutReply.transportSucceeded);
    assert(recordingMetadataTimeoutReply.transportStatus ==
        SuiteBridgeReadTransportStatus::Timeout);
    assert(recordingMetadataCompatibility.calls.load() == 1);

    std::puts(
        "SuiteBridge local control transport Live/native/OSD/HbbTV/Teletext/provider/ETYPES tests passed");
    return 0;
}
