#include "Database.h"
#include "VdrRecordingCacheRepository.h"

#include <sqlite3.h>
#include <unistd.h>
#include <cassert>
#include <chrono>
#include <future>
#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

static VdrRecording makeRecording(
    const std::string& id,
    const std::string& nativeId,
    const std::string& title,
    const std::string& path,
    const std::string& startTime,
    int durationSeconds,
    long long sizeMb,
    bool recordingDurationKnown = false)
{
    VdrRecording recording;

    recording.id = id;
    recording.backendNativeId = nativeId;
    recording.title = title;
    recording.path = path;
    recording.startTime = startTime;
    recording.durationSeconds = durationSeconds;
    recording.recordingDurationKnown = recordingDurationKnown;
    recording.sizeMb = sizeMb;

    return recording;
}

static void test_recording_cache_repository_schema()
{
    std::remove("/tmp/test_vdr_recording_cache_repository_schema.db");

    Database database;
    assert(database.open("/tmp/test_vdr_recording_cache_repository_schema.db"));

    VdrRecordingCacheRepository repository(database);

    assert(repository.ensureSchema());
    assert(database.tableExists("vdr_recording_cache"));
}

static void test_recording_cache_repository_migrates_duration_authority()
{
    const char* path =
        "/tmp/test_vdr_recording_cache_repository_duration_migration.db";
    std::remove(path);

    Database database;
    assert(database.open(path));
    assert(database.execute(
        "CREATE TABLE vdr_recording_cache ("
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
        "created_at TEXT DEFAULT CURRENT_TIMESTAMP,"
        "updated_at TEXT DEFAULT CURRENT_TIMESTAMP,"
        "last_seen_at TEXT DEFAULT CURRENT_TIMESTAMP,"
        "PRIMARY KEY (backend_id, cache_key)"
        ");"));

    VdrRecordingCacheRepository repository(database);
    assert(repository.ensureSchema());

    const VdrRecording recording = makeRecording(
        "duration-known",
        "/srv/vdr/video/Movies/Known/2026-08-23.20.15.1-0.rec",
        "Known duration",
        "/Movies/Known/2026-08-23.20.15.1-0.rec",
        "1787516100",
        77,
        512,
        true);

    assert(repository.upsertRecordingsForBackend(
        "home-vdr",
        {recording}));
    const std::vector<VdrRecording> cached =
        repository.findAllForBackend("home-vdr");
    assert(cached.size() == 1);
    assert(cached.front().durationSeconds == 77);
    assert(cached.front().recordingDurationKnown);
}

static void test_recording_cache_repository_upserts_and_reads_recordings()
{
    std::remove("/tmp/test_vdr_recording_cache_repository_upsert.db");

    Database database;
    assert(database.open("/tmp/test_vdr_recording_cache_repository_upsert.db"));

    VdrRecordingCacheRepository repository(database);

    const std::vector<VdrRecording> recordings = {
        makeRecording(
            "2",
            "/srv/vdr/video/Series/Zeta/2026-07-01.20.15.1-0.rec",
            "Zeta",
            "/Series/Zeta/2026-07-01.20.15.1-0.rec",
            "1782936900",
            3600,
            4096),
        makeRecording(
            "1",
            "/srv/vdr/video/Movies/Alpha/2026-07-01.18.00.1-0.rec",
            "Alpha",
            "/Movies/Alpha/2026-07-01.18.00.1-0.rec",
            "1782928800",
            7200,
            8192,
            true)
    };

    assert(repository.upsertRecordingsForBackend("home-vdr", recordings));
    assert(repository.countForBackend("home-vdr") == 2);
    const auto nativeIds = repository.findNativeIdsForBackend("home-vdr");
    assert(nativeIds.size() == 2);
    assert(nativeIds.count(recordings[0].backendNativeId) == 1);
    assert(nativeIds.count(recordings[1].backendNativeId) == 1);
    assert(repository.findNativeIdsForBackend("other-vdr").empty());

    const std::vector<VdrRecording> cached =
        repository.findAllForBackend("home-vdr");

    assert(cached.size() == 2);

    assert(cached.at(0).id == "1");
    assert(cached.at(0).backendId == "home-vdr");
    assert(cached.at(0).backendNativeId == "/srv/vdr/video/Movies/Alpha/2026-07-01.18.00.1-0.rec");
    assert(cached.at(0).title == "Alpha");
    assert(cached.at(0).path == "/Movies/Alpha/2026-07-01.18.00.1-0.rec");
    assert(cached.at(0).startTime == "1782928800");
    assert(cached.at(0).durationSeconds == 7200);
    assert(cached.at(0).recordingDurationKnown);
    assert(cached.at(0).sizeMb == 8192);

    assert(cached.at(1).title == "Zeta");
    assert(!cached.at(1).recordingDurationKnown);
}

