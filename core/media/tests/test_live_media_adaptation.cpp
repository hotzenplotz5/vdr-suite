#include "FfmpegHlsCommandBuilder.h"
#include "FfmpegLiveStreamCommandBuilder.h"
#include "FfprobeLiveSource.h"

#include <algorithm>
#include <cassert>
#include <string>
#include <vector>

namespace
{
bool contains(const std::vector<std::string>& values, const std::string& value)
{
    return std::find(values.begin(), values.end(), value) != values.end();
}

bool pair(const std::vector<std::string>& values,
          const std::string& option,
          const std::string& value)
{
    for (std::size_t i = 0; i + 1 < values.size(); ++i)
        if (values[i] == option && values[i + 1] == value) return true;
    return false;
}

MediaPresentationProfile hlsProfile()
{
    MediaPresentationProfile value;
    value.available = true;
    value.protocol = MediaDeliveryProtocol::Hls;
    value.container = MediaContainer::Fmp4;
    value.adaptationClass = MediaAdaptationClass::Remux;
    value.videoAction = MediaTrackAction::Copy;
    value.audioAction = MediaTrackAction::Copy;
    value.sourceVideoStreamIndex = 0;
    value.sourceAudioStreamIndex = 0;
    value.targetVideoCodec = MediaCodec::H264;
    value.targetAudioCodec = MediaCodec::Aac;
    value.targetVideoWidth = 1920;
    value.targetVideoHeight = 1080;
    value.targetAudioChannels = 2;
    return value;
}

MediaPresentationProfile directCopyProfile()
{
    MediaPresentationProfile value;
    value.available = true;
    value.profileId = "live-progressive-fmp4";
    value.protocol = MediaDeliveryProtocol::Progressive;
    value.container = MediaContainer::Fmp4;
    value.adaptationClass = MediaAdaptationClass::Transcode;
    value.videoAction = MediaTrackAction::Copy;
    value.audioAction = MediaTrackAction::Transcode;
    value.sourceVideoStreamIndex = 0;
    value.sourceAudioStreamIndex = 0;
    value.targetVideoCodec = MediaCodec::H264;
    value.targetAudioCodec = MediaCodec::Aac;
    value.targetVideoWidth = 1920;
    value.targetVideoHeight = 1080;
    value.targetAudioChannels = 2;
    return value;
}

MediaPresentationProfile directInterlacedProfile()
{
    MediaPresentationProfile value = directCopyProfile();
    value.videoAction = MediaTrackAction::Transcode;
    value.targetVideoWidth = 720;
    value.targetVideoHeight = 576;
    value.deinterlaceVideo = true;
    value.videoTranscodeWorkload = MediaTranscodeWorkload::Deinterlace;
    value.videoEncoderBackend = MediaVideoEncoderBackend::SoftwareX264;
    value.videoEncoderPreset = MediaSoftwareEncoderPreset::Superfast;
    return value;
}

MediaPresentationProfile directContinuousProfile()
{
    MediaPresentationProfile value = directInterlacedProfile();
    value.targetVideoWidth = 0;
    value.targetVideoHeight = 0;
    return value;
}
}

