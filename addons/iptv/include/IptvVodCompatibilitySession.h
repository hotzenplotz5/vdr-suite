// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "IptvVodCompatibility.h"
#include "IptvVodSessionApi.h"

namespace vdrsuite::iptv {
class CompatibilitySource;
std::shared_ptr<CompatibilitySource> prepareVodHls(const std::string& locator,
    const ClientMediaCapabilities& client,const MediaTranscodePolicy& policy,const std::string& workspaceRoot,int targetSeconds=0);
ApiResponse createVodHlsSession(MediaByteSessionRuntime& sessions,const std::string& actor,
    const VodSessionRequest& request,std::shared_ptr<CompatibilitySource> owner,
    const std::optional<VodProgressState>& progress);
ApiResponse createVodCompatibilitySession(MediaByteSessionRuntime& sessions,const std::string& actor,
    const VodSessionRequest& request,std::shared_ptr<IptvVodHttpSource> source,
    const MediaPresentationProfile& profile,const std::optional<VodProgressState>& progress,
    const std::string& workspaceRoot,int localMediaPort,std::optional<std::int64_t> sourceStartTimeMs=std::nullopt);
}
