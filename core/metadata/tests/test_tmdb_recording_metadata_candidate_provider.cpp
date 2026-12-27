#include "IExternalArtworkHttpTransport.h"
#include "TmdbRecordingMetadataCandidateProvider.h"

#include <cassert>
#include <chrono>
#include <string>
#include <utility>
#include <vector>

namespace
{
class FakeTransport final : public IExternalArtworkHttpTransport
{
public:
    std::vector<ExternalArtworkHttpRequest> requests;
    std::vector<ExternalArtworkHttpResponse> responses;

    ExternalArtworkHttpResponse perform(
        const ExternalArtworkHttpRequest& request) override
    {
        requests.push_back(request);
        assert(!responses.empty());
        ExternalArtworkHttpResponse response = responses.front();
        responses.erase(responses.begin());
        return response;
    }
};

class UnsupportedCreditsProvider final : public IRecordingMetadataCandidateProvider
{
public:
    RecordingMetadataCandidatePage search(
        const std::string&,
        RecordingMetadataCandidateKind,
        int) override
    {
        return {};
    }

    RecordingMetadataCandidatePage seasons(
        const std::string&,
        int) override
    {
        return {};
    }

    RecordingMetadataCandidatePage episodes(
        const std::string&,
        int,
        int) override
    {
        return {};
    }
};

ExternalArtworkHttpResponse jsonResponse(const std::string& body)
{
    ExternalArtworkHttpResponse response;
    response.attempted = true;
    response.statusCode = 200;
    response.contentType = "application/json; charset=utf-8";
    response.body = body;
    return response;
}

ExternalArtworkHttpResponse httpResponse(long statusCode)
{
    ExternalArtworkHttpResponse response;
    response.attempted = true;
    response.statusCode = statusCode;
    return response;
}

TmdbRecordingMetadataCandidateProviderConfig config()
{
    TmdbRecordingMetadataCandidateProviderConfig result;
    result.readAccessToken = "test-token";
    result.language = "de-DE";
    result.maximumRetries = 1;
    result.retryBackoffMs = 50;
    return result;
}
}

