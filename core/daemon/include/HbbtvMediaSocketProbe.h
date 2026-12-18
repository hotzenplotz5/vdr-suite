#pragma once

#include "MediaCapabilities.h"
#include "MediaLiveVideoFormat.h"
#include "MediaProcessRunner.h"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

namespace hbbtv_media
{
enum class SocketMode { AllowIdle, BoundedLive };

// Parsing is independent of the client and transformation decision. ffprobe
// may report the same selected stream twice (program and stream sections).
inline std::vector<MediaLiveVideoFormat> videoFormats(const std::string& output)
{
    std::vector<MediaLiveVideoFormat> formats;
    std::istringstream lines(output);
    std::string line;
    while (std::getline(lines, line)) {
        std::map<std::string, std::string> fields;
        std::istringstream items(line);
        std::string item;
        while (std::getline(items, item, '|')) {
            const auto eq = item.find('=');
            if (eq != std::string::npos)
                fields.emplace(item.substr(0, eq), item.substr(eq + 1));
        }
        if (!fields.count("codec_name")) continue;
        const auto number = [&](const char* key) {
            const auto& value = fields[key];
            int parsed = 0;
            const auto result = std::from_chars(value.data(), value.data() + value.size(), parsed);
            return result.ec == std::errc{} && result.ptr == value.data() + value.size() ? parsed : 0;
        };
        MediaLiveVideoFormat format;
        const auto& codec = fields["codec_name"];
        format.codec = codec == "h264" ? MediaCodec::H264 :
            codec == "mpeg2video" ? MediaCodec::Mpeg2Video :
            codec == "hevc" ? MediaCodec::H265 : MediaCodec::Unknown;
        format.width = number("width");
        format.height = number("height");
        format.level = number("level");
        format.profile = fields["profile"];
        format.pixelFormat = fields["pix_fmt"];
        format.fieldOrder = fields["field_order"];
        format.colorTransfer = fields["color_transfer"];
        format.frameRate = fields["r_frame_rate"];
        format.sampleAspectRatio = fields["sample_aspect_ratio"];
        format.displayAspectRatio = fields["display_aspect_ratio"];
        formats.push_back(std::move(format));
    }
    return formats;
}

// Reject contradictory evidence rather than selecting whichever row happens
// to appear first. Unknown scan is never inferred to be progressive.
inline MediaLiveVideoFormat videoFormat(const std::string& output)
{
    const auto formats = videoFormats(output);
    if (formats.empty()) return {};
    const auto& first = formats.front();
    const auto signature = [](const MediaLiveVideoFormat& v) {
        return std::tie(v.codec, v.width, v.height, v.level, v.profile, v.pixelFormat,
            v.fieldOrder, v.colorTransfer, v.frameRate, v.sampleAspectRatio, v.displayAspectRatio);
    };
    for (const auto& format : formats)
        if (signature(format) != signature(first)) return {};
    return first;
}

inline bool compatibleVideo(const std::string& output,
                            const ClientMediaCapabilities& client,
                            SocketMode mode = SocketMode::AllowIdle)
{
    const auto formats = videoFormats(output);
    return !formats.empty() && std::all_of(formats.begin(), formats.end(), [&](const auto& format) {
        return format.h264Compatible() && format.pixelFormat == "yuv420p" &&
            format.fieldOrder == "progressive" &&
            mediaLiveNativeSizeFits(format, client) &&
            format.sdr(mode == SocketMode::BoundedLive);
    });
}

struct VideoEvidence
{
    bool copy = false;
    bool nativeCandidate = false;
    MediaLiveVideoFormat format;
    unsigned attempts = 0;
    std::size_t sampleBytes = 0;
    long long elapsedMs = 0;
    long long firstPacketBytesMs = -1; // first 188 bytes, not a decoded picture
    long long firstProbeMs = -1;
    long long probeWorkMs = 0;
    const char* reason = "no_connection";
};

// HEVC is outside the currently proven Live transforms. MPEG-2 requires
// complete source evidence just like H.264; PMT-only evidence cannot stop probing.
inline bool knownOtherVideoCodec(const std::string& output)
{
    std::istringstream lines(output);
    std::string line;
    bool found = false;
    while (std::getline(lines, line)) {
        std::istringstream fields(line);
        std::string field;
        while (std::getline(fields, field, '|')) {
            if (field.compare(0, 11, "codec_name=") != 0) continue;
            if (field != "codec_name=hevc")
                return false;
            found = true;
        }
    }
    return found;
}

// Own the sole provider connection until the existing FFmpeg worker inherits
// it as stdin. The probe sees only a bounded copy, never consumes TS bytes.
class SocketProbe
{
public:
    explicit SocketProbe(const std::string& path,
                         SocketMode mode = SocketMode::AllowIdle)
        : mode_(mode)
    {
        sockaddr_un address{};
        if (path.empty() || path.size() >= sizeof(address.sun_path)) return;
        address.sun_family = AF_UNIX;
        std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
        fd_ = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
        if (fd_ < 0) return;
        // FFmpeg pipe:0 reads the inherited descriptor directly. Short kernel
        // reads return EAGAIN during a stall so FFmpeg's existing rw_timeout
        // can enforce the same five-second budget as unix://. Do this before
        // connecting: a setup failure can still use the original unix path
        // without ever disconnecting a successful first consumer.
        if (mode_ == SocketMode::BoundedLive) {
            const timeval readSlice{0, 20000};
            if (::setsockopt(fd_, SOL_SOCKET, SO_RCVTIMEO,
                             &readSlice, sizeof(readSlice)) != 0) {
                ::close(fd_);
                fd_ = -1;
                return;
            }
        }
        if (::connect(fd_, reinterpret_cast<const sockaddr*>(&address),
                      sizeof(address)) != 0) {
            ::close(fd_);
            fd_ = -1;
            return;
        }
        // FFmpeg must see blocking input, including a legitimate HbbTV pause.
        const int flags = ::fcntl(fd_, F_GETFL);
        if (flags >= 0) (void)::fcntl(fd_, F_SETFL, flags & ~O_NONBLOCK);
    }
    // The IPTV HTTP owner hands over its already connected media reader.
    // The probe owns this descriptor exactly as for a native Unix socket.
    explicit SocketProbe(int connectedFd, SocketMode mode)
        : mode_(mode), fd_(connectedFd), inheritedInput_(true)
    {
        if (fd_ >= 0 && mode_ == SocketMode::BoundedLive) {
            const timeval readSlice{0, 20000};
            if (::setsockopt(fd_, SOL_SOCKET, SO_RCVTIMEO,
                             &readSlice, sizeof(readSlice)) != 0) {
                ::close(fd_);
                fd_ = -1;
            }
        }
    }
    ~SocketProbe() { if (fd_ >= 0) ::close(fd_); }
    SocketProbe(const SocketProbe&) = delete;
    SocketProbe& operator=(const SocketProbe&) = delete;
    int fd() const { return fd_; }

