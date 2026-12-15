#include "DaemonCacheRefreshExecutionGate.h"
#include "RecordingCacheRefreshQueue.h"
#include "RecordingInventoryCompleteness.h"
#include "RecordingPresentationChangeQueue.h"

#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <future>
#include <stdexcept>
#include <thread>

namespace {
void testDelayedImportReadback()
{
    using namespace std::chrono;
    const auto start = RecordingCacheRefreshQueue::Clock::now();
    RecordingCacheRefreshQueue queue;
    const std::vector<std::string> a{"A"};
    queue.requestImportReadback("A", "film", start);
    assert(queue.hasPending());
    assert(queue.takePending(start, true).empty());
    for (int offset : {1, 2, 5, 10, 20, 40}) {
        const auto due = start + seconds(offset);
        assert(queue.takePending(due - milliseconds(1)).empty());
        assert(queue.takePending(due, true).empty());
        assert(queue.takePending(due) == a);
        queue.completed("A"); // Good inventory, still missing this film.
        assert(queue.takePending(due).empty());
    }
    assert(!queue.hasPending());
    assert(queue.takePending(start + hours(1)).empty());

    queue.requestImportReadback("A", "first", start);
    queue.requestImportReadback("A", "second", start);
    queue.requestImportReadback("A", "second", start + seconds(9));
    assert(queue.takePending(start + seconds(1)) == a);
    queue.cancelImportReadback("A", "first");
    queue.completed("A");
    assert(queue.takePending(start + seconds(2)) == a);
    queue.request("A"); // An independent recording hint must survive.
    queue.cancelImportReadback("A", "second");
    assert(queue.takePending(start + seconds(2), true) == a);
    assert(!queue.hasPending());

    queue.requestImportReadback("A", "film", start);
    queue.requestImportReadback("B", "film", start);
    queue.cancelImportReadback("B", "film");
    assert(queue.takePending(start + seconds(1)) == a);
    queue.failed("A", start + seconds(1));
    assert(queue.takePending(start + seconds(5)).empty());
    assert(queue.takePending(start + seconds(6)) == a);
    queue.completed("A");
    assert(queue.takePending(start + seconds(30)) == a);
    assert(queue.takePending(start + seconds(31)).empty());
    queue.cancelImportReadback("A", "film");
    assert(queue.takePending(start + seconds(40)).empty());
}

void testPartialLocalInventoryRetainsExistingRecordings()
{
    namespace fs = std::filesystem;
    char temp[] = "/tmp/vdr-suite-recording-inventory-XXXXXX";
    assert(::mkdtemp(temp));
    const fs::path directory(temp);
    const auto root = directory / "video";
    const auto a = root / "Series" / "A.rec";
    const auto b = root / "Series" / "B.rec";
    const auto outside = directory / "Other.rec";
    fs::create_directories(a);
    fs::create_directories(b);
    fs::create_directories(outside);
    const std::set<std::string> previous{a.string(), b.string()};
    assert(recordingInventoryMissingExistingLocalPath(previous, {a.string()}, root));
    assert(recordingInventoryMissingExistingLocalPath(previous, {}, root));
    assert(!recordingInventoryMissingExistingLocalPath(previous, previous, root));
    // Same-size inventory can still omit a recording, so counts are insufficient.
    assert(recordingInventoryMissingExistingLocalPath(previous,
        {a.string(), (root / "New.rec").string()}, root));
    // No false positive for an actually removed/moved recording, or a foreign root.
    fs::rename(b, root / "Series" / "B.del");
    assert(!recordingInventoryMissingExistingLocalPath(previous, {a.string()}, root));
    assert(!recordingInventoryMissingExistingLocalPath({outside.string()}, {}, root));
    assert(!recordingInventoryMissingExistingLocalPath({"relative.rec"}, {}, {}));
    assert(recordingInventoryMissingExistingLocalPath({a.string()}, {}, {}));
    fs::remove_all(directory);
}

void testExternalReadDoesNotBlockAnotherCacheRefresh()
{
    auto lease = DaemonCacheRefreshExecutionGate::acquire();
    const int result = DaemonCacheRefreshExecutionGate::runOutsideLease(lease, [&] {
        assert(!lease.owns_lock());
        std::promise<void> epgFinished;
        auto finished = epgFinished.get_future();
        std::thread epg([&] {
            auto independent = DaemonCacheRefreshExecutionGate::acquire();
            epgFinished.set_value();
        });
        // The slow read remains in progress until independent work acquires
        // the SAME lease. No sleep-based assumption about scheduling.
        assert(finished.wait_for(std::chrono::seconds(5)) == std::future_status::ready);
        epg.join();
        return 17;
    });
    assert(result == 17 && lease.owns_lock());
    bool threw = false;
    try {
        DaemonCacheRefreshExecutionGate::runOutsideLease(lease, []() -> int {
            throw std::runtime_error("external read failure");
        });
    } catch (const std::runtime_error&) {
        threw = true;
    }
    assert(threw && lease.owns_lock());
}

void testIdleWaitWakesForDeferredWorkWithoutAcceleratingReadback()
{
    using Clock = RecordingCacheRefreshQueue::Clock;
    using namespace std::chrono;
    RecordingCacheRefreshQueue queue;
    std::atomic<bool> stop{false};
    assert(!queue.hasPending());
    std::thread producer([&] {
        std::this_thread::sleep_for(milliseconds(20));
        queue.request("native-readback", 2);
    });
    const auto deadline = Clock::now() + seconds(3);
    queue.waitUntil(deadline, stop, true);
    producer.join();
    assert(Clock::now() < deadline);
    assert(queue.hasPending());
    assert(queue.takePending(Clock::now(), true).empty());
    const auto before = Clock::now();
    queue.waitUntil(before + milliseconds(40), stop);
    assert(Clock::now() >= before + milliseconds(40));
    assert(queue.takePending() == std::vector<std::string>{"native-readback"});
    assert(queue.hasPending());
    assert(queue.takePending(Clock::now(), true).empty());
    assert(queue.takePending() == std::vector<std::string>{"native-readback"});
    assert(!queue.hasPending());

    const auto idleStart = Clock::now();
    queue.waitUntil(idleStart + milliseconds(40), stop, true);
    assert(Clock::now() >= idleStart + milliseconds(40));

    std::thread stopper([&] {
        std::this_thread::sleep_for(milliseconds(20));
        stop.store(true);
        queue.notifyStop();
    });
    const auto shutdownDeadline = Clock::now() + seconds(3);
    queue.waitUntil(shutdownDeadline, stop, true);
    stopper.join();
    assert(stop.load() && Clock::now() < shutdownDeadline);
}

void testImmediateSinglePassHints()
{
    using Clock = RecordingCacheRefreshQueue::Clock;
    using namespace std::chrono;
    RecordingCacheRefreshQueue queue;
    std::atomic<bool> stop{false};
    queue.request("multi", 3);
    queue.failed("failed");
    queue.request("failed");
    queue.request("fresh");
    queue.waitUntil(Clock::now() + seconds(1), stop);
    assert(queue.takePending(Clock::now(), true) ==
        std::vector<std::string>{"fresh"});
    assert(queue.takePending(Clock::now(), true).empty());
    assert(queue.takePending() == std::vector<std::string>{"multi"});
    assert(queue.takePending(Clock::now(), true).empty());
    queue.request("upgrade");
    queue.request("upgrade", 2);
    assert(queue.takePending(Clock::now(), true).empty());

    // A new hint arriving during an earlier read can wake the next pass.
    queue.request("fresh");
    assert(queue.takePending(Clock::now(), true) ==
        std::vector<std::string>{"fresh"});
    queue.request("failure-during-read");
    queue.failed("failure-during-read");
    assert(queue.takePending(Clock::now(), true).empty());

    const auto before = Clock::now();
    queue.waitUntil(before + milliseconds(30), stop);
    assert(Clock::now() - before >= milliseconds(25));

    std::thread producer([&] {
        std::this_thread::sleep_for(milliseconds(20));
        queue.request("async");
    });
    const auto deadline = Clock::now() + seconds(2);
    queue.waitUntil(deadline, stop);
    producer.join();
    assert(Clock::now() < deadline);
    assert(queue.takePending(Clock::now(), true) ==
        std::vector<std::string>{"async"});

    std::thread stopper([&] {
        std::this_thread::sleep_for(milliseconds(20));
        stop.store(true);
        queue.notifyStop();
    });
    const auto shutdownDeadline = Clock::now() + seconds(2);
    queue.waitUntil(shutdownDeadline, stop);
    stopper.join();
    assert(stop.load() && Clock::now() < shutdownDeadline);
}
}

