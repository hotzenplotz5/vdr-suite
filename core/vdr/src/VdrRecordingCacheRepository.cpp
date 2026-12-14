#include "VdrRecordingCacheRepository.h"

#include "Database.h"
#include "VdrRecordingMetadataCacheCodec.h"

#include <sqlite3.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <iomanip>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace
{

std::string columnText(
    sqlite3_stmt* stmt,
    int column)
{
    const unsigned char* text =
        sqlite3_column_text(stmt, column);

    if (!text)
    {
        return {};
    }

    return reinterpret_cast<const char*>(text);
}

void bindText(
    sqlite3_stmt* stmt,
    int index,
    const std::string& value)
{
    sqlite3_bind_text(
        stmt,
        index,
        value.c_str(),
        -1,
        SQLITE_TRANSIENT);
}

bool tableHasColumn(
    sqlite3* database,
    const std::string& tableName,
    const std::string& columnName)
{
    sqlite3_stmt* stmt = nullptr;
    const std::string sql =
        "PRAGMA table_info(" + tableName + ");";

    if (sqlite3_prepare_v2(
            database,
            sql.c_str(),
            -1,
            &stmt,
            nullptr) != SQLITE_OK)
    {
        return false;
    }

    bool found = false;

    while (sqlite3_step(stmt) == SQLITE_ROW)
    {
        if (columnText(stmt, 1) == columnName)
        {
            found = true;
            break;
        }
    }

    sqlite3_finalize(stmt);
    return found;
}

bool endsWith(
    const std::string& value,
    const std::string& suffix)
{
    if (suffix.size() > value.size())
    {
        return false;
    }

    return value.compare(
        value.size() - suffix.size(),
        suffix.size(),
        suffix) == 0;
}

std::vector<std::string> splitPath(
    std::string path)
{
    // Relative paths from the backend stay relative. Absolute native paths
    // stay intact: the recording root belongs to the configured VDR backend,
    // not to a particular Linux distribution.

    std::replace(path.begin(), path.end(), '\\', '/');

    while (!path.empty() && path.front() == '/')
    {
        path.erase(path.begin());
    }

    while (!path.empty() && path.back() == '/')
    {
        path.pop_back();
    }

    std::vector<std::string> result;
    std::stringstream stream(path);
    std::string segment;

    while (std::getline(stream, segment, '/'))
    {
        if (!segment.empty())
        {
            result.push_back(segment);
        }
    }

    return result;
}

std::string joinPath(
    const std::vector<std::string>& segments)
{
    std::string result;

    for (const auto& segment : segments)
    {
        if (!result.empty())
        {
            result += "/";
        }

        result += segment;
    }

    return result;
}

std::string recordingDeduplicationKey(
    const VdrRecording& recording)
{
    const std::string path =
        recording.path.empty()
            ? recording.backendNativeId
            : recording.path;

    std::vector<std::string> segments =
        splitPath(path);


    if (!segments.empty())
    {
        return joinPath(segments);
    }

    std::vector<std::string> titleSegments =
        splitPath(recording.title);


    if (!titleSegments.empty())
    {
        return joinPath(titleSegments);
    }

    if (!recording.backendNativeId.empty())
    {
        return recording.backendNativeId;
    }

    if (!recording.path.empty())
    {
        return recording.path;
    }

    if (!recording.id.empty())
    {
        return recording.id;
    }

    return recording.title;
}

std::vector<VdrRecording> uniqueRecordingsByNormalizedPath(
    const std::vector<VdrRecording>& recordings)
{
    std::map<std::string, VdrRecording> uniqueRecordings;

    for (const VdrRecording& recording : recordings)
    {
        const std::string key =
            recordingDeduplicationKey(recording);

        if (uniqueRecordings.find(key) == uniqueRecordings.end())
        {
            uniqueRecordings.emplace(key, recording);
        }
    }

    std::vector<VdrRecording> result;
    result.reserve(uniqueRecordings.size());

    for (const auto& entry : uniqueRecordings)
    {
        result.push_back(entry.second);
    }

    return result;
}

std::string lastSegment(
    const std::string& path)
{
    const std::size_t separator =
        path.rfind('/');

    if (separator == std::string::npos)
    {
        return path;
    }

    return path.substr(separator + 1);
}

VdrRecording readRecording(
    sqlite3_stmt* stmt)
{
    VdrRecording recording;

    recording.id = columnText(stmt, 0);
    recording.backendId = columnText(stmt, 1);
    recording.backendNativeId = columnText(stmt, 2);
    recording.title = columnText(stmt, 3);
    recording.path = columnText(stmt, 4);
    recording.startTime = columnText(stmt, 5);
    recording.durationSeconds = sqlite3_column_int(stmt, 6);
    recording.sizeMb = sqlite3_column_int64(stmt, 7);
    recording.metadata =
        VdrRecordingMetadataCacheCodec::decode(
            columnText(stmt, 8));
    recording.recordingDurationKnown =
        sqlite3_column_int(stmt, 9) != 0;

    return recording;
}

}

VdrRecordingCacheRepository::VdrRecordingCacheRepository(
    Database& database, Database* statusReadDatabase)
    : database_(database),
      statusReadDatabase_(statusReadDatabase ? *statusReadDatabase : database)
{
}

