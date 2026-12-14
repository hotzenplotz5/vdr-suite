#pragma once

#include "PollingService.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// The Core owns request creation, completion acceptance and publication.
// Each backend has one acquisition worker, one snapshot slot and one
// additional bounded readback slot; neither is a mutation dispatcher.
class BackendPollingCoordinator
{
public:
    // nullopt: unavailable; empty string: confirmed absence of Agent.
    using GenerationStamp = std::function<std::optional<std::string>(const std::string&)>;
    // Acquisition may only read the provider and construct an owned result.
    // The returned publication action is invoked exclusively by the Core.
    using ReadbackPublication = std::function<void()>;
    using ReadbackAcquisition = std::function<ReadbackPublication()>;
    enum class ReadbackLane { explicitSnapshot, mutationVerification, passiveFreshness };
    struct ReadbackCandidate {
        std::string backendId;
        ReadbackLane lane;
        std::string key;
        std::string generation;
        ReadbackAcquisition acquire;
    };
    BackendPollingCoordinator();
    ~BackendPollingCoordinator();

    void addPollingService(
        const std::string& backendId,
        PollingService& pollingService);

    // Synchronous startup/compatibility path; never used with active workers.
    void pollAll();
    void requestAll(const GenerationStamp& generation, std::function<void()> wake);
    std::vector<std::string> publishCompleted(const GenerationStamp& generation);
    bool requestReadback(const std::string& backendId, std::string generation,
        ReadbackAcquisition acquire, std::function<void()> wake);
    // Select at most one candidate per idle backend from this maintenance
    // pass; no backlog survives it. Rotate lanes and operation keys so
    // uncertain work cannot starve independent refreshes.
    void requestReadbacks(std::vector<ReadbackCandidate> candidates,
        std::function<void()> wake);
    void publishCompletedReadbacks(const GenerationStamp& generation);
    // Already admitted, read-only client request. No snapshot publication or
    // mutation; execute on the same backend acquisition worker.
    bool requestForegroundRead(const std::string& backendId,
        std::function<void()> read, std::function<void()> wake);
    void stop();

    int backendCount() const;

private:
    struct Entry;
    std::vector<std::unique_ptr<Entry>> entries_;
};
