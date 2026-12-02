#include "EpgEventRepository.h"

#include "Database.h"

#include <sqlite3.h>

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <unordered_set>
#include <vector>

namespace
{
void reportSlowEpgWrite(
    const char* phase, std::size_t events,
    std::chrono::steady_clock::time_point waitStarted,
    std::chrono::steady_clock::time_point transactionStarted)
{
    const auto finished = std::chrono::steady_clock::now();
    const auto waitMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        transactionStarted - waitStarted).count();
    const auto transactionMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        finished - transactionStarted).count();
    // Attribute successful writes to their existing EPG owner without
    // changing transaction or normal slow-diagnostic behavior.
    static const bool trace = [] {
        const char* value = std::getenv("VDR_SUITE_CORE_PERF_TRACE");
        return value && value[0] == '1' && value[1] == '\0';
    }();
    if (trace) {
        try {
            const std::string prefix = std::string("CORE_PERF phase=sqlite.epg.") + phase;
            const auto waitUs = std::chrono::duration_cast<std::chrono::microseconds>(
                transactionStarted - waitStarted).count();
            const auto transactionUs = std::chrono::duration_cast<std::chrono::microseconds>(
                finished - transactionStarted).count();
            std::cerr << (prefix + ".lease_wait duration_us=" +
                         std::to_string(waitUs) + "\n");
            std::cerr << (prefix + ".transaction duration_us=" +
                         std::to_string(transactionUs) + "\n");
        } catch (...) {
            // Optional instrumentation must not change the stored outcome.
        }
    }
    if (waitMs < 1000 && transactionMs < 1000) return;
    std::cerr << "CACHE_DB_PHASE_SLOW component=epg phase=" << phase
              << " wait_ms=" << waitMs
              << " transaction_ms=" << transactionMs
              << " items=" << events << std::endl;
}

std::string columnText(sqlite3_stmt* stmt, int column)
{
    const unsigned char* text = sqlite3_column_text(stmt, column);

    if (!text)
    {
        return {};
    }

    return reinterpret_cast<const char*>(text);
}

void bindText(sqlite3_stmt* stmt, int index, const std::string& value)
{
    sqlite3_bind_text(
        stmt,
        index,
        value.c_str(),
        -1,
        SQLITE_TRANSIENT);
}

std::string joinContentDescriptors(
    const std::vector<std::string>& descriptors)
{
    std::ostringstream output;

    for (std::size_t index = 0; index < descriptors.size(); ++index)
    {
        if (index > 0)
        {
            output << '\n';
        }

        output << descriptors.at(index);
    }

    return output.str();
}

std::vector<std::string> splitContentDescriptors(
    const std::string& serialized)
{
    std::vector<std::string> descriptors;
    std::istringstream input(serialized);
    std::string line;

    while (std::getline(input, line))
    {
        if (!line.empty())
        {
            descriptors.push_back(line);
        }
    }

    return descriptors;
}

std::string stableEventId(const VdrEvent& event)
{
    if (!event.id.empty())
    {
        return event.id;
    }

    return event.channelId + ":" + event.startTime + ":" + event.title;
}

VdrEvent readEvent(sqlite3_stmt* stmt)
{
    VdrEvent event;

    event.id = columnText(stmt, 0);
    event.channelId = columnText(stmt, 1);
    event.title = columnText(stmt, 2);
    event.subtitle = columnText(stmt, 3);
    event.description = columnText(stmt, 4);
    event.startTime = columnText(stmt, 5);
    event.endTime = columnText(stmt, 6);
    event.durationSeconds = sqlite3_column_int(stmt, 7);
    event.parentalRating = sqlite3_column_int(stmt, 8);
    event.contentDescriptors = splitContentDescriptors(columnText(stmt, 9));

    return event;
}

std::vector<VdrEvent> readEvents(sqlite3_stmt* stmt)
{
    std::vector<VdrEvent> events;

    while (sqlite3_step(stmt) == SQLITE_ROW)
    {
        events.push_back(readEvent(stmt));
    }

    return events;
}

