#include "Database.h"
#include "EpgEventRepository.h"

#include <sqlite3.h>

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

static VdrEvent make_event(
    const std::string& id,
    const std::string& channelId,
    const std::string& title,
    const std::string& startTime,
    const std::string& endTime)
{
    VdrEvent event;

    event.id = id;
    event.channelId = channelId;
    event.title = title;
    event.subtitle = "subtitle-" + title;
    event.description = "description-" + title;
    event.startTime = startTime;
    event.endTime = endTime;
    event.durationSeconds = 100;
    event.parentalRating = 0;
    event.contentDescriptors = {"news", "test"};

    return event;
}

static void test_repository_is_backend_scoped()
{
    std::remove("/tmp/vdr-suite-epg-event-repository-test.db");

    Database database;
    assert(database.open("/tmp/vdr-suite-epg-event-repository-test.db"));

    EpgEventRepository repository(database);
    assert(repository.ensureSchema());
    assert(database.tableExists("epg_events"));

    const VdrEvent homeCurrent =
        make_event("event-1", "channel-1", "Home Current", "0900", "1100");
    const VdrEvent homeNext =
        make_event("event-2", "channel-1", "Home Next", "1200", "1300");
    const VdrEvent remoteCurrent =
        make_event("event-1", "channel-1", "Remote Current", "0900", "1100");

    assert(repository.upsertEventsForBackend(
        "home-vdr",
        std::vector<VdrEvent>{homeCurrent, homeNext}));
    assert(repository.upsertEventsForBackend(
        "parents-vdr",
        std::vector<VdrEvent>{remoteCurrent}));

    assert(repository.countForBackend("home-vdr") == 2);
    assert(repository.countForBackend("parents-vdr") == 1);

    const std::vector<VdrEvent> homeNowNext =
        repository.findNowNextForBackend(
            "home-vdr",
            "channel-1",
            "1000",
            2);

    assert(homeNowNext.size() == 2);
    assert(homeNowNext.at(0).id == "event-1");
    assert(homeNowNext.at(0).title == "Home Current");
    assert(homeNowNext.at(1).id == "event-2");
    assert(homeNowNext.at(1).title == "Home Next");

    const std::vector<VdrEvent> remoteNowNext =
        repository.findNowNextForBackend(
            "parents-vdr",
            "channel-1",
            "1000",
            2);

    assert(remoteNowNext.size() == 1);
    assert(remoteNowNext.at(0).id == "event-1");
    assert(remoteNowNext.at(0).title == "Remote Current");
}

static void test_upsert_updates_only_matching_backend()
{
    std::remove("/tmp/vdr-suite-epg-event-repository-upsert-test.db");

    Database database;
    assert(database.open("/tmp/vdr-suite-epg-event-repository-upsert-test.db"));

    EpgEventRepository repository(database);
    assert(repository.ensureSchema());

    assert(repository.upsertEventsForBackend(
        "home-vdr",
        std::vector<VdrEvent>{
            make_event("event-1", "channel-1", "Home Original", "0900", "1100")}));
    assert(repository.upsertEventsForBackend(
        "parents-vdr",
        std::vector<VdrEvent>{
            make_event("event-1", "channel-1", "Remote Original", "0900", "1100")}));

    assert(repository.upsertEventsForBackend(
        "home-vdr",
        std::vector<VdrEvent>{
            make_event("event-1", "channel-1", "Home Updated", "0900", "1100")}));

    const std::vector<VdrEvent> homeEvents =
        repository.findNowNextForBackend("home-vdr", "channel-1", "1000", 5);
    const std::vector<VdrEvent> remoteEvents =
        repository.findNowNextForBackend("parents-vdr", "channel-1", "1000", 5);

    assert(repository.countForBackend("home-vdr") == 1);
    assert(repository.countForBackend("parents-vdr") == 1);

    assert(homeEvents.size() == 1);
    assert(homeEvents.at(0).title == "Home Updated");

    assert(remoteEvents.size() == 1);
    assert(remoteEvents.at(0).title == "Remote Original");
}


static int scalar_int(Database& database, const std::string& sql)
{
    sqlite3_stmt* statement = nullptr;
    assert(sqlite3_prepare_v2(
        database.handle(),
        sql.c_str(),
        -1,
        &statement,
        nullptr) == SQLITE_OK);
    assert(sqlite3_step(statement) == SQLITE_ROW);
    const int value = sqlite3_column_int(statement, 0);
    sqlite3_finalize(statement);
    return value;
}

static std::string scalar_text(
    Database& database,
    const std::string& sql)
{
    sqlite3_stmt* statement = nullptr;
    assert(sqlite3_prepare_v2(
        database.handle(),
        sql.c_str(),
        -1,
        &statement,
        nullptr) == SQLITE_OK);
    assert(sqlite3_step(statement) == SQLITE_ROW);

    const unsigned char* value =
        sqlite3_column_text(statement, 0);

    const std::string result =
        value == nullptr
            ? std::string()
            : std::string(
                reinterpret_cast<const char*>(value));

    sqlite3_finalize(statement);
    return result;
}

