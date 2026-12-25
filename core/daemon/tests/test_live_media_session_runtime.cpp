#include "LiveMediaSessionController.h"
#include "BackendAgentCommandDelivery.h"
#include "BackendAgentLifecycle.h"
#include "BackendAgentLiveProviderRuntime.h"
#include "Database.h"
#include "LiveMediaSessionRuntime.h"
#include "HbbtvMediaSocketProbe.h"
#include "IptvLiveHttpInput.h"
#include "MediaSessionIssuanceService.h"
#include "MediaSessionRepository.h"
#include "SuiteBridgeLiveSourceTransport.h"

#include <algorithm>
#include <arpa/inet.h>
#include <atomic>
#include <cassert>
#include <cerrno>
#include <chrono>
#include <cctype>
#include <csignal>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <iostream>
#include <sstream>
#include <thread>
#include <string>
#include <sys/wait.h>
#include <netinet/in.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>
#include <pthread.h>
#include <unistd.h>
#include <vector>

namespace
{
constexpr const char* BackendId = "default";
constexpr const char* ChannelId = "S19.2E-1-1019-10301";

class FakeLiveTransport final : public vdrsuite::agent::ISuiteBridgeLiveSourceTransport
{
public:
    std::string epoch = "pie_1";
    bool reportIndependent = false;
    int openCount = 0;
    vdrsuite::agent::SuiteBridgeLiveOpenMode lastOpenMode =
        vdrsuite::agent::SuiteBridgeLiveOpenMode::LocalView;
    int closeCount = 0;
    int staleCloseCount = 0;
    int forcedOpenReplyCode = 250;
    std::string forcedOpenPayload;
    std::string socketPath = "/tmp/vdr-suite-live-runtime.sock";
    int discoverTimeoutsRemaining = 0;
    int discoverDelayMs = 0;
    int statusTimeoutsRemaining = 0;

    vdrsuite::agent::SuiteBridgeCommandReply discoverLiveSource() override
    {
        if (discoverDelayMs > 0)
            std::this_thread::sleep_for(std::chrono::milliseconds(discoverDelayMs));
        if (discoverTimeoutsRemaining > 0) {
            --discoverTimeoutsRemaining;
            vdrsuite::agent::SuiteBridgeCommandReply reply;
            reply.transportStatus =
                vdrsuite::agent::SuiteBridgeTransportStatus::Timeout;
            reply.diagnostic = "forced transient live capability timeout";
            return reply;
        }
        return success(
            250,
            std::string("{\"providerId\":\"suitebridge:local\",") +
            "\"providerKind\":\"suitebridge\"," +
            "\"pluginInstanceEpoch\":\"" + epoch + "\"," +
            "\"providerGeneration\":1," +
            "\"capabilityRevision\":1," +
            "\"capability\":\"vdr.live.stream\"," +
            "\"available\":true}");
    }

    vdrsuite::agent::SuiteBridgeCommandReply openLiveSource(
        const vdrsuite::agent::SuiteBridgeLiveSourceOpenRequest& request) override
    {
        if (request.pluginInstanceEpoch != epoch || request.channelId != ChannelId)
            return success(555, "live_source_plugin_instance_epoch_stale");
        ++openCount;
        lastOpenMode = request.mode;
        if (forcedOpenReplyCode != 250)
            return success(forcedOpenReplyCode, forcedOpenPayload);
        return success(
            250,
            std::string("vdr-suite-live/1 state=active receiverAttached=true channelId=") +
            request.channelId +
            " socket=" + socketPath + " pluginInstanceEpoch=" + epoch +
            (reportIndependent ? " mode=independent" : ""));
    }

    vdrsuite::agent::SuiteBridgeCommandReply closeLiveSource(
        const vdrsuite::agent::SuiteBridgeLiveSourceLeaseRequest& request) override
    {
        ++closeCount;
        if (request.pluginInstanceEpoch != epoch) {
            ++staleCloseCount;
            return success(555, "live_source_plugin_instance_epoch_stale");
        }
        return success(250, "vdr-suite-live/1 state=terminal reason=closed");
    }

