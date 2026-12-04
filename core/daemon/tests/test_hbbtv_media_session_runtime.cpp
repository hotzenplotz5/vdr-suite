#include "Database.h"
#include "HbbtvMediaSessionRuntime.h"
#include "HbbtvMediaSocketProbe.h"
#include "MediaSessionIssuanceService.h"
#include "MediaSessionRepository.h"

#include <algorithm>
#include <cassert>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <thread>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace
{
class Entropy
{
public:
    bool fill(
        unsigned char* output,
        std::size_t size)
    {
        if (output == nullptr)
            return false;
        for (std::size_t index = 0;
             index < size;
             ++index)
        {
            output[index] =
                static_cast<unsigned char>(
                    (counter_++ % 251U) + 1U);
        }
        return true;
    }

private:
    unsigned int counter_ = 1;
};

pid_t spawnIdleWorker()
{
    const pid_t pid = ::fork();
    if (pid == 0)
        for (;;) ::pause();
    return pid;
}

bool terminateWorker(pid_t pid)
{
    if (pid <= 0)
        return false;
    if (::kill(pid, SIGTERM) != 0)
        return false;

    int status = 0;
    while (::waitpid(pid, &status, 0) < 0)
    {
        if (errno == EINTR)
            continue;
        return false;
    }
    return true;
}

std::string temporaryRoot()
{
    std::string pattern =
        "/tmp/vdr-suite-hbbtv-media-runtime-test-XXXXXX";
    std::vector<char> writable(
        pattern.begin(),
        pattern.end());
    writable.push_back('\0');
    char* created =
        ::mkdtemp(writable.data());
    assert(created != nullptr);
    return std::string(created);
}

ClientMediaCapabilities browserCapabilities()
{
    ClientMediaCapabilities client;
    client.protocols = {
        MediaDeliveryProtocol::Progressive};
    client.containers = {
        MediaContainer::Fmp4};
    client.videoCodecs = {
        MediaCodec::H264};
    client.audioCodecs = {
        MediaCodec::Aac};
    client.maxVideoWidth = 1920;
    client.maxVideoHeight = 1080;
    client.maxAudioChannels = 2;
    return client;
}

MediaSessionIssuanceResult issue(
    MediaSessionIssuanceService& service,
    std::uint64_t revision)
{
    MediaSessionIssuanceRequest request;
    request.actorId =
        "actor_hbbtv_media";
    request.backendId = "default";
    request.resourceKind =
        "hbbtv-media";
    request.resourceId =
        "bas_hbbtv_test:" +
        std::to_string(revision);
    request.presentationProfileId =
        "hbbtv-media-negotiating";
    request.providerId =
        "vdr-plugin-web-hbbtv";
    request.lifetimeSeconds = 3600;
    return service.issue(request);
}

bool pair(
    const std::vector<std::string>& values,
    const std::string& option,
    const std::string& value)
{
    for (std::size_t index = 0;
         index + 1 < values.size();
         ++index)
    {
        if (values[index] == option &&
            values[index + 1] == value)
            return true;
    }
    return false;
}
}