static void test_unchanged_upsert_does_not_rewrite_row()
{
    const std::string filename =
        "/tmp/vdr-suite-epg-event-noop-upsert-test.db";

    std::remove(filename.c_str());

    Database database;
    assert(database.open(filename));

    EpgEventRepository repository(database);
    assert(repository.ensureSchema());

    const VdrEvent original = make_event(
        "event-1",
        "channel-1",
        "Original",
        "1000",
        "2000");

    assert(repository.upsertEventsForBackend(
        "default",
        {original}));

    assert(database.execute(
        "UPDATE epg_events "
        "SET updated_at='sentinel' "
        "WHERE backend_id='default' "
        "AND channel_id='channel-1' "
        "AND event_id='event-1';"));

    const int unchangedChangesBefore =
        sqlite3_total_changes(database.handle());

    assert(repository.upsertEventsForBackend(
        "default",
        {original}));

    assert(
        sqlite3_total_changes(database.handle()) ==
        unchangedChangesBefore);

    assert(scalar_text(
        database,
        "SELECT updated_at FROM epg_events "
        "WHERE backend_id='default' "
        "AND channel_id='channel-1' "
        "AND event_id='event-1';") == "sentinel");

    VdrEvent changed = original;
    changed.title = "Changed";

    const int changedChangesBefore =
        sqlite3_total_changes(database.handle());

    assert(repository.upsertEventsForBackend(
        "default",
        {changed}));

    assert(
        sqlite3_total_changes(database.handle()) ==
        changedChangesBefore + 1);

    assert(scalar_text(
        database,
        "SELECT title FROM epg_events "
        "WHERE backend_id='default' "
        "AND channel_id='channel-1' "
        "AND event_id='event-1';") == "Changed");

    assert(scalar_text(
        database,
        "SELECT updated_at FROM epg_events "
        "WHERE backend_id='default' "
        "AND channel_id='channel-1' "
        "AND event_id='event-1';") != "sentinel");
}

static bool query_plan_contains(
    Database& database,
    const std::string& sql,
    const std::string& expected)
{
    const std::string explainSql =
        "EXPLAIN QUERY PLAN " + sql;

    sqlite3_stmt* statement = nullptr;
    assert(sqlite3_prepare_v2(
        database.handle(),
        explainSql.c_str(),
        -1,
        &statement,
        nullptr) == SQLITE_OK);

    bool found = false;
    int result = SQLITE_ROW;

    while ((result = sqlite3_step(statement)) == SQLITE_ROW)
    {
        const unsigned char* detail =
            sqlite3_column_text(statement, 3);

        if (detail != nullptr &&
            std::string(
                reinterpret_cast<const char*>(detail))
                .find(expected) != std::string::npos)
        {
            found = true;
        }
    }

    assert(result == SQLITE_DONE);
    assert(sqlite3_finalize(statement) == SQLITE_OK);
    return found;
}

static void test_integer_window_uses_end_epoch_index()
{
    const std::string filename =
        "/tmp/vdr-suite-epg-event-epoch-index-test.db";

    std::remove(filename.c_str());

    Database database;
    assert(database.open(filename));

    EpgEventRepository repository(database);
    assert(repository.ensureSchema());

    assert(query_plan_contains(
        database,
        "SELECT channel_id,event_id,start_time,end_time,"
        "content_descriptors "
        "FROM epg_events "
        "WHERE backend_id='default' "
        "AND CAST(end_time AS INTEGER)>1000 "
        "AND CAST(start_time AS INTEGER)<2000 "
        "ORDER BY CAST(start_time AS INTEGER),"
        "channel_id,event_id;",
        "idx_epg_events_backend_end_epoch"));
}

