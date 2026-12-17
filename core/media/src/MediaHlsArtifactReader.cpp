#include "MediaHlsArtifactReader.h"
#include "RecordingBitmapSubtitleCache.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <sstream>
#include <filesystem>
#include <fcntl.h>
#include <regex>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

#ifndef O_CLOEXEC
#define O_CLOEXEC 0
#endif

#ifndef O_NOFOLLOW
#define O_NOFOLLOW 0
#endif

namespace
{

bool safeWorkspaceId(const std::string& value)
{
    if (value.empty() || value.size() > 96) return false;
    return std::all_of(
        value.begin(), value.end(),
        [](unsigned char character) {
            return std::isalnum(character) || character == '-' || character == '_';
        });
}

bool hasSuffix(const std::string& value, const std::string& suffix)
{
    return value.size() >= suffix.size() &&
        value.compare(value.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::string contentTypeFor(const std::string& artifactName)
{
    if (artifactName == "master.m3u8") return "application/vnd.apple.mpegurl";
    if (artifactName == "init.mp4") return "video/mp4";
    if (hasSuffix(artifactName, ".m4s")) return "video/iso.segment";
    if (hasSuffix(artifactName, ".ts")) return "video/mp2t";
    return "application/octet-stream";
}

std::optional<std::int64_t> bitmapWindowStart(const std::string& name)
{
    if (name.rfind("window-", 0) != 0 || !hasSuffix(name, ".json")) return {};
    const auto value = name.substr(7, name.size() - 12);
    if (!vdrsuite::media::bitmapSubtitleDigits(value)) return {};
    std::int64_t start = 0;
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), start);
    if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() ||
        start > std::numeric_limits<std::int64_t>::max() - vdrsuite::media::BitmapSubtitleWindowDurationMs)
        return {};
    return start;
}

bool validBitmapTrack(const std::string& trackId)
{
    if (trackId.rfind("subtitle-", 0) != 0) return false;
    const auto digits = trackId.substr(9);
    return vdrsuite::media::bitmapSubtitleDigits(digits) && digits.front() != '0';
}

MediaHlsArtifact readArtifact(const std::filesystem::path& artifact, const std::string& contentType);

} // namespace

MediaHlsArtifactReader::MediaHlsArtifactReader(std::string workspaceRoot)
    : workspaceRoot_(std::move(workspaceRoot))
{
}

bool MediaHlsArtifactReader::allowedArtifactName(const std::string& artifactName)
{
    if (artifactName == "master.m3u8" || artifactName == "init.mp4") {
        return true;
    }

    static const std::regex SegmentPattern(
        R"(^segment-[0-9]{6}\.(m4s|ts)$)",
        std::regex::ECMAScript);
    return std::regex_match(artifactName, SegmentPattern);
}

MediaHlsArtifact MediaHlsArtifactReader::read(
    const std::string& workspaceId,
    const std::string& artifactName) const
{
    MediaHlsArtifact result;

    const std::filesystem::path root(workspaceRoot_);
    if (!root.is_absolute() || !safeWorkspaceId(workspaceId) ||
        !allowedArtifactName(artifactName)) {
        result.reasonCode = "invalid_media_artifact_request";
        return result;
    }

    const std::filesystem::path workspace = root / workspaceId;
    const std::filesystem::path artifact = workspace / artifactName;
    if (workspace.parent_path() != root || artifact.parent_path() != workspace) {
        result.reasonCode = "invalid_media_artifact_path";
        return result;
    }

    return readArtifact(artifact, contentTypeFor(artifactName));
}

namespace
{
MediaHlsArtifact readArtifact(const std::filesystem::path& artifact, const std::string& contentType)
{
    MediaHlsArtifact result;
    struct stat metadata{};
    if (lstat(artifact.c_str(), &metadata) != 0) {
        result.reasonCode = errno == ENOENT
            ? "media_artifact_not_ready"
            : "media_artifact_stat_failed";
        return result;
    }
    if (!S_ISREG(metadata.st_mode) || metadata.st_size < 0) {
        result.reasonCode = "media_artifact_not_regular";
        return result;
    }
    const std::size_t size = static_cast<std::size_t>(metadata.st_size);
    if (size == 0) {
        result.reasonCode = "media_artifact_not_ready";
        return result;
    }
    if (size > MediaHlsArtifactReader::MaximumArtifactBytes) {
        result.reasonCode = "media_artifact_too_large";
        return result;
    }

    const int fd = open(artifact.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) {
        result.reasonCode = "media_artifact_open_failed";
        return result;
    }

    result.bytes.resize(size);
    std::size_t offset = 0;
    while (offset < size) {
        const ssize_t count = ::read(fd, result.bytes.data() + offset, size - offset);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        offset += static_cast<std::size_t>(count);
    }
    const int closeResult = close(fd);

    if (offset != size || closeResult != 0) {
        result.bytes.clear();
        result.reasonCode = "media_artifact_read_failed";
        return result;
    }

    result.found = true;
    result.contentType = contentType;
    return result;
}
} // namespace

bool MediaHlsArtifactReader::allowedBitmapSubtitleArtifactName(
    const std::string& trackId, const std::string& artifactName)
{
    return validBitmapTrack(trackId) &&
        (vdrsuite::media::validBitmapSubtitleAssetName(artifactName) ||
         bitmapWindowStart(artifactName).has_value());
}

MediaHlsArtifact MediaHlsArtifactReader::readBitmapSubtitle(const std::string& workspaceId,
    const std::string& trackId, const std::string& artifactName) const
{
    MediaHlsArtifact result;
    const std::filesystem::path root(workspaceRoot_);
    if (!root.is_absolute() || !safeWorkspaceId(workspaceId) ||
        !allowedBitmapSubtitleArtifactName(trackId, artifactName)) {
        result.reasonCode = "invalid_media_artifact_request";
        return result;
    }
    const auto directory = root / workspaceId / ("bitmap-" + trackId);
    struct stat metadata{};
    if (lstat(directory.c_str(), &metadata) != 0 || !S_ISDIR(metadata.st_mode)) {
        result.reasonCode = "media_artifact_not_ready";
        return result;
    }
    if (const auto start = bitmapWindowStart(artifactName)) {
        const auto index = readArtifact(directory / "index", "application/octet-stream");
        if (!index.found) return index;
        std::istringstream input(std::string(index.bytes.begin(), index.bytes.end()));
        std::vector<vdrsuite::media::BitmapSubtitleCue> cues;
        if (!vdrsuite::media::readBitmapSubtitleIndex(input, cues)) {
            result.reasonCode = "recording_bitmap_subtitle_cache_invalid";
            return result;
        }
        const auto json = vdrsuite::media::bitmapSubtitleWindowJson(cues,
            *start, *start + vdrsuite::media::BitmapSubtitleWindowDurationMs);
        result.found = !json.empty();
        result.contentType = "application/json";
        result.bytes.assign(json.begin(), json.end());
        return result;
    }
    return readArtifact(directory / artifactName, "image/png");
}