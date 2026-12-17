#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

class Database;

struct GenreEvidenceInput
{
    std::string backendId;
    std::string targetType;
    std::string resourceKey;
    std::string nativeId;
    std::string channelId;
    std::int64_t startTime = 0;
    std::int64_t endTime = 0;
    std::string providerId;
    std::string sourceKind;
    std::vector<std::string> originalValues;
    std::string state = "active";
    double confidence = 0.0;
    std::int64_t observedAt = 0;
};

struct GenreOverviewEntry
{
    std::string genreId;
    std::string label;
    std::string labelDe;
    std::string labelEn;
    bool known = false;
    int itemCount = 0;
    int activeCount = 0;
    int staleCount = 0;
    int conflictCount = 0;
    std::vector<std::string> sources;
};

struct GenreOverview
{
    std::string backendId;
    std::string targetType;
    std::int64_t fromTime = 0;
    std::int64_t untilTime = 0;
    int distinctItemCount = 0;
    int assignmentCount = 0;
    std::vector<GenreOverviewEntry> genres;
};

struct GenreBrowseCategory
{
    std::string id;
    std::string label;
    std::string labelDe;
    std::string labelEn;
    int itemCount = 0;
    std::vector<GenreBrowseCategory> children;
};

struct GenreEpgBrowseOverview
{
    std::string backendId;
    std::int64_t fromTime = 0;
    std::int64_t untilTime = 0;
    int distinctItemCount = 0;
    int assignmentCount = 0;
    std::vector<GenreBrowseCategory> categories;
};

struct GenreRecordingItem
{
    std::string id;
    std::string backendId;
    std::string backendNativeId;
    // Canonical recording cache/metadata key. Required for per-recording hierarchy overrides.
    std::string resourceKey;
    std::string title;
    std::string path;
    std::string startTime;
    int durationSeconds = 0;
    std::int64_t sizeMb = 0;
    std::string metadataPayload;
    bool recordingDurationKnown = false;
    // Compact native card presentation from the same page-scoped cache read.
    // Locked manual assignments must continue to use their canonical owner.
    bool nativeCardMetadataAvailable = false;
    std::string nativeCardMediaType;
    // Cached native Series summary; no resolver or per-recording HTTP reads.
    bool seriesMetadataAvailable = false;
    std::string seriesTitle;
    std::string seriesProvider;
    long long seriesProviderId = 0;
    // Existing native movie collection facts; never expose the raw provider ID.
    long long movieCollectionId = 0;
    std::string movieCollectionName;
    int seasonNumber = 0;
    int episodeNumber = 0;
    std::string episodeName;
    bool seriesArtworkAvailable = false;
    int seriesArtworkIndex = -1;
    std::string cardArtworkPath;
    int cardArtworkWidth = 0;
    int cardArtworkHeight = 0;
    int seriesManualRevision = 0;
    std::string manualCardPosterReference = {};
    // Presentation-only Series hierarchy override. Native season/episode
    // metadata remains untouched and continues to be the fallback owner.
    bool seriesHierarchyOverrideAvailable = false;
    std::string seriesHierarchyGroupType;
    int seriesHierarchySeasonNumber = 0;
    std::string seriesHierarchyGroupLabel;
    int seriesHierarchySortOrder = 0;
    int seriesHierarchyEpisodeStart = 0;
    int seriesHierarchyEpisodeEnd = 0;
    int seriesHierarchyRevision = 0;
    std::vector<std::string> genreIds;
};

struct GenreRecordingPage
{
    std::string backendId;
    std::string genreId;
    int limit = 0;
    int offset = 0;
    int totalCount = 0;
    std::vector<GenreRecordingItem> recordings;
};

struct GenreEpgItem
{
    std::string backendId;
    std::string channelId;
    std::string channelName;
    std::string eventId;
    std::string title;
    std::string subtitle;
    std::string description;
    std::string contentClass;
    std::int64_t startTime = 0;
    std::int64_t endTime = 0;
    int durationSeconds = 0;
    bool artworkAvailable = false;
    int artworkWidth = 0;
    int artworkHeight = 0;
    std::vector<std::string> genreIds;
};

struct GenreEpgArtworkSelection
{
    bool available = false;
    std::string kind;
    int imageIndex = 0;
    int width = 0;
    int height = 0;
};

struct GenreEpgPage
{
    std::string backendId;
    std::string contentClass;
    std::string genreId;
    std::int64_t fromTime = 0;
    std::int64_t untilTime = 0;
    int limit = 0;
    int offset = 0;
    int totalCount = 0;
    std::vector<GenreEpgItem> events;
};