static void test_authoritative_window_removes_only_missing_native_ids()
{
    std::remove("/tmp/vdr-suite-epg-authoritative-window-test.db");

    Database database;
    assert(database.open(
        "/tmp/vdr-suite-epg-authoritative-window-test.db"));

    EpgEventRepository repository(database);
    assert(repository.ensureSchema());
    assert(database.execute(
        "CREATE TABLE epg_event_artwork("
        "backend_id TEXT,channel_id TEXT,event_id TEXT,provider TEXT,path TEXT,"
        "width INTEGER,height INTEGER,resolved_at INTEGER,updated_at TEXT,"
        "PRIMARY KEY(backend_id,channel_id,event_id));"
        "CREATE TABLE epg_scraper_metadata_cache("
        "backend_id TEXT,channel_id TEXT,event_id TEXT,public_json TEXT,"
        "resolved_at INTEGER,updated_at TEXT,"
        "PRIMARY KEY(backend_id,channel_id,event_id));"
        "CREATE TABLE epg_scraper_metadata_images("
        "backend_id TEXT,channel_id TEXT,event_id TEXT,kind TEXT,image_index INTEGER,"
        "provider TEXT,path TEXT,width INTEGER,height INTEGER,resolved_at INTEGER,"
        "updated_at TEXT,"
        "PRIMARY KEY(backend_id,channel_id,event_id,kind,image_index));"
        "CREATE TABLE epg_scraper_metadata_people("
        "backend_id TEXT,channel_id TEXT,event_id TEXT,ordinal INTEGER,role TEXT,"
        "name TEXT,name_folded TEXT,character_name TEXT,character_name_folded TEXT,"
        "PRIMARY KEY(backend_id,channel_id,event_id,ordinal));"
        "CREATE TABLE suite_metadata_targets("
        "metadata_target_id TEXT PRIMARY KEY,lifecycle_state TEXT,updated_at TEXT);"
        "CREATE TABLE suite_metadata_target_bindings("
        "metadata_target_id TEXT PRIMARY KEY,target_type TEXT,backend_id TEXT,"
        "resource_key TEXT,native_id TEXT,channel_id TEXT,start_time INTEGER,"
        "end_time INTEGER,lifecycle_state TEXT,updated_at TEXT);"
        "CREATE TABLE suite_metadata_genre_assignments("
        "metadata_target_id TEXT,assignment_state TEXT,updated_at TEXT);"));

    const VdrEvent oldEvent = make_event(
        "38845", "channel-1", "The Great Wall", "1000", "2000");
    const VdrEvent currentEvent = make_event(
        "39568", "channel-1", "The Great Wall", "1000", "2000");
    const VdrEvent outsideWindow = make_event(
        "outside", "channel-1", "Later", "3000", "4000");
    const VdrEvent otherChannel = make_event(
        "other", "channel-2", "Other", "1000", "2000");

    assert(repository.upsertEventsForBackend(
        "default",
        {oldEvent, outsideWindow, otherChannel}));
    assert(database.execute(
        "INSERT INTO epg_event_artwork VALUES("
        "'default','channel-1','38845','tvscraper','/tmp/old.jpg',1280,720,1,'old');"
        "INSERT INTO epg_scraper_metadata_cache VALUES("
        "'default','channel-1','38845','{}',1,'old');"
        "INSERT INTO epg_scraper_metadata_images VALUES("
        "'default','channel-1','38845','preferred',0,'tvscraper','/tmp/old.jpg',"
        "1280,720,1,'old');"
        "INSERT INTO epg_scraper_metadata_people VALUES("
        "'default','channel-1','38845',0,'actor','John Travolta','john travolta',"
        "'Vincent Vega','vincent vega');"
        "INSERT INTO suite_metadata_targets VALUES('target-old','active','old');"
        "INSERT INTO suite_metadata_target_bindings VALUES("
        "'target-old','program-event','default','channel-1\\n38845','38845',"
        "'channel-1',1000,2000,'active','old');"
        "INSERT INTO suite_metadata_genre_assignments VALUES("
        "'target-old','missing','old');"));

    const EpgAuthoritativeWindowResult result =
        repository.replaceAuthoritativeWindowForBackend(
            "default",
            "900",
            "2100",
            {"channel-1"},
            {currentEvent});

    assert(result.stored);
    assert(result.removedEvents.size() == 1);
    assert(result.removedEvents.front().eventId == "38845");
    assert(repository.containsEventForBackend(
        "default", "channel-1", "39568"));
    assert(!repository.containsEventForBackend(
        "default", "channel-1", "38845"));
    assert(repository.containsEventForBackend(
        "default", "channel-1", "outside"));
    assert(repository.containsEventForBackend(
        "default", "channel-2", "other"));
    assert(scalar_int(
        database,
        "SELECT COUNT(*) FROM epg_event_artwork WHERE event_id='38845';") == 0);
    assert(scalar_int(
        database,
        "SELECT COUNT(*) FROM epg_scraper_metadata_cache WHERE event_id='38845';") == 0);
    assert(scalar_int(
        database,
        "SELECT COUNT(*) FROM epg_scraper_metadata_images WHERE event_id='38845';") == 0);
    assert(scalar_int(
        database,
        "SELECT COUNT(*) FROM epg_scraper_metadata_people WHERE event_id='38845';") == 0);
    assert(scalar_int(
        database,
        "SELECT COUNT(*) FROM suite_metadata_target_bindings "
        "WHERE metadata_target_id='target-old' AND lifecycle_state='retired';") == 1);
    assert(scalar_int(
        database,
        "SELECT COUNT(*) FROM suite_metadata_genre_assignments "
        "WHERE metadata_target_id='target-old' AND assignment_state='stale';") == 1);
}

