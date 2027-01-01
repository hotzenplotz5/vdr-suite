// SPDX-License-Identifier: GPL-3.0-or-later
#include "IptvVodCompatibility.h"
#include "IptvVodHttpSource.h"
#include "MediaPresentationSelector.h"
#include "MediaProcessRunner.h"

#include <algorithm>
#include <cerrno>
#include <sys/mman.h>
#include <unistd.h>

namespace vdrsuite::iptv {
FfprobeRecordingResult probeVodEbml(const IptvVodHttpSource& source)
{
    const auto container = source.contentType() == "video/webm" ? MediaContainer::WebM :
        source.contentType() == "video/x-matroska" ? MediaContainer::Matroska : MediaContainer::Unknown;
    if (container == MediaContainer::Unknown) return {};
    auto bytes = source.readProbePrefix();
    if (bytes.empty()) return {};
    // Anonymous bounded storage: no provider URL, named cache or credentials.
    const int fd = ::memfd_create("iptv-vod-probe", MFD_CLOEXEC);
    if (fd < 0) return {};
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        const auto written = ::write(fd, bytes.data() + offset, bytes.size() - offset);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) break;
        offset += static_cast<std::size_t>(written);
    }
    MediaProcessCaptureResult capture;
    if (offset == bytes.size() && ::lseek(fd, 0, SEEK_SET) == 0) {
        capture = MediaProcessRunner().runAndCapture(FfprobeRecordingSource().vodEbmlPlan().argv,
            "/", std::chrono::seconds(5), 65536, {}, nullptr, {}, fd);
    }
    ::close(fd);
    if (!capture.success || !source.available()) return {};
    return FfprobeRecordingSource().parseVodEbml(capture.output, container);
}

MediaPresentationProfile selectVodEbmlProfile(const FfprobeRecordingResult& probe,
    const ClientMediaCapabilities& client, const MediaTranscodePolicy& policy)
{
    const auto& source = probe.source;
    if (!probe.valid || source.resourceKind != MediaResourceKind::Vod ||
        (source.container != MediaContainer::Matroska && source.container != MediaContainer::WebM) ||
        source.videoStreams.empty()) return {};
    // Direct bytes cannot select tracks: only claim a single video and at
    // most one audio track here. Unknown dimensions are not positive evidence.
    const auto direct = MediaPresentationSelector().select(source, client);
    if (direct.available && direct.adaptationClass == MediaAdaptationClass::PassThrough &&
        source.videoStreams.size() == 1 && source.audioStreams.size() <= 1 &&
        source.videoStreams.front().width > 0 && source.videoStreams.front().height > 0 &&
        (source.audioStreams.empty() || source.audioStreams.front().channels > 0))
        return direct;

    // The existing EBML worker emits only progressive H264/AAC fMP4.
    // Do not assume codecs supported in WebM can also be emitted by it.
    auto compatible = client;
    compatible.protocols.erase(std::remove(compatible.protocols.begin(), compatible.protocols.end(),
        MediaDeliveryProtocol::Hls), compatible.protocols.end());
    compatible.containers.erase(std::remove_if(compatible.containers.begin(), compatible.containers.end(),
        [](auto c){return c != MediaContainer::Fmp4;}), compatible.containers.end());
    compatible.videoCodecs.erase(std::remove_if(compatible.videoCodecs.begin(), compatible.videoCodecs.end(),
        [](auto c){return c != MediaCodec::H264;}), compatible.videoCodecs.end());
    compatible.audioCodecs.erase(std::remove_if(compatible.audioCodecs.begin(), compatible.audioCodecs.end(),
        [](auto c){return c != MediaCodec::Aac;}), compatible.audioCodecs.end());
    return policy.apply(MediaPresentationSelector().select(source, compatible));
}
}
