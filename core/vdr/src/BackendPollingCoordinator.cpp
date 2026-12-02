#include "BackendPollingCoordinator.h"

#include <condition_variable>
#include <exception>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

struct BackendPollingCoordinator::Entry
{
    struct Job {
        PollingService::PollRequest request;
        std::string generation;
        std::function<void()> wake;
    };
    struct Completion {
        PollingService::PollRequest request;
        std::string generation;
        std::optional<PollingService::PollObservation> observation;
        std::string error;
    };

    Entry(std::string id, PollingService& service)
        : backendId(std::move(id)), pollingService(service) {}

    const std::string backendId;
    PollingService& pollingService;
    // busy belongs only to the serial caller; worker communicates via slots.
    bool busy = false;
    std::optional<std::string> lastScheduledGeneration;
    bool refreshAfterGenerationChange = false;
    bool stopping = false;
    std::mutex mutex;
    std::condition_variable changed;
    std::optional<Job> pending;
    std::optional<Completion> completed;
    std::thread worker;

    void run()
    {
        for (;;) {
            Job job;
            {
                std::unique_lock<std::mutex> lock(mutex);
                changed.wait(lock, [this] { return stopping || pending.has_value(); });
                if (stopping) return;
                job = std::move(*pending);
                pending.reset();
            }

            Completion result;
            result.request = job.request;
            result.generation = std::move(job.generation);
            try {
                result.observation = pollingService.collectPoll(job.request);
            } catch (const std::exception& error) {
                result.error = error.what();
            } catch (...) {
                result.error = "unknown provider acquisition failure";
            }

            {
                std::lock_guard<std::mutex> lock(mutex);
                if (stopping) return;
                completed = std::move(result);
            }
            // Publish the slot BEFORE the wake, with no Core state access.
            // A missed optional wake can still be recovered by the existing tick.
            if (job.wake) {
                try { job.wake(); } catch (...) {}
            }
        }
    }

    void stop()
    {
        {
            std::lock_guard<std::mutex> lock(mutex);
            stopping = true;
            pending.reset();
        }
        changed.notify_all();
        if (worker.joinable()) worker.join();
        completed.reset();
        busy = false;
    }

    ~Entry() { stop(); }
};

BackendPollingCoordinator::BackendPollingCoordinator() = default;
BackendPollingCoordinator::~BackendPollingCoordinator() { stop(); }

void BackendPollingCoordinator::addPollingService(
    const std::string& backendId,
    PollingService& pollingService)
{
    entries_.push_back(std::make_unique<Entry>(backendId, pollingService));
}

void BackendPollingCoordinator::pollAll()
{
    for (auto& entry : entries_) {
        if (!entry->busy) entry->pollingService.poll();
    }
}

void BackendPollingCoordinator::requestAll(
    const GenerationStamp& generation, std::function<void()> wake)
{
    for (auto& entry : entries_) {
        if (entry->busy) continue;
        auto request = entry->pollingService.beginPoll();
        try {
            auto stamp = generation(entry->backendId);
            if (entry->lastScheduledGeneration &&
                *entry->lastScheduledGeneration != stamp)
                entry->refreshAfterGenerationChange = true;
            entry->lastScheduledGeneration = stamp;
            request.refreshAfterGenerationChange = entry->refreshAfterGenerationChange;
            Entry::Job job{request, std::move(stamp), wake};
            {
                std::lock_guard<std::mutex> lock(entry->mutex);
                if (!entry->worker.joinable()) {
                    entry->stopping = false;
                    entry->worker = std::thread([slot = entry.get()] { slot->run(); });
                }
                entry->pending = std::move(job);
                entry->busy = true;
            }
            entry->changed.notify_one();
        } catch (const std::exception& error) {
            entry->pollingService.failPoll(request, error.what());
        }
    }
}

std::vector<std::string> BackendPollingCoordinator::publishCompleted(
    const GenerationStamp& generation)
{
    std::vector<std::string> published;
    for (auto& entry : entries_) {
        if (!entry->busy) continue;
        std::optional<Entry::Completion> result;
        {
            std::lock_guard<std::mutex> lock(entry->mutex);
            if (!entry->completed) continue;
            result = std::move(entry->completed);
            entry->completed.reset();
            entry->busy = false;
        }
        try {
            if (result->generation != generation(entry->backendId)) {
                entry->refreshAfterGenerationChange = true;
                entry->pollingService.failPoll(result->request, "backend generation changed");
            } else if (!result->observation) {
                entry->pollingService.failPoll(result->request, result->error);
            } else if (entry->pollingService.publishPoll(std::move(*result->observation))) {
                entry->refreshAfterGenerationChange = false;
                published.push_back(entry->backendId);
            }
        } catch (const std::exception& error) {
            entry->pollingService.failPoll(result->request, error.what());
        }
    }
    return published;
}

void BackendPollingCoordinator::stop()
{
    for (auto& entry : entries_) entry->stop();
}

int BackendPollingCoordinator::backendCount() const
{
    return static_cast<int>(entries_.size());
}