// A failed cleanup after an earlier key has been removed must restore the
// entire authoritative window and its dependent metadata/evidence.
static void test_authoritative_cleanup_reuses_statements_and_rolls_back_batch()
{
    Database db;
    assert(db.open(":memory:"));
    EpgEventRepository repo(db);
    assert(repo.ensureSchema());
    assert(db.execute(
        "CREATE TABLE epg_event_artwork("
        "backend_id TEXT,channel_id TEXT,event_id TEXT,"
        "PRIMARY KEY(backend_id,channel_id,event_id));"));
    std::vector<VdrEvent> events;
    for (int i = 0; i < 128; ++i)
        events.push_back(make_event("old-" + std::to_string(i), "ch", "Old", "1000", "2000"));
    assert(repo.upsertEventsForBackend("home", events));
    assert(repo.upsertEventsForBackend("remote", {events.front()}));
    assert(db.execute(
        "INSERT INTO epg_event_artwork SELECT backend_id,channel_id,event_id FROM epg_events;"
        "CREATE TRIGGER fail_second_cleanup BEFORE DELETE ON epg_event_artwork "
        "WHEN OLD.backend_id='home' AND OLD.event_id='old-1' "
        "BEGIN SELECT RAISE(ABORT,'injected cleanup failure'); END;"));
    const auto replacement = make_event("new", "ch", "New", "1000", "2000");
    const auto failed = repo.replaceAuthoritativeWindowForBackend(
        "home", "900", "2100", {"ch"}, {replacement});
    assert(!failed.stored && failed.removedEvents.empty());
    assert(repo.countForBackend("home") == 128);
    assert(repo.countForBackend("remote") == 1);
    assert(!repo.containsEventForBackend("home", "ch", "new"));
    assert(repo.hasSourceEventIdForBackend("home", "ch", "old-0"));
    assert(scalar_int(db, "SELECT COUNT(*) FROM epg_event_artwork;") == 129);

    assert(db.execute("DROP TRIGGER fail_second_cleanup;"));
    // Count statement preparations via SQLite's authorizer. It is called
    // while compiling DELETE statements, not for each sqlite3_step.
    int artworkDeletePreparations = 0;
    assert(sqlite3_set_authorizer(db.handle(),
        [](void* data, int action, const char* table, const char*, const char*, const char*) {
            if (action == SQLITE_DELETE && table && std::string(table) == "epg_event_artwork")
                ++*static_cast<int*>(data);
            return SQLITE_OK;
        }, &artworkDeletePreparations) == SQLITE_OK);
    const auto stored = repo.replaceAuthoritativeWindowForBackend(
        "home", "900", "2100", {"ch"}, {replacement});
    assert(sqlite3_set_authorizer(db.handle(), nullptr, nullptr) == SQLITE_OK);
    assert(stored.stored && stored.removedEvents.size() == 128);
    assert(artworkDeletePreparations == 1);
    assert(repo.countForBackend("home") == 1);
    assert(repo.countForBackend("remote") == 1);
    assert(repo.containsEventForBackend("home", "ch", "new"));
    assert(!repo.hasSourceEventIdForBackend("home", "ch", "old-0"));
    assert(scalar_int(db, "SELECT COUNT(*) FROM epg_event_artwork;") == 1);
    std::cout << "EPG_AUTHORITATIVE_CLEANUP_PREPARE_ONCE_ATOMIC_BATCH=PASS\n";
}

