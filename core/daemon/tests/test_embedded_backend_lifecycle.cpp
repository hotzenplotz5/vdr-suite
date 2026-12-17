#include "Database.h"
#include "BackendRuntimeGeneration.h"
#include "EmbeddedBackendLifecycle.h"

#include <sqlite3.h>
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <future>
#include <unistd.h>

int main()
{
    Database database;
    assert(database.open(":memory:"));

    assert(database.execute(
        "CREATE TABLE backend_agents ("
        "backend_id TEXT NOT NULL,"
        "backend_generation INTEGER NOT NULL,"
        "lease_expires_at INTEGER NOT NULL,"
        "revoked_at INTEGER NOT NULL,"
        "updated_at INTEGER NOT NULL"
        ");"));
    assert(database.execute(
        "INSERT INTO backend_agents("
        "backend_id,backend_generation,lease_expires_at,revoked_at,updated_at"
        ") VALUES('default',129,900,0,900);"));

    EmbeddedBackendLifecycleService lifecycle(database);
    assert(lifecycle.ensureSchema());

    assert(lifecycle.startBackend("default", 1000));

    auto state = lifecycle.statusForBackend("default", 1000);
    assert(state.present);
    assert(!state.online);
    assert(state.backendGeneration == 130);
    assert(state.heartbeatSequence == 0);

    assert(lifecycle.heartbeatBackend("default", true, 1001));
    state = lifecycle.statusForBackend("default", 1001);
    assert(state.present);
    assert(state.online);
    assert(state.backendGeneration == 130);
    assert(state.heartbeatSequence == 1);
    assert(state.leaseExpiresAt == 1031);

    state = lifecycle.statusForBackend("default", 1032);
    assert(state.present);
    assert(!state.online);
    assert(state.backendGeneration == 130);

    BackendRuntimeGenerationRepository generations(database);
    const auto externalTakeover = generations.allocate("default", 1033);
    assert(externalTakeover.accepted);
    assert(externalTakeover.generation == 131);

    assert(database.execute(
        "UPDATE backend_agents SET "
        "backend_generation=131,lease_expires_at=1060,updated_at=1033 "
        "WHERE backend_id='default';"));

    assert(!lifecycle.maintainBackend("default", true, 1033));
    state = lifecycle.statusForBackend("default", 1033);
    assert(!state.present);

    // An active standalone Agent lease must block embedded takeover.
    assert(!lifecycle.startBackend("default", 1050));

    // Once the standalone lease expires, the same maintenance path may
    // allocate a new monotonic generation and make embedded authority current.
    assert(lifecycle.maintainBackend("default", true, 1061));
    state = lifecycle.statusForBackend("default", 1061);
    assert(state.present);
    assert(state.online);
    assert(state.backendGeneration == 132);
    assert(state.heartbeatSequence == 1);

    assert(database.execute(
        "UPDATE backend_agents SET lease_expires_at=2000,updated_at=2000 "
        "WHERE backend_id='default';"));
    EmbeddedBackendLifecycleService blocked(database);
    assert(blocked.ensureSchema());
    assert(!blocked.startBackend("default", 1070));

    // Exercise the same lifecycle service with the existing production
    // topology: separate handles, one durable state file and writer lease.
    char path[] = "/tmp/suite-embedded-lifecycle-XXXXXX";
    const int fd = mkstemp(path);
    assert(fd >= 0);
    close(fd);
    {
        Database primary, heartbeat;
        assert(primary.open(path));
        assert(heartbeat.open(path));
        assert(primary.execute(
            "CREATE TABLE backend_agents (backend_id TEXT NOT NULL,"
            "backend_generation INTEGER NOT NULL,lease_expires_at INTEGER NOT NULL,"
            "revoked_at INTEGER NOT NULL,updated_at INTEGER NOT NULL);"));
        EmbeddedBackendLifecycleService live(heartbeat);
        assert(live.ensureSchema());
        assert(live.startBackend("default", 2000));
        assert(live.maintainBackend("default", true, 2001));
        const auto initial = live.statusForBackend("default", 2001);
        assert(initial.online && initial.heartbeatSequence == 1);

        // The primary connection can be occupied by an unrelated reader.
        // Maintenance on the existing heartbeat handle still progresses.
        auto* primaryMutex = sqlite3_db_mutex(primary.handle());
        assert(primaryMutex);
        sqlite3_mutex_enter(primaryMutex);
        auto independent = std::async(std::launch::async, [&] {
            return live.maintainBackend("default", true, 2002);
        });
        const auto independentStatus = independent.wait_for(std::chrono::seconds(2));
        sqlite3_mutex_leave(primaryMutex);
        assert(independentStatus == std::future_status::ready);
        assert(independent.get());
        const auto before = live.statusForBackend("default", 2002);
        assert(before.heartbeatSequence == 2 && before.leaseExpiresAt == 2032);

        // Neither the shared writer lease nor the heartbeat connection
        // mutex may stall the periodic path. No renewal or new generation
        // is fabricated during contention.
        std::future<bool> competing;
        std::future_status writerStatus;
        {
            auto writer = primary.acquireTransactionLease();
            competing = std::async(std::launch::async, [&] {
                return live.maintainBackend("default", true, 2003);
            });
            writerStatus = competing.wait_for(std::chrono::seconds(2));
        }
        assert(writerStatus == std::future_status::ready);
        assert(!competing.get());

        auto* heartbeatMutex = sqlite3_db_mutex(heartbeat.handle());
        assert(heartbeatMutex);
        sqlite3_mutex_enter(heartbeatMutex);
        auto busy = std::async(std::launch::async, [&] {
            return live.maintainBackend("default", true, 2004);
        });
        const auto busyStatus = busy.wait_for(std::chrono::seconds(2));
        sqlite3_mutex_leave(heartbeatMutex);
        assert(busyStatus == std::future_status::ready);
        assert(!busy.get());
        const auto retained = live.statusForBackend("default", 2004);
        assert(retained.heartbeatSequence == before.heartbeatSequence);
        assert(retained.backendGeneration == before.backendGeneration);
        assert(retained.leaseExpiresAt == before.leaseExpiresAt);
        assert(live.maintainBackend("default", true, 2005));
        const auto renewed = live.statusForBackend("default", 2005);
        assert(renewed.online && renewed.heartbeatSequence == 3);
        assert(renewed.backendGeneration == before.backendGeneration);
        assert(renewed.leaseExpiresAt == 2035);
        assert(live.stopBackend("default", 2006));
    }
    assert(unlink(path) == 0);

    return 0;
}
