#include "LiveMediaSessionRuntime.h"

#include "FfmpegLiveStreamCommandBuilder.h"
#include "HbbtvMediaSocketProbe.h"
#include "IptvLiveHttpInput.h"
#include "MediaSessionRepository.h"
#include "MediaSessionWorkspace.h"
#include "MediaTranscodeSettingsApiRuntime.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sys/wait.h>
#include <utility>

namespace
{
constexpr auto WorkerShutdownGrace = std::chrono::milliseconds(500);

bool contains(
    const std::vector<MediaDeliveryProtocol>& values,
    MediaDeliveryProtocol wanted)
{
    return std::find(values.begin(), values.end(), wanted) != values.end();
}

bool contains(
    const std::vector<MediaContainer>& values,
    MediaContainer wanted)
{
    return std::find(values.begin(), values.end(), wanted) != values.end();
}

bool contains(
    const std::vector<MediaCodec>& values,
    MediaCodec wanted)
{
    return std::find(values.begin(), values.end(), wanted) != values.end();
}

bool supportsDirectLive(const ClientMediaCapabilities& capabilities)
{
    return contains(capabilities.protocols, MediaDeliveryProtocol::Progressive) &&
        contains(capabilities.containers, MediaContainer::Fmp4) &&
        contains(capabilities.videoCodecs, MediaCodec::H264) &&
        contains(capabilities.audioCodecs, MediaCodec::Aac) &&
        capabilities.maxAudioChannels >= 2;
}

std::string transcodePolicyReasonCode(const MediaPresentationProfile& profile)
{
    if (profile.reason.find("forced VAAPI does not support") != std::string::npos) {
        return "forced_vaapi_transformation_unsupported";
    }
    if (profile.reason.find("forced VAAPI is unavailable") != std::string::npos) {
        return "forced_vaapi_unavailable";
    }
    return "live_transcode_capacity_unproven";
}

MediaPresentationProfile directLivePresentation()
{
    MediaPresentationProfile profile;
    profile.available = true;
    profile.profileId = "live-progressive-fmp4";
    profile.protocol = MediaDeliveryProtocol::Progressive;
    profile.container = MediaContainer::Fmp4;
    profile.adaptationClass = MediaAdaptationClass::Transcode;
    profile.videoAction = MediaTrackAction::Transcode;
    profile.audioAction = MediaTrackAction::Transcode;
    profile.sourceVideoStreamIndex = 0;
    profile.sourceAudioStreamIndex = 0;
    profile.targetVideoCodec = MediaCodec::H264;
    profile.targetAudioCodec = MediaCodec::Aac;
    profile.targetAudioChannels = 2;

    // A browser is not a VNSI/Kodi decoder. Keep the VNSI one-consumer start
    // model, but normalize the decoded video in that same FFmpeg process.
    // Native dimensions are preserved and bwdif only acts on frames that the
    // decoder marks as interlaced.
    profile.targetVideoWidth = 0;
    profile.targetVideoHeight = 0;
    profile.deinterlaceVideo = true;
    profile.videoTranscodeWorkload = MediaTranscodeWorkload::Deinterlace;
    profile.reason = "live_progressive_fmp4_continuous_adaptation_selected";
    return profile;
}

MediaSourceDescriptor directLiveDescriptor()
{
    MediaSourceDescriptor source;
    source.resourceKind = MediaResourceKind::LiveChannel;
    source.container = MediaContainer::MpegTs;
    source.seekable = false;
    source.growing = true;

    // This descriptor describes the conditioned browser-facing contract. The
    // source itself is intentionally not consumed by a separate metadata probe.
    MediaVideoStreamDescriptor video;
    video.codec = MediaCodec::H264;
    video.interlaced = false;
    source.videoStreams.push_back(video);

    MediaAudioStreamDescriptor audio;
    audio.codec = MediaCodec::Aac;
    audio.channels = 2;
    source.audioStreams.push_back(audio);
    return source;
}
}

