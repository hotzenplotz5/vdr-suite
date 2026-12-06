#pragma once

#include "MediaTranscodeBackendSettingsRepository.h"
#include "MediaTranscodePolicy.h"

#include <atomic>
#include <functional>
#include <mutex>
#include <optional>
#include <string>

struct MediaTranscodeBackendSettingsSnapshot
{
    std::string backendId;
    bool managed = false;
    std::string managedMode;
    std::string effectiveMode = "auto";
    std::string configurationSource = "default";
    MediaTranscodePolicyDiagnostics diagnostics;
    std::string calibratorStatus = "unknown";
};

struct MediaTranscodeBackendSettingsUpdate
{
    std::string backendId;
    std::string videoEncoderMode;
    bool clearManagedOverride = false;
};

struct MediaTranscodeBackendSettingsUpdateResult
{
    bool success = false;
    int statusCode = 500;
    std::string errorCode;
    std::string message;
    MediaTranscodeBackendSettingsSnapshot settings;
};

struct MediaCalibrationPreviewResult
{
    bool candidateAvailable = false;
    bool sourceChanged = false;
    std::optional<std::string> sourceSha256;
    std::string liveStatus;
    std::string reason;
    MediaTranscodePolicyDiagnostics diagnostics;
};

class MediaTranscodeBackendSettingsService
{
public:
    using VaapiHostCapabilityProbe =
        std::function<bool(const std::string& vaapiDevice)>;

    MediaTranscodeBackendSettingsService(
        Database& database,
        std::string backendId,
        VaapiHostCapabilityProbe vaapiHostCapabilityProbe = {});

    bool ensureSchema();

    MediaTranscodeBackendSettingsSnapshot get() const;

    MediaTranscodeBackendSettingsUpdateResult update(
        const MediaTranscodeBackendSettingsUpdate& request);

    bool resolvePolicy(MediaTranscodePolicy& policy) const;

    // Internal operation-worker entry point. The caller owns its private
    // candidate path, durable lifecycle and publication; no HTTP or activation.
    MediaCalibrationPreviewResult prepareCalibrationPreview(
        const std::string& candidateProfilePath,
        const std::atomic<bool>* stopRequested = nullptr,
        const std::function<void(unsigned, unsigned)>& progress = {}) const;

    const std::string& backendId() const
    {
        return backendId_;
    }

    static bool validBackendId(const std::string& backendId);
    static bool validManagedMode(const std::string& mode);

private:
    bool ensureSchemaLocked() const;
    bool readManagedModeLocked(std::string& mode) const;
    bool storeManagedModeLocked(const std::string& mode) const;
    bool clearManagedModeLocked() const;
    bool vaapiHostCapabilityLocked(const std::string& vaapiDevice) const;
    static bool defaultVaapiEncoderCapability(const std::string& vaapiDevice);
    MediaTranscodeBackendSettingsSnapshot snapshotLocked() const;
    MediaTranscodePolicy resolvePolicyLocked(
        const std::optional<MediaVideoEncoderMode>& managedMode) const;

    MediaTranscodeBackendSettingsRepository repository_;
    std::string backendId_;
    VaapiHostCapabilityProbe vaapiHostCapabilityProbe_;
    mutable std::string cachedVaapiHostCapabilityDevice_;
    mutable std::optional<bool> cachedVaapiHostCapability_;
    mutable std::mutex mutex_;
};