    vdrsuite::agent::SuiteBridgeCommandReply statusLiveSource(
        const vdrsuite::agent::SuiteBridgeLiveSourceLeaseRequest& request) override
    {
        if (statusTimeoutsRemaining > 0) {
            --statusTimeoutsRemaining;
            vdrsuite::agent::SuiteBridgeCommandReply reply;
            reply.transportStatus =
                vdrsuite::agent::SuiteBridgeTransportStatus::Timeout;
            reply.diagnostic = "forced transient live status timeout";
            return reply;
        }
        if (request.pluginInstanceEpoch != epoch)
            return success(555, "live_source_plugin_instance_epoch_stale");
        return success(
            250,
            std::string("vdr-suite-live/1 state=active reason=none receiverAttached=true channelId=") +
            ChannelId + (reportIndependent ? " mode=independent" : ""));
    }

private:
    static vdrsuite::agent::SuiteBridgeCommandReply success(
        int replyCode,
        const std::string& payload)
    {
        vdrsuite::agent::SuiteBridgeCommandReply reply;
        reply.transportStatus = vdrsuite::agent::SuiteBridgeTransportStatus::Success;
        reply.replyCode = replyCode;
        reply.payload = payload;
        return reply;
    }
};

// A real single-connection HTTP fixture on an ephemeral loopback port.
// No provider account, network service or VDR state is required.
class IptvHttpFixture {
public:
    struct Reply {
        std::string path;
        std::string body;
        bool holdOpen = false;
        int status = 200;
        std::string extraHeaders;
        bool requireBasicAuth = false;
        bool forbidBasicAuth = false;
    };
    explicit IptvHttpFixture(std::string body, bool holdOpen = false)
        : IptvHttpFixture(std::vector<Reply>{{"/live?token=synthetic-secret", std::move(body), holdOpen, 200, {}}}) {}
    explicit IptvHttpFixture(std::vector<Reply> replies) {
        listener_ = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
        assert(listener_ >= 0);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        assert(::bind(listener_, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0);
        assert(::listen(listener_, 4) == 0);
        socklen_t length = sizeof(address);
        assert(::getsockname(listener_, reinterpret_cast<sockaddr*>(&address), &length) == 0);
        locator_ = "http://127.0.0.1:" + std::to_string(ntohs(address.sin_port)) +
            "/live?token=synthetic-secret";
        server_ = std::thread([this, replies = std::move(replies)] {
          for (const auto& reply : replies) {
            pollfd ready{listener_, POLLIN, 0};
            const auto received = ::poll(&ready, 1, 15000);
            if (received <= 0) return;
            const int client = ::accept4(listener_, nullptr, nullptr, SOCK_CLOEXEC);
            if (client < 0) return;
            ++requests_;
            const timeval timeout{5, 0};
            ::setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
            ::setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
            std::string request;
            char buffer[4096];
            while (request.find("\r\n\r\n") == std::string::npos && request.size() < 16384) {
                const auto n = ::recv(client, buffer, sizeof(buffer), 0);
                if (n <= 0) break;
                request.append(buffer, static_cast<std::size_t>(n));
            }
            assert(request.find("GET " + reply.path + " ") != std::string::npos);
            std::string headers = request.substr(request.find("\r\n"));
            std::transform(headers.begin(), headers.end(), headers.begin(),
                [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
            if (reply.requireBasicAuth && headers.find("\r\nauthorization: basic ") == std::string::npos) {
                std::cerr << "Missing Basic authentication on fixture request " << requests_.load() << std::endl;
                assert(false);
            }
            if (reply.forbidBasicAuth) assert(headers.find("\r\nauthorization:") == std::string::npos);
            const auto sendAll = [client](const std::string& value) {
                std::size_t offset = 0;
                while (offset < value.size()) {
                    const auto n = ::send(client, value.data()+offset, value.size()-offset, MSG_NOSIGNAL);
                    if (n < 0 && errno == EINTR) continue;
                    if (n <= 0) return false;
                    offset += static_cast<std::size_t>(n);
                }
                return true;
            };
            const std::string header = "HTTP/1.1 " + std::to_string(reply.status) +
                " Fixture\r\nConnection: close\r\n" + reply.extraHeaders +
                (reply.holdOpen ? std::string() : "Content-Length: " + std::to_string(reply.body.size()) + "\r\n") + "\r\n";
            if (sendAll(header) && sendAll(reply.body) && reply.holdOpen) {
                pollfd peer{client, POLLIN, 0};
                if (::poll(&peer, 1, 15000) > 0) {
                    char unused;
                    disconnected_ = ::recv(client, &unused, 1, 0) == 0;
                }
            }
            ::shutdown(client, SHUT_RDWR);
            ::close(client);
          }
        });
    }
    ~IptvHttpFixture() {
        ::shutdown(listener_, SHUT_RDWR);
        if (server_.joinable()) server_.join();
        ::close(listener_);
    }
    const std::string& locator() const { return locator_; }
    bool disconnected() const { return disconnected_; }
    void verifySingleRequest() { verifyRequests(1); }
    void verifyRequests(int count) {
        if (server_.joinable()) server_.join();
        assert(requests_ == count);
        pollfd ready{listener_, POLLIN, 0};
        assert(::poll(&ready, 1, 0) == 0);
    }
private:
    int listener_ = -1;
    std::atomic<int> requests_{0};
    std::atomic<bool> disconnected_{false};
    std::string locator_;
    std::thread server_;
};

class IptvUntrustedTlsFixture {
public:
    IptvUntrustedTlsFixture() {
        ctx_ = SSL_CTX_new(TLS_server_method());
        assert(ctx_);
        EVP_PKEY_CTX* generator = EVP_PKEY_CTX_new_id(EVP_PKEY_RSA, nullptr);
        assert(generator && EVP_PKEY_keygen_init(generator) == 1);
        assert(EVP_PKEY_CTX_set_rsa_keygen_bits(generator, 2048) == 1);
        EVP_PKEY* key = nullptr;
        assert(EVP_PKEY_keygen(generator, &key) == 1 && key);
        EVP_PKEY_CTX_free(generator);
        X509* cert = X509_new();
        assert(cert && X509_set_version(cert, 2) == 1);
        assert(ASN1_INTEGER_set(X509_get_serialNumber(cert), 1) == 1);
        assert(X509_gmtime_adj(X509_getm_notBefore(cert), -60));
        assert(X509_gmtime_adj(X509_getm_notAfter(cert), 3600));
        assert(X509_set_pubkey(cert, key) == 1);
        X509_NAME* name = X509_get_subject_name(cert);
        assert(X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC,
            reinterpret_cast<const unsigned char*>("127.0.0.1"), -1, -1, 0) == 1);
        assert(X509_set_issuer_name(cert, name) == 1);
        X509_EXTENSION* san = X509V3_EXT_conf_nid(nullptr, nullptr, NID_subject_alt_name,
            const_cast<char*>("IP:127.0.0.1"));
        assert(san && X509_add_ext(cert, san, -1) == 1);
        X509_EXTENSION_free(san);
        assert(X509_sign(cert, key, EVP_sha256()) > 0);
        assert(SSL_CTX_use_certificate(ctx_, cert) == 1 && SSL_CTX_use_PrivateKey(ctx_, key) == 1);
        X509_free(cert);
        EVP_PKEY_free(key);
        listener_ = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
        assert(listener_ >= 0);
        sockaddr_in address{};
        address.sin_family=AF_INET;
        address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
        assert(::bind(listener_, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0);
        assert(::listen(listener_, 1) == 0);
        socklen_t length=sizeof(address);
        assert(::getsockname(listener_, reinterpret_cast<sockaddr*>(&address), &length) == 0);
        url_="https://127.0.0.1:"+std::to_string(ntohs(address.sin_port))+"/segment.ts";
        server_=std::thread([this] {
            sigset_t signals;
            sigemptyset(&signals);
            sigaddset(&signals,SIGPIPE);
            pthread_sigmask(SIG_BLOCK,&signals,nullptr);
            pollfd ready{listener_,POLLIN,0};
            if (::poll(&ready,1,10000) <= 0) return;
            const int client=::accept4(listener_,nullptr,nullptr,SOCK_CLOEXEC);
            if (client < 0) return;
            accepted_=true;
            const timeval timeout{5,0};
            ::setsockopt(client,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout));
            ::setsockopt(client,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof(timeout));
            SSL* tls=SSL_new(ctx_);
            assert(tls && SSL_set_fd(tls,client) == 1);
            // TLS backends can finish the server handshake before the client
            // reports peer verification. No application byte may arrive.
            if (SSL_accept(tls)==1) {
                char byte;
                receivedHttp_ = SSL_read(tls, &byte, 1) > 0;
            }
            SSL_free(tls);
            ::close(client);
        });
    }
    ~IptvUntrustedTlsFixture() {
        ::shutdown(listener_,SHUT_RDWR);
        if (server_.joinable()) server_.join();
        ::close(listener_);
        SSL_CTX_free(ctx_);
    }
    const std::string& url() const { return url_; }
    void verifyRejected() {
        if (server_.joinable()) server_.join();
        assert(accepted_);
        assert(!receivedHttp_);
    }
private:
    SSL_CTX* ctx_=nullptr;
    int listener_=-1;
    std::string url_;
    std::atomic<bool> accepted_{false}, receivedHttp_{false};
    std::thread server_;
};

std::string readIptvInput(int fd, std::size_t limit) {
    std::string bytes;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(12);
    while (bytes.size() < limit) {
        assert(std::chrono::steady_clock::now() < deadline);
        pollfd ready{fd, POLLIN, 0};
        const auto polled = ::poll(&ready, 1, 100);
        if (polled <= 0) continue;
        char buffer[4096];
        const auto received = ::recv(fd, buffer, std::min(sizeof(buffer), limit-bytes.size()), 0);
        if (received == 0) break;
        assert(received > 0);
        bytes.append(buffer, static_cast<std::size_t>(received));
    }
    return bytes;
}

class Entropy
{
public:
    bool fill(unsigned char* output, std::size_t size)
    {
        if (output == nullptr) return false;
        for (std::size_t index = 0; index < size; ++index)
            output[index] = static_cast<unsigned char>((counter_++ % 251U) + 1U);
        return true;
    }

private:
    unsigned int counter_ = 1;
};

bool contains(const std::vector<std::string>& values, const std::string& value)
{
    return std::find(values.begin(), values.end(), value) != values.end();
}

bool pair(const std::vector<std::string>& values,
          const std::string& option,
          const std::string& value)
{
    for (std::size_t i = 0; i + 1 < values.size(); ++i)
        if (values[i] == option && values[i + 1] == value) return true;
    return false;
}

ClientMediaCapabilities browserCapabilities()
{
    ClientMediaCapabilities client;
    client.protocols = {MediaDeliveryProtocol::Hls};
    client.containers = {MediaContainer::Fmp4};
    client.videoCodecs = {MediaCodec::H264};
    client.audioCodecs = {MediaCodec::Aac};
    client.maxVideoWidth = 1920;
    client.maxVideoHeight = 1080;
    client.maxAudioChannels = 2;
    return client;
}

MediaTranscodePolicy forcedSoftwarePolicy()
{
    MediaTranscodePolicyConfig config;
    config.videoEncoderMode = MediaVideoEncoderMode::Software;
    return MediaTranscodePolicy(config);
}

MediaTranscodePolicy forcedVaapiPolicy()
{
    MediaTranscodePolicyConfig config;
    config.videoEncoderMode = MediaVideoEncoderMode::Vaapi;
    config.vaapiAvailable = true;
    return MediaTranscodePolicy(config);
}

pid_t spawnIdleWorker()
{
    const pid_t pid = ::fork();
    if (pid == 0) {
        for (;;) ::pause();
    }
    return pid;
}

bool terminateWorker(pid_t pid)
{
    if (pid <= 0) return false;
    if (::kill(pid, SIGTERM) != 0) return false;
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0) {
        if (errno == EINTR) continue;
        return false;
    }
    return true;
}

std::string temporaryRoot()
{
    std::string pattern = "/tmp/vdr-suite-live-runtime-test-XXXXXX";
    std::vector<char> writable(pattern.begin(), pattern.end());
    writable.push_back('\0');
    char* created = ::mkdtemp(writable.data());
    assert(created != nullptr);
    return std::string(created);
}

MediaSessionIssuanceResult issueLive(
    MediaSessionIssuanceService& service)
{
    MediaSessionIssuanceRequest request;
    request.actorId = "actor_live_runtime";
    request.backendId = BackendId;
    request.resourceKind = "live-channel";
    request.resourceId = ChannelId;
    request.presentationProfileId = "hls-fmp4";
    request.providerId = "suitebridge:local";
    request.lifetimeSeconds = 3600;
    return service.issue(request);
}

void seedProviderAuthority(
    Database& database,
    BackendAgentCommandRepository& commands)
{
    assert(database.execute(
        "INSERT INTO backend_agents(agent_id,backend_id,actor_id,device_id,"
        "credential_id,credential_generation,agent_instance_id,backend_generation,"
        "protocol_version,software_version,heartbeat_sequence,capability_revision,"
        "last_connected_at,last_heartbeat_at,lease_expires_at,created_at,updated_at) VALUES("
        "'agt_live','default','actor_agent_live','dev_live','cred_live',1,"
        "'inst_live',9,'vdr-suite-agent/1','test',2,1,100,100,4102444800,1,1);"));
    assert(database.execute(
        "INSERT INTO backend_agent_observation_cursors("
        "backend_id,observation_domain,agent_id,agent_instance_id,backend_generation,"
        "snapshot_generation,producer_sequence,resource_revision,payload_identity,"
        "captured_at,accepted_at) VALUES("
        "'default','channels','agt_live','inst_live',9,3,7,'channels-r1','payload-r1',100,100);"));
    assert(database.execute(
        "INSERT INTO backend_agent_channel_facts("
        "backend_id,channel_id,channel_number,name,provider,group_name,radio,encrypted,enabled,"
        "agent_id,agent_instance_id,backend_generation,snapshot_generation,producer_sequence,"
        "captured_at,resource_revision) VALUES("
        "'default','S19.2E-1-1019-10301',1,'Das Erste HD','ARD','Öffentlich',0,0,1,"
        "'agt_live','inst_live',9,3,7,100,'channels-r1');"));

    vdrsuite::agent::BackendAgentLocalProviderOwnership ownership;
    std::string reason;
    assert(commands.setLocalProviderOwnership(
        BackendId,
        vdrsuite::agent::BackendAgentLiveProviderAuthority::AuthorityDomain,
        "suitebridge:local",
        "suitebridge",
        {vdrsuite::agent::BackendAgentLiveProviderAuthority::RequiredCapability},
        100,
        ownership,
        reason));
    assert(reason == "local_provider_ownership_set");
}
}

int main()
{
    Database database;
    assert(database.open(":memory:"));
    BackendAgentRepository agents(database);
    BackendAgentCommandRepository commands(database);
    MediaSessionRepository sessions(database);
    assert(agents.ensureSchema());
    assert(commands.ensureSchema());
    assert(sessions.ensureSchema());
    seedProviderAuthority(database, commands);

    FakeLiveTransport transport;
    vdrsuite::agent::BackendAgentLiveProviderRuntime providerRuntime(
        agents, commands, transport);
    auto preparation = providerRuntime.prepare(BackendId, ChannelId);
    assert(preparation.valid);
    assert(preparation.reasonCode == "live_provider_pinned");

    // Diagnostics must attribute an injected discovery delay to discovery,
    // without changing authority or admitting a failed provider check.
    vdrsuite::agent::BackendAgentLiveProviderTimings fenceTimings;
    std::string fenceReason;
    transport.discoverDelayMs = 60;
    assert(providerRuntime.current(preparation, fenceReason, &fenceTimings));
    assert(fenceTimings.discoveryMs >= 60);
    assert(fenceTimings.agentLookupMs >= 0 && fenceTimings.cursorMs >= 0 &&
           fenceTimings.channelsMs >= 0 && fenceTimings.ownershipMs >= 0 &&
           fenceTimings.authorityMs >= 0);
    transport.discoverDelayMs = 0;
    transport.discoverTimeoutsRemaining = 1;
    assert(!providerRuntime.current(preparation, fenceReason, &fenceTimings));
    assert(fenceTimings.discoveryMs >= 0 && fenceTimings.ownershipMs == -1 &&
           fenceTimings.authorityMs == -1);

    const auto independent = providerRuntime.prepare(BackendId, ChannelId,
        vdrsuite::agent::SuiteBridgeLiveOpenMode::Independent);
    assert(independent.valid);
    transport.forcedOpenReplyCode = 501;
    transport.forcedOpenPayload = "legacy invalid schema";
    auto unavailable = providerRuntime.open(independent, "lease_independent_old");
    assert(!unavailable.opened);
    assert(unavailable.reasonCode == "live_source_independent_unsupported");
    assert(transport.lastOpenMode == vdrsuite::agent::SuiteBridgeLiveOpenMode::Independent);
    assert(transport.openCount == 1);
    transport.forcedOpenReplyCode = 550;
    transport.forcedOpenPayload = "live_source_independent_unsupported";
    unavailable = providerRuntime.open(independent, "lease_independent_not_implemented");
    assert(!unavailable.opened && unavailable.reasonCode == "live_source_independent_unsupported");
    assert(transport.openCount == 2);
    // A legacy successful reply without mode evidence cannot satisfy an
    // independent request, even with a matching channel/socket/epoch.
    transport.forcedOpenReplyCode = 250;
    unavailable = providerRuntime.open(independent, "lease_independent_bad_evidence");
    assert(!unavailable.opened && unavailable.reasonCode == "live_provider_open_evidence_invalid");
    assert(transport.openCount == 3 && transport.closeCount == 1);
    transport.closeCount = 0;
    transport.openCount = 0;

    // Preserve only the fixed SuiteBridge public OPEN reason vocabulary. This
    // makes real runtime failures actionable without surfacing arbitrary
    // provider payload text through the public MediaSession reason code.
    transport.forcedOpenReplyCode = 550;
    transport.forcedOpenPayload = "live_source_receiver_unavailable";
    const auto knownOpenFailure = providerRuntime.open(
        preparation, "lease_known_open_failure");
    assert(!knownOpenFailure.opened);
    assert(knownOpenFailure.reasonCode == "live_source_receiver_unavailable");

    transport.forcedOpenPayload = "provider internal free-form detail";
    const auto unknownOpenFailure = providerRuntime.open(
        preparation, "lease_unknown_open_failure");
    assert(!unknownOpenFailure.opened);
    assert(unknownOpenFailure.reasonCode == "live_provider_open_failed");
    transport.forcedOpenReplyCode = 250;
    transport.forcedOpenPayload.clear();
    transport.openCount = 0;

    Entropy entropy;
    MediaSessionIssuanceService issuance(
        sessions,
        [&entropy](unsigned char* output, std::size_t size) {
            return entropy.fill(output, size);
        },
        [] { return std::chrono::system_clock::now(); });

    int probeCalls = 0;
    std::vector<std::string> lastWorkerArgv;
    const std::string workspaceRoot = temporaryRoot();
    transport.socketPath = workspaceRoot + "/missing.sock";
    {
        LiveMediaSessionController controller(sessions, issuance, providerRuntime, workspaceRoot);
        const std::string body = R"({"resourceKind":"live-channel","backendId":"default",
            "channelId":"S19.2E-1-1019-10301","capabilities":{"protocols":["progressive"],
            "containers":["fmp4"],"videoCodecs":["h264"],"audioCodecs":["aac"],
            "supportsByteRanges":false,"maxVideoWidth":1920,"maxVideoHeight":1080,
            "maxAudioChannels":2}})";
        using Mode = vdrsuite::agent::SuiteBridgeLiveOpenMode;
        transport.forcedOpenReplyCode = 501;
        const auto legacy = controller.handleRequest(body, "actor_live_runtime");
        assert(legacy.statusCode == 503);
        assert(legacy.body.find("live_source_independent_unsupported") != std::string::npos);
        assert(transport.openCount == 1 && transport.lastOpenMode == Mode::Independent);
        transport.forcedOpenReplyCode = 550;
        transport.forcedOpenPayload = "live_source_receiver_unavailable";
        const auto busy = controller.handleRequest(body, "actor_live_runtime");
        assert(busy.statusCode == 503);
        assert(busy.body.find("live_source_receiver_unavailable") != std::string::npos);
        assert(transport.openCount == 2 && transport.lastOpenMode == Mode::Independent);
        std::string issued;
        const auto device = controller.createDeviceSession(body, "actor_live_runtime", issued);
        assert(device.statusCode == 503 && issued.empty());
        assert(transport.openCount == 3 && transport.lastOpenMode == Mode::LocalView);
        assert(transport.closeCount == 0);
        transport.openCount = 0;
        transport.forcedOpenReplyCode = 250;
        transport.forcedOpenPayload.clear();
    }
    LiveMediaSessionRuntime runtime(
        sessions,
        providerRuntime,
        workspaceRoot,
        [&probeCalls](const std::vector<std::string>&,
                      const std::string&,
                      std::chrono::milliseconds,
                      std::size_t) {
            ++probeCalls;
            MediaProcessCaptureResult result;
            result.started = true;
            result.completed = true;
            result.success = false;
            result.reasonCode = "probe_must_not_run_in_live_hot_path";
            return result;
        },
        [&lastWorkerArgv](const std::vector<std::string>& argv,
                          const std::string&,
                          const std::string&, int inputFd) {
            assert(inputFd == -1);
            lastWorkerArgv = argv;
            return spawnIdleWorker();
        },
        [](pid_t pid, std::chrono::milliseconds) { return terminateWorker(pid); },
        [](const std::string&, MediaContainer) { return true; },
        forcedSoftwarePolicy());

    // Provider epoch replacement must reap the old receiver/worker/session
    // fail-closed. CLOSE on the old epoch is accepted as terminal evidence.
    transport.reportIndependent = true;
    auto first = issueLive(issuance);
    assert(first.issued);
    auto firstProvision = runtime.provisionHls(
        first.session.sessionId,
        first.session.workspaceId,
        first.session.leaseId,
        first.session.grantId,
        independent,
        browserCapabilities());
    assert(firstProvision.ready);
    assert(providerRuntime.status(independent, first.session.leaseId).liveness ==
        vdrsuite::agent::BackendAgentLiveProviderLiveness::Current);
    assert(transport.lastOpenMode == vdrsuite::agent::SuiteBridgeLiveOpenMode::Independent);
    assert(sessions.activateBundle(first.session.sessionId));
    assert(probeCalls == 0);
    assert(firstProvision.presentation.profileId == "live-progressive-fmp4");
    assert(firstProvision.presentation.videoAction == MediaTrackAction::Transcode);
    assert(firstProvision.presentation.deinterlaceVideo);
    assert(firstProvision.presentation.videoTranscodeWorkload ==
        MediaTranscodeWorkload::Deinterlace);
    assert(firstProvision.presentation.targetVideoWidth == 0);
    assert(firstProvision.presentation.targetVideoHeight == 0);
    assert(pair(lastWorkerArgv, "-c:v", "libx264"));
    assert(!pair(lastWorkerArgv, "-c:v", "copy"));
    assert(contains(
        lastWorkerArgv,
        "bwdif=mode=send_frame:parity=auto:deint=interlaced"));
    assert(pair(lastWorkerArgv, "-c:a", "aac"));
    assert(pair(lastWorkerArgv, "-rw_timeout", "5000000"));
    assert(runtime.activeCount() == 1);
    assert(transport.openCount == 1);

    // A transient control-plane timeout while reaping an already-open Live
    // session is not authoritative evidence that the pinned provider, lease or
    // receiver became terminal. The active worker/session must survive so the
    // next regular reap cycle can observe current state again.
    transport.discoverTimeoutsRemaining = 1;
    // Production Live reaping deliberately disables idle-grant expiry; keep
    // this regression focused on provider liveness rather than elapsed test time.
    assert(runtime.reapInactive(0) == 0);
    assert(runtime.activeCount() == 1);
    assert(transport.closeCount == 0);
    assert(::kill(firstProvision.workerPid, 0) == 0);
    const auto firstAfterTransient =
        sessions.findSession(first.session.sessionId);
    assert(firstAfterTransient.has_value());
    assert(firstAfterTransient->state != "ended");

    // The same non-terminal rule applies when NLCAP succeeds but the concrete
    // NLIVE STATUS read itself times out.
    transport.statusTimeoutsRemaining = 1;
    assert(runtime.reapInactive(0) == 0);
    assert(runtime.activeCount() == 1);
    assert(transport.closeCount == 0);
    assert(::kill(firstProvision.workerPid, 0) == 0);

    transport.epoch = "pie_2";
    assert(runtime.reapInactive(60) == 1);
    assert(runtime.activeCount() == 0);
    assert(transport.closeCount == 1);
    assert(transport.staleCloseCount == 1);
    const auto firstStored = sessions.findSession(first.session.sessionId);
    assert(firstStored.has_value());
    assert(firstStored->state == "ended");
    assert(firstStored->terminalReason == "local_provider_instance_epoch_changed");
    assert(!std::filesystem::exists(
        std::filesystem::path(workspaceRoot) / first.session.workspaceId));

    // A revoked MediaAccessGrant is an independent runtime cleanup trigger.
    transport.reportIndependent = false;
    preparation = providerRuntime.prepare(BackendId, ChannelId);
    assert(preparation.valid);
    auto second = issueLive(issuance);
    assert(second.issued);
    auto secondProvision = runtime.provisionHls(
        second.session.sessionId,
        second.session.workspaceId,
        second.session.leaseId,
        second.session.grantId,
        preparation,
        browserCapabilities());
    assert(secondProvision.ready);
    assert(sessions.activateBundle(second.session.sessionId));
    assert(probeCalls == 0);
    assert(runtime.activeCount() == 1);
    assert(database.execute(
        std::string("UPDATE media_access_grants SET active=0, revoked_at=CURRENT_TIMESTAMP ") +
        "WHERE grant_id='" + second.session.grantId + "';"));
    assert(runtime.reapInactive(60) == 1);
    assert(runtime.activeCount() == 0);
    const auto secondStored = sessions.findSession(second.session.sessionId);
    assert(secondStored.has_value());
    assert(secondStored->state == "ended");
    assert(secondStored->terminalReason == "media_access_revoked");
    assert(!std::filesystem::exists(
        std::filesystem::path(workspaceRoot) / second.session.workspaceId));

    // Loss of the durable grant row is an invariant failure and must not leave
    // a native receiver or FFmpeg worker running without authorization state.
    auto third = issueLive(issuance);
    assert(third.issued);
    auto thirdProvision = runtime.provisionHls(
        third.session.sessionId,
        third.session.workspaceId,
        third.session.leaseId,
        third.session.grantId,
        preparation,
        browserCapabilities());
    assert(thirdProvision.ready);
    assert(sessions.activateBundle(third.session.sessionId));
    assert(probeCalls == 0);
    assert(runtime.activeCount() == 1);
    assert(database.execute(
        std::string("DELETE FROM media_access_grants WHERE grant_id='") +
        third.session.grantId + "';"));
    assert(runtime.reapInactive(60) == 1);
    assert(runtime.activeCount() == 0);
    const auto thirdStored = sessions.findSession(third.session.sessionId);
    assert(thirdStored.has_value());
    assert(thirdStored->state == "ended");
    assert(thirdStored->terminalReason == "media_access_grant_missing");
    assert(!std::filesystem::exists(
        std::filesystem::path(workspaceRoot) / third.session.workspaceId));

    // Daemon shutdown owns all remaining Live workers, provider leases and
    // workspaces instead of leaving them available after process teardown.
    auto fourth = issueLive(issuance);
    assert(fourth.issued);
    auto fourthProvision = runtime.provisionHls(
        fourth.session.sessionId,
        fourth.session.workspaceId,
        fourth.session.leaseId,
        fourth.session.grantId,
        preparation,
        browserCapabilities());
    assert(fourthProvision.ready);
    assert(probeCalls == 0);
    assert(runtime.activeCount() == 1);
    runtime.stopAll();
    assert(runtime.activeCount() == 0);
    const auto fourthStored = sessions.findSession(fourth.session.sessionId);
    assert(fourthStored.has_value());
    assert(fourthStored->state == "ended");
    assert(fourthStored->terminalReason == "daemon_shutdown");
    assert(!std::filesystem::exists(
        std::filesystem::path(workspaceRoot) / fourth.session.workspaceId));

    // A forced-VAAPI policy rejection happens after issuance and provider open,
    // so it must close the provider and persist a terminal failure instead of
    // leaving the issued bundle stranded in provisioning. The human-readable
    // policy message remains the API-facing reason while durable state uses the
    // stable machine reason code shared with Recording policy rejection.
    int rejectedWorkerStarts = 0;
    LiveMediaSessionRuntime rejectedRuntime(
        sessions,
        providerRuntime,
        workspaceRoot,
        {},
        [&rejectedWorkerStarts](const std::vector<std::string>&,
                                const std::string&,
                                const std::string&, int) {
            ++rejectedWorkerStarts;
            return spawnIdleWorker();
        },
        [](pid_t pid, std::chrono::milliseconds) { return terminateWorker(pid); },
        [](const std::string&, MediaContainer) { return true; },
        forcedVaapiPolicy());
    auto fifth = issueLive(issuance);
    assert(fifth.issued);
    auto fifthProvision = rejectedRuntime.provisionHls(
        fifth.session.sessionId,
        fifth.session.workspaceId,
        fifth.session.leaseId,
        fifth.session.grantId,
        preparation,
        browserCapabilities());
    assert(!fifthProvision.ready);
    assert(fifthProvision.reasonCode ==
        "forced VAAPI does not support the requested video transformation");
    assert(rejectedWorkerStarts == 0);
    assert(rejectedRuntime.activeCount() == 0);
    const auto fifthStored = sessions.findSession(fifth.session.sessionId);
    assert(fifthStored.has_value());
    assert(fifthStored->state == "failed");
    assert(fifthStored->terminalReason ==
        "forced_vaapi_transformation_unsupported");
    assert(!std::filesystem::exists(
        std::filesystem::path(workspaceRoot) / fifth.session.workspaceId));

    const std::string safe = "codec_name=h264|profile=High|width=1280|height=720|"
        "pix_fmt=yuv420p|level=32|field_order=progressive|color_transfer=bt709";
    const auto compatible = [&](const std::string& metadata) {
        return hbbtv_media::compatibleVideo(metadata, browserCapabilities(),
                                            hbbtv_media::SocketMode::BoundedLive);
    };
    assert(compatible(safe));
    assert(!compatible(""));
    for (const auto& change : std::vector<std::pair<std::string, std::string>>{
             {"codec_name=h264", "codec_name=mpeg2video"},
             {"codec_name=h264", "codec_name=hevc"},
             {"pix_fmt=yuv420p", "pix_fmt=yuv420p10le"},
             {"field_order=progressive", "field_order=tt"},
             {"field_order=progressive", "field_order=unknown"},
             {"profile=High", "profile=High 10"},
             {"level=32", "level=51"},
             {"width=1280", "width=3840"},
             {"color_transfer=bt709", "color_transfer=arib-std-b67"},
             {"color_transfer=bt709", "color_transfer=smpte2084"}}) {
        auto unsafe = safe;
        unsafe.replace(unsafe.find(change.first), change.first.size(), change.second);
        assert(!compatible(unsafe));
    }
    auto smallClient = browserCapabilities();
    smallClient.maxVideoWidth = 640;
    assert(!hbbtv_media::compatibleVideo(safe, smallClient,
                                         hbbtv_media::SocketMode::BoundedLive));

    const std::string interlaced1080 =
        "codec_name=h264|profile=High|width=1920|height=1080|"
        "pix_fmt=yuv420p|level=40|field_order=tt|color_transfer=bt709";
    const auto eligibleHardware = [&](const std::string& metadata) {
        const auto format = hbbtv_media::videoFormat(metadata);
        return format.codec == MediaCodec::H264 && format.nativeDeinterlaceSupported() &&
            mediaLiveNativeSizeFits(format, browserCapabilities());
    };
    assert(!hbbtv_media::knownOtherVideoCodec(
        "codec_name=mpeg2video|width=0\n\ncodec_name=mpeg2video|height=0"));
    const std::string mpeg2Sd =
        "codec_name=mpeg2video|profile=Main|width=720|height=576|"
        "pix_fmt=yuv420p|level=8|field_order=tt|color_transfer=unknown";
    const auto eligibleSd = [&](const std::string& metadata) {
        const auto format = hbbtv_media::videoFormat(metadata);
        return format.codec == MediaCodec::Mpeg2Video && format.nativeDeinterlaceSupported() &&
            mediaLiveNativeSizeFits(format, browserCapabilities());
    };
    assert(eligibleSd(mpeg2Sd));
    assert(!eligibleSd(interlaced1080));
    assert(!eligibleSd(safe));
    assert(!compatible(mpeg2Sd));
    assert(!eligibleHardware(mpeg2Sd));
    assert(!mediaLiveNativeSizeFits(hbbtv_media::videoFormat(mpeg2Sd), smallClient));
    for (const auto& change : std::vector<std::pair<std::string, std::string>>{
             {"width=720", "width=0"}, {"height=576", "height=575"},
             {"field_order=tt", "field_order=unknown"},
             {"field_order=tt", "field_order=progressive"},
             {"pix_fmt=yuv420p", "pix_fmt=yuv422p"},
             {"profile=Main", "profile=Simple"},
             {"level=8", "level=4"},
             {"color_transfer=unknown", "color_transfer=smpte2084"}}) {
        auto unsafe = mpeg2Sd;
        unsafe.replace(unsafe.find(change.first), change.first.size(), change.second);
        assert(!eligibleSd(unsafe));
    }
    assert(hbbtv_media::knownOtherVideoCodec("codec_name=hevc|profile=Main"));
    assert(!hbbtv_media::knownOtherVideoCodec("codec_name=h264|width=0"));
    assert(!hbbtv_media::knownOtherVideoCodec("codec_name=unknown"));
    assert(!hbbtv_media::knownOtherVideoCodec("codec_name=hevc\ncodec_name=h264"));
    assert(eligibleHardware(interlaced1080));
    assert(!eligibleHardware(safe));
    assert(!eligibleHardware(""));
    assert(!mediaLiveNativeSizeFits(hbbtv_media::videoFormat(interlaced1080), smallClient));
    for (const auto& change : std::vector<std::pair<std::string, std::string>>{
             {"codec_name=h264", "codec_name=mpeg2video"},
             {"codec_name=h264", "codec_name=hevc"},
             {"pix_fmt=yuv420p", "pix_fmt=yuv420p10le"},
             {"field_order=tt", "field_order=unknown"},
             {"height=1080", "height=0"},
             {"color_transfer=bt709", "color_transfer=smpte2084"}}) {
        auto unsafe = interlaced1080;
        unsafe.replace(unsafe.find(change.first), change.first.size(), change.second);
        assert(!eligibleHardware(unsafe));
    }

    const std::string h264Sd = "codec_name=h264|profile=Main|width=720|height=576|"
        "pix_fmt=yuv420p|level=30|field_order=tt|color_transfer=bt470bg|"
        "r_frame_rate=25/1|sample_aspect_ratio=64:45|display_aspect_ratio=16:9";
    assert(eligibleHardware(h264Sd));
    assert(!compatible(h264Sd));
    const auto sdFormat = hbbtv_media::videoFormat(h264Sd + "\n" + h264Sd);
    assert(sdFormat.nativeCalibrationKey() == "live-native.h264.720x576.main.30.25-1.vaapi");
    assert(sdFormat.sampleAspectRatio == "64:45" && sdFormat.displayAspectRatio == "16:9");
    assert(!hbbtv_media::videoFormat(h264Sd + "\n" + interlaced1080).nativeDeinterlaceSupported());
    for (const auto& dimensions : std::vector<std::pair<int, int>>{
             {352, 288}, {480, 576}, {544, 576}, {704, 576}, {720, 480},
             {1440, 1080}, {1920, 1080}}) {
        auto format = sdFormat;
        format.width = dimensions.first; format.height = dimensions.second;
        assert(format.nativeDeinterlaceSupported());
        assert(!format.nativeCalibrationKey().empty());
        auto progressive = h264Sd;
        progressive.replace(progressive.find("width=720"), 9, "width=" + std::to_string(format.width));
        progressive.replace(progressive.find("height=576"), 10, "height=" + std::to_string(format.height));
        progressive.replace(progressive.find("field_order=tt"), 14, "field_order=progressive");
        assert(compatible(progressive));
    }

    const std::string generatedSd = workspaceRoot + "/generated-h264-sd.ts";
    const auto generated = MediaProcessRunner().runAndCapture({
        "/usr/bin/ffmpeg", "-v", "error", "-y", "-f", "lavfi",
        "-i", "color=c=black:size=720x576:rate=25", "-t", "0.24",
        "-threads", "1", "-c:v", "libx264", "-preset", "ultrafast",
        "-profile:v", "main", "-level:v", "3.0", "-pix_fmt", "yuv420p",
        "-flags", "+ilme+ildct", "-x264-params", "tff=1",
        "-vf", "setsar=64/45", "-an", "-f", "mpegts", generatedSd
    }, workspaceRoot, std::chrono::seconds(10), 16384);
    assert(generated.success);

    // IPTV consumes the very same media worker and lease lifecycle, but
    // neither opens nor closes a native VDR receiver. The provider URL
    // stays in the HTTP transfer and is never part of FFmpeg's arguments.
    std::ifstream iptvTs("core/daemon/tests/fixtures/live-progressive-720p50.mpegts", std::ios::binary);
    assert(iptvTs.is_open());
    const std::string iptvBytes{std::istreambuf_iterator<char>(iptvTs),
                                std::istreambuf_iterator<char>()};
    assert(!iptvBytes.empty());
    const auto nativeOpens = transport.openCount;
    const auto nativeCloses = transport.closeCount;
    const auto issueIptv = [&] {
        MediaSessionIssuanceRequest request;
        request.actorId = "actor_live_runtime";
        request.backendId = BackendId;
        request.resourceKind = "live-channel";
        request.resourceId = "iptv-fixture-entry";
        request.presentationProfileId = "live-stream-negotiating";
        request.providerId = "iptv-http";
        return issuance.issue(request);
    };
    auto client = browserCapabilities();
    client.protocols.push_back(MediaDeliveryProtocol::Progressive);
    const std::string iptvOutput = workspaceRoot + "/iptv-test.fmp4";
    int iptvWorkerStarts = 0;
    bool expectMp4Input = false;
    LiveMediaSessionRuntime iptvRuntime(
        sessions, providerRuntime, workspaceRoot, {},
        [&](const std::vector<std::string>& argv, const std::string& workingDirectory,
            const std::string& logPath, int fd) {
            ++iptvWorkerStarts;
            assert(fd >= 0);
            assert(pair(argv, "-i", "pipe:0"));
            assert(pair(argv, "-f", expectMp4Input ? "mov" : "mpegts"));
            if (expectMp4Input) assert(pair(argv, "-protocol_whitelist", "pipe"));
            assert(pair(argv, "-map_metadata", "-1"));
            for (const auto& arg : argv)
                assert(arg.find("synthetic-secret") == std::string::npos &&
                       arg.find("http://") == std::string::npos);
            auto fixtureArgv = argv;
            fixtureArgv.back() = iptvOutput;
            return MediaProcessRunner().spawnLogged(fixtureArgv, workingDirectory, logPath, fd);
        },
        {}, {}, forcedSoftwarePolicy());
    {
        IptvHttpFixture fixture(iptvBytes);
        auto issued = issueIptv();
        assert(issued.issued);
        auto provision = iptvRuntime.provisionHttpStream(
            issued.session.sessionId, issued.session.workspaceId,
            issued.session.leaseId, issued.session.grantId,
            BackendId, fixture.locator(), client);
        assert(provision.ready && iptvWorkerStarts == 1);
        assert(provision.presentation.videoAction == MediaTrackAction::Copy);
        assert(sessions.updateProvisioningPresentationProfile(
            issued.session.sessionId, provision.presentation.profileId));
        assert(sessions.activateBundle(issued.session.sessionId));
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
        while (iptvRuntime.activeCount() && std::chrono::steady_clock::now() < deadline) {
            iptvRuntime.reapInactive(60);
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
        assert(iptvRuntime.activeCount() == 0);
        const auto stored = sessions.findSession(issued.session.sessionId);
        assert(stored && stored->state == "ended");
        assert(stored->terminalReason == "live_worker_exited");
        assert(!std::filesystem::exists(
            std::filesystem::path(workspaceRoot) / issued.session.workspaceId));
        fixture.verifySingleRequest();
        const auto probe = MediaProcessRunner().runAndCapture({
            "/usr/bin/ffprobe", "-v", "error", "-show_entries", "stream=codec_name",
            "-of", "csv=p=0", iptvOutput
        }, workspaceRoot, std::chrono::seconds(5), 16384);
        assert(probe.success && probe.output.find("h264") != std::string::npos &&
            probe.output.find("aac") != std::string::npos);
        const auto decode = MediaProcessRunner().runAndCapture({
            "/usr/bin/ffmpeg", "-nostdin", "-v", "error", "-i", iptvOutput,
            "-f", "null", "-"
        }, workspaceRoot, std::chrono::seconds(5), 16384);
        assert(decode.success && decode.output.empty());
    }
    {
        IptvHttpFixture fixture("#EXTM3U\n#EXT-X-TARGETDURATION:2\n#EXT-X-KEY:METHOD=SAMPLE-AES,URI=\"private.key\"\n#EXTINF:2,\nsegment.ts\n");
        auto issued = issueIptv();
        assert(issued.issued);
        const auto provision = iptvRuntime.provisionHttpStream(
            issued.session.sessionId, issued.session.workspaceId,
            issued.session.leaseId, issued.session.grantId,
            BackendId, fixture.locator(), client);
        assert(!provision.ready && provision.reasonCode == "iptv_hls_input_not_available");
        assert(iptvWorkerStarts == 1);
        const auto stored = sessions.findSession(issued.session.sessionId);
        assert(stored && stored->state == "failed");
        assert(stored->terminalReason == "iptv_hls_input_not_available");
        fixture.verifySingleRequest();
    }
    {
        std::filesystem::remove(iptvOutput);
        IptvHttpFixture fixture(iptvBytes, true);
        auto issued = issueIptv();
        assert(issued.issued);
        const auto provision = iptvRuntime.provisionHttpStream(
            issued.session.sessionId, issued.session.workspaceId,
            issued.session.leaseId, issued.session.grantId,
            BackendId, fixture.locator(), client);
        assert(provision.ready && iptvWorkerStarts == 2);
        assert(sessions.updateProvisioningPresentationProfile(
            issued.session.sessionId, provision.presentation.profileId));
        assert(sessions.activateBundle(issued.session.sessionId));
        assert(iptvRuntime.stop(issued.session.sessionId, "client_closed"));
        assert(iptvRuntime.activeCount() == 0);
        const auto stored = sessions.findSession(issued.session.sessionId);
        assert(stored && stored->state == "ended" && stored->terminalReason == "client_closed");
        assert(!std::filesystem::exists(
            std::filesystem::path(workspaceRoot) / issued.session.workspaceId));
        fixture.verifySingleRequest();
        assert(fixture.disconnected());
    }
    {
        IptvHttpFixture fixture(iptvBytes, true);
        LiveMediaSessionController controller(sessions, issuance, providerRuntime, workspaceRoot);
        const std::string source(32, 'a'), generation(32, 'b');
        const std::string entry = "iptv_" + std::string(32, 'c');
        const std::string identity = "iptv:" + source + ":" + generation + ":" + entry;
        const auto body = [&](const std::string& id) {
            return "{\"resourceKind\":\"live-channel\",\"backendId\":\"default\",\"channelId\":\"" +
                id + R"(","capabilities":{"protocols":["progressive"],"containers":["fmp4"],
                "videoCodecs":["h264"],"audioCodecs":["aac"],"supportsByteRanges":false,
                "maxVideoWidth":1920,"maxVideoHeight":1080,"maxAudioChannels":2}})";
        };
        int resolved = 0;
        bool stale = true;
        const auto resolver = [&](const std::string& backend,
            const vdrsuite::iptv::PlaybackIdentity& id) -> vdrsuite::iptv::PlaybackLocator {
            assert(backend == BackendId && id.sourceId == source &&
                id.generation == generation && id.entryId == entry);
            ++resolved;
            if (stale) return {409, "iptv_catalog_changed", {}};
            return {200, "", fixture.locator()};
        };
        const std::string actor = "actor_live_runtime";
        assert(controller.handleIptvRequest(body(identity), actor, "foreign", resolver).statusCode == 403);
        assert(controller.handleIptvRequest(body("http://example.test/a"), actor, BackendId, resolver).statusCode == 400);
        assert(resolved == 0);
        assert(controller.handleIptvRequest(body(identity), actor, BackendId, resolver).statusCode == 409);
        stale = false;
        const auto created = controller.handleIptvRequest(body(identity), actor, BackendId, resolver);
        assert(created.statusCode == 201 && resolved == 2);
        assert(created.body.find("synthetic-secret") == std::string::npos);
        assert(created.body.find("http://") == std::string::npos);
        const auto idStart = created.body.find("\"id\":\"") + 6;
        const auto id = created.body.substr(idStart, created.body.find('"', idStart) - idStart);
        assert(created.body.find("/api/v1/media/sessions/" + id + "/live/stream.mp4") != std::string::npos);
        assert(created.headers.at("Set-Cookie").find("Path=/api/v1/media/sessions/" + id) != std::string::npos);
        const auto stored = sessions.findSession(id);
        assert(stored && stored->actorId == actor && stored->backendId == BackendId &&
            stored->resourceId == identity && stored->resourceKind == "live-channel");
        assert(controller.usesIptvBrowserTransport(id));
        const std::string stop = "{\"operation\":\"stop\",\"resourceKind\":\"live-channel\","
            "\"backendId\":\"default\",\"sessionId\":\"" + id + "\"}";
        assert(controller.handleIptvRequest(stop, actor, "foreign", resolver).statusCode == 403);
        assert(controller.handleIptvRequest(stop, "another_actor", BackendId, resolver).statusCode == 403);
        const auto stopped = controller.handleIptvRequest(stop, actor, BackendId, {});
        assert(stopped.statusCode == 200);
        assert(stopped.headers.at("Set-Cookie").find("Path=/api/v1/media/sessions/" + id) != std::string::npos);
        assert(!controller.usesIptvBrowserTransport(id));
        assert(sessions.findSession(id)->state == "ended");
        fixture.verifySingleRequest();
        assert(fixture.disconnected());

        const std::string master = "#EXTM3U\n"
            "#EXT-X-STREAM-INF:BANDWIDTH=120000,CODECS=\"mp4a.40.2\"\naudio.m3u8\n"
            "#EXT-X-STREAM-INF:BANDWIDTH=8000000,RESOLUTION=3840x2160\nuhd.m3u8\n"
            "#EXT-X-STREAM-INF:BANDWIDTH=5000000,RESOLUTION=1920x1080\nfull.m3u8\n"
            "#EXT-X-STREAM-INF:BANDWIDTH=1000000,RESOLUTION=1280x720\nlow.m3u8\n"
            "#EXT-X-STREAM-INF:CODECS=\"avc1.4d401f,mp4a.40.2\",RESOLUTION=1280x720,BANDWIDTH=2500000\nhd.m3u8\n"
            "#EXT-X-STREAM-INF:BANDWIDTH=700000,RESOLUTION=854x480\nsd.m3u8\n";
        const std::string media = "#EXTM3U\n#EXT-X-TARGETDURATION:1\n#EXTINF:1,\nchunk.ts\n#EXT-X-ENDLIST\n";
        // Go through the browser controller. Only the chosen playlist may
        // be requested and neither its URI nor the master URL may escape.
        IptvHttpFixture quality(std::vector<IptvHttpFixture::Reply>{
            {"/live?token=synthetic-secret", master, false, 200, {}},
            {"/hd.m3u8", media, false, 200, {}},
            {"/chunk.ts", iptvBytes, true, 200, {}}
        });
        auto preferred = body(identity);
        preferred.insert(1, "\"hlsQuality\":\"720p\",");
        const auto chosen = controller.handleIptvRequest(preferred, actor, BackendId,
            [&](const std::string&, const vdrsuite::iptv::PlaybackIdentity&) {
                return vdrsuite::iptv::PlaybackLocator{200,"",quality.locator()};
            });
        assert(chosen.statusCode == 201 && chosen.body.find(".m3u8") == std::string::npos);
        const auto begin = chosen.body.find("\"id\":\"") + 6;
        const auto chosenId = chosen.body.substr(begin, chosen.body.find('"', begin)-begin);
        auto closeChosen = stop;
        closeChosen.replace(closeChosen.find(id), id.size(), chosenId);
        assert(controller.handleIptvRequest(closeChosen, actor, BackendId, {}).statusCode == 200);
        quality.verifyRequests(3);
        assert(quality.disconnected());
        const auto checkVariant = [&](int maxHeight, int preferredHeight, const std::string& path) {
            IptvHttpFixture check(std::vector<IptvHttpFixture::Reply>{
                {"/live?token=synthetic-secret", master, false, 200, {}},
                {path, media, false, 200, {}},
                {"/chunk.ts", iptvBytes, false, 200, {}}
            });
            auto input = vdrsuite::iptv::IptvLiveHttpInput::open(check.locator(),1920,maxHeight,preferredHeight);
            assert(input);
            const int fd = input->takeReadFd();
            assert(readIptvInput(fd, iptvBytes.size()+1) == iptvBytes);
            assert(input->failureReason().empty());
            ::close(fd);
            check.verifyRequests(3);
        };
        checkVariant(1080, 0, "/full.m3u8");
        checkVariant(1080, 480, "/sd.m3u8");
        checkVariant(360, 0, "/sd.m3u8");
        std::cout << "IPTV_HLS_QUALITY=PASS" << std::endl;
    }
    std::cout << "IPTV_BROWSER_LIVE_CONTROLLER=PASS" << std::endl;
    // Redirected master -> relative media playlist -> relative TS segment.
    // The full MediaSession worker decodes HLS-origin TS through the same FD
    // and FFmpeg path as direct HTTP TS, without exposing any origin URI.
    {
        std::filesystem::remove(iptvOutput);
        IptvHttpFixture fixture(std::vector<IptvHttpFixture::Reply>{
            {"/live?token=synthetic-secret", "", false, 302, "Location: /nested/master.m3u8\r\n"},
            {"/nested/master.m3u8", "#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=2000000\nv/index.m3u8?token=variant\n", false, 200, {}},
            {"/nested/v/index.m3u8?token=variant", "#EXTM3U\n#EXT-X-TARGETDURATION:2\n#EXTINF:2,\n../segment.ts?token=segment\n#EXT-X-ENDLIST\n", false, 200, {}},
            {"/nested/segment.ts?token=segment", iptvBytes, false, 200, {}}
        });
        auto issued = issueIptv();
        assert(issued.issued);
        auto provision = iptvRuntime.provisionHttpStream(
            issued.session.sessionId, issued.session.workspaceId,
            issued.session.leaseId, issued.session.grantId,
            BackendId, fixture.locator(), client);
        assert(provision.ready && iptvWorkerStarts == 3);
        assert(provision.presentation.videoAction == MediaTrackAction::Copy);
        assert(sessions.updateProvisioningPresentationProfile(issued.session.sessionId, provision.presentation.profileId));
        assert(sessions.activateBundle(issued.session.sessionId));
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
        while (iptvRuntime.activeCount() && std::chrono::steady_clock::now() < deadline) {
            iptvRuntime.reapInactive(60);
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
        assert(iptvRuntime.activeCount() == 0);
        assert(sessions.findSession(issued.session.sessionId)->state == "ended");
        fixture.verifyRequests(4);
        const auto decode = MediaProcessRunner().runAndCapture({
            "/usr/bin/ffmpeg", "-nostdin", "-v", "error", "-i", iptvOutput,
            "-f", "null", "-"
        }, workspaceRoot, std::chrono::seconds(5), 16384);
        assert(decode.success && decode.output.empty());
    }
    {
        std::filesystem::remove(iptvOutput);
        const auto file = workspaceRoot + "/input-fragmented.mp4";
        const auto generatedMp4 = MediaProcessRunner().runAndCapture({
            "/usr/bin/ffmpeg", "-v", "error", "-y", "-f", "mpegts", "-i",
            "core/daemon/tests/fixtures/live-progressive-720p50.mpegts",
            "-c", "copy", "-bsf:a", "aac_adtstoasc", "-movflags",
            "+empty_moov+default_base_moof+frag_keyframe", "-f", "mp4", file
        }, std::filesystem::current_path().string(), std::chrono::seconds(10), 16384);
        assert(generatedMp4.success);
        std::ifstream origin(file, std::ios::binary);
        const std::string bytes{std::istreambuf_iterator<char>(origin), std::istreambuf_iterator<char>()};
        const auto moof = bytes.find("moof");
        assert(moof != std::string::npos && moof > 4);
        const std::string playlist = "#EXTM3U\n#EXT-X-TARGETDURATION:1\n"
            "#EXT-X-MAP:URI=\"init.mp4\"\n#EXTINF:1,\nmedia.m4s\n#EXT-X-ENDLIST\n";
        IptvHttpFixture fixture(std::vector<IptvHttpFixture::Reply>{
            {"/live?token=synthetic-secret", playlist, false, 200, {}},
            {"/init.mp4", bytes.substr(0,moof-4), false, 200, {}},
            {"/media.m4s", bytes.substr(moof-4), false, 200, {}}
        });
        expectMp4Input = true;
        auto issued = issueIptv();
        assert(issued.issued);
        auto provision = iptvRuntime.provisionHttpStream(
            issued.session.sessionId, issued.session.workspaceId,
            issued.session.leaseId, issued.session.grantId,
            BackendId, fixture.locator(), client);
        assert(provision.ready && iptvWorkerStarts == 4);
        assert(provision.presentation.videoAction == MediaTrackAction::Copy);
        assert(sessions.updateProvisioningPresentationProfile(issued.session.sessionId, provision.presentation.profileId));
        assert(sessions.activateBundle(issued.session.sessionId));
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
        while (iptvRuntime.activeCount() && std::chrono::steady_clock::now() < deadline) {
            iptvRuntime.reapInactive(60);
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
        assert(iptvRuntime.activeCount() == 0);
        assert(sessions.findSession(issued.session.sessionId)->state == "ended");
        fixture.verifyRequests(3);
        assert(provision.source.container == MediaContainer::Fmp4);
        const auto tracks = MediaProcessRunner().runAndCapture({
            "/usr/bin/ffprobe", "-v", "error", "-show_entries", "stream=codec_name",
            "-of", "csv=p=0", iptvOutput
        }, workspaceRoot, std::chrono::seconds(5), 16384);
        assert(tracks.success && tracks.output.find("h264") != std::string::npos &&
            tracks.output.find("aac") != std::string::npos);
        const auto decode = MediaProcessRunner().runAndCapture({
            "/usr/bin/ffmpeg", "-nostdin", "-v", "error", "-i", iptvOutput,
            "-f", "null", "-"
        }, workspaceRoot, std::chrono::seconds(5), 16384);
        assert(decode.success && decode.output.empty());
        expectMp4Input = false;
        IptvHttpFixture malformed(std::vector<IptvHttpFixture::Reply>{
            {"/live?token=synthetic-secret", playlist, false, 200, {}},
            {"/init.mp4", bytes.substr(0,moof-5), false, 200, {}}
        });
        auto invalid = vdrsuite::iptv::IptvLiveHttpInput::open(malformed.locator());
        assert(invalid);
        const int reader = invalid->takeReadFd();
        assert(readIptvInput(reader, 1).empty());
        assert(invalid->failureReason() == "iptv_hls_input_not_available");
        ::close(reader);
        malformed.verifyRequests(2);

        auto live = playlist.substr(0, playlist.find("#EXT-X-ENDLIST"));
        auto changed = playlist;
        changed.replace(changed.find("init.mp4"), 8, "new-init.mp4");
        IptvHttpFixture replacement(std::vector<IptvHttpFixture::Reply>{
            {"/live?token=synthetic-secret", live, false, 200, {}},
            {"/init.mp4", bytes.substr(0,moof-4), false, 200, {}},
            {"/media.m4s", bytes.substr(moof-4), false, 200, {}},
            {"/live?token=synthetic-secret", changed, false, 200, {}}
        });
        auto rolling = vdrsuite::iptv::IptvLiveHttpInput::open(replacement.locator());
        assert(rolling);
        const int stream = rolling->takeReadFd();
        assert(readIptvInput(stream, bytes.size()+1) == bytes);
        assert(rolling->failureReason() == "iptv_hls_input_not_available");
        ::close(stream);
        replacement.verifyRequests(4);
        std::cout << "IPTV_HLS_FMP4=PASS" << std::endl;
    }
    {
        const auto playlist = [](int seq, const std::string& segments, bool ended) {
            return "#EXTM3U\n#EXT-X-TARGETDURATION:1\n#EXT-X-MEDIA-SEQUENCE:" +
                std::to_string(seq) + "\n" + segments + (ended ? "#EXT-X-ENDLIST\n" : "");
        };
        {
            IptvHttpFixture cold(std::vector<IptvHttpFixture::Reply>{
                {"/live?token=synthetic-secret", playlist(0,"",false),false,200,{}},
                {"/live?token=synthetic-secret", playlist(42,"#EXTINF:1,\n42.ts\n",true),false,200,{}},
                {"/42.ts",iptvBytes,false,200,{}}
            });
            auto warmed = vdrsuite::iptv::IptvLiveHttpInput::open(cold.locator());
            assert(warmed);
            const int coldFd = warmed->takeReadFd();
            assert(readIptvInput(coldFd,iptvBytes.size()*2)==iptvBytes);
            ::close(coldFd);
            cold.verifyRequests(3);
        }
        {
            const IptvHttpFixture::Reply waiting{"/live?token=synthetic-secret",playlist(0,"",false),false,200,{}};
            IptvHttpFixture empty(std::vector<IptvHttpFixture::Reply>(4,waiting));
            auto stalled = vdrsuite::iptv::IptvLiveHttpInput::open(empty.locator());
            assert(stalled);
            const int emptyFd = stalled->takeReadFd();
            assert(readIptvInput(emptyFd,188).empty());
            assert(stalled->failureReason()=="iptv_hls_no_segments");
            ::close(emptyFd);
            empty.verifyRequests(4);
        }
        // Refresh a sliding live window exactly once; repeated segment 101
        // is not downloaded twice even though its URI changed on refresh.
        IptvHttpFixture fixture(std::vector<IptvHttpFixture::Reply>{
            {"/live?token=synthetic-secret", playlist(100, "#EXTINF:1,\n100.ts\n#EXTINF:1,\n101.ts\n", false), false, 200, {}},
            {"/100.ts", iptvBytes, false, 200, {}},
            {"/101.ts", iptvBytes, false, 200, {}},
            {"/live?token=synthetic-secret", playlist(101, "#EXTINF:1,\n101.ts?changed\n#EXTINF:1,\n102.ts\n", true), false, 200, {}},
            {"/102.ts", iptvBytes, false, 200, {}}
        });
        auto input = vdrsuite::iptv::IptvLiveHttpInput::open(fixture.locator());
        assert(input);
        const int fd = input->takeReadFd();
        assert(readIptvInput(fd, iptvBytes.size()*4) == iptvBytes+iptvBytes+iptvBytes);
        assert(input->failureReason().empty());
        ::close(fd);
        fixture.verifyRequests(5);
    }
    {
        IptvHttpFixture fixture(std::vector<IptvHttpFixture::Reply>{
            {"/live?token=synthetic-secret", "#EXTM3U\n#EXT-X-TARGETDURATION:30\n#EXTINF:30,\nsegment.ts\n", false, 200, {}},
            {"/segment.ts", iptvBytes, false, 200, {}}
        });
        auto input = vdrsuite::iptv::IptvLiveHttpInput::open(fixture.locator());
        assert(input);
        const int fd = input->takeReadFd();
        assert(readIptvInput(fd, iptvBytes.size()) == iptvBytes);
        const auto stop = std::chrono::steady_clock::now();
        input.reset();
        assert(std::chrono::steady_clock::now()-stop < std::chrono::seconds(5));
        ::close(fd);
        fixture.verifyRequests(2);
    }
    {
        // An origin-controlled non-HTTP reference must not go to a file
        // demuxer. No worker starts or media bytes escape this input.
        IptvHttpFixture fixture("#EXTM3U\n#EXT-X-TARGETDURATION:1\n#EXTINF:1,\nfile:///dev/zero\n#EXT-X-ENDLIST\n");
        auto input = vdrsuite::iptv::IptvLiveHttpInput::open(fixture.locator());
        assert(input);
        const int fd = input->takeReadFd();
        assert(readIptvInput(fd, 1).empty());
        assert(input->failureReason() == "iptv_stream_http_failed");
        ::close(fd);
        fixture.verifySingleRequest();
    }
    {
        // Credentials embedded in the administrator's original URL stay
        // on its origin. A relative segment can use them, an absolute
        // nested segment at a distinct origin must not receive them.
        IptvHttpFixture other(std::vector<IptvHttpFixture::Reply>{
            {"/live?token=synthetic-secret", iptvBytes, false, 200, {}, false, true}
        });
        IptvHttpFixture fixture(std::vector<IptvHttpFixture::Reply>{
            {"/live?token=synthetic-secret", "#EXTM3U\n#EXT-X-TARGETDURATION:1\n#EXTINF:1,\nrelative.ts\n#EXTINF:1,\n"+other.locator()+"\n#EXT-X-ENDLIST\n", false, 200, {}, true, false},
            {"/relative.ts", iptvBytes, false, 200, {}, true, false}
        });
        auto input = vdrsuite::iptv::IptvLiveHttpInput::open("http://fixture:synthetic-secret@"+fixture.locator().substr(7));
        assert(input);
        const int fd = input->takeReadFd();
        assert(readIptvInput(fd, iptvBytes.size()*3) == iptvBytes+iptvBytes);
        assert(input->failureReason().empty());
        ::close(fd);
        fixture.verifyRequests(2);
        other.verifySingleRequest();
    }
    {
        // The original transport gap was an outer playlist over HTTP
        // handing an untrusted HTTPS segment to another demuxer. The exact
        // nested segment must instead fail libcurl peer verification.
        IptvUntrustedTlsFixture tls;
        IptvHttpFixture fixture("#EXTM3U\n#EXT-X-TARGETDURATION:1\n#EXTINF:1,\n"+tls.url()+"\n#EXT-X-ENDLIST\n");
        auto input = vdrsuite::iptv::IptvLiveHttpInput::open(fixture.locator());
        assert(input);
        const int fd = input->takeReadFd();
        assert(readIptvInput(fd, 1).empty());
        assert(input->failureReason() == "iptv_stream_tls_verification_failed");
        ::close(fd);
        fixture.verifySingleRequest();
        tls.verifyRejected();
    }
    {
        // Use an independent fixture IV and compare the entire decoded byte stream.
        const std::string firstKey("0123456789abcdef"), nextKey(16, '\0');
        const auto encrypt = [&](const std::string& key, unsigned char hi, unsigned char lo) {
            unsigned char iv[16]{};
            iv[14] = hi;
            iv[15] = lo;
            std::string encrypted(iptvBytes.size()+16, '\0');
            auto* output = reinterpret_cast<unsigned char*>(encrypted.data());
            auto* ctx = EVP_CIPHER_CTX_new();
            assert(ctx && EVP_EncryptInit_ex(ctx, EVP_aes_128_cbc(), nullptr,
                reinterpret_cast<const unsigned char*>(key.data()), iv) == 1);
            int count = 0, tail = 0;
            assert(EVP_EncryptUpdate(ctx, output, &count,
                reinterpret_cast<const unsigned char*>(iptvBytes.data()), iptvBytes.size()) == 1);
            assert(EVP_EncryptFinal_ex(ctx, output+count, &tail) == 1);
            EVP_CIPHER_CTX_free(ctx);
            encrypted.resize(count+tail);
            return encrypted;
        };
        const std::string header = "#EXTM3U\n#EXT-X-TARGETDURATION:1\n#EXT-X-MEDIA-SEQUENCE:258\n";
        const std::string declaration = "#EXT-X-KEY:METHOD=AES-128,URI=\"key?a=b,c\"\n";
        const std::string playlist = header + declaration +
            "#EXTINF:1,\na.ts\n#EXTINF:1,\nb.ts\n"
            "#EXT-X-KEY:URI=\"key2\",IV=0xABC,KEYFORMAT=\"identity\",METHOD=AES-128\n"
            "#EXTINF:1,\nc.ts\n#EXT-X-KEY:METHOD=NONE\n#EXTINF:1,\nd.ts\n#EXT-X-ENDLIST\n";
        IptvHttpFixture encrypted(std::vector<IptvHttpFixture::Reply>{
            {"/live?token=synthetic-secret", playlist, false, 200, {}},
            {"/key?a=b,c", firstKey, false, 200, {}},
            {"/a.ts", encrypt(firstKey,1,2), false, 200, {}},
            {"/b.ts", encrypt(firstKey,1,3), false, 200, {}},
            {"/key2", nextKey, false, 200, {}},
            {"/c.ts", encrypt(nextKey,10,188), false, 200, {}},
            {"/d.ts", iptvBytes, false, 200, {}}
        });
        auto input = vdrsuite::iptv::IptvLiveHttpInput::open(encrypted.locator());
        assert(input);
        const int fd = input->takeReadFd();
        assert(readIptvInput(fd, iptvBytes.size()*5) == iptvBytes+iptvBytes+iptvBytes+iptvBytes);
        assert(input->failureReason().empty());
        ::close(fd);
        encrypted.verifyRequests(7);

        for (const auto length : {15, 17}) {
            IptvHttpFixture invalid(std::vector<IptvHttpFixture::Reply>{
                {"/live?token=synthetic-secret", header+declaration+"#EXTINF:1,\na.ts\n#EXT-X-ENDLIST\n", false, 200, {}},
                {"/key?a=b,c", std::string(length,'x'), false, 200, {}}
            });
            auto failed = vdrsuite::iptv::IptvLiveHttpInput::open(invalid.locator());
            assert(failed);
            const int reader = failed->takeReadFd();
            assert(readIptvInput(reader, 1).empty());
            assert(failed->failureReason() == "iptv_stream_http_failed");
            ::close(reader);
            invalid.verifyRequests(2);
        }
        // Flip a padding byte through the preceding CBC block. Earlier TS
        // bytes may have streamed already, but finalization must fail.
        auto damaged = encrypt(firstKey,1,2);
        damaged[damaged.size()-17] ^= 1;
        IptvHttpFixture corrupt(std::vector<IptvHttpFixture::Reply>{
            {"/live?token=synthetic-secret", header+declaration+"#EXTINF:1,\na.ts\n#EXT-X-ENDLIST\n", false, 200, {}},
            {"/key?a=b,c", firstKey, false, 200, {}},
            {"/a.ts", damaged, false, 200, {}}
        });
        auto broken = vdrsuite::iptv::IptvLiveHttpInput::open(corrupt.locator());
        assert(broken);
        const int stream = broken->takeReadFd();
        assert(readIptvInput(stream, iptvBytes.size()+1).size() < iptvBytes.size());
        assert(broken->failureReason() == "iptv_stream_http_failed");
        ::close(stream);
        corrupt.verifyRequests(3);

        IptvUntrustedTlsFixture tlsKey;
        IptvHttpFixture untrusted(header+"#EXT-X-KEY:METHOD=AES-128,URI=\""+tlsKey.url()+
            "\"\n#EXTINF:1,\na.ts\n#EXT-X-ENDLIST\n");
        auto rejected = vdrsuite::iptv::IptvLiveHttpInput::open(untrusted.locator());
        assert(rejected);
        const int reader = rejected->takeReadFd();
        assert(readIptvInput(reader, 1).empty());
        assert(rejected->failureReason() == "iptv_stream_tls_verification_failed");
        ::close(reader);
        tlsKey.verifyRejected();
        untrusted.verifySingleRequest();
    }
    std::cout << "IPTV_HLS_AES128=PASS" << std::endl;
    std::cout << "IPTV_HLS_LIVE_MEDIASESSION=PASS" << std::endl;
    assert(transport.openCount == nativeOpens && transport.closeCount == nativeCloses);
    std::cout << "IPTV_HTTP_LIVE_MEDIASESSION=PASS" << std::endl;

    // Real, persistent TS fixtures exercise the production provisioning path
    // and real ffprobe. No encoder or real VDR is needed by these tests.
    struct SourceCase {
        const char* filename;
        bool copy;
        bool limitWidth = false;
        bool hardware = false;
        int delayMs = 0;
        std::size_t prefixBytes = 0;
        bool exactCalibration = false;
    };
    const SourceCase sources[] = {
        {"live-progressive-720p50.mpegts", true},
        {"hbbtv-progressive-h264.mpegts", true},
        {"live-interlaced-1080i50.mpegts", false, false, true},
        {"generated-h264-sd", false},
        {"generated-h264-sd", false, false, true, 0, 0, true},
        {"live-mpeg2.mpegts", false},
        {"live-hevc.mpegts", false},
        {"live-progressive-720p50.mpegts", false, true},
        {nullptr, false},
        // Slow first frame: the old 600 ms probe sees only PSI or no data.
        {"live-progressive-720p50.mpegts", true, false, false, 850, 3 * 188},
        {"live-interlaced-1080i50.mpegts", false, false, true, 850, 0},
        // Real host no_sample at 1408 ms: use the existing aggregate
        // budget for late clean-start data before choosing software.
        {"live-progressive-720p50.mpegts", true, false, false, 1500, 0},
        {"live-interlaced-1080i50.mpegts", false, false, true, 1500, 0}
    };
    std::vector<std::string> playbackArgv;
    std::string playbackBytes;
    timeval playbackReadSlice{};
    unsigned sourceNumber = 0;
    for (const auto& sourceCase : sources) {
        std::string ts;
        if (sourceCase.filename) {
            std::ifstream fixture(std::string(sourceCase.filename) == "generated-h264-sd" ?
                generatedSd : std::string("core/daemon/tests/fixtures/") + sourceCase.filename,
                std::ios::binary);
            assert(fixture.is_open());
            ts.assign(std::istreambuf_iterator<char>(fixture),
                      std::istreambuf_iterator<char>());
            assert(!ts.empty());
        } else {
            // Missing codec parameters must not turn a connected source
            // into a second socket connection or an unavailable session.
            ts.assign(188, '\0');
        }
        transport.socketPath = workspaceRoot + "/probe-" +
            std::to_string(++sourceNumber) + ".sock";
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        assert(transport.socketPath.size() < sizeof(address.sun_path));
        std::memcpy(address.sun_path, transport.socketPath.c_str(),
                    transport.socketPath.size() + 1);
        const int listener = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        assert(listener >= 0);
        assert(::bind(listener, reinterpret_cast<const sockaddr*>(&address),
                      sizeof(address)) == 0);
        assert(::listen(listener, 1) == 0);
        std::thread producer([&] {
            const int client = ::accept(listener, nullptr, nullptr);
            assert(client >= 0);
            std::size_t offset = 0;
            const auto sendUntil = [&](std::size_t end) {
                assert(end <= ts.size());
                while (offset < end) {
                    const auto n = ::send(client, ts.data() + offset,
                                          end - offset, MSG_NOSIGNAL);
                    if (n < 0 && errno == EINTR) continue;
                    assert(n > 0);
                    offset += static_cast<std::size_t>(n);
                }
            };
            if (sourceCase.delayMs > 0) {
                sendUntil(sourceCase.prefixBytes);
                std::this_thread::sleep_for(
                    std::chrono::milliseconds(sourceCase.delayMs));
            }
            sendUntil(ts.size());
            ::close(client);
        });
        std::string received;
        std::vector<std::string> workerArgv;
        timeval readSlice{};
        MediaTranscodePolicyConfig autoConfig;
        autoConfig.vaapiAvailable = true;
        autoConfig.calibrationProfileValid = true;
        if (sourceCase.exactCalibration)
            autoConfig.liveNativeVaapiSpeeds[sdFormat.nativeCalibrationKey()] = 8.0;
        MediaTranscodePerformanceSamples sw;
        sw[MediaTranscodeWorkload::Deinterlace][MediaSoftwareEncoderPreset::Veryfast] = 1.56;
        MediaHardwareTranscodePerformanceSamples hw;
        hw[MediaTranscodeWorkload::Deinterlace][MediaVideoEncoderBackend::Vaapi] = 5.91;
        LiveMediaSessionRuntime copyRuntime(
            sessions, providerRuntime, workspaceRoot, {},
            [&](const std::vector<std::string>& argv, const std::string&,
                const std::string&, int inputFd) {
                assert(inputFd >= 0);
                workerArgv = argv;
                socklen_t size = sizeof(readSlice);
                assert(::getsockopt(inputFd, SOL_SOCKET, SO_RCVTIMEO,
                                    &readSlice, &size) == 0);
                assert(readSlice.tv_sec == 0 && readSlice.tv_usec > 0);
                char buffer[4096];
                const auto deadline = std::chrono::steady_clock::now() +
                    std::chrono::seconds(3);
                while (true) {
                    const auto n = ::read(inputFd, buffer, sizeof(buffer));
                    if (n < 0 && (errno == EINTR || errno == EAGAIN ||
                                  errno == EWOULDBLOCK) &&
                        std::chrono::steady_clock::now() < deadline) continue;
                    assert(n >= 0);
                    if (n == 0) break;
                    received.append(buffer, static_cast<std::size_t>(n));
                }
                return spawnIdleWorker();
            },
            [](pid_t pid, std::chrono::milliseconds) { return terminateWorker(pid); },
            {}, MediaTranscodePolicy(autoConfig, sw, hw));
        const auto opensBeforeCopy = transport.openCount;
        const auto closesBeforeCopy = transport.closeCount;
        auto issued = issueLive(issuance);
        assert(issued.issued);
        auto client = browserCapabilities();
        if (sourceCase.limitWidth) client.maxVideoWidth = 640;
        std::ostringstream startupLog;
        auto* oldLog = std::cerr.rdbuf(startupLog.rdbuf());
        const auto provision = copyRuntime.provisionHls(
            issued.session.sessionId, issued.session.workspaceId,
            issued.session.leaseId, issued.session.grantId,
            preparation, client);
        std::cerr.rdbuf(oldLog);
        assert(provision.ready);
        const auto log = startupLog.str();
        assert(log.find("live_startup session_id=" + issued.session.sessionId) != std::string::npos);
        assert(log.find("workspace=" + issued.session.workspaceId) != std::string::npos);
        assert(log.find("first_packet_bytes_ms=-1") == std::string::npos);
        assert(log.find("first_probe_ms=-1") == std::string::npos);
        assert(log.find("probe_work_ms=") != std::string::npos);
        assert(log.find("total_provision_ms=") != std::string::npos);
        for (const char* field : {"policy_apply_ms=", "probe_log_ms=",
                "provider_fence_ms=", "provider_agent_lookup_ms=",
                "provider_cursor_ms=", "provider_channels_ms=",
                "provider_discovery_ms=", "provider_ownership_ms=",
                "provider_authority_ms=", "command_plan_ms="}) {
            const auto offset = log.find(field);
            assert(offset != std::string::npos);
            assert(std::stoll(log.substr(offset + std::string(field).size())) >= 0);
        }
        assert(log.find("inherited_socket=1") != std::string::npos);
        assert(log.find(transport.socketPath) == std::string::npos);
        producer.join();
        // A second socket connection would remain queued in this listener.
        const int flags = ::fcntl(listener, F_GETFL);
        assert(flags >= 0 && ::fcntl(listener, F_SETFL, flags | O_NONBLOCK) == 0);
        assert(::accept(listener, nullptr, nullptr) < 0 &&
               (errno == EAGAIN || errno == EWOULDBLOCK));
        ::close(listener);
        assert(transport.openCount == opensBeforeCopy + 1);
        assert(provision.presentation.videoAction ==
               (sourceCase.copy ? MediaTrackAction::Copy : MediaTrackAction::Transcode));
        assert(provision.presentation.audioAction == MediaTrackAction::Transcode);
        assert(provision.presentation.deinterlaceVideo == !sourceCase.copy);
        assert(provision.presentation.videoTranscodeWorkload ==
               (sourceCase.copy ? MediaTranscodeWorkload::None : MediaTranscodeWorkload::Deinterlace));
        assert(pair(workerArgv, "-i", "pipe:0"));
        assert(pair(workerArgv, "-rw_timeout", "5000000"));
        assert(pair(workerArgv, "-c:v", sourceCase.copy ? "copy" :
            sourceCase.hardware ? "h264_vaapi" : "libx264"));
        assert(pair(workerArgv, "-c:a", "aac"));
        assert(contains(workerArgv, "-vf") == !sourceCase.copy);
        assert(contains(workerArgv, "+nobuffer") ==
            (!sourceCase.copy && !sourceCase.hardware));
        assert(received == ts);
        if (sourceNumber == 1) {
            playbackArgv = workerArgv;
            playbackBytes = ts;
            playbackReadSlice = readSlice;
        }
        assert(copyRuntime.stop(issued.session.sessionId, "live_test_stop"));
        assert(copyRuntime.activeCount() == 0);
        assert(transport.closeCount == closesBeforeCopy + 1);
        assert(!std::filesystem::exists(
            std::filesystem::path(workspaceRoot) / issued.session.workspaceId));
        assert(::unlink(transport.socketPath.c_str()) == 0);
    }

    // Exercise FFmpeg itself with the exact selected copy command and
    // inherited-socket read policy. Keep the sender open but stop sending:
    // a real worker must finish around the established five-second timeout,
    // while still producing decodable 720p50 H.264 + stereo AAC.
    assert(!playbackArgv.empty() && !playbackBytes.empty());
    const std::string outputPath = workspaceRoot + "/timeout.fmp4";
    playbackArgv.back() = outputPath; // regular file instead of the gateway FIFO
    int pairFds[2];
    assert(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, pairFds) == 0);
    assert(::setsockopt(pairFds[1], SOL_SOCKET, SO_RCVTIMEO,
                       &playbackReadSlice, sizeof(playbackReadSlice)) == 0);
    const auto started = std::chrono::steady_clock::now();
    const auto worker = MediaProcessRunner().spawnLogged(
        playbackArgv, workspaceRoot, workspaceRoot + "/timeout.log", pairFds[1]);
    assert(worker > 0);
    ::close(pairFds[1]);
    std::size_t sent = 0;
    while (sent < playbackBytes.size()) {
        const auto n = ::send(pairFds[0], playbackBytes.data() + sent,
                              playbackBytes.size() - sent, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        assert(n > 0);
        sent += static_cast<std::size_t>(n);
    }
    int workerStatus = 0;
    bool workerExited = false;
    const auto timeoutDeadline = started + std::chrono::seconds(15);
    while (std::chrono::steady_clock::now() < timeoutDeadline) {
        const auto waited = ::waitpid(worker, &workerStatus, WNOHANG);
        if (waited == worker) { workerExited = true; break; }
        assert(waited == 0 || (waited < 0 && errno == EINTR));
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    if (!workerExited) MediaProcessRunner().terminateAndWait(worker, std::chrono::milliseconds(500));
    ::close(pairFds[0]);
    assert(workerExited);
    assert(std::chrono::steady_clock::now() - started >= std::chrono::seconds(4));
    assert(WIFEXITED(workerStatus));
    const auto outputProbe = MediaProcessRunner().runAndCapture({
        "/usr/bin/ffprobe", "-v", "error", "-show_entries",
        "stream=codec_name,width,height,field_order,r_frame_rate,channels",
        "-of", "compact=p=0:nk=0", outputPath
    }, workspaceRoot, std::chrono::seconds(5), 16384);
    assert(outputProbe.success);
    assert(outputProbe.output.find("codec_name=h264") != std::string::npos);
    assert(outputProbe.output.find("width=1280") != std::string::npos);
    assert(outputProbe.output.find("height=720") != std::string::npos);
    assert(outputProbe.output.find("field_order=progressive") != std::string::npos);
    assert(outputProbe.output.find("r_frame_rate=50/1") != std::string::npos);
    assert(outputProbe.output.find("codec_name=aac") != std::string::npos);
    assert(outputProbe.output.find("channels=2") != std::string::npos);
    const auto decoded = MediaProcessRunner().runAndCapture({
        "/usr/bin/ffmpeg", "-nostdin", "-v", "error", "-i", outputPath,
        "-f", "null", "-"
    }, workspaceRoot, std::chrono::seconds(5), 16384);
    assert(decoded.success);
    assert(decoded.output.empty());

    std::filesystem::remove_all(workspaceRoot);
    return 0;
}