LiveMediaSessionRuntime::LiveMediaSessionRuntime(
    MediaSessionRepository& repository,
    vdrsuite::agent::BackendAgentLiveProviderRuntime& providerRuntime,
    std::string workspaceRoot,
    ProbeRunner probeRunner,
    WorkerSpawner workerSpawner,
    WorkerTerminator workerTerminator,
    ReadinessProbe readinessProbe,
    MediaTranscodePolicy transcodePolicy)
    : repository_(repository),
      providerRuntime_(providerRuntime),
      workspaceRoot_(std::move(workspaceRoot)),
      probeRunner_(std::move(probeRunner)),
      workerSpawner_(std::move(workerSpawner)),
      workerTerminator_(std::move(workerTerminator)),
      readinessProbe_(std::move(readinessProbe)),
      transcodePolicy_(std::move(transcodePolicy))
{
    // The historical ProbeRunner seam must never open the native socket.
    // The shared prefix probe reads a temporary copy only.
    if (!workerSpawner_) {
        workerSpawner_ = [](const std::vector<std::string>& argv,
                            const std::string& workingDirectory,
                            const std::string& logPath, int inputFd) {
            return MediaProcessRunner().spawnLogged(argv, workingDirectory, logPath, inputFd);
        };
    }
    if (!workerTerminator_) {
        workerTerminator_ = [](pid_t pid, std::chrono::milliseconds grace) {
            return MediaProcessRunner().terminateAndWait(pid, grace);
        };
    }
}

LiveMediaSessionRuntime::~LiveMediaSessionRuntime()
{
    stopAll();
}

bool LiveMediaSessionRuntime::defaultReady(
    const std::string& workspaceDirectory,
    MediaContainer container)
{
    if (container != MediaContainer::Fmp4) return false;
    std::error_code error;
    return std::filesystem::exists(
        std::filesystem::path(workspaceDirectory) / "live.fmp4",
        error) && !error;
}

