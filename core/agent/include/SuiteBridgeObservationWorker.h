#pragma once

#include "ISuiteBridgeLocalTransport.h"
#include "SuiteBridgeObservationService.h"

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

namespace vdrsuite::agent
{

class SuiteBridgeObservationWorker
{
public:
    explicit SuiteBridgeObservationWorker(
        ISuiteBridgeLocalTransport& transport,
        SuiteBridgeObservationConfig config = {},
        std::function<void()> onRecordingHintsChanged = {});

    ~SuiteBridgeObservationWorker();

    void start();
    void stop();
    void requestRefresh();

    bool running() const;
    SuiteBridgeObservationSnapshot snapshot() const;

private:
    void runLoop();
    void publishSnapshot();

    SuiteBridgeObservationService service_;
    const std::function<void()> onRecordingHintsChanged_;

    mutable std::mutex mutex_;
    std::condition_variable wakeCondition_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    bool stopRequested_ = false;
    bool hintPending_ = false;
    SuiteBridgeObservationSnapshot publishedSnapshot_;
};

}