struct GenreEpgRefreshCandidate
{
    std::string backendId;
    std::string channelId;
    std::string eventId;
    std::string title;
    std::string subtitle;
    std::string description;
    std::string startTime;
    std::string endTime;
    int durationSeconds = 0;
    std::vector<std::string> contentDescriptors;
};

class GenreIndexRepository
{
public:
    explicit GenreIndexRepository(Database& database);

    bool ensureSchema();
    bool replaceEvidence(const GenreEvidenceInput& input);
    bool replaceEpgEvidenceAndReconcile(
        const GenreEvidenceInput& genreEvidence,
        const GenreEvidenceInput& mediaTypeEvidence);
    bool replaceEpgTypeSnapshotBatch(
        const std::vector<GenreEvidenceInput>& items);
    bool reconcileEpgBrowseClassification(
        const std::string& backendId,
        const std::string& resourceKey);
    bool markProviderEvidenceStale(
        const std::string& backendId,
        const std::string& targetType,
        const std::string& resourceKey,
        const std::string& providerId);
    bool providerEvidenceNeedsRefresh(
        const std::string& backendId,
        const std::string& targetType,
        const std::string& resourceKey,
        const std::string& providerId,
        std::int64_t freshAfterEpoch) const;
    bool retireMissingRecordingTargets(const std::string& backendId);
    bool retireExpiredEpgTargets(
        const std::string& backendId,
        std::int64_t beforeEndTime);

    bool synchronizeRecordingCache(const std::string& backendId);
    bool synchronizeEpgCache(
        const std::string& backendId,
        std::int64_t fromTime,
        std::int64_t untilTime);

    GenreOverview overview(
        const std::string& backendId,
        const std::string& targetType,
        std::int64_t fromTime,
        std::int64_t untilTime,
        const std::string& locale = "de") const;

    GenreEpgBrowseOverview epgBrowseOverview(
        const std::string& backendId,
        std::int64_t fromTime,
        std::int64_t untilTime,
        const std::string& locale = "de") const;

    GenreRecordingPage recordingsByGenre(
        const std::string& backendId,
        const std::string& genreId,
        int limit,
        int offset) const;

    // Compact, cache-only card facts for an already selected Recording page.
    // Membership and manual/native/hierarchy precedence are shared with Genre.
    GenreRecordingPage recordingCards(
        const std::string& backendId,
        const std::vector<std::string>& nativeIds) const;

    // Select only the current native members of one persisted movie collection.
    bool movieCollectionPage(const std::string& backendId, const std::string& provider,
        long long collectionId, int limit, int offset, GenreRecordingPage& page) const;

    GenreEpgPage epgByGenre(
        const std::string& backendId,
        const std::string& genreId,
        std::int64_t fromTime,
        std::int64_t untilTime,
        int limit,
        int offset) const;

    GenreEpgPage epgByBrowse(
        const std::string& backendId,
        const std::string& contentClass,
        const std::string& genreId,
        std::int64_t fromTime,
        std::int64_t untilTime,
        int limit,
        int offset) const;

    GenreEpgArtworkSelection epgPortraitArtwork(
        const std::string& backendId,
        const std::string& channelId,
        const std::string& eventId) const;

    std::vector<GenreEpgRefreshCandidate> epgRefreshCandidates(
        const std::string& backendId,
        std::int64_t fromTime,
        std::int64_t untilTime,
        const std::string& providerId,
        std::int64_t freshAfterEpoch,
        int limit,
        bool* querySucceeded = nullptr) const;

    // Earliest eligibility of an event in the moving window, including
    // future window entry and expired provider evidence. Zero means none.
    bool nextEpgRefreshEpoch(
        const std::string& backendId,
        std::int64_t fromTime,
        std::int64_t untilTime,
        const std::string& providerId,
        std::int64_t freshnessSeconds,
        std::int64_t& nextEpoch) const;

    bool genreExists(const std::string& genreId) const;

    static std::string normalizeBackendId(const std::string& backendId);
    static std::string stableTargetId(
        const std::string& targetType,
        const std::string& backendId,
        const std::string& resourceKey);
    static bool isValidTargetType(const std::string& targetType);
    static bool isEpgBrowseContentClass(const std::string& value);
    static bool isFilmGenre(const std::string& value);

private:
    Database& database_;
    mutable std::recursive_mutex mutex_;
    mutable bool schemaReady_ = false;

    void populateRecordingCardSummariesLocked(GenreRecordingPage& page) const;
    bool ensureSchemaLocked() const;
    bool replaceEvidenceLocked(const GenreEvidenceInput& input);
};