static void test_recording_cache_repository_replace_removes_stale_recordings()
{
    std::remove("/tmp/test_vdr_recording_cache_repository_replace.db");

    Database database;
    assert(database.open("/tmp/test_vdr_recording_cache_repository_replace.db"));

    VdrRecordingCacheRepository repository(database);

    assert(repository.upsertRecordingsForBackend(
        "home-vdr",
        {
            makeRecording(
                "1",
                "/srv/vdr/video/Movies/Alpha/2026-07-01.18.00.1-0.rec",
                "Alpha",
                "/Movies/Alpha/2026-07-01.18.00.1-0.rec",
                "1782928800",
                7200,
                8192),
            makeRecording(
                "2",
                "/srv/vdr/video/Series/Zeta/2026-07-01.20.15.1-0.rec",
                "Zeta",
                "/Series/Zeta/2026-07-01.20.15.1-0.rec",
                "1782936900",
                3600,
                4096)
        }));

    assert(repository.countForBackend("home-vdr") == 2);

    assert(repository.replaceRecordingsForBackend(
        "home-vdr",
        {
            makeRecording(
                "2",
                "/srv/vdr/video/Series/Zeta/2026-07-01.20.15.1-0.rec",
                "Zeta Updated",
                "/Series/Zeta/2026-07-01.20.15.1-0.rec",
                "1782936900",
                3660,
                4100,
                true)
        }));

    const std::vector<VdrRecording> cached =
        repository.findAllForBackend("home-vdr");

    assert(repository.countForBackend("home-vdr") == 1);
    assert(cached.size() == 1);
    assert(cached.at(0).id == "2");
    assert(cached.at(0).title == "Zeta Updated");
    assert(cached.at(0).durationSeconds == 3660);
    assert(cached.at(0).recordingDurationKnown);
    assert(cached.at(0).sizeMb == 4100);
}

static void test_recording_cache_repository_removes_one_native_recording()
{
    std::remove("/tmp/test_vdr_recording_cache_repository_remove.db");

    Database database;
    assert(database.open("/tmp/test_vdr_recording_cache_repository_remove.db"));

    VdrRecordingCacheRepository repository(database);

    const VdrRecording keep = makeRecording(
        "1",
        "/srv/vdr/video/Movies/Keep/2026-07-01.18.00.1-0.rec",
        "Keep",
        "/Movies/Keep/2026-07-01.18.00.1-0.rec",
        "1782928800",
        7200,
        8192);
    const VdrRecording remove = makeRecording(
        "2",
        "/srv/vdr/video/Movies/Remove/2026-07-01.20.15.1-0.rec",
        "Remove",
        "/Movies/Remove/2026-07-01.20.15.1-0.rec",
        "1782936900",
        3600,
        4096);

    assert(repository.replaceRecordingsForBackend(
        "home-vdr",
        {keep, remove}));
    assert(repository.warmBrowseSnapshotForBackend("home-vdr"));

    assert(repository.removeByBackendNativeId(
        "home-vdr",
        remove.backendNativeId));
    assert(repository.countForBackend("home-vdr") == 1);

    VdrRecording found;
    assert(!repository.findByBackendNativeId(
        "home-vdr",
        remove.backendNativeId,
        found));
    assert(repository.findByBackendNativeId(
        "home-vdr",
        keep.backendNativeId,
        found));

    const VdrRecordingFolderPage root =
        repository.folderPageForBackend("home-vdr", "", 50, 0);
    assert(root.totalCount == 1);
}

