#include "MediaTranscodePolicy.h"

#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>

namespace
{

MediaPresentationProfile transcodeProfile(
    MediaTranscodeWorkload workload,
    MediaDeliveryProtocol protocol = MediaDeliveryProtocol::Hls)
{
    MediaPresentationProfile profile;
    profile.available = true;
    profile.profileId = protocol == MediaDeliveryProtocol::Hls
        ? "hls-fmp4"
        : "progressive-fmp4";
    profile.protocol = protocol;
    profile.container = MediaContainer::Fmp4;
    profile.adaptationClass = MediaAdaptationClass::Transcode;
    profile.videoAction = MediaTrackAction::Transcode;
    profile.audioAction = MediaTrackAction::Copy;
    profile.targetVideoCodec = MediaCodec::H264;
    profile.targetVideoWidth = 1920;
    profile.targetVideoHeight = 1080;
    profile.videoTranscodeWorkload = workload;
    return profile;
}

MediaTranscodePolicyConfig calibratedConfig(
    MediaVideoEncoderMode mode = MediaVideoEncoderMode::Auto)
{
    MediaTranscodePolicyConfig config;
    config.videoEncoderMode = mode;
    config.calibrationProfilePresent = true;
    config.calibrationProfileValid = true;
    return config;
}

std::filesystem::path profilePath(const std::string& suffix)
{
    return std::filesystem::temp_directory_path() /
        ("vdr-suite-media-policy-" + std::to_string(::getpid()) + "-" + suffix);
}

void writeProfile(const std::filesystem::path& path, const std::string& content)
{
    std::ofstream output(path, std::ios::trunc);
    assert(output.is_open());
    output << content;
    output.close();
    assert(output.good());
}

void clearPolicyEnvironment()
{
    ::unsetenv("VDR_SUITE_MEDIA_VIDEO_ENCODER");
    ::unsetenv("VDR_SUITE_MEDIA_X264_PRESET");
    ::unsetenv("VDR_SUITE_MEDIA_X264_STANDARD_PRESET");
    ::unsetenv("VDR_SUITE_MEDIA_X264_DEINTERLACE_PRESET");
    ::unsetenv("VDR_SUITE_MEDIA_X264_UHD_PRESET");
    ::unsetenv("VDR_SUITE_MEDIA_VAAPI_DEVICE");
    ::unsetenv("VDR_SUITE_MEDIA_TRANSCODE_PROFILE");
}

} // namespace

