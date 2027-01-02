// SPDX-License-Identifier: GPL-3.0-or-later
// Stalker/Ministra login requests and replies. Protocol behavior follows
// IPTVnator 7e80089e (MIT); no code copied. Pure functions: no network,
// session, persistence or logging.
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vdrsuite::iptv {

// Only values the user or provider supplied for this subscription. Nothing is
// generated or derived from another value; empty optional values are not sent.
struct StalkerDevice {
    std::string mac;  // XX:XX:XX:XX:XX:XX, ':' or '-'
    std::string serialNumber, deviceId1, deviceId2, signature1, signature2;
};
// How the client presents itself. Deliberately without defaults: the caller
// owns this decision (IPTV.11a). userAgent is always required, model for
// get_profile. Other empty fields are not sent.
struct StalkerClientProfile {
    std::string userAgent, model, language, timezone;
    std::string version, stbType, hardwareVersion, imageVersion, clientType,
        bankCount, videoOutput, hd;
};
struct StalkerCredentials {
    std::string login, password;
};
// Backend-only: URL and headers carry identity, token and password.
struct StalkerRequest {
    std::string url;
    std::vector<std::string> headers;  // "Name: value"
};

enum class StalkerAuthStatus {
    Ok, LoginRequired, LoginRejected, Blocked, DeviceConflict,
    AuthFailed,   // stale/missing token; explicit refusals are not renewable
    PortalError,  // other portal errors, including rejected request format
    Malformed, LimitExceeded
};
struct StalkerHandshake {
    StalkerAuthStatus status = StalkerAuthStatus::Malformed;
    std::string token, random;
    bool notValid = false;
};
struct StalkerProfile {
    StalkerAuthStatus status = StalkerAuthStatus::Malformed;
    // Portal text without markup, at most 512 bytes. Backend-only: may name
    // the account or device.
    std::string message;
    std::optional<std::uint64_t> watchdogSeconds, timeslotSeconds;
};

// endpoint is the already resolved API URL (…/load.php, …/portal.php) without
// query, fragment or user info. Builders return nothing for unusable input.
std::optional<StalkerRequest> buildStalkerHandshake(std::string_view endpoint,
    const StalkerDevice& device, const StalkerClientProfile& client);
// secondStep is true only for the profile read following an accepted do_auth.
std::optional<StalkerRequest> buildStalkerGetProfile(std::string_view endpoint,
    const StalkerDevice& device, const StalkerClientProfile& client,
    const StalkerHandshake& handshake, bool secondStep);
std::optional<StalkerRequest> buildStalkerDoAuth(std::string_view endpoint,
    const StalkerDevice& device, const StalkerClientProfile& client,
    const StalkerHandshake& handshake, const StalkerCredentials& credentials);

// Reply bodies of successful HTTP exchanges. HTTP 401/403/429 are the
// transport's concern. Any status other than Ok carries no token.
StalkerHandshake parseStalkerHandshake(const std::string& body);
// Profile status 2 means LoginRequired, or LoginRejected when secondStep.
StalkerProfile parseStalkerProfile(const std::string& body, bool secondStep);
StalkerAuthStatus parseStalkerDoAuth(const std::string& body);
}
