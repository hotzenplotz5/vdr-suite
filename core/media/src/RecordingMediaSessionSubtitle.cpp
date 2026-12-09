#include "RecordingMediaSessionRuntime.h"

#include "MediaProcessRunner.h"
#include "MediaSessionWorkspace.h"
#include "RecordingSubtitleWebVtt.h"
#include "RecordingBitmapSubtitleCache.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <unistd.h>
#include <string>

namespace
{

constexpr const char* BitmapSubtitleWorker = "/usr/sbin/vdr-suite-bitmap-subtitle-decode";

bool bitmapCacheReady(const std::string& workspace, int sourceIndex)
{
    const auto path = std::filesystem::path(workspace) /
        vdrsuite::media::bitmapSubtitleCacheDirectory(sourceIndex) / "index";
    std::ifstream index(path);
    std::vector<vdrsuite::media::BitmapSubtitleCue> cues;
    return index && vdrsuite::media::readBitmapSubtitleIndex(index, cues);
}

constexpr auto SubtitleExtractionTimeout = std::chrono::seconds(60);
constexpr std::size_t MaximumSubtitleOutputBytes = 16U * 1024U * 1024U;

std::string processFailureReason(const MediaProcessCaptureResult& process)
{
    if (process.timedOut) return "recording_subtitle_extract_timeout";
    if (process.outputLimitExceeded) return "recording_subtitle_output_too_large";
    if (!process.started) return "recording_subtitle_extract_start_failed";
    return "recording_subtitle_extract_failed";
}

bool validWebVtt(const std::string& value)
{
    return value.rfind("WEBVTT", 0) == 0;
}

std::string cacheKey(
    int sourceSubtitleStreamIndex,
    int streamBasePositionSeconds,
    const std::string& externalSourcePath)
{
    return std::to_string(sourceSubtitleStreamIndex) + ":" +
        std::to_string(streamBasePositionSeconds) + ":" + externalSourcePath;
}

} // namespace

RecordingMediaSessionSubtitleWebVttResult
RecordingMediaSessionRuntime::subtitleWebVtt(
    const std::string& sessionId,
    int sourceSubtitleStreamIndex,
    MediaSubtitleFormat format,
    int streamBasePositionSeconds,
    const std::string& externalSourcePath)
{
    RecordingMediaSessionSubtitleWebVttResult result;
    result.sourceSubtitleStreamIndex = sourceSubtitleStreamIndex;
    result.streamBasePositionSeconds = streamBasePositionSeconds;

    const RecordingSubtitleWebVttPlan plan =
        RecordingSubtitleWebVtt::build(
            sourceSubtitleStreamIndex,
            format,
            streamBasePositionSeconds,
            externalSourcePath);
    if (!plan.valid) {
        result.reasonCode = plan.reasonCode.empty()
            ? "recording_subtitle_delivery_not_supported"
            : plan.reasonCode;
        return result;
    }

    const std::string key = cacheKey(
        sourceSubtitleStreamIndex,
        streamBasePositionSeconds,
        externalSourcePath);
    std::string workspaceDirectory;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto found = active_.find(sessionId);
        if (found == active_.end() || found->second.direct ||
            !found->second.workspace) {
            result.reasonCode = "recording_subtitle_session_not_available";
            return result;
        }
        const auto cached = found->second.subtitleWebVttCache.find(key);
        if (cached != found->second.subtitleWebVttCache.end()) {
            result.ready = true;
            result.webVtt = cached->second;
            return result;
        }
        workspaceDirectory = found->second.workspace->directory();
    }

    if (workspaceDirectory.empty()) {
        result.reasonCode = "recording_subtitle_workspace_not_available";
        return result;
    }

    const MediaProcessCaptureResult process = MediaProcessRunner().runAndCapture(
        plan.argv,
        workspaceDirectory,
        SubtitleExtractionTimeout,
        MaximumSubtitleOutputBytes);
    if (!process.success) {
        result.reasonCode = processFailureReason(process);
        return result;
    }
    if (!validWebVtt(process.output)) {
        result.reasonCode = "recording_subtitle_webvtt_invalid";
        return result;
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto found = active_.find(sessionId);
        if (found == active_.end() || found->second.direct ||
            !found->second.workspace ||
            found->second.workspace->directory() != workspaceDirectory) {
            result.reasonCode = "recording_subtitle_session_changed";
            return result;
        }
        found->second.subtitleWebVttCache[key] = process.output;
    }

    result.ready = true;
    result.webVtt = process.output;
    return result;
}

bool RecordingMediaSessionRuntime::bitmapSubtitleWorkerAvailable()
{
    return ::access(BitmapSubtitleWorker, X_OK) == 0;
}

RecordingMediaSessionBitmapSubtitleResult RecordingMediaSessionRuntime::subtitleBitmapCache(
    const std::string& sessionId, int sourceSubtitleStreamIndex,
    const std::string& externalSourcePath, int externalSourceStreamIndex)
{
    if (sourceSubtitleStreamIndex < 0 || (!externalSourcePath.empty() && externalSourceStreamIndex < 0))
        return {false, "invalid_recording_subtitle_stream_index"};

    std::string workspace;
    std::shared_ptr<std::atomic<bool>> cancelled;
    std::shared_ptr<std::mutex> trackLock;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto found = active_.find(sessionId);
        if (found == active_.end() || found->second.direct || !found->second.workspace)
            return {false, "recording_subtitle_session_not_available"};
        auto& work = found->second.bitmapSubtitleWork;
        if (!work) work = std::make_unique<BitmapSubtitleSessionWork>();
        trackLock = work->cacheLock;
        cancelled = work->cancelled;
        workspace = found->second.workspace->directory();
    }

    std::lock_guard<std::mutex> trackGuard(*trackLock);
    if (cancelled->load() || workspace.empty())
        return {false, "recording_subtitle_session_changed"};
    if (!bitmapCacheReady(workspace, sourceSubtitleStreamIndex)) {
        std::vector<std::string> argv{BitmapSubtitleWorker, std::to_string(sourceSubtitleStreamIndex)};
        if (!externalSourcePath.empty()) {
            argv.push_back(externalSourcePath);
            argv.push_back(std::to_string(externalSourceStreamIndex));
        }
        const auto process = MediaProcessRunner().runAndCapture(
            argv, workspace, SubtitleExtractionTimeout, MaximumSubtitleOutputBytes,
            {}, cancelled.get());
        // The process runner may kill a timed-out worker before its RAII
        // cleanup executes. Remove only unpublished scratch for this track.
        const auto prefix = "." + vdrsuite::media::bitmapSubtitleCacheDirectory(sourceSubtitleStreamIndex) + "-";
        std::error_code ec;
        for (std::filesystem::directory_iterator it(workspace, ec), end; !ec && it != end; it.increment(ec)) {
            if (it->path().filename().string().rfind(prefix, 0) == 0) {
                std::error_code ignored;
                std::filesystem::remove_all(it->path(), ignored);
            }
        }
        if (!process.success)
            return {false, processFailureReason(process)};
        if (process.output != "BITMAP_SUBTITLE_READY\n" ||
            !bitmapCacheReady(workspace, sourceSubtitleStreamIndex))
            return {false, "recording_bitmap_subtitle_cache_invalid"};
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto found = active_.find(sessionId);
        if (cancelled->load() || found == active_.end() || !found->second.workspace ||
            found->second.workspace->directory() != workspace)
            return {false, "recording_subtitle_session_changed"};
    }
    return {true, {}};
}