static void test_now_next_per_channel_is_bounded()
{
    const std::string filename =
        "/tmp/vdr-suite-epg-event-per-channel-test.db";

    std::remove(filename.c_str());

    Database database;
    assert(database.open(filename));

    EpgEventRepository repository(database);
    assert(repository.ensureSchema());

    assert(repository.upsertEventsForBackend(
        "home-vdr",
        {
            make_event(
                "ch1-expired",
                "channel-1",
                "Channel 1 Expired",
                "0500",
                "0900"),
            make_event(
                "ch1-current",
                "channel-1",
                "Channel 1 Current",
                "1000",
                "2000"),
            make_event(
                "ch1-next",
                "channel-1",
                "Channel 1 Next",
                "2000",
                "3000"),
            make_event(
                "ch1-later",
                "channel-1",
                "Channel 1 Later",
                "3000",
                "4000"),
            make_event(
                "ch2-current",
                "channel-2",
                "Channel 2 Current",
                "1100",
                "2100"),
            make_event(
                "ch2-next",
                "channel-2",
                "Channel 2 Next",
                "2100",
                "3100"),
            make_event(
                "ch2-later",
                "channel-2",
                "Channel 2 Later",
                "3100",
                "4100")
        }));

    assert(repository.upsertEventsForBackend(
        "parents-vdr",
        {
            make_event(
                "remote-current",
                "channel-1",
                "Remote Current",
                "1000",
                "2000")
        }));

    const std::vector<VdrEvent> twoPerChannel =
        repository.findNowNextPerChannelForBackend(
            "home-vdr",
            "channel-1,channel-2",
            "1500",
            2);

    assert(twoPerChannel.size() == 4);

    int channel1Count = 0;
    int channel2Count = 0;

    bool channel1Current = false;
    bool channel1Next = false;
    bool channel2Current = false;
    bool channel2Next = false;

    for (const VdrEvent& event : twoPerChannel)
    {
        assert(event.id != "ch1-expired");
        assert(event.id != "ch1-later");
        assert(event.id != "ch2-later");
        assert(event.id != "remote-current");

        if (event.channelId == "channel-1")
        {
            ++channel1Count;
            channel1Current =
                channel1Current ||
                event.id == "ch1-current";
            channel1Next =
                channel1Next ||
                event.id == "ch1-next";
        }

        if (event.channelId == "channel-2")
        {
            ++channel2Count;
            channel2Current =
                channel2Current ||
                event.id == "ch2-current";
            channel2Next =
                channel2Next ||
                event.id == "ch2-next";
        }
    }

    assert(channel1Count == 2);
    assert(channel2Count == 2);

    assert(channel1Current);
    assert(channel1Next);
    assert(channel2Current);
    assert(channel2Next);

    const std::vector<VdrEvent> onePerChannel =
        repository.findNowNextPerChannelForBackend(
            "home-vdr",
            "channel-1,channel-2",
            "1500",
            1);

    assert(onePerChannel.size() == 2);

    for (const VdrEvent& event : onePerChannel)
    {
        assert(
            event.id == "ch1-current" ||
            event.id == "ch2-current");
    }

    assert(
        repository.findNowNextPerChannelForBackend(
            "home-vdr",
            "channel-1,channel-2",
            "1500",
            0).empty());

    assert(
        repository.findNowNextPerChannelForBackend(
            "home-vdr",
            "",
            "1500",
            2).empty());
}

static void test_now_next_identity_projection_preserves_numeric_order()
{
    Database database;
    assert(database.open(":memory:"));
    EpgEventRepository repository(database);
    assert(repository.ensureSchema());
    auto first = make_event("a", "ch1", "First", "90", "120");
    first.description = std::string(4096, 'x');
    first.parentalRating = 12;
    const auto tied = make_event("b", "ch1", "Tied", "090", "130");
    const auto later = make_event("c", "ch1", "Later", "100", "140");
    const auto expired = make_event("expired", "ch1", "Expired", "50", "90");
    const auto other = make_event("a", "ch2", "Other channel", "95", "125");
    assert(repository.upsertEventsForBackend("home", {later, tied, first, expired, other}));
    assert(repository.upsertEventsForBackend("foreign", {
        make_event("a", "ch1", "Foreign payload", "90", "120")
    }));
    const auto rows = repository.findNowNextPerChannelForBackend(
        "home", "ch2,ch1,ch1,missing", "90", 2);
    assert(rows.size() == 3);
    assert(rows[0].id == "a" && rows[0].channelId == "ch1");
    assert(rows[0].title == first.title && rows[0].subtitle == first.subtitle);
    assert(rows[0].description == first.description);
    assert(rows[0].startTime == first.startTime && rows[0].endTime == first.endTime);
    assert(rows[0].parentalRating == first.parentalRating);
    assert(rows[0].durationSeconds == first.durationSeconds);
    assert(rows[0].contentDescriptors == first.contentDescriptors);
    assert(rows[1].id == "b" && rows[1].channelId == "ch1");
    assert(rows[2].id == "a" && rows[2].channelId == "ch2");
    const auto larger = repository.findNowNextPerChannelForBackend(
        "home", "ch1,ch2", "90", 3);
    assert(larger.size() == 4 && larger.back().id == "c");
}

static void test_window_and_cleanup_are_backend_scoped()
{
    std::remove("/tmp/vdr-suite-epg-event-repository-window-test.db");

    Database database;
    assert(database.open("/tmp/vdr-suite-epg-event-repository-window-test.db"));

    EpgEventRepository repository(database);
    assert(repository.ensureSchema());

    assert(repository.upsertEventsForBackend(
        "home-vdr",
        std::vector<VdrEvent>{
            make_event("old", "channel-1", "Old", "0800", "0900"),
            make_event("current", "channel-1", "Current", "0900", "1100"),
            make_event("next", "channel-1", "Next", "1200", "1300")}));

    assert(repository.upsertEventsForBackend(
        "parents-vdr",
        std::vector<VdrEvent>{
            make_event("remote-current", "channel-1", "Remote Current", "0900", "1100")}));

    const std::vector<VdrEvent> window =
        repository.findWindowForBackend(
            "home-vdr",
            "channel-1",
            "1000",
            "1150",
            10);

    assert(window.size() == 1);
    assert(window.at(0).id == "current");

    assert(repository.deleteExpiredForBackend("home-vdr", "1150"));
    assert(repository.countForBackend("home-vdr") == 1);
    assert(repository.countForBackend("parents-vdr") == 1);

    const std::vector<VdrEvent> remainingHome =
        repository.findNowNextForBackend(
            "home-vdr",
            "channel-1",
            "1000",
            10);

    assert(remainingHome.size() == 1);
    assert(remainingHome.at(0).id == "next");
}