int main()
{
    Database database;
    assert(database.open(":memory:"));
    MediaSessionRepository sessions(database);
    assert(sessions.ensureSchema());

    Entropy entropy;
    MediaSessionIssuanceService issuance(
        sessions,
        [&entropy](
            unsigned char* output,
            std::size_t size) {
            return entropy.fill(
                output,
                size);
        },
        [] {
            return std::chrono::
                system_clock::now();
        });

    std::vector<std::string> workerArgv;
    std::string workerInput;
    const std::string workspaceRoot =
        temporaryRoot();

    MediaTranscodePolicyConfig policyConfig;
    policyConfig.videoEncoderMode =
        MediaVideoEncoderMode::Software;

    HbbtvMediaSessionRuntime runtime(
        sessions,
        workspaceRoot,
        [&workerArgv, &workerInput](
            const std::vector<std::string>& argv,
            const std::string&,
            const std::string&,
            int inputFd) {
            workerArgv = argv;
            workerInput.clear();
            if (inputFd >= 0) {
                char buffer[8192];
                for (;;) {
                    const auto n = ::read(inputFd, buffer, sizeof(buffer));
                    if (n < 0 && errno == EINTR) continue;
                    assert(n >= 0);
                    if (n == 0) break;
                    workerInput.append(buffer, static_cast<std::size_t>(n));
                }
            }
            return spawnIdleWorker();
        },
        [](pid_t pid,
           std::chrono::milliseconds) {
            return terminateWorker(pid);
        },
        MediaTranscodePolicy(policyConfig));

    HbbtvMediaSource source;
    source.available = true;
    source.state =
        HbbtvMediaSourceState::Streaming;
    source.mediaRevision = 3;
    source.fullscreen = true;
    source.unixSocketPath =
        "/tmp/vdr-suite-hbbtv-media-test.sock";

    auto first = issue(issuance, 3);
    assert(first.issued);
    const auto firstProvision =
        runtime.provisionStream(
            first.session.sessionId,
            first.session.workspaceId,
            first.session.grantId,
            "bas_hbbtv_test",
            "default",
            source,
            browserCapabilities());
    assert(firstProvision.ready);
    assert(
        firstProvision.presentation.profileId ==
        "live-progressive-fmp4");
    assert(runtime.activeCount() == 1);
    assert(pair(
        workerArgv,
        "-i",
        "unix:///tmp/vdr-suite-hbbtv-media-test.sock"));
    assert(
        std::find(
            workerArgv.begin(),
            workerArgv.end(),
            "-rw_timeout") ==
        workerArgv.end());
    assert(!pair(workerArgv, "-fflags", "+nobuffer"));
    assert(pair(workerArgv, "-analyzeduration", "1000000"));
    assert(pair(workerArgv, "-probesize", "1048576"));
    assert(pair(
        workerArgv,
        "-c:v",
        "libx264"));
    assert(pair(
        workerArgv,
        "-c:a",
        "aac"));
    assert(std::count(
        workerArgv.begin(),
        workerArgv.end(),
        "unix:///tmp/vdr-suite-hbbtv-media-test.sock") ==
        1);

    const auto active =
        runtime.activeForApplicationSession(
            "bas_hbbtv_test");
    assert(active.has_value());
    assert(active->mediaRevision == 3);
    assert(
        active->mediaSessionId ==
        first.session.sessionId);

    assert(
        sessions.
            updateProvisioningPresentationProfile(
                first.session.sessionId,
                firstProvision.presentation.profileId));
    assert(
        sessions.activateBundle(
            first.session.sessionId));

    assert(
        runtime.stopForApplicationSession(
            "bas_hbbtv_test",
            "hbbtv_media_stopped"));
    assert(runtime.activeCount() == 0);

    const auto firstStored =
        sessions.findSession(
            first.session.sessionId);
    assert(firstStored.has_value());
    assert(firstStored->state == "ended");
    assert(
        firstStored->terminalReason ==
        "hbbtv_media_stopped");

    source.state =
        HbbtvMediaSourceState::Paused;
    source.mediaRevision = 4;

    auto second = issue(issuance, 4);
    assert(second.issued);
    const auto secondProvision =
        runtime.provisionStream(
            second.session.sessionId,
            second.session.workspaceId,
            second.session.grantId,
            "bas_hbbtv_test",
            "default",
            source,
            browserCapabilities());
    assert(secondProvision.ready);
    assert(
        sessions.
            updateProvisioningPresentationProfile(
                second.session.sessionId,
                secondProvision.presentation.profileId));
    assert(
        sessions.activateBundle(
            second.session.sessionId));

    assert(database.execute(
        std::string(
            "UPDATE media_access_grants "
            "SET active=0, "
            "revoked_at=CURRENT_TIMESTAMP "
            "WHERE grant_id='") +
        second.session.grantId + "';"));
    assert(runtime.reapInactive(60) == 1);
    assert(runtime.activeCount() == 0);

    const auto secondStored =
        sessions.findSession(
            second.session.sessionId);
    assert(secondStored.has_value());
    assert(secondStored->state == "ended");
    assert(
        secondStored->terminalReason ==
        "media_access_revoked");

    // Positive evidence is mandatory, including explicit progressive order.
    const std::string safe = "codec_name=h264|profile=High|width=1920|height=1080|"
        "pix_fmt=yuv420p|level=42|field_order=progressive";
    assert(hbbtv_media::compatibleVideo(safe, browserCapabilities()));
    assert(!hbbtv_media::compatibleVideo("", browserCapabilities()));
    for (const auto& replacement : std::vector<std::pair<std::string, std::string>>{
             {"codec_name=h264", "codec_name=mpeg2video"},
             {"codec_name=h264", "codec_name=hevc"},
             {"pix_fmt=yuv420p", "pix_fmt=yuv420p10le"},
             {"field_order=progressive", "field_order=tt"},
             {"field_order=progressive", "field_order=unknown"},
             {"field_order=progressive", ""},
             {"profile=High", "profile=High 10"}}) {
        auto unsafe = safe;
        unsafe.replace(unsafe.find(replacement.first), replacement.first.size(),
                       replacement.second);
        assert(!hbbtv_media::compatibleVideo(unsafe, browserCapabilities()));
    }

    // Exercise the real provision path against a single-consumer TS source.
    // The test worker reads the inherited descriptor and verifies every byte.
    const std::string fixture = workspaceRoot + "/fixture.ts";
    const auto generated = MediaProcessRunner().runAndCapture({
        "/usr/bin/ffmpeg", "-v", "error", "-y",
        "-f", "lavfi", "-i", "color=c=red:size=1920x1080:rate=50",
        "-f", "lavfi", "-i", "sine=frequency=1000:sample_rate=48000",
        "-t", "1", "-threads", "2", "-c:v", "libx264",
        "-preset", "veryfast", "-profile:v", "high", "-pix_fmt", "yuv420p",
        "-g", "50", "-c:a", "aac", "-f", "mpegts", fixture
    }, workspaceRoot, std::chrono::seconds(20), 16384);
    assert(generated.success);
    std::ifstream input(fixture, std::ios::binary);
    const std::string ts((std::istreambuf_iterator<char>(input)),
                         std::istreambuf_iterator<char>());
    assert(!ts.empty());

    const std::string socketPath = workspaceRoot + "/probe.sock";
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    assert(socketPath.size() < sizeof(address.sun_path));
    std::memcpy(address.sun_path, socketPath.c_str(), socketPath.size() + 1);
    const int listener = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    assert(listener >= 0);
    assert(::bind(listener, reinterpret_cast<const sockaddr*>(&address),
                  sizeof(address)) == 0);
    assert(::listen(listener, 1) == 0);
    std::thread producer([&] {
        const int client = ::accept(listener, nullptr, nullptr);
        assert(client >= 0);
        std::size_t offset = 0;
        while (offset < ts.size()) {
            const auto n = ::send(client, ts.data() + offset,
                                  ts.size() - offset, MSG_NOSIGNAL);
            if (n < 0 && errno == EINTR) continue;
            assert(n > 0);
            offset += static_cast<std::size_t>(n);
        }
        ::close(client);
    });
    source.state = HbbtvMediaSourceState::Streaming;
    source.mediaRevision = 5;
    source.unixSocketPath = socketPath;
    const auto third = issue(issuance, 5);
    assert(third.issued);
    const auto thirdProvision = runtime.provisionStream(
        third.session.sessionId, third.session.workspaceId,
        third.session.grantId, "bas_hbbtv_test", "default",
        source, browserCapabilities());
    assert(thirdProvision.ready);
    producer.join();
    ::close(listener);
    assert(thirdProvision.presentation.videoAction == MediaTrackAction::Copy);
    assert(thirdProvision.presentation.audioAction == MediaTrackAction::Transcode);
    assert(!thirdProvision.presentation.deinterlaceVideo);
    assert(pair(workerArgv, "-i", "pipe:0"));
    assert(pair(workerArgv, "-c:v", "copy"));
    assert(pair(workerArgv, "-c:a", "aac"));
    assert(std::find(workerArgv.begin(), workerArgv.end(), "-vf") == workerArgv.end());
    assert(std::find(workerArgv.begin(), workerArgv.end(), "-pix_fmt") == workerArgv.end());
    assert(workerInput == ts);
    assert(runtime.stopForApplicationSession("bas_hbbtv_test", "hbbtv_media_stopped"));
    assert(runtime.activeCount() == 0);

    std::filesystem::remove_all(
        workspaceRoot);
    return 0;
}
