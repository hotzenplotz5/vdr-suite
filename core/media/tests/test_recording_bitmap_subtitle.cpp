#include "RecordingBitmapSubtitle.h"

#include <cassert>

using namespace vdrsuite::media;

int main()
{
    BitmapSubtitleRect rect;
    rect.x = 20;
    rect.y = 30;
    rect.width = 2;
    rect.height = 2;
    rect.forced = true;
    const std::uint8_t indices[] = {0, 1, 255, 1, 2, 255};
    const std::uint32_t palette[] = {0x00112233, 0x80445566, 0xff778899};
    assert(expandBitmapPalette(indices, 3, palette, 3, rect));
    const std::vector<std::uint8_t> expected = {
        0x11, 0x22, 0x33, 0x00, 0x44, 0x55, 0x66, 0x80,
        0x44, 0x55, 0x66, 0x80, 0x77, 0x88, 0x99, 0xff};
    assert(rect.rgba == expected);
    assert(rect.x == 20 && rect.y == 30 && rect.forced);
    assert(!expandBitmapPalette(indices, 1, palette, 3, rect));
    assert(!expandBitmapPalette(indices, 3, palette, 2, rect));
    assert(rect.rgba == expected);

    const std::vector<BitmapSubtitleEvent> events = {
        {1000, std::nullopt, 1920, 1080, {rect}},
        {3000, std::nullopt, 1920, 1080, {}},
        {4000, 5000, 720, 576, {rect, rect}},
        {6000, std::nullopt, 1920, 1080, {rect}},
        {6000, std::nullopt, 1920, 1080, {}}};
    assert(!activeBitmapSubtitleAt(events, 999));
    assert(activeBitmapSubtitleAt(events, 1000) == &events[0]);
    assert(activeBitmapSubtitleAt(events, 2999) == &events[0]);
    assert(!activeBitmapSubtitleAt(events, 3000));
    assert(activeBitmapSubtitleAt(events, 4500) == &events[2]);
    assert(!activeBitmapSubtitleAt(events, 5000));
    assert(!activeBitmapSubtitleAt(events, 6000));
    assert(!activeBitmapSubtitleAt(events, 9000));
    assert(activeBitmapSubtitleAt(events, 1500) == &events[0]);

    assert(bitmapSubtitleWindow(events, 1500, 3500) ==
        (std::vector<std::size_t>{0, 1}));
    assert(bitmapSubtitleWindow(events, 3000, 4000) ==
        (std::vector<std::size_t>{1}));
    assert(bitmapSubtitleWindow(events, 3500, 4000).empty());
    assert(bitmapSubtitleWindow(events, 4500, 6000) ==
        (std::vector<std::size_t>{2}));
    assert(bitmapSubtitleWindow(events, 5000, 6000).empty());
    assert(bitmapSubtitleWindow(events, 6000, 7000) ==
        (std::vector<std::size_t>{3, 4}));
    assert(bitmapSubtitleWindow(events, 7000, 8000).empty());
    assert(bitmapSubtitleWindow(events, 1500, 1500).empty());

    // A long timeline with duplicate timestamps and explicit clears keeps
    // the same carry-in semantics, including lookups near the end.
    std::vector<BitmapSubtitleEvent> longTimeline;
    for (int i = 0; i < 10000; ++i) {
        const std::int64_t start = i * 3000LL;
        longTimeline.push_back({start, std::nullopt, 720, 576, {rect}});
        longTimeline.push_back({start + 2000, std::nullopt, 720, 576, {}});
    }
    assert(activeBitmapSubtitleAt(longTimeline, 29998000) == &longTimeline[19998]);
    assert(!activeBitmapSubtitleAt(longTimeline, 29999000));
    assert(bitmapSubtitleWindow(longTimeline, 29998000, 30000000) ==
        (std::vector<std::size_t>{19998, 19999}));
}
