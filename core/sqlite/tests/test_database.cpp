#include "Database.h"
#include "TestDatabasePath.h"

#include <sqlite3.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <future>
#include <iostream>

int main()
{
    const std::string path = (std::filesystem::path(vdrSuiteTestDatabasePath())
        .parent_path() / "vdr-suite-cpp-test.db").string();
    std::remove(path.c_str());

    Database db;

    if (!db.open(path)) {
        std::cerr << "open failed\n";
        return 1;
    }

    if (!db.isOpen()) {
        std::cerr << "database is not open\n";
        return 1;
    }

    sqlite3_stmt* busyTimeoutStatement = nullptr;
    if (sqlite3_prepare_v2(
            db.handle(),
            "PRAGMA busy_timeout;",
            -1,
            &busyTimeoutStatement,
            nullptr) != SQLITE_OK ||
        sqlite3_step(busyTimeoutStatement) != SQLITE_ROW ||
        sqlite3_column_int(busyTimeoutStatement, 0) != 5000)
    {
        std::cerr << "busy timeout was not configured\n";
        sqlite3_finalize(busyTimeoutStatement);
        return 1;
    }
    sqlite3_finalize(busyTimeoutStatement);

    if (!db.execute("CREATE TABLE IF NOT EXISTS test (id INTEGER PRIMARY KEY, name TEXT);")) {
        std::cerr << "create table failed\n";
        return 1;
    }

    if (!db.tableExists("test")) {
        std::cerr << "tableExists failed\n";
        return 1;
    }

    if (!db.execute("INSERT INTO test (name) VALUES ('VDR-Suite');")) {
        std::cerr << "insert failed\n";
        return 1;
    }

    // A background reader can own SQLite's connection mutex without owning
    // the Suite transaction lease. Discovery must defer rather than wait in
    // sqlite3_prepare/step on that same handle.
    auto* connectionMutex = sqlite3_db_mutex(db.handle());
    if (!connectionMutex) {
        std::cerr << "serialized SQLite connection not available\n";
        return 1;
    }
    sqlite3_mutex_enter(connectionMutex);
    auto discovery = std::async(std::launch::async, [&] {
        auto lease = db.tryAcquireTransactionLease();
        return lease.owns_lock() && db.tableExists("test");
    });
    const auto status = discovery.wait_for(std::chrono::seconds(2));
    sqlite3_mutex_leave(connectionMutex);
    const bool readWhileBusy = discovery.get();
    if (status != std::future_status::ready || readWhileBusy) {
        std::cerr << "maintenance read waited for the SQLite connection\n";
        return 1;
    }
    {
        auto lease = db.tryAcquireTransactionLease();
        if (!lease.owns_lock() || !db.tableExists("test")) {
            std::cerr << "maintenance read did not resume\n";
            return 1;
        }
    }
    auto subsequent = std::async(std::launch::async, [&] {
        auto lease = db.tryAcquireTransactionLease();
        return lease.owns_lock() && db.tableExists("test");
    });
    if (!subsequent.get()) {
        std::cerr << "maintenance lease did not release its mutexes\n";
        return 1;
    }
    std::cout << "SQLITE_CONNECTION_NONBLOCKING_MAINTENANCE=PASS\n";

    db.close();
    std::remove(path.c_str());

    std::cout << "Database test OK\n";
    return 0;
}
