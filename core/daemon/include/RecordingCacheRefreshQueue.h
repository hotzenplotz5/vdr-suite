#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

// Hints are coalesced per backend. Taking work never consumes hints arriving
// during the provider read. Only successful cache writes become feed work.
class RecordingCacheRefreshQueue
{
public:
    using Clock = std::chrono::steady_clock;

    // Keep eight-item batches bounded by the enrichment service; drain an
    // actionable backlog more often without accelerating idle maintenance.
    static constexpr std::chrono::seconds metadataRefreshInterval(bool backlog)
    {
        return std::chrono::seconds(backlog ? 10 : 60);
    }

    explicit RecordingCacheRefreshQueue(std::function<void()> onCompleted = {})
        : onCompleted_(std::move(onCompleted)) {}

    void request(const std::string& backendId, int attempts = 1)
    {
        if (backendId.empty() || attempts < 1) return;
        bool wake = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            auto [it, inserted] = pending_.try_emplace(backendId, attempts);
            it->second = std::max(it->second, attempts);
            wake = inserted; // Also wake an idle worker for new deferred work.
            // Only fresh single-pass hints bypass the periodic maintenance
            // wait. Multi-pass readback and failure retry cadence stay intact.
            if (it->second != 1) immediate_.erase(backendId);
            else if (inserted && retries_.count(backendId) == 0)
                immediate_.insert(backendId);
        }
        if (wake) changed_.notify_one();
    }

    // A successful inventory can still predate VDR discovering the new .rec.
    // Keep absolute deadlines per operation so batches share provider reads
    // without one confirmation cancelling another film's remaining checks.
    void requestImportReadback(const std::string& backendId, const std::string& operationId,
                               Clock::time_point now = Clock::now())
    {
        if (backendId.empty() || operationId.empty()) return;
        std::lock_guard<std::mutex> lock(mutex_);
        if (imports_.try_emplace({backendId, operationId}, ImportReadback{now, 0}).second)
            changed_.notify_one();
    }

    void cancelImportReadback(const std::string& backendId, const std::string& operationId)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        imports_.erase({backendId, operationId});
    }

    bool hasPending()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return !pending_.empty() || !imports_.empty();
    }

    void waitUntil(Clock::time_point deadline, const std::atomic<bool>& stop,
                   bool wakeOnDeferred = false)
    {
        std::unique_lock<std::mutex> lock(mutex_);
        changed_.wait_until(lock, deadline, [&] {
            return stop.load() || !immediate_.empty() ||
                (wakeOnDeferred && (!pending_.empty() || !imports_.empty()));
        });
    }

    void notifyStop()
    {
        // Synchronize with the predicate-to-wait transition; the owner sets
        // the existing stop flag before notifying and joining the worker.
        std::lock_guard<std::mutex> lock(mutex_);
        changed_.notify_all();
    }

    std::vector<std::string> takePending(Clock::time_point now = Clock::now(),
                                         bool immediateOnly = false)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!immediateOnly) {
            // Collapse missed deadlines into one pass after a slow provider
            // read. Existing failure backoff still governs the actual fetch.
            static constexpr int offsets[] = {1, 2, 5, 10, 20, 40};
            for (auto it = imports_.begin(); it != imports_.end();) {
                auto& plan = it->second;
                while (plan.next < std::size(offsets) &&
                       now >= plan.start + std::chrono::seconds(offsets[plan.next])) {
                    pending_.try_emplace(it->first.first, 1);
                    ++plan.next;
                }
                if (plan.next == std::size(offsets)) it = imports_.erase(it);
                else ++it;
            }
        }
        std::vector<std::string> result;
        for (auto it = pending_.begin(); it != pending_.end();) {
            if (immediateOnly && !immediate_.count(it->first)) {
                ++it;
                continue;
            }
            const auto retry = retries_.find(it->first);
            if (retry != retries_.end() && now < retry->second.due) {
                ++it;
                continue;
            }
            result.push_back(it->first);
            immediate_.erase(it->first);
            if (--it->second == 0) it = pending_.erase(it);
            else ++it;
        }
        return result;
    }

    // A failed read/write is still outstanding work, even if the provider
    // change counter has already been acknowledged by the polling snapshot.
    // Retry reads only, with bounded frequency and one entry per backend.
    void failed(const std::string& backendId, Clock::time_point now = Clock::now())
    {
        if (backendId.empty()) return;
        std::lock_guard<std::mutex> lock(mutex_);
        immediate_.erase(backendId);
        auto& retry = retries_[backendId];
        retry.delaySeconds = retry.delaySeconds == 0
            ? 5 : std::min(60, retry.delaySeconds * 2);
        retry.due = now + std::chrono::seconds(retry.delaySeconds);
        pending_[backendId] = std::max(pending_[backendId], 1);
        changed_.notify_one();
    }

    void completed(const std::string& backendId)
    {
        bool inserted;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            retries_.erase(backendId);
            inserted = completed_.insert(backendId).second;
        }
        // Publish from the lifecycle owner, never from this worker callback.
        if (inserted && onCompleted_) onCompleted_();
    }

    std::set<std::string> takeCompleted()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        std::set<std::string> result;
        result.swap(completed_);
        return result;
    }

private:
    struct ImportReadback {
        Clock::time_point start;
        std::size_t next;
    };
    std::map<std::pair<std::string, std::string>, ImportReadback> imports_;
    struct Retry {
        int delaySeconds = 0;
        Clock::time_point due;
    };
    const std::function<void()> onCompleted_;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::set<std::string> immediate_;
    std::map<std::string, Retry> retries_;
    std::map<std::string, int> pending_;
    std::set<std::string> completed_;
};