std::vector<std::string> splitChannelIdsParameter(
    const std::string& channelId)
{
    std::vector<std::string> result;
    std::istringstream input(channelId);
    std::string item;

    while (std::getline(input, item, ','))
    {
        if (!item.empty())
        {
            result.push_back(item);
        }
    }

    return result;
}

std::string sqlPlaceholders(std::size_t count)
{
    std::ostringstream output;

    for (std::size_t index = 0; index < count; ++index)
    {
        if (index > 0)
        {
            output << ", ";
        }

        output << "?";
    }

    return output.str();
}

std::string eventCacheKey(
    const std::string& channelId,
    const std::string& eventId)
{
    return channelId + '\x1f' + eventId;
}

bool upsertEvents(
    sqlite3* database,
    const std::string& backendId,
    const std::vector<VdrEvent>& events)
{
    sqlite3_stmt* statement = nullptr;
    const char* sql =
        "INSERT INTO epg_events ("
        "backend_id, channel_id, event_id, title, subtitle, description, "
        "start_time, end_time, duration_seconds, parental_rating, "
        "content_descriptors, updated_at) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, CURRENT_TIMESTAMP) "
        "ON CONFLICT(backend_id, channel_id, event_id) DO UPDATE SET "
        "title = excluded.title, "
        "subtitle = excluded.subtitle, "
        "description = excluded.description, "
        "start_time = excluded.start_time, "
        "end_time = excluded.end_time, "
        "duration_seconds = excluded.duration_seconds, "
        "parental_rating = excluded.parental_rating, "
        "content_descriptors = excluded.content_descriptors, "
        "updated_at = CURRENT_TIMESTAMP "
        "WHERE epg_events.title IS NOT excluded.title "
        "OR epg_events.subtitle IS NOT excluded.subtitle "
        "OR epg_events.description IS NOT excluded.description "
        "OR epg_events.start_time IS NOT excluded.start_time "
        "OR epg_events.end_time IS NOT excluded.end_time "
        "OR epg_events.duration_seconds IS NOT excluded.duration_seconds "
        "OR epg_events.parental_rating IS NOT excluded.parental_rating "
        "OR epg_events.content_descriptors "
        "IS NOT excluded.content_descriptors;";

    if (sqlite3_prepare_v2(
            database,
            sql,
            -1,
            &statement,
            nullptr) != SQLITE_OK)
    {
        return false;
    }

    // Native source ID presence is not reconstructible from a cached
    // fallback key. Keep it as separate additive evidence, without
    // changing the epg_events table layout used by older code.
    sqlite3_stmt* evidence = nullptr;
    const char* evidenceSql =
        "INSERT INTO epg_event_id_source_evidence ("
        "backend_id,channel_id,event_id,source_id_present) "
        "VALUES (?,?,?,?) "
        "ON CONFLICT(backend_id,channel_id,event_id) DO UPDATE SET "
        "source_id_present=excluded.source_id_present "
        "WHERE epg_event_id_source_evidence.source_id_present "
        "IS NOT excluded.source_id_present;";
    if (sqlite3_prepare_v2(
            database, evidenceSql, -1, &evidence, nullptr) != SQLITE_OK)
    {
        sqlite3_finalize(statement);
        return false;
    }

    for (const VdrEvent& event : events)
    {
        if (event.channelId.empty())
        {
            continue;
        }

        sqlite3_reset(statement);
        sqlite3_clear_bindings(statement);

        const std::string cacheId = stableEventId(event);
        bindText(statement, 1, backendId);
        bindText(statement, 2, event.channelId);
        bindText(statement, 3, cacheId);
        bindText(statement, 4, event.title);
        bindText(statement, 5, event.subtitle);
        bindText(statement, 6, event.description);
        bindText(statement, 7, event.startTime);
        bindText(statement, 8, event.endTime);
        sqlite3_bind_int(statement, 9, event.durationSeconds);
        sqlite3_bind_int(statement, 10, event.parentalRating);
        bindText(
            statement,
            11,
            joinContentDescriptors(event.contentDescriptors));

        if (sqlite3_step(statement) != SQLITE_DONE)
        {
            sqlite3_finalize(evidence);
            sqlite3_finalize(statement);
            return false;
        }
        sqlite3_reset(evidence);
        sqlite3_clear_bindings(evidence);
        bindText(evidence, 1, backendId);
        bindText(evidence, 2, event.channelId);
        bindText(evidence, 3, cacheId);
        sqlite3_bind_int(evidence, 4, event.id.empty() ? 0 : 1);
        if (sqlite3_step(evidence) != SQLITE_DONE)
        {
            sqlite3_finalize(evidence);
            sqlite3_finalize(statement);
            return false;
        }
    }

    const bool originalOk = sqlite3_finalize(statement) == SQLITE_OK;
    const bool evidenceOk = sqlite3_finalize(evidence) == SQLITE_OK;
    return originalOk && evidenceOk;
}

