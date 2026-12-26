#pragma once

#include <string>
#include <vector>

enum class RecordingMetadataCandidateKind
{
    Movie,
    Series,
    Season,
    Episode
};

const char* recordingMetadataCandidateKindName(
    RecordingMetadataCandidateKind kind);

struct RecordingMetadataCandidate
{
    RecordingMetadataCandidateKind kind =
        RecordingMetadataCandidateKind::Movie;
    std::string providerId;
    std::string externalNamespace;
    std::string externalId;
    std::string parentExternalId;
    std::string title;
    std::string originalTitle;
    std::string overview;
    std::string releaseDate;
    std::string posterReference;
    std::string backdropReference;
    int seasonNumber = 0;
    int episodeNumber = 0;
    double rating = 0.0;

    bool facetsAvailable = false;
    std::vector<std::string> genres;
    std::string collectionId, collectionName;

    bool valid() const;
};

struct RecordingMetadataCandidatePage
{
    bool attempted = false;
    bool providerAvailable = false;
    bool truncated = false;
    std::string providerId;
    std::string error;
    std::vector<RecordingMetadataCandidate> candidates;
};

struct RecordingMetadataCastMember
{
    std::string providerId;
    std::string externalNamespace;
    std::string externalId;
    std::string name;
    std::string characterName;
    std::string profileReference;
    int order = 0;

    bool valid() const;
};

struct RecordingMetadataCastPage
{
    bool attempted = false;
    bool providerAvailable = false;
    bool truncated = false;
    std::string providerId;
    std::string error;
    std::vector<RecordingMetadataCastMember> cast;
};

struct RecordingMetadataTrailer
{
    std::string providerId;
    std::string externalId;
    std::string title;
    std::string language;
    bool official = false;

    bool valid() const;
};

struct RecordingMetadataTrailerPage
{
    bool attempted = false;
    bool providerAvailable = false;
    bool truncated = false;
    std::string providerId;
    std::string error;
    std::vector<RecordingMetadataTrailer> trailers;
};

class IRecordingMetadataCandidateProvider
{
public:
    virtual ~IRecordingMetadataCandidateProvider() = default;

    virtual RecordingMetadataCandidatePage search(
        const std::string& query,
        RecordingMetadataCandidateKind kind,
        int limit) = 0;

    virtual RecordingMetadataCandidatePage seasons(
        const std::string& seriesExternalId,
        int limit) = 0;

    virtual RecordingMetadataCandidatePage episodes(
        const std::string& seriesExternalId,
        int seasonNumber,
        int limit) = 0;

    // Optional detail lookup, only after an exact movie match.
    virtual bool movieFacets(RecordingMetadataCandidate&) { return false; }

    virtual RecordingMetadataCastPage movieCredits(
        const std::string&,
        int)
    {
        RecordingMetadataCastPage page;
        page.attempted = true;
        page.providerAvailable = false;
        page.error = "movie credits are not supported";
        return page;
    }

    virtual RecordingMetadataTrailerPage trailers(
        const std::string&,
        const std::string&,
        int)
    {
        RecordingMetadataTrailerPage page;
        page.attempted = true;
        page.providerAvailable = false;
        page.error = "trailers are not supported";
        return page;
    }

    virtual std::string materializePoster(
        const std::string&,
        const std::string&,
        const std::string&)
    {
        return {};
    }
};