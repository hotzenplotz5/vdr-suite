#pragma once

#include "RecordingBitmapSubtitle.h"

#include <functional>
#include <string>

namespace vdrsuite::media
{

struct BitmapSubtitleDecodeResult
{
    bool complete = false;
    bool stopped = false;
    std::string reasonCode;
};

// Consumes only the selected embedded subtitle stream from the trusted
// Recording MediaSession workspace. Events use the source timeline, in ms.
// The consumer can stop early (e.g. at the end of a requested window).
// No video/audio decode or video re-encoding takes place.
BitmapSubtitleDecodeResult decodeRecordingBitmapSubtitles(
    const std::string& concatPath,
    int sourceSubtitleStreamIndex,
    const std::function<bool(BitmapSubtitleEvent&&)>& consume);

// Encode a single rectangle as a transparent PNG, without touching video.
bool encodeBitmapSubtitlePng(const BitmapSubtitleRect& rect, std::string& png);

} // namespace vdrsuite::media