    bool videoCopy(const std::string& directory,
                   const ClientMediaCapabilities& client) const
    {
        return videoEvidence(directory, client).copy;
    }

    VideoEvidence videoEvidence(const std::string& directory,
                                const ClientMediaCapabilities& client) const
    {
        if (fd_ < 0) return {};
        if (mode_ == SocketMode::BoundedLive)
            return liveVideoEvidence(directory, client);
        using namespace std::chrono;
        std::vector<char> prefix(256 * 1024);
        std::size_t count = 0;
        const auto deadline = steady_clock::now() + milliseconds(600);
        do {
            const auto n = ::recv(fd_, prefix.data(), prefix.size(),
                                  MSG_PEEK | MSG_DONTWAIT);
            if (n > 0) count = static_cast<std::size_t>(n);
            if (n == 0 || count >= 192 * 1024) break;
            std::this_thread::sleep_for(milliseconds(20));
        } while (steady_clock::now() < deadline);
        if (count < 188) return {};
        return probePrefix(directory, client, prefix, count, milliseconds(1500));
    }

private:
    VideoEvidence liveVideoEvidence(const std::string& directory,
                                    const ClientMediaCapabilities& client) const
    {
        using namespace std::chrono;
        const auto started = steady_clock::now();
        // Keep the original aggregate budget (600 ms + 1500 ms). Share it
        // adaptively between arrival of the first frame and at most two
        // short ffprobe runs, without adding another source connection.
        const auto deadline = started + milliseconds(2100);
        const auto collectUntil = started + milliseconds(1400);
        // A late clean-start source can deliver its first bytes after the
        // normal collection window. Reserve 300 ms of the unchanged total
        // budget for one real probe instead of immediately choosing fallback.
        const auto lateCollectUntil = started + milliseconds(1800);
        const auto firstWait = started + milliseconds(600);
        std::vector<char> prefix(256 * 1024);
        std::size_t count = 0;
        std::size_t lastProbeBytes = 0;
        auto lastGrowth = started;
        VideoEvidence evidence;
        evidence.reason = "no_sample";
        unsigned attempts = 0;
        long long firstPacketBytesMs = -1;
        long long firstProbeMs = -1;
        long long probeWorkMs = 0;

        for (;;) {
            const auto n = ::recv(fd_, prefix.data(), prefix.size(),
                                  MSG_PEEK | MSG_DONTWAIT);
            if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK &&
                errno != EINTR) {
                evidence.reason = "peek_failed";
                break;
            }
            const auto now = steady_clock::now();
            if (n > 0) {
                // A short trailing packet is not useful to the TS demuxer.
                const auto aligned = inheritedInput_ && n >= 8 && !std::memcmp(prefix.data()+4, "ftyp", 4)
                    ? static_cast<std::size_t>(n) : static_cast<std::size_t>(n) / 188 * 188;
                if (aligned >= 188 && firstPacketBytesMs < 0)
                    firstPacketBytesMs = duration_cast<milliseconds>(now - started).count();
                if (aligned > count) {
                    count = aligned;
                    lastGrowth = now;
                }
            }
            pollfd descriptor{fd_, 0, 0};
            const bool peerClosed = n == 0 ||
                (::poll(&descriptor, 1, 0) > 0 &&
                 (descriptor.revents & (POLLHUP | POLLERR | POLLNVAL)));
            const bool settled = now - lastGrowth >= milliseconds(80);
            // Small writes and Unix socket bookkeeping may fill the
            // send queue far below 192 KiB.
            // A settled smaller prefix may already carry all codec evidence.
            const bool ready = peerClosed || count >= 192 * 1024 ||
                (settled && (count >= 16 * 1024 || now >= firstWait)) ||
                (now >= collectUntil && (attempts != 0 || count >= 16 * 1024)) ||
                now >= lateCollectUntil;
            if (count >= 188 && count > lastProbeBytes && ready && now < deadline) {
                const auto remaining = duration_cast<milliseconds>(
                    deadline - steady_clock::now());
                if (remaining.count() <= 0) break;
                // Retain the previous per-process allowance when the
                // aggregate budget permits it, including on a loaded host.
                const auto timeout = std::min(remaining, milliseconds(1500));
                const auto probeStarted = steady_clock::now();
                if (firstProbeMs < 0)
                    firstProbeMs = duration_cast<milliseconds>(probeStarted - started).count();
                evidence = probePrefix(directory, client, prefix, count, timeout);
                probeWorkMs += duration_cast<milliseconds>(steady_clock::now() - probeStarted).count();
                lastProbeBytes = count;
                ++attempts;
                if (evidence.copy || (evidence.nativeCandidate && !evidence.format.nativeCalibrationKey().empty()) ||
                    std::strcmp(evidence.reason, "other_codec") == 0 ||
                    attempts >= 2 || peerClosed) break;
                // Retry only on genuinely new bytes. In particular, do not
                // repeatedly probe an unchanged prefix from a full queue.
                // Re-peek once immediately: new bytes may have arrived
                // during ffprobe even if the collection deadline just passed.
                continue;
            }
            const auto collectionDeadline = attempts == 0 ? lateCollectUntil : collectUntil;
            if (peerClosed || steady_clock::now() >= collectionDeadline) break;
            std::this_thread::sleep_for(milliseconds(20));
        }
        evidence.attempts = attempts;
        evidence.firstPacketBytesMs = firstPacketBytesMs;
        evidence.firstProbeMs = firstProbeMs;
        evidence.probeWorkMs = probeWorkMs;
        evidence.sampleBytes = lastProbeBytes;
        evidence.elapsedMs = duration_cast<milliseconds>(
            steady_clock::now() - started).count();
        return evidence;
    }