bool VdrRecordingCacheRepository::ensureSchema()
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);

    if (!database_.execute(
            "CREATE TABLE IF NOT EXISTS vdr_recording_cache ("
            "backend_id TEXT NOT NULL,"
            "cache_key TEXT NOT NULL,"
            "recording_id TEXT NOT NULL DEFAULT '',"
            "backend_native_id TEXT NOT NULL DEFAULT '',"
            "title TEXT NOT NULL DEFAULT '',"
            "path TEXT NOT NULL DEFAULT '',"
            "start_time TEXT NOT NULL DEFAULT '',"
            "duration_seconds INTEGER NOT NULL DEFAULT 0,"
            "size_mb INTEGER NOT NULL DEFAULT 0,"
            "metadata_payload TEXT NOT NULL DEFAULT '',"
            "recording_duration_known INTEGER NOT NULL DEFAULT 0,"
            "created_at TEXT DEFAULT CURRENT_TIMESTAMP,"
            "updated_at TEXT DEFAULT CURRENT_TIMESTAMP,"
            "last_seen_at TEXT DEFAULT CURRENT_TIMESTAMP,"
            "PRIMARY KEY (backend_id, cache_key)"
            ");"
            "CREATE INDEX IF NOT EXISTS idx_vdr_recording_cache_backend_title "
            "ON vdr_recording_cache (backend_id, title);"
            "CREATE INDEX IF NOT EXISTS idx_vdr_recording_cache_backend_start "
            "ON vdr_recording_cache (backend_id, start_time);"
            "CREATE INDEX IF NOT EXISTS idx_vdr_recording_cache_backend_path "
            "ON vdr_recording_cache (backend_id, path);"
            "CREATE INDEX IF NOT EXISTS idx_vdr_recording_cache_backend_recording_id "
            "ON vdr_recording_cache (backend_id, recording_id);"
            "CREATE INDEX IF NOT EXISTS idx_vdr_recording_cache_backend_native_id "
            "ON vdr_recording_cache (backend_id, backend_native_id);"
            "CREATE TABLE IF NOT EXISTS vdr_recording_cache_status ("
            "backend_id TEXT PRIMARY KEY,"
            "state TEXT NOT NULL DEFAULT 'empty',"
            "total_count INTEGER NOT NULL DEFAULT 0,"
            "started_at TEXT NOT NULL DEFAULT '',"
            "finished_at TEXT NOT NULL DEFAULT '',"
            "last_error TEXT NOT NULL DEFAULT '',"
            "updated_at TEXT DEFAULT CURRENT_TIMESTAMP"
            ");"))
    {
        return false;
    }

    if (!tableHasColumn(
            database_.handle(),
            "vdr_recording_cache",
            "metadata_payload"))
    {
        if (!database_.execute(
                "ALTER TABLE vdr_recording_cache "
                "ADD COLUMN metadata_payload TEXT NOT NULL DEFAULT '';"))
        {
            return false;
        }
    }

    if (!tableHasColumn(
            database_.handle(),
            "vdr_recording_cache",
            "recording_duration_known"))
    {
        if (!database_.execute(
                "ALTER TABLE vdr_recording_cache "
                "ADD COLUMN recording_duration_known INTEGER NOT NULL DEFAULT 0;"))
        {
            return false;
        }
    }

    return true;
}

bool VdrRecordingCacheRepository::upsertRecordingsForBackend(
    const std::string& backendId,
    const std::vector<VdrRecording>& recordings)
{
    // History/admission reads already hold the same-file transaction lease
    // before entering this repository. Writers must use that order too.
    auto transactionLease = database_.acquireTransactionLease();
    std::lock_guard<std::recursive_mutex> lock(mutex_);

    if (!ensureSchema())
    {
        return false;
    }

    if (recordings.empty())
    {
        return true;
    }

    const std::string normalizedBackendId =
        normalizeBackendId(backendId);

    if (!database_.execute("BEGIN IMMEDIATE TRANSACTION;"))
    {
        return false;
    }

    const bool ok =
        upsertRecordingsForBackendLocked(
            normalizedBackendId,
            recordings);

    if (!ok)
    {
        database_.execute("ROLLBACK;");
        return false;
    }

    if (!database_.execute("COMMIT;"))
    {
        database_.execute("ROLLBACK;");
        return false;
    }

    return rebuildBrowseSnapshotFromPersistentCacheLocked(
        normalizedBackendId);
}

