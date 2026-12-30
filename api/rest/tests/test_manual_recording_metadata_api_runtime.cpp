#include "Database.h"
#include "ManualRecordingMetadataApiRuntime.h"
#include "MetadataController.h"
#include "MetadataRepository.h"
#include "MediaImport.h"
#include "RecordingMetadataCandidateProvider.h"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include <cstdlib>
#include <unistd.h>

namespace
{
class FakeProvider final : public IRecordingMetadataCandidateProvider
{
public:
    std::string lastQuery;
    std::string lastSeriesId;
    RecordingMetadataCandidateKind lastKind =
        RecordingMetadataCandidateKind::Movie;
    int lastSeason = 0;
    int lastLimit = 0;
    int creditCalls = 0;
    int facetCalls = 0;
    int seasonCalls = 0;
    int episodeCalls = 0;
    bool wrongSeasonParent = false;
    bool movieFacets(RecordingMetadataCandidate& movie) override {
        ++facetCalls; movie.facetsAvailable = true; movie.genres = {"Drama"};
        movie.collectionId = "42"; movie.collectionName = "Test Collection"; return true;
    }
    int searchCalls = 0;
    bool emptyCredits = false;
    bool ambiguousResolve = false;
    bool identicalEpisodes = false;
    bool episodeLookupUnavailable = false;
    std::string creditError;
    bool creditProviderAvailable = true;
    int trailerCalls = 0;
    std::string lastTrailerMediaType;
    std::string lastTrailerExternalId;

    RecordingMetadataCandidatePage search(
        const std::string& query,
        RecordingMetadataCandidateKind kind,
        int limit) override
    {
        ++searchCalls;
        lastQuery = query;
        lastKind = kind;
        lastLimit = limit;
        RecordingMetadataCandidate candidate;
        candidate.kind = kind;
        candidate.providerId = "tmdb";
        candidate.externalNamespace =
            kind == RecordingMetadataCandidateKind::Movie ? "movie" : "tv";
        candidate.externalId =
            kind == RecordingMetadataCandidateKind::Movie ? "13" : "19885";
        candidate.title =
            kind == RecordingMetadataCandidateKind::Movie
                ? "Forrest Gump"
                : "Sherlock";
        candidate.originalTitle = candidate.title;
        // Two fictional shows have exactly the same localized/original
        // series title, but different identities and eighth episodes.
        if (kind == RecordingMetadataCandidateKind::Series &&
            query == "Harbor Watch")
        {
            RecordingMetadataCandidatePage page;
            page.attempted = true;
            page.providerAvailable = true;
            page.providerId = "tmdb";
            candidate.externalId = "7101";
            candidate.title = "Harbor Watch";
            candidate.originalTitle = "Harbor Watch";
            candidate.releaseDate = "1999-10-20";
            page.candidates.push_back(candidate);
            candidate.externalId = "7202";
            candidate.releaseDate = "2023-08-31";
            page.candidates.push_back(candidate);
            return page;
        }
        // Generic international film series: full filename-style phrase is
        // not indexed by the provider, but a common title prefix returns two
        // differently numbered films with translated display titles.
        if (kind == RecordingMetadataCandidateKind::Movie &&
            query == "Solar Voyage Deel 2 The Red Horizon")
        {
            RecordingMetadataCandidatePage noMatch;
            noMatch.attempted = true;
            noMatch.providerAvailable = true;
            noMatch.providerId = "tmdb";
            return noMatch;
        }
        if (kind == RecordingMetadataCandidateKind::Movie &&
            query == "Solar Voyage")
        {
            RecordingMetadataCandidatePage matches;
            matches.attempted = true;
            matches.providerAvailable = true;
            matches.providerId = "tmdb";
            RecordingMetadataCandidate first = candidate;
            first.externalId = "5001";
            first.title = "Solarreise – Teil 1";
            first.originalTitle = "Solar Voyage - Part One: The Beginning";
            first.releaseDate = "2023-12-01";
            RecordingMetadataCandidate second = candidate;
            second.externalId = "5002";
            second.title = "Solarreise – Teil 2";
            second.originalTitle = "Solar Voyage - Part Two: The Red Horizon";
            second.releaseDate = "2024-04-11";
            matches.candidates = {first, second};
            if (ambiguousResolve)
            {
                RecordingMetadataCandidate equal = second;
                equal.externalId = "5003";
                matches.candidates.push_back(equal);
            }
            return matches;
        }
        if (kind == RecordingMetadataCandidateKind::Series &&
            query == "Star Wars-Andor")
        {
            RecordingMetadataCandidatePage noMatch;
            noMatch.attempted = true;
            noMatch.providerAvailable = true;
            noMatch.providerId = "tmdb";
            return noMatch;
        }
        if (kind == RecordingMetadataCandidateKind::Series &&
            query == "Andor")
        {
            candidate.externalId = "4321";
            candidate.title = "Star Wars: Andor";
            candidate.originalTitle = candidate.title;
        }
        if (kind == RecordingMetadataCandidateKind::Series &&
            query == "Foundation")
        {
            candidate.externalId = "777";
            candidate.title = "Foundation";
            candidate.originalTitle = candidate.title;
        }
        candidate.overview = "Candidate overview";
        candidate.releaseDate = query == "Foundation"
            ? "2021-09-24" : "1994-07-06";
        candidate.posterReference = "/candidate.jpg";

        RecordingMetadataCandidatePage page;
        page.attempted = true;
        page.providerAvailable = true;
        page.providerId = "tmdb";
        page.candidates.push_back(candidate);
        if (kind == RecordingMetadataCandidateKind::Series &&
            query == "Foundation")
        {
            // Identical TMDb title, different series premiere year.
            RecordingMetadataCandidate older = candidate;
            older.externalId = "778";
            older.releaseDate = "1951-09-24";
            page.candidates.push_back(older);
        }
        if (ambiguousResolve)
        {
            RecordingMetadataCandidate second = candidate;
            second.externalId = "9999";
            page.candidates.push_back(second);
        }
        return page;
    }

    RecordingMetadataCandidatePage seasons(
        const std::string& seriesExternalId,
        int limit) override
    {
        ++seasonCalls;
        lastSeriesId = seriesExternalId;
        lastLimit = limit;
        RecordingMetadataCandidate candidate;
        candidate.kind = RecordingMetadataCandidateKind::Season;
        candidate.providerId = "tmdb";
        candidate.externalNamespace = "tv-season";
        candidate.externalId = "3624";
        candidate.parentExternalId = wrongSeasonParent ? "999999" : seriesExternalId;
        candidate.title = "Staffel 1";
        candidate.posterReference = "/season.jpg";
        candidate.seasonNumber = 1;

        RecordingMetadataCandidatePage page;
        page.attempted = true;
        page.providerAvailable = true;
        page.providerId = "tmdb";
        page.candidates.push_back(candidate);
        return page;
    }

