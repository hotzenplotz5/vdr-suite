#include "MediaTranscodeBackendSettingsService.h"

#include "MediaProcessRunner.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <regex>
#include <set>
#include <unistd.h>
#include <utility>

namespace
{
constexpr const char* FfmpegExecutable = "/usr/bin/ffmpeg";
constexpr const char* DefaultCalibratorExecutable = "/usr/bin/vdr-suite-media-calibrate";

std::string calibratorExecutable()
{
    // Same native helper for discovery and preview; no PATH lookup.
    const char* configured = std::getenv("VDR_SUITE_MEDIA_CALIBRATOR");
    return configured && *configured ? configured : DefaultCalibratorExecutable;
}

std::string probeCalibrator()
{
    const std::string executable = calibratorExecutable();
    if (executable.front() != '/') return "incompatible";
    if (::access(executable.c_str(), R_OK | X_OK) != 0) return "missing";
    const auto probe = MediaProcessRunner().runAndCapture(
        {executable, "--wizard-contract"}, "/", std::chrono::seconds(3), 1024U);
    return probe.success && probe.output == "vdr-suite-media-calibrate-wizard=2\n"
        ? "ready" : "incompatible";
}
constexpr auto VaapiCapabilityProbeTimeout = std::chrono::seconds(3);
constexpr std::size_t MaximumVaapiCapabilityProbeOutputBytes = 64U * 1024U;

std::optional<MediaVideoEncoderMode> parsedMode(const std::string& value)
{
    bool valid = false;
    const MediaVideoEncoderMode mode =
        MediaTranscodePolicy::videoEncoderModeFromString(value, valid);
    return valid ? std::optional<MediaVideoEncoderMode>(mode) : std::nullopt;
}
}

MediaTranscodeBackendSettingsService::MediaTranscodeBackendSettingsService(
    Database& database,
    std::string backendId,
    VaapiHostCapabilityProbe vaapiHostCapabilityProbe)
    : repository_(database),
      backendId_(std::move(backendId)),
      vaapiHostCapabilityProbe_(std::move(vaapiHostCapabilityProbe))
{
}

bool MediaTranscodeBackendSettingsService::validBackendId(
    const std::string& backendId)
{
    return !backendId.empty() && backendId.size() <= 128U &&
        std::all_of(
            backendId.begin(),
            backendId.end(),
            [](unsigned char character)
            {
                return (character >= 'a' && character <= 'z') ||
                    (character >= 'A' && character <= 'Z') ||
                    (character >= '0' && character <= '9') ||
                    character == '-' || character == '_' || character == '.';
            });
}

bool MediaTranscodeBackendSettingsService::validManagedMode(
    const std::string& mode)
{
    return mode == "auto" || mode == "software" || mode == "vaapi";
}

bool MediaTranscodeBackendSettingsService::ensureSchema()
{
    std::lock_guard<std::mutex> lock(mutex_);
    return validBackendId(backendId_) && ensureSchemaLocked();
}

bool MediaTranscodeBackendSettingsService::ensureSchemaLocked() const
{
    return repository_.ensureSchema();
}

bool MediaTranscodeBackendSettingsService::readManagedModeLocked(
    std::string& mode) const
{
    return repository_.readManagedMode(backendId_, mode);
}

bool MediaTranscodeBackendSettingsService::storeManagedModeLocked(
    const std::string& mode) const
{
    return validManagedMode(mode) &&
        repository_.storeManagedMode(backendId_, mode);
}

bool MediaTranscodeBackendSettingsService::clearManagedModeLocked() const
{
    return repository_.clearManagedMode(backendId_);
}

bool MediaTranscodeBackendSettingsService::defaultVaapiEncoderCapability(
    const std::string& vaapiDevice)
{
    if (vaapiDevice.empty() ||
        vaapiDevice.size() > 512U ||
        vaapiDevice.rfind("/dev/dri/", 0) != 0 ||
        ::access(vaapiDevice.c_str(), R_OK | W_OK) != 0)
    {
        return false;
    }

    const MediaProcessCaptureResult result = MediaProcessRunner().runAndCapture(
        {
            FfmpegExecutable,
            "-hide_banner",
            "-loglevel", "error",
            "-init_hw_device", "vaapi=va:" + vaapiDevice,
            "-h", "encoder=h264_vaapi"
        },
        "/",
        VaapiCapabilityProbeTimeout,
        MaximumVaapiCapabilityProbeOutputBytes);
    return result.success;
}

bool MediaTranscodeBackendSettingsService::vaapiHostCapabilityLocked(
    const std::string& vaapiDevice) const
{
    if (cachedVaapiHostCapability_.has_value() &&
        cachedVaapiHostCapabilityDevice_ == vaapiDevice)
    {
        return cachedVaapiHostCapability_.value();
    }

    const bool available = vaapiHostCapabilityProbe_
        ? vaapiHostCapabilityProbe_(vaapiDevice)
        : defaultVaapiEncoderCapability(vaapiDevice);
    cachedVaapiHostCapabilityDevice_ = vaapiDevice;
    cachedVaapiHostCapability_ = available;
    return available;
}

