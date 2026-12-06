#include "Database.h"
#include "MediaTranscodeSettingsApiRuntime.h"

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
