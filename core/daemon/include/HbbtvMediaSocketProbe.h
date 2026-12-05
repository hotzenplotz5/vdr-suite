#pragma once

#include "MediaCapabilities.h"
#include "MediaProcessRunner.h"

#include <charconv>
#include <chrono>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

namespace hbbtv_media
{
enum class SocketMode { AllowIdle, BoundedLive };

// Only positive stream evidence permits video copy. Unknown field order is
// deliberately not interpreted as progressive. Audio is still normalized.
inline bool compatibleVideo(const std::string& output,
                            const ClientMediaCapabilities& client,
                            SocketMode mode = SocketMode::AllowIdle,
                            bool liveDeinterlace = false)
{
    if (liveDeinterlace && mode != SocketMode::BoundedLive) return false;
    std::istringstream lines(output);
    std::string line;
    bool found = false;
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
            const auto result = std::from_chars(value.data(),
                value.data() + value.size(), parsed);
            return result.ec == std::errc{} &&
                result.ptr == value.data() + value.size() ? parsed : 0;
        };
        const auto& profile = fields["profile"];
        const auto& transfer = fields["color_transfer"];
        const int width = number("width"), height = number("height");
        const int level = number("level");
        const auto& scan = fields["field_order"];
        const bool scanSupported = liveDeinterlace
            ? ((scan == "tt" || scan == "bb" || scan == "tb" || scan == "bt") &&
               width == 1920 && height == 1080)
            : scan == "progressive";
        if (fields["codec_name"] != "h264" ||
            fields["pix_fmt"] != "yuv420p" || !scanSupported ||
            (profile != "High" && profile != "Main" &&
             profile != "Baseline" && profile != "Constrained Baseline") ||
            level <= 0 || level > 42 || width <= 0 || height <= 0 ||
            (client.maxVideoWidth > 0 && width > client.maxVideoWidth) ||
            (client.maxVideoHeight > 0 && height > client.maxVideoHeight) ||
            transfer == "smpte2084" || transfer == "arib-std-b67")
            return false;
        // Broadcast H.264 with explicitly non-SDR transfer is not a copy
        // candidate. Unspecified transfer is common for conventional 8-bit DVB.
        if (mode == SocketMode::BoundedLive && !transfer.empty() &&
            transfer != "unknown" && transfer != "unspecified" &&
            transfer != "bt709" && transfer != "smpte170m" &&
            transfer != "bt470m" && transfer != "bt470bg" &&
            transfer != "iec61966-2-1") return false;
        found = true;
    }
    return found;
}

// Hardware eligibility requires positive 8-bit SDR 1080i H.264 evidence.
struct VideoEvidence
{
    bool copy = false;
    bool liveH264Deinterlace = false;
};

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

        const std::string sample = directory + "/source-probe.ts";
        // The existing private MediaSession workspace owns this temporary copy.
        bool written = false;
        {
            std::ofstream out(sample, std::ios::binary | std::ios::trunc);
            out.write(prefix.data(), static_cast<std::streamsize>(count));
            out.close();
            written = static_cast<bool>(out);
        }
        VideoEvidence evidence;
        if (written) {
            const auto probe = MediaProcessRunner().runAndCapture({
                "/usr/bin/ffprobe", "-v", "error", "-f", "mpegts",
                "-analyzeduration", "1000000", "-probesize", "262144",
                "-select_streams", "v:0", "-show_entries",
                "stream=codec_name,profile,pix_fmt,field_order,width,height,level,color_transfer",
                "-of", "compact=p=0:nk=0", sample
            }, directory, milliseconds(1500), 16384);
            if (probe.success) {
                evidence.copy = compatibleVideo(probe.output, client, mode_);
                if (!evidence.copy && mode_ == SocketMode::BoundedLive)
                    evidence.liveH264Deinterlace =
                        compatibleVideo(probe.output, client, mode_, true);
            }
        }
        (void)::unlink(sample.c_str());
        return evidence;
    }
private:
    SocketMode mode_;
    int fd_ = -1;
};
} // namespace hbbtv_media