int main()
{
    const std::string socket = "/run/vdr/vdr-suite-live/lease_live_1.sock";
    const std::string unixUrl =
        "unix:///run/vdr/vdr-suite-live/lease_live_1.sock";
    const std::string invalidQueryUrl =
        unixUrl + "?timeout=5000000&type=stream";

    // Ffprobe remains covered as a reusable media component, but the Live-TV
    // runtime no longer invokes it before the direct stream worker.
    FfprobeLiveSource probe;
    const auto probePlan = probe.commandPlan(socket);
    assert(probePlan.valid);
    assert(pair(probePlan.argv, "-rw_timeout", "2000000"));
    assert(pair(probePlan.argv, "-analyzeduration", "500000"));
    assert(pair(probePlan.argv, "-probesize", "524288"));
    assert(pair(probePlan.argv, "-f", "mpegts"));
    assert(!contains(probePlan.argv, "-read_intervals"));
    assert(pair(probePlan.argv, "-of", "compact=p=0:nk=0"));
    assert(contains(probePlan.argv, unixUrl));
    assert(!contains(probePlan.argv, invalidQueryUrl));
    assert(!probe.commandPlan("relative.sock").valid);
    assert(!probe.commandPlan("/run/vdr/../tmp/socket").valid);

    const std::string interlacedOutput =
        "codec_type=video|codec_name=h264|width=720|height=576|r_frame_rate=25/1|field_order=tt\n"
        "codec_type=audio|codec_name=mp2|channels=2|tag:language=deu\n";
    const auto source = probe.parse(interlacedOutput);
    assert(source.valid);
    assert(source.source.resourceKind == MediaResourceKind::LiveChannel);
    assert(source.source.container == MediaContainer::MpegTs);
    assert(!source.source.seekable);
    assert(source.source.growing);
    assert(source.source.videoStreams.size() == 1);
    assert(source.source.videoStreams.front().codec == MediaCodec::H264);
    assert(source.source.videoStreams.front().interlaced);
    assert(source.source.videoStreams.front().width == 720);
    assert(source.source.videoStreams.front().height == 576);
    assert(source.source.audioStreams.size() == 1);
    assert(source.source.audioStreams.front().codec == MediaCodec::MpegAudio);
    assert(source.source.audioStreams.front().language == "deu");

    const auto progressiveSource = probe.parse(
        "codec_type=video|codec_name=h264|width=1920|height=1080|r_frame_rate=25/1|field_order=progressive\n"
        "codec_type=audio|codec_name=aac|channels=2|tag:language=deu\n");
    assert(progressiveSource.valid);
    assert(!progressiveSource.source.videoStreams.front().interlaced);

    const auto unknownScan = probe.parse(
        "codec_type=video|codec_name=h264|width=720|height=576|r_frame_rate=25/1|field_order=unknown\n");
    assert(!unknownScan.valid);
    assert(unknownScan.reasonCode == "live_video_scan_type_unknown");

    FfmpegHlsCommandBuilder hlsBuilder;
    auto copy = hlsProfile();
    const auto copyPlan = hlsBuilder.buildLive(copy, socket);
    assert(copyPlan.valid);
    assert(!contains(copyPlan.argv, "-re"));
    assert(!contains(copyPlan.argv, "concat"));
    assert(!contains(copyPlan.argv, "input.ffconcat"));
    assert(pair(copyPlan.argv, "-rw_timeout", "5000000"));
    assert(pair(copyPlan.argv, "-f", "mpegts"));
    assert(contains(copyPlan.argv, unixUrl));
    assert(!contains(copyPlan.argv, invalidQueryUrl));
    assert(pair(copyPlan.argv, "-c:v", "copy"));
    assert(pair(copyPlan.argv, "-c:a", "copy"));
    assert(pair(copyPlan.argv, "-hls_list_size", "8"));
    assert(pair(copyPlan.argv, "-hls_delete_threshold", "2"));
    assert(!contains(copyPlan.argv, "event"));

    auto audioTranscode = hlsProfile();
    audioTranscode.adaptationClass = MediaAdaptationClass::Transcode;
    audioTranscode.audioAction = MediaTrackAction::Transcode;
    audioTranscode.targetAudioCodec = MediaCodec::Aac;
    const auto transcodePlan = hlsBuilder.buildLive(audioTranscode, socket);
    assert(transcodePlan.valid);
    assert(pair(transcodePlan.argv, "-c:v", "copy"));
    assert(pair(transcodePlan.argv, "-c:a", "aac"));

    FfmpegLiveStreamCommandBuilder directBuilder;
    const std::string liveOutput = "/tmp/vdr-suite-live-test.fmp4";

    // Copy preserves the source keyframe and codec configuration.
    const auto directCopy = directBuilder.build(
        directCopyProfile(), socket, liveOutput);
    assert(directCopy.valid);
    assert(pair(directCopy.argv, "-c:v", "copy"));
    assert(pair(directCopy.argv, "-c:a", "aac"));
    assert(!contains(directCopy.argv, "libx264"));
    assert(!contains(directCopy.argv, "+nobuffer"));
    assert(!contains(directCopy.argv, "-vf"));
    const auto inheritedCopy = directBuilder.build(directCopyProfile(), socket,
        liveOutput, FfmpegLiveStreamReadTimeoutPolicy::Bounded, true);
    assert(inheritedCopy.valid);
    assert(pair(inheritedCopy.argv, "-i", "pipe:0"));
    assert(pair(inheritedCopy.argv, "-rw_timeout", "5000000"));
    assert(!contains(directCopy.argv, "master.m3u8"));
    assert(directCopy.argv.back() == liveOutput);

    // Private finite EBML input shares the exact track/encoder plan but
    // never drops startup frames, invokes a URL, or pretends to be seekable.
    auto vod = directCopyProfile();
    vod.profileId = "vod-adaptation";
    vod.audioAction = MediaTrackAction::Copy;
    vod.adaptationClass = MediaAdaptationClass::Remux;
    const auto mkv = directBuilder.buildInheritedMatroska(vod, liveOutput);
    assert(mkv.valid);
    assert(pair(mkv.argv, "-f", "matroska"));
    assert(pair(mkv.argv, "-i", "pipe:0"));
    assert(pair(mkv.argv, "-protocol_whitelist", "pipe"));
    assert(pair(mkv.argv, "-map_metadata", "-1"));
    assert(pair(mkv.argv, "-map_chapters", "-1"));
    assert(pair(mkv.argv, "-c:v", "copy"));
    assert(pair(mkv.argv, "-c:a", "copy"));
    assert(!contains(mkv.argv, "+nobuffer"));
    assert(!contains(mkv.argv, "-enable_drefs"));
    assert(!contains(mkv.argv, "-ss"));
    assert(!directBuilder.buildInheritedMatroska(vod, "https://example.test/output").valid);
    vod.audioAction = MediaTrackAction::Transcode;
    const auto mkvAudio = directBuilder.buildInheritedMatroska(vod, liveOutput);
    assert(mkvAudio.valid && pair(mkvAudio.argv, "-c:v", "copy") && pair(mkvAudio.argv, "-c:a", "aac"));
    vod.videoAction = MediaTrackAction::Transcode;
    const auto mkvSoftware = directBuilder.buildInheritedMatroska(vod, liveOutput);
    assert(mkvSoftware.valid && pair(mkvSoftware.argv, "-c:v", "libx264"));
    assert(!contains(mkvSoftware.argv, "+nobuffer"));
    vod.videoEncoderBackend = MediaVideoEncoderBackend::Vaapi;
    vod.videoHardwareDevice = "/dev/dri/renderD128";
    const auto mkvHardware = directBuilder.buildInheritedMatroska(vod, liveOutput);
    assert(mkvHardware.valid && pair(mkvHardware.argv, "-c:v", "h264_vaapi"));
    assert(pair(mkvHardware.argv, "-hwaccel_output_format", "vaapi"));
    assert(!contains(mkvHardware.argv, "+nobuffer"));

    const auto directInterlaced = directBuilder.build(
        directInterlacedProfile(), socket, liveOutput);
    assert(directInterlaced.valid);
    assert(pair(directInterlaced.argv, "-c:v", "libx264"));
    assert(pair(directInterlaced.argv, "-preset", "superfast"));
    assert(pair(directInterlaced.argv, "-tune", "zerolatency"));
    assert(contains(
        directInterlaced.argv,
        "bwdif=mode=send_frame:parity=auto:deint=interlaced,scale=720:576"));
    assert(pair(directInterlaced.argv, "-pix_fmt", "yuv420p"));
    assert(pair(directInterlaced.argv, "-c:a", "aac"));
    assert(!contains(directInterlaced.argv, "master.m3u8"));
    assert(directInterlaced.argv.back() == liveOutput);

    // The actual direct Live-TV profile preserves the source resolution and
    // conditionally deinterlaces inside the same FFmpeg consumer.
    const auto continuous = directBuilder.build(
        directContinuousProfile(), socket, liveOutput);
    assert(continuous.valid);
    assert(pair(continuous.argv, "-fflags", "+nobuffer"));
    assert(pair(continuous.argv, "-rw_timeout", "5000000"));
    assert(pair(continuous.argv, "-analyzeduration", "1000000"));
    assert(pair(continuous.argv, "-probesize", "1048576"));
    assert(pair(continuous.argv, "-c:v", "libx264"));
    assert(!pair(continuous.argv, "-c:v", "copy"));
    assert(contains(
        continuous.argv,
        "bwdif=mode=send_frame:parity=auto:deint=interlaced"));
    assert(!contains(
        continuous.argv,
        "bwdif=mode=send_frame:parity=auto:deint=interlaced,scale=720:576"));
    assert(pair(continuous.argv, "-pix_fmt", "yuv420p"));
    assert(pair(continuous.argv, "-c:a", "aac"));

    auto hardware = directContinuousProfile();
    hardware.videoEncoderBackend = MediaVideoEncoderBackend::Vaapi;
    hardware.videoHardwareDevice = "/dev/dri/renderD128";
    const auto hw = directBuilder.build(hardware, socket, liveOutput,
        FfmpegLiveStreamReadTimeoutPolicy::Bounded, true);
    assert(hw.valid);
    assert(pair(hw.argv, "-i", "pipe:0"));
    assert(pair(hw.argv, "-rw_timeout", "5000000"));
    assert(pair(hw.argv, "-hwaccel_output_format", "vaapi"));
    assert(pair(hw.argv, "-c:v", "h264_vaapi"));
    assert(pair(hw.argv, "-bf", "0"));
    assert(pair(hw.argv, "-vf",
        "deinterlace_vaapi=mode=default:rate=frame:auto=1,scale_vaapi=format=nv12"));
    assert(pair(hw.argv, "-c:a", "aac"));
    assert(!contains(hw.argv, "+nobuffer"));
    assert(!contains(hw.argv, "libx264"));
    assert(!directBuilder.build(hardware, socket, liveOutput,
        FfmpegLiveStreamReadTimeoutPolicy::AllowIdle, true).valid);
    hardware.videoHardwareDevice.clear();
    assert(!directBuilder.build(hardware, socket, liveOutput).valid);

    const auto compatibility = directBuilder.build(socket, liveOutput);
    assert(compatibility.valid);
    assert(pair(compatibility.argv, "-c:v", "libx264"));
    assert(pair(compatibility.argv, "-preset", "superfast"));
    assert(contains(
        compatibility.argv,
        "bwdif=mode=send_frame:parity=auto:deint=interlaced"));
    assert(!pair(compatibility.argv, "-c:v", "copy"));

    auto invalidCopy = directCopyProfile();
    invalidCopy.deinterlaceVideo = true;
    const auto invalidCopyPlan = directBuilder.build(
        invalidCopy, socket, liveOutput);
    assert(!invalidCopyPlan.valid);
    assert(invalidCopyPlan.reasonCode == "unsupported_live_video_transformation");

    auto invalidSize = directContinuousProfile();
    invalidSize.targetVideoWidth = 721;
    invalidSize.targetVideoHeight = 576;
    const auto invalidSizePlan = directBuilder.build(
        invalidSize, socket, liveOutput);
    assert(!invalidSizePlan.valid);
    assert(invalidSizePlan.reasonCode == "unsupported_live_video_transformation");

    const auto invalid = hlsBuilder.buildLive(hlsProfile(), "/tmp/a?listen=1");
    assert(!invalid.valid);
    assert(invalid.reasonCode == "invalid_live_source_socket");

    // Private provider addresses remain worker-only details. Public media
    // output is a fixed workspace FIFO and never exposes the VDR socket path.
    assert(continuous.argv.back().find("/run/vdr") == std::string::npos);

    return 0;
}
