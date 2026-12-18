#include "M3uHttpSource.h"
#include "M3uHttpTransfer.h"

#include <curl/curl.h>
#include <limits>
#include <memory>
#include <sstream>
#include <utility>

namespace vdrsuite::iptv {
namespace {
struct Transfer {
    const M3uRefresh& ticket;
    std::size_t maximum;
    std::string body;
    bool tooLarge = false;
};

std::size_t writeBody(char* data, std::size_t size, std::size_t count, void* opaque) noexcept {
    auto& transfer = *static_cast<Transfer*>(opaque);
    if (transfer.ticket->cancelled()) return 0;
    if (size && count > std::numeric_limits<std::size_t>::max() / size) return 0;
    const auto bytes = size * count;
    if (bytes > transfer.maximum - transfer.body.size()) {
        transfer.tooLarge = true;
        return 0;
    }
    try { transfer.body.append(data, bytes); }
    catch (...) { return 0; }
    return bytes;
}

int progress(void* opaque, curl_off_t, curl_off_t, curl_off_t, curl_off_t) noexcept {
    const auto& transfer = *static_cast<Transfer*>(opaque);
    return transfer.ticket->cancelled() ? 1 : 0;
}

}

M3uRefreshResult refreshM3uStream(M3uSourceCatalog& source,
    const M3uRefresh& ticket, std::istream& input, const M3uLimits& limits) {
    if (!ticket || ticket->cancelled()) return M3uRefreshResult::stale;
    return source.finishRefresh(ticket, parseM3u(input, limits,
        [&] { return ticket->cancelled(); }));
}

M3uHttpRefreshResult refreshM3uHttp(M3uSourceCatalog& source,
    const M3uRefresh& ticket, const std::string& url, const M3uLimits& limits) {
    if (!ticket || ticket->cancelled()) return {M3uRefreshResult::stale};
    const auto fail = [&](bool tooLarge, long status = 0) {
        M3uCatalog result;
        result.cancelled = ticket->cancelled();
        result.limitExceeded = tooLarge;
        result.readError = !tooLarge && !result.cancelled;
        return M3uHttpRefreshResult{source.finishRefresh(ticket, std::move(result)), status};
    };
    if (url.find('\0') != std::string::npos || !http_detail::initializeCurl()) return fail(false);
    Transfer transfer{ticket, limits.maxBytes, {}};
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> handle(curl_easy_init(), curl_easy_cleanup);
    if (!handle) return fail(false);
    const auto set = [&](CURLoption option, auto value) {
        return curl_easy_setopt(handle.get(), option, value) == CURLE_OK;
    };
    if (!http_detail::configure(handle.get(), url) ||
        !set(CURLOPT_TIMEOUT_MS, 60000L) ||
        !set(CURLOPT_WRITEFUNCTION, writeBody) || !set(CURLOPT_WRITEDATA, &transfer) ||
        !set(CURLOPT_NOPROGRESS, 0L) || !set(CURLOPT_XFERINFOFUNCTION, progress) ||
        !set(CURLOPT_XFERINFODATA, &transfer)) return fail(false);
    const auto code = curl_easy_perform(handle.get());
    long status = 0;
    curl_easy_getinfo(handle.get(), CURLINFO_RESPONSE_CODE, &status);
    if (code != CURLE_OK || ticket->cancelled() || status < 200 || status >= 300 || status == 206)
        return fail(transfer.tooLarge, status);
    std::istringstream input(std::move(transfer.body));
    return {refreshM3uStream(source, ticket, input, limits), status};
}

} // namespace vdrsuite::iptv
