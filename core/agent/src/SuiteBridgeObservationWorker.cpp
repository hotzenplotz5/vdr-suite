#include "SuiteBridgeObservationWorker.h"

#include <utility>

namespace vdrsuite::agent
{

SuiteBridgeObservationWorker::SuiteBridgeObservationWorker(
    ISuiteBridgeLocalTransport& transport,
    SuiteBridgeObservationConfig config,
    std::function<void()> onRecordingHintsChanged)
    : service_(transport, std::move(config)),
      onRecordingHintsChanged_(std::move(onRecordingHintsChanged)),
      publishedSnapshot_(service_.snapshot())
{
}

SuiteBridgeObservationWorker::~SuiteBridgeObservationWorker()
{
    stop();
}

void SuiteBridgeObservationWorker::start()
{
    std::lock_guard<std::mutex> lock(mutex_);

    if (thread_.joinable())
    {
        return;
    }

    stopRequested_ = false;
    hintPending_ = false;
    service_.start(SuiteBridgeObservationClock::now());
    publishedSnapshot_ = service_.snapshot();
    running_.store(true);
    thread_ = std::thread(
        &SuiteBridgeObservationWorker::runLoop,
        this);
}

void SuiteBridgeObservationWorker::stop()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);

        if (!thread_.joinable())
        {
            running_.store(false);
            return;
        }

        stopRequested_ = true;
        wakeCondition_.notify_all();
    }

    thread_.join();
}

void SuiteBridgeObservationWorker::requestRefresh()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!running_.load() || stopRequested_) return;
        hintPending_ = true;
    }
    wakeCondition_.notify_one();
}

bool SuiteBridgeObservationWorker::running() const
{
    return running_.load();
}

SuiteBridgeObservationSnapshot
SuiteBridgeObservationWorker::snapshot() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return publishedSnapshot_;
}

void SuiteBridgeObservationWorker::runLoop()
{
    while (true)
    {
        bool hinted = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);

            if (stopRequested_)
            {
                break;
            }
            hinted = std::exchange(hintPending_, false);
        }

        const SuiteBridgeObservationTimePoint now =
            SuiteBridgeObservationClock::now();

        if (hinted) service_.requestRefresh(now);
        service_.refresh(now);

        if (service_.attemptDue(now))
        {
            service_.attempt(now);
        }

        publishSnapshot();

        const SuiteBridgeObservationTimePoint afterAttempt =
            SuiteBridgeObservationClock::now();
        service_.refresh(afterAttempt);
        publishSnapshot();

        const auto nextWake = service_.nextWakeAt(afterAttempt);

        std::unique_lock<std::mutex> lock(mutex_);

        if (stopRequested_)
        {
            break;
        }

        if (nextWake)
        {
            wakeCondition_.wait_until(
                lock,
                *nextWake,
                [this]() {
                    return stopRequested_ || hintPending_;
                });
        }
        else
        {
            wakeCondition_.wait(
                lock,
                [this]() {
                    return stopRequested_ || hintPending_;
                });
        }
    }

    service_.stop(SuiteBridgeObservationClock::now());
    publishSnapshot();
    running_.store(false);
}

void SuiteBridgeObservationWorker::publishSnapshot()
{
    const SuiteBridgeObservationSnapshot current = service_.snapshot();
    bool changed;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        changed = current.recordingHintsDiffer(publishedSnapshot_);
        publishedSnapshot_ = current;
    }
    // Notification is only a hint; the Core owner reads the accepted snapshot.
    // Do not call it under the snapshot mutex.
    if (changed && onRecordingHintsChanged_) {
        try { onRecordingHintsChanged_(); }
        catch (...) { /* Regular Core polling remains the recovery path. */ }
    }
}

}