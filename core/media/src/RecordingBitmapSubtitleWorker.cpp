#include "RecordingBitmapSubtitleCache.h"
#include "RecordingBitmapSubtitleDecoder.h"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <deque>
#include <string>
#include <vector>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
using namespace vdrsuite::media;
namespace fs = std::filesystem;

struct ScratchDirectory
{
    fs::path path;
    ~ScratchDirectory()
    {
        if (path.empty()) return;
        std::error_code error;
        fs::remove_all(path, error);
    }
};

// Count only published bitmap caches in the current private workspace.
bool remainingSessionBudget(std::size_t& remaining)
{
    remaining = BitmapSubtitleSessionCacheBytes;
    std::error_code ec;
    for (fs::directory_iterator dir(".", ec), end; !ec && dir != end; dir.increment(ec)) {
        const auto name = dir->path().filename().string();
        if (name.rfind("bitmap-subtitle-", 0) != 0 ||
            !bitmapSubtitleDigits(name.substr(16))) continue;
        if (!fs::is_directory(dir->symlink_status(ec)) || ec) return false;
        for (fs::directory_iterator file(dir->path(), ec), last; !ec && file != last; file.increment(ec)) {
            if (!fs::is_regular_file(file->symlink_status(ec)) || ec) return false;
            const auto bytes = file->file_size(ec);
            if (ec || bytes > remaining ||
                !consumeBitmapSubtitleBudget(remaining, static_cast<std::size_t>(bytes))) return false;
        }
        if (ec) return false;
    }
    return !ec;
}

bool completeCache(const fs::path& directory)
{
    std::ifstream index(directory / "index");
    std::vector<BitmapSubtitleCue> cues;
    return index && readBitmapSubtitleIndex(index, cues);
}

int error(const char* reason)
{
    std::cerr << reason << '\n';
    return 1;
}

// Reuse recently encoded identical images across display events. Keep exact
// pixel comparisons (no hash collision) and bound the extra working memory.
// Never share an image node ID twice within one display set.
class RecentBitmapImages
{
public:
    std::string find(const BitmapSubtitleRect& rect, const BitmapSubtitleCue& cue) const
    {
        for (auto it = entries_.rbegin(); it != entries_.rend(); ++it) {
            if (it->width != rect.width || it->height != rect.height || it->pixels != rect.rgba)
                continue;
            const bool used = std::any_of(cue.rectangles.begin(), cue.rectangles.end(),
                [&](const BitmapSubtitleAssetRect& placed) { return placed.asset == it->asset; });
            if (!used) return it->asset;
        }
        return {};
    }

    void remember(const BitmapSubtitleRect& rect, const std::string& asset)
    {
        if (rect.rgba.size() > MaximumBytes) return;
        while (!entries_.empty() &&
               (entries_.size() >= MaximumEntries || bytes_ > MaximumBytes - rect.rgba.size())) {
            bytes_ -= entries_.front().pixels.size();
            entries_.pop_front();
        }
        entries_.push_back({rect.width, rect.height, rect.rgba, asset});
        bytes_ += rect.rgba.size();
    }

private:
    static constexpr std::size_t MaximumBytes = 16U * 1024U * 1024U;
    static constexpr std::size_t MaximumEntries = 16;
    struct Entry {
        int width;
        int height;
        std::vector<std::uint8_t> pixels;
        std::string asset;
    };
    std::deque<Entry> entries_;
    std::size_t bytes_ = 0;
};

struct SourceFd
{
    int fd = -1;
    ~SourceFd() { if (fd >= 0) ::close(fd); }
};