LiveMediaSessionProvisionResult LiveMediaSessionRuntime::provisionStream(
    const std::string& sessionId,
    const std::string& workspaceId,
    const std::string& leaseId,
    const std::string& grantId,
    const vdrsuite::agent::BackendAgentLiveProviderPreparation& preparation,
    const ClientMediaCapabilities& clientCapabilities)
{
    LiveMediaSessionProvisionResult result;
    if (sessionId.empty() || workspaceId.empty() || leaseId.empty() || grantId.empty() ||
        !preparation.valid || !preparation.pin.valid) {
        result.reasonCode = "invalid_live_stream_provision_request";
        return result;
    }
    if (!supportsDirectLive(clientCapabilities)) {
        result.reasonCode = "live_progressive_fmp4_unsupported";
        repository_.failBundle(sessionId, result.reasonCode);
        return result;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (active_.find(sessionId) != active_.end()) {
            result.reasonCode = "media_session_already_owned";
            return result;
        }
    }

    using Clock = std::chrono::steady_clock;
    const auto started = Clock::now();
    const auto ms = [](auto from, auto to) {
        return std::chrono::duration_cast<std::chrono::milliseconds>(to - from).count();
    };
    auto workspace = std::make_unique<MediaSessionWorkspace>(workspaceRoot_);
    const auto workspaceResult = workspace->prepareLive(workspaceId);
    if (!workspaceResult.ready) {
        result.reasonCode = workspaceResult.reasonCode.empty()
            ? "media_workspace_unavailable" : workspaceResult.reasonCode;
        repository_.failBundle(sessionId, result.reasonCode);
        return result;
    }

    const auto workspaceReady = Clock::now();
    const auto opened = providerRuntime_.open(preparation, leaseId);
    const auto providerOpened = Clock::now();
    if (!opened.opened) {
        result.reasonCode = opened.reasonCode.empty()
            ? "live_provider_open_failed" : opened.reasonCode;
        repository_.failBundle(sessionId, result.reasonCode);
        return result;
    }
    const auto closeProvider = [&]() {
        std::string ignored;
        providerRuntime_.close(preparation, leaseId, ignored);
    };

    std::string providerReason;
    if (!providerRuntime_.current(preparation, providerReason)) {
        closeProvider();
        result.reasonCode = providerReason.empty()
            ? "live_provider_fence_stale" : providerReason;
        repository_.failBundle(sessionId, result.reasonCode);
        return result;
    }

    result.source = directLiveDescriptor();
    MediaTranscodePolicy sessionPolicy = transcodePolicy_;
    MediaTranscodeSettingsApiRuntime& settingsRuntime =
        MediaTranscodeSettingsApiRuntime::instance();
    if (settingsRuntime.configured()) {
        sessionPolicy = settingsRuntime.resolvePolicy(
            preparation.pin.channelFence.backendId);
    }
    auto presentation = directLivePresentation();
    const FfmpegLiveStreamCommandBuilder builder;
    // Preserve the established command/path validation before connecting.
    const auto initialPlan = builder.build(presentation, opened.unixSocketPath,
                                            workspace->liveStreamPath());
    if (!initialPlan.valid) {
        closeProvider();
        result.reasonCode = initialPlan.reasonCode;
        repository_.failBundle(sessionId, result.reasonCode);
        return result;
    }

    // One provider connection: ffprobe only reads a bounded MSG_PEEK copy.
    // Whether copy is selected or not, the worker inherits this same socket.
    // A failed connection attempt leaves the original unix:// path available.
    const auto connectStarted = Clock::now();
    hbbtv_media::SocketProbe source(opened.unixSocketPath,
                                    hbbtv_media::SocketMode::BoundedLive);
    const auto connected = Clock::now();
    const auto evidence = source.videoEvidence(workspace->directory(), clientCapabilities);
    const auto probed = Clock::now();
    if (evidence.copy) {
        presentation.videoAction = MediaTrackAction::Copy;
        presentation.deinterlaceVideo = false;
        presentation.videoTranscodeWorkload = MediaTranscodeWorkload::None;
        // The overall adaptation remains Transcode because audio is normalized.
        presentation.reason = "live_progressive_h264_video_copy_selected";
    }
    result.presentation = sessionPolicy.applyLive(presentation, evidence.format, clientCapabilities);
    const auto policyApplied = Clock::now();
    // Keep source evidence separate from the calibrated encoder decision.
    // These bounded numeric diagnostics do not expose private socket paths.
    std::cerr << "live_codec_probe session_id=" << sessionId
              << " workspace=" << workspaceId
              << " attempts=" << evidence.attempts
              << " first_packet_bytes_ms=" << evidence.firstPacketBytesMs
              << " first_probe_ms=" << evidence.firstProbeMs
              << " probe_work_ms=" << evidence.probeWorkMs
              << " sample_bytes=" << evidence.sampleBytes
              << " elapsed_ms=" << evidence.elapsedMs
              << " evidence=" << evidence.reason
              << " copy=" << (evidence.copy ? 1 : 0)
              << " vaapi_eligible=" << (evidence.nativeCandidate ? 1 : 0)
              << " codec=" << evidence.format.codecName()
              << " scan=" << (evidence.format.interlaced() ? "interlaced" :
                  evidence.format.fieldOrder == "progressive" ? "progressive" : "unknown")
              << " width=" << evidence.format.width
              << " height=" << evidence.format.height
              << " native_calibration_key=" << evidence.format.nativeCalibrationKey()
              << " mpeg2_sd_eligible=" << (evidence.nativeCandidate &&
                  evidence.format.codec == MediaCodec::Mpeg2Video &&
                  evidence.format.width == 720 && evidence.format.height == 576 ? 1 : 0)
              << std::endl;
    if (!result.presentation.available) {
        closeProvider();
        result.reasonCode = result.presentation.reason.empty()
            ? "live_transcode_capacity_unproven" : result.presentation.reason;
        repository_.failBundle(
            sessionId,
            transcodePolicyReasonCode(result.presentation));
        return result;
    }

    // Re-check the authority after probing and before handing the sole
    // connected descriptor to the FFmpeg worker.
    providerReason.clear();
    vdrsuite::agent::BackendAgentLiveProviderTimings fenceTimings;
    const auto fenceStarted = Clock::now();
    if (!providerRuntime_.current(preparation, providerReason, &fenceTimings)) {
        closeProvider();
        result.reasonCode = providerReason.empty()
            ? "live_provider_fence_stale_before_worker" : providerReason;
        repository_.failBundle(sessionId, result.reasonCode);
        return result;
    }

    const auto fenceChecked = Clock::now();
    const auto command = builder.build(
        result.presentation,
        opened.unixSocketPath,
        workspace->liveStreamPath(),
        FfmpegLiveStreamReadTimeoutPolicy::Bounded,
        source.fd() >= 0);
    if (!command.valid) {
        closeProvider();
        result.reasonCode = command.reasonCode.empty()
            ? "live_worker_plan_invalid" : command.reasonCode;
        repository_.failBundle(sessionId, result.reasonCode);
        return result;
    }

    const auto spawnStarted = Clock::now();
    if (!startWorker(result, sessionId, leaseId, grantId, preparation, {},
                     std::move(workspace), command, source.fd()))
        return result;
    const auto ready = Clock::now();
    std::cerr << "live_startup session_id=" << sessionId
              << " workspace=" << workspaceId
              << " workspace_ms=" << ms(started, workspaceReady)
              << " provider_open_ms=" << ms(workspaceReady, providerOpened)
              << " prepare_ms=" << ms(providerOpened, connectStarted)
              << " socket_connect_ms=" << ms(connectStarted, connected)
              << " codec_probe_ms=" << ms(connected, probed)
              << " policy_plan_ms=" << ms(probed, spawnStarted)
              << " policy_apply_ms=" << ms(probed, policyApplied)
              << " probe_log_ms=" << ms(policyApplied, fenceStarted)
              << " provider_fence_ms=" << ms(fenceStarted, fenceChecked)
              << " provider_agent_lookup_ms=" << fenceTimings.agentLookupMs
              << " provider_cursor_ms=" << fenceTimings.cursorMs
              << " provider_channels_ms=" << fenceTimings.channelsMs
              << " provider_discovery_ms=" << fenceTimings.discoveryMs
              << " provider_ownership_ms=" << fenceTimings.ownershipMs
              << " provider_authority_ms=" << fenceTimings.authorityMs
              << " command_plan_ms=" << ms(fenceChecked, spawnStarted)
              << " worker_start_ms=" << ms(spawnStarted, ready)
              << " total_provision_ms=" << ms(started, ready)
              << " video=" << (result.presentation.videoAction == MediaTrackAction::Copy ? "copy" :
                  result.presentation.videoEncoderBackend == MediaVideoEncoderBackend::Vaapi ? "vaapi" : "x264")
              << " inherited_socket=" << (source.fd() >= 0 ? 1 : 0)
              << std::endl;
    return result;
}

