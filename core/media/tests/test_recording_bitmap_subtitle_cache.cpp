#include "RecordingBitmapSubtitleCache.h"

#include <cassert>
#include <sstream>

using namespace vdrsuite::media;

int main()
{
    std::size_t remaining = 100;
    assert(consumeBitmapSubtitleBudget(remaining, 75) && remaining == 25);
    assert(!consumeBitmapSubtitleBudget(remaining, 26) && remaining == 25);
    assert(consumeBitmapSubtitleBudget(remaining, 25) && remaining == 0);
    assert(!consumeBitmapSubtitleBudget(remaining, 1));
    const BitmapSubtitleAssetRect rect{100, 200, 320, 80, true, "cue-0-0.png"};
    const std::vector<BitmapSubtitleCue> original = {
        {1000, std::nullopt, 1920, 1080, {rect}},
        {3000, std::nullopt, 1920, 1080, {}},
        {4000, 5000, 720, 576, {{12, 24, 50, 20, false, "cue-2-0.png"}}}};
    assert(bitmapSubtitleCacheDirectory(0) == "bitmap-subtitle-1");
    assert(bitmapSubtitleAssetName(123, 4) == "cue-123-4.png");
    assert(validBitmapSubtitleAssetName("cue-0-0.png"));
    assert(!validBitmapSubtitleAssetName("cue-../0.png"));
    assert(!validBitmapSubtitleAssetName("cue-1-2.png/../index"));
    assert(!validBitmapSubtitleAssetName("cue-1-.png"));
    std::ostringstream serialized;
    assert(writeBitmapSubtitleIndex(serialized, original));
    std::istringstream input(serialized.str());
    std::vector<BitmapSubtitleCue> loaded;
    assert(readBitmapSubtitleIndex(input, loaded));
    assert(loaded.size() == 3 && loaded[0].rectangles[0].forced);
    assert(loaded[2].endMs == 5000);
    assert(bitmapSubtitleWindow(loaded, 2000, 4000) ==
        (std::vector<std::size_t>{0, 1}));
    assert(bitmapSubtitleWindowJson(loaded, 3000, 4000) ==
        "{\"windowStartMs\":3000,\"windowEndMs\":4000,\"events\":[{\"startMs\":3000,\"endMs\":null,\"canvasWidth\":1920,\"canvasHeight\":1080,\"rectangles\":[]}]}");
    const auto carried = bitmapSubtitleWindowJson(loaded, 1500, 2500);
    assert(carried.find("\"asset\":\"cue-0-0.png\"") != std::string::npos);
    assert(carried.find("\"forced\":true") != std::string::npos);
    assert(bitmapSubtitleWindowJson(loaded, 5000, 6000) ==
        "{\"windowStartMs\":5000,\"windowEndMs\":6000,\"events\":[]}");
    std::istringstream malformed("VDRSUITE_BITMAP_SUBTITLE_INDEX_V1\nE 0 * 720 576 1\nR 0 0 1 1 0 ../secret.png\n");
    assert(!readBitmapSubtitleIndex(malformed, loaded));
    assert(loaded.size() == 3);
}