static void test_event_id_source_evidence_is_durable_and_fail_closed()
{
    const std::string filename =
        "/tmp/vdr-suite-epg-event-id-source-evidence-test.db";
    std::remove(filename.c_str());
    Database database;
    assert(database.open(filename));
    EpgEventRepository repository(database);
    assert(repository.ensureSchema());
    assert(database.tableExists("epg_event_id_source_evidence"));
    const auto native = make_event("real-81234", "channel-1",
        "Native ID", "1000", "2000");
    const auto fallback = make_event("", "channel-1",
        "No native ID", "1000", "2000");
    // Legacy pre-upgrade rows must not be reclassified as native.
    assert(database.execute(
        "INSERT INTO epg_events "
        "(backend_id,channel_id,event_id,title,start_time,end_time) "
        "VALUES ('default','channel-1','legacy','Old','1000','2000');"));
    assert(!repository.hasSourceEventIdForBackend(
        "default", "channel-1", "legacy"));
    assert(repository.upsertEventsForBackend(
        "default", {native, fallback}));
    const std::string synthetic = fallback.channelId + ":" +
        fallback.startTime + ":" + fallback.title;
    assert(repository.containsEventForBackend(
        "default", "channel-1", synthetic));
    assert(repository.hasSourceEventIdForBackend(
        "default", "channel-1", "real-81234"));
    assert(!repository.hasSourceEventIdForBackend(
        "default", "channel-1", synthetic));
    assert(!repository.hasSourceEventIdForBackend(
        "other", "channel-1", "real-81234"));
    assert(!repository.hasSourceEventIdForBackend(
        "default", "other", "real-81234"));

    // Upserts of unchanged values must not touch the existing EPG row
    // nor evidence (important to cache freshness and mutation hooks).
    const int unchanged = sqlite3_total_changes(database.handle());
    assert(repository.upsertEventsForBackend(
        "default", {native, fallback}));
    assert(sqlite3_total_changes(database.handle()) == unchanged);

    // A later observation cannot accidentally keep a positive signal
    // when the source ID becomes absent.
    const auto missingId = make_event("", "channel-1",
        "Native ID", "1000", "2000");
    assert(repository.upsertEventsForBackend(
        "default", {missingId}));
    assert(!repository.hasSourceEventIdForBackend(
        "default", "channel-1", missingId.channelId + ":" +
        missingId.startTime + ":" + missingId.title));
    assert(repository.hasSourceEventIdForBackend(
        "default", "channel-1", "real-81234"));

    // Native row deletion retires its evidence through a scoped trigger.
    assert(database.execute(
        "DELETE FROM epg_events WHERE backend_id='default' "
        "AND channel_id='channel-1' AND event_id='real-81234';"));
    assert(!repository.hasSourceEventIdForBackend(
        "default", "channel-1", "real-81234"));
    assert(scalar_int(database,
        "SELECT COUNT(*) FROM epg_event_id_source_evidence "
        "WHERE event_id='real-81234';") == 0);
}


