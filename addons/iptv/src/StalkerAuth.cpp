// SPDX-License-Identifier: GPL-3.0-or-later
#include "StalkerAuth.h"
#include "ProviderJson.h"
#include <openssl/evp.h>
#include <algorithm>
#include <cctype>
#include <initializer_list>
#include <utility>

namespace vdrsuite::iptv {
namespace {
using namespace provider_json;
using Status = StalkerAuthStatus;
using Params = std::vector<std::pair<const char*,std::string>>;
constexpr std::size_t maxReply = 256*1024, maxValue = 1024, maxToken = 512, maxMessage = 512;

// Header and query values: bounded and without control characters.
bool text(const std::string& value) {
    return value.size() <= maxValue && std::none_of(value.begin(),value.end(),
        [](unsigned char c){ return c < 32 || c == 127; });
}
bool cookie(const std::string& value) {
    return text(value) && value.find(';') == std::string::npos;
}
bool token(const std::string& value) {
    return !value.empty() && value.size() <= maxToken &&
        std::all_of(value.begin(),value.end(),[](unsigned char c){ return c > 32 && c < 127; });
}

std::string wireMac(const std::string& mac) {
    if (mac.size() != 17 || (mac[2] != ':' && mac[2] != '-')) return {};
    std::string result = mac;
    for (std::size_t i = 0; i < result.size(); ++i) {
        const auto c = static_cast<unsigned char>(mac[i]);
        if (i%3 == 2) {
            if (mac[i] != mac[2]) return {};
            result[i] = ':';
        } else {
            if (!std::isxdigit(c)) return {};
            result[i] = static_cast<char>(std::toupper(c));
        }
    }
    return result;
}

std::string hex(const unsigned char* bytes, std::size_t size) {
    static constexpr char digits[] = "0123456789ABCDEF";
    std::string out;
    for (std::size_t i = 0; i < size; ++i) {
        out += digits[bytes[i] >> 4];
        out += digits[bytes[i] & 15];
    }
    return out;
}
// Protocol prehash of the supplied MAC; not a device identity of its own.
std::string prehash(const std::string& mac) {
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int size = 0;
    if (EVP_Digest(mac.data(),mac.size(),digest,&size,EVP_sha1(),nullptr) != 1) return {};
    return hex(digest,size);
}

std::string encode(const std::string& value) {
    static constexpr char digits[] = "0123456789ABCDEF";
    std::string out;
    for (const unsigned char c : value) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' || c == '~') out += static_cast<char>(c);
        else { out += '%'; out += digits[c >> 4]; out += digits[c & 15]; }
    }
    return out;
}
std::string quoted(const std::string& value) {
    std::string out = "\"";
    for (const char c : value) {
        if (c == '"' || c == '\\') out += '\\';
        out += c;
    }
    return out+'"';
}
void optional(Params& params, const char* key, const std::string& value) {
    if (!value.empty()) params.emplace_back(key,value);
}

bool endpointOk(std::string_view url) {
    const std::size_t scheme = url.rfind("https://",0) == 0 ? 8 : url.rfind("http://",0) == 0 ? 7 : 0;
    if (!scheme || url.size() > 4096) return false;
    for (const unsigned char c : url)
        if (c <= 32 || c >= 127 || c == '?' || c == '#' || c == '@' || c == '\\') return false;
    const auto path = url.find('/',scheme);
    return path != std::string_view::npos && path > scheme;
}

// Validates everything shared by the three requests.
bool usable(std::string_view endpoint, const StalkerDevice& device,
    const StalkerClientProfile& client) {
    if (!endpointOk(endpoint) || wireMac(device.mac).empty() || client.userAgent.empty() ||
        !cookie(client.language) || !cookie(client.timezone)) return false;
    for (const auto* value : {&device.serialNumber,&device.deviceId1,&device.deviceId2,
            &device.signature1,&device.signature2,&client.userAgent,&client.model,
            &client.version,&client.stbType,&client.hardwareVersion,&client.imageVersion,
            &client.clientType,&client.bankCount,&client.videoOutput,&client.hd})
        if (!text(*value)) return false;
    return true;
}

StalkerRequest request(std::string_view endpoint, const StalkerDevice& device,
    const StalkerClientProfile& client, Params params, const std::string& bearer) {
    params.emplace_back("JsHttpRequest","1-xml");
    StalkerRequest out{std::string(endpoint),{}};
    char separator = '?';
    for (const auto& [key,value] : params) {
        out.url += separator;
        out.url += key;
        out.url += '=';
        out.url += encode(value);
        separator = '&';
    }
    std::string cookies = "Cookie: mac="+wireMac(device.mac);
    if (!client.language.empty()) cookies += "; stb_lang="+client.language;
    if (!client.timezone.empty()) cookies += "; timezone="+client.timezone;
    out.headers = {std::move(cookies),"User-Agent: "+client.userAgent,
        "X-User-Agent: "+client.userAgent,"Accept: */*"};
    if (!device.serialNumber.empty()) out.headers.push_back("SN: "+device.serialNumber);
    if (!bearer.empty()) out.headers.push_back("Authorization: Bearer "+bearer);
    return out;
}

// The narrow whole-reply phrases: "Authorization failed." (optionally numbered),
// "Access denied." and "Unauthorized request.".
std::optional<Status> authFailure(const std::string& value) {
    std::string words;
    for (const unsigned char c : value) {
        if (std::isspace(c)) {
            if (!words.empty() && words.back() != ' ') words += ' ';
        } else words += static_cast<char>(std::tolower(c));
        if (words.size() > 64) return {};
    }
    while (!words.empty() && words.back() == ' ') words.pop_back();
    const auto matches = [&](std::string_view phrase, bool numbered) {
        if (words.compare(0,phrase.size(),phrase) != 0) return false;
        std::size_t i = phrase.size();
        while (i < words.size() && (words[i] == '.' || words[i] == '!')) ++i;
        if (i == words.size()) return true;
        return numbered && words[i] == ' ' && i+1 < words.size() &&
            words.find_first_not_of("0123456789",i+1) == std::string::npos;
    };
    if (matches("authorization failed",true)) return Status::AuthFailed;
    if (matches("access denied",false)) return Status::Blocked;
    if (matches("unauthorized request",false)) return Status::PortalError;
    return {};
}

// {"js": value}. read consumes the js value; string and error replies are
// classified here for all three actions.
template<class Read>
Status reply(const std::string& body, Read read) {
    if (body.size() > maxReply) return Status::LimitExceeded;
    if (const auto failure = authFailure(body)) return *failure;
    const auto json = decodeSurrogates(body);
    Cursor c(json);
    bool found = false;
    Status status = Status::Malformed;
    const bool valid = object(c,[&](const auto& key) {
        if (key != "js") return skip(c);
        found = true;
        auto probe = c;
        if (probe.consumeIf('"')) {
            std::string value;
            if (!c.string(value,65536)) return false;
            status = authFailure(value).value_or(Status::Malformed);
            return true;
        }
        status = read(c);
        return status != Status::Malformed;
    });
    return valid && found && c.finished() ? status : Status::Malformed;
}

// Reads js as a non-empty object; js.error takes precedence over its fields.
template<class Read>
Status members(Cursor& c, Read read) {
    std::size_t count = 0;
    std::string error;
    bool failed = false;
    if (!object(c,[&](const auto& key) {
        ++count;
        if (key != "error") return read(key);
        auto probe = c;
        if (probe.consumeIf('"')) {
            if (!c.string(error,65536)) return false;
            failed = !error.empty();
        } else if (probe.consumeIf('t') || probe.consumeIf('f')) {
            if (!c.boolean(failed)) return false;
        } else if (!c.consumeNullIf()) {
            if (!skip(c)) return false;
            failed = true;
        }
        return true;
    }) || !count) return Status::Malformed;
    if (!failed) return Status::Ok;
    return authFailure(error).value_or(Status::PortalError);
}

bool number(Cursor& c, std::optional<std::uint64_t>& out) {
    if (c.consumeNullIf()) return true;
    auto probe = c;
    std::uint64_t parsed = 0;
    if (probe.consumeIf('"')) {
        std::string value;
        if (!c.string(value,65536)) return false;
        const auto r = std::from_chars(value.data(),value.data()+value.size(),parsed);
        if (!value.empty() && r.ec == std::errc{} && r.ptr == value.data()+value.size()) out = parsed;
        return true;
    }
    auto numeric = c;
    if (numeric.unsignedInteger(parsed)) {
        if (!c.unsignedInteger(parsed)) return false;
        out = parsed;
        return true;
    }
    return skip(c);
}
bool truthy(Cursor& c, bool& out) {
    auto probe = c;
    if (probe.consumeIf('t') || probe.consumeIf('f')) return c.boolean(out);
    std::string value;
    if (!scalar(c,value)) return false;
    out = value == "1";
    return true;
}

// Tags removed and whitespace collapsed, cut on a UTF-8 boundary.
std::string plain(const std::string& value) {
    std::string out;
    bool space = false;
    for (std::size_t i = 0; i < value.size(); ++i) {
        const auto c = static_cast<unsigned char>(value[i]);
        if (c == '<') {
            const auto end = value.find('>',i);
            if (end != std::string::npos) { i = end; space = true; continue; }
        }
        if (c <= 32 || c == 127) { space = true; continue; }
        if (space && !out.empty()) out += ' ';
        space = false;
        out += static_cast<char>(c);
    }
    if (out.size() > maxMessage) {
        std::size_t end = maxMessage;
        while (end && (static_cast<unsigned char>(out[end]) & 0xC0) == 0x80) --end;
        out.resize(end);
    }
    return out;
}
bool deviceConflict(std::string value) {
    std::transform(value.begin(),value.end(),value.begin(),
        [](unsigned char c){ return static_cast<char>(std::tolower(c)); });
    if (value.find("device conflict") != std::string::npos ||
        value.find("deviceconflict") != std::string::npos) return true;
    for (auto at = value.find("device"); at != std::string::npos; at = value.find("device",at+1)) {
        auto i = at+6;
        if (i < value.size() && (value[i] == ' ' || value[i] == '_' || value[i] == '-')) ++i;
        if (value.compare(i,2,"id") != 0) continue;
        const auto tail = value.substr(i+2,value.find_first_of(".!?",i+2)-(i+2)).substr(0,56);
        for (const char* word : {"mismatch","conflict","not match"})
            if (const auto found = tail.find(word); found != std::string::npos && found <= 44) return true;
    }
    return false;
}
}

