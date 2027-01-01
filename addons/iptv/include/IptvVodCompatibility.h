// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "FfprobeRecordingSource.h"
#include "MediaTranscodePolicy.h"

namespace vdrsuite::iptv {
class IptvVodHttpSource;

// Worker-only planning from bounded authenticated source bytes. No session,
// output length, seekable adapted timeline or browser support is implied.
FfprobeRecordingResult probeVodEbml(const IptvVodHttpSource& source);
MediaPresentationProfile selectVodEbmlProfile(const FfprobeRecordingResult& probe,
    const ClientMediaCapabilities& client, const MediaTranscodePolicy& policy);
}