// Prepared once for one authoritative replacement transaction. Preserve
// per-key statement order (including metadata lifecycle transitions), but
// never repeat schema discovery or SQL compilation for every expired event.
bool removeDependentRows(
    Database& database,
    const std::string& backendId,
    const std::vector<EpgEventCacheKey>& keys)
{
    if (keys.empty()) return true;
    using Statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;
    std::vector<Statement> statements;
    const auto prepare = [&](const std::string& sql) {
        sqlite3_stmt* raw = nullptr;
        const int rc = sqlite3_prepare_v2(
            database.handle(), sql.c_str(), -1, &raw, nullptr);
        Statement statement(raw, sqlite3_finalize);
        if (rc != SQLITE_OK) return false;
        statements.push_back(std::move(statement));
        return true;
    };

    for (const char* table : {
             "epg_event_artwork",
             "epg_scraper_metadata_cache",
             "epg_scraper_metadata_images",
             "epg_scraper_metadata_people"})
    {
        if (database.tableExists(table) &&
            !prepare(std::string("DELETE FROM ") + table +
                " WHERE backend_id=? AND channel_id=? AND event_id=?;"))
            return false;
    }

    const bool hasBindings = database.tableExists("suite_metadata_target_bindings");
    if (hasBindings)
    {
        if (database.tableExists("suite_metadata_genre_assignments") &&
            !prepare(
                "UPDATE suite_metadata_genre_assignments "
                "SET assignment_state='stale',updated_at=CURRENT_TIMESTAMP "
                "WHERE metadata_target_id IN ("
                "SELECT metadata_target_id FROM suite_metadata_target_bindings "
                "WHERE backend_id=? AND target_type='program-event' "
                "AND channel_id=? AND native_id=?"
                ") AND assignment_state IN ('active','unknown','conflict','missing');"))
            return false;

        if (database.tableExists("suite_metadata_targets") &&
            !prepare(
                "UPDATE suite_metadata_targets "
                "SET lifecycle_state='retired',updated_at=CURRENT_TIMESTAMP "
                "WHERE metadata_target_id IN ("
                "SELECT metadata_target_id FROM suite_metadata_target_bindings "
                "WHERE backend_id=? AND target_type='program-event' "
                "AND channel_id=? AND native_id=?"
                ");"))
            return false;

        if (!prepare(
                "UPDATE suite_metadata_target_bindings "
                "SET lifecycle_state='retired',updated_at=CURRENT_TIMESTAMP "
                "WHERE backend_id=? AND target_type='program-event' "
                "AND channel_id=? AND native_id=?;"))
            return false;
    }
    if (!prepare(
            "DELETE FROM epg_events "
            "WHERE backend_id=? AND channel_id=? AND event_id=?;"))
        return false;

    for (const auto& key : keys)
    {
        for (const auto& statement : statements)
        {
            auto* stmt = statement.get();
            if (sqlite3_reset(stmt) != SQLITE_OK ||
                sqlite3_clear_bindings(stmt) != SQLITE_OK ||
                sqlite3_bind_text(stmt, 1, backendId.c_str(), -1, SQLITE_TRANSIENT) != SQLITE_OK ||
                sqlite3_bind_text(stmt, 2, key.channelId.c_str(), -1, SQLITE_TRANSIENT) != SQLITE_OK ||
                sqlite3_bind_text(stmt, 3, key.eventId.c_str(), -1, SQLITE_TRANSIENT) != SQLITE_OK ||
                sqlite3_step(stmt) != SQLITE_DONE)
                return false;
        }
    }
    return true;
}


}