int main()
{
    clearPolicyEnvironment();

    // Copy/Omit and audio-only adaptation never consult video encoder mode.
    for (MediaVideoEncoderMode mode : {
            MediaVideoEncoderMode::Auto,
            MediaVideoEncoderMode::Software,
            MediaVideoEncoderMode::Vaapi}) {
        MediaTranscodePolicyConfig config;
        config.videoEncoderMode = mode;
        MediaTranscodePolicy policy(config);

        MediaPresentationProfile copy = transcodeProfile(MediaTranscodeWorkload::Standard);
        copy.videoAction = MediaTrackAction::Copy;
        copy.audioAction = MediaTrackAction::Transcode;
        copy.targetAudioCodec = MediaCodec::Aac;
        const auto copyResolved = policy.apply(copy);
        assert(copyResolved.available);
        assert(copyResolved.videoAction == MediaTrackAction::Copy);
        assert(copyResolved.videoEncoderBackend == copy.videoEncoderBackend);

        MediaPresentationProfile omit = copy;
        omit.videoAction = MediaTrackAction::Omit;
        const auto omitResolved = policy.apply(omit);
        assert(omitResolved.available);
        assert(omitResolved.videoAction == MediaTrackAction::Omit);
    }

    // Auto prefers eligible, measured VAAPI.
    {
        MediaTranscodePolicyConfig config = calibratedConfig();
        config.vaapiAvailable = true;
        MediaTranscodePerformanceSamples software;
        software[MediaTranscodeWorkload::UhdSource][MediaSoftwareEncoderPreset::Superfast] = 1.60;
        MediaHardwareTranscodePerformanceSamples hardware;
        hardware[MediaTranscodeWorkload::UhdSource][MediaVideoEncoderBackend::Vaapi] = 3.825;
        MediaTranscodePolicy policy(config, software, hardware);
        const auto resolved = policy.apply(transcodeProfile(MediaTranscodeWorkload::UhdSource));
        assert(resolved.available);
        assert(resolved.videoEncoderBackend == MediaVideoEncoderBackend::Vaapi);
    }

    // Auto rejects VAAPI for an unsupported transform and falls back to measured x264.
    {
        MediaTranscodePolicyConfig config = calibratedConfig();
        config.vaapiAvailable = true;
        MediaTranscodePerformanceSamples software;
        software[MediaTranscodeWorkload::Deinterlace][MediaSoftwareEncoderPreset::Superfast] = 1.54;
        MediaHardwareTranscodePerformanceSamples hardware;
        hardware[MediaTranscodeWorkload::Deinterlace][MediaVideoEncoderBackend::Vaapi] = 3.20;
        MediaTranscodePolicy policy(config, software, hardware);
        MediaPresentationProfile profile = transcodeProfile(MediaTranscodeWorkload::Deinterlace);
        profile.deinterlaceVideo = true;
        const auto resolved = policy.apply(profile);
        assert(resolved.available);
        assert(resolved.videoEncoderBackend == MediaVideoEncoderBackend::SoftwareX264);
        assert(resolved.videoEncoderPreset == MediaSoftwareEncoderPreset::Superfast);
    }

    // A measured deinterlace VAAPI sample is only eligible for bounded
    // native-size Live H.264 with positive source evidence.
    {
        auto config = calibratedConfig();
        config.vaapiAvailable = true;
        MediaTranscodePerformanceSamples software;
        software[MediaTranscodeWorkload::Deinterlace][MediaSoftwareEncoderPreset::Superfast] = 1.54;
        MediaHardwareTranscodePerformanceSamples hardware;
        hardware[MediaTranscodeWorkload::Deinterlace][MediaVideoEncoderBackend::Vaapi] = 5.91;
        auto profile = transcodeProfile(MediaTranscodeWorkload::Deinterlace);
        profile.profileId = "live-progressive-fmp4";
        profile.protocol = MediaDeliveryProtocol::Progressive;
        profile.targetVideoWidth = 0;
        profile.targetVideoHeight = 0;
        profile.deinterlaceVideo = true;
        MediaLiveVideoFormat hd;
        hd.codec = MediaCodec::H264;
        hd.width = 1920; hd.height = 1080; hd.level = 40;
        hd.profile = "High"; hd.fieldOrder = "tt"; hd.pixelFormat = "yuv420p";
        hd.frameRate = "25/1";
        auto mpeg2 = hd;
        mpeg2.codec = MediaCodec::Mpeg2Video; mpeg2.width = 720; mpeg2.height = 576;
        mpeg2.profile = "Main"; mpeg2.level = 8;
        auto h264sd = mpeg2;
        h264sd.codec = MediaCodec::H264; h264sd.level = 30;
        // An existing 4:2:0 VAAPI calibration is not a measurement of
        // MPEG-2 4:2:2, H.264 High 4:2:2 or 10-bit decode. Auto retains
        // the existing calibrated software path for these sources.
        auto formats422 = config;
        formats422.liveMpeg2SdVaapiSpeed = 13.2;
        auto mpeg422 = mpeg2;
        mpeg422.profile = "4:2:2";
        mpeg422.pixelFormat = "yuv422p";
        auto avc422 = hd;
        avc422.profile = "High 4:2:2";
        avc422.pixelFormat = "yuv422p";
        auto avc10 = hd;
        avc10.profile = "High 10";
        avc10.pixelFormat = "yuv420p10le";
        const MediaTranscodePolicy fallbackPolicy(formats422, software, hardware);
        for (const auto& source : {mpeg422, avc422, avc10}) {
            assert(!source.nativeDeinterlaceSupported());
            const auto fallback = fallbackPolicy.applyLive(profile, source);
            assert(fallback.available);
            assert(fallback.videoEncoderBackend == MediaVideoEncoderBackend::SoftwareX264);
        }
        const auto key = h264sd.nativeCalibrationKey();
        assert(key == "live-native.h264.720x576.main.30.25-1.vaapi");
        MediaTranscodePolicy policy(config, software, hardware);
        assert(policy.applyLive(profile, hd).videoEncoderBackend == MediaVideoEncoderBackend::Vaapi);
        assert(policy.applyLive(profile, {}).videoEncoderBackend == MediaVideoEncoderBackend::SoftwareX264);
        // H.264 calibration cannot authorize MPEG-2 or vice versa.
        assert(policy.applyLive(profile, mpeg2).videoEncoderBackend == MediaVideoEncoderBackend::SoftwareX264);
        auto sdConfig = config;
        sdConfig.liveMpeg2SdVaapiSpeed = 13.2;
        assert(MediaTranscodePolicy(sdConfig, software, hardware).applyLive(profile, mpeg2).videoEncoderBackend ==
            MediaVideoEncoderBackend::Vaapi);
        assert(MediaTranscodePolicy(sdConfig, software).applyLive(profile, hd).videoEncoderBackend ==
            MediaVideoEncoderBackend::SoftwareX264);
        assert(MediaTranscodePolicy(sdConfig, software).apply(profile).videoEncoderBackend ==
            MediaVideoEncoderBackend::SoftwareX264);
        assert(MediaTranscodePolicy(sdConfig, software, hardware).applyLive(profile, h264sd).videoEncoderBackend ==
            MediaVideoEncoderBackend::SoftwareX264);
        sdConfig.liveNativeVaapiSpeeds[key] = 8.0;
        assert(MediaTranscodePolicy(sdConfig, software, hardware).applyLive(profile, h264sd).videoEncoderBackend ==
            MediaVideoEncoderBackend::Vaapi);
        auto differentRate = h264sd;
        differentRate.frameRate = "50/1";
        assert(MediaTranscodePolicy(sdConfig, software, hardware).applyLive(profile, differentRate).videoEncoderBackend ==
            MediaVideoEncoderBackend::SoftwareX264);
        auto anamorphicHd = hd;
        anamorphicHd.width = 1440;
        assert(MediaTranscodePolicy(sdConfig, software, hardware).applyLive(profile, anamorphicHd).videoEncoderBackend ==
            MediaVideoEncoderBackend::SoftwareX264);
        ClientMediaCapabilities limited;
        limited.maxVideoWidth = 640;
        assert(MediaTranscodePolicy(sdConfig, software, hardware).applyLive(profile, h264sd, limited).videoEncoderBackend ==
            MediaVideoEncoderBackend::SoftwareX264);
        sdConfig.liveNativeVaapiSpeeds[key] = 1.10;
        assert(MediaTranscodePolicy(sdConfig, software, hardware).applyLive(profile, h264sd).videoEncoderBackend ==
            MediaVideoEncoderBackend::SoftwareX264);
        sdConfig.liveMpeg2SdVaapiSpeed = 1.10;
        assert(MediaTranscodePolicy(sdConfig, software, hardware).applyLive(profile, mpeg2).videoEncoderBackend ==
            MediaVideoEncoderBackend::SoftwareX264);
        assert(policy.apply(profile).videoEncoderBackend == MediaVideoEncoderBackend::SoftwareX264);
        assert(MediaTranscodePolicy(config, software).applyLive(profile, hd).videoEncoderBackend ==
            MediaVideoEncoderBackend::SoftwareX264);
        hardware[MediaTranscodeWorkload::Deinterlace][MediaVideoEncoderBackend::Vaapi] = 1.10;
        assert(MediaTranscodePolicy(config, software, hardware).applyLive(profile, hd).videoEncoderBackend ==
            MediaVideoEncoderBackend::SoftwareX264);
        config.videoEncoderMode = MediaVideoEncoderMode::Software;
        assert(MediaTranscodePolicy(config, software, hardware).applyLive(profile, hd).videoEncoderBackend ==
            MediaVideoEncoderBackend::SoftwareX264);
        config.videoEncoderMode = MediaVideoEncoderMode::Vaapi;
        assert(MediaTranscodePolicy(config).applyLive(profile, hd).available);
        assert(!MediaTranscodePolicy(config).applyLive(profile, {}).available);
    }

    // Persisted v4 native samples belong to the calibrated render node.
    {
        const auto path = profilePath("native-live.conf");
        writeProfile(path,
            "version=4\n"
            "deinterlace.superfast=1.540\n"
            "vaapi.device=/dev/dri/renderD129\n"
            "live-native.h264.720x576.main.30.25-1.vaapi=8.000\n");
        ::setenv("VDR_SUITE_MEDIA_TRANSCODE_PROFILE", path.c_str(), 1);
        auto profile = transcodeProfile(MediaTranscodeWorkload::Deinterlace);
        profile.profileId = "live-progressive-fmp4";
        profile.protocol = MediaDeliveryProtocol::Progressive;
        profile.targetVideoWidth = 0;
        profile.targetVideoHeight = 0;
        profile.deinterlaceVideo = true;
        MediaLiveVideoFormat sd;
        sd.codec = MediaCodec::H264;
        sd.width = 720; sd.height = 576; sd.level = 30;
        sd.profile = "Main"; sd.fieldOrder = "tt"; sd.pixelFormat = "yuv420p";
        sd.frameRate = "25/1";
        auto policy = MediaTranscodePolicy::fromEnvironment(MediaVideoEncoderMode::Auto, true);
        assert(policy.diagnostics().vaapiCalibrated);
        assert(policy.diagnostics().vaapiSuitable);
        assert(policy.diagnostics().liveVaapiSamples.at(sd.nativeCalibrationKey()) == 8.0);
        assert(policy.applyLive(profile, sd).videoEncoderBackend == MediaVideoEncoderBackend::Vaapi);
        ::setenv("VDR_SUITE_MEDIA_VAAPI_DEVICE", "/dev/dri/renderD128", 1);
        policy = MediaTranscodePolicy::fromEnvironment(MediaVideoEncoderMode::Auto, true);
        assert(!policy.diagnostics().vaapiCalibrated);
        assert(policy.diagnostics().liveVaapiSamples.empty());
        assert(policy.applyLive(profile, sd).videoEncoderBackend == MediaVideoEncoderBackend::SoftwareX264);
        std::filesystem::remove(path);
        clearPolicyEnvironment();
    }

    // Auto deterministically falls back to suitable measured software.
    {
        MediaTranscodePolicyConfig config = calibratedConfig();
        config.vaapiAvailable = true;
        MediaTranscodePerformanceSamples software;
        software[MediaTranscodeWorkload::Standard][MediaSoftwareEncoderPreset::Faster] = 1.55;
        MediaHardwareTranscodePerformanceSamples hardware;
        hardware[MediaTranscodeWorkload::Standard][MediaVideoEncoderBackend::Vaapi] = 1.10;
        MediaTranscodePolicy policy(config, software, hardware);
        const auto resolved = policy.apply(transcodeProfile(MediaTranscodeWorkload::Standard));
        assert(resolved.available);
        assert(resolved.videoEncoderBackend == MediaVideoEncoderBackend::SoftwareX264);
        assert(resolved.videoEncoderPreset == MediaSoftwareEncoderPreset::Faster);
    }

    // Auto fails closed when no calibrated backend meets the real-time contract.
    {
        MediaTranscodePolicyConfig config = calibratedConfig();
        config.vaapiAvailable = true;
        MediaTranscodePerformanceSamples software;
        software[MediaTranscodeWorkload::Standard][MediaSoftwareEncoderPreset::Superfast] = 1.20;
        MediaHardwareTranscodePerformanceSamples hardware;
        hardware[MediaTranscodeWorkload::Standard][MediaVideoEncoderBackend::Vaapi] = 1.10;
        MediaTranscodePolicy policy(config, software, hardware);
        const auto resolved = policy.apply(transcodeProfile(MediaTranscodeWorkload::Standard));
        assert(!resolved.available);
        assert(resolved.reason ==
            "no calibrated video encoder backend reaches minimum real-time speed");
    }

    // Missing/invalid calibration also fails auto closed.
    {
        MediaTranscodePolicy policy;
        const auto resolved = policy.apply(transcodeProfile(MediaTranscodeWorkload::Standard));
        assert(!resolved.available);
    }

    // Forced software always selects x264 and never VAAPI.
    {
        MediaTranscodePolicyConfig config;
        config.videoEncoderMode = MediaVideoEncoderMode::Software;
        config.vaapiAvailable = true;
        config.globalPresetMode = MediaTranscodePresetMode::Fast;
        MediaHardwareTranscodePerformanceSamples hardware;
        hardware[MediaTranscodeWorkload::Standard][MediaVideoEncoderBackend::Vaapi] = 5.0;
        MediaTranscodePolicy policy(config, {}, hardware);
        const auto resolved = policy.apply(transcodeProfile(MediaTranscodeWorkload::Standard));
        assert(resolved.available);
        assert(resolved.videoEncoderBackend == MediaVideoEncoderBackend::SoftwareX264);
        assert(resolved.videoEncoderPreset == MediaSoftwareEncoderPreset::Fast);
        assert(resolved.videoHardwareDevice.empty());
    }

    // Forced VAAPI never silently falls back to x264 and may override only the threshold.
    {
        MediaTranscodePolicyConfig config = calibratedConfig(MediaVideoEncoderMode::Vaapi);
        config.vaapiAvailable = true;
        MediaHardwareTranscodePerformanceSamples hardware;
        hardware[MediaTranscodeWorkload::Standard][MediaVideoEncoderBackend::Vaapi] = 0.90;
        MediaTranscodePolicy policy(config, {}, hardware);
        const auto resolved = policy.apply(transcodeProfile(MediaTranscodeWorkload::Standard));
        assert(resolved.available);
        assert(resolved.videoEncoderBackend == MediaVideoEncoderBackend::Vaapi);
        const auto diagnostics = policy.diagnostics();
        assert(diagnostics.forcedVaapiBelowThreshold);
        assert(!diagnostics.vaapiSuitable);
    }

    // Forced VAAPI respects hard transform capability and fails closed.
    {
        MediaTranscodePolicyConfig config;
        config.videoEncoderMode = MediaVideoEncoderMode::Vaapi;
        config.vaapiAvailable = true;
        MediaTranscodePolicy policy(config);
        MediaPresentationProfile profile = transcodeProfile(MediaTranscodeWorkload::Deinterlace);
        profile.deinterlaceVideo = true;
        const auto resolved = policy.apply(profile);
        assert(!resolved.available);
        assert(resolved.reason.find("forced VAAPI") != std::string::npos);
    }

    // HLS/progressive-fMP4 resolve the same encoder backend for equivalent work.
    {
        MediaTranscodePolicyConfig config = calibratedConfig();
        config.vaapiAvailable = true;
        MediaHardwareTranscodePerformanceSamples hardware;
        hardware[MediaTranscodeWorkload::UhdSource][MediaVideoEncoderBackend::Vaapi] = 2.0;
        MediaTranscodePolicy policy(config, {}, hardware);
        const auto hls = policy.apply(transcodeProfile(
            MediaTranscodeWorkload::UhdSource, MediaDeliveryProtocol::Hls));
        const auto progressive = policy.apply(transcodeProfile(
            MediaTranscodeWorkload::UhdSource, MediaDeliveryProtocol::Progressive));
        assert(hls.available && progressive.available);
        assert(hls.videoEncoderBackend == MediaVideoEncoderBackend::Vaapi);
        assert(progressive.videoEncoderBackend == hls.videoEncoderBackend);
    }

    // QSV/NVENC calibration entries remain modeled but cannot be selected.
    {
        MediaTranscodePolicyConfig config = calibratedConfig();
        MediaHardwareTranscodePerformanceSamples hardware;
        hardware[MediaTranscodeWorkload::Standard][MediaVideoEncoderBackend::Qsv] = 9.0;
        hardware[MediaTranscodeWorkload::Standard][MediaVideoEncoderBackend::Nvenc] = 9.0;
        MediaTranscodePerformanceSamples software;
        software[MediaTranscodeWorkload::Standard][MediaSoftwareEncoderPreset::Veryfast] = 1.50;
        MediaTranscodePolicy policy(config, software, hardware);
        const auto resolved = policy.apply(transcodeProfile(MediaTranscodeWorkload::Standard));
        assert(resolved.available);
        assert(resolved.videoEncoderBackend == MediaVideoEncoderBackend::SoftwareX264);
    }

    // Preset policy remains orthogonal to backend mode.
    {
        MediaTranscodePerformanceSamples samples;
        samples[MediaTranscodeWorkload::Deinterlace][MediaSoftwareEncoderPreset::Veryfast] = 0.992;
        samples[MediaTranscodeWorkload::Deinterlace][MediaSoftwareEncoderPreset::Superfast] = 1.54;
        MediaTranscodePolicyConfig config = calibratedConfig(MediaVideoEncoderMode::Software);
        MediaTranscodePolicy policy(config, samples);
        assert(policy.selectPreset(MediaTranscodeWorkload::Deinterlace) ==
            MediaSoftwareEncoderPreset::Superfast);
    }

    {
        bool valid = false;
        assert(MediaTranscodePolicy::presetModeFromString("auto", valid) ==
            MediaTranscodePresetMode::Auto && valid);
        assert(MediaTranscodePolicy::videoEncoderModeFromString("software", valid) ==
            MediaVideoEncoderMode::Software && valid);
        assert(MediaTranscodePolicy::videoEncoderModeFromString("vaapi", valid) ==
            MediaVideoEncoderMode::Vaapi && valid);
        (void)MediaTranscodePolicy::videoEncoderModeFromString("qsv", valid);
        assert(!valid);
        (void)MediaTranscodePolicy::videoEncoderModeFromString("nvenc", valid);
        assert(!valid);
    }

    // Managed mode overrides environment; environment overrides built-in auto.
    {
        ::setenv("VDR_SUITE_MEDIA_VIDEO_ENCODER", "software", 1);
        MediaTranscodePolicy environment = MediaTranscodePolicy::fromEnvironment(
            std::nullopt, false);
        assert(environment.videoEncoderMode() == MediaVideoEncoderMode::Software);
        MediaTranscodePolicy managed = MediaTranscodePolicy::fromEnvironment(
            MediaVideoEncoderMode::Vaapi, true);
        assert(managed.videoEncoderMode() == MediaVideoEncoderMode::Vaapi);
        clearPolicyEnvironment();
    }

    for (const std::string version : {"1", "2"}) {
        const auto path = profilePath("v" + version + ".conf");
        writeProfile(path,
            "version=" + version + "\n"
            "deinterlace.superfast=1.950\n"
            "deinterlace.veryfast=1.540\n");
        ::setenv("VDR_SUITE_MEDIA_TRANSCODE_PROFILE", path.c_str(), 1);
        const MediaTranscodePolicy policy = MediaTranscodePolicy::fromEnvironment(
            MediaVideoEncoderMode::Auto, false);
        const auto diagnostics = policy.diagnostics();
        assert(diagnostics.calibrationProfilePresent);
        assert(!diagnostics.calibrationProfileValid);
        const auto resolved = policy.apply(transcodeProfile(MediaTranscodeWorkload::Deinterlace));
        assert(!resolved.available);
        std::filesystem::remove(path);
        clearPolicyEnvironment();
    }

    {
        const auto path = profilePath("v4.conf");
        writeProfile(path,
            "version=4\n"
            "standard.faster=1.450\n"
            "uhd-source.superfast=0.468\n"
            "uhd-source.vaapi=3.825\n"
            "vaapi.device=/dev/dri/renderD129\n");
        ::setenv("VDR_SUITE_MEDIA_TRANSCODE_PROFILE", path.c_str(), 1);
        const MediaTranscodePolicy policy = MediaTranscodePolicy::fromEnvironment(
            MediaVideoEncoderMode::Auto, true);
        const auto diagnostics = policy.diagnostics();
        assert(diagnostics.calibrationProfilePresent);
        assert(diagnostics.calibrationProfileValid);
        assert(diagnostics.softwareCalibrated);
        assert(diagnostics.softwareSuitable);
        assert(diagnostics.vaapiCalibrated);
        assert(diagnostics.vaapiSuitable);
        const auto resolved = policy.apply(transcodeProfile(MediaTranscodeWorkload::UhdSource));
        assert(resolved.available);
        assert(resolved.videoEncoderBackend == MediaVideoEncoderBackend::Vaapi);
        assert(resolved.videoHardwareDevice == "/dev/dri/renderD129");
        std::filesystem::remove(path);
        clearPolicyEnvironment();
    }

    return 0;
}
