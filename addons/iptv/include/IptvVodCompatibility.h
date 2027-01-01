// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "FfprobeRecordingSource.h"
#include "IptvLiveHttpInput.h"
#include "MediaTranscodePolicy.h"
#include "MediaSessionIssuanceService.h"
#include <cstdint>
#include <sys/types.h>

namespace vdrsuite::iptv {
class IptvVodHttpSource;

// Worker-only planning from bounded authenticated source bytes. No session,
// output length, seekable adapted timeline or browser support is implied.
std::string peekFiniteVodPrefix(const IptvLiveHttpInput& input,int fd);
std::optional<std::uint64_t> probeVodHlsBoundary(const std::string& bytes,bool fragmentedMp4);
// Measured relative first video packet PTS, only when the selected manifest
// and declared independent segment offset agree to within one millisecond.
// This does not certify the full duration or requested interior position.
std::optional<std::uint64_t> verifyVodHlsBoundary(const IptvFiniteVodInfo& reference,
    const IptvFiniteVodInfo& selected,std::uint64_t referencePts,std::uint64_t selectedPts);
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