static void test_recording_cache_repository_normalizes_empty_backend()
{
    std::remove("/tmp/test_vdr_recording_cache_repository_default.db");

    Database database;
    assert(database.open("/tmp/test_vdr_recording_cache_repository_default.db"));

    VdrRecordingCacheRepository repository(database);

    assert(repository.upsertRecordingsForBackend(
        "",
        {
            makeRecording(
                "1",
                "/srv/vdr/video/default/one.rec",
                "Default Recording",
                "/default/one.rec",
                "1782928800",
                60,
                100)
        }));

    assert(repository.countForBackend("default") == 1);

    const std::vector<VdrRecording> cached =
        repository.findAllForBackend("");

    assert(cached.size() == 1);
    assert(cached.at(0).backendId == "default");
    assert(cached.at(0).title == "Default Recording");
}


static void test_public_folder_browse_reuses_home_hierarchy()
{
    Database database;
    assert(database.open(":memory:"));
    VdrRecordingCacheRepository repository(database);
    assert(repository.replaceRecordingsForBackend("home-vdr", {
        makeRecording("a", "/srv/vdr/video/Series/Alpha/1.rec",
                      "Alpha", "/Series/Alpha/1.rec", "123", 60, 10),
        makeRecording("b", "/srv/vdr/video/Series/Beta/2.rec",
                      "Beta", "/Series/Beta/2.rec", "124", 60, 10),
        makeRecording("c", "/srv/vdr/video/Movies/Zeta/3.rec",
                      "Zeta", "/Movies/Zeta/3.rec", "125", 60, 10)
    }));

    VdrRecordingFolderPage root;
    assert(repository.folderPageForBackendByPublicId(
        "home-vdr", "", 30, 0, root));
    assert(root.folderCount == 2);
    assert(root.folders.size() == 2U);
    std::string seriesPath;
    for (const auto& folder : root.folders)
        if (folder.name == "Series") seriesPath = folder.path;
    assert(!seriesPath.empty());

    const auto id = VdrRecordingCacheRepository::publicFolderId(
        "home-vdr", seriesPath);
    assert(id.size() == 37U && id.rfind("fld1_", 0U) == 0U);
    assert(id.find("Series") == std::string::npos);
    assert(id == VdrRecordingCacheRepository::publicFolderId(
        "home-vdr", seriesPath));

    VdrRecordingFolderPage children;
    assert(repository.folderPageForBackendByPublicId(
        "home-vdr", id, 30, 0, children));
    assert(children.folderCount == 2);
    assert(children.folders.size() == 2U);
    assert(children.singleRecordingLeafCount == 2);
    VdrRecordingFolderPage mixed;
    assert(repository.folderPageForBackendByPublicId("home-vdr", id, 1, 1, mixed, true));
    assert(mixed.folderCount == 2 && mixed.singleRecordingLeafCount == 2);
    assert(mixed.folders.size() == 1U && mixed.folders.front().name == "Beta");
    assert(mixed.recordings.empty());
    assert(repository.folderPageForBackendByPublicId("home-vdr", "", 1, 1, mixed, true));
    assert(mixed.folders.size() == 1U && mixed.folders.front().name == "Series");
    // VDR title folders with exactly one .rec are recording leaves.
    for (const auto& child : children.folders)
    {
        assert(child.singleRecordingLeaf);
        assert(!child.singleRecording.backendNativeId.empty());
        assert(child.singleRecording.title == child.name);
        const auto ancestors = VdrRecordingCacheRepository::publicFolderAncestors(
            "home-vdr", child.singleRecording);
        assert(ancestors.size() == 2U);
        assert(ancestors[0] == VdrRecordingCacheRepository::publicFolderId(
            "home-vdr", child.path));
        assert(ancestors[1] == id);
        const auto foreign = VdrRecordingCacheRepository::publicFolderAncestors(
            "other-backend", child.singleRecording);
        assert(foreign.size() == ancestors.size() && foreign[1] != id);
    }
    assert(!repository.folderPageForBackendByPublicId(
        "other-backend", id, 30, 0, children));
    assert(!repository.folderPageForBackendByPublicId(
        "home-vdr", "/Series", 30, 0, children));
}

