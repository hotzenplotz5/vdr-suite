#pragma once

#include "DashboardController.h"

#include <functional>
#include <map>
#include <mutex>
#include <string>

class SeriesArtworkBackendSettingsService;

class SeriesArtworkSettingsApiRuntime
{
public:
    static SeriesArtworkSettingsApiRuntime& instance();

    void registerBackend(
        const std::string& backendId,
        SeriesArtworkBackendSettingsService& service);

    void reset();
    void registerCoverChangedCallback(std::function<void(const std::string&)> callback);

    bool tryHandleGet(
        const std::string& requestTarget,
        ApiResponse& response) const;

    bool tryHandlePost(
        const std::string& requestTarget,
        const std::string& body,
        ApiResponse& response) const;

private:
    SeriesArtworkSettingsApiRuntime() = default;

    SeriesArtworkBackendSettingsService* findService(
        const std::string& backendId) const;

    mutable std::mutex mutex_;
    std::map<std::string, SeriesArtworkBackendSettingsService*> services_;
    std::function<void(const std::string&)> coverChanged_;
};