static void test_exact_native_epg_event_read_respects_source_provenance()
{
    const std::string filename =
        "/tmp/vdr-suite-epg-exact-source-event-test.db";
    std::remove(filename.c_str());
    Database database;
    assert(database.open(filename));
    EpgEventRepository repository(database);
    assert(repository.ensureSchema());

    const auto original = make_event("real-81234", "ch-A",
        "Native Source", "1792222800", "1792226400");
    const auto synthetic = make_event("", "ch-A",
        "No Source ID", "1792222800", "1792226400");
    const auto otherChannel = make_event("real-81234", "ch-B",
        "Different Channel", "1792222800", "1792226400");
    assert(repository.upsertEventsForBackend("home",
        {original, synthetic, otherChannel}));
    assert(repository.upsertEventsForBackend("remote", {
        make_event("real-81234", "ch-A", "Remote VDR",
            "1792222800", "1792226400")}));

    auto exact = repository.findSourceEventForBackend(
        "home", "ch-A", "real-81234");
    assert(exact.has_value());
    assert(exact->title == "Native Source");
    assert(exact->description == "description-Native Source");
    assert(exact->startTime == original.startTime);
    assert(exact->endTime == original.endTime);

    const auto remote = repository.findSourceEventForBackend(
        "remote", "ch-A", "real-81234");
    assert(remote.has_value() && remote->title == "Remote VDR");
    const auto scoped = repository.findSourceEventForBackend(
        "home", "ch-B", "real-81234");
    assert(scoped.has_value() && scoped->title == "Different Channel");
    assert(!repository.findSourceEventForBackend(
        "other", "ch-A", "real-81234").has_value());
    assert(!repository.findSourceEventForBackend(
        "home", "ch-A", "unknown-id").has_value());
    assert(!repository.findSourceEventForBackend(
        "home", "ch-A", std::string(161, 'x')).has_value());
    assert(!repository.findSourceEventForBackend(
        "home", "ch-A", "").has_value());

    const std::string fallback = synthetic.channelId + ":" +
        synthetic.startTime + ":" + synthetic.title;
    assert(repository.containsEventForBackend("home", "ch-A", fallback));
    assert(!repository.findSourceEventForBackend(
        "home", "ch-A", fallback).has_value());

    assert(database.execute(
        "INSERT INTO epg_events "
        "(backend_id,channel_id,event_id,title,start_time,end_time) "
        "VALUES ('home','ch-A','legacy-no-proof','Old','100','200');"));
    assert(!repository.findSourceEventForBackend(
        "home", "ch-A", "legacy-no-proof").has_value());

    auto updated = original;
    updated.title = "Corrected Broadcast";
    assert(repository.upsertEventsForBackend("home", {updated}));
    exact = repository.findSourceEventForBackend(
        "home", "ch-A", "real-81234");
    assert(exact.has_value() && exact->title == updated.title);

    assert(database.execute(
        "DELETE FROM epg_events WHERE backend_id='home' "
        "AND channel_id='ch-A' AND event_id='real-81234';"));
    assert(!repository.findSourceEventForBackend(
        "home", "ch-A", "real-81234").has_value());
    assert(repository.findSourceEventForBackend(
        "remote", "ch-A", "real-81234").has_value());
}


static void test_epg_window_keyset_multi_day_and_stale_cursor()
{
    const std::string filename =
        "/tmp/vdr-suite-epg-keyset-pagination-test.db";
    std::remove(filename.c_str());
    Database db;
    assert(db.open(filename));
    EpgEventRepository repo(db);
    assert(repo.ensureSchema());
    const std::string from = "1791565200", until = "1791997200";
    const std::vector<VdrEvent> source = {
        make_event("a", "ch", "overlap", "1791565100", "1791568800"),
        make_event("b", "ch", "first", "1791565200", "1791568800"),
        make_event("c", "ch", "same-start", "1791565200", "1791568800"),
        make_event("d", "ch", "day-two", "1791651600", "1791655200"),
        make_event("e", "ch", "day-three", "1791738000", "1791741600"),
        make_event("f", "ch", "day-four", "1791824400", "1791828000"),
        make_event("z", "other-channel", "foreign-channel",
                   "1791651600", "1791655200")
    };
    assert(repo.upsertEventsForBackend("home", source));
    assert(repo.upsertEventsForBackend("remote", {
        make_event("foreign", "ch", "another-backend",
                   "1791651600", "1791655200")}));
    // The Legacy/Web EPG cache-window owner uses this same bounded service
    // query. Paging must preserve its titles, identity, order and timing.
    const auto webCacheReference =
        repo.findWindowForBackend("home", "ch", from, until, 20);
    assert(webCacheReference.size() == 6U);
    std::size_t referenceIndex = 0U;
    std::vector<std::string> collected;
    std::string afterStart, afterId;
    for (int page = 0; page < 8; ++page)
    {
        const auto rows = repo.findWindowForBackend(
            "home", "ch", from, until, 2, afterStart, afterId);
        assert(rows.size() <= 2U);
        if (rows.empty()) break;
        for (const auto& row : rows)
        {
            assert(referenceIndex < webCacheReference.size());
            const auto& reference = webCacheReference[referenceIndex++];
            assert(row.id == reference.id);
            assert(row.title == reference.title);
            assert(row.subtitle == reference.subtitle);
            assert(row.startTime == reference.startTime);
            assert(row.endTime == reference.endTime);
            collected.push_back(row.id);
        }
        afterStart = rows.back().startTime;
        afterId = rows.back().id;
        assert(repo.hasWindowCursorAnchorForBackend(
            "home", "ch", from, until, afterStart, afterId));
        assert(!repo.hasWindowCursorAnchorForBackend(
            "remote", "ch", from, until, afterStart, afterId));
        assert(!repo.hasWindowCursorAnchorForBackend(
            "home", "other-channel", from, until, afterStart, afterId));
    }
    assert((collected == std::vector<std::string>{
        "a", "b", "c", "d", "e", "f"}));
    assert(referenceIndex == webCacheReference.size());
    assert(repo.findWindowForBackend(
        "home", "ch", from, until, 2, afterStart, afterId).empty());
    assert(repo.findWindowForBackend(
        "home", "ch", "1791900000", until, 2).empty());
    assert(!repo.hasWindowCursorAnchorForBackend(
        "home", "ch", "1791900000", until, afterStart, afterId));
    assert(db.execute(
        "DELETE FROM epg_events WHERE backend_id='home' "
        "AND channel_id='ch' AND event_id='f';"));
    assert(!repo.hasWindowCursorAnchorForBackend(
        "home", "ch", from, until, afterStart, afterId));
    std::remove(filename.c_str());
}