bool LiveMediaSessionRuntime::startWorker(
    LiveMediaSessionProvisionResult& result,
    const std::string& sessionId,
    const std::string& leaseId,
    const std::string& grantId,
    const std::optional<vdrsuite::agent::BackendAgentLiveProviderPreparation>& preparation,
    std::unique_ptr<vdrsuite::iptv::IptvLiveHttpInput> httpInput,
    std::unique_ptr<MediaSessionWorkspace> workspace,
    const FfmpegLiveStreamCommandPlan& command,
    int inputFd)
{
    const auto fail = [&](const std::string& reason) {
        if (preparation) {
            std::string ignored;
            providerRuntime_.close(*preparation, leaseId, ignored);
        }
        result.reasonCode = reason;
        repository_.failBundle(sessionId, reason);
        return false;
    };
    const pid_t pid = workerSpawner_(
        command.argv, workspace->directory(), workspace->logPath(), inputFd);
    if (pid <= 0) return fail("live_worker_start_failed");

    int status = 0;
    const pid_t waited = ::waitpid(pid, &status, WNOHANG);
    if (waited == pid) return fail("live_worker_exited_during_start");
    if (waited < 0 && errno != EINTR) {
        workerTerminator_(pid, WorkerShutdownGrace);
        return fail("live_worker_wait_failed");
    }

    ActiveSession active;
    active.pid = pid;
    active.leaseId = leaseId;
    active.grantId = grantId;
    active.preparation = preparation;
    active.httpInput = std::move(httpInput);
    active.workspace = std::move(workspace);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto inserted = active_.emplace(sessionId, std::move(active));
        if (!inserted.second) {
            workerTerminator_(pid, WorkerShutdownGrace);
            return fail("media_session_already_owned");
        }
    }

    result.ready = true;
    result.workerPid = pid;
    result.reasonCode = "live_stream_worker_active";
    return true;
}

