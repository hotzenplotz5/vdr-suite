#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

class Database;
namespace vdrsuite::operations { class MutationOperationRepository; }

namespace vdrsuite::addons {

// Administrative closure ends recovery, not the historical unknown outcome.
// Keep the original command identity in the canonical operation reference.
inline std::string mediaShrinkRecoveryClosedReference(const std::string& commandId) {
    return "agent.media.shrink:" + commandId + ":recovery_closed";
}
inline bool mediaShrinkRecoveryClosed(const std::string& reference) {
    const std::string prefix = "agent.media.shrink:cmd_";
    const std::string suffix = ":recovery_closed";
    return reference.size() > prefix.size() + suffix.size() &&
        reference.compare(0, prefix.size(), prefix) == 0 &&
        reference.compare(reference.size() - suffix.size(), suffix.size(),
                          suffix) == 0;
}

// A review binding in the existing Suite Core SQLite database. This is NOT
// a command queue, a filesystem pathname registry, or execution authority.
// Only completed canonical stage operations can create review bindings.
enum class MediaShrinkReviewStatus {
    ok, replayed, invalid, notFound, conflict, unavailable
};

struct MediaShrinkReview {
    std::string reviewId;          // shk_ + 32 lowercase hex chars
    std::string stageOperationId;  // canonical ADR-0042 operation
    std::string publishOperationId;
    std::string actorId;
    std::string backendId;
    std::string recordingId;       // canonical rec_ + 32 lowercase hex chars
    std::uint64_t backendGeneration = 0;
    std::string sourceFingerprint;
    std::string state;             // staged | publishing | published
    std::uint64_t revision = 0;
    std::string publishedRecordingId;
};

struct MediaShrinkReviewResult {
    MediaShrinkReviewStatus status = MediaShrinkReviewStatus::unavailable;
    MediaShrinkReview review;
    bool ok() const { return status == MediaShrinkReviewStatus::ok; }
};

class MediaShrinkReviewRepository final {
public:
    MediaShrinkReviewRepository(
        Database& database,
        vdrsuite::operations::MutationOperationRepository& operations);
    bool ensureSchema();

    // Bounded, read-only recovery candidates from the existing stage/review
    // join. The caller still checks the full immutable Stage payload.
    // A competing transaction defers only this discovery to the next tick.
    std::vector<std::string> listAutoPublishStageOperationIds(
        std::size_t limit) const;

    // Page unresolved Stages and succeeded Stages missing their review.
    // Closed recovery rows are status-only hints, never candidate probes.
    std::vector<std::string> listStageRecoveryOperationIds(
        const std::string& afterOperationId, std::size_t limit) const;

    // Explicit local administrative disposition, revision-fenced against
    // the original unknown Stage. The operator tool validates the durable
    // Agent result first. No command journal or media bytes are changed.
    bool setStageRecoveryClosed(
        const std::string& backendId, const std::string& operationId,
        const std::string& expectedRevision, const std::string& commandId,
        bool closed, std::int64_t now);

    // Exact successful stage Operation required. Its opaque resultReference
    // must equal reviewId; no path or worker-selected authorization is stored.
    MediaShrinkReviewResult registerStaged(
        const std::string& reviewId,
        const std::string& stageOperationId);

    // Actor-/backend-scoped read; no global or cross-actor enumeration.
    MediaShrinkReviewResult find(
        const std::string& actorId, const std::string& backendId,
        const std::string& reviewId) const;

    // Separately reserved canonical publication Operation required. Once a
    // review is claimed, even an unknown Agent outcome never enables retries.
    MediaShrinkReviewResult claimPublication(
        const std::string& actorId, const std::string& backendId,
        const std::string& reviewId, std::uint64_t expectedRevision,
        const std::string& publishOperationId);

    // Succeeds only after the canonical publish Operation is reconciled and
    // its resultReference is an opaque recording ID. No filesystem mutation.
    MediaShrinkReviewResult completePublication(
        const std::string& actorId, const std::string& backendId,
        const std::string& reviewId, std::uint64_t expectedRevision);

private:
    Database& database_;
    vdrsuite::operations::MutationOperationRepository& operations_;
};
} // namespace vdrsuite::addons
