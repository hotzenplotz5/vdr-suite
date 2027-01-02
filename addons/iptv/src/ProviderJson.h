// SPDX-License-Identifier: GPL-3.0-or-later
// Private bounded JSON helpers shared by the IPTV provider adapters.
#pragma once
#include "OsdJsonCursor.h"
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
}