MediaTranscodePolicy MediaTranscodeBackendSettingsService::resolvePolicyLocked(
    const std::optional<MediaVideoEncoderMode>& managedMode) const
{
    if (vaapiHostCapabilityProbe_) {
        MediaTranscodePolicy injected = MediaTranscodePolicy::fromEnvironment(
            managedMode,
            true);
        return MediaTranscodePolicy::fromEnvironment(
            managedMode,
            vaapiHostCapabilityLocked(injected.vaapiDevice()));
    }

    MediaTranscodePolicy policy = MediaTranscodePolicy::fromEnvironment(managedMode);
    if (!policy.diagnostics().vaapiAvailable) return policy;
    if (vaapiHostCapabilityLocked(policy.vaapiDevice())) return policy;
    return MediaTranscodePolicy::fromEnvironment(managedMode, false);
}

MediaTranscodeBackendSettingsSnapshot
MediaTranscodeBackendSettingsService::snapshotLocked() const
{
    MediaTranscodeBackendSettingsSnapshot snapshot;
    if (!validBackendId(backendId_)) return snapshot;

    std::string managedMode;
    if (!readManagedModeLocked(managedMode)) return snapshot;

    std::optional<MediaVideoEncoderMode> managed;
    if (!managedMode.empty()) {
        if (!validManagedMode(managedMode)) return snapshot;
        managed = parsedMode(managedMode);
        if (!managed.has_value()) return snapshot;
    }

    snapshot.backendId = backendId_;
    snapshot.managed = managed.has_value();
    snapshot.managedMode = snapshot.managed ? managedMode : std::string();

    if (snapshot.managed) {
        snapshot.configurationSource = "managed";
    }
    else {
        const char* raw = std::getenv("VDR_SUITE_MEDIA_VIDEO_ENCODER");
        const std::optional<MediaVideoEncoderMode> environment =
            raw == nullptr ? std::nullopt : parsedMode(raw);
        snapshot.configurationSource = environment.has_value()
            ? "environment"
            : "default";
    }

    const MediaTranscodePolicy policy = resolvePolicyLocked(managed);
    snapshot.effectiveMode =
        MediaTranscodePolicy::videoEncoderModeName(policy.videoEncoderMode());
    snapshot.diagnostics = policy.diagnostics();
    snapshot.calibratorStatus = probeCalibrator();
    return snapshot;
}

MediaTranscodeBackendSettingsSnapshot
MediaTranscodeBackendSettingsService::get() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!validBackendId(backendId_)) return {};
    return snapshotLocked();
}

MediaTranscodeBackendSettingsUpdateResult
MediaTranscodeBackendSettingsService::update(
    const MediaTranscodeBackendSettingsUpdate& request)
{
    MediaTranscodeBackendSettingsUpdateResult result;
    if (request.backendId != backendId_ || !validBackendId(request.backendId)) {
        result.statusCode = 400;
        result.errorCode = "backend_id_mismatch";
        result.message = "The backend ID in the route and payload must match";
        return result;
    }

    if (request.clearManagedOverride) {
        if (!request.videoEncoderMode.empty()) {
            result.statusCode = 400;
            result.errorCode = "conflicting_encoder_setting";
            result.message = "Deployment default cannot be combined with a managed encoder mode";
            return result;
        }
    }
    else if (!validManagedMode(request.videoEncoderMode)) {
        result.statusCode = 400;
        result.errorCode = "invalid_video_encoder_mode";
        result.message = "The video encoder mode must be auto, software, or vaapi";
        return result;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    const bool stored = request.clearManagedOverride
        ? clearManagedModeLocked()
        : storeManagedModeLocked(request.videoEncoderMode);
    if (!stored) {
        result.statusCode = 503;
        result.errorCode = "media_transcode_settings_persistence_failed";
        result.message = "Media transcode settings could not be persisted";
        return result;
    }

    result.settings = snapshotLocked();
    if (result.settings.backendId.empty()) {
        result.statusCode = 503;
        result.errorCode = "media_transcode_settings_readback_failed";
        result.message = "Media transcode settings could not be read back after persistence";
        return result;
    }

    result.success = true;
    result.statusCode = 200;
    return result;
}

bool MediaTranscodeBackendSettingsService::resolvePolicy(
    MediaTranscodePolicy& policy) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!validBackendId(backendId_)) return false;

    std::string managedMode;
    if (!readManagedModeLocked(managedMode)) return false;

    std::optional<MediaVideoEncoderMode> managed;
    if (!managedMode.empty()) {
        if (!validManagedMode(managedMode)) return false;
        managed = parsedMode(managedMode);
        if (!managed.has_value()) return false;
    }

    policy = resolvePolicyLocked(managed);
    return true;
}


