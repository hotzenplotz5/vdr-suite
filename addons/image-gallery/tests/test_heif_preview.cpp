#include "ArtworkPreviewCache.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace fs = std::filesystem;
static std::string read(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
int main(int argc, char** argv) {
    assert(argc == 3);
    const fs::path root(argv[2]);
    ArtworkPreviewCache cache((root / "cache").string(), "/missing/ffmpeg", argv[1]);
    ArtworkPreviewCache cached((root / "cache").string(), "/missing/ffmpeg", "/missing/heif");
    ArtworkPreviewCache unavailable((root / "unavailable").string(), "/missing/ffmpeg", "/missing/heif");
    for (const std::string name : {"single", "grid", "rotated"}) {
        const auto sourcePath = root / (name + ".heic");
        const auto source = read(sourcePath);
        assert(!source.empty());
        const auto jpeg = cache.gallery("image/heic", source);
        assert(!jpeg.empty() && jpeg.size() <= 256 * 1024);
        assert(cached.gallery("image/heic", source) == jpeg);
        assert(unavailable.gallery("image/heic", source).empty());
        assert(cache.home("test", "image/heic", source).empty());
        assert(read(sourcePath) == source);
        std::ofstream(root / (name + ".jpg"), std::ios::binary) << jpeg;
    }
    assert(cache.gallery("image/heic", "malformed").empty());
}