EpgEventRepository::EpgEventRepository(Database& database)
    : database_(database)
{
}

bool EpgEventRepository::ensureSchema()
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);

    return database_.execute(
        "CREATE TABLE IF NOT EXISTS epg_events ("
        "backend_id TEXT NOT NULL,"
        "channel_id TEXT NOT NULL,"
        "event_id TEXT NOT NULL,"
        "title TEXT NOT NULL,"
        "subtitle TEXT NOT NULL DEFAULT '',"
        "description TEXT NOT NULL DEFAULT '',"
        "start_time TEXT NOT NULL,"
        "end_time TEXT NOT NULL,"
        "duration_seconds INTEGER NOT NULL DEFAULT 0,"
        "parental_rating INTEGER NOT NULL DEFAULT 0,"
        "content_descriptors TEXT NOT NULL DEFAULT '',"
        "created_at TEXT DEFAULT CURRENT_TIMESTAMP,"
        "updated_at TEXT DEFAULT CURRENT_TIMESTAMP,"
        "PRIMARY KEY (backend_id, channel_id, event_id)"
        ");"
        "CREATE INDEX IF NOT EXISTS idx_epg_events_backend_time "
        "ON epg_events (backend_id, start_time, end_time);"
        "CREATE INDEX IF NOT EXISTS idx_epg_events_backend_channel_time "
        "ON epg_events (backend_id, channel_id, start_time, end_time);"
        "CREATE INDEX IF NOT EXISTS idx_epg_events_backend_end_epoch "
        "ON epg_events (backend_id,CAST(end_time AS INTEGER),"
        "CAST(start_time AS INTEGER),channel_id,event_id);"
        "CREATE INDEX IF NOT EXISTS idx_epg_events_backend_title "
        "ON epg_events (backend_id, title);"
        "CREATE TABLE IF NOT EXISTS epg_event_id_source_evidence ("
        "backend_id TEXT NOT NULL,"
        "channel_id TEXT NOT NULL,"
        "event_id TEXT NOT NULL,"
        "source_id_present INTEGER NOT NULL CHECK(source_id_present IN(0,1)),"
        "PRIMARY KEY (backend_id,channel_id,event_id));"
        "CREATE TRIGGER IF NOT EXISTS epg_event_id_source_evidence_cleanup "
        "AFTER DELETE ON epg_events BEGIN "
        "DELETE FROM epg_event_id_source_evidence "
        "WHERE backend_id=OLD.backend_id "
        "AND channel_id=OLD.channel_id AND event_id=OLD.event_id; "
        "END;");
}

bool EpgEventRepository::upsertEventsForBackend(
    const std::string& backendId,
    const std::vector<VdrEvent>& events)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);

    if (!ensureSchema())
    {
        return false;
    }

    if (events.empty())
    {
        return true;
    }

    const auto waitStarted = std::chrono::steady_clock::now();
    auto transactionLease = database_.acquireTransactionLease();
    const auto transactionStarted = std::chrono::steady_clock::now();
    if (!database_.execute("BEGIN IMMEDIATE TRANSACTION;"))
    {
        return false;
    }

    if (!upsertEvents(
            database_.handle(),
            normalizeBackendId(backendId),
            events))
    {
        database_.execute("ROLLBACK;");
        return false;
    }

    if (!database_.execute("COMMIT;"))
    {
        database_.execute("ROLLBACK;");
        return false;
    }

    reportSlowEpgWrite("upsert", events.size(), waitStarted, transactionStarted);
    return true;
}