static void test_public_root_leaf_preserves_backend_scope_after_replace()
{
    // Production VDR inventory entries may have an empty backendId.
    // The in-memory browse snapshot must be scoped like the SQLite rows.
    Database database;
    assert(database.open(":memory:"));
    VdrRecordingCacheRepository repository(database);
    const std::string nativeId =
        "/srv/vdr/video/Die_Fotografin/2026-10-09.20.15.1-0.rec";
    VdrRecording raw = makeRecording(
        "raw-1", nativeId, "Die Fotografin",
        "/Die_Fotografin/2026-10-09.20.15.1-0.rec",
        "1791576900", 5700, 2800);
    assert(raw.backendId.empty());
    assert(repository.replaceRecordingsForBackend("default", {raw}));

    VdrRecordingFolderPage root;
    assert(repository.folderPageForBackendByPublicId(
        "default", "", 12, 0, root));
    assert(root.folderCount == 1);
    assert(root.folders.size() == 1U);
    const auto& leaf = root.folders.front();
    assert(leaf.singleRecordingLeaf);
    assert(leaf.name == "Die_Fotografin");
    assert(leaf.singleRecording.backendId == "default");
    assert(leaf.singleRecording.backendNativeId == nativeId);
    assert(leaf.singleRecording.title == "Die Fotografin");
    assert(leaf.singleRecording.durationSeconds == 5700);
    assert(!repository.folderPageForBackendByPublicId(
        "other-backend", VdrRecordingCacheRepository::publicFolderId(
            "default", leaf.path), 12, 0, root));
}

static void test_genre_members_resolve_from_cache_without_startup_recording_snapshot()
{
    // The daemon's startup VDR snapshot intentionally has no recordings.
    // Genre member resolution must use the independently warmed cache.
    Database database;
    assert(database.open(":memory:"));
    VdrRecordingCacheRepository repository(database);
    const std::string nativeId =
        "/srv/vdr/video/Movies/48_Hrs/2026-10-09.20.15.1-0.rec";
    assert(repository.replaceRecordingsForBackend("default", {
        makeRecording("cached-1", nativeId, "48 Hrs",
                      "/Movies/48_Hrs/2026-10-09.20.15.1-0.rec",
                      "1791576900", 5700, 2800)
    }));
    VdrRecording found;
    assert(repository.findByBackendNativeId("default", nativeId, found));
    assert(found.backendId == "default");
    assert(found.backendNativeId == nativeId);
    assert(found.title == "48 Hrs");
    assert(found.durationSeconds == 5700);
    assert(!repository.findByBackendNativeId("other-backend", nativeId, found));
}

static void test_flat_recordings_warmed_cache_not_startup_snapshot()
{
    Database db;
    assert(db.open(":memory:"));
    VdrRecordingCacheRepository cache(db);
    assert(cache.statusForBackend("default").state != "ready");
    assert(!cache.statusForBackend("default").hasReadableInventory());
    assert(cache.markRefreshStarted("default"));
    assert(cache.statusForBackend("default").state == "warming");
    assert(!cache.statusForBackend("default").hasReadableInventory());

    const std::string nativeId =
        "/srv/vdr/video/Brisant/2026-10-21.17.15.1-0.rec";
    assert(cache.replaceRecordingsForBackend("default", {
        makeRecording("br", nativeId, "Brisant",
                      "/Brisant/2026-10-21.17.15.1-0.rec",
                      "1792595700", 0, 57)
    }));
    assert(cache.markRefreshFinished("default", 1));
    const auto ready = cache.statusForBackend("default");
    assert(ready.state == "ready");
    assert(ready.totalCount == 1);
    const auto records = cache.findAllForBackend("default");
    assert(records.size() == 1U);
    assert(records.front().backendId == "default");
    assert(records.front().backendNativeId == nativeId);
    assert(records.front().sizeMb == 57);
    assert(cache.findAllForBackend("other-backend").empty());
    assert(ready.hasReadableInventory());

    // A normal subsequent refresh must not temporarily hide any committed
    // Recording from Public-v1 Home, search, details, or artwork reads.
    assert(cache.markRefreshStarted("default"));
    const auto warming = cache.statusForBackend("default");
    assert(warming.state == "warming");
    assert(warming.totalCount == 1);
    assert(warming.hasReadableInventory());
    VdrRecording current;
    assert(cache.findByBackendNativeId("default", nativeId, current));
    assert(current.id == records.front().id && current.path == records.front().path);
    assert(!cache.statusForBackend("other-backend").hasReadableInventory());
    // Failure retains the committed image inventory but must not claim
    // a fresh catalog. Cold/empty and foreign backends have no such bytes.
    assert(cache.markRefreshFailed("default", "fixture failed refresh"));
    const auto stale = cache.statusForBackend("default");
    assert(stale.state == "stale");
    assert(!stale.hasReadableInventory());
    assert(stale.hasReadableArtworkInventory());
    assert(cache.findByBackendNativeId("default", nativeId, current));
    assert(current.id == records.front().id && current.path == records.front().path);
    assert(!cache.statusForBackend("other-backend").hasReadableArtworkInventory());
    assert(cache.markRefreshFailed("other-backend", "fixture cold failure"));
    assert(!cache.statusForBackend("other-backend").hasReadableArtworkInventory());

    assert(cache.replaceRecordingsForBackend("default", {}));
    assert(cache.markRefreshFinished("default", 0));
    assert(cache.statusForBackend("default").state == "ready");
    assert(cache.statusForBackend("default").hasReadableInventory());
    assert(cache.findAllForBackend("default").empty());
}

