#include "BackendRegistry.h"
#include "BackendRegistryService.h"
#include "Database.h"
#include "GenreBrowserController.h"
#include "GenreIndexRepository.h"

#include <cassert>
#include <cstdio>
#include <iostream>
#include <string>

namespace
{
GenreEvidenceInput recordingEvidence(
    const std::string& resourceKey,
    const std::string& nativeId)
{
    GenreEvidenceInput input;
    input.backendId = "default";
    input.targetType = "recording";
    input.resourceKey = resourceKey;
    input.nativeId = nativeId;
    input.providerId = "recording-native";
    input.sourceKind = "recording-metadata";
    input.originalValues = {"Drama"};
    input.confidence = 0.9;
    input.observedAt = 1000;
    return input;
}

bool contains(
    const ApiResponse& response,
    const std::string& text)
{
    return response.body.find(text) != std::string::npos;
}
}

int main()
{
    const std::string filename = "/tmp/vdr-suite-genre-browser-pagination-test.sqlite";
    std::remove(filename.c_str());

    Database database;
    assert(database.open(filename));
    assert(database.execute(
        "CREATE TABLE vdr_recording_cache(backend_id TEXT,cache_key TEXT,recording_id TEXT,backend_native_id TEXT,title TEXT,path TEXT,start_time TEXT,duration_seconds INTEGER,size_mb INTEGER,metadata_payload TEXT,PRIMARY KEY(backend_id,cache_key));"
        "CREATE TABLE epg_events(backend_id TEXT,channel_id TEXT,event_id TEXT,title TEXT,subtitle TEXT,description TEXT,start_time TEXT,end_time TEXT,duration_seconds INTEGER,content_descriptors TEXT,PRIMARY KEY(backend_id,channel_id,event_id));"
        "CREATE TABLE epg_event_artwork(backend_id TEXT,channel_id TEXT,event_id TEXT,provider TEXT,path TEXT,width INTEGER,height INTEGER,resolved_at INTEGER,PRIMARY KEY(backend_id,channel_id,event_id));"
        "INSERT INTO vdr_recording_cache VALUES"
        "('default','r1','id1','native1','Older','Movies/Older','100',3600,500,''),"
        "('default','r2','id2','native2','Newer','Movies/Newer','200',3600,600,'');"));

    GenreIndexRepository repository(database);
    assert(repository.ensureSchema());
    assert(repository.replaceEvidence(recordingEvidence("r1", "native1")));
    assert(repository.replaceEvidence(recordingEvidence("r2", "native2")));

    BackendRegistry registry;
    BackendNode backend;
    backend.backendId = "default";
    registry.addBackend(backend);
    BackendRegistryService backendRegistryService(registry);
    GenreBrowserController controller(repository, backendRegistryService);

    const ApiResponse first = controller.getRecordings(
        "default", "drama", 1, 0);
    assert(first.statusCode == 200);
    assert(contains(first, "\"total\":2"));
    assert(contains(first, "\"limit\":1"));
    assert(contains(first, "\"offset\":0"));
    assert(contains(first, "\"hasMore\":true"));
    assert(contains(first, "\"title\":\"Newer\""));
    assert(!contains(first, "\"title\":\"Older\""));

    const ApiResponse second = controller.getRecordings(
        "default", "drama", 1, 1);
    assert(second.statusCode == 200);
    assert(contains(second, "\"offset\":1"));
    assert(contains(second, "\"hasMore\":false"));
    assert(contains(second, "\"title\":\"Older\""));

    // Duplicate provider evidence counts once. Tied title/time rows must
    // remain in the same order across full and paginated reads.
    assert(database.execute(
        "INSERT INTO vdr_recording_cache VALUES"
        "('default','r3','id3','native3','Newer','Movies/Tied','200',3600,700,''),"
        "('remote','r1','foreign','native1','Foreign','Movies/Foreign','300',3600,800,'');"));
    assert(repository.replaceEvidence(recordingEvidence("r3", "native3")));
    auto duplicateEvidence = recordingEvidence("r2", "native2");
    duplicateEvidence.providerId = "recording-folder";
    duplicateEvidence.sourceKind = "recording-folder-genre";
    assert(repository.replaceEvidence(duplicateEvidence));
    assert(repository.replaceEvidence(recordingEvidence("missing", "missing-native")));
    auto foreignEvidence = recordingEvidence("r1", "native1");
    foreignEvidence.backendId = "remote";
    assert(repository.replaceEvidence(foreignEvidence));
    const auto full = repository.recordingsByGenre("default", "drama", 10, 0);
    assert(full.totalCount == 3 && full.recordings.size() == 3);
    assert(full.recordings[0].title == "Newer" && full.recordings[1].title == "Newer");
    assert(full.recordings[2].id == "id1");
    assert(full.recordings[0].id != full.recordings[1].id);
    for (int offset = 0; offset < 3; ++offset)
    {
        const auto page = repository.recordingsByGenre("default", "drama", 1, offset);
        assert(page.totalCount == 3 && page.recordings.size() == 1);
        assert(page.recordings.front().id == full.recordings[offset].id);
        assert(page.recordings.front().resourceKey == full.recordings[offset].resourceKey);
        assert(page.recordings.front().genreIds == full.recordings[offset].genreIds);
    }
    const auto beyond = repository.recordingsByGenre("default", "drama", 1, 3);
    assert(beyond.totalCount == 3 && beyond.recordings.empty());
    const auto foreign = repository.recordingsByGenre("remote", "drama", 1, 0);
    assert(foreign.totalCount == 1 && foreign.recordings.front().id == "foreign");

    // The selected page contains the inventory facts used by Public-v1,
    // including the actual duration provenance from the same cache row.
    assert(database.execute(
        "ALTER TABLE vdr_recording_cache ADD COLUMN recording_duration_known INTEGER NOT NULL DEFAULT 0;"
        "UPDATE vdr_recording_cache SET recording_duration_known=1 WHERE backend_id='default' AND cache_key='r2';"));
    const auto selected = repository.recordingsByGenre("default", "drama", 10, 0);
    assert(selected.recordings.size() == 3);
    bool known = false;
    for (const auto& item : selected.recordings)
    {
        assert(item.recordingDurationKnown == (item.id == "id2"));
        if (item.id == "id2") known = item.recordingDurationKnown;
    }
    assert(known);
    assert(database.execute("DELETE FROM vdr_recording_cache WHERE backend_id='default' AND cache_key='r2';"));
    assert(selected.recordings.size() == 3);
    assert(repository.recordingsByGenre("default", "drama", 10, 0).recordings.size() == 2);

    const ApiResponse clampedWindow = controller.getOverview(
        "default",
        "epg",
        "de",
        1000,
        1000 + (30 * 24 * 60 * 60));
    assert(clampedWindow.statusCode == 200);
    assert(contains(clampedWindow, "\"from\":1000"));
    assert(contains(clampedWindow, "\"until\":605800"));

    database.close();
    std::remove(filename.c_str());
    std::cout << "genre browser pagination ok\n";
    return 0;
}
