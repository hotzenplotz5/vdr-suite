#include "RecordingBitmapSubtitleDecoder.h"

#include <cassert>
#include <string>
#include <utility>
#include <vector>

using namespace vdrsuite::media;

int main(int argc, char** argv)
{
    assert(argc == 5);
    for (int i = 1; i < 4; ++i) {
        std::vector<BitmapSubtitleEvent> events;
        const auto result = decodeRecordingBitmapSubtitles(argv[i], 0,
            [&](BitmapSubtitleEvent&& event) {
                events.push_back(std::move(event));
                return true;
            });
        assert(result.complete && result.reasonCode.empty());
        assert(!events.empty());
        const auto& event = events.front();
        assert(event.startMs == 0);
        assert(event.canvasWidth > 0 && event.canvasHeight > 0);
        assert(!event.rectangles.empty());
        const auto& rect = event.rectangles.front();
        assert(rect.x == 100 && rect.y == 200);
        assert(rect.width >= 2 && rect.height >= 2);
        assert(rect.rgba.size() == static_cast<std::size_t>(rect.width) * rect.height * 4);
        bool opaquePixel = false;
        for (std::size_t offset = 3; offset < rect.rgba.size(); offset += 4)
            opaquePixel = opaquePixel || rect.rgba[offset] == 255;
        assert(opaquePixel);
        std::string png;
        assert(encodeBitmapSubtitlePng(rect, png));
        assert(png.compare(0, 8, "\x89PNG\r\n\x1a\n", 8) == 0);
        assert(png.size() > 33);
        assert(activeBitmapSubtitleAt(events, 1000));
        if (i == 1) {
            assert(event.canvasWidth == 1920 && event.canvasHeight == 1080);
            assert(rect.forced);
            assert(!event.endMs);
            assert(events.size() == 2);
            assert(events.back().startMs == 2000);
            assert(events.back().rectangles.empty());
            assert(!activeBitmapSubtitleAt(events, 2000));
        }
        const auto stopped = decodeRecordingBitmapSubtitles(argv[i], 0,
            [](BitmapSubtitleEvent&&) { return false; });
        assert(stopped.stopped && !stopped.complete && stopped.reasonCode.empty());
        const auto missing = decodeRecordingBitmapSubtitles(argv[i], 1,
            [](BitmapSubtitleEvent&&) { return true; });
        assert(!missing.complete && !missing.reasonCode.empty());
    }
    std::vector<BitmapSubtitleEvent> sidecar;
    const auto sidecarResult = decodeRecordingBitmapSubtitleSidecar(argv[4], 0,
        [&](BitmapSubtitleEvent&& event) { sidecar.push_back(std::move(event)); return true; });
    assert(sidecarResult.complete && !sidecar.empty());
    assert(sidecar.front().startMs == 5000);
    assert(!sidecar.front().rectangles.empty());
    assert(!activeBitmapSubtitleAt(sidecar, 4999));
    assert(activeBitmapSubtitleAt(sidecar, 5000));
}