bool VdrRecordingCacheRepository::replaceRecordingsForBackend(
    const std::string& backendId,
    const std::vector<VdrRecording>& recordings)
{
    // History/admission reads already hold the same-file transaction lease
    // before entering this repository. Writers must use that order too.
    const auto waitStarted = std::chrono::steady_clock::now();
    auto transactionLease = database_.acquireTransactionLease();
    const auto leaseReady = std::chrono::steady_clock::now();
    std::lock_guard<std::recursive_mutex> lock(mutex_);

    if (!ensureSchema())
    {
        return false;
    }

    const std::string normalizedBackendId =
        normalizeBackendId(backendId);

    // A fresh VDR inventory is authoritative for Recording identity/liveness,
    // but it may temporarily carry less provider/artwork metadata than the
    // already enriched persistent cache. Preserve that richer presentation
    // evidence for unchanged Recording identities instead of degrading Home
    // until the enrichment worker catches up again.
    std::map<std::string, VdrRecording> existingByKey;
    for (const VdrRecording& existing :
         findAllForBackend(normalizedBackendId))
    {
        existingByKey.emplace(
            cacheKeyForRecording(existing),
            existing);
    }

    std::vector<VdrRecording> mergedRecordings = recordings;
    for (VdrRecording& recording : mergedRecordings)
    {
        const std::string cacheKey =
            cacheKeyForRecording(recording);
        const auto existing = existingByKey.find(cacheKey);
        if (existing == existingByKey.end())
        {
            continue;
        }

        if (!recording.metadata.hasProviderData() &&
            existing->second.metadata.hasProviderData())
        {
            recording.metadata.provider =
                existing->second.metadata.provider;
        }

        for (const VdrRecordingArtworkRef& previousArtwork :
             existing->second.metadata.artwork)
        {
            if (!previousArtwork.isValid())
            {
                continue;
            }

            const bool kindAlreadyPresent =
                std::any_of(
                    recording.metadata.artwork.begin(),
                    recording.metadata.artwork.end(),
                    [&previousArtwork](
                        const VdrRecordingArtworkRef& currentArtwork)
                    {
                        return currentArtwork.isValid() &&
                            currentArtwork.kind ==
                                previousArtwork.kind;
                    });

            if (!kindAlreadyPresent)
            {
                recording.metadata.artwork.push_back(
                    previousArtwork);
            }
        }
    }

    // The persisted cache writes the scoped backend ID explicitly.
    // Keep the in-memory browse snapshot identical: VDR inventories can
    // carry an empty backendId, and Public-v1 rejects unscoped leaves.
    for (VdrRecording& recording : mergedRecordings)
    {
        recording.backendId = normalizedBackendId;
    }

    const auto transactionStarted = std::chrono::steady_clock::now();
    if (!database_.execute("BEGIN IMMEDIATE TRANSACTION;"))
    {
        return false;
    }

    sqlite3_stmt* deleteStmt = nullptr;

    const char* deleteSql =
        "DELETE FROM vdr_recording_cache "
        "WHERE backend_id = ?;";

    if (sqlite3_prepare_v2(
            database_.handle(),
            deleteSql,
            -1,
            &deleteStmt,
            nullptr) != SQLITE_OK)
    {
        database_.execute("ROLLBACK;");
        return false;
    }

    bindText(deleteStmt, 1, normalizedBackendId);

    const bool deleteOk =
        sqlite3_step(deleteStmt) == SQLITE_DONE;

    sqlite3_finalize(deleteStmt);

    if (!deleteOk)
    {
        database_.execute("ROLLBACK;");
        return false;
    }

    if (!upsertRecordingsForBackendLocked(
            normalizedBackendId,
            mergedRecordings))
    {
        database_.execute("ROLLBACK;");
        return false;
    }

    if (!database_.execute("COMMIT;"))
    {
        database_.execute("ROLLBACK;");
        return false;
    }

    const auto transactionFinished = std::chrono::steady_clock::now();
    const auto waitMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        leaseReady - waitStarted).count();
    const auto transactionMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        transactionFinished - transactionStarted).count();
    if (waitMs >= 1000 || transactionMs >= 1000)
    {
        std::cerr << "CACHE_DB_PHASE_SLOW component=recordings phase=replace"
                  << " wait_ms=" << waitMs
                  << " transaction_ms=" << transactionMs
                  << " items=" << mergedRecordings.size() << std::endl;
    }

    // SQL is committed. Building the in-memory browse tree is not a database
    // transaction; it must not block Agent command polling on the DB lease.
    // Keep mutex_ held so readers still see an atomic browse snapshot.
    transactionLease.unlock();

    const auto snapshotStarted = std::chrono::steady_clock::now();
    storeBrowseSnapshotLocked(
        normalizedBackendId,
        mergedRecordings);
    const auto snapshotMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - snapshotStarted).count();
    if (snapshotMs >= 1000)
    {
        std::cerr << "CACHE_BROWSE_SNAPSHOT_SLOW duration_ms=" << snapshotMs
                  << " items=" << mergedRecordings.size() << std::endl;
    }

    return true;
}

bool VdrRecordingCacheRepository::removeByBackendNativeId(
    const std::string& backendId,
    const std::string& backendNativeId)
{
    // History/admission reads already hold the same-file transaction lease
    // before entering this repository. Writers must use that order too.
    auto transactionLease = database_.acquireTransactionLease();
    std::lock_guard<std::recursive_mutex> lock(mutex_);

    if (backendNativeId.empty() || !ensureSchema())
    {
        return false;
    }

    const std::string normalizedBackendId =
        normalizeBackendId(backendId);

    if (!database_.execute("BEGIN IMMEDIATE TRANSACTION;"))
    {
        return false;
    }

    sqlite3_stmt* statement = nullptr;
    const char* sql =
        "DELETE FROM vdr_recording_cache "
        "WHERE backend_id = ? AND backend_native_id = ?;";

    if (sqlite3_prepare_v2(
            database_.handle(),
            sql,
            -1,
            &statement,
            nullptr) != SQLITE_OK)
    {
        database_.execute("ROLLBACK;");
        return false;
    }

    bindText(statement, 1, normalizedBackendId);
    bindText(statement, 2, backendNativeId);

    const bool deleted =
        sqlite3_step(statement) == SQLITE_DONE;

    sqlite3_finalize(statement);

    if (!deleted || !database_.execute("COMMIT;"))
    {
        database_.execute("ROLLBACK;");
        return false;
    }

    return rebuildBrowseSnapshotFromPersistentCacheLocked(
        normalizedBackendId);
}

