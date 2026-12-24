#include "BackendAgentClient.h"
#include "BackendAgentCommandClient.h"
#include "BackendAgentRecordingMarksModify.h"
#include "BackendAgentRecordingCut.h"
#include "BackendAgentMediaImportRuntime.h"
#include "BackendAgentMediaShrinkAuthorization.h"
#include "LocalMediaShrinkAgentExecutor.h"
#include "ProtectedMediaShrinkAgentExecutor.h"
#include "AddonInstallSnapshot.h"
#include "MediaShrinkAgentCommand.h"
#include "MediaToolsAgentExecutor.h"
#include "MediaImport.h"
#include "SuiteBridgeNativeTimerCreateTransport.h"
#include "SuiteBridgeNativeTimerDeleteTransport.h"
#include "SuiteBridgeNativeTimerModifyTransport.h"
#include "SuiteBridgeRecordingMarksModifyTransport.h"
#include "SuiteBridgeRecordingCutTransport.h"
#include "SuiteBridgeLocalControlTransport.h"
#include "SuiteBridgeSvdrpTransport.h"
#include "SuiteBridgeHandshakeService.h"
#include "SuiteBridgeOsdFrameSource.h"
#include "LegacyOsdInputDomain.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <chrono>
#include <filesystem>
#include <sys/stat.h>
#include <fcntl.h>
#include <sys/inotify.h>
#include <unistd.h>
#include <iostream>
#include <memory>
#include <string>
#include <stdexcept>

