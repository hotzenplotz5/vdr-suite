#include "BackendPollingCoordinator.h"
#include "IVdrAdapter.h"
#include "SnapshotCache.h"
#include "SnapshotCacheService.h"
#include "VdrService.h"
#include "VdrSnapshotBuilder.h"

#include <cassert>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <iostream>
#include <vector>

struct ProviderGate {
    std::mutex mutex;
    std::condition_variable changed;
    bool entered = false;
    bool released = false;

    void hold()
    {
        std::unique_lock<std::mutex> lock(mutex);
        entered = true;
        changed.notify_all();
        changed.wait(lock, [this] { return released; });
    }

    void waitEntered()
    {
        std::unique_lock<std::mutex> lock(mutex);
        assert(changed.wait_for(lock, std::chrono::seconds(5), [this] { return entered; }));
    }

    void release()
    {
        std::lock_guard<std::mutex> lock(mutex);
        released = true;
        changed.notify_all();
    }
};

class CountingVdrAdapter : public IVdrAdapter
{
public:
    mutable int statusReadCount = 0;
    ProviderGate* gate = nullptr;

    VdrStatus getStatus() const override
    {
        ++statusReadCount;

        VdrStatus status;
        status.enabled = true;
        status.mode = "test";
        status.state = "connected";
        return status;
    }

    std::vector<VdrEvent> getEvents() const override
    {
        return {};
    }

    std::vector<VdrEvent> getEvents(const VdrEventQuery& query) const override
    {
        (void)query;
        return {};
    }

    std::vector<VdrChannel> getChannels() const override
    {
        return {};
    }

    std::vector<VdrTimer> getTimers() const override
    {
        return {};
    }

    std::vector<VdrRecording> getRecordings() const override
    {
        return {};
    }

    VdrChangeState getChangeState() const override
    {
        if (gate) gate->hold();
        return {};
    }
};

static void test_coordinator_tracks_backend_count()
{
    BackendPollingCoordinator coordinator;

    CountingVdrAdapter firstAdapter;
    CountingVdrAdapter secondAdapter;

    VdrService firstService(firstAdapter);
    VdrService secondService(secondAdapter);

    VdrSnapshotBuilder firstBuilder(
        firstService,
        "home-vdr",
        nullptr,
        nullptr);

    VdrSnapshotBuilder secondBuilder(
        secondService,
        "parents-vdr",
        nullptr,
        nullptr);

    SnapshotCache cache;
    SnapshotCacheService cacheService(cache);

    PollingService firstPollingService(
        firstBuilder,
        firstService,
        cacheService,
        "home-vdr");

    PollingService secondPollingService(
        secondBuilder,
        secondService,
        cacheService,
        "parents-vdr");

    coordinator.addPollingService("home-vdr", firstPollingService);
    coordinator.addPollingService("parents-vdr", secondPollingService);

    assert(coordinator.backendCount() == 2);
}

static void test_coordinator_polls_all_backends()
{
    BackendPollingCoordinator coordinator;

    CountingVdrAdapter firstAdapter;
    CountingVdrAdapter secondAdapter;

    VdrService firstService(firstAdapter);
    VdrService secondService(secondAdapter);

    VdrSnapshotBuilder firstBuilder(
        firstService,
        "home-vdr",
        nullptr,
        nullptr);

    VdrSnapshotBuilder secondBuilder(
        secondService,
        "parents-vdr",
        nullptr,
        nullptr);

    SnapshotCache cache;
    SnapshotCacheService cacheService(cache);

    PollingService firstPollingService(
        firstBuilder,
        firstService,
        cacheService,
        "home-vdr");

    PollingService secondPollingService(
        secondBuilder,
        secondService,
        cacheService,
        "parents-vdr");

    coordinator.addPollingService("home-vdr", firstPollingService);
    coordinator.addPollingService("parents-vdr", secondPollingService);

    coordinator.pollAll();

    assert(firstAdapter.statusReadCount == 1);
    assert(secondAdapter.statusReadCount == 1);

    assert(cache.hasSnapshotForBackend("home-vdr"));
    assert(cache.hasSnapshotForBackend("parents-vdr"));
}