bool VdrRecordingCacheRepository::upsertRecordingsForBackendLocked(
    const std::string& normalizedBackendId,
    const std::vector<VdrRecording>& recordings)
{
    if (recordings.empty())
    {
        return true;
    }

    sqlite3_stmt* stmt = nullptr;

    const char* sql =
        "INSERT INTO vdr_recording_cache ("
        "backend_id, cache_key, recording_id, backend_native_id, "
        "title, path, start_time, duration_seconds, size_mb, metadata_payload, "
        "recording_duration_known, updated_at, last_seen_at) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP, CURRENT_TIMESTAMP) "
        "ON CONFLICT(backend_id, cache_key) DO UPDATE SET "
        "recording_id = excluded.recording_id, "
        "backend_native_id = excluded.backend_native_id, "
        "title = excluded.title, "
        "path = excluded.path, "
        "start_time = excluded.start_time, "
        "duration_seconds = excluded.duration_seconds, "
        "size_mb = excluded.size_mb, "
        "metadata_payload = excluded.metadata_payload, "
        "recording_duration_known = excluded.recording_duration_known, "
        "updated_at = CURRENT_TIMESTAMP, "
        "last_seen_at = CURRENT_TIMESTAMP;";

    if (sqlite3_prepare_v2(
            database_.handle(),
            sql,
            -1,
            &stmt,
            nullptr) != SQLITE_OK)
    {
        return false;
    }

    for (const VdrRecording& recording : recordings)
    {
        const std::string cacheKey =
            cacheKeyForRecording(recording);

        if (cacheKey.empty())
        {
            continue;
        }

        sqlite3_reset(stmt);
        sqlite3_clear_bindings(stmt);

        bindText(stmt, 1, normalizedBackendId);
        bindText(stmt, 2, cacheKey);
        bindText(stmt, 3, recording.id);
        bindText(stmt, 4, recording.backendNativeId);
        bindText(stmt, 5, recording.title);
        bindText(stmt, 6, recording.path);
        bindText(stmt, 7, recording.startTime);
        sqlite3_bind_int(stmt, 8, recording.durationSeconds);
        sqlite3_bind_int64(stmt, 9, recording.sizeMb);
        bindText(
            stmt,
            10,
            VdrRecordingMetadataCacheCodec::encode(
                recording.metadata));
        sqlite3_bind_int(
            stmt,
            11,
            recording.recordingDurationKnown ? 1 : 0);

        if (sqlite3_step(stmt) != SQLITE_DONE)
        {
            sqlite3_finalize(stmt);
            return false;
        }
    }

    if (sqlite3_finalize(stmt) != SQLITE_OK)
    {
        return false;
    }

    return true;
}

std::vector<VdrRecording> VdrRecordingCacheRepository::findAllForBackend(
    const std::string& backendId) const
{
    return findForBackend(backendId, nullptr);
}

std::set<std::string> VdrRecordingCacheRepository::findNativeIdsForBackend(
    const std::string& backendId) const
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(database_.handle(),
            "SELECT backend_native_id FROM vdr_recording_cache WHERE backend_id = ?;",
            -1, &stmt, nullptr) != SQLITE_OK)
        return {};
    bindText(stmt, 1, normalizeBackendId(backendId));
    std::set<std::string> ids;
    int rc;
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        auto id = columnText(stmt, 0);
        if (!id.empty()) ids.insert(std::move(id));
    }
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) return {};
    return ids;
}

std::vector<VdrRecording> VdrRecordingCacheRepository::findForBackendRecordingIds(
    const std::string& backendId,
    const std::set<std::string>& recordingIds) const
{
    if (recordingIds.empty()) return {};
    return findForBackend(backendId, &recordingIds);
}

std::vector<VdrRecording> VdrRecordingCacheRepository::findForBackendNativeIds(
    const std::string& backendId,
    const std::set<std::string>& nativeIds) const
{
    if (nativeIds.empty()) return {};
    return findForBackend(backendId, &nativeIds, true);
}

std::vector<VdrRecording> VdrRecordingCacheRepository::findForBackend(
    const std::string& backendId,
    const std::set<std::string>* recordingIds,
    bool nativeIds) const
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);

    sqlite3_stmt* stmt = nullptr;

    std::string sql =
        "SELECT recording_id, backend_id, backend_native_id, "
        "title, path, start_time, duration_seconds, size_mb, metadata_payload, "
        "recording_duration_known "
        "FROM vdr_recording_cache "
        "WHERE backend_id = ? ";
    // Use one indexed SQL statement for ordinary history lists. For unusually
    // large lists exceeding SQLite's variable limit, retain a single sorted
    // snapshot and filter before decoding rather than truncate any items.
    const int variableLimit = recordingIds && database_.handle()
        ? sqlite3_limit(database_.handle(), SQLITE_LIMIT_VARIABLE_NUMBER, -1)
        : 0;
    const bool indexedSubset = recordingIds && variableLimit > 1 &&
        recordingIds->size() <= static_cast<std::size_t>(variableLimit - 1);
    if (indexedSubset)
    {
        sql += nativeIds ? "AND backend_native_id IN (" : "AND recording_id IN (";
        for (std::size_t i = 0; i < recordingIds->size(); ++i)
            sql += i == 0 ? "?" : ",?";
        sql += ") ";
    }
    sql += "ORDER BY title COLLATE NOCASE ASC, path COLLATE NOCASE ASC;";

    if (sqlite3_prepare_v2(
            database_.handle(),
            sql.c_str(),
            -1,
            &stmt,
            nullptr) != SQLITE_OK)
    {
        return {};
    }

    bindText(stmt, 1, normalizeBackendId(backendId));
    if (indexedSubset)
    {
        int parameter = 2;
        for (const auto& id : *recordingIds)
            bindText(stmt, parameter++, id);
    }

    std::vector<VdrRecording> recordings;

    while (sqlite3_step(stmt) == SQLITE_ROW)
    {
        if (recordingIds && !indexedSubset &&
            recordingIds->count(columnText(stmt, nativeIds ? 2 : 0)) == 0)
            continue;
        recordings.push_back(readRecording(stmt));
    }

    sqlite3_finalize(stmt);

    return recordings;
}