static void test_separate_writer_preserves_core_read_transaction()
{
    const std::string filename =
        "/tmp/vdr-suite-epg-separate-writer-test.db";
    std::remove(filename.c_str());
    {
        Database core, writer;
        assert(core.open(filename));
        assert(core.execute("PRAGMA journal_mode=WAL;"));
        assert(writer.open(core.filename()));
        EpgEventRepository coreRepo(core), writerRepo(writer);
        assert(writerRepo.ensureSchema());
        assert(writerRepo.upsertEventsForBackend("home", {
            make_event("old", "ch", "Old", "1000", "2000")}));
        assert(writerRepo.upsertEventsForBackend("remote", {
            make_event("old", "ch", "Remote", "1000", "2000")}));

        assert(core.execute("BEGIN;"));
        assert(coreRepo.containsEventForBackend("home", "ch", "old"));
        const auto stored = writerRepo.replaceAuthoritativeWindowForBackend(
            "home", "900", "2100", {"ch"}, {
                make_event("new", "ch", "New", "1000", "2000")});
        assert(stored.stored && stored.removedEvents.size() == 1);
        assert(core.transactionActive());
        assert(!writer.transactionActive());
        assert(coreRepo.containsEventForBackend("home", "ch", "old"));
        assert(!coreRepo.containsEventForBackend("home", "ch", "new"));
        assert(core.execute("ROLLBACK;"));
        assert(!coreRepo.containsEventForBackend("home", "ch", "old"));
        assert(coreRepo.containsEventForBackend("home", "ch", "new"));
        assert(coreRepo.containsEventForBackend("remote", "ch", "old"));
    }
    std::remove(filename.c_str());
    std::cout << "EPG_SEPARATE_WRITER_CORE_TRANSACTION=PASS\n";
}

static void test_epg_write_perf_trace(bool enabled)
{
    if (enabled)
        assert(setenv("VDR_SUITE_CORE_PERF_TRACE", "1", 1) == 0);
    else
        assert(unsetenv("VDR_SUITE_CORE_PERF_TRACE") == 0);

    std::ostringstream trace;
    auto* previous = std::cerr.rdbuf(trace.rdbuf());
    Database db;
    assert(db.open(":memory:"));
    EpgEventRepository repo(db);
    assert(repo.ensureSchema());
    assert(repo.upsertEventsForBackend("trace-test-backend", {
        make_event("trace-test-old", "trace-test-channel", "trace-test-title",
                   "1000", "2000")}));
    const auto stored = repo.replaceAuthoritativeWindowForBackend(
        "trace-test-backend", "900", "2100", {"trace-test-channel"}, {
            make_event("trace-test-new", "trace-test-channel", "trace-test-title",
                       "1000", "2000")});
    std::cerr.rdbuf(previous);

    assert(stored.stored && stored.removedEvents.size() == 1);
    assert(repo.containsEventForBackend(
        "trace-test-backend", "trace-test-channel", "trace-test-new"));
    const std::string output = trace.str();
    for (const char* phase : {
             "upsert.lease_wait", "upsert.transaction",
             "authoritative_window.lease_wait", "authoritative_window.transaction"}) {
        const bool present = output.find(
            std::string("CORE_PERF phase=sqlite.epg.") + phase +
            " duration_us=") != std::string::npos;
        assert(present == enabled);
    }
    assert(output.find("trace-test-") == std::string::npos);
    std::cout << (enabled ? "EPG_PERF_TRACE_ON=PASS\n" : "EPG_PERF_TRACE_OFF=PASS\n");
}

int main(int argc, char** argv)
{
    if (argc == 2) {
        const std::string mode(argv[1]);
        if (mode == "--perf-trace" || mode == "--perf-no-trace") {
            test_epg_write_perf_trace(mode == "--perf-trace");
            return 0;
        }
    }
    test_separate_writer_preserves_core_read_transaction();
    test_epg_window_keyset_multi_day_and_stale_cursor();
    test_exact_native_epg_event_read_respects_source_provenance();
    test_event_id_source_evidence_is_durable_and_fail_closed();
    test_integer_window_uses_end_epoch_index();
    test_unchanged_upsert_does_not_rewrite_row();
    test_repository_is_backend_scoped();
    test_upsert_updates_only_matching_backend();
    test_authoritative_window_removes_only_missing_native_ids();
    test_authoritative_cleanup_reuses_statements_and_rolls_back_batch();
    test_now_next_per_channel_is_bounded();
    test_now_next_identity_projection_preserves_numeric_order();
    test_window_and_cleanup_are_backend_scoped();

    return 0;
}
