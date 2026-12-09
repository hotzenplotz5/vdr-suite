#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

namespace vdrsuite::media
{

// A decoded subtitle rectangle, in the subtitle canvas coordinate space.
struct BitmapSubtitleRect
{
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    bool forced = false;
    std::vector<std::uint8_t> rgba;
};

// An event replaces the previous display set. Empty rectangles clear it.
// A missing end time means that the next display event ends this set (PGS).
struct BitmapSubtitleEvent
{
    std::int64_t startMs = 0;
    std::optional<std::int64_t> endMs;
    int canvasWidth = 0;
    int canvasHeight = 0;
    std::vector<BitmapSubtitleRect> rectangles;
};

// FFmpeg bitmap palettes are native-endian uint32_t values in AARRGGBB order.
// The indexed pixel plane can have padding at the end of each scanline.
inline bool expandBitmapPalette(
    const std::uint8_t* indices, std::size_t stride,
    const std::uint32_t* palette, std::size_t paletteSize,
    BitmapSubtitleRect& rect)
{
    if (!indices || !palette || rect.width <= 0 || rect.height <= 0 ||
        stride < static_cast<std::size_t>(rect.width) || paletteSize == 0)
        return false;
    const auto width = static_cast<std::size_t>(rect.width);
    const auto height = static_cast<std::size_t>(rect.height);
    if (height > std::numeric_limits<std::size_t>::max() / stride ||
        height > rect.rgba.max_size() / 4 / width)
        return false;
    std::vector<std::uint8_t> pixels(width * height * 4);
    for (std::size_t y = 0; y < height; ++y) {
        for (std::size_t x = 0; x < width; ++x) {
            const auto index = indices[y * stride + x];
            if (index >= paletteSize) return false;
            const auto argb = palette[index];
            const auto offset = (y * width + x) * 4;
            pixels[offset] = static_cast<std::uint8_t>(argb >> 16);
            pixels[offset + 1] = static_cast<std::uint8_t>(argb >> 8);
            pixels[offset + 2] = static_cast<std::uint8_t>(argb);
            pixels[offset + 3] = static_cast<std::uint8_t>(argb >> 24);
        }
    }
    rect.rgba.swap(pixels);
    return true;
}

// Events must be ordered by start time; equal timestamps retain decoder order.
// Do not resurrect an earlier display after a clear or a newer expired event.
template <typename Event>
inline const Event* activeBitmapSubtitleAt(
    const std::vector<Event>& events, std::int64_t positionMs)
{
    const auto after = std::upper_bound(events.begin(), events.end(), positionMs,
        [](std::int64_t position, const Event& event) { return position < event.startMs; });
    if (after == events.begin()) return nullptr;
    const auto& event = *(after - 1);
    if (event.rectangles.empty() || (event.endMs && positionMs >= *event.endMs))
        return nullptr;
    return &event;
}

// Select display events for a half-open absolute Recording time window.
// Carry the already active display into a new window, but never resurrect
// an expired/cleared display. Returned indexes refer to the original event
// vector; no bitmap payload is duplicated.
template <typename Event>
inline std::vector<std::size_t> bitmapSubtitleWindow(
    const std::vector<Event>& events,
    std::int64_t startMs, std::int64_t endMs)
{
    std::vector<std::size_t> indexes;
    if (endMs <= startMs) return indexes;
    const auto* active = activeBitmapSubtitleAt(events, startMs);
    if (active && active->startMs < startMs)
        indexes.push_back(static_cast<std::size_t>(active - events.data()));
    const auto first = std::lower_bound(events.begin(), events.end(), startMs,
        [](const Event& event, std::int64_t position) { return event.startMs < position; });
    for (auto it = first; it != events.end() && it->startMs < endMs; ++it)
        indexes.push_back(static_cast<std::size_t>(it - events.begin()));
    return indexes;
}

} // namespace vdrsuite::media