bool VdrRecordingCacheRepository::findByRecordingId(
    const std::string& backendId,
    const std::string& recordingId,
    VdrRecording& recording) const
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    recording = {};

    if (recordingId.empty())
    {
        return false;
    }

    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "SELECT recording_id, backend_id, backend_native_id, "
        "title, path, start_time, duration_seconds, size_mb, metadata_payload, "
        "recording_duration_known "
        "FROM vdr_recording_cache "
        "WHERE backend_id = ? AND recording_id = ? "
        "ORDER BY title COLLATE NOCASE ASC, path COLLATE NOCASE ASC "
        "LIMIT 1;";

    if (sqlite3_prepare_v2(
            database_.handle(),
            sql,
            -1,
            &stmt,
            nullptr) != SQLITE_OK)
    {
        return false;
    }

    bindText(stmt, 1, normalizeBackendId(backendId));
    bindText(stmt, 2, recordingId);

    const bool found = sqlite3_step(stmt) == SQLITE_ROW;
    if (found)
    {
        recording = readRecording(stmt);
    }

    sqlite3_finalize(stmt);
    return found;
}

bool VdrRecordingCacheRepository::findByBackendNativeId(
    const std::string& backendId,
    const std::string& backendNativeId,
    VdrRecording& recording) const
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    recording = {};

    if (backendNativeId.empty())
    {
        return false;
    }

    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "SELECT recording_id, backend_id, backend_native_id, "
        "title, path, start_time, duration_seconds, size_mb, metadata_payload, "
        "recording_duration_known "
        "FROM vdr_recording_cache "
        "WHERE backend_id = ? AND backend_native_id = ? "
        "ORDER BY title COLLATE NOCASE ASC, path COLLATE NOCASE ASC "
        "LIMIT 1;";

    if (sqlite3_prepare_v2(
            database_.handle(),
            sql,
            -1,
            &stmt,
            nullptr) != SQLITE_OK)
    {
        return false;
    }

    bindText(stmt, 1, normalizeBackendId(backendId));
    bindText(stmt, 2, backendNativeId);

    const bool found = sqlite3_step(stmt) == SQLITE_ROW;
    if (found)
    {
        recording = readRecording(stmt);
    }

    sqlite3_finalize(stmt);
    return found;
}

int VdrRecordingCacheRepository::countForBackend(
    const std::string& backendId) const
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    return countOn(database_, backendId);
}

int VdrRecordingCacheRepository::countOn(
    Database& database, const std::string& backendId)
{
    sqlite3_stmt* stmt = nullptr;

    const char* sql =
        "SELECT COUNT(*) FROM vdr_recording_cache "
        "WHERE backend_id = ?;";

    if (sqlite3_prepare_v2(
            database.handle(),
            sql,
            -1,
            &stmt,
            nullptr) != SQLITE_OK)
    {
        return 0;
    }

    bindText(stmt, 1, normalizeBackendId(backendId));

    int count = 0;

    if (sqlite3_step(stmt) == SQLITE_ROW)
    {
        count = sqlite3_column_int(stmt, 0);
    }

    sqlite3_finalize(stmt);

    return count;
}

bool VdrRecordingCacheRepository::markRefreshStarted(
    const std::string& backendId)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);

    if (!ensureSchema())
    {
        return false;
    }

    sqlite3_stmt* stmt = nullptr;

    const char* sql =
        "INSERT INTO vdr_recording_cache_status ("
        "backend_id, state, total_count, started_at, finished_at, last_error, updated_at) "
        "VALUES (?, 'warming', ?, CURRENT_TIMESTAMP, '', '', CURRENT_TIMESTAMP) "
        "ON CONFLICT(backend_id) DO UPDATE SET "
        "state = 'warming', "
        "started_at = CURRENT_TIMESTAMP, "
        "last_error = '', "
        "updated_at = CURRENT_TIMESTAMP;";

    if (sqlite3_prepare_v2(
            database_.handle(),
            sql,
            -1,
            &stmt,
            nullptr) != SQLITE_OK)
    {
        return false;
    }

    bindText(stmt, 1, normalizeBackendId(backendId));
    sqlite3_bind_int(stmt, 2, countForBackend(backendId));

    const bool ok =
        sqlite3_step(stmt) == SQLITE_DONE;

    sqlite3_finalize(stmt);

    return ok;
}

bool VdrRecordingCacheRepository::markRefreshFinished(
    const std::string& backendId,
    int totalCount)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);

    if (!ensureSchema())
    {
        return false;
    }

    sqlite3_stmt* stmt = nullptr;

    const char* sql =
        "INSERT INTO vdr_recording_cache_status ("
        "backend_id, state, total_count, started_at, finished_at, last_error, updated_at) "
        "VALUES (?, 'ready', ?, '', CURRENT_TIMESTAMP, '', CURRENT_TIMESTAMP) "
        "ON CONFLICT(backend_id) DO UPDATE SET "
        "state = 'ready', "
        "total_count = excluded.total_count, "
        "finished_at = CURRENT_TIMESTAMP, "
        "last_error = '', "
        "updated_at = CURRENT_TIMESTAMP;";

    if (sqlite3_prepare_v2(
            database_.handle(),
            sql,
            -1,
            &stmt,
            nullptr) != SQLITE_OK)
    {
        return false;
    }

    bindText(stmt, 1, normalizeBackendId(backendId));
    sqlite3_bind_int(stmt, 2, std::max(0, totalCount));

    const bool ok =
        sqlite3_step(stmt) == SQLITE_DONE;

    sqlite3_finalize(stmt);

    return ok;
}

