#pragma once

#include "MediaCapabilities.h"

#include <string>
#include <cstdint>
#include <optional>
#include <vector>

struct FfprobeRecordingPlan
{
    std::vector<std::string> argv;
};

struct FfprobeRecordingResult
{
    bool valid = false;
    std::string reasonCode;
    MediaSourceDescriptor source;
    std::optional<std::int64_t> vodStartTimeMs;
};

class FfprobeRecordingSource
{
public:
    FfprobeRecordingPlan commandPlan() const;
    FfprobeRecordingPlan vodEbmlPlan() const;
    FfprobeRecordingPlan vodHlsPlan(bool fragmentedMp4) const;
    FfprobeRecordingPlan vodHlsBoundaryPlan(bool fragmentedMp4) const;
    // The first selected video packet must be a non-corrupt key packet
    // with an exact representable PTS; no estimated format duration.
    std::optional<std::uint64_t> parseVodHlsBoundary(const std::string& output) const;
    FfprobeRecordingResult parseVodHls(const std::string& output, bool fragmentedMp4) const;
    FfprobeRecordingResult parseVodEbml(const std::string& output, MediaContainer container) const;
    FfprobeRecordingPlan bitmapSidecarPlan(const std::string& path) const;

    FfprobeRecordingResult parse(
        const std::string& output, bool subtitleOnly = false) const;
};
