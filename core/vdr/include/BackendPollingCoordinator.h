#pragma once

#include "PollingService.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

// The Core owns request creation, completion acceptance and publication.
// Each registered backend has at most one outstanding provider observation.
class BackendPollingCoordinator
{
public:
    using GenerationStamp = std::function<std::string(const std::string&)>;
    BackendPollingCoordinator();
    ~BackendPollingCoordinator();

    void addPollingService(
        const std::string& backendId,
        PollingService& pollingService);

    // Synchronous startup/compatibility path; never used with active workers.
    void pollAll();
    void requestAll(const GenerationStamp& generation, std::function<void()> wake);
    std::vector<std::string> publishCompleted(const GenerationStamp& generation);
    void stop();

    int backendCount() const;

private:
    struct Entry;
    std::vector<std::unique_ptr<Entry>> entries_;
};