EpgAuthoritativeWindowResult
EpgEventRepository::replaceAuthoritativeWindowForBackend(
    const std::string& backendId,
    const std::string& fromTime,
    const std::string& untilTime,
    const std::vector<std::string>& authoritativeChannelIds,
    const std::vector<VdrEvent>& events)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    EpgAuthoritativeWindowResult result;

    if (!ensureSchema() ||
        fromTime.empty() ||
        untilTime.empty() ||
        authoritativeChannelIds.empty())
    {
        return result;
    }

    const std::string normalizedBackendId = normalizeBackendId(backendId);
    std::set<std::string> authoritativeChannels(
        authoritativeChannelIds.begin(),
        authoritativeChannelIds.end());
    authoritativeChannels.erase("");

    if (authoritativeChannels.empty())
    {
        return result;
    }

    // Membership only: retirement order still comes from the ordered SQL
    // result. Avoid a tree node and logarithmic lookup for every event.
    std::unordered_set<std::string> incoming;
    incoming.reserve(events.size());
    for (const VdrEvent& event : events)
    {
        if (authoritativeChannels.find(event.channelId) !=
            authoritativeChannels.end())
        {
            incoming.insert(eventCacheKey(
                event.channelId,
                stableEventId(event)));
        }
    }

    const auto waitStarted = std::chrono::steady_clock::now();
    auto transactionLease = database_.acquireTransactionLease();
    const auto transactionStarted = std::chrono::steady_clock::now();
    if (!database_.execute("BEGIN IMMEDIATE TRANSACTION;"))
    {
        return result;
    }

    std::string selectSql =
        "SELECT channel_id,event_id FROM epg_events "
        "WHERE backend_id=? "
        "AND CAST(end_time AS INTEGER)>CAST(? AS INTEGER) "
        "AND CAST(start_time AS INTEGER)<CAST(? AS INTEGER) "
        "AND channel_id IN (" +
        sqlPlaceholders(authoritativeChannels.size()) +
        ") ORDER BY channel_id,event_id;";

    sqlite3_stmt* selectStatement = nullptr;
    if (sqlite3_prepare_v2(
            database_.handle(),
            selectSql.c_str(),
            -1,
            &selectStatement,
            nullptr) != SQLITE_OK)
    {
        database_.execute("ROLLBACK;");
        return result;
    }

    int bindIndex = 1;
    bindText(selectStatement, bindIndex++, normalizedBackendId);
    bindText(selectStatement, bindIndex++, fromTime);
    bindText(selectStatement, bindIndex++, untilTime);
    for (const std::string& channelId : authoritativeChannels)
    {
        bindText(selectStatement, bindIndex++, channelId);
    }

    int selectResult;
    while ((selectResult = sqlite3_step(selectStatement)) == SQLITE_ROW)
    {
        EpgEventCacheKey key;
        key.channelId = columnText(selectStatement, 0);
        key.eventId = columnText(selectStatement, 1);
        if (incoming.find(eventCacheKey(key.channelId, key.eventId)) ==
            incoming.end())
        {
            result.removedEvents.push_back(key);
        }
    }
    const int selectFinalized = sqlite3_finalize(selectStatement);
    if (selectResult != SQLITE_DONE || selectFinalized != SQLITE_OK)
    {
        database_.execute("ROLLBACK;");
        result.removedEvents.clear();
        return result;
    }

    if (!upsertEvents(database_.handle(), normalizedBackendId, events))
    {
        database_.execute("ROLLBACK;");
        result.removedEvents.clear();
        return result;
    }

    if (!removeDependentRows(database_, normalizedBackendId, result.removedEvents))
    {
        database_.execute("ROLLBACK;");
        result.removedEvents.clear();
        return result;
    }

    if (!database_.execute("COMMIT;"))
    {
        database_.execute("ROLLBACK;");
        result.removedEvents.clear();
        return result;
    }

    result.stored = true;
    reportSlowEpgWrite(
        "authoritative_window", events.size(), waitStarted, transactionStarted);
    return result;
}