LiveMediaSessionProvisionResult LiveMediaSessionRuntime::provisionHttpStream(
    const std::string& sessionId,
    const std::string& workspaceId,
    const std::string& leaseId,
    const std::string& grantId,
    const std::string& backendId,
    const std::string& privateLocator,
    const ClientMediaCapabilities& clientCapabilities, int preferredHlsHeight)
{
    LiveMediaSessionProvisionResult result;
    const auto fail = [&](const std::string& reason) {
        result.reasonCode = reason;
        repository_.failBundle(sessionId, reason);
        return result;
    };
    if (sessionId.empty() || workspaceId.empty() || leaseId.empty() ||
        grantId.empty() || backendId.empty() || privateLocator.empty()) {
        result.reasonCode = "invalid_live_stream_provision_request";
        return result;
    }
    if (!supportsDirectLive(clientCapabilities))
        return fail("live_progressive_fmp4_unsupported");
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (active_.find(sessionId) != active_.end()) {
            result.reasonCode = "media_session_already_owned";
            return result;
        }
    }
    auto workspace = std::make_unique<MediaSessionWorkspace>(workspaceRoot_);
    const auto workspaceResult = workspace->prepareLive(workspaceId);
    if (!workspaceResult.ready)
        return fail(workspaceResult.reasonCode.empty() ?
            "media_workspace_unavailable" : workspaceResult.reasonCode);

    auto input = vdrsuite::iptv::IptvLiveHttpInput::open(
        privateLocator, clientCapabilities.maxVideoWidth, clientCapabilities.maxVideoHeight,
        preferredHlsHeight);
    if (!input) return fail("iptv_stream_input_unavailable");
    hbbtv_media::SocketProbe source(input->takeReadFd(),
                                    hbbtv_media::SocketMode::BoundedLive);
    if (source.fd() < 0) return fail("iptv_stream_input_unavailable");

    // The existing bounded non-consuming prefix probe sees the same stream
    // that FFmpeg will inherit; there is no second provider connection.
    const auto evidence = source.videoEvidence(workspace->directory(), clientCapabilities);
    if (const auto reason = input->failureReason(); !reason.empty())
        return fail(reason);

    auto presentation = directLivePresentation();
    if (evidence.copy) {
        presentation.videoAction = MediaTrackAction::Copy;
        presentation.deinterlaceVideo = false;
        presentation.videoTranscodeWorkload = MediaTranscodeWorkload::None;
        presentation.reason = "live_progressive_h264_video_copy_selected";
    }
    MediaTranscodePolicy sessionPolicy = transcodePolicy_;
    auto& settingsRuntime = MediaTranscodeSettingsApiRuntime::instance();
    if (settingsRuntime.configured()) sessionPolicy = settingsRuntime.resolvePolicy(backendId);
    result.presentation = sessionPolicy.applyLive(presentation, evidence.format, clientCapabilities);
    if (!result.presentation.available) {
        repository_.failBundle(sessionId, transcodePolicyReasonCode(result.presentation));
        result.reasonCode = result.presentation.reason.empty()
            ? "live_transcode_capacity_unproven" : result.presentation.reason;
        return result;
    }
    result.source = directLiveDescriptor();
    // Geometry is reported only when observed on the single source input.
    if (evidence.format.width > 0 && evidence.format.height > 0) {
        auto& video = result.source.videoStreams.front();
        video.width = evidence.format.width;
        video.height = evidence.format.height;
    }
    const bool mp4 = input->fragmentedMp4();
    if (mp4) result.source.container = MediaContainer::Fmp4;
    const auto command = mp4
        ? FfmpegLiveStreamCommandBuilder().buildInheritedMp4(result.presentation, workspace->liveStreamPath())
        : FfmpegLiveStreamCommandBuilder().buildInheritedTs(result.presentation, workspace->liveStreamPath());
    if (!command.valid)
        return fail(command.reasonCode.empty() ? "live_worker_plan_invalid" : command.reasonCode);

    if (const auto reason = input->failureReason(); !reason.empty())
        return fail(reason);
    startWorker(result, sessionId, leaseId, grantId, std::nullopt,
                std::move(input), std::move(workspace), command, source.fd());
    return result;
}