bool VdrRecordingCacheRepository::markRefreshFailed(
    const std::string& backendId,
    const std::string& errorMessage)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);

    if (!ensureSchema())
    {
        return false;
    }

    const int existingCount =
        countForBackend(backendId);

    sqlite3_stmt* stmt = nullptr;

    const char* sql =
        "INSERT INTO vdr_recording_cache_status ("
        "backend_id, state, total_count, started_at, finished_at, last_error, updated_at) "
        "VALUES (?, ?, ?, '', '', ?, CURRENT_TIMESTAMP) "
        "ON CONFLICT(backend_id) DO UPDATE SET "
        "state = excluded.state, "
        "total_count = excluded.total_count, "
        "last_error = excluded.last_error, "
        "updated_at = CURRENT_TIMESTAMP;";

    if (sqlite3_prepare_v2(
            database_.handle(),
            sql,
            -1,
            &stmt,
            nullptr) != SQLITE_OK)
    {
        return false;
    }

    bindText(stmt, 1, normalizeBackendId(backendId));
    bindText(stmt, 2, existingCount > 0 ? "stale" : "error");
    sqlite3_bind_int(stmt, 3, existingCount);
    bindText(stmt, 4, errorMessage);

    const bool ok =
        sqlite3_step(stmt) == SQLITE_DONE;

    sqlite3_finalize(stmt);

    return ok;
}

VdrRecordingCacheStatus VdrRecordingCacheRepository::statusForBackend(
    const std::string& backendId) const
{
    const auto started = std::chrono::steady_clock::now();
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    const auto locked = std::chrono::steady_clock::now();
    auto prepared = locked, stepped = locked, finalized = locked;
    int stepRc = -1;
    bool counted = false;
    const auto reportSlowStatus = [&] {
        const auto finished = std::chrono::steady_clock::now();
        const auto us = [](auto elapsed) {
            return std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count();
        };
        if (us(finished - started) >= 250000)
            std::cerr << ("CORE_RECORDING_CACHE_STATUS mutex_wait_us=" +
                std::to_string(us(locked - started)) +
                " sqlite_read_us=" + std::to_string(us(finished - locked)) +
                " prepare_us=" + std::to_string(us(prepared - locked)) +
                " step_us=" + std::to_string(us(stepped - prepared)) +
                " finalize_us=" + std::to_string(us(finalized - stepped)) +
                " count_us=" + std::to_string(counted ? us(finished - finalized) : 0) +
                " step_rc=" + std::to_string(stepRc) + "\n");
    };

    VdrRecordingCacheStatus status;
    status.backendId = normalizeBackendId(backendId);

    sqlite3_stmt* stmt = nullptr;

    const char* sql =
        "SELECT state, total_count, started_at, finished_at, last_error "
        "FROM vdr_recording_cache_status "
        "WHERE backend_id = ?;";

    const int prepareRc = sqlite3_prepare_v2(
        statusReadDatabase_.handle(), sql, -1, &stmt, nullptr);
    prepared = std::chrono::steady_clock::now();
    if (prepareRc != SQLITE_OK)
    {
        stepped = finalized = prepared;
        counted = true;
        status.totalCount = countOn(statusReadDatabase_, status.backendId);
        status.state = status.totalCount > 0 ? "ready" : "empty";
        reportSlowStatus();
        return status;
    }

    bindText(stmt, 1, status.backendId);
    stepRc = sqlite3_step(stmt);
    stepped = std::chrono::steady_clock::now();
    const bool hasStatus = stepRc == SQLITE_ROW;
    if (hasStatus)
    {
        status.state = columnText(stmt, 0);
        status.totalCount = sqlite3_column_int(stmt, 1);
        status.startedAt = columnText(stmt, 2);
        status.finishedAt = columnText(stmt, 3);
        status.lastError = columnText(stmt, 4);
    }
    sqlite3_finalize(stmt);
    finalized = std::chrono::steady_clock::now();

    // A positive committed status already supplies the count. Only query
    // the catalog for missing/zero-count status rows, preserving fallback.
    counted = !hasStatus || status.totalCount <= 0;
    if (counted)
        status.totalCount = countOn(statusReadDatabase_, status.backendId);
    if (!hasStatus)
        status.state = status.totalCount > 0 ? "ready" : "empty";

    reportSlowStatus();
    return status;
}

bool VdrRecordingCacheRepository::warmBrowseSnapshotForBackend(
    const std::string& backendId) const
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);

    if (!const_cast<VdrRecordingCacheRepository*>(this)->ensureSchema())
    {
        return false;
    }

    return rebuildBrowseSnapshotFromPersistentCacheLocked(
        normalizeBackendId(backendId));
}

std::string VdrRecordingCacheRepository::publicFolderId(
    const std::string& backendId, const std::string& folderPath)
{
    // Non-path stable identifier, not a security token.
    std::string scoped = backendId;
    scoped.push_back('\0');
    scoped += folderPath;
    std::uint64_t one = UINT64_C(14695981039346656037);
    std::uint64_t two = UINT64_C(7809847782465536322);
    for (const unsigned char ch : scoped)
    {
        one = (one ^ ch) * UINT64_C(1099511628211);
        two = (two ^ ch) * UINT64_C(1099511628211);
    }
    std::ostringstream out;
    out << "fld1_" << std::hex << std::setfill('0')
        << std::setw(16) << one << std::setw(16) << two;
    return out.str();
}

std::vector<std::string> VdrRecordingCacheRepository::publicFolderAncestors(
    const std::string& backendId, const VdrRecording& recording)
{
    std::vector<std::string> ids;
    std::string path = folderPathForRecording(recording);
    while (!path.empty())
    {
        ids.push_back(publicFolderId(backendId, path));
        path = parentFolderPath(path);
    }
    return ids;
}