// Backend-supplied paths are authoritative on any VDR distribution.
// Do not collapse real title folders or strip a presumed yaVDR root.
static void test_distribution_independent_recording_paths()
{
    Database database;
    assert(database.open(":memory:"));
    VdrRecordingCacheRepository repository(database);
    const auto first = makeRecording(
        "a", "/data/tv/Movies/Example/2026-11-13.20.15.1-0.rec",
        "Example", "/Movies/Example/2026-11-13.20.15.1-0.rec",
        "1794597300", 1800, 160);
    const auto second = makeRecording(
        "b", "/mnt/archive/vdr/Movies/Example/2026-11-13.20.15.1-0.rec",
        "Example Archive",
        "/Recordings_on_yavdr(nfs)/Movies/Example/2026-11-13.20.15.1-0.rec",
        "1794597300", 1800, 160);
    assert(repository.replaceRecordingsForBackend(
        "mld-backend", {first, second}));
    assert(repository.countForBackend("mld-backend") == 2);
    VdrRecordingFolderPage root;
    assert(repository.folderPageForBackendByPublicId(
        "mld-backend", "", 20, 0, root));
    assert(root.folderCount == 2);
    bool foundMountFolder = false;
    for (const auto& folder : root.folders)
        if (folder.name == "Recordings_on_yavdr(nfs)")
            foundMountFolder = true;
    assert(foundMountFolder);

    VdrRecording original;
    assert(repository.findByBackendNativeId(
        "mld-backend", first.backendNativeId, original));
    assert(original.path == first.path);
    assert(repository.findByBackendNativeId(
        "mld-backend", second.backendNativeId, original));
    assert(original.path == second.path);
}