int main()
{
    {
        UnsupportedCreditsProvider provider;
        const auto page = provider.movieCredits("13", 128);
        assert(page.attempted);
        assert(!page.providerAvailable);
        assert(page.cast.empty());
        assert(page.error == "movie credits are not supported");
    }

    {
        UnsupportedCreditsProvider provider;
        const auto page = provider.trailers("movie", "13", 1);
        assert(page.attempted);
        assert(!page.providerAvailable);
        assert(page.trailers.empty());
        assert(page.error == "trailers are not supported");
    }

    {
        FakeTransport transport;
        transport.responses.push_back(jsonResponse(R"({"id":13,"genres":[{"id":28,"name":"Action"},{"id":18,"name":"Drama"}],"belongs_to_collection":{"id":42,"name":"Filmreihe"}})"));
        transport.responses.push_back(jsonResponse(R"({"id":99,"genres":[],"belongs_to_collection":null})"));
        TmdbRecordingMetadataCandidateProvider provider(transport, config());
        RecordingMetadataCandidate movie;
        movie.providerId = "tmdb"; movie.externalNamespace = "movie"; movie.externalId = "13";
        assert(provider.movieFacets(movie));
        assert(movie.facetsAvailable && movie.genres.size() == 2 && movie.collectionId == "42");
        assert(movie.collectionName == "Filmreihe");
        assert(transport.requests.front().url.find("/movie/13?language=de-DE") != std::string::npos);
        assert(!provider.movieFacets(movie)); // cannot accept another identity
        assert(movie.collectionId == "42");
    }
    {
        FakeTransport transport;
        transport.responses.push_back(jsonResponse(R"json({
          "results": [
            {
              "id": 13,
              "title": "Forrest Gump",
              "original_title": "Forrest Gump",
              "overview": "Ein Film.",
              "release_date": "1994-07-06",
              "poster_path": "/forrest.jpg",
              "backdrop_path": "/forrest-background.jpg",
              "vote_average": 8.5
            },
            {
              "id": 999,
              "title": "Forrest",
              "original_title": "Forrest",
              "overview": "Zweiter Treffer.",
              "release_date": "2020-01-01",
              "poster_path": "/forrest-2.jpg",
              "vote_average": 6.0
            }
          ]
        })json"));
        TmdbRecordingMetadataCandidateProvider provider(
            transport, config(), [](std::chrono::milliseconds) {});
        const auto page = provider.search(
            "Forrest Gump",
            RecordingMetadataCandidateKind::Movie,
            1);
        assert(page.attempted);
        assert(page.providerAvailable);
        assert(page.error.empty());
        assert(page.truncated);
        assert(page.candidates.size() == 1U);
        const auto& candidate = page.candidates.front();
        assert(candidate.valid());
        assert(candidate.kind == RecordingMetadataCandidateKind::Movie);
        assert(candidate.providerId == "tmdb");
        assert(candidate.externalNamespace == "movie");
        assert(candidate.externalId == "13");
        assert(candidate.title == "Forrest Gump");
        assert(candidate.posterReference == "/forrest.jpg");
        assert(candidate.backdropReference == "/forrest-background.jpg");
        assert(transport.requests.size() == 1U);
        assert(transport.requests.front().url.find(
            "/search/movie?query=Forrest%20Gump") != std::string::npos);
        assert(transport.requests.front().bearerToken == "test-token");
    }

    {
        FakeTransport transport;
        transport.responses.push_back(jsonResponse(R"json({
          "results": [
            {
              "id": 19885,
              "name": "Sherlock",
              "original_name": "Sherlock",
              "overview": "Krimiserie.",
              "first_air_date": "2010-07-25",
              "poster_path": "/sherlock.jpg",
              "vote_average": 8.5
            }
          ]
        })json"));
        TmdbRecordingMetadataCandidateProvider provider(transport, config());
        const auto page = provider.search(
            "Sherlock",
            RecordingMetadataCandidateKind::Series,
            10);
        assert(page.providerAvailable);
        assert(page.candidates.size() == 1U);
        assert(page.candidates.front().kind == RecordingMetadataCandidateKind::Series);
        assert(page.candidates.front().externalNamespace == "tv");
        assert(page.candidates.front().externalId == "19885");
        assert(transport.requests.front().url.find("/search/tv?") != std::string::npos);
    }

    {
        FakeTransport transport;
        transport.responses.push_back(jsonResponse(R"json({
          "seasons": [
            {
              "id": 3624,
              "name": "Staffel 1",
              "overview": "Erste Staffel.",
              "air_date": "2010-07-25",
              "poster_path": "/season-1.jpg",
              "season_number": 1
            },
            {
              "id": 0,
              "name": "Specials",
              "season_number": 0
            }
          ]
        })json"));
        TmdbRecordingMetadataCandidateProvider provider(transport, config());
        const auto page = provider.seasons("19885", 10);
        assert(page.providerAvailable);
        assert(page.candidates.size() == 1U);
        const auto& season = page.candidates.front();
        assert(season.kind == RecordingMetadataCandidateKind::Season);
        assert(season.externalNamespace == "tv-season");
        assert(season.externalId == "3624");
        assert(season.parentExternalId == "19885");
        assert(season.seasonNumber == 1);
        assert(transport.requests.front().url.find("/tv/19885?") != std::string::npos);
    }

    {
        FakeTransport transport;
        transport.responses.push_back(jsonResponse(R"json({
          "episodes": [
            {
              "id": 123,
              "name": "Ein Fall von Pink",
              "overview": "Erste Folge.",
              "air_date": "2010-07-25",
              "still_path": "/episode-1.jpg",
              "season_number": 1,
              "episode_number": 1,
              "vote_average": 8.1
            }
          ]
        })json"));
        TmdbRecordingMetadataCandidateProvider provider(transport, config());
        const auto page = provider.episodes("19885", 1, 10);
        assert(page.providerAvailable);
        assert(page.candidates.size() == 1U);
        const auto& episode = page.candidates.front();
        assert(episode.kind == RecordingMetadataCandidateKind::Episode);
        assert(episode.externalNamespace == "tv-episode");
        assert(episode.externalId == "123");
        assert(episode.parentExternalId == "19885");
        assert(episode.seasonNumber == 1);
        assert(episode.episodeNumber == 1);
        assert(transport.requests.front().url.find(
            "/tv/19885/season/1?") != std::string::npos);
    }

    // MT.META7.3: a complete 22-episode season includes S01E22.
    {
        std::string body = R"({"episodes":[)";
        for (int number = 1; number <= 22; ++number)
        {
            if (number > 1) body += ",";
            body += R"({"id":)" + std::to_string(1200 + number) +
                R"(,"name":"Episode )" + std::to_string(number) +
                R"(","season_number":1,"episode_number":)" +
                std::to_string(number) + "}";
        }
        body += "]}";
        FakeTransport transport;
        transport.responses.push_back(jsonResponse(body));
        TmdbRecordingMetadataCandidateProvider provider(transport, config());
        const auto page = provider.episodes("19885", 1, 100);
        assert(page.providerAvailable);
        assert(page.error.empty());
        assert(!page.truncated);
        assert(page.candidates.size() == 22U);
        assert(page.candidates.back().episodeNumber == 22);
        assert(page.candidates.back().parentExternalId == "19885");
        const auto invalid = provider.episodes("19885", 1, 101);
        assert(!invalid.error.empty());
    }

    {
        FakeTransport transport;
        transport.responses.push_back(jsonResponse(R"json({
          "id": 13,
          "cast": [
            {"id":31,"name":"Tom Hanks","character":"Forrest Gump","order":0},
            {"id":32,"name":"Robin Wright","character":"Jenny Curran","order":1}
          ]
        })json"));
        TmdbRecordingMetadataCandidateProvider provider(transport, config());
        const auto page = provider.movieCredits("13", 128);
        assert(page.attempted);
        assert(page.providerAvailable);
        assert(page.error.empty());
        assert(!page.truncated);
        assert(page.cast.size() == 2U);
        assert(page.cast[0].valid());
        assert(page.cast[0].externalNamespace == "person");
        assert(page.cast[0].externalId == "31");
        assert(page.cast[0].name == "Tom Hanks");
        assert(page.cast[0].characterName == "Forrest Gump");
        assert(page.cast[0].order == 0);
        assert(page.cast[1].externalId == "32");
        assert(page.cast[1].order == 1);
        assert(transport.requests.size() == 1U);
        assert(transport.requests[0].url.find(
            "/movie/13/credits?language=de-DE") != std::string::npos);
        assert(transport.requests[0].bearerToken == "test-token");
    }

    {
        FakeTransport transport;
        transport.responses.push_back(jsonResponse("{\"id\":13,\"cast\":[]}"));
        TmdbRecordingMetadataCandidateProvider provider(transport, config());
        const auto page = provider.movieCredits("13", 128);
        assert(page.attempted);
        assert(page.providerAvailable);
        assert(page.error.empty());
        assert(page.cast.empty());
        assert(!page.truncated);
    }

    {
        FakeTransport transport;
        transport.responses.push_back(jsonResponse(R"json({
          "id": 13,
          "results": [
            {
              "name": "Teaser",
              "key": "TEASER12345",
              "site": "YouTube",
              "type": "Teaser",
              "official": true,
              "iso_639_1": "de"
            },
            {
              "name": "Fan Trailer",
              "key": "abcdefghijk",
              "site": "YouTube",
              "type": "Trailer",
              "official": false,
              "iso_639_1": "de"
            },
            {
              "name": "Offizieller Trailer",
              "key": "ZYXWVUTSRQP",
              "site": "YouTube",
              "type": "Trailer",
              "official": true,
              "iso_639_1": "de"
            },
            {
              "name": "Other host",
              "key": "12345678901",
              "site": "Vimeo",
              "type": "Trailer",
              "official": true,
              "iso_639_1": "de"
            }
          ]
        })json"));
        TmdbRecordingMetadataCandidateProvider provider(transport, config());
        const auto page = provider.trailers("movie", "13", 10);
        assert(page.attempted);
        assert(page.providerAvailable);
        assert(page.error.empty());
        assert(page.trailers.size() == 2U);
        assert(page.trailers[0].valid());
        assert(page.trailers[0].providerId == "youtube");
        assert(page.trailers[0].externalId == "ZYXWVUTSRQP");
        assert(page.trailers[0].title == "Offizieller Trailer");
        assert(page.trailers[0].language == "de");
        assert(page.trailers[0].official);
        assert(page.trailers[1].externalId == "abcdefghijk");
        assert(!page.trailers[1].official);
        assert(transport.requests.size() == 1U);
        assert(transport.requests[0].url.find(
            "/movie/13/videos?language=de-DE") != std::string::npos);
        assert(transport.requests[0].bearerToken == "test-token");
    }

    {
        FakeTransport transport;
        transport.responses.push_back(jsonResponse("{\"id\":19885,\"results\":[]}"));
        transport.responses.push_back(jsonResponse(R"json({
          "id": 19885,
          "results": [{
            "name": "Official Trailer",
            "key": "12345678901",
            "site": "YouTube",
            "type": "Trailer",
            "official": true,
            "iso_639_1": "en"
          }]
        })json"));
        TmdbRecordingMetadataCandidateProvider provider(transport, config());
        const auto page = provider.trailers("series", "19885", 3);
        assert(page.providerAvailable);
        assert(page.error.empty());
        assert(page.trailers.size() == 1U);
        assert(page.trailers[0].externalId == "12345678901");
        assert(transport.requests.size() == 2U);
        assert(transport.requests[0].url.find(
            "/tv/19885/videos?language=de-DE") != std::string::npos);
        assert(transport.requests[1].url.find(
            "/tv/19885/videos?language=en-US") != std::string::npos);
    }

    {
        FakeTransport transport;
        transport.responses.push_back(jsonResponse(R"json({
          "id": 13,
          "results": [{
            "name": "Malformed YouTube id",
            "key": "bad",
            "site": "YouTube",
            "type": "Trailer",
            "official": true,
            "iso_639_1": "de"
          }]
        })json"));
        transport.responses.push_back(jsonResponse("{\"id\":13,\"results\":[]}"));
        TmdbRecordingMetadataCandidateProvider provider(transport, config());
        const auto page = provider.trailers("movie", "13", 10);
        assert(page.providerAvailable);
        assert(page.error.empty());
        assert(page.trailers.empty());
        assert(transport.requests.size() == 2U);
    }

    {
        FakeTransport transport;
        transport.responses.push_back(jsonResponse("{broken"));
        TmdbRecordingMetadataCandidateProvider provider(transport, config());
        const auto page = provider.movieCredits("13", 128);
        assert(page.providerAvailable);
        assert(page.cast.empty());
        assert(page.error == "provider returned invalid JSON");
        assert(page.error.find("test-token") == std::string::npos);
    }

    {
        FakeTransport transport;
        transport.responses.push_back(httpResponse(500));
        transport.responses.push_back(httpResponse(500));
        TmdbRecordingMetadataCandidateProvider provider(
            transport, config(), [](std::chrono::milliseconds) {});
        const auto page = provider.movieCredits("13", 128);
        assert(!page.providerAvailable);
        assert(page.error == "provider temporarily unavailable");
        assert(transport.requests.size() == 2U);
        assert(page.error.find("test-token") == std::string::npos);
    }

    {
        FakeTransport transport;
        ExternalArtworkHttpResponse timeout;
        timeout.attempted = true;
        timeout.transportError = true;
        transport.responses.push_back(timeout);
        transport.responses.push_back(timeout);
        TmdbRecordingMetadataCandidateProvider provider(
            transport, config(), [](std::chrono::milliseconds) {});
        const auto page = provider.movieCredits("13", 128);
        assert(!page.providerAvailable);
        assert(page.error == "provider transport failed");
        assert(page.error.find("test-token") == std::string::npos);
    }

    {
        FakeTransport transport;
        ExternalArtworkHttpResponse rateLimited;
        rateLimited.attempted = true;
        rateLimited.statusCode = 429;
        rateLimited.retryAfterSeconds = 1;
        transport.responses.push_back(rateLimited);
        transport.responses.push_back(jsonResponse("{\"cast\":[]}"));
        int sleeps = 0;
        TmdbRecordingMetadataCandidateProvider provider(
            transport,
            config(),
            [&](std::chrono::milliseconds delay) {
                ++sleeps;
                assert(delay.count() == 1000);
            });
        const auto page = provider.movieCredits("13", 128);
        assert(page.providerAvailable);
        assert(page.error.empty());
        assert(page.cast.empty());
        assert(transport.requests.size() == 2U);
        assert(sleeps == 1);
    }

    {
        FakeTransport transport;
        transport.responses.push_back(jsonResponse(
            std::string("{\"cast\":[],\"padding\":\"") +
            std::string(2048U, 'x') + "\"}"));
        auto limited = config();
        limited.maximumJsonBytes = 1024U;
        TmdbRecordingMetadataCandidateProvider provider(transport, limited);
        const auto page = provider.movieCredits("13", 128);
        assert(page.providerAvailable);
        assert(page.cast.empty());
        assert(page.error == "provider returned invalid JSON");
    }

    {
        FakeTransport transport;
        ExternalArtworkHttpResponse rateLimited;
        rateLimited.attempted = true;
        rateLimited.statusCode = 429;
        rateLimited.retryAfterSeconds = 1;
        transport.responses.push_back(rateLimited);
        transport.responses.push_back(jsonResponse("{\"results\":[]}"));
        int sleeps = 0;
        TmdbRecordingMetadataCandidateProvider provider(
            transport,
            config(),
            [&](std::chrono::milliseconds delay) {
                ++sleeps;
                assert(delay.count() == 1000);
            });
        const auto page = provider.search(
            "Matrix",
            RecordingMetadataCandidateKind::Movie,
            10);
        assert(page.providerAvailable);
        assert(page.error.empty());
        assert(page.candidates.empty());
        assert(transport.requests.size() == 2U);
        assert(sleeps == 1);
    }

    {
        FakeTransport transport;
        TmdbRecordingMetadataCandidateProvider provider(transport, config());
        const auto invalid = provider.search(
            "x",
            RecordingMetadataCandidateKind::Episode,
            100);
        assert(!invalid.attempted);
        assert(!invalid.error.empty());
        assert(transport.requests.empty());
    }

    {
        FakeTransport transport;
        TmdbRecordingMetadataCandidateProvider provider(transport, config());
        const auto invalid = provider.trailers("episode", "13", 10);
        assert(!invalid.attempted);
        assert(!invalid.error.empty());
        assert(transport.requests.empty());
    }

    return 0;
}