std::optional<StalkerRequest> buildStalkerHandshake(std::string_view endpoint,
    const StalkerDevice& device, const StalkerClientProfile& client) {
    if (!usable(endpoint,device,client)) return {};
    const auto hash = prehash(wireMac(device.mac));
    if (hash.empty()) return {};
    // No token is persisted, so none is offered for reuse.
    return request(endpoint,device,client,
        {{"type","stb"},{"action","handshake"},{"token",""},{"prehash",hash}},{});
}

std::optional<StalkerRequest> buildStalkerGetProfile(std::string_view endpoint,
    const StalkerDevice& device, const StalkerClientProfile& client,
    const StalkerHandshake& handshake, bool secondStep) {
    if (!usable(endpoint,device,client) || client.model.empty() ||
        handshake.status != Status::Ok || !token(handshake.token) || !text(handshake.random)) return {};
    const auto mac = wireMac(device.mac);
    const auto hash = prehash(mac);
    if (hash.empty()) return {};
    std::string metrics = "{\"mac\":"+quoted(mac)+",\"model\":"+quoted(client.model)+
        ",\"type\":\"STB\",\"random\":"+quoted(handshake.random);
    if (!device.serialNumber.empty()) metrics += ",\"sn\":"+quoted(device.serialNumber);
    metrics += '}';
    Params params{{"type","stb"},{"action","get_profile"}};
    optional(params,"ver",client.version);
    optional(params,"stb_type",client.stbType);
    optional(params,"hw_version",client.hardwareVersion);
    optional(params,"image_version",client.imageVersion);
    optional(params,"client_type",client.clientType);
    optional(params,"num_banks",client.bankCount);
    optional(params,"video_out",client.videoOutput);
    optional(params,"hd",client.hd);
    params.emplace_back("not_valid_token",handshake.notValid ? "1" : "0");
    params.emplace_back("auth_second_step",secondStep ? "1" : "0");
    params.emplace_back("metrics",std::move(metrics));
    optional(params,"sn",device.serialNumber);
    optional(params,"device_id",device.deviceId1);
    optional(params,"device_id2",device.deviceId2);
    optional(params,"signature",device.signature1);
    optional(params,"signature2",device.signature2);
    params.emplace_back("prehash",hash);
    return request(endpoint,device,client,std::move(params),handshake.token);
}