LiveMediaSessionProvisionResult LiveMediaSessionRuntime::provisionHls(
    const std::string& sessionId,
    const std::string& workspaceId,
    const std::string& leaseId,
    const std::string& grantId,
    const vdrsuite::agent::BackendAgentLiveProviderPreparation& preparation,
    const ClientMediaCapabilities& clientCapabilities)
{
    ClientMediaCapabilities direct = clientCapabilities;
    if (!contains(direct.protocols, MediaDeliveryProtocol::Progressive))
        direct.protocols.push_back(MediaDeliveryProtocol::Progressive);
    if (!contains(direct.containers, MediaContainer::Fmp4))
        direct.containers.push_back(MediaContainer::Fmp4);
    return provisionStream(
        sessionId, workspaceId, leaseId, grantId, preparation, direct);
}

bool LiveMediaSessionRuntime::finishTaken(
    const std::string& sessionId,
    ActiveSession&& active,
    const std::string& reasonCode,
    bool workerAlreadyExited)
{
    bool workerStopped = true;
    if (!workerAlreadyExited && active.pid > 0)
        workerStopped = workerTerminator_(active.pid, WorkerShutdownGrace);
    std::string providerReason;
    const bool providerClosed = !active.preparation || providerRuntime_.close(
        *active.preparation, active.leaseId, providerReason);
    // Stopping the sole producer cancels its libcurl transfer and joins it.
    active.httpInput.reset();
    const bool bundleEnded = repository_.endBundle(sessionId, reasonCode);
    return workerStopped && providerClosed && bundleEnded;
}

bool LiveMediaSessionRuntime::stop(
    const std::string& sessionId,
    const std::string& reasonCode)
{
    if (sessionId.empty() || reasonCode.empty()) return false;
    ActiveSession active;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto found = active_.find(sessionId);
        if (found == active_.end()) return false;
        active = std::move(found->second);
        active_.erase(found);
    }
    return finishTaken(sessionId, std::move(active), reasonCode, false);
}

