#pragma once

#include "MediaCapabilities.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

struct FfmpegLiveStreamCommandPlan
{
    bool valid = false;
    std::string reasonCode;
    std::vector<std::string> argv;
};

enum class FfmpegLiveStreamReadTimeoutPolicy
{
    Bounded,
    AllowIdle
};

class FfmpegLiveStreamCommandBuilder
{
    enum class InputFormat { MpegTs, FragmentedMp4, Matroska, MatroskaSeekConcat };
public:
    FfmpegLiveStreamCommandPlan build(
        const MediaPresentationProfile& profile,
        const std::string& unixSocketPath,
        const std::string& outputPath,
        FfmpegLiveStreamReadTimeoutPolicy readTimeoutPolicy =
            FfmpegLiveStreamReadTimeoutPolicy::Bounded,
        bool inheritedSocket = false) const
    {
        // Preserve profile validation and the native Unix pathname contract.
        if (!profile.available ||
            profile.protocol != MediaDeliveryProtocol::Progressive ||
            profile.container != MediaContainer::Fmp4) {
            FfmpegLiveStreamCommandPlan plan;
            plan.reasonCode = "profile_is_not_live_progressive_fmp4";
            return plan;
        }
        // sockaddr_un.sun_path is 108 bytes including its NUL terminator.
        if (!validAbsolutePath(unixSocketPath, 107)) {
            FfmpegLiveStreamCommandPlan plan;
            plan.reasonCode = "invalid_live_source_socket";
            return plan;
        }
        return buildInput(profile, inheritedSocket ? "pipe:0" : "unix://" + unixSocketPath,
                          outputPath, readTimeoutPolicy);
    }

    FfmpegLiveStreamCommandPlan buildInheritedMp4(
        const MediaPresentationProfile& profile, const std::string& outputPath) const
    {
        return buildInput(profile, "pipe:0", outputPath,
                          FfmpegLiveStreamReadTimeoutPolicy::Bounded, true, InputFormat::FragmentedMp4);
    }

    // A finite HLS owner feeds whole, already acquired TS/fMP4 segments on
    // the inherited descriptor. No origin URI, external demux or live-edge
    // packet dropping. The owner must separately confirm all transfers.
    FfmpegLiveStreamCommandPlan buildInheritedFiniteHls(
        const MediaPresentationProfile& profile, bool fragmentedMp4, const std::string& outputPath,
        std::optional<std::int64_t> sourceTimestampOffsetMicroseconds=std::nullopt) const
    {
        const bool softwareVideo=profile.videoAction==MediaTrackAction::Transcode&&
            profile.videoEncoderBackend==MediaVideoEncoderBackend::SoftwareX264&&!profile.deinterlaceVideo;
        if(sourceTimestampOffsetMicroseconds&&((profile.videoAction!=MediaTrackAction::Copy&&!softwareVideo)||
            (profile.audioAction!=MediaTrackAction::Copy&&profile.audioAction!=MediaTrackAction::Omit)))return {};
        auto plan=buildInput(profile, "pipe:0", outputPath,
                          FfmpegLiveStreamReadTimeoutPolicy::Bounded, true,
                          fragmentedMp4 ? InputFormat::FragmentedMp4 : InputFormat::MpegTs, true);
        if(sourceTimestampOffsetMicroseconds&&plan.valid){
            // Retain the verified source-relative timeline, including the
            // decoder preroll. The browser removes the bias and starts at
            // the requested interior position, not the segment boundary.
            // Software encoding must neither invent frames in the initial
            // timestamp gap nor round source PTS to a different frame grid.
            plan.argv.insert(plan.argv.begin()+1,"-copyts");
            if(softwareVideo)plan.argv.insert(plan.argv.end()-1,{"-fps_mode","passthrough","-enc_time_base","-1"});
            const auto flags=std::find(plan.argv.begin(),plan.argv.end(),"-movflags");
            *(flags+1)+="+frag_discont";
            plan.argv.insert(plan.argv.end()-1,{"-output_ts_offset",std::to_string(*sourceTimestampOffsetMicroseconds)+"us",
                "-avoid_negative_ts","disabled","-use_editlist","0"});
        }
        return plan;
    }