    RecordingMetadataCandidatePage episodes(
        const std::string& seriesExternalId,
        int seasonNumber,
        int limit) override
    {
        ++episodeCalls;
        lastSeriesId = seriesExternalId;
        lastSeason = seasonNumber;
        lastLimit = limit;
        if (episodeLookupUnavailable &&
            (seriesExternalId == "7101" || seriesExternalId == "7202"))
        {
            RecordingMetadataCandidatePage failed;
            failed.attempted = true;
            failed.providerAvailable = false;
            failed.error = "simulated provider outage";
            return failed;
        }
        RecordingMetadataCandidate candidate;
        candidate.kind = RecordingMetadataCandidateKind::Episode;
        candidate.providerId = "tmdb";
        candidate.externalNamespace = "tv-episode";
        candidate.externalId = "123";
        candidate.parentExternalId = seriesExternalId;
        candidate.title = seriesExternalId == "4321"
            ? "Waren Sie schon einmal in Ghorman"
            : seriesExternalId == "777"
                ? "Erwachen"
                : seriesExternalId == "7101"
                    ? "Das geheimnisvolle Signal"
                    : seriesExternalId == "7202"
                        ? (identicalEpisodes
                            ? "Das geheimnisvolle Signal" : "Gesucht")
                        : "Ein Fall von Pink";
        if (seriesExternalId == "7101" || seriesExternalId == "7202")
            candidate.episodeNumber = 8;
        else if (seriesExternalId == "4321")
            candidate.episodeNumber = 4;
        else if (seriesExternalId == "777")
            candidate.episodeNumber = 5;
        candidate.posterReference = "/episode.jpg";
        candidate.seasonNumber = seasonNumber;
        if (candidate.episodeNumber == 0) candidate.episodeNumber = 1;

        RecordingMetadataCandidatePage page;
        page.attempted = true;
        page.providerAvailable = true;
        page.providerId = "tmdb";
        page.candidates.push_back(candidate);
        return page;
    }

    RecordingMetadataCastPage movieCredits(
        const std::string& movieExternalId,
        int limit) override
    {
        ++creditCalls;
        assert(movieExternalId == "13");
        assert(limit == 128);
        RecordingMetadataCastPage page;
        page.attempted = true;
        page.providerAvailable = creditProviderAvailable;
        page.providerId = "tmdb";
        page.error = creditError;
        if (!page.error.empty() || emptyCredits) return page;

        RecordingMetadataCastMember first;
        first.providerId = "tmdb";
        first.externalNamespace = "person";
        first.externalId = "31";
        first.name = "Tom Hanks";
        first.characterName = "Forrest Gump";
        first.order = 0;
        page.cast.push_back(first);

        RecordingMetadataCastMember second;
        second.providerId = "tmdb";
        second.externalNamespace = "person";
        second.externalId = "32";
        second.name = "Robin Wright";
        second.characterName = "Jenny Curran";
        second.order = 1;
        page.cast.push_back(second);
        return page;
    }

    RecordingMetadataTrailerPage trailers(
        const std::string& mediaType,
        const std::string& externalId,
        int limit) override
    {
        ++trailerCalls;
        lastTrailerMediaType = mediaType;
        lastTrailerExternalId = externalId;
        assert(limit == 8);

        RecordingMetadataTrailerPage page;
        page.attempted = true;
        page.providerAvailable = true;
        page.providerId = "tmdb";

        RecordingMetadataTrailer trailer;
        trailer.providerId = "youtube";
        trailer.externalId = "abcdefghijk";
        trailer.title = "Offizieller Trailer";
        trailer.language = "de";
        trailer.official = true;
        page.trailers.push_back(trailer);
        return page;
    }
};

ApiResponse post(
    ManualRecordingMetadataApiRuntime& runtime,
    const std::string& route,
    const std::string& body,
    const std::string& actor = "user:test-admin")
{
    ApiResponse response;
    assert(runtime.tryHandlePost(route, body, actor, response));
    return response;
}

std::string assignmentBody(const std::string& resourceKey)
{
    return
        "{"
        "\"resourceKey\":\"" + resourceKey + "\","
        "\"providerId\":\"tmdb\","
        "\"externalNamespace\":\"movie\","
        "\"externalId\":\"13\","
        "\"mediaType\":\"movie\","
        "\"title\":\"Forrest Gump\","
        "\"originalTitle\":\"Forrest Gump\","
        "\"overview\":\"Selected candidate\","
        "\"releaseDate\":\"1994-07-06\","
        "\"posterReference\":\"/candidate.jpg\","
        "\"seasonNumber\":0,"
        "\"episodeNumber\":0,"
        "\"expectedRevision\":0"
        "}";
}
}

static void testMovieMatchCache()
{
    using Cache = MovieMetadataMatchCache;
    Cache cache;
    const auto now = Cache::Clock::time_point{};
    std::array<unsigned char, 32> credential{};
    const Cache::Key key{"backend-a", "de-DE", credential, "Film", 2024, RecordingMetadataCandidateKind::Movie};
    RecordingMetadataCandidate original, read;
    original.externalId = "42";
    original.overview = "metadata";
    cache.put(key, original, now);
    assert(cache.get(key, read, now) && read.externalId == "42");
    auto foreign = key;
    std::get<0>(foreign) = "backend-b";
    assert(!cache.get(foreign, read, now));
    foreign = key;
    std::get<2>(foreign)[0] = 1;
    assert(!cache.get(foreign, read, now));
    foreign = key;
    std::get<1>(foreign) = "fr-FR";
    assert(!cache.get(foreign, read, now));
    foreign = key;
    std::get<4>(foreign) = 2025;
    assert(!cache.get(foreign, read, now));
    foreign = key;
    std::get<5>(foreign) = RecordingMetadataCandidateKind::Series;
    assert(!cache.get(foreign, read, now));
    assert(cache.get(key, read, now + Cache::Lifetime - std::chrono::seconds(1)));
    auto enriched = original;
    enriched.facetsAvailable = true;
    enriched.genres = {"Drama"};
    enriched.collectionId = "77";
    cache.put(key, enriched, now + std::chrono::seconds(30));
    assert(cache.get(key, read, now + std::chrono::seconds(31)));
    assert(read.facetsAvailable && read.collectionId == "77");
    assert(!cache.get(key, read, now + Cache::Lifetime));

    Cache bounded;
    for (std::size_t i = 0; i < Cache::MaximumEntries; ++i)
    {
        auto item = key;
        std::get<3>(item) = std::to_string(i);
        bounded.put(item, original, now);
    }
    auto first = key, second = key, extra = key;
    std::get<3>(first) = "0";
    std::get<3>(second) = "1";
    std::get<3>(extra) = "extra";
    assert(bounded.get(first, read, now));
    bounded.put(extra, original, now);
    assert(!bounded.get(second, read, now));
    assert(bounded.get(first, read, now));
    original.overview.assign(Cache::MaximumTextBytes + 1U, 'x');
    bounded.put(key, original, now);
    assert(!bounded.get(key, read, now));
}

