#include "HttpListenerWakeup.h"
#include "RecordingCacheRefreshQueue.h"
#include "RecordingPresentationChangeQueue.h"

#include <atomic>
#include <cassert>
#include <chrono>
#include <thread>

namespace {
int waitForWake(const HttpListenerWakeup& wake, long microseconds)
{
    fd_set reads;
    FD_ZERO(&reads);
    const int maxFd = wake.includeIn(reads, -1);
    timeval timeout{microseconds / 1000000, microseconds % 1000000};
    const int ready = ::select(maxFd + 1, &reads, nullptr, nullptr, &timeout);
    if (ready > 0) wake.consumeIfReady(reads);
    return ready;
}

void testAtomicPresentationHintWakeup()
{
    HttpListenerWakeup wake;
    assert(wake.available());
    std::atomic<bool> pending{false};

    std::thread worker([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        wake.notifyPending(pending);
        wake.notifyPending(pending);
    });
    assert(waitForWake(wake, 1000000) == 1);
    worker.join();
    assert(waitForWake(wake, 0) == 0);
    assert(pending.exchange(false));

    wake.notifyPending(pending);
    assert(waitForWake(wake, 0) == 1);
    assert(pending.exchange(false));
    assert(waitForWake(wake, 0) == 0);

    std::vector<std::thread> producers;
    for (int i = 0; i < 8; ++i) {
        producers.emplace_back([&] { wake.notifyPending(pending); });
    }
    for (auto& producer : producers) producer.join();
    assert(waitForWake(wake, 0) == 1);
    assert(pending.exchange(false));
    assert(waitForWake(wake, 0) == 0);
}

void testPresentationWakeup()
{
    HttpListenerWakeup wake;
    assert(wake.available());
    int notifications = 0;
    RecordingPresentationChangeQueue queue([&] { ++notifications; wake.notify(); });
    queue.request("");
    assert(waitForWake(wake, 0) == 0);
    std::thread worker([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        queue.request("A", "native-1");
        queue.request("A", "native-2");
        queue.request("A", "native-1");
        queue.request("B", "native-3");
        queue.request("B");
        queue.request("B", "native-4");
    });
    const int ready = waitForWake(wake, 1000000);
    worker.join();
    assert(ready == 1);
    assert(notifications == 1);
    const auto changes = queue.takePendingChanges();
    assert(changes.size() == 2);
    assert(changes[0].backendId == "A");
    assert((changes[0].recordingNativeIds == std::vector<std::string>{"native-1", "native-2"}));
    assert(changes[1].backendId == "B");
    assert(changes[1].recordingNativeIds.empty());
    assert(waitForWake(wake, 0) == 0);
    queue.request("A", "native-3");
    assert(notifications == 2);
    assert(waitForWake(wake, 0) == 1);
    assert(queue.takePending() == std::set<std::string>{"A"});
    assert(waitForWake(wake, 0) == 0);
}
}

int main()
{
    testAtomicPresentationHintWakeup();
    testPresentationWakeup();
    HttpListenerWakeup wake;
    assert(wake.available());
    RecordingCacheRefreshQueue queue([&] { wake.notify(); });
    assert(waitForWake(wake, 0) == 0);
    queue.request("A");
    queue.failed("A");
    assert(waitForWake(wake, 0) == 0);

    // Worker completion is the only event; no HTTP socket or client request.
    std::thread worker([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        queue.completed("A");
    });
    const int ready = waitForWake(wake, 1000000);
    worker.join();
    assert(ready == 1);
    assert(queue.takeCompleted() == std::set<std::string>{"A"});
    assert(waitForWake(wake, 0) == 0);

    // Completion before select and coalesced duplicate/back-end events.
    queue.completed("A");
    queue.completed("A");
    queue.completed("B");
    assert(waitForWake(wake, 0) == 1);
    assert((queue.takeCompleted() == std::set<std::string>{"A", "B"}));
    assert(waitForWake(wake, 0) == 0);
    queue.completed("A");
    assert(waitForWake(wake, 0) == 1);
    assert(queue.takeCompleted() == std::set<std::string>{"A"});

    // Waking must not consume another ready descriptor or require accept().
    int fds[2];
    assert(::pipe(fds) == 0);
    const char one = 'x';
    assert(::write(fds[1], &one, 1) == 1);
    queue.completed("B");
    fd_set reads;
    FD_ZERO(&reads);
    FD_SET(fds[0], &reads);
    const int maxFd = wake.includeIn(reads, fds[0]);
    timeval timeout{};
    assert(::select(maxFd + 1, &reads, nullptr, nullptr, &timeout) == 2);
    wake.consumeIfReady(reads);
    assert(FD_ISSET(fds[0], &reads));
    assert(queue.takeCompleted() == std::set<std::string>{"B"});
    ::close(fds[0]);
    ::close(fds[1]);
    assert(waitForWake(wake, 0) == 0);
}
