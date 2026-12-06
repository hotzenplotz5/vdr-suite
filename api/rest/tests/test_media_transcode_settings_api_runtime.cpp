#include "Database.h"
#include "MediaTranscodeSettingsApiRuntime.h"
#include "MediaCalibrationOperationRuntime.h"
#include <chrono>
#include <filesystem>
#include <iterator>
#include <thread>
#include <sys/stat.h>

#include <cassert>
#include <cstdlib>
#include <fstream>
#include <string>
#include <unistd.h>

int main()
{
    unsetenv("VDR_SUITE_MEDIA_VIDEO_ENCODER");
    unsetenv("VDR_SUITE_MEDIA_VAAPI_DEVICE");
    char profilePath[] = "/tmp/vdr-suite-settings-profile-XXXXXX";
    const int fd = mkstemp(profilePath);
    assert(fd >= 0);
    close(fd);
    {
        std::ofstream profile(profilePath);
        profile << "version=4\nvaapi.device=/dev/dri/renderD128\n"
                << "deinterlace.vaapi=6.85\n"
                << "live-native.h264.720x576.main.30.50-1.vaapi=13.3\n";
        assert(profile.good());
    }
    setenv("VDR_SUITE_MEDIA_TRANSCODE_PROFILE", profilePath, 1);
    setenv("VDR_SUITE_MEDIA_CALIBRATOR", profilePath, 1);
    Database database;
    assert(database.open(":memory:"));

    auto& runtime = MediaTranscodeSettingsApiRuntime::instance();
    runtime.reset();
    assert(runtime.configure(database));
    assert(runtime.configured());

    ApiResponse response;
    assert(runtime.tryHandleGet(
        "/api/backends/backend-a/settings/media-transcode", response));
    assert(response.statusCode == 200);
    assert(response.body.find("\"backendId\":\"backend-a\"") != std::string::npos);
    assert(response.body.find("\"managed\":false") != std::string::npos);
    assert(response.body.find("/dev/dri/") == std::string::npos);
    assert(response.body.find("\"calibratorStatus\":\"missing\"") != std::string::npos);
    assert(response.body.find(profilePath) == std::string::npos);
    assert(response.body.find("\"liveVaapiSamples\":[") != std::string::npos);
    assert(response.body.find("\"key\":\"live-native.h264.720x576.main.30.50-1.vaapi\",\"speed\":13.3") != std::string::npos);
    assert(response.body.find("\"key\":\"deinterlace.vaapi\",\"speed\":6.85") != std::string::npos);

    assert(runtime.tryHandlePost(
        "/api/backends/backend-a/settings/media-transcode",
        "{\"backendId\":\"backend-a\",\"videoEncoderMode\":\"software\",\"operationId\":\"op-1\"}",
        response));
    assert(response.statusCode == 200);
    assert(response.body.find("\"managedMode\":\"software\"") != std::string::npos);
    MediaTranscodePolicy resolved;
    assert(runtime.resolvePolicy("backend-a", resolved));
    assert(resolved.videoEncoderMode() == MediaVideoEncoderMode::Software);

    assert(runtime.tryHandlePost(
        "/api/backends/backend-a/settings/media-transcode",
        "{\"backendId\":\"backend-b\",\"videoEncoderMode\":\"auto\"}",
        response));
    assert(response.statusCode == 400);
    assert(response.body.find("backend_id_mismatch") != std::string::npos);

    assert(runtime.tryHandlePost(
        "/api/backends/backend-a/settings/media-transcode",
        "{\"backendId\":\"backend-a\",\"videoEncoderMode\":\"qsv\"}",
        response));
    assert(response.statusCode == 400);

    assert(runtime.tryHandlePost(
        "/api/backends/backend-a/settings/media-transcode",
        "{\"backendId\":\"backend-a\",\"videoEncoderMode\":\"auto\",\"ffmpegArguments\":\"-c:v h264_nvenc\"}",
        response));
    assert(response.statusCode == 400);
    assert(response.body.find("invalid_settings_payload") != std::string::npos);

    assert(runtime.tryHandlePost(
        "/api/backends/backend-a/settings/media-transcode",
        "{\"backendId\":\"backend-a\",\"clearManagedOverride\":true}",
        response));
    assert(response.statusCode == 200);
    assert(response.body.find("\"managed\":false") != std::string::npos);

    // Real production admission + worker + durable readback through the
    // existing settings router, with a fast stand-in for the hardware tool.
    char calibrationRoot[] = "/tmp/vdr-suite-calibration-operation-XXXXXX";
    assert(mkdtemp(calibrationRoot));
    const auto root = std::filesystem::path(calibrationRoot);
    const auto active = root / "active.conf";
    const auto helper = root / "helper";
    {
        std::ofstream profile(active);
        profile << "version=4\nvaapi.device=/dev/dri/renderD128\n";
    }
    {
        std::ofstream script(helper);
        script << "#!/bin/sh\n"
               << "if [ \"$1\" = --wizard-contract ]; then "
               << "printf '%s\\n' vdr-suite-media-calibrate-wizard=2; exit 0; fi\n"
               << "printf 'version=4\\nvaapi.device=/dev/dri/renderD128\\n"
               << "live-native.h264.720x576.main.30.25-1.vaapi=8.000\\n' > \"$5\"\n"
               << "printf '%s\\n' 'LIVE_FIXTURE_RESULT=h264-sd PASS' 'LIVE_FIXTURE_RESULT=h264-hd retained'\n"
               << "digest=$(sha256sum \"$3\"); digest=${digest%% *}\n"
               << "printf 'WIZARD_PREVIEW={\"candidateWritten\": true, "
               << "\"liveStatus\": \"complete\", \"sourceChanged\": false, "
               << "\"sourceSha256\": \"%s\"}\\n' \"$digest\"\n";
    }
    assert(chmod(helper.c_str(), 0700) == 0);
    setenv("VDR_SUITE_MEDIA_TRANSCODE_PROFILE", active.c_str(), 1);
    setenv("VDR_SUITE_MEDIA_CALIBRATOR", helper.c_str(), 1);
    std::atomic<int> events{0};
    {
        MediaCalibrationOperationRuntime calibration(database,
            [](const std::string& backend) { return backend == "backend-a" ? 7 : 0; },
            [&](const std::string&) { ++events; });
        runtime.setCalibrationHandler([&](const std::string& backend, const std::string& actor,
                const std::string& key, const std::string& preview,
                MediaTranscodeSettingsApiRuntime::CalibrationAction action) {
            using Action = MediaTranscodeSettingsApiRuntime::CalibrationAction;
            return runtime.calibrationResponse(
                action == Action::Apply ? calibration.apply(backend, actor, key, preview) :
                action == Action::Preview ? calibration.start(backend, actor, key) :
                                            calibration.latest(backend, actor));
        });
        const std::string path = "/api/backends/backend-a/settings/media-transcode/calibration";
        const std::string body = "{\"backendId\":\"backend-a\"}";
        assert(runtime.tryHandlePost(path, body, response, "actor-a", "calibration-1"));
        assert(response.statusCode == 202);
        auto state = calibration.latest("backend-a", "actor-a");
        const auto id = state.operationId;
        assert(!id.empty());
        const auto duplicate = calibration.start("backend-a", "actor-a", "calibration-1");
        assert(duplicate.operationId == id);
        // Wait for test worker, not a production polling mechanism.
        for (int i = 0; i < 500 && (state.state != "succeeded" || events.load() < 5); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            state = calibration.latest("backend-a", "actor-a");
        }
        assert(state.state == "succeeded" && state.candidateAvailable);
        assert(events.load() >= 5);
        assert(runtime.tryHandleGet(path, response, "actor-a"));
        assert(response.body.find("\"candidateAvailable\":true") != std::string::npos);
        assert(response.body.find("\"speed\":8") != std::string::npos);
        assert(calibration.latest("backend-a", "actor-b").operationId.empty());
        assert(!MediaTranscodePolicy::fromEnvironment().diagnostics().vaapiCalibrated);
        // An independent edit after preview must be retained, not overwritten.
        const std::string original = "version=4\nvaapi.device=/dev/dri/renderD128\n";
        {
            std::ofstream profile(active);
            profile << original << "standard.veryfast=2.000\n";
        }
        assert(calibration.latest("backend-a", "actor-a").sourceChanged);
        const auto conflict = calibration.apply("backend-a", "actor-a", "apply-conflict", id);
        assert(conflict.statusCode == 409 && conflict.errorCode == "calibration_source_changed");
        assert(calibration.apply("backend-a", "actor-b", "apply-foreign", id).statusCode == 404);
        {
            std::ifstream profile(active);
            const std::string content((std::istreambuf_iterator<char>(profile)),
                                       std::istreambuf_iterator<char>());
            assert(content == original + "standard.veryfast=2.000\n");
        }
        // Restore the test fixture, then explicitly adopt the measured file.
        { std::ofstream profile(active); profile << original; }
        const std::string applyBody = "{\"backendId\":\"backend-a\",\"previewOperationId\":\"" + id + "\"}";
        assert(runtime.tryHandlePost(path, applyBody, response, "actor-a", "apply-1"));
        assert(response.statusCode == 200);
        assert(response.body.find("\"profileActive\":true") != std::string::npos);
        assert(calibration.apply("backend-a", "actor-a", "apply-1", id).profileActive);
        assert(MediaTranscodePolicy::fromEnvironment().diagnostics().vaapiCalibrated);
        runtime.setCalibrationHandler({});
    }
    {
        MediaCalibrationOperationRuntime reopened(database,
            [](const std::string&) { return 7; }, {});
        assert(reopened.latest("backend-a", "actor-a").candidateAvailable);
        assert(reopened.latest("backend-a", "actor-a").profileActive);
    }
    std::filesystem::remove_all(root);
    setenv("VDR_SUITE_MEDIA_TRANSCODE_PROFILE", profilePath, 1);
    setenv("VDR_SUITE_MEDIA_CALIBRATOR", profilePath, 1);

    database.close();
    assert(runtime.configured());
    assert(runtime.tryHandleGet(
        "/api/backends/backend-a/settings/media-transcode", response));
    assert(response.statusCode == 503);
    MediaTranscodePolicy unavailable;
    assert(!runtime.resolvePolicy("backend-a", unavailable));
    const MediaTranscodePolicy compatibilityFallback =
        runtime.resolvePolicy("backend-a");
    assert(compatibilityFallback.videoEncoderMode() == MediaVideoEncoderMode::Auto);
    assert(!compatibilityFallback.apply(
        [] {
            MediaPresentationProfile profile;
            profile.available = true;
            profile.videoAction = MediaTrackAction::Transcode;
            profile.targetVideoCodec = MediaCodec::H264;
            profile.targetVideoWidth = 1920;
            profile.targetVideoHeight = 1080;
            profile.videoTranscodeWorkload = MediaTranscodeWorkload::Standard;
            return profile;
        }()).available);

    runtime.reset();
    assert(!runtime.configured());
    unsetenv("VDR_SUITE_MEDIA_TRANSCODE_PROFILE");
    unsetenv("VDR_SUITE_MEDIA_CALIBRATOR");
    unlink(profilePath);
    return 0;
}
