#pragma once

#include "RecordingBitmapSubtitle.h"

#include <istream>
#include <locale>
#include <ostream>
#include <sstream>
#include <string>
#include <utility>

namespace vdrsuite::media
{

inline constexpr std::int64_t BitmapSubtitleWindowDurationMs = 60000;
// Keep the session's derived bitmap data bounded independently of video.
// The index and each asset also fit the existing media artifact reader.
inline constexpr std::size_t BitmapSubtitleSessionCacheBytes = 256U * 1024U * 1024U;
inline constexpr std::size_t BitmapSubtitleMaximumArtifactBytes = 16U * 1024U * 1024U;

inline bool consumeBitmapSubtitleBudget(std::size_t& remaining, std::size_t bytes)
{
    if (bytes > remaining) return false;
    remaining -= bytes;
    return true;
}

struct BitmapSubtitleAssetRect
{
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    bool forced = false;
    std::string asset;
};

// Only the index metadata remains in memory after PNG encoding.
struct BitmapSubtitleCue
{
    std::int64_t startMs = 0;
    std::optional<std::int64_t> endMs;
    int canvasWidth = 0;
    int canvasHeight = 0;
    std::vector<BitmapSubtitleAssetRect> rectangles;
};

inline bool bitmapSubtitleDigits(const std::string& value)
{
    if (value.empty()) return false;
    for (char c : value) if (c < '0' || c > '9') return false;
    return true;
}

inline std::string bitmapSubtitleCacheDirectory(int streamIndex)
{
    return streamIndex < 0 ? std::string{} :
        "bitmap-subtitle-" + std::to_string(static_cast<long long>(streamIndex) + 1);
}

inline std::string bitmapSubtitleAssetName(std::size_t cue, std::size_t rect)
{
    return "cue-" + std::to_string(cue) + "-" + std::to_string(rect) + ".png";
}

inline bool validBitmapSubtitleAssetName(const std::string& name)
{
    if (name.rfind("cue-", 0) != 0 || name.size() < 11 ||
        name.compare(name.size() - 4, 4, ".png") != 0) return false;
    const auto dash = name.find('-', 4);
    if (dash == std::string::npos || dash >= name.size() - 4) return false;
    return bitmapSubtitleDigits(name.substr(4, dash - 4)) &&
        bitmapSubtitleDigits(name.substr(dash + 1, name.size() - dash - 5));
}

inline bool writeBitmapSubtitleIndex(std::ostream& out,
    const std::vector<BitmapSubtitleCue>& cues)
{
    out.imbue(std::locale::classic());
    out << "VDRSUITE_BITMAP_SUBTITLE_INDEX_V1\n";
    for (const auto& cue : cues) {
        out << "E " << cue.startMs << ' ';
        if (cue.endMs) out << *cue.endMs;
        else out << '*';
        out << ' ' << cue.canvasWidth << ' ' << cue.canvasHeight << ' '
            << cue.rectangles.size() << '\n';
        for (const auto& rect : cue.rectangles) {
            if (!validBitmapSubtitleAssetName(rect.asset)) return false;
            out << "R " << rect.x << ' ' << rect.y << ' ' << rect.width << ' '
                << rect.height << ' ' << (rect.forced ? 1 : 0) << ' '
                << rect.asset << '\n';
        }
    }
    return static_cast<bool>(out);
}

inline bool readBitmapSubtitleIndex(std::istream& in,
    std::vector<BitmapSubtitleCue>& cues)
{
    std::string line;
    std::vector<BitmapSubtitleCue> result;
    if (!std::getline(in, line) || line != "VDRSUITE_BITMAP_SUBTITLE_INDEX_V1")
        return false;
    while (std::getline(in, line)) {
        std::istringstream row(line);
        row.imbue(std::locale::classic());
        char kind = 0;
        std::string end;
        std::size_t count = 0;
        BitmapSubtitleCue cue;
        if (!(row >> kind >> cue.startMs >> end >> cue.canvasWidth >>
            cue.canvasHeight >> count) || kind != 'E' || (row >> std::ws && !row.eof()))
            return false;
        if (end != "*") {
            std::istringstream value(end);
            value.imbue(std::locale::classic());
            std::int64_t time = 0;
            if (!(value >> time) || !value.eof() || time <= cue.startMs) return false;
            cue.endMs = time;
        }
        if ((!result.empty() && cue.startMs < result.back().startMs) ||
            (count && (cue.canvasWidth <= 0 || cue.canvasHeight <= 0))) return false;
        for (std::size_t i = 0; i < count; ++i) {
            if (!std::getline(in, line)) return false;
            std::istringstream rectRow(line);
            rectRow.imbue(std::locale::classic());
            BitmapSubtitleAssetRect rect;
            int forced = 0;
            if (!(rectRow >> kind >> rect.x >> rect.y >> rect.width >>
                rect.height >> forced >> rect.asset) || kind != 'R' ||
                (rectRow >> std::ws && !rectRow.eof()) ||
                rect.width <= 0 || rect.height <= 0 || (forced != 0 && forced != 1) ||
                !validBitmapSubtitleAssetName(rect.asset)) return false;
            rect.forced = forced != 0;
            cue.rectangles.push_back(std::move(rect));
        }
        result.push_back(std::move(cue));
    }
    if (!in.eof() || in.bad()) return false;
    cues.swap(result);
    return true;
}

inline std::string bitmapSubtitleWindowJson(const std::vector<BitmapSubtitleCue>& cues,
    std::int64_t startMs, std::int64_t endMs)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "{\"windowStartMs\":" << startMs << ",\"windowEndMs\":" << endMs
        << ",\"events\":[";
    bool first = true;
    for (const auto index : bitmapSubtitleWindow(cues, startMs, endMs)) {
        const auto& cue = cues[index];
        if (!first) out << ',';
        first = false;
        out << "{\"startMs\":" << cue.startMs << ",\"endMs\":";
        if (cue.endMs) out << *cue.endMs;
        else out << "null";
        out << ",\"canvasWidth\":" << cue.canvasWidth << ",\"canvasHeight\":"
            << cue.canvasHeight << ",\"rectangles\":[";
        bool firstRect = true;
        for (const auto& rect : cue.rectangles) {
            if (!validBitmapSubtitleAssetName(rect.asset)) return {};
            if (!firstRect) out << ',';
            firstRect = false;
            out << "{\"x\":" << rect.x << ",\"y\":" << rect.y << ",\"width\":"
                << rect.width << ",\"height\":" << rect.height << ",\"forced\":"
                << (rect.forced ? "true" : "false") << ",\"asset\":\"" << rect.asset << "\"}";
        }
        out << "]}";
    }
    out << "]}";
    return out.str();
}

} // namespace vdrsuite::media