int main()
{
    testMovieMatchCache();
    Database database;
    assert(database.open(":memory:"));
    assert(database.execute(
        "CREATE TABLE vdr_recording_cache("
        "backend_id TEXT NOT NULL,"
        "cache_key TEXT NOT NULL,"
        "backend_native_id TEXT NOT NULL DEFAULT '',"
        "PRIMARY KEY(backend_id,cache_key));"
        "INSERT INTO vdr_recording_cache VALUES"
        "('living-room','genre/key','genre-native');"));
    MetadataRepository repository(database);
    FakeProvider provider;
    MetadataController controller(repository, &provider);

    // Real API-to-writer integration, using a disposable existing VDR
    // recording. No FFmpeg, reimport, live VDR or TMDb/network lookup.
    char nativeRootTemplate[] = "/tmp/vdr-suite-meta6-native-XXXXXX";
    const char* createdRoot = ::mkdtemp(nativeRootTemplate);
    assert(createdRoot != nullptr);
    const std::filesystem::path nativeRoot(createdRoot);
    const auto nativeRecording = nativeRoot / "Serien" / "Andor" /
        "2026-10-28.17.06.1-0.rec";
    std::filesystem::create_directories(nativeRecording);
    const std::string legacyInfo =
        "C Channel\nT DE - Star Wars Andor S01E01\n"
        "S Imported via VDR-Suite Media Tools\n"
        "E 123 456 789 4E 00\nF 25\n";
    std::ofstream(nativeRecording / "info", std::ios::binary) << legacyInfo;
    std::ofstream(nativeRecording / "index", std::ios::binary) << "index";
    std::ofstream(nativeRecording / "00001.ts", std::ios::binary) << "video-bytes";

    int nativeUpdateCalls = 0;
    controller.setNativeInfoUpdate(
        [&nativeUpdateCalls, &nativeRoot, &nativeRecording](
            const ManualRecordingMetadataSelection& selected,
            const ManualRecordingMetadataAssignment& assigned) {
            ++nativeUpdateCalls;
            assert(selected.backendId == "living-room");
            assert(assigned.found);
            if (selected.mediaType != "episode")
                return selected.title == "Forrest Gump";
            assert(selected.resourceKey == "episode/key");
            assert(assigned.resourceKey == "episode/key");
            assert(selected.seriesTitle == "Star Wars: Andor" ||
                   selected.seriesTitle == "Foundation");
            vdrsuite::mediatools::ImportConfirmedMetadata confirmed;
            confirmed.mediaType = assigned.mediaType;
            confirmed.title = assigned.title;
            confirmed.seriesTitle = selected.seriesTitle;
            confirmed.overview = assigned.overview;
            confirmed.seasonNumber = assigned.seasonNumber;
            confirmed.episodeNumber = assigned.episodeNumber;
            return vdrsuite::mediatools::updateConfirmedNativeVdrInfo(
                nativeRoot, nativeRecording, confirmed);
        });

    ManualRecordingMetadataApiRuntime& runtime =
        ManualRecordingMetadataApiRuntime::instance();
    runtime.reset();
    runtime.registerController(controller);

    std::vector<std::string> presentationChanges;
    runtime.registerRecordingPresentationChangedCallback(
        [&presentationChanges](const std::string& backendId,
                               const std::string& recordingNativeId)
        {
            assert(!recordingNativeId.empty());
            presentationChanges.push_back(backendId);
        });

    {
        const ApiResponse response = post(
            runtime,
            "/api/backends/living-room/recordings/metadata/search",
            "{\"query\":\"Forrest Gump\",\"kind\":\"movie\",\"limit\":5}");
        assert(response.statusCode == 200);
        assert(response.body.find("Forrest Gump") != std::string::npos);
        assert(response.body.find("\"externalId\":\"13\"") != std::string::npos);
        assert(provider.lastQuery == "Forrest Gump");
        assert(provider.lastKind == RecordingMetadataCandidateKind::Movie);
        assert(provider.lastLimit == 5);
        assert(provider.creditCalls == 0);
    }

    {
        ApiResponse response;
        assert(runtime.resolveReadOnly("facet-test", R"({"title":"Forrest Gump","kind":"movie"})", "user:test-admin", response));
        assert(response.statusCode == 200 && provider.facetCalls == 0);
        const int beforeFacetSearch = provider.searchCalls;
        const std::string request = R"({"title":"Forrest Gump","kind":"movie","includeFacets":1})";
        assert(runtime.resolveReadOnly("facet-test", request, "user:test-admin", response));
        assert(response.statusCode == 200);
        assert(response.body.find("\"genres\":[\"Drama\"]") != std::string::npos);
        assert(response.body.find("\"collectionId\":\"42\"") != std::string::npos);
        assert(runtime.resolveReadOnly("facet-test", request, "user:test-admin", response));
        assert(provider.facetCalls == 1 && provider.searchCalls == beforeFacetSearch);
    }
    // IPTV.8c: series title artwork uses the same Core matcher, never asks
    // the provider for a made-up episode, and shares the bounded match cache.
    {
        ApiResponse first, warm, foreign, invalid, ambiguous, missing;
        const int searches = provider.searchCalls, episodes = provider.episodeCalls;
        const std::string request = R"({"title":"Foundation","kind":"series","year":2021,"seriesOnly":1})";
        assert(runtime.resolveReadOnly("vod-backend", request, "user:test-admin", first));
        assert(first.statusCode == 200 && first.body.find("\"mediaType\":\"series\"") != std::string::npos);
        assert(first.body.find("\"externalId\":\"777\"") != std::string::npos);
        assert(first.body.find("\"episode\":") == std::string::npos);
        assert(first.headers.at("Cache-Control") == "no-store");
        assert(runtime.resolveReadOnly("vod-backend", request, "user:test-admin", warm));
        assert(warm.body == first.body && provider.searchCalls == searches + 1);
        assert(runtime.resolveReadOnly("vod-other", request, "user:test-admin", foreign));
        assert(foreign.statusCode == 200 && provider.searchCalls == searches + 2);
        assert(runtime.resolveReadOnly("vod-backend", R"({"title":"Foundation","kind":"series","seriesOnly":1})", "user:test-admin", ambiguous));
        assert(ambiguous.body.find("\"status\":\"ambiguous\"") != std::string::npos);
        assert(runtime.resolveReadOnly("vod-backend", R"({"title":"Foundation","kind":"series","seriesOnly":1,"year":2022})", "user:test-admin", missing));
        assert(missing.body.find("\"status\":\"not_found\"") != std::string::npos);
        assert(runtime.resolveReadOnly("vod-backend", R"({"title":"Sherlock","kind":"series"})", "user:test-admin", invalid));
        assert(invalid.statusCode == 400);
        assert(runtime.resolveReadOnly("vod-backend", R"({"title":"Sherlock","kind":"series","seriesOnly":1,"seasonNumber":1,"episodeNumber":1})", "user:test-admin", invalid));
        assert(invalid.statusCode == 400);
        assert(runtime.resolveReadOnly("vod-backend", R"({"title":"Forrest Gump","kind":"movie","seriesOnly":1})", "user:test-admin", invalid));
        assert(invalid.statusCode == 400);
        assert(provider.episodeCalls == episodes && nativeUpdateCalls == 0);
    }
    // CORE1: one deterministic, read-only TMDb resolution shared by all
    // frontends. No metadata assignment, native writer or video import.
    {
        ApiResponse response;
        assert(runtime.resolveReadOnly("living-room",
            "{\"title\":\"Sherlock\",\"kind\":\"series\","
            "\"seasonNumber\":1,\"episodeNumber\":1}",
            "user:test-admin", response));
        assert(response.statusCode == 200);
        assert(response.body.find("\"status\":\"matched\"") != std::string::npos);
        assert(response.body.find("\"series\":") != std::string::npos);
        assert(response.body.find("\"episode\":") != std::string::npos);
        assert(response.body.find("Ein Fall von Pink") != std::string::npos);
        assert(response.body.find("\"season\":") == std::string::npos);
        assert(provider.seasonCalls == 0);
        const auto request = R"({"title":"Sherlock","kind":"series","seasonNumber":1,"episodeNumber":1,"includeSeason":1})";
        assert(runtime.resolveReadOnly("living-room", request, "user:test-admin", response));
        assert(response.statusCode == 200 && provider.seasonCalls == 1);
        assert(response.body.find("\"season\":") != std::string::npos);
        assert(response.body.find("/season.jpg") != std::string::npos);
        provider.wrongSeasonParent = true;
        assert(runtime.resolveReadOnly("living-room", request, "user:test-admin", response));
        assert(response.statusCode == 200 && provider.seasonCalls == 2);
        assert(response.body.find("\"status\":\"matched\"") != std::string::npos);
        assert(response.body.find("\"season\":") == std::string::npos);
        provider.wrongSeasonParent = false;
        assert(nativeUpdateCalls == 0);
    }
    {
        ApiResponse response;
        assert(runtime.resolveReadOnly("living-room",
            "{\"title\":\"Star Wars-Andor\",\"kind\":\"series\","
            "\"seasonNumber\":2,\"episodeNumber\":4}",
            "user:test-admin", response));
        assert(response.statusCode == 200);
        assert(response.body.find("\"status\":\"matched\"") != std::string::npos);
        assert(response.body.find("Star Wars: Andor") != std::string::npos);
        assert(response.body.find("Waren Sie schon einmal in Ghorman") !=
            std::string::npos);
        assert(provider.lastQuery == "Andor");
        assert(provider.lastSeriesId == "4321");
        assert(nativeUpdateCalls == 0);
    }
    {
        ApiResponse response;
        assert(runtime.resolveReadOnly("living-room",
            "{\"title\":\"Sherlock\",\"kind\":\"series\","
            "\"seasonNumber\":1,\"episodeNumber\":8}",
            "user:test-admin", response));
        assert(response.statusCode == 200);
        assert(response.body.find("\"status\":\"not_found\"") !=
            std::string::npos);
        assert(nativeUpdateCalls == 0);
    }
    // The year is part of the central candidate identity for TV series
    // as well as films. The same show name without year stays ambiguous.
    {
        ApiResponse response;
        assert(runtime.resolveReadOnly("living-room",
            "{\"title\":\"Foundation\",\"kind\":\"series\","
            "\"seasonNumber\":1,\"episodeNumber\":5}",
            "user:test-admin", response));
        assert(response.statusCode == 200);
        assert(response.body.find("\"status\":\"ambiguous\"") !=
            std::string::npos);
        assert(nativeUpdateCalls == 0);
    }
    {
        ApiResponse response;
        assert(runtime.resolveReadOnly("living-room",
            "{\"title\":\"Foundation\",\"kind\":\"series\","
            "\"year\":2021,\"seasonNumber\":1,\"episodeNumber\":5}",
            "user:test-admin", response));
        assert(response.statusCode == 200);
        assert(response.body.find("\"status\":\"matched\"") !=
            std::string::npos);
        assert(response.body.find("\"Foundation\"") != std::string::npos);
        assert(response.body.find("Erwachen") != std::string::npos);
        assert(provider.lastSeriesId == "777");
        assert(nativeUpdateCalls == 0);
    }
    {
        ApiResponse response;
        assert(runtime.resolveReadOnly("living-room",
            "{\"title\":\"Foundation\",\"kind\":\"series\","
            "\"year\":2022,\"seasonNumber\":1,\"episodeNumber\":5}",
            "user:test-admin", response));
        assert(response.statusCode == 200);
        assert(response.body.find("\"status\":\"not_found\"") !=
            std::string::npos);
        assert(nativeUpdateCalls == 0);
    }
    // MT.META7.2: the actual episode title supplied by a source filename
    // disambiguates same-named series via their own season/episode lists.
    // No series title, provider ID or episode name is a product exception.
    {
        ApiResponse response;
        assert(runtime.resolveReadOnly("living-room",
            R"({"title":"Harbor Watch","kind":"series",)"
            R"("seasonNumber":1,"episodeNumber":8})",
            "user:test-admin", response));
        assert(response.statusCode == 200);
        assert(response.body.find("\"status\":\"ambiguous\"") !=
            std::string::npos);
        assert(nativeUpdateCalls == 0);
    }
    {
        ApiResponse response;
        assert(runtime.resolveReadOnly("living-room",
            R"({"title":"Harbor Watch","kind":"series",)"
            R"("seasonNumber":1,"episodeNumber":8,)"
            R"("episodeTitle":"Das geheimnisvolle Signal"})",
            "user:test-admin", response));
        assert(response.statusCode == 200);
        assert(response.body.find("\"status\":\"matched\"") !=
            std::string::npos);
        assert(response.body.find("\"externalId\":\"7101\"") !=
            std::string::npos);
        assert(response.body.find("\"externalId\":\"7202\"") ==
            std::string::npos);
        assert(response.body.find("Das geheimnisvolle Signal") !=
            std::string::npos);
        assert(nativeUpdateCalls == 0);
    }
    {
        ApiResponse response;
        assert(runtime.resolveReadOnly("living-room",
            R"({"title":"Harbor Watch","kind":"series",)"
            R"("seasonNumber":1,"episodeNumber":8,)"
            R"("episodeTitle":"Gesucht"})",
            "user:test-admin", response));
        assert(response.statusCode == 200);
        assert(response.body.find("\"status\":\"matched\"") !=
            std::string::npos);
        assert(response.body.find("\"externalId\":\"7202\"") !=
            std::string::npos);
        assert(nativeUpdateCalls == 0);
    }
    {
        ApiResponse response;
        assert(runtime.resolveReadOnly("living-room",
            R"({"title":"Harbor Watch","kind":"series",)"
            R"("seasonNumber":1,"episodeNumber":8,)"
            R"("episodeTitle":"Nicht vorhandener Episodentitel"})",
            "user:test-admin", response));
        assert(response.statusCode == 200);
        assert(response.body.find("\"status\":\"ambiguous\"") !=
            std::string::npos);
        assert(nativeUpdateCalls == 0);
    }
    {
        provider.identicalEpisodes = true;
        ApiResponse response;
        assert(runtime.resolveReadOnly("living-room",
            R"({"title":"Harbor Watch","kind":"series",)"
            R"("seasonNumber":1,"episodeNumber":8,)"
            R"("episodeTitle":"Das geheimnisvolle Signal"})",
            "user:test-admin", response));
        assert(response.statusCode == 200);
        assert(response.body.find("\"status\":\"ambiguous\"") !=
            std::string::npos);
        provider.identicalEpisodes = false;
        assert(nativeUpdateCalls == 0);
    }
    {
        provider.episodeLookupUnavailable = true;
        ApiResponse response;
        assert(runtime.resolveReadOnly("living-room",
            R"({"title":"Harbor Watch","kind":"series",)"
            R"("seasonNumber":1,"episodeNumber":8,)"
            R"("episodeTitle":"Das geheimnisvolle Signal"})",
            "user:test-admin", response));
        assert(response.statusCode == 503);
        assert(response.body.find("simulated provider outage") !=
            std::string::npos);
        provider.episodeLookupUnavailable = false;
        assert(nativeUpdateCalls == 0);
    }

    {
        provider.ambiguousResolve = true;
        ApiResponse response;
        assert(runtime.resolveReadOnly("living-room",
            "{\"title\":\"Sherlock\",\"kind\":\"series\","
            "\"seasonNumber\":1,\"episodeNumber\":1}",
            "user:test-admin", response));
        assert(response.statusCode == 200);
        assert(response.body.find("\"status\":\"ambiguous\"") !=
            std::string::npos);
        provider.ambiguousResolve = false;
        assert(nativeUpdateCalls == 0);
    }
    {
        ApiResponse response;
        assert(runtime.resolveReadOnly("living-room",
            "{\"title\":\"Forrest Gump\",\"kind\":\"movie\"}",
            "user:test-admin", response));
        assert(response.statusCode == 200);
        assert(response.body.find("\"mediaType\":\"movie\"") !=
            std::string::npos);
        assert(nativeUpdateCalls == 0);
    }

    // Reopening a native film library still enters the authenticated resolver
    // but reuses the already matched provider result inside Core.
    {
        const int before = provider.searchCalls;
        ApiResponse first, warm, foreign, denied;
        const std::string request = R"({"title":"Forrest Gump","kind":"movie"})";
        assert(runtime.resolveReadOnly("living-room", request, "user:test-admin", first));
        assert(runtime.resolveReadOnly("living-room", request, "user:test-admin", warm));
        assert(first.statusCode == 200 && first.body == warm.body);
        assert(warm.headers.at("Cache-Control") == "no-store");
        assert(provider.searchCalls == before); // previous film lookup warmed it
        assert(runtime.resolveReadOnly("bedroom", request, "", denied));
        assert(denied.statusCode == 401 && provider.searchCalls == before);
        assert(runtime.resolveReadOnly("bedroom", request, "user:test-admin", foreign));
        assert(foreign.statusCode == 200 && provider.searchCalls > before);
    }

    // MT.META7.2: different languages and instalment markers must be
    // resolved by the ONE Core endpoint; the prefix query is only candidate
    // discovery and cannot pick Part One when Part Two was requested.
    {
        ApiResponse response;
        assert(runtime.resolveReadOnly("living-room",
            "{\"title\":\"Solar Voyage Deel 2 The Red Horizon\",\"kind\":\"movie\"}",
            "user:test-admin", response));
        assert(response.statusCode == 200);
        assert(response.body.find("\"status\":\"matched\"") != std::string::npos);
        assert(response.body.find("\"externalId\":\"5002\"") != std::string::npos);
        assert(response.body.find("\"externalId\":\"5001\"") == std::string::npos);
        assert(provider.lastQuery == "Solar Voyage");
        assert(nativeUpdateCalls == 0);
    }
    {
        ApiResponse response;
        assert(runtime.resolveReadOnly("living-room",
            "{\"title\":\"Solar Voyage Deel 2 The Red Horizon\","
            "\"kind\":\"movie\",\"year\":2023}",
            "user:test-admin", response));
        assert(response.statusCode == 200);
        assert(response.body.find("\"status\":\"not_found\"") != std::string::npos);
        assert(nativeUpdateCalls == 0);
    }
    {
        provider.ambiguousResolve = true;
        ApiResponse response;
        assert(runtime.resolveReadOnly("bedroom",
            "{\"title\":\"Solar Voyage Deel 2 The Red Horizon\",\"kind\":\"movie\"}",
            "user:test-admin", response));
        assert(response.statusCode == 200);
        assert(response.body.find("\"status\":\"ambiguous\"") != std::string::npos);
        provider.ambiguousResolve = false;
        assert(nativeUpdateCalls == 0);
    }

    {
        const ApiResponse response = post(
            runtime,
            "/api/backends/living-room/recordings/metadata/seasons",
            "{\"seriesExternalId\":\"19885\",\"limit\":10}");
        assert(response.statusCode == 200);
        assert(response.body.find("Staffel 1") != std::string::npos);
        assert(provider.lastSeriesId == "19885");
        assert(provider.creditCalls == 0);
    }

    {
        const ApiResponse response = post(
            runtime,
            "/api/backends/living-room/recordings/metadata/episodes",
            "{\"seriesExternalId\":\"19885\",\"seasonNumber\":1,\"limit\":10}");
        assert(response.statusCode == 200);
        assert(response.body.find("Ein Fall von Pink") != std::string::npos);
        assert(provider.lastSeriesId == "19885");
        assert(provider.lastSeason == 1);
        assert(provider.creditCalls == 0);
    }

    {
        ApiResponse response;
        assert(runtime.tryHandleGet(
            "/api/backends/living-room/recordings/metadata/manual?resourceKey=missing",
            response));
        assert(response.statusCode == 200);
        assert(response.body == "{\"found\":false}");
        assert(provider.creditCalls == 0);
    }

    {
        ApiResponse response;
        assert(runtime.tryHandleGet(
            "/api/backends/living-room/recordings/metadata/trailer?mediaType=movie&externalId=13",
            response));
        assert(response.statusCode == 200);
        assert(response.body.find("\"available\":true") != std::string::npos);
        assert(response.body.find("\"provider\":\"youtube\"") != std::string::npos);
        assert(response.body.find("\"videoId\":\"abcdefghijk\"") != std::string::npos);
        assert(response.body.find("\"official\":true") != std::string::npos);
        assert(provider.trailerCalls == 1);
        assert(provider.lastTrailerMediaType == "movie");
        assert(provider.lastTrailerExternalId == "13");
        assert(provider.creditCalls == 0);
    }

    {
        ApiResponse response;
        assert(runtime.tryHandleGet(
            "/api/backends/living-room/recordings/metadata/trailer?mediaType=episode&externalId=13",
            response));
        assert(response.statusCode == 400);
        assert(response.body.find("invalid_metadata_trailer_identity") !=
            std::string::npos);
        assert(provider.trailerCalls == 1);
    }

    {
        const auto publicId = "rec_0123456789abcdef0123456789abcdef";
        const std::string route = "/api/v1/backends/living-room/recordings/metadata/trailer?recordingId=" +
            std::string(publicId);
        runtime.registerPublicRecordingNativeLookup(
            [publicId](const std::string& backend, const std::string& id) {
                return backend == "living-room" && id == publicId
                    ? std::string("recording/key") : std::string{};
            });
        runtime.registerPublicRecordingTrailerLookup(
            [](const std::string& backend, const std::string& native) {
                assert(backend == "living-room" && native == "recording/key");
                return std::make_pair(std::string("movie"), std::string("13"));
            });
        ApiResponse response;
        assert(runtime.tryHandleGet(route, response, {"other"}));
        assert(response.statusCode == 403);
        assert(runtime.tryHandleGet(route + "&externalId=99", response, {"living-room"}));
        assert(response.statusCode == 400);
        assert(runtime.tryHandleGet(route, response, {"living-room"}));
        assert(response.statusCode == 200);
        assert(response.body.find("\"videoId\":\"abcdefghijk\"") != std::string::npos);
        assert(provider.trailerCalls == 2 && provider.lastTrailerExternalId == "13");
        runtime.registerPublicRecordingTrailerLookup(
            [](const std::string&, const std::string&) {
                return std::pair<std::string, std::string>{};
            });
        assert(runtime.tryHandleGet(route, response, {"living-room"}));
        assert(response.body == "{\"available\":false}");
        assert(provider.trailerCalls == 2);
    }

    provider.creditError = "provider temporarily unavailable";
    provider.creditProviderAvailable = false;
    {
        const ApiResponse response = post(
            runtime,
            "/api/backends/living-room/recordings/metadata/assign",
            assignmentBody("failed/key"),
            "user:real-admin");
        assert(response.statusCode == 503);
        assert(response.body.find("metadata_cast_enrichment_failed") !=
            std::string::npos);
        assert(response.body.find("test-token") == std::string::npos);
        assert(provider.creditCalls == 1);

        ApiResponse readback;
        assert(runtime.tryHandleGet(
            "/api/backends/living-room/recordings/metadata/manual?resourceKey=failed%2Fkey",
            readback));
        assert(readback.body == "{\"found\":false}");
        assert(provider.creditCalls == 1);
        assert(presentationChanges.empty());
    }

    provider.creditError.clear();
    provider.creditProviderAvailable = true;
    {
        const ApiResponse response = post(
            runtime,
            "/api/backends/living-room/recordings/metadata/assign",
            assignmentBody("cache/key"),
            "user:real-admin");
        assert(response.statusCode == 200);
        assert(response.body.find("\"manual\":true") != std::string::npos);
        assert(response.body.find("\"nativeInfoUpdated\":true") != std::string::npos);
        assert(nativeUpdateCalls == 1);
        assert(response.body.find("\"revision\":1") != std::string::npos);
        assert(response.body.find("\"castComplete\":true") != std::string::npos);
        assert(response.body.find("Tom Hanks") != std::string::npos);
        assert(response.body.find("Forrest Gump") != std::string::npos);
        assert(response.body.find("Robin Wright") != std::string::npos);
        assert(response.body.find("Jenny Curran") != std::string::npos);
        assert(response.body.find("user:real-admin") == std::string::npos);
        assert(response.body.find("/candidate.jpg") == std::string::npos);
        assert(provider.creditCalls == 2);
        assert(presentationChanges ==
            std::vector<std::string>{"living-room"});
    }

    {
        ApiResponse response;
        assert(runtime.tryHandleGet(
            "/api/backends/living-room/recordings/metadata/manual?resourceKey=cache%2Fkey",
            response));
        assert(response.statusCode == 200);
        assert(response.body.find("\"found\":true") != std::string::npos);
        assert(response.body.find("Tom Hanks") != std::string::npos);
        assert(response.body.find("\"characterName\":\"Forrest Gump\"") !=
            std::string::npos);
        assert(provider.creditCalls == 2);
    }

    provider.emptyCredits = true;
    {
        const ApiResponse response = post(
            runtime,
            "/api/backends/living-room/recordings/metadata/assign",
            assignmentBody("empty/key"),
            "user:real-admin");
        assert(response.statusCode == 200);
        assert(response.body.find("\"castComplete\":true") != std::string::npos);
        assert(response.body.find("\"people\":[]") != std::string::npos);
        assert(provider.creditCalls == 3);
        assert(presentationChanges ==
            (std::vector<std::string>{"living-room", "living-room"}));
    }
    provider.emptyCredits = false;

    {
        // Existing Andor S01E01: the authenticated existing assignment
        // route applies the already-found provider data to native info,
        // without an extra API, another import or a TMDb query.
        const int beforeCredits = provider.creditCalls;
        const ApiResponse response = post(
            runtime,
            "/api/backends/living-room/recordings/metadata/assign",
            R"({"resourceKey":"episode/key","providerId":"tmdb",)"
            R"("externalNamespace":"tv-episode","externalId":"221",)"
            R"("mediaType":"episode","title":"Kassa",)"
            R"("seriesTitle":"Star Wars: Andor",)"
            R"("overview":"Die Suche beginnt.","posterReference":"",)"
            R"("seasonNumber":1,"episodeNumber":1,"expectedRevision":0})",
            "user:real-admin");
        assert(response.statusCode == 200);
        assert(response.body.find("\"nativeInfoUpdated\":true") != std::string::npos);
        assert(nativeUpdateCalls == 3);
        assert(provider.creditCalls == beforeCredits);
        std::ifstream info(nativeRecording / "info", std::ios::binary);
        const std::string written((std::istreambuf_iterator<char>(info)),
                                  std::istreambuf_iterator<char>());
        assert(written ==
            "C Channel\nT Star Wars: Andor\nS Kassa\n"
            "E 123 456 789 4E 00\nF 25\nD Die Suche beginnt.\n");
        assert(std::filesystem::exists(nativeRoot / ".update"));
        assert(std::filesystem::exists(
            nativeRecording / ".vdr-suite-import-origin"));
        std::ifstream ts(nativeRecording / "00001.ts", std::ios::binary);
        assert(std::string(std::istreambuf_iterator<char>(ts),
                           std::istreambuf_iterator<char>()) == "video-bytes");
        std::ifstream index(nativeRecording / "index", std::ios::binary);
        assert(std::string(std::istreambuf_iterator<char>(index),
                           std::istreambuf_iterator<char>()) == "index");
        ApiResponse persisted;
        assert(runtime.tryHandleGet(
            "/api/backends/living-room/recordings/metadata/manual?resourceKey=episode%2Fkey",
            persisted));
        assert(persisted.body.find("\"found\":true") != std::string::npos);
        assert(persisted.body.find("\"title\":\"Kassa\"") != std::string::npos);
    }

    {
        const ApiResponse response = post(
            runtime,
            "/api/backends/living-room/recordings/metadata/assign",
            assignmentBody("cache/key"),
            "");
        assert(response.statusCode == 401);
        assert(provider.creditCalls == 3);
        assert(presentationChanges.size() == 3);
    }

    {
        const ApiResponse response = post(
            runtime,
            "/api/backends/living-room/recordings/metadata/withdraw",
            "{\"resourceKey\":\"cache/key\",\"expectedRevision\":9}");
        assert(response.statusCode == 409);
        assert(presentationChanges.size() == 3);
    }

    {
        const ApiResponse response = post(
            runtime,
            "/api/backends/living-room/recordings/metadata/withdraw",
            "{\"resourceKey\":\"cache/key\",\"expectedRevision\":1}");
        assert(response.statusCode == 200);
        assert(response.body.find("\"relationshipLocked\":false") != std::string::npos);
        assert(presentationChanges ==
            (std::vector<std::string>{
                "living-room", "living-room", "living-room", "living-room"}));
    }

    {
        ApiResponse response;
        assert(runtime.tryHandleGet(
            "/api/backends/living-room/recordings/metadata/manual?resourceKey=cache%2Fkey",
            response));
        assert(response.statusCode == 200);
        assert(response.body == "{\"found\":false}");
        assert(provider.creditCalls == 3);
    }

    presentationChanges.clear();
    {
        const ApiResponse response = post(
            runtime,
            "/api/backends/living-room/recordings/metadata/genre",
            "{\"resourceKey\":\"genre-native\",\"genreId\":\"science-fiction\"}",
            "user:real-admin");
        assert(response.statusCode == 200);
        assert(response.body.find(
            "\"selectedGenreId\":\"science-fiction\"") !=
            std::string::npos);
        assert(response.body.find(
            "{\"id\":\"science-fiction\",\"label\":\"Science-Fiction\"}") !=
            std::string::npos);
        assert(presentationChanges ==
            std::vector<std::string>{"living-room"});
    }

    {
        ApiResponse response;
        assert(runtime.tryHandleGet(
            "/api/backends/living-room/recordings/metadata/genre?resourceKey=genre-native",
            response));
        assert(response.statusCode == 200);
        assert(response.body.find(
            "\"selectedGenreId\":\"science-fiction\"") !=
            std::string::npos);
    }

    {
        const ApiResponse response = post(
            runtime,
            "/api/backends/living-room/recordings/metadata/genre",
            "{\"resourceKey\":\"genre-native\",\"genreId\":\"not-a-canonical-genre\"}",
            "user:real-admin");
        assert(response.statusCode == 400);
        assert(presentationChanges.size() == 1);
    }

    {
        const ApiResponse response = post(
            runtime,
            "/api/backends/living-room/recordings/metadata/genre",
            "{\"resourceKey\":\"genre-native\",\"genreId\":\"\"}",
            "user:real-admin");
        assert(response.statusCode == 200);
        assert(response.body.find(
            "\"selectedGenreId\":\"\"") !=
            std::string::npos);
        assert(presentationChanges ==
            (std::vector<std::string>{"living-room", "living-room"}));
    }

    {
        ApiResponse response;
        assert(runtime.tryHandleGet(
            "/api/backends/living-room/recordings/metadata/genre?resourceKey=genre-native",
            response));
        assert(response.statusCode == 200);
        assert(response.body.find(
            "\"selectedGenreId\":\"\"") !=
            std::string::npos);
    }

    {
        ApiResponse response;
        assert(!runtime.tryHandlePost(
            "/api/backends/living%2Froom/recordings/metadata/assign",
            assignmentBody("cache/key"),
            "user:test-admin",
            response));
        assert(!runtime.tryHandlePost(
            "/api/backends/living-room/recordings/metadata/manual",
            assignmentBody("cache/key"),
            "user:test-admin",
            response));
        assert(!runtime.tryHandlePost(
            "/api/backends/living-room/recordings/metadata/trailer",
            "{}",
            "user:test-admin",
            response));
    }


    {
        // MT.META6.5 / Foundation S01E05: a previous import/assignment is
        // corrected through the existing authenticated metadata API. The
        // same native VDR recording receives its changed episode title and
        // description without touching TS/index or starting a new import.
        const int beforeWriter = nativeUpdateCalls;
        const int beforeProvider = provider.creditCalls;
        const ApiResponse changed = post(
            runtime,
            "/api/backends/living-room/recordings/metadata/assign",
            R"({"resourceKey":"episode/key","providerId":"tmdb",)"
            R"("externalNamespace":"tv-episode","externalId":"123",)"
            R"("mediaType":"episode","title":"Erwachen",)"
            R"("seriesTitle":"Foundation","overview":"Foundation Folge 5.",)"
            R"("posterReference":"","seasonNumber":1,"episodeNumber":5,)"
            R"("expectedRevision":1})",
            "user:real-admin");
        assert(changed.statusCode == 200);
        assert(changed.body.find("\"revision\":2") != std::string::npos);
        assert(changed.body.find("\"nativeInfoUpdated\":true") != std::string::npos);
        assert(nativeUpdateCalls == beforeWriter + 1);
        assert(provider.creditCalls == beforeProvider);
        std::ifstream info(nativeRecording / "info", std::ios::binary);
        const std::string written((std::istreambuf_iterator<char>(info)),
                                  std::istreambuf_iterator<char>());
        assert(written ==
            "C Channel\nT Foundation\nS Erwachen\n"
            "E 123 456 789 4E 00\nF 25\nD Foundation Folge 5.\n");
        std::ifstream ts(nativeRecording / "00001.ts", std::ios::binary);
        assert(std::string(std::istreambuf_iterator<char>(ts),
                           std::istreambuf_iterator<char>()) == "video-bytes");
        std::ifstream index(nativeRecording / "index", std::ios::binary);
        assert(std::string(std::istreambuf_iterator<char>(index),
                           std::istreambuf_iterator<char>()) == "index");
        ApiResponse persisted;
        assert(runtime.tryHandleGet(
            "/api/backends/living-room/recordings/metadata/manual?resourceKey=episode%2Fkey",
            persisted));
        assert(persisted.body.find("\"title\":\"Erwachen\"") !=
               std::string::npos);
        assert(persisted.body.find("\"revision\":2") !=
               std::string::npos);
        const ApiResponse conflict = post(
            runtime,
            "/api/backends/living-room/recordings/metadata/assign",
            R"({"resourceKey":"episode/key","providerId":"tmdb",)"
            R"("externalNamespace":"tv-episode","externalId":"123",)"
            R"("mediaType":"episode","title":"Falscher Titel",)"
            R"("seriesTitle":"Foundation","seasonNumber":1,)"
            R"("episodeNumber":5,"expectedRevision":1})",
            "user:real-admin");
        assert(conflict.statusCode == 409);
        assert(nativeUpdateCalls == beforeWriter + 1);
    }

    // Public and private variants share the same assignment repository,
    // revision and presentation-change notification.
    {
        const std::string publicId = "rec_0123456789abcdef0123456789abcdef";
        const std::string prefix = "/api/v1/backends/living-room/recordings/metadata/";
        runtime.registerPublicRecordingNativeLookup(
            [&](const std::string& backend, const std::string& id) {
                return backend == "living-room" && id == publicId
                    ? std::string("public-test/key") : std::string{};
            });
        const auto publicPost = [&](const std::string& operation,
            const std::string& body, const std::string& backend = "living-room") {
            ApiResponse result;
            assert(runtime.tryHandlePost(prefix + operation, body,
                "user:real-admin", result, backend, "application/json"));
            return result;
        };
        const auto before = presentationChanges.size();
        auto body = assignmentBody(publicId);
        body.replace(body.find("resourceKey"), std::string("resourceKey").size(), "recordingId");
        assert(publicPost("assign", body, "bedroom").statusCode == 403);
        assert(publicPost("assign", assignmentBody("public-test/key")).statusCode == 400);
        assert(publicPost("withdraw",
            R"({"recordingId":"rec_ffffffffffffffffffffffffffffffff","expectedRevision":1})").statusCode == 404);
        assert(presentationChanges.size() == before);
        const auto assigned = publicPost("assign", body);
        assert(assigned.statusCode == 200);
        assert(assigned.body.find(publicId) != std::string::npos);
        assert(assigned.body.find("public-test/key") == std::string::npos);
        assert(assigned.body.find("\"revision\":1") != std::string::npos);
        assert(runtime.findSelected("living-room", "public-test/key").found);
        const auto manualRead = [&](const std::string& query, const std::vector<std::string>& scope) {
            ApiResponse result;
            assert(runtime.tryHandleGet(prefix + "manual?" + query, result, scope));
            return result;
        };
        const auto selected = manualRead("recordingId=" + publicId, {"living-room"});
        assert(selected.statusCode == 200);
        assert(selected.body.find("\"found\":true") != std::string::npos);
        assert(selected.body.find("\"revision\":1") != std::string::npos);
        assert(selected.body.find(publicId) != std::string::npos);
        assert(selected.body.find("public-test/key") == std::string::npos);
        assert(manualRead("recordingId=" + publicId, {"bedroom"}).statusCode == 403);
        assert(manualRead("recordingId=" + publicId + "&recordingId=" + publicId,
            {"living-room"}).statusCode == 400);
        assert(manualRead("resourceKey=public-test/key", {"living-room"}).statusCode == 400);
        const auto removed = publicPost("withdraw",
            "{\"recordingId\":\"" + publicId + "\",\"expectedRevision\":1}");
        assert(manualRead("recordingId=" + publicId, {"living-room"}).body.find("\"found\":false") != std::string::npos);
        assert(removed.statusCode == 200);
        assert(removed.body.find("\"relationshipLocked\":false") != std::string::npos);
        assert(presentationChanges.size() == before + 2U);
        assert(publicPost("search", R"({"query":"Forrest Gump","kind":"movie","limit":5})").statusCode == 200);
        assert(publicPost("seasons", R"({"seriesExternalId":"19885","limit":20})").statusCode == 200);
        assert(publicPost("episodes", R"({"seriesExternalId":"19885","seasonNumber":1,"limit":20})").statusCode == 200);

        const std::string genrePublicId = "rec_abcdef0123456789abcdef0123456789";
        runtime.registerPublicRecordingNativeLookup(
            [&](const std::string& backend, const std::string& id) {
                return backend == "living-room" && id == genrePublicId
                    ? std::string("genre-native") : std::string{};
            });
        const auto genreRead = [&](const std::string& query,
            const std::vector<std::string>& scopes) {
            ApiResponse result;
            assert(runtime.tryHandleGet(prefix + "genre" + query, result, scopes));
            return result;
        };
        const auto genreQuery = "?recordingId=" + genrePublicId;
        assert(genreRead(genreQuery, {}).statusCode == 403);
        assert(genreRead(genreQuery, {"bedroom"}).statusCode == 403);
        assert(genreRead("?resourceKey=genre-native", {"living-room"}).statusCode == 400);
        assert(genreRead(genreQuery + "&recordingId=" + genrePublicId,
            {"living-room"}).statusCode == 400);
        assert(genreRead("?recordingId=rec_ffffffffffffffffffffffffffffffff",
            {"living-room"}).statusCode == 404);
        const auto availableGenres = genreRead(genreQuery, {"living-room"});
        assert(availableGenres.statusCode == 200);
        assert(availableGenres.body.find(genrePublicId) != std::string::npos);
        assert(availableGenres.body.find("\"resourceKey\"") == std::string::npos);
        assert(availableGenres.body.find("\"genres\":[") != std::string::npos);
        const auto genreChanges = presentationChanges.size();
        const auto identityBody = "{\"recordingId\":\"" + genrePublicId + "\"";
        assert(publicPost("genre", identityBody + "}").statusCode == 400);
        assert(publicPost("genre", "{\"resourceKey\":\"genre-native\",\"genreId\":\"crime\"}").statusCode == 400);
        assert(publicPost("genre", identityBody + ",\"genreId\":\"crime\"}", "bedroom").statusCode == 403);
        assert(presentationChanges.size() == genreChanges);
        const auto selectedGenre = publicPost("genre", identityBody + ",\"genreId\":\"crime\"}");
        assert(selectedGenre.statusCode == 200);
        assert(selectedGenre.body.find("\"selectedGenreId\":\"crime\"") != std::string::npos);
        assert(selectedGenre.body.find("\"resourceKey\"") == std::string::npos);
        assert(genreRead(genreQuery, {"living-room"}).body.find("\"selectedGenreId\":\"crime\"") != std::string::npos);
        const auto clearedGenre = publicPost("genre", identityBody + ",\"genreId\":\"\"}");
        assert(clearedGenre.statusCode == 200);
        assert(clearedGenre.body.find("\"selectedGenreId\":\"\"") != std::string::npos);
        assert(presentationChanges.size() == genreChanges + 2U);
    }

    runtime.reset();
    std::filesystem::remove_all(nativeRoot);
    database.close();
    return 0;
}
