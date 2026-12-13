#pragma once

#include <algorithm>
#include <cctype>
#include <sstream>
#include <string>
#include <vector>

namespace vdrsuite::agent
{
// Schema 1 intentionally preserves the historic local-view behavior.
// Schema 2 is reserved for independent playback; never downgrade it.
enum class SuiteBridgeLiveOpenMode { LocalView, Independent };

inline bool suiteBridgeLiveOpenToken(const std::string& value, std::size_t maximum)
{
    return !value.empty() && value.size() <= maximum &&
        std::all_of(value.begin(), value.end(), [](unsigned char c) {
            return std::isalnum(c) != 0 || c == '-' || c == '_' ||
                c == '.' || c == ':';
        });
}

struct SuiteBridgeLiveOpenFields
{
    std::string leaseId;
    std::string channelId;
    std::string pluginInstanceEpoch;
    SuiteBridgeLiveOpenMode mode = SuiteBridgeLiveOpenMode::LocalView;
};

inline bool parseSuiteBridgeLiveOpen(const std::string& schema,
    const std::string& leaseId, std::istream& input, SuiteBridgeLiveOpenFields& fields)
{
    SuiteBridgeLiveOpenFields parsed;
    parsed.leaseId = leaseId;
    if (!(input >> parsed.channelId >> parsed.pluginInstanceEpoch) ||
        !suiteBridgeLiveOpenToken(leaseId, 64) ||
        !suiteBridgeLiveOpenToken(parsed.channelId, 96) ||
        !suiteBridgeLiveOpenToken(parsed.pluginInstanceEpoch, 128))
        return false;
    if (schema == "2") {
        std::string mode;
        if (!(input >> mode) || mode != "independent") return false;
        parsed.mode = SuiteBridgeLiveOpenMode::Independent;
    } else if (schema != "1") {
        return false;
    }
    std::string extra;
    if (input >> extra) return false;
    fields = parsed;
    return true;
}

// The existing local control frame uses newline-separated typed fields.
// Old receivers reject the fourth field rather than interpreting it as
// the three-field local-view request. Both routes use the same OPEN parser.
inline std::string suiteBridgeLiveOpenOptions(const std::vector<std::string>& fields)
{
    if (fields.size() != 3 &&
        (fields.size() != 4 || fields[3] != "independent"))
        return {};
    std::ostringstream option;
    option << (fields.size() == 3 ? "OPEN 1 " : "OPEN 2 ")
           << fields[0] << ' ' << fields[1] << ' ' << fields[2];
    if (fields.size() == 4) option << " independent";
    return option.str();
}

} // namespace vdrsuite::agent
