// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "IptvVodCompatibility.h"
#include "IptvVodSessionApi.h"

namespace vdrsuite::iptv {
ApiResponse createVodCompatibilitySession(MediaByteSessionRuntime& sessions,const std::string& actor,
    const VodSessionRequest& request,std::shared_ptr<IptvVodHttpSource> source,
    const MediaPresentationProfile& profile,const std::optional<VodProgressState>& progress,
    const std::string& workspaceRoot,int localMediaPort,std::optional<std::int64_t> sourceStartTimeMs=std::nullopt);
}
