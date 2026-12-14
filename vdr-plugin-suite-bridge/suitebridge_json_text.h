// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef VDR_SUITE_BRIDGE_JSON_TEXT_H
#define VDR_SUITE_BRIDGE_JSON_TEXT_H
#include <cstddef>
#include <sstream>
#include <string_view>

namespace suitebridge_json {
inline void AppendText(std::ostringstream &out, std::string_view value)
{
  const auto *s = reinterpret_cast<const unsigned char *>(value.data());
  const std::size_t length = value.size();
  constexpr char hex[] = "0123456789abcdef";
  out << '"';
  for (std::size_t i = 0; i < length;) {
    const unsigned char c = s[i];
    if (c < 0x80) {
      if (c == '"' || c == '\\') out << '\\' << static_cast<char>(c);
      else if (c < 0x20) out << "\\u00" << hex[c >> 4] << hex[c & 15];
      else out << static_cast<char>(c);
      ++i;
      continue;
    }
    const std::size_t n = c >= 0xc2 && c <= 0xdf ? 2 :
        c >= 0xe0 && c <= 0xef ? 3 : c >= 0xf0 && c <= 0xf4 ? 4 : 0;
    bool valid = n && n <= length - i;
    for (std::size_t j = 1; valid && j < n; ++j)
      valid = (s[i + j] & 0xc0) == 0x80;
    if (valid && n >= 3) {
      const auto second = s[i + 1];
      valid = !(c == 0xe0 && second < 0xa0) &&
          !(c == 0xed && second >= 0xa0) &&
          !(c == 0xf0 && second < 0x90) &&
          !(c == 0xf4 && second >= 0x90);
    }
    if (valid) {
      out.write(reinterpret_cast<const char *>(s + i), n);
      i += n;
    } else {
      out << "\\ufffd";
      ++i;
    }
  }
  out << '"';
}
} // namespace suitebridge_json
#endif