std::optional<StalkerRequest> buildStalkerDoAuth(std::string_view endpoint,
    const StalkerDevice& device, const StalkerClientProfile& client,
    const StalkerHandshake& handshake, const StalkerCredentials& credentials) {
    if (!usable(endpoint,device,client) || handshake.status != Status::Ok ||
        !token(handshake.token) || credentials.login.empty() || credentials.password.empty() ||
        !text(credentials.login) || !text(credentials.password)) return {};
    Params params{{"type","stb"},{"action","do_auth"},
        {"login",credentials.login},{"password",credentials.password}};
    optional(params,"device_id",device.deviceId1);
    optional(params,"device_id2",device.deviceId2);
    return request(endpoint,device,client,std::move(params),handshake.token);
}

StalkerHandshake parseStalkerHandshake(const std::string& body) {
    StalkerHandshake result;
    result.status = reply(body,[&](Cursor& c) {
        const auto status = members(c,[&](const auto& key) {
            if (key == "token") return c.string(result.token,maxToken);
            if (key == "random") return c.consumeNullIf() || c.string(result.random,maxValue);
            if (key == "not_valid") return truthy(c,result.notValid);
            return skip(c);
        });
        if (status != Status::Ok) return status;
        return token(result.token) && text(result.random) ? Status::Ok : Status::Malformed;
    });
    if (result.status != Status::Ok) {
        result.token.clear();
        result.random.clear();
        result.notValid = false;
    }
    return result;
}

