#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <mutex>
#include <set>
#include <string>

// Worker-owned deadlines. The existing worker mutex guards requested backends;
// a deadline is only installed for an unresolved read or an older provider.
class RecordingEditingReconciliationSchedule
{
public:
    void schedule(const std::string& backendId, std::int64_t deadline)
    {
        if (deadline <= 0) return;
        const auto inserted = deadlines_.emplace(backendId, deadline);
        if (!inserted.second && deadline < inserted.first->second)
            inserted.first->second = deadline;
    }

    std::set<std::string> take(std::set<std::string>& requested, std::int64_t now)
    {
        std::set<std::string> due;
        due.swap(requested);
        for (const auto& deadline : deadlines_)
            if (deadline.second <= now) due.insert(deadline.first);
        for (const auto& backendId : due) deadlines_.erase(backendId);
        return due;
    }

    std::int64_t nextDeadline() const
    {
        std::int64_t next = 0;
        for (const auto& deadline : deadlines_)
            if (!next || deadline.second < next) next = deadline.second;
        return next;
    }

    template<class Predicate>
    void wait(std::condition_variable& cv, std::unique_lock<std::mutex>& lock,
              Predicate ready) const
    {
        const auto deadline = nextDeadline();
        if (deadline == 0) cv.wait(lock, ready);
        else cv.wait_until(lock, std::chrono::system_clock::time_point(
            std::chrono::seconds(deadline)), ready);
    }

private:
    std::map<std::string, std::int64_t> deadlines_;
};
