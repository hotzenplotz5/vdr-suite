// SPDX-License-Identifier: GPL-3.0-or-later
#include "FfmpegLiveStreamCommandBuilder.h"
#include "IptvVodHttpSource.h"
#include "IptvVodCompatibility.h"
#include "MediaProcessRunner.h"

#include <cassert>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <iostream>
#include <sys/wait.h>
#include <unistd.h>

using namespace vdrsuite::iptv;

int main(int argc, char** argv)
{
    assert(argc == 4);
    const std::string base = argv[1], directory = argv[2], mode = argv[3];
    assert(mode == "copy" || mode == "audio" || mode == "both" || mode == "prefix");
    auto source = IptvVodHttpSource::open(base,
        MediaByteSource::Clock::now() + std::chrono::seconds(20));
    assert(source && source->contentType() ==
        (mode == "both" ? "video/webm" : "video/x-matroska"));

    const auto probe = probeVodEbml(*source);
    assert(probe.valid && probe.source.resourceKind == MediaResourceKind::Vod);
    assert(probe.source.videoStreams.size() == 1 && probe.source.audioStreams.size() == 1);
    assert(probe.source.videoStreams[0].codec == (mode == "both" ? MediaCodec::Vp8 : MediaCodec::H264));
    assert(probe.source.audioStreams[0].codec == (mode == "both" ? MediaCodec::Opus :
        mode == "audio" ? MediaCodec::Ac3 : MediaCodec::Aac));
    assert(!source->recentlyRead(std::chrono::seconds(30)));
    if (mode == "prefix") {
        assert(source->size() > 1048576);
        source->revoke();
        assert(!probeVodEbml(*source).valid);
        return 0;
    }
    ClientMediaCapabilities client;
    client.protocols = {MediaDeliveryProtocol::Progressive};
    client.containers = {MediaContainer::Fmp4};
    client.videoCodecs = {MediaCodec::H264};
    client.audioCodecs = {MediaCodec::Aac};
    client.supportsByteRanges = true;
    client.maxAudioChannels = 2;
    MediaTranscodePolicyConfig config;
    config.videoEncoderMode = MediaVideoEncoderMode::Software;
    const MediaTranscodePolicy policy(config);
    if (mode == "both") assert(!selectVodEbmlProfile(probe, client, MediaTranscodePolicy{}).available);
    auto directClient = client;
    directClient.containers.push_back(probe.source.container);
    directClient.videoCodecs.push_back(probe.source.videoStreams[0].codec);
    directClient.audioCodecs.push_back(probe.source.audioStreams[0].codec);
    const auto direct = selectVodEbmlProfile(probe, directClient, policy);
    assert(direct.available && direct.adaptationClass == MediaAdaptationClass::PassThrough);
    directClient.supportsByteRanges = false;
    assert(selectVodEbmlProfile(probe, directClient, policy).adaptationClass != MediaAdaptationClass::PassThrough);
    auto unsupported = client;
    unsupported.protocols = {MediaDeliveryProtocol::Hls};
    assert(!selectVodEbmlProfile(probe, unsupported, policy).available);
    assert(!selectVodEbmlProfile({}, client, policy).available);
    auto noH264 = client;
    noH264.videoCodecs = {MediaCodec::Vp8};
    assert(!selectVodEbmlProfile(probe, noH264, policy).available);

    const auto profile = selectVodEbmlProfile(probe, client, policy);
    assert(profile.available && profile.container == MediaContainer::Fmp4);
    assert(profile.adaptationClass == (mode == "copy" ? MediaAdaptationClass::Remux : MediaAdaptationClass::Transcode));
    assert(profile.videoAction == (mode == "both" ? MediaTrackAction::Transcode : MediaTrackAction::Copy));
    assert(profile.audioAction == (mode == "copy" ? MediaTrackAction::Copy : MediaTrackAction::Transcode));
    const auto plan = FfmpegLiveStreamCommandBuilder().buildInheritedMatroska(
        profile, directory + "/output.mp4");
    assert(plan.valid);

    // Test-only adapter feeds one bounded range reader into the shared
    // process runner. Production seek/session ownership is not implied.
    int descriptors[2];
    assert(::pipe2(descriptors, O_CLOEXEC) == 0);
    const auto child = MediaProcessRunner().spawnLogged(
        plan.argv, directory, directory + "/ffmpeg.log", descriptors[0]);
    assert(child > 0);
    ::close(descriptors[0]);
    ::signal(SIGPIPE, SIG_IGN);
    auto reader = source->openReader(0, source->size());
    assert(reader);
    std::uint64_t total = 0;
    bool writeFailed = false;
    for (;;) {
        const auto bytes = reader();
        if (bytes.empty()) break;
        std::size_t offset = 0;
        while (offset < bytes.size()) {
            const auto count = ::write(descriptors[1], bytes.data() + offset, bytes.size() - offset);
            if (count < 0 && errno == EINTR) continue;
            if (count <= 0) { writeFailed = true; break; }
            offset += static_cast<std::size_t>(count);
        }
        total += offset;
        if (writeFailed) break;
    }
    ::close(descriptors[1]);
    int status = 0;
    pid_t waited;
    do { waited = ::waitpid(child, &status, 0); } while (waited < 0 && errno == EINTR);
    assert(waited == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    assert(!writeFailed && total == source->size());
    std::cout << "IPTV private EBML -> shared FFmpeg (" << mode << "): PASS\n";
}