bool VdrRecordingCacheRepository::folderPageForBackendByPublicId(
    const std::string& backendId, const std::string& folderId,
    int limit, int offset, VdrRecordingFolderPage& page, bool homeCards) const
{
    if (!folderId.empty() &&
        (folderId.size() != 37U || folderId.rfind("fld1_", 0U) != 0U ||
         !std::all_of(folderId.begin() + 5, folderId.end(),
             [](char ch) { return (ch >= '0' && ch <= '9') ||
                                   (ch >= 'a' && ch <= 'f'); })))
        return false;
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    const std::string normalizedBackendId = normalizeBackendId(backendId);
    // This is the same indexed hierarchy used by Web Home.
    if (browseSnapshots_.find(normalizedBackendId) == browseSnapshots_.end())
        (void) folderPageForBackend(normalizedBackendId, "", 1, 0, true);
    const auto snapshot = browseSnapshots_.find(normalizedBackendId);
    if (snapshot == browseSnapshots_.end()) return false;
    std::string path;
    if (!folderId.empty())
    {
        bool found = false;
        for (const auto& item : snapshot->second.folders)
        {
            if (publicFolderId(normalizedBackendId, item.first) == folderId)
            {
                path = item.first;
                found = true;
                break;
            }
        }
        if (!found) return false;
    }
    page = folderPageForBackend(normalizedBackendId, path, limit, offset, homeCards);
    return true;
}

VdrRecordingFolderPage VdrRecordingCacheRepository::folderPageForBackend(
    const std::string& backendId,
    const std::string& folderPath,
    int limit,
    int offset,
    bool homeCards,
    bool seriesCovers) const
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);

    const std::string normalizedBackendId =
        normalizeBackendId(backendId);

    const std::string normalizedFolderPath =
        normalizeFolderPath(folderPath);

    VdrRecordingCacheStatus status =
        statusForBackend(normalizedBackendId);

    VdrRecordingFolderPage page;
    page.backendId = normalizedBackendId;
    page.path = normalizedFolderPath;
    page.parentPath = parentFolderPath(normalizedFolderPath);
    page.cacheState = status.state;
    page.totalCount = status.totalCount;
    page.limit = limit <= 0 ? 50 : std::min(limit, 200);
    page.offset = std::max(0, offset);

    auto snapshot = browseSnapshots_.find(normalizedBackendId);

    if (snapshot == browseSnapshots_.end())
    {
        if (!rebuildBrowseSnapshotFromPersistentCacheLocked(
                normalizedBackendId))
        {
            page.cacheReady = page.totalCount > 0;
            return page;
        }

        snapshot = browseSnapshots_.find(normalizedBackendId);
    }

    if (snapshot == browseSnapshots_.end())
    {
        page.cacheReady = page.totalCount > 0;
        return page;
    }

    if (page.totalCount <= 0)
    {
        page.totalCount = snapshot->second.totalCount;
    }

    if (page.cacheState == "empty" && page.totalCount > 0)
    {
        page.cacheState = "ready";
    }

    page.cacheReady = page.totalCount > 0;

    const auto folder =
        snapshot->second.folders.find(normalizedFolderPath);

    if (folder == snapshot->second.folders.end())
    {
        return page;
    }

    page.folderCount = static_cast<int>(folder->second.folders.size());
    page.recordingCount = static_cast<int>(folder->second.recordings.size());
    page.singleRecordingLeafCount = folder->second.singleRecordingLeafCount;
    const int folderStart = homeCards ? std::min(page.offset, page.folderCount) : 0;
    const int folderTake = homeCards
        ? std::min(page.limit, page.folderCount - folderStart)
        : page.folderCount;
    page.folders.assign(folder->second.folders.begin() + folderStart,
                        folder->second.folders.begin() + folderStart + folderTake);

    // Legacy Recordings shows representative covers only on a Series page.
    // Non-ASCII aliases not recognized here retain the browser's legacy fallback.
    std::string seriesName;
    if (seriesCovers && !homeCards)
    {
        for (const unsigned char c : lastSegment(normalizedFolderPath))
        {
            if (c >= 'A' && c <= 'Z') seriesName += static_cast<char>(c - 'A' + 'a');
            else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) seriesName += static_cast<char>(c);
        }
    }
    const bool legacySeries = seriesName == "serie" || seriesName == "serien" || seriesName == "series";

    // Only resolve embedded recording leaves within the requested card page.
    for (auto& child : page.folders)
    {
        const auto childFolder =
            snapshot->second.folders.find(child.path);

        if (childFolder == snapshot->second.folders.end()) continue;
        if (childFolder->second.folders.empty() &&
            childFolder->second.recordings.size() == 1)
        {
            child.singleRecordingLeaf = true;
            child.singleRecording = childFolder->second.recordings.front();
        }
        else if (((homeCards && !normalizedFolderPath.empty()) || legacySeries) &&
                 childFolder->second.hasRepresentative)
        {
            const auto& representativePath = childFolder->second.representativeFolderPath;
            // The old browser search has a four-descendant limit. If the
            // indexed first representative is deeper, retain that fallback.
            if (legacySeries && std::count(representativePath.begin(), representativePath.end(), '/') -
                    std::count(child.path.begin(), child.path.end(), '/') > 4) continue;
            const auto representative = snapshot->second.folders.find(representativePath);
            if (representative != snapshot->second.folders.end() &&
                !representative->second.recordings.empty())
            {
                child.hasRepresentativeRecording = true;
                child.representativeRecording = representative->second.recordings.front();
            }
        }
    }

    const int recordingStart = homeCards
        ? std::max(0, page.offset - page.folderCount) : page.offset;
    const int recordingLimit = homeCards ? page.limit - folderTake : page.limit;
    const int end = recordingStart < page.recordingCount
        ? recordingStart + std::min(recordingLimit, page.recordingCount - recordingStart)
        : recordingStart;

    if (recordingStart < page.recordingCount)
    {
        for (int index = recordingStart; index < end; ++index)
        {
            page.recordings.push_back(
                folder->second.recordings.at(
                    static_cast<std::size_t>(index)));
        }
    }

    return page;
}

