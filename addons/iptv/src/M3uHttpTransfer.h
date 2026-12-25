#pragma once

#include <curl/curl.h>
#include <string>

namespace vdrsuite::iptv::http_detail {
inline bool initializeCurl() {
    static const bool ready = curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
    return ready;
}

// Shared private HTTP(S) transport policy: never send credentials to a
// different host on redirect or delegate the transfer to an ambient proxy.
inline bool configure(CURL* handle, const std::string& url) {
    const auto set = [&](CURLoption option, auto value) {
        return curl_easy_setopt(handle, option, value) == CURLE_OK;
    };
    return set(CURLOPT_URL, url.c_str()) &&
        set(CURLOPT_PROTOCOLS_STR, "http,https") &&
        set(CURLOPT_REDIR_PROTOCOLS_STR, "http,https") &&
        set(CURLOPT_FOLLOWLOCATION, 1L) && set(CURLOPT_MAXREDIRS, 5L) &&
        set(CURLOPT_UNRESTRICTED_AUTH, 0L) && set(CURLOPT_NETRC, CURL_NETRC_IGNORED) &&
        set(CURLOPT_PROXY, "") &&
        set(CURLOPT_SSL_VERIFYPEER, 1L) && set(CURLOPT_SSL_VERIFYHOST, 2L) &&
        set(CURLOPT_NOSIGNAL, 1L) && set(CURLOPT_VERBOSE, 0L) &&
        set(CURLOPT_CONNECTTIMEOUT_MS, 10000L) &&
        set(CURLOPT_ACCEPT_ENCODING, "");
}

} // namespace vdrsuite::iptv::http_detail
