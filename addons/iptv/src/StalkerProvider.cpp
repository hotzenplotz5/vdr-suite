// SPDX-License-Identifier: GPL-3.0-or-later
#include "StalkerProvider.h"
#include "ProviderJson.h"
#include <algorithm>
#include <charconv>
#include <map>
#include <utility>

namespace vdrsuite::iptv {
namespace {
using namespace provider_json;
using Status = StalkerParseStatus;
constexpr std::size_t maxGenres = 4096;

int hexQuad(const std::string& s, std::size_t at) {
    if (at+4 > s.size()) return -1;
    unsigned value = 0;
    const auto r = std::from_chars(s.data()+at, s.data()+at+4, value, 16);
    return r.ec == std::errc{} && r.ptr == s.data()+at+4 ? static_cast<int>(value) : -1;
}

// PHP's json_encode writes non-BMP characters as surrogate pairs, which the
// shared cursor rejects. Decode valid pairs; everything else stays untouched
// and is judged by the cursor.
std::string decodeSurrogates(const std::string& body) {
    std::string out;
    out.reserve(body.size());
    for (std::size_t i = 0; i < body.size();) {
        if (body[i] != '\\' || i+1 >= body.size()) { out += body[i++]; continue; }
        const int high = body[i+1] == 'u' ? hexQuad(body,i+2) : -1;
        const int low = high >= 0xD800 && high <= 0xDBFF && i+7 < body.size() &&
            body[i+6] == '\\' && body[i+7] == 'u' ? hexQuad(body,i+8) : -1;
        if (low >= 0xDC00 && low <= 0xDFFF) {
            const unsigned cp = 0x10000 + ((high-0xD800) << 10) + (low-0xDC00);
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
            i += 12;
        } else {
            // Consume the escape as a unit so "\\u..." stays literal text.
            out.append(body,i,2);
            i += 2;
        }
    }
    return out;
}

bool flag(Cursor& c, std::optional<bool>& out) {
    auto probe = c;
    bool b = false;
    if (probe.consumeIf('t') || probe.consumeIf('f')) {
        if (!c.boolean(b)) return false;
        out = b;
        return true;
    }
    std::string value;
    if (!scalar(c,value)) return false;
    // Only an explicit off value counts as off; anything else unknown to us
    // requires the portal to resolve the link.
    if (!value.empty()) out = value != "0" && value != "false";
    return true;
}

// Preserve exact provider identity: never round an ID through a double.
bool identity(Cursor& c, std::string& out) {
    out.clear();
    auto probe = c;
    if (probe.consumeIf('"')) return c.string(out,65536) && out.find('\0')==out.npos;
    std::uint64_t number = 0;
    auto numeric = c;
    if (numeric.unsignedInteger(number)) {
        if (!c.unsignedInteger(number)) return false;
        out = std::to_string(number);
        return true;
    }
    return skip(c);
}

// A numeric/boolean/structured value is not a usable display name or command.
bool textField(Cursor& c, std::string& out) {
    out.clear();
    auto probe = c;
    if (probe.consumeIf('"')) return c.string(out,65536) && out.find('\0')==out.npos;
    return skip(c);
}

bool clean(const std::string& value) {
    return std::none_of(value.begin(),value.end(),[](unsigned char ch){ return ch < 32 || ch == 127; });
}

bool present(const std::string& value) {
    return value.find_first_not_of(' ') != std::string::npos;
}

bool httpUrl(const std::string& value) {
    return (value.rfind("http://",0) == 0 || value.rfind("https://",0) == 0) &&
        value.find(' ') == std::string::npos && clean(value);
}

// {"js": <payload>} with optional other members. The payload reader runs once.
template<class Read>
Status envelope(Cursor& c, Read read) {
    bool found = false;
    Status status = Status::Malformed;
    const bool valid = object(c,[&](const auto& key) {
        if (key != "js") return skip(c);
        found = true;
        status = read();
        return status == Status::Ok || status == Status::PortalError;
    });
    if (status == Status::LimitExceeded || status == Status::Cancelled) return status;
    return valid && found && c.finished() ? status : Status::Malformed;
}

Status precheck(const std::string& body, const M3uLimits& limits,
    const M3uCancellationCheck& stop) {
    if (stop && stop()) return Status::Cancelled;
    return body.size() > limits.maxBytes ? Status::LimitExceeded : Status::Ok;
}
}

StalkerGenres parseStalkerGenres(const std::string& body, const M3uLimits& limits,
    const M3uCancellationCheck& stop) {
    StalkerGenres result;
    result.status = precheck(body,limits,stop);
    if (result.status != Status::Ok) return result;
    const auto text = decodeSurrogates(body);
    Cursor c(text);
    std::set<std::string> ids;
    std::size_t rows = 0;
    const auto list = [&] {
        Status status = Status::Ok;
        const bool valid = array(c,[&] {
            if (stop && stop()) { status = Status::Cancelled; return false; }
            if (++rows > std::min(limits.maxEntries,maxGenres)) { status = Status::LimitExceeded; return false; }
            StalkerGenre genre;
            std::optional<bool> censored;
            if (!object(c,[&](const auto& key) {
                if (key == "id") return identity(c,genre.id);
                if (key == "title") return textField(c,genre.title);
                if (key == "censored") return flag(c,censored);
                return skip(c);
            })) return false;
            if (genre.id == "*") return true;
            if (present(genre.id) && clean(genre.id) && !ids.insert(genre.id).second) return false;
            if (!present(genre.id) || !present(genre.title) || !clean(genre.id) || !clean(genre.title))
                return true;
            if (genre.id.size()+genre.title.size() > limits.maxLineBytes) {
                status = Status::LimitExceeded;
                return false;
            }
            genre.censored = censored.value_or(false);
            result.genres.push_back(std::move(genre));
            return true;
        });
        return valid ? Status::Ok : status == Status::Ok ? Status::Malformed : status;
    };
    result.status = envelope(c,[&] {
        auto probe = c;
        if (!probe.consumeIf('{')) return list();
        bool found = false, error = false;
        Status data = Status::Ok;
        const bool valid = object(c,[&](const auto& key) {
            if (key == "data") {
                found = true;
                data = list();
                return data == Status::Ok;
            }
            error = error || key == "error";
            return skip(c);
        });
        if (data != Status::Ok) return data;
        if (!valid) return Status::Malformed;
        if (error) return Status::PortalError;
        return found ? Status::Ok : Status::Malformed;
    });
    if (result.status == Status::Ok && stop && stop()) result.status = Status::Cancelled;
    if (result.status != Status::Ok) result.genres.clear();
    return result;
}

StalkerChannels parseStalkerChannels(const std::string& body,
    const std::vector<StalkerGenre>& genres, const M3uLimits& limits,
    const M3uCancellationCheck& stop) {
    StalkerChannels result;
    auto& catalog = result.catalog;
    const auto finish = [&](Status status) {
        result.status = status;
        if (status != Status::Ok) {
            catalog = {};
            result.totalItems.reset();
            result.pageSize.reset();
        }
        catalog.limitExceeded = status == Status::LimitExceeded;
        catalog.cancelled = status == Status::Cancelled;
        return std::move(result);
    };
    const auto initial = precheck(body,limits,stop);
    if (initial != Status::Ok) return finish(initial);

    std::map<std::string,std::string> groups;
    for (const auto& genre : genres) groups.emplace(genre.id,genre.title);
    const auto text = decodeSurrogates(body);
    Cursor c(text);
    std::set<std::string> ids;
    std::size_t rows = 0;
    Status rowStatus = Status::Ok;

    const auto row = [&] {
        if (stop && stop()) { rowStatus = Status::Cancelled; return false; }
        if (++rows > limits.maxEntries) { rowStatus = Status::LimitExceeded; return false; }
        std::string id, name, cmd, genre, number, xmltv, logo;
        std::optional<bool> temporary, balanced;
        if (!object(c,[&](const auto& key) {
            if (key == "id") return identity(c,id);
            if (key == "name") return textField(c,name);
            if (key == "cmd") return textField(c,cmd);
            if (key == "tv_genre_id") return identity(c,genre);
            if (key == "number") return identity(c,number);
            if (key == "xmltv_id") return identity(c,xmltv);
            if (key == "logo") return textField(c,logo);
            if (key == "use_http_tmp_link") return flag(c,temporary);
            if (key == "use_load_balancing") return flag(c,balanced);
            return skip(c);
        })) return false;
        if (present(id) && clean(id) && !ids.insert(id).second) return false;
        if (!present(id) || !present(name) || !present(cmd) ||
            !clean(id) || !clean(name) || !clean(cmd)) {
            ++catalog.incomplete;
            return true;
        }
        M3uEntry entry;
        entry.name = std::move(name);
        entry.url = std::move(cmd);
        const auto group = groups.find(genre);
        if (group != groups.end()) entry.group = group->second;
        entry.attributes["media"] = "false";
        entry.attributes["stalker-id"] = std::move(id);
        if (present(xmltv) && clean(xmltv)) entry.attributes["tvg-id"] = std::move(xmltv);
        if (!number.empty() && number.find_first_not_of("0123456789") == std::string::npos)
            entry.attributes["tvg-chno"] = std::move(number);
        if (httpUrl(logo)) entry.attributes["tvg-logo"] = std::move(logo);
        if (temporary) entry.attributes["stalker-tmp-link"] = *temporary ? "1" : "0";
        if (balanced) entry.attributes["stalker-load-balancing"] = *balanced ? "1" : "0";
        std::size_t bytes = entry.name.size()+entry.url.size()+entry.group.size();
        for (const auto& [key,value] : entry.attributes) bytes += key.size()+value.size();
        if (bytes > limits.maxLineBytes) { rowStatus = Status::LimitExceeded; return false; }
        catalog.entries.push_back(std::move(entry));
        return true;
    };
    const auto list = [&] {
        if (array(c,row)) return Status::Ok;
        return rowStatus == Status::Ok ? Status::Malformed : rowStatus;
    };
    const auto count = [&](std::optional<std::uint64_t>& out) {
        std::string value;
        if (!identity(c,value)) return false;
        std::uint64_t parsed = 0;
        const auto r = std::from_chars(value.data(),value.data()+value.size(),parsed);
        if (r.ec == std::errc{} && r.ptr == value.data()+value.size()) out = parsed;
        return true;
    };

    auto status = envelope(c,[&] {
        auto probe = c;
        if (!probe.consumeIf('{')) return list();
        Status data = Status::Ok;
        bool found = false, error = false;
        const bool valid = object(c,[&](const auto& key) {
            if (key == "data") {
                found = true;
                data = list();
                return data == Status::Ok;
            }
            if (key == "total_items") return count(result.totalItems);
            if (key == "max_page_items") return count(result.pageSize);
            error = error || key == "error";
            return skip(c);
        });
        if (data != Status::Ok) return data;
        if (!valid) return Status::Malformed;
        if (error) return Status::PortalError;
        return found ? Status::Ok : Status::Malformed;
    });
    if (status == Status::Ok && stop && stop()) status = Status::Cancelled;
    return finish(status);
}
}
