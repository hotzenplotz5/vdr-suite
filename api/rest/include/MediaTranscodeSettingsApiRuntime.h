#pragma once

#include "DashboardController.h"
#include "MediaTranscodePolicy.h"

#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>

class Database;
class MediaTranscodeBackendSettingsService;
struct MediaCalibrationOperationSnapshot;

class MediaTranscodeSettingsApiRuntime
{
public:
    static MediaTranscodeSettingsApiRuntime& instance();

    bool configure(Database& database);
    bool configured() const;
    void reset();

    enum class CalibrationAction { Read, Preview, Apply };
    using CalibrationHandler = std::function<ApiResponse(const std::string&,
        const std::string&, const std::string&, const std::string&, CalibrationAction)>;
    void setCalibrationHandler(CalibrationHandler handler);
    static ApiResponse calibrationResponse(const MediaCalibrationOperationSnapshot& result);

    bool tryHandleGet(
        const std::string& requestTarget,
        ApiResponse& response, const std::string& actorRef = "") const;

    bool tryHandlePost(
        const std::string& requestTarget,
        const std::string& body,
        ApiResponse& response, const std::string& actorRef = "",
        const std::string& idempotencyKey = "") const;

    bool resolvePolicy(
        const std::string& backendId,
        MediaTranscodePolicy& policy) const;

    MediaTranscodePolicy resolvePolicy(
        const std::string& backendId) const
    {
        MediaTranscodePolicy policy;
        (void)resolvePolicy(backendId, policy);
        return policy;
    }

private:
    MediaTranscodeSettingsApiRuntime() = default;

    MediaTranscodeBackendSettingsService* findOrCreateService(
        const std::string& backendId) const;

    mutable std::mutex mutex_;
    Database* database_ = nullptr;
    CalibrationHandler calibrationHandler_;
    mutable std::map<
        std::string,
        std::unique_ptr<MediaTranscodeBackendSettingsService>> services_;
};