int main()
{
    static_assert(RecordingCacheRefreshQueue::metadataRefreshInterval(true) ==
        std::chrono::seconds(10));
    static_assert(RecordingCacheRefreshQueue::metadataRefreshInterval(false) ==
        std::chrono::seconds(60));
    testDelayedImportReadback();
    testPartialLocalInventoryRetainsExistingRecordings();
    testExternalReadDoesNotBlockAnotherCacheRefresh();
    testImmediateSinglePassHints();
    testIdleWaitWakesForDeferredWorkWithoutAcceleratingReadback();
    RecordingCacheRefreshQueue queue;
    queue.request("A");
    queue.request("A");
    assert(queue.takePending() == std::vector<std::string>{"A"});
    assert(queue.takePending().empty());
    // A hint arriving while A is being read must survive for the next pass.
    std::thread incoming([&] { queue.request("A"); queue.request("B"); });
    incoming.join();
    queue.completed("A");
    assert(queue.takeCompleted() == std::set<std::string>{"A"});
    assert(queue.takeCompleted().empty());
    assert((queue.takePending() == std::vector<std::string>{"A", "B"}));
    queue.request("B", 3);
    queue.request("B"); // An ordinary hint must not erase action readback retries.
    for (int i = 0; i < 3; ++i)
        assert(queue.takePending() == std::vector<std::string>{"B"});
    assert(queue.takePending().empty());
    // External import: polling has consumed the native version, the sole
    // cache read times out. Recovery must not require another native change.
    using Clock = RecordingCacheRefreshQueue::Clock;
    const auto start = Clock::time_point{};
    RecordingCacheRefreshQueue recovery;
    recovery.request("A");
    assert(recovery.takePending(start) == std::vector<std::string>{"A"});
    recovery.failed("A", start);
    assert(recovery.takeCompleted().empty());
    assert(recovery.takePending(start + std::chrono::seconds(4)).empty());
    recovery.request("A"); // repeated SSE must not bypass the retry delay
    recovery.request("B");
    assert(recovery.takePending(start) == std::vector<std::string>{"B"});
    auto now = start + std::chrono::seconds(5);
    assert(recovery.takePending(now) == std::vector<std::string>{"A"});
    for (int delay : {10, 20, 40, 60, 60}) {
        recovery.failed("A", now);
        assert(recovery.takeCompleted().empty());
        assert(recovery.takePending(now + std::chrono::seconds(delay - 1)).empty());
        now += std::chrono::seconds(delay);
        assert(recovery.takePending(now) == std::vector<std::string>{"A"});
    }
    recovery.request("A"); // a new change during the successful retry survives
    recovery.completed("A");
    assert(recovery.takeCompleted() == std::set<std::string>{"A"});
    assert(recovery.takePending(now) == std::vector<std::string>{"A"});
    recovery.failed("A", now); // success resets the backoff
    assert(recovery.takePending(now + std::chrono::seconds(4)).empty());
    assert(recovery.takePending(now + std::chrono::seconds(5)) == std::vector<std::string>{"A"});
    recovery.completed("A");
    assert(recovery.takePending(now + std::chrono::hours(1)).empty());
    recovery.failed("", now);
    assert(recovery.takePending(now + std::chrono::hours(1)).empty());

    queue.request("");
    queue.request("A", 0);
    assert(queue.takePending().empty());

    RecordingPresentationChangeQueue presentation;
    presentation.request("A");
    presentation.request("A");
    std::thread presentationIncoming([&] {
        presentation.request("B");
        presentation.request("A");
    });
    presentationIncoming.join();
    assert(presentation.takePending() ==
        (std::set<std::string>{"A", "B"}));
    assert(presentation.takePending().empty());
    presentation.request("");
    assert(presentation.takePending().empty());
    presentation.request("A", "native-1");
    presentation.request("A", "native-2");
    presentation.request("A", "native-1");
    presentation.request("B");
    const auto scoped = presentation.takePendingChanges();
    assert(scoped.size() == 2);
    assert(scoped[0].backendId == "A");
    assert((scoped[0].recordingNativeIds ==
        std::vector<std::string>{"native-1", "native-2"}));
    assert(scoped[1].backendId == "B");
    assert(scoped[1].recordingNativeIds.empty());
    presentation.request("A", "native-1");
    presentation.request("A");
    presentation.request("A", "native-2");
    const auto broad = presentation.takePendingChanges();
    assert(broad.size() == 1);
    assert(broad[0].recordingNativeIds.empty());
}
