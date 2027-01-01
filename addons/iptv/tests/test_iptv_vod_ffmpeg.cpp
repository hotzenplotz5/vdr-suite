// SPDX-License-Identifier: GPL-3.0-or-later
#include "FfmpegLiveStreamCommandBuilder.h"
#include "IptvVodHttpSource.h"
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
    assert(mode == "copy" || mode == "audio" || mode == "both");
    auto source = IptvVodHttpSource::open(base,
        MediaByteSource::Clock::now() + std::chrono::seconds(20));
    assert(source && source->contentType() ==
        (mode == "both" ? "video/webm" : "video/x-matroska"));

    // Exercise the existing typed FFmpeg plan, not a second command builder.
    // These are explicit test profiles, not runtime codec negotiation.
    MediaPresentationProfile profile;
    profile.available = true;
    profile.profileId = "vod-adaptation-test";
    profile.protocol = MediaDeliveryProtocol::Progressive;
    profile.container = MediaContainer::Fmp4;
    profile.adaptationClass = mode == "copy" ? MediaAdaptationClass::Remux :
        MediaAdaptationClass::Transcode;
    profile.videoAction = mode == "both" ? MediaTrackAction::Transcode : MediaTrackAction::Copy;
    profile.audioAction = mode == "copy" ? MediaTrackAction::Copy : MediaTrackAction::Transcode;
    profile.sourceVideoStreamIndex = profile.sourceAudioStreamIndex = 0;
    profile.targetVideoCodec = MediaCodec::H264;
    profile.targetAudioCodec = MediaCodec::Aac;
    profile.targetVideoWidth = 128;
    profile.targetVideoHeight = 96;
    profile.targetAudioChannels = 1;
    profile.videoEncoderPreset = MediaSoftwareEncoderPreset::Superfast;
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
