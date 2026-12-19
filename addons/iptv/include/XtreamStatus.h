// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "IptvCatalogRepository.h"
#include "XtreamProvider.h"
#include <chrono>
#include <map>
#include <mutex>
#include <tuple>

namespace vdrsuite::iptv {
// Runtime-only admin snapshots. Never retain provider text, locators or category names.
class XtreamStatus final {
    using Key=std::tuple<std::string,std::string,std::int64_t>;
    mutable std::mutex mutex_;
    std::map<Key,std::string> entries_;
    static Key key(const SourceMetadata& s) { return {s.backendId,s.sourceId,s.revision}; }
    static const char* state(XtreamAccount::State value) {
        using State=XtreamAccount::State;
        switch(value) {
        case State::Active: return "active";
        case State::Expired: return "expired";
        case State::Disabled: return "disabled";
        case State::Denied: return "denied";
        case State::Banned: return "banned";
        default: return "unknown";
        }
    }
    static std::string number(std::optional<std::uint64_t> n) {
        return n && *n<=9007199254740991ULL ? std::to_string(*n) : "null";
    }
public:
    void record(const SourceMetadata& source,const std::optional<XtreamAccount>& account) {
        using namespace std::chrono;
        const auto now=duration_cast<seconds>(system_clock::now().time_since_epoch()).count();
        std::string data=R"({"checkedAt":)"+std::to_string(now);
        if(account) {
            const auto& a=*account;
            data+=R"(,"state":")"+std::string(state(a.state))+R"(")"
                +R"(,"expiresAt":)"+number(a.expiresAt)
                +R"(,"activeConnections":)"+number(a.activeConnections)
                +R"(,"maxConnections":)"+number(a.maxConnections)
                +R"(,"ts":)"+(a.ts?"true":"false")+R"(,"hls":)"+(a.hls?"true":"false")
                +R"(,"categoryCount":)"+(a.liveCategories?std::to_string(a.liveCategories->size()):"null");
        } else data+=R"(,"state":"unavailable")";
        std::lock_guard<std::mutex> lock(mutex_);
        if(entries_.size()>=256 && !entries_.count(key(source)))entries_.erase(entries_.begin());
        entries_[key(source)]=data+"}";
    }
    std::string json(const SourceMetadata& source) const {
        std::lock_guard<std::mutex> lock(mutex_);
        auto found=entries_.find(key(source));
        return found==entries_.end()?"null":found->second;
    }
};
}