MediaCalibrationPreviewResult
MediaTranscodeBackendSettingsService::prepareCalibrationPreview(
    const std::string& candidateProfilePath,
    const std::atomic<bool>* stopRequested,
    const std::function<void(unsigned, unsigned)>& progress) const
{
    MediaCalibrationPreviewResult result;
    MediaTranscodePolicy current;
    // Resolve the playback execution host, releasing the settings mutex
    // before starting the potentially long hardware workload.
    if (!resolvePolicy(current)) {
        result.reason = "settings_unavailable";
        return result;
    }
    const std::string executable = calibratorExecutable();
    if (probeCalibrator() != "ready") {
        result.reason = "calibrator_unavailable";
        return result;
    }
    std::error_code error;
    const auto source = std::filesystem::absolute(
        MediaTranscodePolicy::performanceProfilePath(), error);
    if (error || candidateProfilePath.empty()) {
        result.reason = "profile_path_unavailable";
        return result;
    }
    const auto candidate = std::filesystem::absolute(candidateProfilePath, error);
    if (error) {
        result.reason = "profile_path_unavailable";
        return result;
    }
    // Fixed server-owned arguments. Progress is based on actual completed
    // fixture records, not elapsed time or predicted throughput.
    std::string pending;
    std::set<std::string> completed;
    const auto observe = [&](const std::string& chunk) {
        if (!progress) return;
        pending += chunk;
        std::size_t end;
        static const std::set<std::string> catalog{
            "h264-sd", "h264-hd", "mpeg2-sd", "h264-sd-704", "h264-sd-544", "h264-hd-1440"};
        constexpr const char* prefix = "LIVE_FIXTURE_RESULT=";
        while ((end = pending.find('\n')) != std::string::npos) {
            const std::string line = pending.substr(0, end);
            pending.erase(0, end + 1);
            if (line.rfind(prefix, 0) != 0) continue;
            const auto space = line.find(' ');
            if (space == std::string::npos) continue;
            const auto name = line.substr(std::string(prefix).size(),
                space - std::string(prefix).size());
            const auto outcome = line.substr(space + 1);
            if (catalog.count(name) &&
                (outcome == "PASS" || outcome == "slow" || outcome == "retained" || outcome == "FAILED") &&
                completed.insert(name).second)
                progress(static_cast<unsigned>(completed.size()),
                         static_cast<unsigned>(catalog.size()));
        }
    };
    // The enclosing timeout accommodates the existing helper timeouts.
    const auto process = MediaProcessRunner().runAndCapture(
        {executable, "--wizard-preview", "--profile-source", source.string(),
         "--output", candidate.string(), "--vaapi-device", current.vaapiDevice(),
         "--real-seconds", "15"},
        "/", std::chrono::hours(3), 64U * 1024U, {}, stopRequested, observe);
    if (!process.completed || process.timedOut || process.outputLimitExceeded ||
        process.reasonCode == "process_cancelled" ||
        (process.exitCode != 0 && process.exitCode != 3)) {
        result.reason = "calibration_preview_execution_failed";
        return result;
    }
    constexpr const char* prefix = "WIZARD_PREVIEW=";
    const auto start = process.output.rfind(prefix);
    if (start == std::string::npos ||
        (start != 0 && process.output[start - 1] != '\n')) {
        result.reason = "calibration_preview_report_missing";
        return result;
    }
    const auto report = process.output.substr(start);
    static const std::regex reportPattern(
        R"rx(WIZARD_PREVIEW=\{"candidateWritten": true, "liveStatus": "(complete|partial|skipped|unavailable)", "sourceChanged": (true|false), "sourceSha256": (null|"[0-9a-f]{64}")\}\n)rx");
    std::smatch match;
    if (!std::regex_match(report, match, reportPattern) ||
        (process.exitCode == 3) != (match[1].str() == "partial")) {
        result.reason = "calibration_preview_report_invalid";
        return result;
    }
    result.liveStatus = match[1].str();
    result.sourceChanged = match[2].str() == "true";
    const std::string fingerprint = match[3].str();
    if (fingerprint != "null")
        result.sourceSha256 = fingerprint.substr(1, fingerprint.size() - 2);

    // Reuse the production profile reader; never change global environment
    // variables or activate the staged file.
    result.diagnostics = MediaTranscodePolicy::fromEnvironment(
        current.videoEncoderMode(), current.diagnostics().vaapiAvailable,
        candidate.string()).diagnostics();
    result.candidateAvailable = result.diagnostics.calibrationProfilePresent &&
        result.diagnostics.calibrationProfileValid;
    result.reason = result.candidateAvailable ? "preview_ready" : "candidate_profile_invalid";
    return result;
}
