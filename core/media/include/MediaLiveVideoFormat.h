#pragma once

#include "MediaCapabilities.h"

#include <charconv>
#include <string>

// Private live probe facts, independent of the selected encoder or client.
struct MediaLiveVideoFormat
{
    MediaCodec codec = MediaCodec::Unknown;
    int width = 0;
    int height = 0;
    int level = 0;
    std::string profile;
    std::string pixelFormat;
    std::string fieldOrder;
    std::string colorTransfer;
    std::string frameRate;
    std::string sampleAspectRatio;
    std::string displayAspectRatio;

    const char* codecName() const
    {
        switch (codec) {
        case MediaCodec::H264: return "h264";
        case MediaCodec::Mpeg2Video: return "mpeg2video";
        case MediaCodec::H265: return "hevc";
        default: return "unknown";
        }
    }

    bool interlaced() const
    {
        return fieldOrder == "tt" || fieldOrder == "bb" ||
               fieldOrder == "tb" || fieldOrder == "bt";
    }
    bool sdr(bool strict = true) const
    {
        if (colorTransfer == "smpte2084" || colorTransfer == "arib-std-b67") return false;
        return !strict || colorTransfer.empty() || colorTransfer == "unknown" ||
            colorTransfer == "unspecified" || colorTransfer == "bt709" ||
            colorTransfer == "smpte170m" || colorTransfer == "bt470m" ||
            colorTransfer == "bt470bg" || colorTransfer == "iec61966-2-1";
    }
    bool h264Compatible() const
    {
        return codec == MediaCodec::H264 && level > 0 && level <= 42 &&
            (profile == "High" || profile == "Main" || profile == "Baseline" ||
             profile == "Constrained Baseline");
    }
    bool nativeDeinterlaceSupported() const
    {
        // This is the implemented decode/filter/encode family, not a
        // resolution whitelist or a claim that the execution GPU supports it.
        return (h264Compatible() ||
                (codec == MediaCodec::Mpeg2Video && profile == "Main" && level == 8)) &&
            pixelFormat == "yuv420p" && interlaced() && sdr() &&
            width > 0 && height > 0 && width % 2 == 0 && height % 2 == 0;
    }
    std::string nativeCalibrationKey() const
    {
        if (!nativeDeinterlaceSupported()) return {};
        const auto slash = frameRate.find('/');
        if (slash == std::string::npos) return {};
        const auto positive = [](const char* start, const char* end) {
            int value = 0;
            const auto parsed = std::from_chars(start, end, value);
            return parsed.ec == std::errc{} && parsed.ptr == end && value > 0;
        };
        if (!positive(frameRate.data(), frameRate.data() + slash) ||
            !positive(frameRate.data() + slash + 1, frameRate.data() + frameRate.size()))
            return {};
        const std::string profileName = profile == "High" ? "high" :
            profile == "Main" ? "main" :
            profile == "Baseline" ? "baseline" : "constrained-baseline";
        return std::string("live-native.") + codecName() + "." + std::to_string(width) + "x" +
            std::to_string(height) + "." + profileName + "." + std::to_string(level) +
            "." + frameRate.substr(0, slash) + "-" + frameRate.substr(slash + 1) + ".vaapi";
    }
};

inline bool mediaLiveNativeSizeFits(const MediaLiveVideoFormat& source,
                                    const ClientMediaCapabilities& client)
{
    return source.width > 0 && source.height > 0 &&
        (client.maxVideoWidth <= 0 || source.width <= client.maxVideoWidth) &&
        (client.maxVideoHeight <= 0 || source.height <= client.maxVideoHeight);
}