bool EpgEventRepository::containsEventForBackend(
    const std::string& backendId,
    const std::string& channelId,
    const std::string& eventId) const
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);

    if (channelId.empty() || eventId.empty())
    {
        return false;
    }

    sqlite3_stmt* statement = nullptr;
    const char* sql =
        "SELECT 1 FROM epg_events "
        "WHERE backend_id=? AND channel_id=? AND event_id=? LIMIT 1;";
    if (sqlite3_prepare_v2(
            database_.handle(),
            sql,
            -1,
            &statement,
            nullptr) != SQLITE_OK)
    {
        return false;
    }

    bindText(statement, 1, normalizeBackendId(backendId));
    bindText(statement, 2, channelId);
    bindText(statement, 3, eventId);
    const bool found = sqlite3_step(statement) == SQLITE_ROW;
    sqlite3_finalize(statement);
    return found;
}


bool EpgEventRepository::hasSourceEventIdForBackend(
    const std::string& backendId,
    const std::string& channelId,
    const std::string& eventId) const
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (backendId.empty() || channelId.empty() || eventId.empty())
        return false;

    // Inner join prevents stale evidence from validating a removed event.
    // Unknown historical rows fail closed until re-observed from source.
    sqlite3_stmt* statement = nullptr;
    const char* sql =
        "SELECT e.source_id_present FROM epg_event_id_source_evidence e "
        "INNER JOIN epg_events v "
        "ON v.backend_id=e.backend_id AND v.channel_id=e.channel_id "
        "AND v.event_id=e.event_id "
        "WHERE e.backend_id=? AND e.channel_id=? AND e.event_id=?;";
    if (sqlite3_prepare_v2(
            database_.handle(), sql, -1, &statement,
            nullptr) != SQLITE_OK)
        return false;
    bindText(statement, 1, normalizeBackendId(backendId));
    bindText(statement, 2, channelId);
    bindText(statement, 3, eventId);
    const bool present =
        sqlite3_step(statement) == SQLITE_ROW &&
        sqlite3_column_int(statement, 0) == 1;
    sqlite3_finalize(statement);
    return present;
}


std::optional<VdrEvent> EpgEventRepository::findSourceEventForBackend(
    const std::string& backendId,
    const std::string& channelId,
    const std::string& nativeEventId) const
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (backendId.empty() || backendId.size() > 128U ||
        channelId.empty() || channelId.size() > 160U ||
        nativeEventId.empty() || nativeEventId.size() > 160U)
        return std::nullopt;

    // One scoped query binds both the actual cached EPG row and durable
    // evidence that the source supplied its ID. Never resolve an event
    // through its title, starting time, or a generated fallback cache key.
    static constexpr const char* Sql =
        "SELECT v.event_id,v.channel_id,v.title,v.subtitle,v.description,"
        "v.start_time,v.end_time,v.duration_seconds,v.parental_rating,"
        "v.content_descriptors "
        "FROM epg_events v "
        "INNER JOIN epg_event_id_source_evidence e "
        "ON e.backend_id=v.backend_id AND e.channel_id=v.channel_id "
        "AND e.event_id=v.event_id "
        "WHERE v.backend_id=? AND v.channel_id=? AND v.event_id=? "
        "AND e.source_id_present=1 LIMIT 2;";
    sqlite3_stmt* statement = nullptr;
    if (sqlite3_prepare_v2(database_.handle(), Sql, -1,
            &statement, nullptr) != SQLITE_OK)
        return std::nullopt;

    bindText(statement, 1, normalizeBackendId(backendId));
    bindText(statement, 2, channelId);
    bindText(statement, 3, nativeEventId);
    std::optional<VdrEvent> event;
    if (sqlite3_step(statement) == SQLITE_ROW)
    {
        VdrEvent observed = readEvent(statement);
        // One row must terminate successfully. An unexpected duplicate,
        // database error or malformed source observation fails closed.
        if (sqlite3_step(statement) == SQLITE_DONE &&
            observed.id == nativeEventId &&
            observed.channelId == channelId &&
            !observed.title.empty() &&
            !observed.startTime.empty() &&
            !observed.endTime.empty())
            event = std::move(observed);
    }
    sqlite3_finalize(statement);
    return event;
}

