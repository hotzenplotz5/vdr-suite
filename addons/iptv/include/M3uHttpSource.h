#pragma once

#include "M3uSourceCatalog.h"

namespace vdrsuite::iptv {

struct M3uHttpRefreshResult {
    M3uRefreshResult catalog;
    long httpStatus = 0;
};

// Backend-only input. The caller must resolve an already authorized source
// configuration, never forward an arbitrary browser URL. No URL or provider
// response body is returned to the caller's public projection or logger.
// Run on the existing background owner, not the VDR or HTTP main thread.
M3uHttpRefreshResult refreshM3uHttp(M3uSourceCatalog& source,
    const M3uRefresh& ticket, const std::string& url,
    const M3uLimits& limits = {});

// The owner supplies an already opened authorized file/upload stream.
// No paths from clients are opened here.
M3uRefreshResult refreshM3uStream(M3uSourceCatalog& source,
    const M3uRefresh& ticket, std::istream& input, const M3uLimits& limits = {});

} // namespace vdrsuite::iptv