static void test_provider_workers_publish_only_on_owner_and_isolate_backends()
{
    ProviderGate gate;
    CountingVdrAdapter slow, fast;
    slow.gate = &gate;
    VdrService slowService(slow), fastService(fast);
    VdrSnapshotBuilder slowBuilder(slowService), fastBuilder(fastService);
    SnapshotCache cache;
    SnapshotCacheService snapshots(cache);
    PollingService slowPolling(slowBuilder, slowService, snapshots, "slow");
    PollingService fastPolling(fastBuilder, fastService, snapshots, "fast");

    std::mutex wakeMutex;
    std::condition_variable wakeChanged;
    int wakes = 0;
    const auto wake = [&] {
        std::lock_guard<std::mutex> lock(wakeMutex);
        ++wakes;
        wakeChanged.notify_all();
    };
    const auto waitWakes = [&](int expected) {
        std::unique_lock<std::mutex> lock(wakeMutex);
        assert(wakeChanged.wait_for(lock, std::chrono::seconds(5),
            [&] { return wakes >= expected; }));
    };
    std::string slowGeneration = "1";
    const auto generation = [&](const std::string& id) {
        return id == "slow" ? slowGeneration : std::string("1");
    };

    BackendPollingCoordinator coordinator;
    coordinator.addPollingService("slow", slowPolling);
    coordinator.addPollingService("fast", fastPolling);
    coordinator.requestAll(generation, wake);
    gate.waitEntered();
    waitWakes(1);
    // Duplicate request while either slot is outstanding cannot start work.
    coordinator.requestAll(generation, wake);
    assert(snapshots.generation() == 0);
    const auto fastPublished = coordinator.publishCompleted(generation);
    assert(fastPublished.size() == 1 && fastPublished[0] == "fast");
    assert(cache.hasSnapshotForBackend("fast"));
    assert(!cache.hasSnapshotForBackend("slow"));
    assert(fast.statusReadCount == 1);

    // A generation change while the provider is held rejects its completion.
    slowGeneration = "2";
    gate.release();
    waitWakes(2);
    assert(coordinator.publishCompleted(generation).empty());
    assert(!cache.hasSnapshotForBackend("slow"));
    assert(snapshots.generation() == 1);

    coordinator.requestAll(generation, wake);
    waitWakes(4);
    const auto recovered = coordinator.publishCompleted(generation);
    assert(recovered.size() == 2);
    assert(cache.hasSnapshotForBackend("slow"));
    assert(slow.statusReadCount == 2);
    assert(fast.statusReadCount == 1);

    // An established backend generation change must refresh even if
    // the provider's native counters repeat (no boot ID in this fixture).
    slowGeneration = "3";
    coordinator.requestAll(generation, wake);
    waitWakes(6);
    const auto restarted = coordinator.publishCompleted(generation);
    assert(restarted.size() == 2);
    assert(slowPolling.changeEvents().size() == 6);
    assert(fastPolling.changeEvents().empty());
    assert(slow.statusReadCount == 3);
    assert(fast.statusReadCount == 1);
    coordinator.stop();
    std::cout << "POLL_AGENT_GENERATION_REPEATED_COUNTERS_REFRESH=PASS" << std::endl;
    std::cout << "POLL_PROVIDER_WORKER_BACKEND_ISOLATION=PASS" << std::endl;
}