    // Finite Matroska/WebM bytes from the authorized private source can use
    // the same typed track/encoder plan. This is a linear conversion input;
    // a VOD owner must still provide a separate, truthful seek timeline.
    FfmpegLiveStreamCommandPlan buildInheritedMatroska(
        const MediaPresentationProfile& profile, const std::string& outputPath) const
    {
        return buildInput(profile, "pipe:0", outputPath,
                          FfmpegLiveStreamReadTimeoutPolicy::Bounded, true, InputFormat::Matroska);
    }

    // A trusted owner supplies a single generated concat script on stdin.
    // Its private HTTP headers and inpoint are never command-line arguments.
    // Only the existing MediaGateway can authorize the source.
    FfmpegLiveStreamCommandPlan buildInheritedMatroskaSeek(
        const MediaPresentationProfile& profile, const std::string& outputPath, bool trimPreroll = false,
        std::optional<std::int64_t> copyTimestampOffsetSeconds = std::nullopt) const
    {
        // Output-side accurate trim requires a decoded video stream. Copy
        // can only start at a later keyframe and must retain its old plan.
        if (trimPreroll && profile.videoAction != MediaTrackAction::Transcode) return {};
        if (copyTimestampOffsetSeconds && (trimPreroll || profile.videoAction != MediaTrackAction::Copy)) return {};
        auto plan = buildInput(profile, "pipe:0", outputPath,
                          FfmpegLiveStreamReadTimeoutPolicy::Bounded, true, InputFormat::MatroskaSeekConcat);
        if (trimPreroll && plan.valid) {
            const auto input = std::find(plan.argv.begin(),plan.argv.end(),"-i");
            plan.argv.insert(input+2, {"-ss", "0"});
            plan.argv.insert(plan.argv.begin()+1, "-copyts");
        }
        if (copyTimestampOffsetSeconds && plan.valid) {
            // frag_discont preserves the initial absolute decode timestamp
            // in tfdt instead of resetting every track to zero. No edit-list
            // gap is needed; the MSE owner removes the known timestamp bias.
            plan.argv.insert(plan.argv.begin()+1, "-copyts");
            const auto flags = std::find(plan.argv.begin(),plan.argv.end(),"-movflags");
            *(flags+1) += "+frag_discont";
            plan.argv.insert(plan.argv.end()-1, {"-output_ts_offset",std::to_string(*copyTimestampOffsetSeconds),
                "-avoid_negative_ts","disabled","-use_editlist","0"});
        }
        return plan;
    }

