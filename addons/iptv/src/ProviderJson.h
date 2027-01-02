// SPDX-License-Identifier: GPL-3.0-or-later
// Private bounded JSON helpers shared by the IPTV provider adapters.
#pragma once
#include "OsdJsonCursor.h"
#include <charconv>
#include <cstdint>
#include <set>
#include <string>

namespace vdrsuite::iptv::provider_json {
using Cursor = agent::osd_json::Cursor;

template<class Read>
bool object(Cursor& c, Read read) {
    if (!c.consume('{')) return false;
    if (c.consumeIf('}')) return true;
    std::set<std::string> seen;
    do {
        std::string key;
        if (seen.size() >= 256 || !c.string(key,256) || !seen.insert(key).second ||
            !c.consume(':') || !read(key)) return false;
    } while (c.consumeIf(','));
    return c.consume('}');
}

template<class Read>
bool array(Cursor& c, Read read) {
    if (!c.consume('[')) return false;
    if (c.consumeIf(']')) return true;
    do {
        if (!read()) return false;
    } while (c.consumeIf(','));
    return c.consume(']');
}

inline bool skip(Cursor& c, unsigned depth=0) {
    if (depth >= 12) return false;
    auto probe = c;
    if (probe.consumeIf('{'))
        return object(c,[&](const auto&){ return skip(c,depth+1); });
    if (probe.consumeIf('['))
        return array(c,[&]{ return skip(c,depth+1); });
    if (c.consumeNullIf()) return true;
    std::string s;
    bool b;
    double n;
    if (probe.consumeIf('"')) return c.string(s,65536);
    if (probe.consumeIf('t') || probe.consumeIf('f')) return c.boolean(b);
    return c.number(n);
}

// Panels mix strings, numbers and null. Containers are skipped as absent.
inline bool scalar(Cursor& c, std::string& out) {
    out.clear();
    if (c.consumeNullIf()) return true;
    auto probe = c;
    if (probe.consumeIf('"')) return c.string(out,65536) && out.find('\0')==out.npos;
    if (probe.consumeIf('{') || probe.consumeIf('[')) return skip(c);
    if (probe.consumeIf('t') || probe.consumeIf('f')) return skip(c);
    double n=0;
    if (!c.number(n)) return false;
    if (n>=0 && n<=9007199254740991.0 && n==static_cast<double>(static_cast<std::uint64_t>(n)))
        out=std::to_string(static_cast<std::uint64_t>(n));
    else out=std::to_string(n);
    return true;
}

inline int hexQuad(const std::string& s, std::size_t at) {
    if (at+4 > s.size()) return -1;
    unsigned value = 0;
    const auto r = std::from_chars(s.data()+at, s.data()+at+4, value, 16);
    return r.ec == std::errc{} && r.ptr == s.data()+at+4 ? static_cast<int>(value) : -1;
}

// PHP's json_encode writes non-BMP characters as surrogate pairs, which the
// shared cursor rejects. Decode valid pairs; everything else stays untouched
// and is judged by the cursor.
inline std::string decodeSurrogates(const std::string& body) {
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
}
