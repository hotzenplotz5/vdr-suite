#include "MediaSessionWorkspace.h"

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fcntl.h>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace
{

bool safeWorkspaceId(const std::string& value)
{
    if (value.empty() || value.size() > 96) return false;
    for (unsigned char character : value) {
        const bool alphaNumeric =
            (character >= 'a' && character <= 'z') ||
            (character >= 'A' && character <= 'Z') ||
            (character >= '0' && character <= '9');
        if (!alphaNumeric && character != '-' && character != '_') return false;
    }
    return true;
}

std::string safeSourceName(std::size_t index, const std::string& sourcePath)
{
    const std::filesystem::path path(sourcePath);
    const std::string extension = path.extension() == ".vdr" ? ".vdr" : ".ts";
    std::ostringstream name;
    name << "source-" << std::setw(6) << std::setfill('0') << (index + 1)
         << extension;
    return name.str();
}

std::string concatDuration(double seconds)
{
    if (!std::isfinite(seconds) || seconds <= 0.0) return {};
    std::ostringstream value;
    value.imbue(std::locale::classic());
    value << std::fixed << std::setprecision(6) << seconds;
    return value.str();
}

bool writeAll(int fd, const std::string& value)
{
    std::size_t offset = 0;
    while (offset < value.size()) {
        const ssize_t written = ::write(fd, value.data() + offset, value.size() - offset);
        if (written < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (written == 0) return false;
        offset += static_cast<std::size_t>(written);
    }
    return true;
}

} // namespace

MediaSessionWorkspace::MediaSessionWorkspace(std::string rootDirectory)
    : rootDirectory_(std::move(rootDirectory))
{
}

MediaSessionWorkspace::~MediaSessionWorkspace()
{
    cleanup();
}

MediaSessionWorkspaceResult MediaSessionWorkspace::prepareDirectory(
    const std::string& workspaceId)
{
    MediaSessionWorkspaceResult result;
    cleanup();
    const std::filesystem::path root(rootDirectory_);
    if (!root.is_absolute() || !safeWorkspaceId(workspaceId)) {
        result.reasonCode = "invalid_workspace_request";
        return result;
    }
    std::error_code error;
    std::filesystem::create_directories(root, error);
    if (error) {
        result.reasonCode = "workspace_root_unavailable";
        return result;
    }
    ::chmod(root.c_str(), 0700);
    const std::filesystem::path workspace = root / workspaceId;
    if (!std::filesystem::create_directory(workspace, error) || error) {
        result.reasonCode = "workspace_create_failed";
        return result;
    }
    ::chmod(workspace.c_str(), 0700);
    directory_ = workspace.string();
    result.ready = true;
    return result;
}

MediaSessionWorkspaceResult MediaSessionWorkspace::prepareLive(
    const std::string& workspaceId)
{
    MediaSessionWorkspaceResult result = prepareDirectory(workspaceId);
    if (!result.ready) return result;

    const std::filesystem::path fifo =
        std::filesystem::path(directory_) / "live.fmp4";
    if (::mkfifo(fifo.c_str(), 0600) != 0) {
        result.ready = false;
        result.reasonCode = "live_stream_pipe_create_failed";
        cleanup();
        return result;
    }
    result.reasonCode.clear();
    return result;
}

MediaSessionWorkspaceResult MediaSessionWorkspace::prepareVodStream(const std::string& workspaceId)
{
    auto result = prepareDirectory(workspaceId);
    if (!result.ready) return result;
    if (::mkfifo(vodStreamPath().c_str(), 0600) != 0) {
        cleanup();
        return {false, "vod_stream_pipe_create_failed"};
    }
    return result;
}

MediaSessionWorkspaceResult MediaSessionWorkspace::prepare(
    const std::string& workspaceId,
    const std::vector<std::string>& sourceSegments,
    const std::vector<double>& segmentDurationsSeconds)
{
    MediaSessionWorkspaceResult result;
    if (sourceSegments.empty() ||
        (!segmentDurationsSeconds.empty() &&
         segmentDurationsSeconds.size() != sourceSegments.size())) {
        result.reasonCode = "invalid_workspace_request";
        return result;
    }
    result = prepareDirectory(workspaceId);
    if (!result.ready) return result;

    const std::filesystem::path workspace(directory_);
    std::error_code error;
    std::string concat = "ffconcat version 1.0\n";
    for (std::size_t index = 0; index < sourceSegments.size(); ++index) {
        const std::filesystem::path source(sourceSegments[index]);
        if (!source.is_absolute()) {
            result.ready = false;
            result.reasonCode = "source_segment_not_absolute";
            cleanup();
            return result;
        }
        std::error_code typeError;
        if (!std::filesystem::is_regular_file(source, typeError) || typeError) {
            result.ready = false;
            result.reasonCode = "source_segment_unavailable";
            cleanup();
            return result;
        }
        const std::string localName = safeSourceName(index, sourceSegments[index]);
        std::filesystem::create_symlink(source, workspace / localName, error);
        if (error) {
            result.ready = false;
            result.reasonCode = "source_segment_link_failed";
            cleanup();
            return result;
        }
        concat += "file '" + localName + "'\n";
        if (!segmentDurationsSeconds.empty()) {
            const std::string duration =
                concatDuration(segmentDurationsSeconds[index]);
            if (duration.empty()) {
                result.ready = false;
                result.reasonCode = "source_segment_duration_invalid";
                cleanup();
                return result;
            }
            concat += "duration " + duration + "\n";
        }
    }

    const std::filesystem::path concatFile = workspace / "input.ffconcat";
    const int fd = ::open(concatFile.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0) {
        result.ready = false;
        result.reasonCode = "concat_create_failed";
        cleanup();
        return result;
    }
    const bool written = writeAll(fd, concat);
    const int closeResult = ::close(fd);
    if (!written || closeResult != 0) {
        result.ready = false;
        result.reasonCode = "concat_write_failed";
        cleanup();
        return result;
    }
    result.ready = true;
    result.reasonCode.clear();
    return result;
}

MediaSessionWorkspaceResult MediaSessionWorkspace::activateSeekTimeline(
    const std::vector<std::string>& sourceSegments,
    const std::vector<double>& segmentDurationsSeconds)
{
    MediaSessionWorkspaceResult result;
    if (directory_.empty() || sourceSegments.empty() ||
        segmentDurationsSeconds.size() != sourceSegments.size()) {
        result.reasonCode = "invalid_seek_timeline_request";
        return result;
    }

    const std::filesystem::path workspace(directory_);
    std::string concat = "ffconcat version 1.0\n";
    for (std::size_t index = 0; index < sourceSegments.size(); ++index) {
        const std::filesystem::path source(sourceSegments[index]);
        if (!source.is_absolute()) {
            result.reasonCode = "source_segment_not_absolute";
            return result;
        }
        std::error_code error;
        if (!std::filesystem::is_regular_file(source, error) || error) {
            result.reasonCode = "source_segment_unavailable";
            return result;
        }

        const std::string localName = safeSourceName(index, sourceSegments[index]);
        const std::filesystem::path localPath = workspace / localName;
        if (!std::filesystem::is_symlink(localPath, error) || error) {
            result.reasonCode = "source_segment_link_unavailable";
            return result;
        }
        const std::filesystem::path target =
            std::filesystem::read_symlink(localPath, error);
        if (error || target != source) {
            result.reasonCode = "source_segment_link_mismatch";
            return result;
        }

        const std::string duration =
            concatDuration(segmentDurationsSeconds[index]);
        if (duration.empty()) {
            result.reasonCode = "source_segment_duration_invalid";
            return result;
        }
        concat += "file '" + localName + "'\n";
        concat += "duration " + duration + "\n";
    }

    const std::filesystem::path targetFile = workspace / "input.ffconcat";
    const std::filesystem::path temporaryFile = workspace / "input.seek.ffconcat";
    const int fd = ::open(
        temporaryFile.c_str(),
        O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC,
        0600);
    if (fd < 0) {
        result.reasonCode = "seek_concat_create_failed";
        return result;
    }
    const bool written = writeAll(fd, concat);
    const int closeResult = ::close(fd);
    if (!written || closeResult != 0) {
        std::error_code ignored;
        std::filesystem::remove(temporaryFile, ignored);
        result.reasonCode = "seek_concat_write_failed";
        return result;
    }

    // Replace only the path used by future worker starts. The currently
    // running FFmpeg process keeps its already opened old concat inode and
    // therefore continues uninterrupted while seek capability becomes ready.
    if (::rename(temporaryFile.c_str(), targetFile.c_str()) != 0) {
        std::error_code ignored;
        std::filesystem::remove(temporaryFile, ignored);
        result.reasonCode = "seek_concat_activate_failed";
        return result;
    }

    result.ready = true;
    return result;
}

void MediaSessionWorkspace::cleanup()
{
    if (directory_.empty()) return;
    const std::filesystem::path root(rootDirectory_);
    const std::filesystem::path workspace(directory_);
    std::error_code error;
    if (root.is_absolute() && workspace.parent_path() == root && workspace != root)
        std::filesystem::remove_all(workspace, error);
    directory_.clear();
}

const std::string& MediaSessionWorkspace::directory() const
{
    return directory_;
}

std::string MediaSessionWorkspace::concatPath() const
{
    return directory_.empty()
        ? std::string{}
        : (std::filesystem::path(directory_) / "input.ffconcat").string();
}

std::string MediaSessionWorkspace::logPath() const
{
    return directory_.empty()
        ? std::string{}
        : (std::filesystem::path(directory_) / "ffmpeg.log").string();
}

std::string MediaSessionWorkspace::liveStreamPath() const
{
    return directory_.empty()
        ? std::string{}
        : (std::filesystem::path(directory_) / "live.fmp4").string();
}


std::string MediaSessionWorkspace::vodStreamPath() const
{
    return directory_.empty() ? std::string{} :
        (std::filesystem::path(directory_) / "vod.fmp4").string();
}