    // An already connected TS descriptor can come from the IPTV input owner,
    // with no synthetic socket pathname and no network URL in argv.
    FfmpegLiveStreamCommandPlan buildInheritedTs(
        const MediaPresentationProfile& profile,
        const std::string& outputPath) const
    {
        return buildInput(profile, "pipe:0", outputPath,
                          FfmpegLiveStreamReadTimeoutPolicy::Bounded, true);
    }

private:
    FfmpegLiveStreamCommandPlan buildInput(
        const MediaPresentationProfile& profile,
        const std::string& input,
        const std::string& outputPath,
        FfmpegLiveStreamReadTimeoutPolicy readTimeoutPolicy,
        bool stripMetadata = false, InputFormat format = InputFormat::MpegTs, bool finiteHls = false) const
    {
        FfmpegLiveStreamCommandPlan plan;
        if (!profile.available ||
            profile.protocol != MediaDeliveryProtocol::Progressive ||
            profile.container != MediaContainer::Fmp4) {
            plan.reasonCode = "profile_is_not_live_progressive_fmp4";
            return plan;
        }
        if (!validAbsolutePath(outputPath, 512)) {
            plan.reasonCode = "invalid_live_stream_output";
            return plan;
        }

        plan.argv = {
            "/usr/bin/ffmpeg",
            "-nostdin",
            "-hide_banner",
            "-loglevel", (format == InputFormat::MatroskaSeekConcat || finiteHls) ? "error" : "warning",
            "-y"
        };

        if (usesVaapiInput(profile)) {
            if (!validVaapiDevice(profile.videoHardwareDevice)) {
                plan.reasonCode = "unsupported_live_video_transformation";
                return plan;
            }
            plan.argv.insert(plan.argv.end(), {
                "-init_hw_device", "vaapi=va:" + profile.videoHardwareDevice,
                "-filter_hw_device", "va",
                "-hwaccel", "vaapi",
                "-hwaccel_device", "va",
                "-hwaccel_output_format", "vaapi"
            });
        }

        // This FFmpeg process is the one and only consumer of the native live
        // socket. Give it enough probe budget to resolve DVB audio/video codec
        // parameters without an earlier ffprobe consumer disconnecting from the
        // SuiteBridge replay window.
        // Preserve startup packets for copy: the source keyframe and codec
        // parameters are needed by the fMP4 muxer. Keep the existing low-delay
        // flag for software Live-TV transcoding and leave HbbTV unchanged.
        // Hardware deinterlacing also needs the initial decoder references.
        if (!finiteHls && readTimeoutPolicy == FfmpegLiveStreamReadTimeoutPolicy::Bounded &&
            format == InputFormat::MpegTs && profile.videoAction != MediaTrackAction::Copy &&
            !(usesVaapiInput(profile) && profile.deinterlaceVideo))
        {
            plan.argv.insert(plan.argv.end(), {"-fflags", "+nobuffer"});
        }
        plan.argv.insert(plan.argv.end(), {
            "-analyzeduration", "1000000",
            "-probesize", "1048576"
        });

        // Ordinary live receivers remain bounded when their native source
        // stops producing data. HbbTV broadband media is different: Pause may
        // legitimately leave the same socket and media revision idle until a
        // later Resume, so that path must not kill FFmpeg after five seconds.
        if (readTimeoutPolicy ==
            FfmpegLiveStreamReadTimeoutPolicy::Bounded)
        {
            plan.argv.insert(plan.argv.end(), {
                "-rw_timeout", "5000000"
            });
        }

        if (format == InputFormat::MatroskaSeekConcat)
            plan.argv.insert(plan.argv.end(), {"-xerror", "-protocol_whitelist", "pipe,http,tcp", "-safe", "0"});
        else if (finiteHls)
            plan.argv.insert(plan.argv.end(), {"-xerror", "-protocol_whitelist", "pipe"});
        else if (format != InputFormat::MpegTs)
            plan.argv.insert(plan.argv.end(), {"-protocol_whitelist", "pipe"});
        if (format == InputFormat::FragmentedMp4)
            plan.argv.insert(plan.argv.end(), {"-enable_drefs", "0"});
        const char* demuxer = format == InputFormat::FragmentedMp4 ? "mov" :
            format == InputFormat::MatroskaSeekConcat ? "concat" :
            format == InputFormat::Matroska ? "matroska" : "mpegts";
        plan.argv.insert(plan.argv.end(), {"-f", demuxer, "-i", input});

        if (!appendTrackMaps(plan.argv, profile)) {
            plan.reasonCode = "selected_live_track_missing";
            return plan;
        }
        plan.argv.push_back("-sn");
        if (stripMetadata)
            plan.argv.insert(plan.argv.end(), {"-map_metadata", "-1", "-map_chapters", "-1"});

        if (!appendVideoPlan(plan.argv, profile,
                readTimeoutPolicy == FfmpegLiveStreamReadTimeoutPolicy::Bounded)) {
            plan.reasonCode = "unsupported_live_video_transformation";
            return plan;
        }
        if (!appendAudioPlan(plan.argv, profile)) {
            plan.reasonCode = "unsupported_live_audio_transformation";
            return plan;
        }

        plan.argv.insert(plan.argv.end(), {
            "-f", "mp4",
            "-movflags", "+empty_moov+default_base_moof+frag_keyframe+omit_tfhd_offset",
            "-frag_duration", "250000",
            "-min_frag_duration", "100000",
            "-flush_packets", "1",
            outputPath
        });
        plan.valid = true;
        return plan;
    }

public:
    // Branch-local compatibility overload. Live-TV has exactly one native TS
    // consumer: FFmpeg itself. Normalize video to browser-safe progressive H.264
    // and only deinterlace frames that the decoder marks as interlaced.
    FfmpegLiveStreamCommandPlan build(
        const std::string& unixSocketPath,
        const std::string& outputPath) const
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
        profile.targetVideoWidth = 0;
        profile.targetVideoHeight = 0;
        profile.deinterlaceVideo = true;
        profile.videoTranscodeWorkload = MediaTranscodeWorkload::Deinterlace;
        profile.videoEncoderBackend = MediaVideoEncoderBackend::SoftwareX264;
        profile.videoEncoderPreset = MediaSoftwareEncoderPreset::Superfast;
        return build(profile, unixSocketPath, outputPath);
    }

