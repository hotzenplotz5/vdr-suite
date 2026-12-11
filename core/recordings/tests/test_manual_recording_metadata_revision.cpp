#include "Database.h"
#include "MetadataRepository.h"

#include <sqlite3.h>

#include <cassert>
#include <cstring>
#include <map>
#include <string>

namespace
{
ManualRecordingMetadataPerson person(
    const std::string& externalId,
    const std::string& name,
    const std::string& characterName,
    int ordinal)
{
    ManualRecordingMetadataPerson value;
    value.providerId = "tmdb";
    value.externalNamespace = "person";
    value.externalId = externalId;
    value.name = name;
    value.role = "actor";
    value.characterName = characterName;
    value.ordinal = ordinal;
    return value;
}

ManualRecordingMetadataSelection selection(
    const std::string& resourceKey,
    const std::string& externalId,
    const std::string& title,
    int expectedRevision)
{
    ManualRecordingMetadataSelection value;
    value.backendId = "default";
    value.resourceKey = resourceKey;
    value.providerId = "tmdb";
    value.externalNamespace = "movie";
    value.externalId = externalId;
    value.mediaType = "movie";
    value.title = title;
    value.originalTitle = title + " original";
    value.overview = "Manual selection";
    value.releaseDate = "2020-01-01";
    value.actorRef = "user:test-admin";
    value.expectedRevision = expectedRevision;
    value.castComplete = true;
    return value;
}

int scalar(sqlite3* database, const std::string& sql)
{
    sqlite3_stmt* statement = nullptr;
    assert(sqlite3_prepare_v2(
        database,
        sql.c_str(),
        -1,
        &statement,
        nullptr) == SQLITE_OK);
    assert(sqlite3_step(statement) == SQLITE_ROW);
    const int value = sqlite3_column_int(statement, 0);
    sqlite3_finalize(statement);
    return value;
}

struct IdentityQueryTrace
{
    int queries = 0;
    int maxSteps = 0;
};

int traceIdentityQuery(unsigned kind, void* context, void* statement, void*)
{
    if (kind != SQLITE_TRACE_PROFILE || !context || !statement) return 0;
    auto* stmt = static_cast<sqlite3_stmt*>(statement);
    const char* sql = sqlite3_sql(stmt);
    if (!sql || !std::strstr(sql, "FROM vdr_recording_cache") ||
        !std::strstr(sql, "ORDER BY") || !std::strstr(sql, "LIMIT 1")) return 0;
    auto& trace = *static_cast<IdentityQueryTrace*>(context);
    ++trace.queries;
    const int steps = sqlite3_stmt_status(stmt, SQLITE_STMTSTATUS_VM_STEP, 0);
    if (steps > trace.maxSteps) trace.maxSteps = steps;
    return 0;
}

struct SqlTraceState
{
    int manualBatchReads = 0;
    int manualSchemaStatements = 0;
    int peopleReads = 0;
    int profileReads = 0;
    int unscopedProfileReads = 0;
};

int traceSql(
    unsigned int traceKind,
    void* context,
    void* statement,
    void*)
{
    if (traceKind != SQLITE_TRACE_STMT ||
        context == nullptr || statement == nullptr)
        return 0;

    const char* sql = sqlite3_sql(static_cast<sqlite3_stmt*>(statement));
    if (sql == nullptr) return 0;

    SqlTraceState& state = *static_cast<SqlTraceState*>(context);
    if (std::strstr(sql, "FROM suite_metadata_manual_assignment_values v") &&
        std::strstr(sql, "LEFT JOIN suite_metadata_recording_person_relations r"))
        state.manualBatchReads += 1;
    if (std::strstr(
            sql,
            "CREATE TABLE IF NOT EXISTS suite_metadata_manual_assignment_values"))
        state.manualSchemaStatements += 1;
    if (std::strstr(sql, "SELECT r.person_entity_id,p.provider_id"))
        state.peopleReads += 1;
    if (std::strstr(sql, "FROM suite_metadata_person_profiles") ||
        std::strstr(sql, "JOIN suite_metadata_person_profiles"))
        state.profileReads += 1;
    if (std::strstr(sql, "FROM suite_metadata_person_profiles;"))
        state.unscopedProfileReads += 1;
    return 0;
}
}