std::vector<VdrEvent> EpgEventRepository::findNowNextForBackend(
    const std::string& backendId,
    const std::string& channelId,
    const std::string& fromTime,
    int eventLimit) const
{
    return findWindowForBackend(
        backendId,
        channelId,
        fromTime,
        "",
        eventLimit);
}

std::vector<VdrEvent>
EpgEventRepository::findNowNextPerChannelForBackend(
    const std::string& backendId,
    const std::string& channelId,
    const std::string& fromTime,
    int perChannelLimit) const
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);

    if (fromTime.empty() || perChannelLimit <= 0)
    {
        return {};
    }

    const std::vector<std::string> channelIds =
        splitChannelIdsParameter(channelId);

    if (channelIds.empty())
    {
        return {};
    }

    // Rank only cache identities so large programme descriptions and
    // content descriptors never enter the per-channel window sort.
    // The final key lookup stays inside the same SQLite statement/snapshot.
    std::string sql =
        "WITH ranked AS ("
        "SELECT backend_id, channel_id, event_id, "
        "ROW_NUMBER() OVER ("
        "PARTITION BY channel_id "
        "ORDER BY CAST(start_time AS INTEGER) ASC, event_id ASC"
        ") AS channel_row "
        "FROM epg_events "
        "WHERE backend_id = ? "
        "AND CAST(end_time AS INTEGER) > CAST(? AS INTEGER) "
        "AND channel_id IN (" +
        sqlPlaceholders(channelIds.size()) +
        ")"
        ") "
        "SELECT e.event_id, e.channel_id, e.title, e.subtitle, e.description, "
        "e.start_time, e.end_time, e.duration_seconds, e.parental_rating, "
        "e.content_descriptors "
        "FROM ranked r JOIN epg_events e "
        "ON e.backend_id=r.backend_id AND e.channel_id=r.channel_id "
        "AND e.event_id=r.event_id "
        "WHERE r.channel_row <= ? "
        "ORDER BY CAST(e.start_time AS INTEGER) ASC, "
        "e.channel_id ASC, e.event_id ASC;";

    sqlite3_stmt* statement = nullptr;

    if (sqlite3_prepare_v2(
            database_.handle(),
            sql.c_str(),
            -1,
            &statement,
            nullptr) != SQLITE_OK)
    {
        return {};
    }

    int bindIndex = 1;

    bindText(
        statement,
        bindIndex++,
        normalizeBackendId(backendId));

    bindText(
        statement,
        bindIndex++,
        fromTime);

    for (const std::string& currentChannelId : channelIds)
    {
        bindText(
            statement,
            bindIndex++,
            currentChannelId);
    }

    sqlite3_bind_int(
        statement,
        bindIndex++,
        perChannelLimit);

    std::vector<VdrEvent> events =
        readEvents(statement);

    sqlite3_finalize(statement);

    return events;
}