namespace
{
std::atomic<bool> StopRequested(false);

// A root-owned, invocation-specific notification is consumed only between
// synchronous command cycles. A new systemd instance cannot replay it.
bool namespaceRefreshRequested(const std::string& invocation)
{
    if (invocation.size() != 32) return false;
    const int fd = ::open("/run/vdr-suite-media-reload",
                          O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return false;
    struct stat status{};
    char bytes[33];
    const bool match = ::fstat(fd, &status) == 0 && S_ISREG(status.st_mode) &&
        status.st_uid == 0 && !(status.st_mode & 0022) && status.st_nlink == 1 &&
        status.st_size == 33 && ::read(fd, bytes, sizeof(bytes)) == 33 &&
        bytes[32] == '\n' && invocation.compare(0, 32, bytes, 32) == 0;
    ::close(fd);
    return match;
}

void handleSignal(int signal)
{
    if (signal == SIGINT || signal == SIGTERM) StopRequested.store(true);
}

bool loopbackHost(const std::string& host)
{
    return host == "127.0.0.1" || host == "::1" || host == "localhost";
}

bool portNumber(const std::string& value, std::uint16_t& port)
{
    if (value.empty()) return false;
    errno = 0;
    char* end = nullptr;
    const unsigned long parsed = std::strtoul(value.c_str(), &end, 10);
    if (errno != 0 || end == value.c_str() || *end != '\0' ||
        parsed == 0 || parsed > 65535) return false;
    port = static_cast<std::uint16_t>(parsed);
    return true;
}

void usage()
{
    std::cerr
        << "usage: vdr-suite-backend-agent [--config PATH] "
           "[--once | --rotate-credential] "
           "[--native-probe --suitebridge-host LOOPBACK "
           "--suitebridge-port PORT] [--enable-media-import] "
           "[--enable-media-shrink --media-shrink-state-dir ABSOLUTE]" << std::endl;
}
}

int main(int argc, char** argv)
{
    std::string configPath = "/etc/vdr-suite/backend-agent.conf";
    bool once = false;
    bool rotateCredential = false;
    bool nativeProbe = false;
    bool enableMediaImport = false;
    bool enableMediaShrink = false;
    std::string shrinkStateDirectory;
    std::string suiteBridgeHost;
    std::uint16_t suiteBridgePort = 0;
    for (int index = 1; index < argc; ++index)
    {
        const std::string argument = argv[index];
        if (argument == "--config" && index + 1 < argc)
        {
            configPath = argv[++index];
        }
        else if (argument == "--once")
        {
            once = true;
        }
        else if (argument == "--rotate-credential")
        {
            rotateCredential = true;
        }
        else if (argument == "--native-probe")
        {
            nativeProbe = true;
        }
        else if (argument == "--enable-media-import")
        {
            enableMediaImport = true;
        }
        else if (argument == "--enable-media-shrink")
        {
            enableMediaShrink = true;
        }
        else if (argument == "--media-shrink-state-dir" && index + 1 < argc)
        {
            shrinkStateDirectory = argv[++index];
        }
        else if (argument == "--suitebridge-host" && index + 1 < argc)
        {
            suiteBridgeHost = argv[++index];
        }
        else if (argument == "--suitebridge-port" && index + 1 < argc)
        {
            if (!portNumber(argv[++index], suiteBridgePort))
            {
                usage();
                return 64;
            }
        }
        else
        {
            usage();
            return 64;
        }
    }
    if ((once && rotateCredential) ||
        ((enableMediaImport || enableMediaShrink) &&
         (nativeProbe || once || rotateCredential)) ||
        (enableMediaShrink != !shrinkStateDirectory.empty()))
    {
        usage();
        return 64;
    }
    if (nativeProbe)
    {
        if (!loopbackHost(suiteBridgeHost) || suiteBridgePort == 0)
        {
            std::cerr << "native probe requires an explicit loopback SuiteBridge host and port" << std::endl;
            return 78;
        }
    }
    else if (!suiteBridgeHost.empty() || suiteBridgePort != 0)
    {
        usage();
        return 64;
    }

    BackendAgentClientConfig config;
    std::string reason;
    if (!BackendAgentClientRuntime::loadConfig(configPath, config, reason))
    {
        std::cerr << "Backend Agent configuration rejected: " << reason << std::endl;
        return 78;
    }

    // One typed profile shared by this Agent's import and shrink workflows.
    // Defaults preserve the existing behavior on a configured yaVDR host.
    const vdrsuite::mediatools::MediaToolExecutables mediaTools{
        config.mediaFfmpegPath, config.mediaFfprobePath, config.mediaVdrPath,
        config.mediaEncoding};
    // Existing Agent parser is reused before each new media job.
    const auto currentMediaEncoding = [configPath]() {
        BackendAgentClientConfig latest;
        std::string reason;
        if (!BackendAgentClientRuntime::loadConfig(configPath, latest, reason))
            throw std::runtime_error("invalid_media_encoding_settings");
        return latest.mediaEncoding;
    };

    // The agent's explicit configuration has priority over the private
    // process environment shared by the daemon and the VDR plugin.
    vdrsuite::agent::SuiteBridgeLocalControlTransportConfig localControlConfig;
    if (!config.suiteBridgeControlSocketPath.empty())
    {
        localControlConfig.socketPath = config.suiteBridgeControlSocketPath;
    }
    if (!vdrsuite::agent::validSuiteBridgeControlSocketPath(
            localControlConfig.socketPath))
    {
        std::cerr << "Backend Agent control socket path rejected" << std::endl;
        return 78;
    }

    // Native recording mutations are activated by the binary only when the
    // configured SuiteBridge endpoint is present. Keeping them out of the
    // user-editable COMMAND_TYPES allowlist preserves the established config
    // parser contract while the runtime advertises each command only after
    // live SuiteBridge capability discovery below.
    const bool osdReadOnlyConfiguration = config.commandTypes.empty() &&
        std::find(config.observationDomains.begin(), config.observationDomains.end(),
                  "osd") != config.observationDomains.end();
    if (!config.suiteBridgeHost.empty() && !osdReadOnlyConfiguration)
    {
        if (std::find(
                config.commandTypes.begin(),
                config.commandTypes.end(),
                vdrsuite::agent::kBackendAgentRecordingMarksModifyCommandType) ==
            config.commandTypes.end())
        {
            config.commandTypes.push_back(
                vdrsuite::agent::kBackendAgentRecordingMarksModifyCommandType);
        }
        if (std::find(
                config.commandTypes.begin(),
                config.commandTypes.end(),
                vdrsuite::agent::kBackendAgentRecordingCutCommandType) ==
            config.commandTypes.end())
        {
            config.commandTypes.push_back(
                vdrsuite::agent::kBackendAgentRecordingCutCommandType);
        }
    }

    std::unique_ptr<vdrsuite::agent::SuiteBridgeNativeTimerCreateTransport>
        nativeTimerCreateTransport;
    std::unique_ptr<vdrsuite::agent::SuiteBridgeNativeTimerDeleteTransport>
        nativeTimerDeleteTransport;
    std::unique_ptr<vdrsuite::agent::SuiteBridgeNativeTimerModifyTransport>
        nativeTimerModifyTransport;
    std::unique_ptr<vdrsuite::agent::SuiteBridgeRecordingMarksModifyTransport>
        recordingMarksModifyTransport;
    std::unique_ptr<vdrsuite::agent::SuiteBridgeRecordingCutTransport>
        recordingCutTransport;
    if (!config.suiteBridgeHost.empty())
    {
        vdrsuite::agent::SuiteBridgeSvdrpTransportConfig timerTransportConfig;
        timerTransportConfig.host = config.suiteBridgeHost;
        timerTransportConfig.port = config.suiteBridgePort;
        nativeTimerCreateTransport = std::make_unique<
            vdrsuite::agent::SuiteBridgeNativeTimerCreateTransport>(
                timerTransportConfig);
        nativeTimerDeleteTransport = std::make_unique<
            vdrsuite::agent::SuiteBridgeNativeTimerDeleteTransport>(
                timerTransportConfig);
        // Native UPDATE/TOGGLE executes on VDR's main-thread timer lock.
        // An otherwise healthy, locally busy VDR can exceed the generic
        // 1-second SVDRP reply deadline. Give only MODIFY a realistic
        // bounded budget; an ambiguous timeout is still outcome_unknown
        // and is NEVER dispatched a second time.
        auto modifyTransportConfig = timerTransportConfig;
        modifyTransportConfig.ioTimeout = std::chrono::milliseconds(4000);
        modifyTransportConfig.operationTimeout =
            std::chrono::milliseconds(12000);
        nativeTimerModifyTransport = std::make_unique<
            vdrsuite::agent::SuiteBridgeNativeTimerModifyTransport>(
                modifyTransportConfig);
        recordingMarksModifyTransport = std::make_unique<
            vdrsuite::agent::SuiteBridgeRecordingMarksModifyTransport>(
                timerTransportConfig);
        recordingCutTransport = std::make_unique<
            vdrsuite::agent::SuiteBridgeRecordingCutTransport>(
                timerTransportConfig);
        config.nativeTimerCreateTransport =
            nativeTimerCreateTransport.get();
        config.nativeTimerDeleteTransport =
            nativeTimerDeleteTransport.get();
        config.nativeTimerModifyTransport =
            nativeTimerModifyTransport.get();
        setBackendAgentRecordingCutTransport(recordingCutTransport.get());
        setBackendAgentRecordingMarksModifyTransport(
            recordingMarksModifyTransport.get());
    }

    std::unique_ptr<vdrsuite::agent::SuiteBridgeSvdrpTransport> osdTransport;
    std::unique_ptr<vdrsuite::agent::SuiteBridgeLocalControlTransport>
        osdLocalControlTransport;
    std::unique_ptr<vdrsuite::agent::SuiteBridgePrioritizedLocalTransport>
        osdReadTransport;
    std::unique_ptr<
        vdrsuite::agent::SuiteBridgePrioritizedLegacyOsdInputTransport>
        osdInputTransport;
    std::unique_ptr<vdrsuite::agent::SuiteBridgeOsdFrameSource> osdSource;
    std::uint64_t osdGeneration = 0;
    if (std::find(config.observationDomains.begin(), config.observationDomains.end(),
                  "osd") != config.observationDomains.end() && !config.suiteBridgeHost.empty())
    {
        vdrsuite::agent::SuiteBridgeSvdrpTransportConfig osdConfig;
        osdConfig.host = config.suiteBridgeHost;
        osdConfig.port = config.suiteBridgePort;
        osdTransport =
            std::make_unique<vdrsuite::agent::SuiteBridgeSvdrpTransport>(
                osdConfig);
        osdLocalControlTransport =
            std::make_unique<
                vdrsuite::agent::SuiteBridgeLocalControlTransport>(
                    localControlConfig);
        osdReadTransport =
            std::make_unique<
                vdrsuite::agent::SuiteBridgePrioritizedLocalTransport>(
                    *osdLocalControlTransport,
                    *osdTransport);
        osdInputTransport =
            std::make_unique<
                vdrsuite::agent::SuiteBridgePrioritizedLegacyOsdInputTransport>(
                    *osdReadTransport,
                    *osdLocalControlTransport,
                    *osdTransport);
        config.legacyOsdInputTransport = osdInputTransport.get();
        if (std::find(
                config.commandTypes.begin(),
                config.commandTypes.end(),
                kLegacyOsdInputCommandType) == config.commandTypes.end())
        {
            config.commandTypes.push_back(kLegacyOsdInputCommandType);
        }
        // Interactive OSD input has a three-second dispatch deadline, so it
        // cannot wait for the normal heartbeat cadence. Reuse the existing
        // authenticated command path; SSE wakes it, and the existing fast
        // cadence is retained only as compatibility/recovery when unavailable.
        config.commandPollIntervalMilliseconds = 250;
        config.osdObservationSource = [&](const std::string& backendId, std::uint64_t generation) {
            if (!osdSource || osdGeneration != generation)
            {
                osdGeneration = generation;
                osdSource = std::make_unique<vdrsuite::agent::SuiteBridgeOsdFrameSource>(
                    *osdReadTransport, backendId, generation);
            }
            vdrsuite::agent::SuiteBridgeHandshakeService handshake(*osdReadTransport);
            const auto discovery = handshake.discover();
            return osdSource->read(discovery.compatible()
                ? discovery.discovery : vdrsuite::agent::SuiteBridgeDiscovery{});
        };
    }

    std::unique_ptr<vdrsuite::agent::SuiteBridgeSvdrpTransport>
        nativeCompatibilityTransport;
    std::unique_ptr<vdrsuite::agent::SuiteBridgeLocalControlTransport>
        nativeLocalControlTransport;
    std::unique_ptr<vdrsuite::agent::SuiteBridgePrioritizedNativeProbeTransport>
        nativeTransport;
    if (nativeProbe)
    {
        if (!config.commandTypes.empty())
        {
            std::cerr << "native probe CLI activation requires COMMAND_TYPES to remain empty" << std::endl;
            return 78;
        }
        config.commandTypes = {"vdr.native.probe"};
        vdrsuite::agent::SuiteBridgeSvdrpTransportConfig transportConfig;
        transportConfig.host = suiteBridgeHost;
        transportConfig.port = suiteBridgePort;
        nativeCompatibilityTransport =
            std::make_unique<vdrsuite::agent::SuiteBridgeSvdrpTransport>(
                transportConfig);
        nativeLocalControlTransport =
            std::make_unique<vdrsuite::agent::SuiteBridgeLocalControlTransport>(
                localControlConfig);
        nativeTransport =
            std::make_unique<
                vdrsuite::agent::SuiteBridgePrioritizedNativeProbeTransport>(
                    *nativeLocalControlTransport,
                    *nativeCompatibilityTransport);
        setBackendAgentNativeProbeTransport(nativeTransport.get());
    }

    CurlBackendAgentControlPlaneTransport transport(config);

    // Register the fixed runtime in normal service mode. Its existing
    // availability checks discover package installation/removal on every
    // observation, without restarting an active Agent or granting rights.
    const bool probeNoop = std::find(config.commandTypes.begin(),
        config.commandTypes.end(), "probe.noop") != config.commandTypes.end();
    const bool automaticMediaTools =
        vdrsuite::agent::shouldRegisterMediaToolsAutomatically(
            !once && !rotateCredential && !nativeProbe,
            osdReadOnlyConfiguration, probeNoop);
    BackendAgentClientRuntime* runtimeAccess = nullptr;
    // A single read of the current authenticated Agent context is shared by
    // both optional Media Tools executors. Neither executor caches credentials
    // or a backend generation across command dispatches.
    const auto currentCommandContext = [&runtimeAccess]() {
        BackendAgentCommandClientContext context;
        if (runtimeAccess)
        {
            const auto& state = runtimeAccess->state();
            context.agentId = state.agentId;
            context.credentialSecret = state.credentialSecret;
            context.backendId = state.backendId;
            context.agentInstanceId = runtimeAccess->agentInstanceId();
            context.backendGeneration = state.backendGeneration;
        }
        return context;
    };
    std::unique_ptr<vdrsuite::agent::BackendAgentMediaImportRuntime>
        mediaImportRuntime;
    if (enableMediaImport || automaticMediaTools)
    {
        if (probeNoop)
        {
            std::cerr << "media import cannot be combined with probe.noop"
                      << std::endl;
            return 78;
        }
        mediaImportRuntime = std::make_unique<
            vdrsuite::agent::BackendAgentMediaImportRuntime>(
                "/", config.backendId, config.commandStatePath, transport,
                currentCommandContext,
                [&]() {
                    // Keep the lease and source catalog current while this one
                    // import command runs; never poll a second command.
                    if (!runtimeAccess) return;
                    std::string reason;
                    if (!runtimeAccess->keepMediaImportAlive(reason))
                        std::cerr << "MEDIA_IMPORT_HEARTBEAT_UNAVAILABLE="
                                  << reason << std::endl;
                }, mediaTools, currentMediaEncoding);
        if (!config.suiteBridgeHost.empty()) {
            vdrsuite::agent::SuiteBridgeSvdrpTransportConfig refreshConfig;
            refreshConfig.host = config.suiteBridgeHost;
            refreshConfig.port = config.suiteBridgePort;
            auto refreshTransport = std::make_shared<
                vdrsuite::agent::SuiteBridgeSvdrpTransport>(refreshConfig);
            mediaImportRuntime->setRecordingsRefresh([refreshTransport] {
                const auto reply = refreshTransport->execute(
                    vdrsuite::agent::SuiteBridgeLocalCommand::UpdateRecordings);
                if (reply.replyCode != 250)
                    std::cerr << "MEDIA_IMPORT_VDR_REFRESH=FAILED code="
                              << reply.replyCode << std::endl;
            });
        }
        config.mediaImportExecutor = mediaImportRuntime.get();
        config.commandTypes.push_back(
            vdrsuite::mediatools::kMediaImportCommandType);
        config.commandTypes.push_back(
            vdrsuite::mediatools::kMediaImportReadbackCommandType);
    }
    // HEVC shares the verified local installation. Reuse its private journal
    // under the existing Agent state directory; old CLI overrides still work.
    // An unavailable journal must not stop unrelated Agent functions.
    std::unique_ptr<vdrsuite::mediatools::LocalMediaShrinkReviewStore>
        shrinkReviews;
    std::unique_ptr<vdrsuite::agent::ReceiptRevalidatingMediaShrinkAuthorization>
        shrinkAuthorization;
    std::unique_ptr<vdrsuite::mediatools::NativeProcessRunner>
        shrinkRunner;
    std::unique_ptr<vdrsuite::mediatools::LocalMediaShrinkAgentExecutor>
        shrinkExecutor;
    std::unique_ptr<vdrsuite::mediatools::ProtectedMediaShrinkAgentExecutor>
        protectedShrinkExecutor;
    namespace fs = std::filesystem;
    if (automaticMediaTools && shrinkStateDirectory.empty())
        shrinkStateDirectory =
            (fs::path(config.commandStatePath).parent_path() / "media-shrink").string();
    const fs::path statePath(shrinkStateDirectory);
    bool shrinkReady = false;
    if (enableMediaShrink || automaticMediaTools)
    {
        struct stat status{};
        const bool validPath = !statePath.empty() && statePath.is_absolute() &&
            statePath.lexically_normal() == statePath &&
            shrinkStateDirectory.size() <= 2048;
        if (validPath && automaticMediaTools && !enableMediaShrink &&
            ::lstat(statePath.c_str(), &status) != 0 && errno == ENOENT)
        {
            // Only create the optional journal directory inside the Agent's
            // existing state directory, with the established private mode.
            // Do not change ownership or permissions of existing paths.
            (void)::mkdir(statePath.c_str(), 0700);
        }
        shrinkReady = validPath && ::lstat(statePath.c_str(), &status) == 0 &&
            S_ISDIR(status.st_mode) && status.st_uid == ::geteuid() &&
            (status.st_mode & 0077) == 0 && !probeNoop &&
            (automaticMediaTools ||
             vdrsuite::addons::inspectMediaToolsInstallSnapshot("/").bytesVerified());
        if (!shrinkReady)
        {
            std::cerr << "MEDIA_SHRINK_UNAVAILABLE=approved_installation_or_private_state_directory"
                      << std::endl;
            // Optional add-on failure must not stop the rest of the Agent.
        }
    }
    if (shrinkReady)
    {
        shrinkReviews = std::make_unique<
            vdrsuite::mediatools::LocalMediaShrinkReviewStore>(statePath);
        shrinkAuthorization = std::make_unique<
            vdrsuite::agent::ReceiptRevalidatingMediaShrinkAuthorization>(
                config.commandStatePath, transport, currentCommandContext);
        shrinkRunner = std::make_unique<
            vdrsuite::mediatools::NativeProcessRunner>(
                std::chrono::seconds(4 * 3600), mediaTools,
                [&]() {
                    // The same authenticated Agent renews its current lease
                    // while HEVC's ffmpeg/ffprobe/VDR child is running.
                    // Never poll or dispatch another command from here.
                    if (!runtimeAccess) return;
                    std::string reason;
                    if (!runtimeAccess->renewLeaseDuringMediaImport(reason))
                        std::cerr << "MEDIA_SHRINK_HEARTBEAT_UNAVAILABLE="
                                  << reason << std::endl;
                }, std::chrono::seconds(10), currentMediaEncoding);
        shrinkExecutor = std::make_unique<
            vdrsuite::mediatools::LocalMediaShrinkAgentExecutor>(
                *shrinkReviews,
                [&](const std::string& type) {
                    return (type ==
                        vdrsuite::mediatools::kMediaShrinkStageCommandType ||
                        type ==
                        vdrsuite::mediatools::kMediaShrinkPublishCommandType) &&
                        vdrsuite::addons::inspectMediaToolsInstallSnapshot(
                            "/").bytesVerified();
                },
                [&](const BackendAgentCommandAssignment& assignment) {
                    return shrinkAuthorization->authority(assignment);
                },
                [&]() -> vdrsuite::mediatools::ProcessRunner& {
                    return *shrinkRunner;
                });
        // The real Agent never injects the naked C++ shrink executor:
        // the protective lock spans every stage/publish child process.
        protectedShrinkExecutor = std::make_unique<
            vdrsuite::mediatools::ProtectedMediaShrinkAgentExecutor>(
                *shrinkExecutor, *shrinkRunner, "/");
        config.mediaShrinkExecutor = protectedShrinkExecutor.get();
        for (const auto* type : {
                vdrsuite::mediatools::kMediaShrinkStageCommandType,
                vdrsuite::mediatools::kMediaShrinkPublishCommandType})
            if (std::find(config.commandTypes.begin(),
                          config.commandTypes.end(), type) ==
                config.commandTypes.end())
                config.commandTypes.emplace_back(type);
    }
    BackendAgentClientRuntime runtime(
        config,
        transport,
        {},
        [](const std::string& message) { std::cout << message << std::endl; });
    runtimeAccess = &runtime;

    if (once || rotateCredential)
    {
        if (!runtime.synchronize(reason))
        {
            std::cerr << "Backend Agent synchronization failed: " << reason << std::endl;
            return 1;
        }
        if (rotateCredential)
        {
            if (!runtime.rotateCredential(reason))
            {
                std::cerr << "Backend Agent credential rotation failed: "
                          << reason << std::endl;
                return 1;
            }
            std::cout << "Backend Agent credential rotation succeeded" << std::endl;
            return 0;
        }
        std::cout << "Backend Agent synchronization succeeded" << std::endl;
        return 0;
    }

    std::signal(SIGINT, handleSignal);
    std::signal(SIGTERM, handleSignal);
    const char* id = std::getenv("INVOCATION_ID");
    const std::string invocation = id ? id : "";
    const int notify = invocation.empty() ? -1 : ::inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (notify >= 0 && ::inotify_add_watch(notify, "/run", IN_MOVED_TO) < 0)
        std::cerr << "Cannot monitor Agent namespace updates" << std::endl;
    bool refresh = namespaceRefreshRequested(invocation);
    const int result = runtime.run([&] {
        if (StopRequested.load() || refresh) return true;
        alignas(inotify_event) char events[4096];
        if (notify >= 0 && ::read(notify, events, sizeof(events)) > 0)
            refresh = namespaceRefreshRequested(invocation);
        return refresh;
    });
    if (notify >= 0) ::close(notify);
    if (refresh && !StopRequested.load()) {
        std::cout << "Media write paths changed, refreshing Agent namespace" << std::endl;
        return 75;
    }
    return result;
}