void VdrRecordingCacheRepository::storeBrowseSnapshotLocked(
    const std::string& normalizedBackendId,
    const std::vector<VdrRecording>& recordings) const
{
    BrowseBackendSnapshot snapshot;
    snapshot.folders[""] = BrowseFolderSnapshot{};

    const std::vector<VdrRecording> uniqueRecordings =
        uniqueRecordingsByNormalizedPath(recordings);

    snapshot.totalCount =
        static_cast<int>(uniqueRecordings.size());

    std::map<std::string, std::map<std::string, int>> folderCounts;

    for (const VdrRecording& recording : uniqueRecordings)
    {
        const std::string recordingFolder =
            folderPathForRecording(recording);

        snapshot.folders[recordingFolder]
            .recordings.push_back(recording);

        std::vector<std::string> parentSegments;

        for (const std::string& segment : splitPath(recordingFolder))
        {
            const std::string parentPath =
                joinPath(parentSegments);

            parentSegments.push_back(segment);

            const std::string childPath =
                joinPath(parentSegments);

            snapshot.folders[parentPath];
            snapshot.folders[childPath];
            folderCounts[parentPath][childPath] += 1;
        }
    }

    for (const auto& parent : folderCounts)
    {
        auto& folder = snapshot.folders[parent.first];

        for (const auto& child : parent.second)
        {
            VdrRecordingFolderEntry entry;
            entry.path = child.first;
            entry.name = lastSegment(child.first);
            entry.recordingCount = child.second;
            folder.folders.push_back(entry);
        }
    }

    for (auto& folder : snapshot.folders)
    {
        std::sort(
            folder.second.folders.begin(),
            folder.second.folders.end(),
            [](const VdrRecordingFolderEntry& left,
               const VdrRecordingFolderEntry& right)
            {
                return left.name < right.name;
            });

        std::sort(
            folder.second.recordings.begin(),
            folder.second.recordings.end(),
            [](const VdrRecording& left,
               const VdrRecording& right)
            {
                if (left.title != right.title)
                {
                    return left.title < right.title;
                }

                return left.path < right.path;
            });
    }

    // Count embedded leaves once per snapshot, not by expanding every
    // child on each paginated request.
    for (auto& folder : snapshot.folders)
        for (const auto& child : folder.second.folders)
        {
            const auto found = snapshot.folders.find(child.path);
            if (found != snapshot.folders.end() && found->second.folders.empty() &&
                found->second.recordings.size() == 1U)
                ++folder.second.singleRecordingLeafCount;
        }

    // Descendants sort after their prefix, so reverse order computes the
    // existing direct-first, alphabetically ordered representative once.
    // Store only the owning folder path, not copies of episode metadata.
    for (auto it = snapshot.folders.rbegin(); it != snapshot.folders.rend(); ++it)
    {
        auto& folder = it->second;
        if (!folder.recordings.empty())
        {
            folder.hasRepresentative = true;
            folder.representativeFolderPath = it->first;
            continue;
        }
        for (const auto& child : folder.folders)
        {
            const auto found = snapshot.folders.find(child.path);
            if (found == snapshot.folders.end() || !found->second.hasRepresentative) continue;
            folder.hasRepresentative = true;
            folder.representativeFolderPath = found->second.representativeFolderPath;
            break;
        }
    }

    browseSnapshots_[normalizedBackendId] =
        std::move(snapshot);
}

bool VdrRecordingCacheRepository::rebuildBrowseSnapshotFromPersistentCacheLocked(
    const std::string& normalizedBackendId) const
{
    const int expectedCount =
        countForBackend(normalizedBackendId);

    const std::vector<VdrRecording> recordings =
        findAllForBackend(normalizedBackendId);

    if (expectedCount > 0 && recordings.empty())
    {
        return false;
    }

    storeBrowseSnapshotLocked(
        normalizedBackendId,
        recordings);

    return true;
}

std::string VdrRecordingCacheRepository::normalizeBackendId(
    const std::string& backendId)
{
    if (backendId.empty())
    {
        return "default";
    }

    return backendId;
}

std::string VdrRecordingCacheRepository::normalizeFolderPath(
    const std::string& folderPath)
{
    return joinPath(splitPath(folderPath));
}

std::string VdrRecordingCacheRepository::parentFolderPath(
    const std::string& folderPath)
{
    std::vector<std::string> segments =
        splitPath(folderPath);

    if (segments.empty())
    {
        return "";
    }

    segments.pop_back();

    return joinPath(segments);
}

std::string VdrRecordingCacheRepository::cacheKeyForRecording(
    const VdrRecording& recording)
{
    return recordingDeduplicationKey(recording);
}

std::string VdrRecordingCacheRepository::folderPathForRecording(
    const VdrRecording& recording)
{
    std::string path =
        recording.path.empty()
            ? recording.backendNativeId
            : recording.path;

    std::vector<std::string> segments =
        splitPath(path);


    if (!segments.empty())
    {
        if (endsWith(segments.back(), ".rec") ||
            segments.size() > 1)
        {
            segments.pop_back();
        }

        return joinPath(segments);
    }

    std::vector<std::string> titleSegments =
        splitPath(recording.title);


    if (titleSegments.size() > 1)
    {
        titleSegments.pop_back();
        return joinPath(titleSegments);
    }

    return "";
}
