#pragma once

#include <cstddef>
#include <functional>
#include <string>

namespace vdrsuite::agent {

// A single fixed, payload-free SSE hint. Arbitrary chunk boundaries and
// keepalive comments never create a second command authority.
class BackendAgentCommandHintParser
{
public:
    bool feed(const char* data, std::size_t size, const std::function<void()>& onHint)
    {
        for (std::size_t i = 0; i < size; ++i) {
            if (data[i] == '\r') continue;
            if (pending_.size() >= 4096) return false;
            pending_.push_back(data[i]);
            const auto n = pending_.size();
            if (n < 2 || pending_[n-2] != '\n' || pending_[n-1] != '\n') continue;
            if (pending_ == "event: command-ready\ndata: {}\n\n") onHint();
            pending_.clear();
        }
        return true;
    }
private:
    std::string pending_;
};

} // namespace vdrsuite::agent
