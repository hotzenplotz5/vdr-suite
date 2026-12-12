#pragma once

#include <mutex>
#include <string>

struct sqlite3;
struct sqlite3_mutex;

class Database {
public:
    using TransactionLease = std::unique_lock<std::recursive_mutex>;

    // Periodic reads must not wait on either existing mutex. Keep both
    // acquired until the statement is finalized; SQLite's mutex is recursive.
    class MaintenanceLease {
    public:
        ~MaintenanceLease();
        MaintenanceLease(const MaintenanceLease&) = delete;
        MaintenanceLease& operator=(const MaintenanceLease&) = delete;
        bool owns_lock() const noexcept { return transaction_.owns_lock(); }

    private:
        friend class Database;
        MaintenanceLease(TransactionLease transaction, sqlite3* database);
        TransactionLease transaction_;
        sqlite3_mutex* connectionMutex_ = nullptr;
    };

    Database();
    ~Database();

    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;
    Database(Database&& other) noexcept;
    Database& operator=(Database&& other) noexcept;

    bool open(const std::string& filename);
    void close();

    bool isOpen() const;
    std::string filename() const;

    bool execute(const std::string& sql);
    bool tableExists(const std::string& tableName);
    bool transactionActive() const;

    TransactionLease acquireTransactionLease();
    // Same transaction mutex, plus the existing SQLite connection mutex,
    // without waiting on periodic maintenance reads.
    MaintenanceLease tryAcquireTransactionLease();

    sqlite3* handle() const;

private:
    sqlite3* db_;
    mutable std::recursive_mutex transactionMutex_;
};