std::size_t LiveMediaSessionRuntime::reapInactive(int idleTimeoutSeconds)
{
    if (idleTimeoutSeconds < 0 || idleTimeoutSeconds > 86400) return 0;
    struct Candidate { std::string sessionId; std::string grantId; };
    std::vector<Candidate> candidates;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        candidates.reserve(active_.size());
        for (const auto& entry : active_)
            candidates.push_back({entry.first, entry.second.grantId});
    }

    std::size_t reaped = 0;
    for (const auto& candidate : candidates) {
        std::string reasonCode;
        bool workerExited = false;
        std::optional<vdrsuite::agent::BackendAgentLiveProviderPreparation> preparation;
        std::string httpFailure;
        std::string leaseId;
        pid_t pid = -1;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const auto found = active_.find(candidate.sessionId);
            if (found == active_.end()) continue;
            preparation = found->second.preparation;
            if (found->second.httpInput) httpFailure = found->second.httpInput->failureReason();
            leaseId = found->second.leaseId;
            pid = found->second.pid;
        }

        int status = 0;
        const pid_t waited = ::waitpid(pid, &status, WNOHANG);
        if (waited == pid) {
            reasonCode = httpFailure.empty() ? "live_worker_exited" : httpFailure;
            workerExited = true;
            // Persisted terminalReason is intentionally stable for clients;
            // the one-shot exit detail is kept in daemon logs for correlation
            // with the workspace FFmpeg log and HTTP writer terminal event.
            std::cerr << "live_worker_terminal session_id="
                      << candidate.sessionId << " pid=" << pid;
            if (WIFEXITED(status))
                std::cerr << " exit_code=" << WEXITSTATUS(status);
            else if (WIFSIGNALED(status))
                std::cerr << " signal=" << WTERMSIG(status);
            else
                std::cerr << " wait_status=" << status;
            std::cerr << std::endl;
        }
        else if (waited < 0 && errno != EINTR) {
            std::cerr << "live_worker_terminal session_id="
                      << candidate.sessionId << " pid=" << pid
                      << " reason=waitpid_error errno=" << errno << std::endl;
            reasonCode = "live_worker_wait_failed";
        }

        if (reasonCode.empty() && !httpFailure.empty()) reasonCode = httpFailure;
        if (reasonCode.empty() && preparation) {
            const auto providerStatus = providerRuntime_.status(*preparation, leaseId);
            if (providerStatus.liveness ==
                vdrsuite::agent::BackendAgentLiveProviderLiveness::Terminal) {
                reasonCode = providerStatus.reasonCode.empty()
                    ? "live_provider_terminal" : providerStatus.reasonCode;
            }
        }

        if (reasonCode.empty()) {
            const auto grant = repository_.findResolvedGrant(
                candidate.grantId, idleTimeoutSeconds);
            if (!grant.has_value() || grant->sessionId != candidate.sessionId) {
                reasonCode = "media_access_grant_missing";
            }
            else if (!grant->active || grant->revoked) reasonCode = "media_access_revoked";
            else if (grant->expired) reasonCode = "media_access_expired";
            else if (grant->idleExpired) reasonCode = "media_access_idle_expired";
        }
        if (reasonCode.empty()) continue;

        ActiveSession active;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const auto found = active_.find(candidate.sessionId);
            if (found == active_.end()) continue;
            active = std::move(found->second);
            active_.erase(found);
        }
        if (finishTaken(candidate.sessionId, std::move(active), reasonCode, workerExited))
            ++reaped;
    }
    return reaped;
}

void LiveMediaSessionRuntime::stopAll()
{
    std::map<std::string, ActiveSession> active;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        active.swap(active_);
    }
    for (auto& entry : active)
        finishTaken(entry.first, std::move(entry.second), "daemon_shutdown", false);
}

bool LiveMediaSessionRuntime::ownsHttpInput(const std::string& sessionId) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    const auto found = active_.find(sessionId);
    return found != active_.end() && static_cast<bool>(found->second.httpInput);
}

std::size_t LiveMediaSessionRuntime::activeCount() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return active_.size();
}

pid_t LiveMediaSessionRuntime::workerPid(const std::string& sessionId) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    const auto found = active_.find(sessionId);
    return found == active_.end() ? -1 : found->second.pid;
}