StalkerProfile parseStalkerProfile(const std::string& body, bool secondStep) {
    StalkerProfile result;
    std::optional<std::uint64_t> state;
    std::string message, block;
    bool statusPresent = false;
    result.status = reply(body,[&](Cursor& c) {
        return members(c,[&](const auto& key) {
            if (key == "status") { statusPresent = true; return number(c,state); }
            if (key == "msg") return scalar(c,message);
            if (key == "block_msg") return scalar(c,block);
            if (key == "watchdog_timeout") return number(c,result.watchdogSeconds);
            if (key == "timeslot") return number(c,result.timeslotSeconds);
            return skip(c);
        });
    });
    if (result.status == Status::Ok) {
        message = plain(message);
        block = plain(block);
        if (!block.empty() && block != message) message += (message.empty() ? "" : " - ")+block;
        result.message = plain(message);
        if (state == 2u) result.status = secondStep ? Status::LoginRejected : Status::LoginRequired;
        else if (state == 1u || !result.message.empty())
            result.status = deviceConflict(result.message) ? Status::DeviceConflict : Status::Blocked;
        else if (!statusPresent || state != 0u) result.status = Status::Malformed;
    }
    if (result.status != Status::Ok) {
        result.watchdogSeconds.reset();
        result.timeslotSeconds.reset();
    }
    return result;
}

StalkerAuthStatus parseStalkerDoAuth(const std::string& body) {
    return reply(body,[](Cursor& c) {
        auto probe = c;
        if (probe.consumeIf('t') || probe.consumeIf('f')) {
            bool accepted = false;
            if (!c.boolean(accepted)) return Status::Malformed;
            return accepted ? Status::Ok : Status::LoginRejected;
        }
        // An object is only meaningful as an error report.
        const auto status = members(c,[&](const auto&) { return skip(c); });
        return status == Status::Ok ? Status::Malformed : status;
    });
}
}