static void test_exact_recording_lookup_preserves_catalog_order_and_scope()
{
    Database database;
    assert(database.open(":memory:"));
    VdrRecordingCacheRepository repository(database);
    assert(repository.ensureSchema());
    assert(repository.ensureSchema());
    const auto alpha = makeRecording("shared-id", "/native/shared.rec",
        "Alpha", "/Alpha/one.rec", "123", 600, 42, true);
    const auto zeta = makeRecording("shared-id", "/native/shared.rec",
        "Zeta", "/Zeta/two.rec", "124", 100, 12);
    const auto other = makeRecording("shared-id", "/native/shared.rec",
        "Aardvark", "/Other/one.rec", "125", 200, 21);
    assert(repository.replaceRecordingsForBackend("home-vdr", {zeta, alpha}));
    assert(repository.replaceRecordingsForBackend("other-vdr", {other}));
    assert(repository.countForBackend("home-vdr") == 2);
    const auto catalog = repository.findAllForBackend("home-vdr");
    assert(catalog.front().path == alpha.path);
    const auto subset = repository.findForBackendRecordingIds(
        "home-vdr", {"shared-id", "missing"});
    assert(subset.size() == 2 && subset[0].path == alpha.path &&
           subset[1].path == zeta.path);
    assert(repository.findForBackendRecordingIds("home-vdr", {}).empty());
    assert(repository.findForBackendRecordingIds("home-vdr", {"missing"}).empty());
    const auto nativeSubset = repository.findForBackendNativeIds(
        "home-vdr", {"/native/shared.rec", "/missing"});
    assert(nativeSubset.size() == 2 && nativeSubset[0].path == alpha.path &&
           nativeSubset[1].path == zeta.path);
    assert(repository.findForBackendNativeIds("home-vdr", {}).empty());
    assert(repository.findForBackendNativeIds("home-vdr", {"/missing"}).empty());
    const auto nativeOther = repository.findForBackendNativeIds(
        "other-vdr", {"/native/shared.rec"});
    assert(nativeOther.size() == 1 && nativeOther.front().path == other.path);
    const auto otherSubset = repository.findForBackendRecordingIds(
        "other-vdr", {"shared-id"});
    assert(otherSubset.size() == 1 && otherSubset[0].path == other.path);
    VdrRecording found;
    assert(repository.findByRecordingId("home-vdr", "shared-id", found));
    assert(found.path == catalog.front().path);
    assert(found.durationSeconds == 600 && found.recordingDurationKnown);
    assert(repository.findByBackendNativeId("home-vdr", "/native/shared.rec", found));
    assert(found.path == catalog.front().path);
    assert(repository.findByRecordingId("other-vdr", "shared-id", found));
    assert(found.backendId == "other-vdr" && found.path == other.path);
    assert(repository.findByBackendNativeId("other-vdr", "/native/shared.rec", found));
    assert(found.path == other.path);
    assert(!repository.findByRecordingId("unknown-vdr", "shared-id", found));
    assert(found.id.empty());
    assert(!repository.findByRecordingId("home-vdr", "missing", found));
    assert(!repository.findByRecordingId("home-vdr", "", found));
    assert(!repository.findByBackendNativeId("unknown-vdr", "/native/shared.rec", found));
    assert(repository.replaceRecordingsForBackend("home-vdr", {zeta}));
    assert(repository.findByRecordingId("home-vdr", "shared-id", found));
    assert(found.path == zeta.path);
    assert(repository.findByBackendNativeId("home-vdr", "/native/shared.rec", found));
    assert(found.path == zeta.path);
    const auto refreshed = repository.findForBackendNativeIds(
        "home-vdr", {"/native/shared.rec"});
    assert(refreshed.size() == 1 && refreshed.front().path == zeta.path);
}

static void test_cache_writers_do_not_hold_cache_mutex_while_waiting_for_lease()
{
    Database database;
    assert(database.open(":memory:"));
    VdrRecordingCacheRepository repository(database);
    const auto recording = makeRecording("lock-order", "/native/lock-order.rec",
        "Lock order", "/Movies/Lock order.rec", "1782936900", 60, 32);
    assert(repository.upsertRecordingsForBackend("home-vdr", {recording}));
    assert(repository.markRefreshFinished("home-vdr", 1));

    const auto check = [&](auto write) {
        auto lease = database.acquireTransactionLease();
        std::promise<void> entered;
        auto started = entered.get_future();
        auto writer = std::async(std::launch::async, [&] {
            entered.set_value();
            return write();
        });
        started.get();
        // Writer cannot finish while the same-file lease is held. Give it
        // a chance to enter its acquisition path before the independent read.
        const auto writerStatus = writer.wait_for(std::chrono::milliseconds(100));
        auto reader = std::async(std::launch::async, [&] {
            return repository.statusForBackend("home-vdr");
        });
        const auto readerStatus = reader.wait_for(std::chrono::seconds(2));
        // Release before joining, even when testing the former lock order.
        lease.unlock();
        const auto status = reader.get();
        const bool written = writer.get();
        assert(writerStatus == std::future_status::timeout);
        assert(readerStatus == std::future_status::ready);
        assert(status.state == "ready" && status.totalCount == 1);
        assert(written);
    };
    check([&] { return repository.upsertRecordingsForBackend("home-vdr", {recording}); });
    check([&] { return repository.replaceRecordingsForBackend("home-vdr", {recording}); });
    check([&] { return repository.removeByBackendNativeId("home-vdr", recording.backendNativeId); });
    assert(repository.countForBackend("home-vdr") == 0);
    std::cout << "RECORDING_CACHE_WRITER_LOCK_ORDER=PASS\n";
}