    VideoEvidence probePrefix(const std::string& directory,
                              const ClientMediaCapabilities& client,
                              const std::vector<char>& prefix,
                              std::size_t count,
                              std::chrono::milliseconds timeout) const
    {
        const bool mp4 = inheritedInput_ && count >= 8 && !std::memcmp(prefix.data()+4, "ftyp", 4);
        const std::string sample = directory + (mp4 ? "/source-probe.mp4" : "/source-probe.ts");
        // The existing private MediaSession workspace owns this temporary copy.
        bool written = false;
        {
            std::ofstream out(sample, std::ios::binary | std::ios::trunc);
            out.write(prefix.data(), static_cast<std::streamsize>(count));
            out.close();
            written = static_cast<bool>(out);
        }
        VideoEvidence evidence;
        evidence.reason = "sample_write_failed";
        evidence.sampleBytes = count;
        evidence.attempts = 1;
        if (written) {
            const auto probe = MediaProcessRunner().runAndCapture({
                "/usr/bin/ffprobe", "-v", "error", "-protocol_whitelist", "file", "-f", mp4 ? "mov" : "mpegts",
                "-analyzeduration", "1000000", "-probesize", "262144",
                "-select_streams", "v:0", "-show_entries",
                "stream=codec_name,profile,pix_fmt,field_order,width,height,level,color_transfer,r_frame_rate,sample_aspect_ratio,display_aspect_ratio",
                "-of", "compact=p=0:nk=0", sample
            }, directory, timeout, 16384);
            evidence.reason = probe.timedOut ? "probe_timeout" : "probe_failed";
            if (probe.success) {
                evidence.copy = compatibleVideo(probe.output, client, mode_);
                evidence.format = videoFormat(probe.output);
                evidence.nativeCandidate = !evidence.copy && mode_ == SocketMode::BoundedLive &&
                    evidence.format.nativeDeinterlaceSupported() &&
                    mediaLiveNativeSizeFits(evidence.format, client);
                evidence.reason = evidence.copy ? "copy_eligible" :
                    evidence.nativeCandidate ? "native_deinterlace_candidate" :
                    knownOtherVideoCodec(probe.output) ? "other_codec" :
                    "incomplete_or_unsupported";
            }
        }
        (void)::unlink(sample.c_str());
        return evidence;
    }
    SocketMode mode_;
    int fd_ = -1;
    bool inheritedInput_ = false;
};
} // namespace hbbtv_media
