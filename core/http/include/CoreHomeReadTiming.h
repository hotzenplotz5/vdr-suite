#pragma once

#include <chrono>
#include <map>
#include <string>
#include <string_view>

// Fixed route categories and numeric timings only. Never emit target IDs,
// queries, credentials or response bodies. This does not admit a request.
namespace vdrsuite::http {
using HomePerfClock = std::chrono::steady_clock;
inline const char* homeReadRoute(std::string_view method, std::string_view target)
{
    if (method != "GET") return nullptr;
    const auto path = target.substr(0, target.find('?'));
    if (path.rfind("/api/v1/", 0) != 0) return nullptr;
    if (path.rfind("/api/v1/recording-playback-sessions/", 0) == 0)
        return "recording_history";
    if (path.rfind("/api/v1/genres/recordings", 0) == 0) return "genre_recordings";
    if (path.rfind("/api/v1/genres", 0) == 0) return "genres";
    if (path.rfind("/api/v1/recordings/", 0) == 0)
        return path.find("/artwork") != std::string_view::npos
            ? "recording_artwork" : "recording_detail";
    if (path == "/api/v1/recordings") return "recording_list";
    return "other_api";
}
inline long long homePerfUs(HomePerfClock::time_point from, HomePerfClock::time_point to)
{
    return std::chrono::duration_cast<std::chrono::microseconds>(to - from).count();
}
inline void appendHomeTiming(std::map<std::string,std::string>& headers,
                             const char* metric, long long microseconds)
{
    auto& timing = headers["Server-Timing"];
    if (!timing.empty()) timing += ", ";
    timing += std::string(metric) + ";dur=" +
        std::to_string(static_cast<double>(microseconds) / 1000.0);
}
} // namespace vdrsuite::http
