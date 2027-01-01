// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "FfprobeRecordingSource.h"
#include "MediaTranscodePolicy.h"
#include "MediaSessionIssuanceService.h"
#include <cstdint>
#include <sys/types.h>

namespace vdrsuite::iptv {
class IptvVodHttpSource;

// Worker-only planning from bounded authenticated source bytes. No session,
// output length, seekable adapted timeline or browser support is implied.
FfprobeRecordingResult probeVodHlsPrefix(const std::string& bytes,bool fragmentedMp4);
MediaPresentationProfile selectVodHlsProfile(const FfprobeRecordingResult& probe,
    const ClientMediaCapabilities& client,const MediaTranscodePolicy& policy);
FfprobeRecordingResult probeVodEbml(const IptvVodHttpSource& source);
MediaPresentationProfile selectVodEbmlProfile(const FfprobeRecordingResult& probe,
    const ClientMediaCapabilities& client, const MediaTranscodePolicy& policy);

// Start a worker from an already-issued existing direct VOD MediaGateway
// route, with the fixed single-file FFconcat input on anonymous stdin.
// Caller owns the child lifecycle and output. No browser-supplied URL,
// origin locator, or public adapted-session protocol is accepted here.
pid_t startVodSeekWorker(const IssuedMediaSession& session, int localMediaPort,
    std::uint64_t positionMs, const MediaPresentationProfile& profile,
    const std::string& workingDirectory, const std::string& outputPath,
    const std::string& logPath, bool trimPreroll=false,
    std::optional<std::int64_t> copyTimestampOffsetSeconds=std::nullopt);
}