static void test_readback_slot_is_bounded_generation_fenced_and_owner_only()
{
    ProviderGate held;
    CountingVdrAdapter slow, fast;
    VdrService slowService(slow), fastService(fast);
    VdrSnapshotBuilder slowBuilder(slowService), fastBuilder(fastService);
    SnapshotCache cache;
    SnapshotCacheService snapshots(cache);
    PollingService slowPolling(slowBuilder, slowService, snapshots, "slow");
    PollingService fastPolling(fastBuilder, fastService, snapshots, "fast");

    std::mutex wakeMutex;
    std::condition_variable wakeChanged;
    int wakes = 0;
    const auto wake = [&] {
        std::lock_guard<std::mutex> lock(wakeMutex);
        ++wakes;
        wakeChanged.notify_all();
    };
    const auto waitWakes = [&](int expected) {
        std::unique_lock<std::mutex> lock(wakeMutex);
        assert(wakeChanged.wait_for(lock, std::chrono::seconds(5),
            [&] { return wakes >= expected; }));
    };
    std::string stamp = "1";
    const auto generation = [&](const std::string& id) {
        return id == "slow" ? stamp : std::string("1");
    };
    const auto owner = std::this_thread::get_id();
    int publications = 0;
    const auto publish = [&] {
        assert(std::this_thread::get_id() == owner);
        ++publications;
    };

    BackendPollingCoordinator coordinator;
    coordinator.addPollingService("slow", slowPolling);
    coordinator.addPollingService("fast", fastPolling);
    assert(coordinator.requestReadback("slow", stamp, [&] {
        assert(std::this_thread::get_id() != owner);
        held.hold();
        return BackendPollingCoordinator::ReadbackPublication(publish);
    }, wake));
    held.waitEntered();
    assert(!coordinator.requestReadback("slow", stamp, [&] {
        return BackendPollingCoordinator::ReadbackPublication(publish);
    }, wake));
    coordinator.requestAll(generation, wake);
    waitWakes(1);
    const auto first = coordinator.publishCompleted(generation);
    assert(first.size() == 1 && first[0] == "fast");
    coordinator.publishCompletedReadbacks(generation);
    assert(publications == 0);

    stamp = "2";
    held.release();
    waitWakes(3);
    coordinator.publishCompleted(generation);
    coordinator.publishCompletedReadbacks(generation);
    assert(publications == 0);
    assert(coordinator.requestReadback("slow", stamp, [&] {
        assert(std::this_thread::get_id() != owner);
        return BackendPollingCoordinator::ReadbackPublication(publish);
    }, wake));
    waitWakes(4);
    assert(publications == 0);
    coordinator.publishCompletedReadbacks(generation);
    coordinator.publishCompletedReadbacks(generation);
    assert(publications == 1);
    coordinator.stop();
    std::cout << "POLL_READBACK_SLOT_OWNER_GENERATION_ISOLATION=PASS" << std::endl;
}

static void test_readback_candidates_rotate_lanes_and_operation_keys()
{
    CountingVdrAdapter adapter;
    VdrService service(adapter);
    VdrSnapshotBuilder builder(service);
    SnapshotCache cache;
    SnapshotCacheService snapshots(cache);
    PollingService polling(builder, service, snapshots, "backend");
    BackendPollingCoordinator coordinator;
    coordinator.addPollingService("backend", polling);

    using Lane = BackendPollingCoordinator::ReadbackLane;
    using Candidate = BackendPollingCoordinator::ReadbackCandidate;
    std::mutex mutex;
    std::condition_variable changed;
    int wakes = 0;
    std::vector<std::string> publications;
    const auto wake = [&] {
        std::lock_guard<std::mutex> lock(mutex);
        ++wakes;
        changed.notify_all();
    };
    const auto generation = [](const std::string&) { return std::string("g1"); };
    const auto candidate = [&](Lane lane, std::string key) {
        return Candidate{"backend", lane, key, "g1", [&, key] {
            return BackendPollingCoordinator::ReadbackPublication(
                [&, key] { publications.push_back(key); });
        }};
    };
    for (int i = 0; i < 6; ++i) {
        coordinator.requestReadbacks({
            candidate(Lane::passiveFreshness, "passive"),
            candidate(Lane::mutationVerification, "op-b"),
            candidate(Lane::explicitSnapshot, "snapshot"),
            candidate(Lane::mutationVerification, "op-a")}, wake);
        {
            std::unique_lock<std::mutex> lock(mutex);
            assert(changed.wait_for(lock, std::chrono::seconds(5),
                [&] { return wakes >= i + 1; }));
        }
        coordinator.publishCompletedReadbacks(generation);
    }
    assert((publications == std::vector<std::string>{
        "snapshot", "op-a", "passive", "snapshot", "op-b", "passive"}));
    coordinator.stop();
    std::cout << "POLL_READBACK_LANE_AND_OPERATION_FAIRNESS=PASS" << std::endl;
}

