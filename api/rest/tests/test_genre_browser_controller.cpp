#include "BackendRegistry.h"
#include "BackendRegistryService.h"
#include "Database.h"
#include "EpgScraperMetadata.h"
#include "GenreBrowserApiRuntime.h"
#include "GenreBrowserController.h"
#include "GenreIndexRepository.h"
#include "IEpgScraperMetadataResolver.h"
#include "PublicApiRuntime.h"

#include <sqlite3.h>

#include <cassert>
#include <chrono>
#include <cstdio>
#include <iostream>
#include <string>

namespace
{
std::int64_t nowEpochSeconds()
{
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

void createSourceSchemas(Database& database)
{
    assert(database.execute(
        "CREATE TABLE vdr_recording_cache(backend_id TEXT,cache_key TEXT,"
        "recording_id TEXT,backend_native_id TEXT,title TEXT,path TEXT,"
        "start_time TEXT,duration_seconds INTEGER,size_mb INTEGER,"
        "metadata_payload TEXT,PRIMARY KEY(backend_id,cache_key));"
        "CREATE TABLE vdr_recording_native_metadata(backend_id TEXT,"
        "recording_key TEXT,backend_native_id TEXT,content_state TEXT,"
        "last_attempt_state TEXT,provider TEXT,"
        "PRIMARY KEY(backend_id,recording_key));"
        "CREATE TABLE vdr_recording_native_text_list(backend_id TEXT,"
        "recording_key TEXT,kind TEXT,ordinal INTEGER,value TEXT,"
        "PRIMARY KEY(backend_id,recording_key,kind,ordinal));"
        "CREATE TABLE epg_events(backend_id TEXT,channel_id TEXT,"
        "event_id TEXT,title TEXT,subtitle TEXT,description TEXT,"
        "start_time TEXT,end_time TEXT,duration_seconds INTEGER,"
        "content_descriptors TEXT,"
        "PRIMARY KEY(backend_id,channel_id,event_id));"
        "CREATE TABLE epg_event_artwork(backend_id TEXT,channel_id TEXT,"
        "event_id TEXT,provider TEXT,path TEXT,width INTEGER,height INTEGER,"
        "resolved_at INTEGER,PRIMARY KEY(backend_id,channel_id,event_id));"
        "CREATE TABLE epg_scraper_metadata_images("
        "backend_id TEXT,channel_id TEXT,event_id TEXT,kind TEXT,"
        "image_index INTEGER,provider TEXT,path TEXT,width INTEGER,"
        "height INTEGER,resolved_at INTEGER,"
        "PRIMARY KEY(backend_id,channel_id,event_id,kind,image_index));"
        "CREATE TABLE vdr_channel_cache(backend_id TEXT NOT NULL,"
        "channel_id TEXT NOT NULL,channel_number INTEGER NOT NULL DEFAULT 0,"
        "name TEXT NOT NULL DEFAULT '',provider TEXT NOT NULL DEFAULT '',"
        "group_name TEXT NOT NULL DEFAULT '',radio INTEGER NOT NULL DEFAULT 0,"
        "encrypted INTEGER NOT NULL DEFAULT 0,enabled INTEGER NOT NULL DEFAULT 1,"
        "updated_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,"
        "PRIMARY KEY(backend_id,channel_id));"));
}

void seed(Database& database, std::int64_t now)
{
    const std::string sql =
        "INSERT INTO vdr_recording_cache VALUES"
        "('default','recording-1','recording-id-1','native/one',"
        "'Space','Movies/Space','" + std::to_string(now - 7200) +
        "',5400,1000,''),"
        "('remote','recording-2','recording-id-2','native/two',"
        "'Remote Space','Movies/Remote','" + std::to_string(now - 3600) +
        "',3600,700,'');"
        "INSERT INTO epg_events VALUES"
        "('default','C-1','100','Future Thriller','Film','Description','" +
        std::to_string(now + 600) + "','" + std::to_string(now + 4200) +
        "',3600,'Film/Drama\nDetektiv/Thriller'),"
        "('default','C-1','101','Criminal Intent - Verbrechen im Visier','Episode','Description','" +
        std::to_string(now + 900) + "','" + std::to_string(now + 4500) +
        "',3600,'Film/Drama'),"
        "('default','C-1','102','News','Heute','Description','" +
        std::to_string(now + 1200) + "','" + std::to_string(now + 4800) +
        "',3600,'News'),"
        "('default','C-1','103','Nature Documentary','Natur','Description','" +
        std::to_string(now + 1500) + "','" + std::to_string(now + 5100) +
        "',3600,'Doku/Natur'),"
        "('default','C-1','104','Live Sport','Live','Description','" +
        std::to_string(now + 1800) + "','" + std::to_string(now + 5400) +
        "',3600,'Sport'),"
        "('default','C-1','105','Sportschau','Magazin','Description','" +
        std::to_string(now + 1850) + "','" + std::to_string(now + 5450) +
        "',3600,''),"
        "('default','C-1','106','Tagesschau','','Description','" +
        std::to_string(now + 1900) + "','" + std::to_string(now + 5500) +
        "',3600,''),"
        "('default','C-1','107','Tagesthemen','','Description','" +
        std::to_string(now + 1950) + "','" + std::to_string(now + 5550) +
        "',3600,''),"
        "('remote','C-2','200','Remote Action','Film','Description','" +
        std::to_string(now + 900) + "','" + std::to_string(now + 4500) +
        "',3600,'Film/Action');"
        "INSERT INTO epg_event_artwork VALUES"
        "('default','C-1','100','tvscraper','/tmp/event.jpg',1280,720," +
        std::to_string(now) + "),"
        "('default','C-1','101','tvscraper','/tmp/series-event.jpg',1280,720," +
        std::to_string(now) + ");"
        "INSERT INTO epg_scraper_metadata_images VALUES"
        "('default','C-1','100','preferred',0,'tvscraper',"
        "'/tmp/event-preferred.jpg',1280,720," + std::to_string(now) + "),"
        "('default','C-1','100','gallery',1,'tvscraper',"
        "'/tmp/event-poster.jpg',500,750," + std::to_string(now) + ");"
        "INSERT INTO vdr_channel_cache("
        "backend_id,channel_id,channel_number,name,provider,group_name,"
        "radio,encrypted,enabled) VALUES"
        "('default','C-1',1,'Das Erste HD','ARD',"
        "'Öffentlich-rechtlich',0,0,1),"
        "('remote','C-2',2,'Remote Channel','Remote','Remote',0,0,1);";
    assert(database.execute(sql));

    for (int index = 0; index < 62; ++index)
    {
        const std::string eventId = std::to_string(1000 + index);
        const std::string startTime = std::to_string(now + 2100 + index);
        const std::string endTime = std::to_string(now + 5700 + index);
        assert(database.execute(
            "INSERT INTO epg_events VALUES('default','C-1','" + eventId +
            "','Synthetic News " + eventId +
            "','Nachrichten','Description','" + startTime + "','" + endTime +
            "',3600,'News');"));
    }
}

GenreEvidenceInput recordingEvidence(
    const std::string& backendId,
    const std::string& resourceKey,
    const std::string& nativeId)
{
    GenreEvidenceInput input;
    input.backendId = backendId;
    input.targetType = "recording";
    input.resourceKey = resourceKey;
    input.nativeId = nativeId;
    input.providerId = "recording-native";
    input.sourceKind = "recording-metadata";
    input.originalValues = {"Science Fiction"};
    input.confidence = 0.9;
    input.observedAt = 1000;
    return input;
}

GenreEvidenceInput recordingFolderEvidence(
    const std::string& backendId,
    const std::string& resourceKey,
    const std::string& nativeId)
{
    GenreEvidenceInput input;
    input.backendId = backendId;
    input.targetType = "recording";
    input.resourceKey = resourceKey;
    input.nativeId = nativeId;
    input.providerId = "recording-folder";
    input.sourceKind = "recording-folder-genre";
    input.originalValues = {"Action"};
    input.confidence = 0.7;
    input.observedAt = 1001;
    return input;
}

bool contains(const ApiResponse& response, const std::string& text)
{
    return response.body.find(text) != std::string::npos;
}

class FakeEpgResolver : public IEpgScraperMetadataResolver
{
public:
    EpgScraperMetadataResolution resolve(
        const std::string& backendId,
        const VdrEvent& event) override
    {
        ++calls;
        EpgScraperMetadataResolution resolution;
        if (event.id == "102" || event.id == "104")
        {
            return resolution;
        }

        resolution.attempted = true;
        resolution.found = true;
        resolution.metadata.backendId = backendId;
        resolution.metadata.channelId = event.channelId;
        resolution.metadata.eventId = event.id;
        resolution.metadata.provider = "tvscraper";
        resolution.metadata.title = event.title;

        if (event.id == "101")
        {
            resolution.metadata.mediaType = EpgScraperMediaType::Series;
            resolution.metadata.genres = {"Crime"};
        }
        else if (event.id == "103")
        {
            resolution.metadata.mediaType = EpgScraperMediaType::Movie;
            resolution.metadata.genres = {"Documentary"};
        }
        else if (event.id == "105" || event.id == "106" || event.id == "107")
        {
            resolution.metadata.mediaType = EpgScraperMediaType::Series;
            resolution.metadata.genres = {"News"};
        }
        else
        {
            resolution.metadata.mediaType = EpgScraperMediaType::Movie;
            resolution.metadata.genres = {"Sci-Fi", "Thriller"};
        }
        return resolution;
    }

    int calls = 0;
};
}

int main()
{
    const std::string filename =
        "/tmp/vdr-suite-genre-browser-controller-test.sqlite";
    std::remove(filename.c_str());

    Database database;
    assert(database.open(filename));
    createSourceSchemas(database);
    const std::int64_t now = nowEpochSeconds();
    seed(database, now);

    BackendRegistry registry;
    BackendNode local;
    local.backendId = "default";
    local.backendName = "Local";
    registry.addBackend(local);
    BackendNode remote;
    remote.backendId = "remote";
    remote.backendName = "Remote";
    remote.accessMode = "read-only";
    registry.addBackend(remote);
    BackendRegistryService backendRegistryService(registry);

    GenreIndexRepository repository(database);
    assert(repository.ensureSchema());
    assert(repository.replaceEvidence(recordingEvidence(
        "default", "recording-1", "native/one")));
    assert(repository.replaceEvidence(recordingEvidence(
        "remote", "recording-2", "native/two")));
    assert(repository.synchronizeEpgCache(
        "default", now, now + 172800));
    assert(repository.synchronizeEpgCache(
        "remote", now, now + 172800));

    GenreBrowserController controller(repository, backendRegistryService);

    const ApiResponse recordingOverview = controller.getOverview(
        "default", "recordings", "de", -1, -1);
    assert(recordingOverview.statusCode == 200);
    assert(contains(recordingOverview, "\"id\":\"science-fiction\""));

    // Legacy schema remains usable; native summaries are an additive cache read.
    const ApiResponse legacyRecordings = controller.getRecordings("default", "science-fiction", 10, 0);
    assert(legacyRecordings.statusCode == 200);
    assert(contains(legacyRecordings, "&kind=poster&index=0"));
    assert(!contains(legacyRecordings, "&kind=preferred&index=0"));
    assert(!contains(legacyRecordings, "seriesMetadata"));
    assert(!contains(legacyRecordings, "nativeCardMetadata"));
    assert(database.execute(
        "ALTER TABLE vdr_recording_native_metadata ADD COLUMN title TEXT DEFAULT '';"
        "ALTER TABLE vdr_recording_native_metadata ADD COLUMN provider_id INTEGER DEFAULT 0;"
        "ALTER TABLE vdr_recording_native_metadata ADD COLUMN media_type TEXT DEFAULT 'none';"
        "ALTER TABLE vdr_recording_native_metadata ADD COLUMN season_number INTEGER DEFAULT 0;"
        "ALTER TABLE vdr_recording_native_metadata ADD COLUMN episode_number INTEGER DEFAULT 0;"
        "ALTER TABLE vdr_recording_native_metadata ADD COLUMN episode_name TEXT DEFAULT '';"
        "ALTER TABLE vdr_recording_native_metadata ADD COLUMN preferred_artwork_path TEXT DEFAULT '';"
        "CREATE TABLE vdr_recording_native_artwork(backend_id TEXT,recording_key TEXT,"
        "ordinal INTEGER,orientation TEXT,path TEXT);"
        "INSERT INTO vdr_recording_native_metadata(backend_id,recording_key,backend_native_id,"
        "content_state,provider,title,provider_id,media_type,season_number,episode_number,episode_name)"
        "VALUES('default','recording-1','native/one','found','tvscraper','Testserie',42,'series',2,7,'Folge sieben');"
        "INSERT INTO vdr_recording_native_artwork VALUES('default','recording-1',3,'portrait','/private/poster.jpg');"));
    const ApiResponse seriesSummary = controller.getRecordings("default", "science-fiction", 10, 0);
    assert(contains(seriesSummary, "\"seasonNumber\":2,\"episodeNumber\":7"));
    assert(contains(seriesSummary, "\"title\":\"Testserie\""));
    assert(contains(seriesSummary, "&kind=gallery&index=3"));
    assert(!contains(seriesSummary, "/private/poster.jpg"));
    assert(contains(seriesSummary, "\"nativeCardMetadata\":{\"available\":true,\"mediaType\":\"series\",\"title\":\"Testserie\""));
    assert(database.execute(
        "UPDATE vdr_recording_native_metadata SET media_type='movie',title='Film aus Cache',"
        "preferred_artwork_path='/private/preferred.jpg' WHERE backend_id='default' AND recording_key='recording-1';"
        "DELETE FROM vdr_recording_native_artwork WHERE backend_id='default' AND recording_key='recording-1';"));
    assert(database.execute(
        "ALTER TABLE vdr_recording_native_metadata ADD COLUMN collection_id INTEGER DEFAULT 0;"
        "ALTER TABLE vdr_recording_native_metadata ADD COLUMN collection_name TEXT DEFAULT '';"
        "ALTER TABLE vdr_recording_native_metadata ADD COLUMN release_date TEXT DEFAULT '';"
        "UPDATE vdr_recording_native_metadata SET collection_id=71,collection_name='Filmreihe' "
        "WHERE backend_id='default' AND recording_key='recording-1';"));
    const auto movieSummary = repository.recordingCards("default", {"native/one"});
    assert(movieSummary.recordings.size() == 1U);
    assert(movieSummary.recordings.front().movieCollectionId == 71);
    assert(movieSummary.recordings.front().movieCollectionName == "Filmreihe");
    GenreRecordingPage filmGroup;
    assert(repository.movieCollectionPage("default", "tvscraper", 71, 1, 0, filmGroup));
    assert(filmGroup.totalCount == 1 && filmGroup.recordings.size() == 1U);
    assert(filmGroup.recordings.front().backendNativeId == "native/one");
    assert(repository.movieCollectionPage("default", "tvscraper", 71, 1, 1, filmGroup));
    assert(filmGroup.totalCount == 1 && filmGroup.recordings.empty());
    assert(repository.movieCollectionPage("remote", "tvscraper", 71, 1, 0, filmGroup));
    assert(filmGroup.totalCount == 0 && filmGroup.recordings.empty());
    assert(repository.movieCollectionPage("default", "tvscraper", 72, 1, 0, filmGroup));
    assert(filmGroup.totalCount == 0 && filmGroup.recordings.empty());
    const ApiResponse movieCard = controller.getRecordings("default", "science-fiction", 10, 0);
    assert(contains(movieCard, "\"nativeCardMetadata\":{\"available\":true,\"mediaType\":\"movie\",\"title\":\"Film aus Cache\""));
    assert(contains(movieCard, "&kind=preferred&index=0"));
    assert(!contains(movieCard, "seriesMetadata"));
    assert(!contains(movieCard, "/private/preferred.jpg"));
    assert(database.execute(
        "UPDATE vdr_recording_native_metadata SET media_type='series',title='Testserie',preferred_artwork_path='' WHERE backend_id='default' AND recording_key='recording-1';"
        "INSERT INTO vdr_recording_native_artwork VALUES('default','recording-1',3,'portrait','/private/poster.jpg');"));
    const ApiResponse remoteSummary = controller.getRecordings("remote", "science-fiction", 10, 0);
    assert(!contains(remoteSummary, "seriesMetadata"));
    assert(!contains(remoteSummary, "nativeCardMetadata"));

    assert(repository.replaceEvidence(recordingFolderEvidence(
        "default", "recording-1", "native/one")));

    assert(database.execute(
        "CREATE TABLE suite_metadata_manual_assignment_values(metadata_assignment_id TEXT,backend_id TEXT,"
        "resource_key TEXT,title TEXT,season_number INTEGER,episode_number INTEGER,media_type TEXT,"
        "poster_reference TEXT,revision INTEGER);"
        "INSERT INTO suite_metadata_entities(metadata_entity_id,media_type) "
        "VALUES('mdent_11111111111111111111111111111111','episode');"
        "INSERT INTO suite_metadata_assignments(metadata_assignment_id,metadata_target_id,metadata_entity_id,"
        "assignment_state,manual_assignment,relationship_locked) "
        "SELECT 'mdasg_11111111111111111111111111111111',metadata_target_id,"
        "'mdent_11111111111111111111111111111111','selected',1,1 FROM suite_metadata_target_bindings "
        "WHERE backend_id='default' AND resource_key='recording-1';"
        "INSERT INTO suite_metadata_manual_assignment_values VALUES('mdasg_11111111111111111111111111111111','default','recording-1',"
        "'Manuelle Serie',4,9,'episode','/var/cache/vdr-suite/recording-metadata/posters/manual.jpg',7);"));
    const ApiResponse lockedNativeGenre =
        controller.getRecordings(
            "default",
            "science-fiction",
            10,
            0);
    assert(lockedNativeGenre.statusCode == 200);
    assert(contains(lockedNativeGenre, "\"total\":0"));
    assert(!contains(lockedNativeGenre, "\"recordingId\":\"recording-id-1\""));

    const ApiResponse lockedRecordingOverview =
        controller.getOverview(
            "default",
            "recordings",
            "de",
            -1,
            -1);
    assert(lockedRecordingOverview.statusCode == 200);
    assert(contains(lockedRecordingOverview, "\"id\":\"action\""));
    assert(!contains(lockedRecordingOverview, "\"id\":\"science-fiction\""));

    const ApiResponse manualSummary =
        controller.getRecordings(
            "default",
            "action",
            10,
            0);
    assert(contains(manualSummary, "\"seasonNumber\":4,\"episodeNumber\":9"));
    assert(contains(manualSummary, "\"provider\":\"manual\""));
    assert(contains(manualSummary, "\"genreIds\":[\"action\"]"));
    assert(contains(manualSummary, "&assignmentRevision=7"));
    // A selected manual relationship stored under the native ID rather
    // than the cache key must still be found when no cache row has that key.
    assert(database.execute(
        "UPDATE suite_metadata_manual_assignment_values SET resource_key='native/one' "
        "WHERE metadata_assignment_id='mdasg_11111111111111111111111111111111';"));
    const auto aliasSummary = controller.getRecordings("default", "action", 1, 0);
    assert(contains(aliasSummary, "&assignmentRevision=7"));
    assert(contains(aliasSummary, "\"seasonNumber\":4,\"episodeNumber\":9"));
    assert(database.execute(
        "UPDATE suite_metadata_manual_assignment_values SET resource_key='recording-1' "
        "WHERE metadata_assignment_id='mdasg_11111111111111111111111111111111';"));
    assert(!contains(manualSummary, "&kind=gallery"));
    assert(!contains(manualSummary, "nativeCardMetadata"));

    assert(database.execute(
        "UPDATE suite_metadata_manual_assignment_values SET "
        "title='Manuelle Serie',season_number=0,episode_number=0,"
        "media_type='series' "
        "WHERE metadata_assignment_id="
        "'mdasg_11111111111111111111111111111111';"));

    const ApiResponse manualSeriesSummary =
        controller.getRecordings(
            "default",
            "action",
            10,
            0);

    assert(manualSeriesSummary.statusCode == 200);

    assert(
        contains(
            manualSeriesSummary,
            "\"seasonNumber\":2,\"episodeNumber\":7") &&
        "manual series presentation preserves native episode hierarchy");

    assert(contains(
        manualSeriesSummary,
        "\"title\":\"Manuelle Serie\""));

    assert(contains(
        manualSeriesSummary,
        "\"provider\":\"manual\""));

    assert(contains(
        manualSeriesSummary,
        "&assignmentRevision=7"));

    const ApiResponse initialOverview = controller.getOverview(
        "default", "epg", "de", now, now + 172800);
    assert(initialOverview.statusCode == 200);
    assert(contains(initialOverview, "\"taxonomy\":\"epg-browse-v1\""));
    assert(contains(initialOverview, "\"id\":\"movie\""));
    assert(contains(initialOverview, "\"id\":\"series\""));
    assert(contains(initialOverview, "\"id\":\"documentary\""));
    assert(contains(initialOverview, "\"id\":\"sports\""));
    assert(!contains(initialOverview, "\"id\":\"news\""));

    const ApiResponse initialMovies = controller.getEpg(
        "default", "movie", "", now, now + 172800, 10, 0);
    assert(initialMovies.statusCode == 200);
    assert(contains(initialMovies, "\"eventId\":\"100\""));
    assert(!contains(initialMovies, "\"eventId\":\"101\""));
    assert(contains(
        initialMovies,
        "/api/epg/cache/metadata/image?backend=default&channelId=C-1&eventId=100&kind=gallery&index=1"));
    assert(contains(initialMovies, "\"width\":500,\"height\":750"));

    assert(database.execute(
        "CREATE TABLE IF NOT EXISTS recording_series_hierarchy_overrides("
        "backend_id TEXT NOT NULL,recording_key TEXT NOT NULL,group_type TEXT NOT NULL,"
        "season_number INTEGER NOT NULL DEFAULT 0,group_label TEXT NOT NULL DEFAULT '',"
        "sort_order INTEGER NOT NULL DEFAULT 0,episode_start INTEGER NOT NULL DEFAULT 0,"
        "episode_end INTEGER NOT NULL DEFAULT 0,revision INTEGER NOT NULL DEFAULT 1,"
        "updated_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,PRIMARY KEY(backend_id,recording_key));"
        "INSERT INTO recording_series_hierarchy_overrides(backend_id,recording_key,group_type,"
        "season_number,group_label,sort_order,episode_start,episode_end,revision)"
        " VALUES('default','recording-1','special',0,'Pilot / Miniserie',-100,1,2,3);"));
    GenreBrowserApiRuntime& runtime = GenreBrowserApiRuntime::instance();
    assert(runtime.configure(database, backendRegistryService));

    // Actual SQLite membership and the production compact card projection.
    // Locked manual series metadata retains the canonical episode hierarchy.
    GenreRecordingPage membership;
    assert(runtime.recordingPage("default", "action", 10, 0, membership));
    assert(membership.totalCount == 1 && membership.recordings.size() == 1);
    const auto& member = membership.recordings.front();
    assert(member.movieCollectionId == 0 && member.movieCollectionName.empty());
    // Even if a stale native movie row still carries the collection ID,
    // the locked manual assignment is authoritative for membership.
    assert(database.execute("UPDATE vdr_recording_native_metadata SET media_type='movie' "
        "WHERE backend_id='default' AND recording_key='recording-1';"));
    assert(repository.movieCollectionPage("default", "tvscraper", 71, 10, 0, filmGroup));
    assert(filmGroup.totalCount == 0 && filmGroup.recordings.empty());
    assert(database.execute("UPDATE vdr_recording_native_metadata SET media_type='series' "
        "WHERE backend_id='default' AND recording_key='recording-1';"));
    PublicGenreRecordingItem card;
    const auto membershipSeed = GenreBrowserApiRuntime::projectRecordingCard(member, card);
    assert(membershipSeed == "folder:movies");
    assert(card.seriesFolderTitle == "Movies");
    assert(!card.seriesNativeMetadataAvailable); // manual selection, no native provider ID
    assert(card.cardTitle == "Manuelle Serie");
    assert(card.cardMediaType == "series");
    GenreRecordingItem manualMovie=member;
    manualMovie.seriesMetadataAvailable=false;
    manualMovie.nativeCardMetadataAvailable=false;
    manualMovie.seriesProvider="manual";
    manualMovie.seriesTitle="Manueller Filmtitel";
    manualMovie.genreIds={"action"};
    PublicGenreRecordingItem manualMovieCard;
    GenreBrowserApiRuntime::projectRecordingCard(manualMovie,manualMovieCard);
    assert(manualMovieCard.cardTitle=="Manueller Filmtitel");
    assert(manualMovieCard.cardMediaType=="movie");
    assert(card.seasonNumber == 2 && card.episodeNumber == 7);
    assert(card.seriesHierarchyOverrideAvailable);
    assert(card.seriesHierarchyGroupType == "special");
    assert(card.seriesHierarchySeasonNumber == 0);
    assert(card.seriesHierarchyGroupLabel == "Pilot / Miniserie");
    assert(card.seriesHierarchySortOrder == -100);
    assert(card.seriesHierarchyEpisodeStart == 1 && card.seriesHierarchyEpisodeEnd == 2);
    assert(card.seriesHierarchyRevision == 3);
    const auto webHierarchy = controller.getRecordings("default", "action", 10, 0);
    assert(contains(webHierarchy, "\"groupLabel\":\"Pilot / Miniserie\""));
    assert(contains(webHierarchy, "\"episodeStart\":1,\"episodeEnd\":2"));
    assert(card.genreIds == member.genreIds);
    assert(card.sizeMb == member.sizeMb);
    assert(contains(manualSeriesSummary, "\"title\":\"" + card.cardTitle + "\""));
    GenreRecordingItem noMetadata;
    PublicGenreRecordingItem plainCard;
    GenreBrowserApiRuntime::projectRecordingCard(noMetadata, plainCard);
    assert(plainCard.cardMediaType.empty() && plainCard.cardTitle.empty());
    assert(!plainCard.seriesHierarchyOverrideAvailable);

    // Same folder grouping for initial fallback/native members and different
    // seasons, without using native Recording identities as Series identity.
    GenreRecordingItem fallbackEpisode;
    fallbackEpisode.path = "Serien/Band_Of_Brothers/Staffel 1/04_Die_Neuen";
    fallbackEpisode.title = "04_Die_Neuen";
    fallbackEpisode.genreIds = {"series"};
    GenreRecordingItem nativeEpisode = fallbackEpisode;
    nativeEpisode.path = "serien/band_of_brothers/Staffel 2/09_Warum_wir_kaempfen";
    nativeEpisode.seriesMetadataAvailable = true;
    nativeEpisode.seriesTitle = "Band of Brothers";
    nativeEpisode.seriesProvider = "tvscraper";
    nativeEpisode.seriesProviderId = -74205;
    PublicGenreRecordingItem fallbackCard, nativeCard;
    const auto fallbackSeed =
        GenreBrowserApiRuntime::projectRecordingCard(fallbackEpisode, fallbackCard);
    const auto nativeSeed =
        GenreBrowserApiRuntime::projectRecordingCard(nativeEpisode, nativeCard);
    assert(fallbackSeed == "folder:serien/band_of_brothers");
    assert(fallbackSeed == nativeSeed);
    auto unicodeEpisode = fallbackEpisode;
    unicodeEpisode.path = "Serien/ÄRZTE/Staffel 1/Folge";
    PublicGenreRecordingItem unicodeCard;
    assert(GenreBrowserApiRuntime::projectRecordingCard(unicodeEpisode, unicodeCard) == "folder:serien/ärzte");
    unicodeEpisode.path = "Serien/ärzte/Staffel 2/Folge";
    assert(GenreBrowserApiRuntime::projectRecordingCard(unicodeEpisode, unicodeCard) == "folder:serien/ärzte");
    unicodeEpisode.path = "Serien/\u0130/Staffel 1/Folge";
    assert(GenreBrowserApiRuntime::projectRecordingCard(unicodeEpisode, unicodeCard) ==
        "folder:serien/i\u0307");
    unicodeEpisode.path = "Serien/\U00010400/Folge";
    assert(GenreBrowserApiRuntime::projectRecordingCard(unicodeEpisode, unicodeCard) ==
        "folder:serien/\U00010428");
    unicodeEpisode.path = "Serien/ABC\xFF/Folge";
    assert(GenreBrowserApiRuntime::projectRecordingCard(unicodeEpisode, unicodeCard) ==
        "folder:serien/abc\xFF");
    assert(fallbackCard.seriesFolderTitle == "Band_Of_Brothers");
    assert(!fallbackCard.seriesNativeMetadataAvailable);
    assert(nativeCard.seriesNativeMetadataAvailable);
    nativeEpisode.path = "Serien/Andere Serie/Folge";
    PublicGenreRecordingItem anotherCard;
    assert(GenreBrowserApiRuntime::projectRecordingCard(nativeEpisode, anotherCard) !=
        nativeSeed);
    nativeEpisode.path.clear();
    nativeEpisode.title = "Folge neun";
    PublicGenreRecordingItem nativeOnlyCard;
    assert(GenreBrowserApiRuntime::projectRecordingCard(nativeEpisode, nativeOnlyCard) ==
        "native:tvscraper:-74205");
    fallbackEpisode.path.clear();
    fallbackEpisode.title = "Beispielserie";
    PublicGenreRecordingItem titleOnlyCard;
    assert(GenreBrowserApiRuntime::projectRecordingCard(fallbackEpisode, titleOnlyCard) ==
        "title:beispielserie");
    PublicGenreRecordingItem notSeries;
    assert(GenreBrowserApiRuntime::projectRecordingCard(noMetadata, notSeries).empty());

    // Exercise the production projection against the same SQLite index
    // used by the established Web overview, including cross-page ordering.
    GenreOverview canonical;
    assert(runtime.recordingOverview("default", "de", canonical));
    ApiResponse webOverview;
    assert(runtime.tryHandleGet(
        "/api/metadata/genres?backend=default&scope=recordings&locale=de",
        webOverview));
    assert(webOverview.statusCode == 200);
    PublicGenreCollectionRequest request;
    request.backendId = "default";
    request.limit = 1;
    assert(!canonical.genres.empty());
    assert(!backendRegistryService.getBackend("default")->online);
    // A registered, enabled but offline backend has the same persisted facets.
    std::string previousGenreId;
    for (std::size_t offset = 0; offset < canonical.genres.size(); ++offset)
    {
        request.offset = offset;
        const auto page = runtime.recordingOverviewPage(request, backendRegistryService);
        assert(page.status == PublicGenreCollectionStatus::ok);
        assert(page.totalCount == canonical.genres.size());
        assert(page.totalItems == static_cast<std::size_t>(canonical.distinctItemCount));
        assert(page.assignmentCount == static_cast<std::size_t>(canonical.assignmentCount));
        assert(page.genres.size() == 1);
        const auto& item = page.genres.front();
        assert(previousGenreId < item.genreId);
        previousGenreId = item.genreId;
        assert(item.displayOrder < canonical.genres.size());
        const auto& expected = canonical.genres[item.displayOrder];
        assert(item.genreId == expected.genreId);
        assert(item.label == expected.label);
        assert(item.known == expected.known);
        assert(item.count == static_cast<std::size_t>(expected.itemCount));
        assert(item.activeCount == static_cast<std::size_t>(expected.activeCount));
        assert(item.staleCount == static_cast<std::size_t>(expected.staleCount));
        assert(item.conflictCount == static_cast<std::size_t>(expected.conflictCount));
        assert(contains(webOverview, "\"id\":\"" + item.genreId + "\""));
    }
    assert(contains(webOverview, "\"totalItems\":" +
        std::to_string(canonical.distinctItemCount)));
    assert(contains(webOverview, "\"assignmentCount\":" +
        std::to_string(canonical.assignmentCount)));

    request.offset = 0;
    request.backendId = "remote";
    GenreOverview remoteCanonical;
    assert(runtime.recordingOverview("remote", "de", remoteCanonical));
    assert(!backendRegistryService.getBackend("remote")->online);
    const auto remotePage = runtime.recordingOverviewPage(request, backendRegistryService);
    assert(remotePage.status == PublicGenreCollectionStatus::ok);
    assert(remotePage.totalItems == static_cast<std::size_t>(remoteCanonical.distinctItemCount));
    assert(remotePage.assignmentCount == static_cast<std::size_t>(remoteCanonical.assignmentCount));
    request.backendId = "missing-genre-backend";
    assert(runtime.recordingOverviewPage(request, backendRegistryService).status ==
        PublicGenreCollectionStatus::unavailable);
    BackendNode disabled;
    disabled.backendId = "disabled-genre-backend";
    disabled.enabled = false;
    registry.addBackend(disabled);
    request.backendId = disabled.backendId;
    assert(runtime.recordingOverviewPage(request, backendRegistryService).status ==
        PublicGenreCollectionStatus::unavailable);

    FakeEpgResolver resolver;
    runtime.registerEpgScraperMetadataResolver("default", resolver);

    ApiResponse routed;
    assert(runtime.tryHandleGet(
        "/api/metadata/genres?backend=default&scope=epg&from=" +
            std::to_string(now) + "&until=" +
            std::to_string(now + 172800),
        routed));
    assert(routed.statusCode == 200);
    assert(resolver.calls == 0);
    assert(!runtime.tryHandleGet("/api/vdr/live/overlay", routed));

    const std::int64_t drainStarted = nowEpochSeconds();
    std::int64_t nextEligible = 0;
    assert(runtime.continueEpgEnrichment(
        "default", now, now + 172800, 70, &nextEligible));
    assert(resolver.calls == 70);
    assert(nextEligible >= drainStarted && nextEligible <= nowEpochSeconds());
    assert(runtime.continueEpgEnrichment(
        "default", now, now + 172800, 70, &nextEligible));
    assert(resolver.calls == 70);
    // The two failed transport resolutions retain their existing sixty-second
    // retry policy; no immediate empty-query loop after a successful drain.
    assert(nextEligible >= drainStarted + 61);
    assert(nextEligible <= nowEpochSeconds() + 61);

    ApiResponse series;
    assert(runtime.tryHandleGet(
        "/api/metadata/genres/epg?backend=default&contentClass=series"
        "&from=" + std::to_string(now) +
        "&until=" + std::to_string(now + 172800),
        series));
    assert(series.statusCode == 200);
    assert(contains(series, "\"eventId\":\"101\""));
    assert(contains(series, "\"title\":\"Criminal Intent - Verbrechen im Visier\""));
    assert(contains(
        series,
        "/api/epg/cache/artwork?backend=default&channelId=C-1&eventId=101"));
    assert(contains(series, "\"width\":1280,\"height\":720"));
    assert(!contains(series, "Sportschau"));
    assert(!contains(series, "Tagesschau"));
    assert(!contains(series, "Tagesthemen"));

    ApiResponse sports;
    assert(runtime.tryHandleGet(
        "/api/metadata/genres/epg?backend=default&contentClass=sports"
        "&from=" + std::to_string(now) +
        "&until=" + std::to_string(now + 172800),
        sports));
    assert(sports.statusCode == 200);
    assert(contains(sports, "Sportschau"));
    assert(!contains(sports, "Tagesschau"));
    assert(!contains(sports, "Tagesthemen"));

    ApiResponse movies;
    assert(runtime.tryHandleGet(
        "/api/metadata/genres/epg?backend=default&contentClass=movie"
        "&from=" + std::to_string(now) +
        "&until=" + std::to_string(now + 172800),
        movies));
    assert(movies.statusCode == 200);
    assert(contains(movies, "\"eventId\":\"100\""));
    assert(!contains(movies, "\"eventId\":\"101\""));
    assert(contains(movies, "\"channelName\":\"Das Erste HD\""));
    assert(contains(movies, "\"available\":true"));
    assert(contains(
        movies,
        "/api/epg/cache/metadata/image?backend=default&channelId=C-1&eventId=100&kind=gallery&index=1"));

    ApiResponse thriller;
    assert(runtime.tryHandleGet(
        "/api/metadata/genres/epg?backend=default&contentClass=movie"
        "&genre=thriller&from=" + std::to_string(now) +
        "&until=" + std::to_string(now + 172800),
        thriller));
    assert(thriller.statusCode == 200);
    assert(contains(thriller, "\"eventId\":\"100\""));
    assert(contains(
        thriller,
        "/api/epg/cache/metadata/image?backend=default&channelId=C-1&eventId=100&kind=gallery&index=1"));

    // Hold a real SQLite writer transaction on an independent handle.
    // The failed batch must stop after the first candidate; nothing is
    // lost and both candidates are eligible once the writer releases.
    const std::string start = std::to_string(now + 600);
    const std::string end = std::to_string(now + 3600);
    assert(database.execute(
        "INSERT INTO epg_events VALUES"
        "('contention-test','C-1','9001','First','','','" + start +
        "','" + end + "',3000,''),"
        "('contention-test','C-1','9002','Second','','','" + start +
        "','" + end + "',3000,'');"));
    FakeEpgResolver contentionResolver;
    runtime.registerEpgScraperMetadataResolver("contention-test", contentionResolver);
    Database competingWriter;
    assert(competingWriter.open(filename));
    assert(competingWriter.execute("BEGIN IMMEDIATE TRANSACTION;"));
    assert(sqlite3_busy_timeout(database.handle(), 0) == SQLITE_OK);
    const auto retryStarted = nowEpochSeconds();
    std::int64_t retryEpoch = 0;
    assert(!runtime.continueEpgEnrichment(
        "contention-test", now, now + 172800, 8, &retryEpoch));
    assert(contentionResolver.calls == 1);
    assert(retryEpoch >= retryStarted + 60);
    assert(retryEpoch <= nowEpochSeconds() + 60);
    assert(competingWriter.execute("ROLLBACK;"));
    competingWriter.close();
    assert(sqlite3_busy_timeout(database.handle(), 5000) == SQLITE_OK);
    assert(runtime.continueEpgEnrichment(
        "contention-test", now, now + 172800, 8, &retryEpoch));
    assert(contentionResolver.calls == 3);
    assert(runtime.continueEpgEnrichment(
        "contention-test", now, now + 172800, 8, &retryEpoch));
    assert(contentionResolver.calls == 3);

    runtime.reset();
    database.close();
    std::remove(filename.c_str());
    std::remove((filename + "-wal").c_str());
    std::remove((filename + "-shm").c_str());
    std::cout << "genre browser controller hierarchy ok\n";
    return 0;
}
