#include "BackendPollingCoordinator.h"

#include <array>
#include <condition_variable>
#include <exception>
#include <deque>
#include <iostream>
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

    struct ReadbackJob {
        std::string generation;
        ReadbackAcquisition acquire;
        std::function<void()> wake;
    };
    struct ReadbackResult {
        std::string generation;
        ReadbackPublication publish;
        std::string error;
    };

    Entry(std::string id, PollingService& service)
        : backendId(std::move(id)), pollingService(service) {}

    const std::string backendId;
    PollingService& pollingService;
    // busy belongs only to the serial caller; worker communicates via slots.
    bool busy = false;
    bool readbackBusy = false;
    std::size_t nextReadbackLane = 0;
    std::array<std::string, 3> readbackCursors;
    std::optional<std::string> lastScheduledGeneration;
    bool refreshAfterGenerationChange = false;
    bool stopping = false;
    std::mutex mutex;
    std::condition_variable changed;
    std::optional<Job> pending;
    std::optional<Completion> completed;
    std::optional<ReadbackJob> pendingReadback;
    std::optional<ReadbackResult> completedReadback;
    struct ForegroundJob {
        std::function<void()> read;
        std::function<void()> wake;
    };
    std::deque<ForegroundJob> foreground;
    std::thread worker;

    // Called with mutex held; there is one thread per backend, not one
    // additional thread per kind of provider read.
    void ensureWorker()
    {
        if (!worker.joinable()) {
            stopping = false;
            worker = std::thread([this] { run(); });
        }
    }

    static void signal(const std::function<void()>& wake)
    {
        if (wake) {
            try { wake(); } catch (...) {}
        }
    }

    void run()
    {
        bool preferReadback = true;
        bool preferForeground = true;
        for (;;) {
            Job job;
            std::optional<ReadbackJob> readback;
            std::optional<ForegroundJob> clientRead;
            {
                std::unique_lock<std::mutex> lock(mutex);
                changed.wait(lock, [this] {
                    return stopping || pending.has_value() || pendingReadback.has_value() || !foreground.empty();
                });
                if (stopping) return;
                // Alternate when both slots are ready; neither slow native
                // readback nor repeated snapshot hints can starve the other.
                if (!foreground.empty() && (preferForeground || (!pending && !pendingReadback))) {
                    clientRead = std::move(foreground.front());
                    foreground.pop_front();
                    preferForeground = false;
                } else if (pendingReadback && (!pending || preferReadback)) {
                    preferForeground = true;
                    readback = std::move(pendingReadback);
                    pendingReadback.reset();
                    preferReadback = false;
                } else {
                    preferForeground = true;
                    job = std::move(*pending);
                    pending.reset();
                    preferReadback = true;
                }
            }

            if (clientRead) {
                try { clientRead->read(); } catch (...) {
                    // A client task owns its result; never kill the worker.
                }
                signal(clientRead->wake);
                continue;
            }

            if (readback) {
                ReadbackResult result;
                result.generation = std::move(readback->generation);
                try {
                    result.publish = readback->acquire();
                } catch (const std::exception& error) {
                    result.error = error.what();
                } catch (...) {
                    result.error = "unknown readback acquisition failure";
                }
                {
                    std::lock_guard<std::mutex> lock(mutex);
                    if (stopping) return;
                    completedReadback = std::move(result);
                }
                signal(readback->wake);
                continue;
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
            signal(job.wake);
        }
    }

    void stop()
    {
        {
            std::lock_guard<std::mutex> lock(mutex);
            stopping = true;
            pending.reset();
            pendingReadback.reset();
            foreground.clear();
        }
        changed.notify_all();
        if (worker.joinable()) worker.join();
        completed.reset();
        completedReadback.reset();
        busy = false;
        readbackBusy = false;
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
        if (!entry->busy && !entry->readbackBusy) entry->pollingService.poll();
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
            if (!stamp) continue;
            if (entry->lastScheduledGeneration &&
                *entry->lastScheduledGeneration != *stamp)
                entry->refreshAfterGenerationChange = true;
            entry->lastScheduledGeneration = *stamp;
            request.refreshAfterGenerationChange = entry->refreshAfterGenerationChange;
            Entry::Job job{request, std::move(*stamp), wake};
            {
                std::lock_guard<std::mutex> lock(entry->mutex);
                entry->ensureWorker();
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
            const auto stamp = generation(entry->backendId);
            if (!stamp) {
                // Keep the bounded completion for the next owner tick.
                std::lock_guard<std::mutex> lock(entry->mutex);
                entry->completed = std::move(result);
                entry->busy = true;
                continue;
            }
            if (result->generation != *stamp) {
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

bool BackendPollingCoordinator::requestReadback(
    const std::string& backendId, std::string generation,
    ReadbackAcquisition acquire, std::function<void()> wake)
{
    if (!acquire) return false;
    for (auto& entry : entries_) {
        if (entry->backendId != backendId) continue;
        if (entry->readbackBusy) return false;
        try {
            {
                std::lock_guard<std::mutex> lock(entry->mutex);
                entry->ensureWorker();
                entry->pendingReadback = Entry::ReadbackJob{
                    std::move(generation), std::move(acquire), std::move(wake)};
                entry->readbackBusy = true;
            }
            entry->changed.notify_one();
            return true;
        } catch (const std::exception& error) {
            std::cerr << "Provider readback scheduling failed for backend "
                      << backendId << ": " << error.what() << std::endl;
            return false;
        }
    }
    return false;
}

void BackendPollingCoordinator::requestReadbacks(
    std::vector<ReadbackCandidate> candidates, std::function<void()> wake)
{
    for (auto& entry : entries_) {
        if (entry->readbackBusy) continue;
        constexpr std::size_t laneCount = 3;
        for (std::size_t offset = 0; offset < laneCount; ++offset) {
            const auto lane = (entry->nextReadbackLane + offset) % laneCount;
            const auto& cursor = entry->readbackCursors[lane];
            ReadbackCandidate* first = nullptr;
            ReadbackCandidate* next = nullptr;
            for (auto& candidate : candidates) {
                if (candidate.backendId != entry->backendId ||
                    static_cast<std::size_t>(candidate.lane) != lane ||
                    !candidate.acquire)
                    continue;
                if (!first || candidate.key < first->key) first = &candidate;
                if (candidate.key > cursor && (!next || candidate.key < next->key))
                    next = &candidate;
            }
            auto* selected = next ? next : first;
            if (!selected) continue;
            if (requestReadback(entry->backendId, std::move(selected->generation),
                    std::move(selected->acquire), wake)) {
                entry->readbackCursors[lane] = std::move(selected->key);
                entry->nextReadbackLane = (lane + 1) % laneCount;
            }
            break;
        }
    }
}

void BackendPollingCoordinator::publishCompletedReadbacks(
    const GenerationStamp& generation)
{
    for (auto& entry : entries_) {
        if (!entry->readbackBusy) continue;
        std::optional<Entry::ReadbackResult> result;
        {
            std::lock_guard<std::mutex> lock(entry->mutex);
            if (!entry->completedReadback) continue;
            result = std::move(entry->completedReadback);
            entry->completedReadback.reset();
            entry->readbackBusy = false;
        }
        try {
            const auto stamp = generation(entry->backendId);
            if (!stamp) {
                std::lock_guard<std::mutex> lock(entry->mutex);
                entry->completedReadback = std::move(result);
                entry->readbackBusy = true;
                continue;
            }
            if (result->generation != *stamp) continue;
            if (result->publish) result->publish();
            else if (!result->error.empty())
                std::cerr << "Provider readback unavailable for backend "
                          << entry->backendId << ": " << result->error << std::endl;
        } catch (const std::exception& error) {
            std::cerr << "Provider readback publication failed for backend "
                      << entry->backendId << ": " << error.what() << std::endl;
        } catch (...) {
            std::cerr << "Provider readback publication failed for backend "
                      << entry->backendId << std::endl;
        }
    }
}

bool BackendPollingCoordinator::requestForegroundRead(
    const std::string& backendId, std::function<void()> read,
    std::function<void()> wake)
{
    if (!read) return false;
    for (auto& entry : entries_) {
        if (entry->backendId != backendId) continue;
        try {
            {
                std::lock_guard<std::mutex> lock(entry->mutex);
                // Bounded pending capacity; caller retains synchronous behavior
                // if unavailable. No request rejection or new worker.
                if (entry->foreground.size() >= 4) return false;
                entry->ensureWorker();
                entry->foreground.push_back({std::move(read), std::move(wake)});
            }
            entry->changed.notify_one();
            return true;
        } catch (const std::exception&) {
            return false;
        }
    }
    return false;
}

void BackendPollingCoordinator::stop()
{
    for (auto& entry : entries_) entry->stop();
}

int BackendPollingCoordinator::backendCount() const
{
    return static_cast<int>(entries_.size());
}
