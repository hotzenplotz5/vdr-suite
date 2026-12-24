#pragma once

#include "MutationOperation.h"

#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>

class Database;

namespace vdrsuite::operations
{

enum class MutationOperationRepositoryStatus
{
    ok,
    invalid,
    notFound,
    idempotentReplay,
    idempotencyConflict,
    operationConflict,
    maintenanceBlocked,
    revisionConflict,
    stateConflict,
    storageError,
};

struct MutationOperationRepositoryResult
{
    MutationOperationRepositoryStatus status =
        MutationOperationRepositoryStatus::storageError;
    MutationOperation operation;

    bool ok() const
    {
        return status == MutationOperationRepositoryStatus::ok;
    }
};

// Immutable versioned handler input that may outlive the process which
// reserved the operation. The repository never interprets payload contents;
// domain services own serialization and validation of their payload type.
struct MutationOperationPayload
{
    std::string operationId;
    std::string payloadType;
    std::uint32_t payloadVersion = 0;
    std::string payload;
    std::string payloadFingerprint;
};

struct MutationOperationRepositoryListResult
{
    MutationOperationRepositoryStatus status =
        MutationOperationRepositoryStatus::storageError;
    std::vector<MutationOperation> operations;

    bool ok() const
    {
        return status == MutationOperationRepositoryStatus::ok;
    }
};

struct MutationOperationPayloadRepositoryResult
{
    MutationOperationRepositoryStatus status =
        MutationOperationRepositoryStatus::storageError;
    MutationOperationPayload payload;

    bool ok() const
    {
        return status == MutationOperationRepositoryStatus::ok;
    }
};

class MutationOperationRepository
{
public:
    explicit MutationOperationRepository(Database& database);

    bool ensureSchema();
    const Database* databaseIdentity() const noexcept { return &database_; }

    // Reserve one accepted ADR-0042 operation and its idempotency scope.
    // The repository owns the first durable operationRevision ("1").
    MutationOperationRepositoryResult reserve(
        const MutationOperation& operation);

    // Atomically reserve the operation and one immutable versioned payload in
    // the same SQLite transaction. Exact replay requires both the logical
    // operation and payload to match; a missing or changed payload fails closed
    // as operationConflict. Existing reserve() callers remain payload-free.
    MutationOperationRepositoryResult reserveWithPayload(
        const MutationOperation& operation,
        const MutationOperationPayload& payload);

    // Participates in an already-active transaction owned by a higher-level
    // coordinator. It performs the exact reserveWithPayload validation and
    // idempotency checks but never begins, commits or rolls back that transaction.
    MutationOperationRepositoryResult reserveWithPayloadInCurrentTransaction(
        const MutationOperation& operation,
        const MutationOperationPayload& payload);

    MutationOperationRepositoryResult findById(
        const std::string& operationId);

    // Existing media.import batch ordering, with a durable predecessor
    // success fence and deadline. No second operation queue or dispatcher.
    // Periodic discovery returns no candidates while a writer owns the lease;
    // the next existing tick retries without changing any durable state.
    std::vector<std::string> listReadyMediaImportBatchIds(
        std::int64_t now) const;

    // Bounded lifecycle discovery for productive runtime owners. This is a
    // read of the existing MutationOperation authority, not a scheduling or
    // retry queue. Callers select the exact action family and states they own.
    // Periodic owners can explicitly defer discovery on local DB contention;
    // maintenanceBlocked is not an authoritative empty result.
    MutationOperationRepositoryListResult listByActionFamilyAndStates(
        const std::string& actionFamily,
        const std::vector<MutationOperationState>& states,
        std::size_t limit,
        bool deferOnContention = false) const;

    // Cross-actor source history, bounded and fail-closed on overflow. Used
    // inside the media import reservation transaction; no new state table.
    MutationOperationRepositoryListResult listMediaImportSourceOperations(
        const std::string& backendId, const std::string& sourceId) const;

    // Read-only actor/backend-scoped recovery from the existing operation journal.
    MutationOperationRepositoryListResult listRecentForActorBackendActionFamily(
        const std::string& actorId, const std::string& backendId,
        const std::string& actionFamily, std::size_t limit) const;

    MutationOperationPayloadRepositoryResult findPayloadByOperationId(
        const std::string& operationId);

    MutationOperationRepositoryResult findByIdempotencyScope(
        const std::string& actorId,
        const std::string& backendId,
        const std::string& resourceType,
        const std::string& resourceId,
        const std::string& actionFamily,
        const std::string& idempotencyKey);

    // State changes are revision-fenced and use the one shared ADR-0042
    // lifecycle. Domain services may correlate evidence to this authority but
    // must not maintain a second lifecycle state of their own.
    MutationOperationRepositoryResult transition(
        const std::string& operationId,
        const std::string& expectedOperationRevision,
        MutationOperationState expectedState,
        MutationOperationState nextState,
        const std::string& resultReference,
        std::int64_t updatedAt);

private:
    Database& database_;
};

}
