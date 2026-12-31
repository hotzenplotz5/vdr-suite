#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

class Database;

struct ContinueWatchingState
{
    std::string actorId;
    std::string backendId;
    std::string recordingId;
    std::string backendNativeId;
    int positionSeconds = 0;
    std::string lastActivityAt;
    std::string lastOperationId;
    std::int64_t revision = 0;
};

// CAS is scoped to the authenticated actor and recording. Revision zero
// means the client observed no row. Clearing via CAS keeps a tombstone so
// delayed updates cannot resurrect a reset position.
enum class ContinueWatchingMutationStatus
{
    applied, replayed, conflict, invalid, unavailable
};

struct ContinueWatchingMutationResult
{
    ContinueWatchingMutationStatus status = ContinueWatchingMutationStatus::unavailable;
    std::int64_t revision = 0;
};

struct ContinueWatchingRecordingTruth
{
    std::string backendId;
    std::string recordingId;
    std::string backendNativeId;
    std::string title;
    std::string subtitle;
    std::string posterUrl;
    int durationSeconds = 0;
    bool durationKnown = false;
};

struct ContinueWatchingItem
{
    ContinueWatchingRecordingTruth recording;
    int resumePositionSeconds = 0;
    std::string lastActivityAt;
    std::int64_t revision = 0;
};

// Typed VOD projection of the existing ContinueWatching table. The legacy
// physical recording_id column is an opaque key; never passed to Recording resolvers.
struct VodProgressState
{
    std::string resourceId;
    int positionSeconds = 0;
    bool completed = false;
    std::int64_t revision = 0;
    std::string lastActivityAt;
};

class ContinueWatchingRepository
{
public:
    explicit ContinueWatchingRepository(Database& database);

    bool ensureSchema();
    bool upsert(
        const std::string& actorId,
        const std::string& backendId,
        const std::string& recordingId,
        const std::string& backendNativeId,
        int positionSeconds,
        const std::string& operationId);
    ContinueWatchingMutationResult updateConditional(
        const std::string& actorId,
        const std::string& backendId,
        const std::string& recordingId,
        const std::string& backendNativeId,
        int positionSeconds,
        const std::string& operationId,
        std::int64_t expectedRevision);
    bool clear(
        const std::string& actorId,
        const std::string& backendId,
        const std::string& recordingId,
        const std::string& backendNativeId = std::string());
    std::vector<ContinueWatchingState> findForActorBackend(
        const std::string& actorId,
        const std::string& backendId) const;
    // Keep tombstones and the existing activity ordering for revision reads.
    std::vector<ContinueWatchingState> findForActorBackendNative(
        const std::string& actorId,
        const std::string& backendId,
        const std::string& backendNativeId) const;

    std::optional<VodProgressState> readVod(
        const std::string& actorId, const std::string& backendId, const std::string& resourceId) const;
    std::optional<std::vector<VodProgressState>> listVod(
        const std::string& actorId, const std::string& backendId, const std::string& sourcePrefix) const;
    ContinueWatchingMutationResult updateVod(
        const std::string& actorId, const std::string& backendId, const std::string& resourceId,
        int positionSeconds, bool completed, const std::string& operationId, std::int64_t expectedRevision);

private:
    ContinueWatchingMutationResult updateResourceConditional(
        const std::string& actorId, const std::string& backendId, const std::string& resourceId,
        const std::string& backendNativeId, const std::string& kind, int positionSeconds,
        bool completed, const std::string& operationId, std::int64_t expectedRevision);
    std::vector<ContinueWatchingState> findScoped(
        const std::string& actorId,
        const std::string& backendId,
        const std::string* backendNativeId) const;
    Database& database_;
};

class ContinueWatchingService
{
public:
    using RecordingIdResolver = std::function<std::optional<ContinueWatchingRecordingTruth>(
        const std::string& backendId,
        const std::string& recordingId)>;
    using RecordingNativeResolver = std::function<std::optional<ContinueWatchingRecordingTruth>(
        const std::string& backendId,
        const std::string& backendNativeId)>;

    ContinueWatchingService(
        ContinueWatchingRepository& repository,
        RecordingIdResolver idResolver,
        RecordingNativeResolver nativeResolver);

    bool recordProgress(
        const std::string& actorId,
        const std::string& backendId,
        const std::string& recordingId,
        int positionSeconds,
        bool resumeSupported,
        const std::string& operationId);
    bool clear(
        const std::string& actorId,
        const std::string& backendId,
        const std::string& recordingId,
        const std::string& operationId = std::string());
    ContinueWatchingMutationResult recordProgressConditional(
        const std::string& actorId,
        const std::string& backendId,
        const std::string& recordingId,
        int positionSeconds,
        bool resumeSupported,
        const std::string& operationId,
        std::int64_t expectedRevision);
    ContinueWatchingMutationResult clearConditional(
        const std::string& actorId,
        const std::string& backendId,
        const std::string& recordingId,
        const std::string& operationId,
        std::int64_t expectedRevision);
    std::vector<ContinueWatchingItem> list(
        const std::string& actorId,
        const std::string& backendId);

private:
    ContinueWatchingRepository& repository_;
    RecordingIdResolver idResolver_;
    RecordingNativeResolver nativeResolver_;
};
