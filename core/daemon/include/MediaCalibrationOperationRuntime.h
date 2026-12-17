#pragma once

#include "MediaTranscodeBackendSettingsService.h"
#include "MutationOperationRepository.h"

#include <atomic>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

class Database;

struct MediaCalibrationOperationSnapshot
{
    int statusCode = 200;
    std::string errorCode;
    std::string operationId;
    std::string state;
    std::string liveStatus;
    bool sourceChanged = false;
    bool candidateAvailable = false;
    bool profileActive = false;
    unsigned completedFixtures = 0;
    unsigned totalFixtures = 0;
    MediaTranscodePolicyDiagnostics diagnostics;
};

// One execution-host worker, using the existing durable operation journal.
// Backend identity is admission/correlation context, not a second GPU profile.
// Only a private candidate is written; never the active performance profile.
class MediaCalibrationOperationRuntime
{
public:
    using Generation = std::function<std::uint64_t(const std::string&)>;
    using Publish = std::function<void(const std::string&)>;

    MediaCalibrationOperationRuntime(Database& database, Generation generation,
                                     Publish publish);
    ~MediaCalibrationOperationRuntime();

    MediaCalibrationOperationSnapshot start(const std::string& backend,
        const std::string& actor, const std::string& idempotencyKey);
    MediaCalibrationOperationSnapshot apply(const std::string& backend,
        const std::string& actor, const std::string& idempotencyKey,
        const std::string& previewId);
    MediaCalibrationOperationSnapshot latest(const std::string& backend,
        const std::string& actor);

private:
    using Operation = vdrsuite::operations::MutationOperation;
    using State = vdrsuite::operations::MutationOperationState;
    MediaCalibrationOperationSnapshot snapshot(const Operation& operation) const;
    void execute(Operation operation);
    void recoverInterrupted();
    void recoverInterruptedApply();
    std::filesystem::path candidatePath(const std::string& id) const;
    void notify(const std::string& id) const;

    Database& database_;
    vdrsuite::operations::MutationOperationRepository operations_;
    Generation generation_;
    Publish publish_;
    std::filesystem::path directory_;
    bool available_ = false;
    std::mutex mutex_;
    std::thread worker_;
    std::atomic<bool> stopRequested_{false};
    std::atomic<bool> running_{false};
};