int createCache(int streamIndex, const std::string& sidecarPath, int sidecarIndex)
{
    SourceFd source;
    if (!sidecarPath.empty()) {
        const fs::path path(sidecarPath);
        if (!path.is_absolute() || path.filename() != "subtitles.bitmap.mks")
            return error("recording_bitmap_subtitle_sidecar_invalid");
        source.fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        struct stat st {};
        if (source.fd < 0 || ::fstat(source.fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0)
            return error("recording_bitmap_subtitle_sidecar_unavailable");
    }
    const fs::path destination = bitmapSubtitleCacheDirectory(streamIndex);
    if (completeCache(destination)) {
        std::cout << "BITMAP_SUBTITLE_READY\n";
        return 0;
    }

    std::size_t remaining = 0;
    if (!remainingSessionBudget(remaining)) return error("recording_bitmap_subtitle_cache_limit");
    std::string pattern = "." + destination.string() + "-XXXXXX";
    if (!::mkdtemp(pattern.data())) return error("bitmap_subtitle_workspace_failed");
    ScratchDirectory scratch{pattern};
    std::vector<BitmapSubtitleCue> cues;
    RecentBitmapImages recentImages;
    bool writeFailed = false;
    bool budgetExceeded = false;
    std::size_t indexEstimate = 64;
    const auto consume = [&](BitmapSubtitleEvent&& event) {
            BitmapSubtitleCue cue;
            cue.startMs = event.startMs;
            cue.endMs = event.endMs;
            cue.canvasWidth = event.canvasWidth;
            cue.canvasHeight = event.canvasHeight;
            for (const auto& rect : event.rectangles) {
                const auto existing = recentImages.find(rect, cue);
                if (!existing.empty()) {
                    cue.rectangles.push_back({rect.x, rect.y, rect.width, rect.height, rect.forced, existing});
                    continue;
                }
                std::string png;
                if (!encodeBitmapSubtitlePng(rect, png)) {
                    writeFailed = true;
                    return false;
                }
                if (png.size() > BitmapSubtitleMaximumArtifactBytes ||
                    !consumeBitmapSubtitleBudget(remaining, png.size())) {
                    budgetExceeded = true;
                    return false;
                }
                const auto asset = bitmapSubtitleAssetName(cues.size(), cue.rectangles.size());
                std::ofstream output(scratch.path / asset, std::ios::binary);
                output.write(png.data(), static_cast<std::streamsize>(png.size()));
                output.close();
                if (!output) {
                    writeFailed = true;
                    return false;
                }
                recentImages.remember(rect, asset);
                cue.rectangles.push_back({rect.x, rect.y, rect.width, rect.height, rect.forced, asset});
            }
            // A conservative estimate bounds in-memory index construction too.
            if (indexEstimate > BitmapSubtitleMaximumArtifactBytes - 128 ||
                cue.rectangles.size() > (BitmapSubtitleMaximumArtifactBytes - indexEstimate - 128) / 128) {
                budgetExceeded = true;
                return false;
            }
            indexEstimate += 128 + cue.rectangles.size() * 128;
            cues.push_back(std::move(cue));
            return true;
    };
    const auto decoded = source.fd < 0
        ? decodeRecordingBitmapSubtitles("input.ffconcat", streamIndex, consume)
        : decodeRecordingBitmapSubtitleSidecar("/proc/self/fd/" + std::to_string(source.fd), sidecarIndex, consume);
    if (budgetExceeded) return error("recording_bitmap_subtitle_cache_limit");
    if (writeFailed) return error("bitmap_subtitle_png_write_failed");
    if (!decoded.complete) return error(decoded.reasonCode.empty() ?
        "bitmap_subtitle_decode_incomplete" : decoded.reasonCode.c_str());

    std::stable_sort(cues.begin(), cues.end(),
        [](const BitmapSubtitleCue& a, const BitmapSubtitleCue& b) {
            return a.startMs < b.startMs;
        });
    std::ofstream index(scratch.path / "index");
    if (!writeBitmapSubtitleIndex(index, cues)) return error("bitmap_subtitle_index_write_failed");
    index.close();
    if (!index) return error("bitmap_subtitle_index_write_failed");
    std::error_code sizeError;
    const auto indexBytes = fs::file_size(scratch.path / "index", sizeError);
    if (sizeError || indexBytes > BitmapSubtitleMaximumArtifactBytes || indexBytes > remaining)
        return error("recording_bitmap_subtitle_cache_limit");

    // Publish only the complete index and all its images. A concurrent
    // worker may have finished the same cache first; retain that result.
    std::error_code renameError;
    fs::rename(scratch.path, destination, renameError);
    if (renameError && !completeCache(destination))
        return error("bitmap_subtitle_cache_publish_failed");
    if (!renameError) scratch.path.clear();
    std::cout << "BITMAP_SUBTITLE_READY\n";
    return 0;
}
} // namespace

int main(int argc, char** argv)
{
    if (argc != 2 && argc != 4) return error("bitmap_subtitle_stream_index_required");
    const auto parseIndex = [](const std::string& value, int& index) {
        const auto parsed = std::from_chars(value.data(), value.data() + value.size(), index);
        return parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size() && index >= 0;
    };
    int streamIndex = -1, sidecarIndex = -1;
    if (!parseIndex(argv[1], streamIndex) || (argc == 4 && !parseIndex(argv[3], sidecarIndex)))
        return error("bitmap_subtitle_stream_index_invalid");
    return createCache(streamIndex, argc == 4 ? argv[2] : "", sidecarIndex);
}
