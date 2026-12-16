#pragma once

#include <chrono>
#include <map>
#include <mutex>
#include <string>

// Owned by the existing artwork HTTP boundary. Receives only already-authorized
// image bytes, never client-supplied filesystem paths or remote URLs.
class ArtworkPreviewCache
{
public:
    explicit ArtworkPreviewCache(
        std::string directory = "/var/cache/vdr-suite/artwork-previews",
        std::string executable = "/usr/bin/ffmpeg",
        std::string heifExecutable = "/usr/libexec/vdr-suite/addons/image/vdr-suite-heif-preview");

    // Empty means use the original response. Successful output is image/jpeg.
    std::string home(const std::string& identity, const std::string& contentType,
                     const std::string& source) const;

    // Best-effort preparation from the same validated local image readers,
    // without an HTTP identity. No access to original bytes is granted here.
    bool prewarmHome(const std::string& contentType, const std::string& source) const;

    // Gallery JPEG, bounded to 896px on both axes. Empty means unavailable,
    // never a request to deliver an oversized original as a thumbnail.
    std::string gallery(const std::string& contentType, const std::string& source) const;

    // On-demand display derivative (up to 3840px, separate cache identity).
    std::string galleryFullscreen(const std::string& contentType, const std::string& source) const;

private:
    std::string renderHome(const std::string& identity, const std::string& contentType,
                           const std::string& source, bool background, unsigned gallerySide = 0) const;
    std::string directory_;
    std::string executable_;
    std::string heifExecutable_;
    mutable std::mutex mutex_;
    mutable std::map<std::string, std::chrono::steady_clock::time_point> failures_;
};
