#pragma once

#include <chrono>
#include <iostream>
#include <ostream>
#include <cstdlib>
#include <functional>
#include <string>
#include <utility>

// Diagnose only: no request identifiers, credentials or payloads in logs.
inline void reportSlowBackendAgentPhase(
    const char* phase,
    std::chrono::steady_clock::time_point started,
    std::ostream& output = std::cerr)
{
    const auto elapsed = std::chrono::steady_clock::now() - started;
    static const bool trace = [] {
        const char* value = std::getenv("VDR_SUITE_CORE_PERF_TRACE");
        return value && value[0] == '1' && value[1] == '\0';
    }();
    if (trace) output << (std::string("CORE_PERF phase=agent.") + phase +
        " duration_us=" + std::to_string(std::chrono::duration_cast<
            std::chrono::microseconds>(elapsed).count()) + "\n");
    if (elapsed < std::chrono::seconds(1)) return;
    output << "BACKEND_AGENT_PHASE_SLOW phase=" << phase
           << " duration_ms="
           << std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count()
           << std::endl;
}

namespace vdrsuite::agent {

// Local monotonic durations only. No request data, identity or credentials.
// Normal operation reports only slow phases; full tracing is opt-in.
class BackendAgentPhaseTiming final {
public:
    using Clock = std::chrono::steady_clock;
    using Log = std::function<void(const std::string&)>;

    static bool traceEnabled() noexcept
    {
        static const bool enabled = [] {
            const char* value = std::getenv("VDR_SUITE_AGENT_PERF_TRACE");
            return value && value[0] == '1' && value[1] == '\0';
        }();
        return enabled;
    }

    static void report(const Log& log, const char* phase,
                       std::chrono::microseconds elapsed, bool trace) noexcept
    {
        if (!log || (!trace && elapsed < std::chrono::milliseconds(250))) return;
        try {
            log(std::string("AGENT_PERF phase=") + phase +
                " duration_us=" + std::to_string(elapsed.count()));
        } catch (...) {
            // Diagnostics must never change delivery or recovery semantics.
        }
    }

    BackendAgentPhaseTiming(const Log& log, const char* phase) noexcept
        : log_(log), phase_(phase), started_(Clock::now()) {}
    ~BackendAgentPhaseTiming() noexcept
    {
        report(log_, phase_, std::chrono::duration_cast<std::chrono::microseconds>(
            Clock::now() - started_), traceEnabled());
    }
    BackendAgentPhaseTiming(const BackendAgentPhaseTiming&) = delete;
    BackendAgentPhaseTiming& operator=(const BackendAgentPhaseTiming&) = delete;

private:
    const Log& log_;
    const char* phase_;
    Clock::time_point started_;
};

template <typename Action>
decltype(auto) measureBackendAgentPhase(const BackendAgentPhaseTiming::Log& log,
                                      const char* phase, Action&& action)
{
    BackendAgentPhaseTiming timing(log, phase);
    return std::forward<Action>(action)();
}

} // namespace vdrsuite::agent