std::vector<VdrEvent> EpgEventRepository::findWindowForBackend(
    const std::string& backendId,
    const std::string& channelId,
    const std::string& fromTime,
    const std::string& untilTime,
    int eventLimit,
    const std::string& afterStartTime,
    const std::string& afterEventId) const
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);

    // Fail closed when a caller only supplies half a cache row key.
    if (afterStartTime.empty() != afterEventId.empty()) return {};

    sqlite3_stmt* stmt = nullptr;

    const std::vector<std::string> channelIds =
        splitChannelIdsParameter(channelId);

    const bool hasChannels = !channelIds.empty();
    const bool hasUntil = !untilTime.empty();
    const bool hasLimit = eventLimit > 0;

    std::string sql =
        "SELECT event_id, channel_id, title, subtitle, description, "
        "start_time, end_time, duration_seconds, parental_rating, "
        "content_descriptors "
        "FROM epg_events "
        "WHERE backend_id = ? "
        "AND end_time > ? ";

    if (hasChannels)
    {
        sql += "AND channel_id IN (";
        sql += sqlPlaceholders(channelIds.size());
        sql += ") ";
    }

    if (hasUntil)
    {
        sql += "AND start_time < ? ";
    }

    if (!afterStartTime.empty())
    {
        // Identical starting times are disambiguated by the *cache* event
        // key, even when that ID lacks native EventID provenance.
        sql += "AND (start_time > ? OR "
               "(start_time = ? AND event_id > ?)) ";
    }

    sql += "ORDER BY start_time ASC, channel_id ASC, event_id ASC ";

    if (hasLimit)
    {
        sql += "LIMIT ?";
    }

    sql += ";";

    if (sqlite3_prepare_v2(
            database_.handle(),
            sql.c_str(),
            -1,
            &stmt,
            nullptr) != SQLITE_OK)
    {
        return {};
    }

    int bindIndex = 1;
    bindText(stmt, bindIndex++, normalizeBackendId(backendId));
    bindText(stmt, bindIndex++, fromTime);

    for (const std::string& currentChannelId : channelIds)
    {
        bindText(stmt, bindIndex++, currentChannelId);
    }

    if (hasUntil)
    {
        bindText(stmt, bindIndex++, untilTime);
    }

    if (!afterStartTime.empty())
    {
        bindText(stmt, bindIndex++, afterStartTime);
        bindText(stmt, bindIndex++, afterStartTime);
        bindText(stmt, bindIndex++, afterEventId);
    }

    if (hasLimit)
    {
        sqlite3_bind_int(stmt, bindIndex++, eventLimit);
    }

    std::vector<VdrEvent> events = readEvents(stmt);

    sqlite3_finalize(stmt);

    return events;
}

bool EpgEventRepository::hasWindowCursorAnchorForBackend(
    const std::string& backendId,
    const std::string& channelId,
    const std::string& fromTime,
    const std::string& untilTime,
    const std::string& startTime,
    const std::string& cacheEventId) const
{
    if (channelId.empty() || startTime.empty() || cacheEventId.empty())
        return false;
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    sqlite3_stmt* stmt = nullptr;
    const char* sql =
        "SELECT 1 FROM epg_events WHERE backend_id=? AND channel_id=? "
        "AND event_id=? AND start_time=? AND end_time>? "
        "AND start_time<? LIMIT 1;";
    if (sqlite3_prepare_v2(database_.handle(), sql, -1, &stmt, nullptr)
        != SQLITE_OK)
        return false;
    int index = 1;
    bindText(stmt, index++, normalizeBackendId(backendId));
    bindText(stmt, index++, channelId);
    bindText(stmt, index++, cacheEventId);
    bindText(stmt, index++, startTime);
    bindText(stmt, index++, fromTime);
    bindText(stmt, index++, untilTime);
    const bool found = sqlite3_step(stmt) == SQLITE_ROW;
    sqlite3_finalize(stmt);
    return found;
}

bool EpgEventRepository::deleteExpiredForBackend(
    const std::string& backendId,
    const std::string& beforeEndTime)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);

    sqlite3_stmt* stmt = nullptr;

    const char* sql =
        "DELETE FROM epg_events "
        "WHERE backend_id = ? AND end_time < ?;";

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
    bindText(stmt, 2, beforeEndTime);

    const bool ok = sqlite3_step(stmt) == SQLITE_DONE;

    sqlite3_finalize(stmt);

    return ok;
}

int EpgEventRepository::countForBackend(
    const std::string& backendId) const
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);

    sqlite3_stmt* stmt = nullptr;

    const char* sql =
        "SELECT COUNT(*) FROM epg_events WHERE backend_id = ?;";

    if (sqlite3_prepare_v2(
            database_.handle(),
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

std::string EpgEventRepository::normalizeBackendId(
    const std::string& backendId)
{
    if (backendId.empty())
    {
        return "default";
    }

    return backendId;
}