private:
    static const char* x264PresetName(MediaSoftwareEncoderPreset preset)
    {
        switch (preset) {
        case MediaSoftwareEncoderPreset::Superfast: return "superfast";
        case MediaSoftwareEncoderPreset::Veryfast: return "veryfast";
        case MediaSoftwareEncoderPreset::Faster: return "faster";
        case MediaSoftwareEncoderPreset::Fast: return "fast";
        }
        return nullptr;
    }

    static bool appendTrackMaps(
        std::vector<std::string>& argv,
        const MediaPresentationProfile& profile)
    {
        if (profile.videoAction != MediaTrackAction::Omit) {
            if (profile.sourceVideoStreamIndex < 0) return false;
            argv.push_back("-map");
            argv.push_back("0:v:" + std::to_string(profile.sourceVideoStreamIndex) + "?");
        }
        if (profile.audioAction != MediaTrackAction::Omit) {
            if (profile.sourceAudioStreamIndex < 0) return false;
            argv.push_back("-map");
            argv.push_back("0:a:" + std::to_string(profile.sourceAudioStreamIndex) + "?");
        }
        return true;
    }

    static bool validVideoSize(const MediaPresentationProfile& profile)
    {
        return profile.targetVideoWidth >= 2 && profile.targetVideoHeight >= 2 &&
            profile.targetVideoWidth <= 16384 && profile.targetVideoHeight <= 16384 &&
            profile.targetVideoWidth % 2 == 0 && profile.targetVideoHeight % 2 == 0;
    }

    static bool nativeVideoSize(const MediaPresentationProfile& profile)
    {
        return profile.targetVideoWidth == 0 && profile.targetVideoHeight == 0;
    }

    static bool appendVideoPlan(
        std::vector<std::string>& argv,
        const MediaPresentationProfile& profile,
        bool boundedLive)
    {
        switch (profile.videoAction) {
        case MediaTrackAction::Omit:
            argv.push_back("-vn");
            return true;
        case MediaTrackAction::Copy:
            if (profile.targetVideoCodec != MediaCodec::H264 || profile.deinterlaceVideo)
                return false;
            argv.insert(argv.end(), {"-c:v", "copy"});
            return true;
        case MediaTrackAction::Transcode:
            break;
        }

        if (profile.targetVideoCodec != MediaCodec::H264)
            return false;

        const bool preserveNativeSize = nativeVideoSize(profile);
        const bool resizeExplicitly = validVideoSize(profile);
        if (!preserveNativeSize && !resizeExplicitly) return false;

        if (profile.videoEncoderBackend == MediaVideoEncoderBackend::SoftwareX264) {
            const char* preset = x264PresetName(profile.videoEncoderPreset);
            if (preset == nullptr) return false;
            argv.insert(argv.end(), {
                "-c:v", "libx264",
                "-preset", preset,
                "-tune", "zerolatency",
                "-crf", "20"
            });

            std::string filter;
            if (profile.deinterlaceVideo) {
                filter = "bwdif=mode=send_frame:parity=auto:deint=interlaced";
            }
            if (resizeExplicitly) {
                if (!filter.empty()) filter += ",";
                filter += "scale=" + std::to_string(profile.targetVideoWidth) + ":" +
                    std::to_string(profile.targetVideoHeight);
            }
            if (!filter.empty()) {
                argv.push_back("-vf");
                argv.push_back(filter);
            }
            argv.insert(argv.end(), {"-pix_fmt", "yuv420p"});
            return true;
        }

        if (profile.videoEncoderBackend == MediaVideoEncoderBackend::Vaapi) {
            const bool liveDeinterlace = boundedLive &&
                profile.profileId == "live-progressive-fmp4" &&
                profile.deinterlaceVideo && preserveNativeSize &&
                profile.videoTranscodeWorkload == MediaTranscodeWorkload::Deinterlace;
            if (liveDeinterlace && validVaapiDevice(profile.videoHardwareDevice)) {
                argv.insert(argv.end(), {
                    "-c:v", "h264_vaapi", "-qp", "22", "-bf", "0",
                    "-vf", "deinterlace_vaapi=mode=default:rate=frame:auto=1,scale_vaapi=format=nv12"
                });
                return true;
            }
            if (profile.deinterlaceVideo || !resizeExplicitly ||
                !validVaapiDevice(profile.videoHardwareDevice)) {
                return false;
            }
            argv.insert(argv.end(), {
                "-c:v", "h264_vaapi",
                "-qp", "22",
                "-vf",
                "scale_vaapi=w=" + std::to_string(profile.targetVideoWidth) +
                    ":h=" + std::to_string(profile.targetVideoHeight) + ":format=nv12"
            });
            return true;
        }

        return false;
    }

    static bool appendAudioPlan(
        std::vector<std::string>& argv,
        const MediaPresentationProfile& profile)
    {
        switch (profile.audioAction) {
        case MediaTrackAction::Omit:
            argv.push_back("-an");
            return true;
        case MediaTrackAction::Copy:
            if (profile.targetAudioCodec != MediaCodec::Aac) return false;
            argv.insert(argv.end(), {"-c:a", "copy", "-bsf:a", "aac_adtstoasc"});
            return true;
        case MediaTrackAction::Transcode:
            if (profile.targetAudioCodec != MediaCodec::Aac ||
                profile.targetAudioChannels < 0 || profile.targetAudioChannels > 32) {
                return false;
            }
            argv.insert(argv.end(), {"-c:a", "aac", "-b:a", "192k"});
            if (profile.targetAudioChannels > 0) {
                argv.push_back("-ac");
                argv.push_back(std::to_string(profile.targetAudioChannels));
            }
            return true;
        }
        return false;
    }

    static bool usesVaapiInput(const MediaPresentationProfile& profile)
    {
        return profile.videoAction == MediaTrackAction::Transcode &&
            profile.videoEncoderBackend == MediaVideoEncoderBackend::Vaapi;
    }

    static bool validVaapiDevice(const std::string& value)
    {
        return !value.empty() && value.size() <= 512 && value.rfind("/dev/dri/", 0) == 0;
    }

    static bool validAbsolutePath(
        const std::string& value,
        std::size_t maximumLength)
    {
        if (value.empty() || value.front() != '/' || value.size() > maximumLength ||
            value.find("..") != std::string::npos || value.find('?') != std::string::npos ||
            value.find('#') != std::string::npos) {
            return false;
        }
        return std::all_of(value.begin(), value.end(), [](unsigned char character) {
            return std::isalnum(character) != 0 || character == '/' ||
                character == '-' || character == '_' || character == '.' ||
                character == ':';
        });
    }
};