int main()
{
    Database database;
    assert(database.open(":memory:"));
    assert(database.execute(
        "CREATE TABLE vdr_recording_cache("
        "backend_id TEXT NOT NULL,"
        "cache_key TEXT NOT NULL,"
        "backend_native_id TEXT NOT NULL,"
        "PRIMARY KEY(backend_id,cache_key));"
        "CREATE INDEX idx_vdr_recording_cache_backend_native_id "
        "ON vdr_recording_cache(backend_id,backend_native_id);"
        "INSERT INTO vdr_recording_cache(backend_id,cache_key,backend_native_id) "
        "VALUES('default','video/example.rec','/video/example.rec');"
        "INSERT INTO vdr_recording_cache(backend_id,cache_key,backend_native_id) "
        "VALUES('default','video/other.rec','/video/other.rec');"));

    MetadataRepository repository(database);

    ManualRecordingMetadataSelection firstSelection = selection(
        "/video/example.rec",
        "100",
        "Example",
        0);
    firstSelection.people.push_back(person(
        "31", "Tom Hanks", "Forrest Gump", 0));
    firstSelection.people.push_back(person(
        "32", "Robin Wright", "Jenny Curran", 1));

    ManualRecordingMetadataAssignment first;
    assert(repository.assignManualRecordingMetadata(firstSelection, first));
    assert(first.found);
    assert(first.revision == 1);
    assert(first.resourceKey == "video/example.rec");
    assert(first.castComplete);
    assert(first.people.size() == 2U);
    assert(first.people[0].externalId == "31");
    assert(first.people[0].characterName == "Forrest Gump");
    assert(first.people[1].ordinal == 1);

    ManualRecordingMetadataSelection sharedSelection = selection(
        "/video/other.rec",
        "101",
        "Other",
        0);
    sharedSelection.people.push_back(person(
        "31", "Tom Hanks", "Captain Miller", 0));
    ManualRecordingMetadataAssignment shared;
    assert(repository.assignManualRecordingMetadata(sharedSelection, shared));
    assert(shared.found);
    assert(shared.people.size() == 1U);
    assert(shared.people[0].metadataEntityId == first.people[0].metadataEntityId);

    // Regression: retired target bindings must never re-enter batch projection.
    ManualRecordingMetadataSelection retiredSelection = selection(
        "/video/retired.rec",
        "102",
        "Retired",
        0);
    ManualRecordingMetadataAssignment retired;
    assert(repository.assignManualRecordingMetadata(
        retiredSelection,
        retired));
    assert(retired.found);
    assert(database.execute(
        "UPDATE suite_metadata_target_bindings "
        "SET lifecycle_state='retired' "
        "WHERE metadata_target_id='" +
        retired.metadataTargetId +
        "';"));
    assert(scalar(
        database.handle(),
        "SELECT COUNT(*) FROM suite_metadata_person_values;") == 2);
    assert(scalar(
        database.handle(),
        "SELECT COUNT(*) FROM suite_metadata_entity_external_ids "
        "WHERE provider_id='tmdb' AND external_namespace='person' "
        "AND external_id='31';") == 1);

    ManualRecordingMetadataSelection replacementSelection = selection(
        "/video/example.rec",
        "200",
        "Replacement",
        first.revision);
    replacementSelection.people.push_back(person(
        "33", "Gary Sinise", "Lieutenant Dan Taylor", 0));
    ManualRecordingMetadataAssignment replacement;
    assert(repository.assignManualRecordingMetadata(
        replacementSelection,
        replacement));
    assert(replacement.found);
    assert(replacement.revision == 2);
    assert(replacement.externalId == "200");
    assert(replacement.people.size() == 1U);
    assert(replacement.people[0].externalId == "33");
    assert(scalar(
        database.handle(),
        "SELECT COUNT(*) FROM suite_metadata_recording_person_relations;") == 4);
    assert(scalar(
        database.handle(),
        "SELECT COUNT(*) FROM suite_metadata_assignments "
        "WHERE assignment_state='superseded';") == 1);

    ManualRecordingMetadataAssignment stale;
    assert(!repository.assignManualRecordingMetadata(
        selection("/video/example.rec", "300", "Stale", first.revision),
        stale));
    assert(!stale.found);

    {
        MetadataRepository restarted(database);
        const ManualRecordingMetadataAssignment current =
            restarted.getManualRecordingMetadata(
                "default",
                "/video/example.rec");
        assert(current.found);
        assert(current.revision == replacement.revision);
        assert(current.externalId == "200");
        assert(current.people.size() == 1U);
        assert(current.people[0].name == "Gary Sinise");

        const ManualRecordingMetadataAssignment other =
            restarted.getManualRecordingMetadata(
                "default",
                "/video/other.rec");
        assert(other.found);
        assert(other.people.size() == 1U);
        assert(other.people[0].metadataEntityId == first.people[0].metadataEntityId);
    }

    ManualRecordingMetadataAssignment withdrawn;
    assert(repository.withdrawManualRecordingMetadata(
        "default",
        "/video/example.rec",
        "user:test-admin",
        replacement.revision,
        withdrawn));
    assert(!repository.getManualRecordingMetadata(
        "default",
        "/video/example.rec").found);
    assert(scalar(
        database.handle(),
        "SELECT COUNT(*) FROM suite_metadata_recording_person_relations;") == 4);
    assert(scalar(
        database.handle(),
        "SELECT COUNT(*) FROM suite_metadata_manual_assignment_withdrawals;") == 1);

    SqlTraceState traceState;
    assert(sqlite3_trace_v2(
        database.handle(),
        SQLITE_TRACE_STMT,
        traceSql,
        &traceState) == SQLITE_OK);

    const std::map<std::string, ManualRecordingMetadataAssignment> batch =
        repository.getManualRecordingMetadataForBackend("default");
    assert(batch.count("/video/example.rec") == 0);
    assert(batch.count("video/example.rec") == 0);
    assert(batch.count("/video/other.rec") == 1);
    assert(batch.count("video/other.rec") == 1);
    assert(batch.count("/video/retired.rec") == 0);
    assert(batch.count("video/retired.rec") == 0);
    assert(batch.at("/video/other.rec").people.size() == 1U);
    assert(batch.at("video/other.rec").people[0].externalId == "31");
    assert(traceState.manualBatchReads == 1);
    assert(traceState.manualSchemaStatements == 0);

    traceState = {};
    const auto narrowBatch =
        repository.getManualRecordingMetadataForBackend("default", false);
    assert(narrowBatch.size() == batch.size());
    for (const auto& entry : batch)
    {
        const auto& narrow = narrowBatch.at(entry.first);
        assert(narrow.metadataAssignmentId == entry.second.metadataAssignmentId);
        assert(narrow.title == entry.second.title);
        assert(narrow.revision == entry.second.revision);
        assert(narrow.people.empty());
    }
    assert(traceState.manualBatchReads == 0);
    assert(traceState.peopleReads == 0 && traceState.profileReads == 0);
    assert(traceState.manualSchemaStatements == 0);

    sqlite3_trace_v2(database.handle(), 0, nullptr, nullptr);

    // P7: actual MetadataRepository facade creates the manual person-profile
    // table, index and schema marker; keep a prior reference byte-identical
    // through independent SQLite backup and fresh C++ initialization.
    // Public read facade invokes the private profile-schema initializer.
    assert(!repository.getManualRecordingMetadataForBackend("default").empty());
    assert(database.execute(
        "INSERT INTO suite_metadata_person_profiles "
        "(provider_id,external_namespace,external_id,profile_reference,"
        "local_path,updated_at) VALUES "
        "('tmdb','person','p7_profile_prior','p7-old-reference',"
        "'','2000-01-01');"));
    assert(scalar(database.handle(),
        "SELECT count(*) FROM suite_metadata_person_profiles "
        "WHERE external_id='p7_profile_prior' "
        "AND profile_reference='p7-old-reference' "
        "AND updated_at='2000-01-01';") == 1);
    assert(scalar(database.handle(),
        "SELECT count(*) FROM sqlite_master WHERE type='index' "
        "AND name='idx_suite_metadata_person_profiles_path';") == 1);
    assert(scalar(database.handle(),
        "SELECT count(*) FROM suite_metadata_schema_versions "
        "WHERE version=9;") == 1);
    assert(scalar(database.handle(),
        "SELECT count(*) FROM pragma_foreign_key_check;") == 0);


    // Public detail and artwork GET must see the exact persisted profile
    // used by Web, without initializing schema or materializing an image.
    assert(database.execute(
        "INSERT INTO suite_metadata_person_profiles "
        "(provider_id,external_namespace,external_id,profile_reference,local_path) VALUES "
        "('tmdb','person','31','cached-profile',"
        "'/var/cache/vdr-suite/recording-metadata/posters/person31.jpg');"));
    const int changesBefore = sqlite3_total_changes(database.handle());
    SqlTraceState imageTrace;
    assert(sqlite3_trace_v2(database.handle(), SQLITE_TRACE_STMT,
        traceSql, &imageTrace) == SQLITE_OK);
    const auto narrowWeb = repository.getManualRecordingMetadata(
        "default", "/video/other.rec", false);
    assert(narrowWeb.found && narrowWeb.relationshipLocked && narrowWeb.people.empty());
    assert(imageTrace.peopleReads == 0 && imageTrace.profileReads == 0);
    const auto fullWeb = repository.getManualRecordingMetadata(
        "default", "/video/other.rec");
    assert(fullWeb.found && fullWeb.people.size() == 1U);
    assert(fullWeb.people[0].profileReference == "cached-profile");
    assert(imageTrace.peopleReads == 1 && imageTrace.profileReads > 0);
    assert(imageTrace.unscopedProfileReads == 0);
    imageTrace = {};
    assert(database.execute("PRAGMA query_only=ON;"));
    const auto narrowReadOnly = repository.getManualRecordingMetadataReadOnly(
        "default", "/video/other.rec", false);
    assert(narrowReadOnly.found && narrowReadOnly.people.empty());
    assert(narrowReadOnly.metadataAssignmentId == narrowWeb.metadataAssignmentId);
    assert(imageTrace.peopleReads == 0 && imageTrace.profileReads == 0);
    const auto readOnly = repository.getManualRecordingMetadataReadOnly(
        "default", "/video/other.rec");
    assert(readOnly.found && readOnly.people.size() == 1U);
    assert(readOnly.people[0].name == "Tom Hanks");
    assert(readOnly.people[0].profileReference == "cached-profile");
    assert(readOnly.people[0].profilePath ==
        "/var/cache/vdr-suite/recording-metadata/posters/person31.jpg");
    assert(readOnly.posterReference == narrowWeb.posterReference);
    assert(readOnly.revision == narrowWeb.revision);
    assert(imageTrace.peopleReads == 1 && imageTrace.profileReads > 0);
    assert(sqlite3_trace_v2(database.handle(), 0, nullptr, nullptr) == SQLITE_OK);
    assert(!repository.getManualRecordingMetadataReadOnly(
        "default", "/video/example.rec").found);
    assert(!repository.getManualRecordingMetadataReadOnly(
        "other", "/video/other.rec").found);
    assert(sqlite3_total_changes(database.handle()) == changesBefore);
    assert(database.execute("PRAGMA query_only=OFF;"));

    // Real production identity lookup on a backend-sized cache. An exact
    // cache key must win over a different row's native alias; the backend
    // predicate must exclude an identical alias in another backend.
    assert(database.execute(
        "WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i+1 FROM n WHERE i<1125) "
        "INSERT INTO vdr_recording_cache SELECT 'default','dummy-'||i,'native-'||i FROM n;"
        "INSERT INTO vdr_recording_cache VALUES('default','/video/other.rec','collision-native');"
        "INSERT INTO vdr_recording_cache VALUES('foreign','foreign-key','/video/other.rec');"));
    IdentityQueryTrace identityTrace;
    assert(sqlite3_trace_v2(database.handle(), SQLITE_TRACE_PROFILE,
        traceIdentityQuery, &identityTrace) == SQLITE_OK);
    // Exact key has no assignment and must not silently resolve to the
    // existing selected native-alias assignment for video/other.rec.
    assert(!repository.getManualRecordingMetadataReadOnly(
        "default", "/video/other.rec", false).found);
    const auto exact = repository.getManualRecordingMetadataReadOnly(
        "default", "video/other.rec", false);
    assert(exact.found && exact.metadataAssignmentId == narrowWeb.metadataAssignmentId);
    assert(!repository.getManualRecordingMetadataReadOnly(
        "foreign", "/video/other.rec", false).found);
    assert(sqlite3_trace_v2(database.handle(), 0, nullptr, nullptr) == SQLITE_OK);
    assert(identityTrace.queries == 3 && identityTrace.maxSteps < 200);
    assert(database.execute(
        "DELETE FROM vdr_recording_cache WHERE cache_key='/video/other.rec';"));

    Database recovered;
    assert(recovered.open(":memory:"));
    sqlite3_backup* recovery =
        sqlite3_backup_init(recovered.handle(), "main",
                            database.handle(), "main");
    assert(recovery != nullptr);
    assert(sqlite3_backup_step(recovery, -1) == SQLITE_DONE);
    assert(sqlite3_backup_finish(recovery) == SQLITE_OK);
    MetadataRepository reopened(recovered);
    assert(!reopened.getManualRecordingMetadataForBackend("default").empty());
    assert(!reopened.getManualRecordingMetadataForBackend("default").empty());
    assert(scalar(recovered.handle(),
        "SELECT count(*) FROM suite_metadata_person_profiles "
        "WHERE provider_id='tmdb' AND external_namespace='person' "
        "AND external_id='p7_profile_prior' "
        "AND profile_reference='p7-old-reference' AND local_path='' "
        "AND updated_at='2000-01-01';") == 1);
    assert(scalar(recovered.handle(),
        "SELECT count(*) FROM sqlite_master WHERE type='index' AND "
        "name='idx_suite_metadata_person_profiles_path';") == 1);
    assert(scalar(recovered.handle(),
        "SELECT count(*) FROM suite_metadata_schema_versions "
        "WHERE version=9;") == 1);
    assert(scalar(recovered.handle(),
        "SELECT count(*) FROM pragma_foreign_key_check;") == 0);

    database.close();
    return 0;
}