static void test_foreground_reads_share_backend_worker()
{
    ProviderGate held;
    CountingVdrAdapter adapter;
    VdrService service(adapter);
    VdrSnapshotBuilder builder(service);
    SnapshotCache cache;
    SnapshotCacheService snapshots(cache);
    PollingService polling(builder, service, snapshots, "backend");
    BackendPollingCoordinator coordinator;
    coordinator.addPollingService("backend", polling);
    std::thread::id worker;
    std::mutex mutex;
    std::condition_variable changed;
    int wakes = 0;
    const auto wake = [&] {
        std::lock_guard<std::mutex> lock(mutex);
        ++wakes;
        changed.notify_all();
    };
    assert(coordinator.requestForegroundRead("backend", [&] {
        worker = std::this_thread::get_id();
        held.hold();
    }, wake));
    held.waitEntered();
    const auto generation = [](const std::string&) { return std::string("g1"); };
    std::vector<int> order;
    assert(coordinator.requestReadback("backend", "g1", [&] {
        assert(std::this_thread::get_id() == worker);
        order.push_back(1);
        return BackendPollingCoordinator::ReadbackPublication([] {});
    }, wake));
    coordinator.requestAll(generation, wake);
    for (int i = 0; i < 4; ++i)
        assert(coordinator.requestForegroundRead("backend", [&, i] {
            assert(std::this_thread::get_id() == worker);
            order.push_back(i + 2);
        }, wake));
    assert(!coordinator.requestForegroundRead("backend", [] {}, wake));
    held.release();
    {
        std::unique_lock<std::mutex> lock(mutex);
        assert(changed.wait_for(lock, std::chrono::seconds(5), [&] { return wakes == 7; }));
    }
    assert((order == std::vector<int>{1, 2, 3, 4, 5}));
    assert(coordinator.publishCompleted(generation).size() == 1);
    coordinator.publishCompletedReadbacks(generation);
    coordinator.stop();
    std::cout << "POLL_FOREGROUND_SAME_WORKER_FAIRNESS=PASS" << std::endl;
}

static void test_generation_unavailable_defers_without_losing_completion()
{
    CountingVdrAdapter adapter;
    VdrService service(adapter);
    VdrSnapshotBuilder builder(service);
    SnapshotCache cache;
    SnapshotCacheService snapshots(cache);
    PollingService polling(builder, service, snapshots, "backend");
    BackendPollingCoordinator coordinator;
    coordinator.addPollingService("backend", polling);
    std::mutex mutex;
    std::condition_variable changed;
    int wakes = 0;
    const auto wake = [&] {
        std::lock_guard<std::mutex> lock(mutex);
        ++wakes;
        changed.notify_all();
    };
    const auto waitWakes = [&](int expected) {
        std::unique_lock<std::mutex> lock(mutex);
        assert(changed.wait_for(lock, std::chrono::seconds(5),
            [&] { return wakes >= expected; }));
    };
    std::optional<std::string> stamp;
    const auto generation = [&](const std::string&) { return stamp; };
    coordinator.requestAll(generation, wake);
    stamp = "g1";
    coordinator.requestAll(generation, wake);
    waitWakes(1);
    stamp.reset();
    assert(coordinator.publishCompleted(generation).empty());
    assert(!cache.hasSnapshotForBackend("backend"));
    coordinator.requestAll(generation, wake);
    stamp = "g1";
    assert(coordinator.publishCompleted(generation).size() == 1);
    assert(cache.hasSnapshotForBackend("backend"));
    assert(adapter.statusReadCount == 1);
    int publications = 0;
    const auto acquire = [&] {
        return BackendPollingCoordinator::ReadbackPublication([&] { ++publications; });
    };
    assert(coordinator.requestReadback("backend", "g1", acquire, wake));
    waitWakes(2);
    stamp.reset();
    coordinator.publishCompletedReadbacks(generation);
    assert(publications == 0);
    assert(!coordinator.requestReadback("backend", "g1", acquire, wake));
    stamp = "g1";
    coordinator.publishCompletedReadbacks(generation);
    coordinator.publishCompletedReadbacks(generation);
    assert(publications == 1);
    assert(coordinator.requestReadback("backend", "g1", acquire, wake));
    waitWakes(3);
    stamp.reset();
    coordinator.publishCompletedReadbacks(generation);
    stamp = "g2";
    coordinator.publishCompletedReadbacks(generation);
    assert(publications == 1);
    coordinator.stop();
    std::cout << "PROVIDER_GENERATION_DEFERRED_COMPLETION=PASS" << std::endl;
}

int main()
{
    test_generation_unavailable_defers_without_losing_completion();
    test_foreground_reads_share_backend_worker();
    test_readback_candidates_rotate_lanes_and_operation_keys();
    test_readback_slot_is_bounded_generation_fenced_and_owner_only();
    test_provider_workers_publish_only_on_owner_and_isolate_backends();
    test_coordinator_tracks_backend_count();
    test_coordinator_polls_all_backends();

    std::cout << "test_backend_polling_coordinator passed" << std::endl;
    return 0;
}
