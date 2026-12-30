#pragma once

#include "DashboardController.h"
#include "ManualRecordingMetadataAssignmentRepository.h"
#include "MetadataRepository.h"
#include "RecordingMetadataCandidateProvider.h"
#include "MovieMetadataMatchCache.h"

#include <functional>
#include <map>
#include <string>
#include <utility>

class IRecordingMetadataCandidateProvider;

class MetadataController
{
public:
    explicit MetadataController(
        MetadataRepository& metadataRepository,
        IRecordingMetadataCandidateProvider* candidateProvider = nullptr);

    ApiResponse getMetadata();

    ApiResponse searchRecordingMetadataCandidates(
        const std::string& backendId,
        const std::string& query,
        RecordingMetadataCandidateKind kind,
        int limit);

    ApiResponse searchRecordingMetadataCandidates(
        const std::string& query,
        RecordingMetadataCandidateKind kind,
        int limit)
    {
        return searchRecordingMetadataCandidates(
            "default",
            query,
            kind,
            limit);
    }

    ApiResponse getRecordingMetadataSeasons(
        const std::string& backendId,
        const std::string& seriesExternalId,
        int limit);

    ApiResponse getRecordingMetadataSeasons(
        const std::string& seriesExternalId,
        int limit)
    {
        return getRecordingMetadataSeasons(
            "default",
            seriesExternalId,
            limit);
    }

    ApiResponse getRecordingMetadataEpisodes(
        const std::string& backendId,
        const std::string& seriesExternalId,
        int seasonNumber,
        int limit);

    ApiResponse getRecordingMetadataEpisodes(
        const std::string& seriesExternalId,
        int seasonNumber,
        int limit)
    {
        return getRecordingMetadataEpisodes(
            "default",
            seriesExternalId,
            seasonNumber,
            limit);
    }

    // Single read-only TMDb resolver for all clients.
    ApiResponse resolveRecordingMetadata(
        const std::string& backendId,
        const std::string& title,
        RecordingMetadataCandidateKind kind,
        int seasonNumber,
        int episodeNumber,
        int releaseYear = 0,
        const std::string& episodeTitle = "",
        bool includeCast = false,
        bool includeFacets = false,
        bool includeSeason = false,
        bool seriesOnly = false);

    ApiResponse getRecordingMetadataTrailer(
        const std::string& backendId,
        const std::string& mediaType,
        const std::string& externalId);

    ManualRecordingMetadataAssignment findManualRecordingMetadata(
        const std::string& backendId,
        const std::string& resourceKey,
        bool includePeople = true)
    {
        return metadataRepository_.getManualRecordingMetadata(
            backendId,
            resourceKey, includePeople);
    }

    std::map<std::string, ManualRecordingMetadataAssignment>
    findManualRecordingMetadataForBackend(
        const std::string& backendId)
    {
        return metadataRepository_.getManualRecordingMetadataForBackend(
            backendId);
    }

    ApiResponse getManualRecordingMetadata(
        const std::string& backendId,
        const std::string& resourceKey);

    ApiResponse getPublicManualRecordingMetadata(
        const std::string& backendId,
        const std::string& resourceKey,
        const std::string& publicRecordingId);

    ApiResponse getManualRecordingGenre(
        const std::string& backendId,
        const std::string& resourceKey,
        const std::string& publicRecordingId = {});

    ApiResponse setManualRecordingGenre(
        const std::string& backendId,
        const std::string& resourceKey,
        const std::string& genreId,
        const std::string& publicRecordingId = {});

    using NativeInfoUpdate = std::function<bool(
        const ManualRecordingMetadataSelection&,
        const ManualRecordingMetadataAssignment&)>;
    void setNativeInfoUpdate(NativeInfoUpdate update)
    {
        nativeInfoUpdate_ = std::move(update);
    }

    ApiResponse assignManualRecordingMetadata(
        ManualRecordingMetadataSelection selection,
        const std::string& actorRef);

    ApiResponse withdrawManualRecordingMetadata(
        const std::string& backendId,
        const std::string& resourceKey,
        int expectedRevision,
        const std::string& actorRef);

private:
    MetadataRepository& metadataRepository_;
    IRecordingMetadataCandidateProvider* candidateProvider_;
    NativeInfoUpdate nativeInfoUpdate_;
    MovieMetadataMatchCache titleMatches_;
};
