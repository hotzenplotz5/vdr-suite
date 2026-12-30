// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>

namespace vdrsuite::iptv {
// Case folding for catalog search, independent of the host locale: ASCII,
// Latin-1, Latin Extended-A, Greek and Cyrillic. Other bytes, including invalid
// UTF-8, stay unchanged. No accent stripping or normalization.
inline std::string foldSearch(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    for (std::size_t i = 0; i < in.size(); ++i) {
        const auto a = static_cast<unsigned char>(in[i]);
        if (a < 0x80) {
            out += static_cast<char>(a >= 'A' && a <= 'Z' ? a + 32 : a);
            continue;
        }
        const auto b = i + 1 < in.size() ? static_cast<unsigned char>(in[i + 1]) : 0;
        if (a == 0xe1 && b == 0xba && i + 2 < in.size() &&
            static_cast<unsigned char>(in[i + 2]) == 0x9e) { // capital sharp s
            out += "\xc3\x9f";
            i += 2;
            continue;
        }
        if (a < 0xc2 || a > 0xdf || (b & 0xc0) != 0x80) {
            out += in[i];
            continue;
        }
        unsigned c = ((a & 0x1fu) << 6) | (b & 0x3fu);
        if (c >= 0xc0 && c <= 0xde && c != 0xd7) c += 32;
        else if (c == 0x130) c = 'i';
        else if (c == 0x178) c = 0xff;
        else if (((c >= 0x100 && c <= 0x137) || (c >= 0x14a && c <= 0x177)) && !(c & 1)) ++c;
        else if (((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17e)) && (c & 1)) ++c;
        else if (c == 0x386) c = 0x3ac;
        else if (c >= 0x388 && c <= 0x38a) c += 37;
        else if (c == 0x38c) c = 0x3cc;
        else if (c == 0x38e || c == 0x38f) c += 63;
        else if (c >= 0x391 && c <= 0x3ab && c != 0x3a2) c += 32;
        else if (c == 0x3c2) c = 0x3c3; // final sigma
        else if (c >= 0x400 && c <= 0x40f) c += 80;
        else if (c >= 0x410 && c <= 0x42f) c += 32;
        if (c < 0x80) out += static_cast<char>(c);
        else {
            out += static_cast<char>(0xc0 | (c >> 6));
            out += static_cast<char>(0x80 | (c & 0x3f));
        }
        ++i;
    }
    return out;
}
}
