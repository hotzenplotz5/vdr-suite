#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <functional>
#include <string>
#include <sys/types.h>
#include <vector>

struct MediaProcessCaptureResult
{
    bool started = false;
    bool completed = false;
    bool success = false;
    bool timedOut = false;
    bool outputLimitExceeded = false;
    int exitCode = -1;
    std::string reasonCode;
    std::string output;
};

// Zero leaves the corresponding limit unchanged for existing media callers.
struct MediaProcessLimits
{
    std::size_t addressSpaceBytes = 0;
    unsigned cpuSeconds = 0;
    int niceAdjustment = 0; // Optional lower CPU priority for speculative work.
};

// Preserve existing process environments; a credential-bearing FFmpeg input
// must not inherit FFREPORT, which can create verbose protocol traces.
enum class MediaProcessEnvironment { Inherit, WithoutFfmpegReport };

class MediaProcessRunner
{
public:
    MediaProcessCaptureResult runAndCapture(
        const std::vector<std::string>& argv,
        const std::string& workingDirectory,
        std::chrono::milliseconds timeout,
        std::size_t maximumOutputBytes,
        MediaProcessLimits limits = {},
        const std::atomic<bool>* stopRequested = nullptr,
        const std::function<void(const std::string&)>& onOutput = {},
        int inputFd = -1) const;

    pid_t spawnLogged(
        const std::vector<std::string>& argv,
        const std::string& workingDirectory,
        const std::string& logPath,
        int inputFd = -1,
        MediaProcessEnvironment environment = MediaProcessEnvironment::Inherit) const;

    bool terminateAndWait(
        pid_t pid,
        std::chrono::milliseconds gracePeriod) const;

private:
    static bool validInvocation(
        const std::vector<std::string>& argv,
        const std::string& workingDirectory);
};
