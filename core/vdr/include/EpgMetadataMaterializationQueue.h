#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

struct EpgMetadataMaterializationRequest
{
    std::string backendId;
    std::string channelId;
    std::string eventId;
    std::string key;
};

enum class EpgMetadataMaterializationOutcome
{
    Success,
    NotFound,
    TransportFailure
};

class EpgMetadataMaterializationQueue
{
public:
    using Clock = std::chrono::steady_clock;

    static EpgMetadataMaterializationQueue& instance()
    {
        static EpgMetadataMaterializationQueue queue;
        return queue;
    }

    bool request(
        const std::string& backendId,
        const std::string& channelId,
        const std::string& eventId,
        std::string* status = nullptr)
    {
        if (status) *status = "unavailable";
        if (channelId.empty() || eventId.empty()) return false;

        const std::string normalizedBackendId =
            backendId.empty() ? "default" : backendId;
        const std::string key = makeKey(
            normalizedBackendId,
            channelId,
            eventId);
        const auto now = Clock::now();

        std::lock_guard<std::mutex> lock(mutex_);

        const auto suppressed = suppressedUntilByKey_.find(key);
        if (suppressed != suppressedUntilByKey_.end())
        {
            if (suppressed->second.first > now) {
                if (status) *status = suppressed->second.second ==
                    EpgMetadataMaterializationOutcome::NotFound
                    ? "not-found" : "transport-failure";
                return false;
            }
            suppressedUntilByKey_.erase(suppressed);
        }

        if (pendingKeys_.find(key) != pendingKeys_.end()) {
            if (status) *status = "pending";
            return false;
        }
        if (requests_.size() >= MaximumPendingRequests) return false;

        EpgMetadataMaterializationRequest request;
        request.backendId = normalizedBackendId;
        request.channelId = channelId;
        request.eventId = eventId;
        request.key = key;

        pendingKeys_.insert(key);
        requests_.push_back(std::move(request));
        if (status) *status = "pending";
        changed_.notify_one();
        return true;
    }

    // A queued request may wake the existing worker before its maintenance
    // tick, but a burst still observes the established inter-batch delay.
    void waitUntil(Clock::time_point maintenanceDeadline,
                   Clock::time_point demandNotBefore,
                   const std::atomic<bool>& stop,
                   const std::atomic<bool>* dirty = nullptr,
                   Clock::time_point dirtyDeadline = Clock::time_point::max())
    {
        std::unique_lock<std::mutex> lock(mutex_);
        while (!stop.load())
        {
            const auto now = Clock::now();
            if (now >= maintenanceDeadline || !storedBackends_.empty() ||
                (dirty && dirty->load() && now >= dirtyDeadline) ||
                (!requests_.empty() && now >= demandNotBefore)) return;
            auto deadline = requests_.empty()
                ? maintenanceDeadline : std::min(maintenanceDeadline, demandNotBefore);
            if (dirty && dirty->load()) deadline = std::min(deadline, dirtyDeadline);
            if (deadline == Clock::time_point::max()) changed_.wait(lock);
            else changed_.wait_until(lock, deadline);
        }
    }

    void notifyCacheStored(const std::string& backendId)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        storedBackends_.insert(backendId);
        changed_.notify_one();
    }

    std::set<std::string> takeStoredBackends()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        std::set<std::string> result;
        result.swap(storedBackends_);
        return result;
    }

    void notifyDirty()
    {
        // Pair the existing dirty flag with the predicate-to-wait transition.
        std::lock_guard<std::mutex> lock(mutex_);
        changed_.notify_one();
    }

    bool waitForStop(std::chrono::seconds delay, const std::atomic<bool>& stop)
    {
        std::unique_lock<std::mutex> lock(mutex_);
        return changed_.wait_for(lock, delay, [&] { return stop.load(); });
    }

    void notifyStop()
    {
        // Pair the owner's stop flag with the predicate-to-wait transition.
        std::lock_guard<std::mutex> lock(mutex_);
        changed_.notify_all();
    }

    bool hasQueuedRequests() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return !requests_.empty();
    }

    std::vector<EpgMetadataMaterializationRequest> take(int maximumRequests)
    {
        const int boundedMaximum = std::max(1, std::min(maximumRequests, 16));
        std::vector<EpgMetadataMaterializationRequest> result;

        std::lock_guard<std::mutex> lock(mutex_);
        while (!requests_.empty() &&
               static_cast<int>(result.size()) < boundedMaximum)
        {
            result.push_back(std::move(requests_.front()));
            requests_.pop_front();
        }
        return result;
    }

    void complete(
        const EpgMetadataMaterializationRequest& request,
        EpgMetadataMaterializationOutcome outcome)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto& key = request.key;
        if (pendingKeys_.erase(key) == 0) return;
        completedBackends_.insert(request.backendId);

        if (outcome == EpgMetadataMaterializationOutcome::Success)
        {
            suppressedUntilByKey_.erase(key);
            return;
        }

        suppressedUntilByKey_[key] = {Clock::now() + (
            outcome == EpgMetadataMaterializationOutcome::NotFound
                ? MetadataNotFoundBackoff
                : MetadataTransportBackoff), outcome};
    }

    std::set<std::string> takeCompletedBackends()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        std::set<std::string> result;
        result.swap(completedBackends_);
        return result;
    }

    std::size_t pendingCount() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return pendingKeys_.size();
    }

    void reset()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        requests_.clear();
        pendingKeys_.clear();
        completedBackends_.clear();
        storedBackends_.clear();
        suppressedUntilByKey_.clear();
    }

private:
    static constexpr std::size_t MaximumPendingRequests = 128;
    static constexpr auto MetadataNotFoundBackoff = std::chrono::minutes(5);
    static constexpr auto MetadataTransportBackoff = std::chrono::seconds(30);

    static std::string makeKey(
        const std::string& backendId,
        const std::string& channelId,
        const std::string& eventId)
    {
        return backendId + '\x1f' + channelId + '\x1f' + eventId;
    }

    EpgMetadataMaterializationQueue() = default;

    mutable std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<EpgMetadataMaterializationRequest> requests_;
    std::set<std::string> pendingKeys_;
    std::set<std::string> completedBackends_;
    std::set<std::string> storedBackends_;
    std::map<std::string, std::pair<Clock::time_point,
        EpgMetadataMaterializationOutcome>> suppressedUntilByKey_;
};