static void test_committed_status_read_isolated_from_primary_connection()
{
    char path[] = "/tmp/vdr-recording-status-XXXXXX";
    const int fd = mkstemp(path);
    assert(fd >= 0);
    close(fd);
    {
        Database primary;
        Database reader;
        assert(primary.open(path));
        assert(primary.execute("PRAGMA journal_mode=WAL;"));
        VdrRecordingCacheRepository setup(primary);
        assert(setup.ensureSchema());
        assert(reader.open(path));
        assert(reader.execute("PRAGMA query_only=ON;"));
        VdrRecordingCacheRepository repository(primary, &reader);
        const auto recording = makeRecording("isolated", "/native/isolated.rec",
            "Isolated", "/Movies/Isolated.rec", "1782936900", 60, 32);
        assert(repository.upsertRecordingsForBackend("home-vdr", {recording}));
        assert(repository.markRefreshFinished("home-vdr", 1));
        assert(repository.upsertRecordingsForBackend("fallback-vdr", {recording}));
        assert(primary.execute(
            "DELETE FROM vdr_recording_cache_status WHERE backend_id='fallback-vdr';"));
        // Uncommitted status mutations on the primary must not be visible.
        auto lease = primary.acquireTransactionLease();
        assert(primary.execute("BEGIN IMMEDIATE;"));
        assert(primary.execute(
            "UPDATE vdr_recording_cache_status SET state='empty', total_count=0 "
            "WHERE backend_id='home-vdr';"));
        auto* mutex = sqlite3_db_mutex(primary.handle());
        assert(mutex != nullptr);
        sqlite3_mutex_enter(mutex);
        auto future = std::async(std::launch::async, [&] {
            return std::vector<VdrRecordingCacheStatus>{
                repository.statusForBackend("home-vdr"),
                repository.statusForBackend("fallback-vdr"),
                repository.statusForBackend("unknown-vdr")};
        });
        const auto wait = future.wait_for(std::chrono::seconds(2));
        sqlite3_mutex_leave(mutex);
        assert(primary.execute("ROLLBACK;"));
        lease.unlock();
        const auto statuses = future.get();
        assert(wait == std::future_status::ready);
        assert(statuses[0].state == "ready" && statuses[0].totalCount == 1);
        assert(statuses[1].state == "ready" && statuses[1].totalCount == 1);
        assert(statuses[2].state == "empty" && statuses[2].totalCount == 0);
        // No in-memory memoization: a later committed refresh is visible.
        assert(repository.markRefreshStarted("home-vdr"));
        const auto warming = repository.statusForBackend("home-vdr");
        assert(warming.state == "warming" && warming.hasReadableInventory());
        assert(repository.markRefreshFailed("home-vdr", "fixture failure"));
        const auto stale = repository.statusForBackend("home-vdr");
        assert(stale.state == "stale" && !stale.hasReadableInventory());
        assert(stale.hasReadableArtworkInventory() && stale.totalCount == 1);
    }
    std::remove(path);
    std::cout << "RECORDING_CACHE_STATUS_CONNECTION_ISOLATION=PASS\n";
}

int main()
{
    test_committed_status_read_isolated_from_primary_connection();
    test_cache_writers_do_not_hold_cache_mutex_while_waiting_for_lease();
    test_exact_recording_lookup_preserves_catalog_order_and_scope();
    test_distribution_independent_recording_paths();
    test_flat_recordings_warmed_cache_not_startup_snapshot();
    test_public_root_leaf_preserves_backend_scope_after_replace();
    test_genre_members_resolve_from_cache_without_startup_recording_snapshot();
    test_recording_cache_repository_schema();
    test_recording_cache_repository_migrates_duration_authority();
    test_recording_cache_repository_upserts_and_reads_recordings();
    test_recording_cache_repository_replace_removes_stale_recordings();
    test_recording_cache_repository_removes_one_native_recording();
    test_recording_cache_repository_normalizes_empty_backend();
    test_public_folder_browse_reuses_home_hierarchy();

    std::cout
        << "test_vdr_recording_cache_repository passed"
        << std::endl;

    return 0;
}
