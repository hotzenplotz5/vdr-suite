#include "MutationOperationRepository.h"

#include "Database.h"

#include <sqlite3.h>

#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace vdrsuite::operations
{
namespace
{
constexpr std::size_t kMaxIdentityLength = 160;
constexpr std::size_t kMaxResultReferenceLength = 512;
constexpr std::size_t kMaxPayloadLength = 64 * 1024;
constexpr std::size_t kMaxPayloadFingerprintLength = 4096;

bool safeIdentity(const std::string& value)
{
    return !value.empty() && value.size() <= kMaxIdentityLength;
}

bool validPayload(const MutationOperationPayload& payload)
{
    return safeIdentity(payload.operationId)
        && safeIdentity(payload.payloadType)
        && payload.payloadVersion > 0
        && !payload.payload.empty()
        && payload.payload.size() <= kMaxPayloadLength
        && !payload.payloadFingerprint.empty()
        && payload.payloadFingerprint.size() <= kMaxPayloadFingerprintLength;
}

bool bindText(sqlite3_stmt* statement, int index, const std::string& value)
{
    return sqlite3_bind_text(
        statement, index, value.c_str(), -1, SQLITE_TRANSIENT) == SQLITE_OK;
}

bool bindInt64(sqlite3_stmt* statement, int index, std::int64_t value)
{
    return sqlite3_bind_int64(statement, index, value) == SQLITE_OK;
}

std::string columnText(sqlite3_stmt* statement, int column)
{
    const unsigned char* value = sqlite3_column_text(statement, column);
    return value == nullptr
        ? std::string()
        : std::string(reinterpret_cast<const char*>(value));
}

bool hasColumn(
    Database& database,
    const std::string& table,
    const std::string& column)
{
    sqlite3_stmt* statement = nullptr;
    const std::string sql = "PRAGMA table_info(" + table + ");";
    if (sqlite3_prepare_v2(
            database.handle(), sql.c_str(), -1, &statement, nullptr) != SQLITE_OK)
        return false;

    bool found = false;
    while (sqlite3_step(statement) == SQLITE_ROW)
    {
        if (columnText(statement, 1) == column)
        {
            found = true;
            break;
        }
    }
    sqlite3_finalize(statement);
    return found;
}

bool parseRevision(const std::string& token, std::int64_t& value)
{
    if (token.empty()) return false;
    value = 0;
    for (char ch : token)
    {
        if (ch < '0' || ch > '9') return false;
        const std::int64_t digit = ch - '0';
        if (value > (std::numeric_limits<std::int64_t>::max() - digit) / 10)
            return false;
        value = value * 10 + digit;
    }
    return value > 0;
}

MutationOperationRepositoryResult statusResult(
    MutationOperationRepositoryStatus status)
{
    MutationOperationRepositoryResult result;
    result.status = status;
    return result;
}

MutationOperationRepositoryResult operationResult(
    MutationOperationRepositoryStatus status,
    const MutationOperation& operation)
{
    MutationOperationRepositoryResult result;
    result.status = status;
    result.operation = operation;
    return result;
}

MutationOperationPayloadRepositoryResult payloadStatusResult(
    MutationOperationRepositoryStatus status)
{
    MutationOperationPayloadRepositoryResult result;
    result.status = status;
    return result;
}

MutationOperationPayloadRepositoryResult payloadResult(
    MutationOperationRepositoryStatus status,
    const MutationOperationPayload& payload)
{
    MutationOperationPayloadRepositoryResult result;
    result.status = status;
    result.payload = payload;
    return result;
}

bool readOperation(sqlite3_stmt* statement, MutationOperation& operation)
{
    operation.operationId = columnText(statement, 0);
    operation.operationRevision = columnText(statement, 1);
    operation.idempotencyKey = columnText(statement, 2);
    operation.actorId = columnText(statement, 3);
    operation.backendId = columnText(statement, 4);
    const sqlite3_int64 backendGeneration = sqlite3_column_int64(statement, 5);
    if (backendGeneration <= 0) return false;
    operation.backendGeneration = static_cast<std::uint64_t>(backendGeneration);
    operation.resourceType = columnText(statement, 6);
    operation.resourceId = columnText(statement, 7);
    operation.expectedRevision = columnText(statement, 8);
    operation.expectedResourceFingerprint = columnText(statement, 9);
    operation.actionFamily = columnText(statement, 10);
    operation.requestFingerprint = columnText(statement, 11);
    operation.requestedAt = sqlite3_column_int64(statement, 12);
    operation.deadline = sqlite3_column_int64(statement, 13);
    if (!mutationOperationVerificationPolicyFromName(
            columnText(statement, 14), operation.verificationPolicy) ||
        !mutationOperationStateFromName(columnText(statement, 15), operation.state))
        return false;
    operation.resultReference = columnText(statement, 16);
    operation.updatedAt = sqlite3_column_int64(statement, 17);
    return mutationOperationValidDurable(operation);
}

bool readPayload(sqlite3_stmt* statement, MutationOperationPayload& payload)
{
    payload.operationId = columnText(statement, 0);
    payload.payloadType = columnText(statement, 1);
    const sqlite3_int64 payloadVersion = sqlite3_column_int64(statement, 2);
    if (payloadVersion <= 0
        || payloadVersion > static_cast<sqlite3_int64>(
            std::numeric_limits<std::uint32_t>::max()))
        return false;
    payload.payloadVersion = static_cast<std::uint32_t>(payloadVersion);
    payload.payload = columnText(statement, 3);
    payload.payloadFingerprint = columnText(statement, 4);
    return validPayload(payload);
}

constexpr const char* kColumns =
    "operation_id,operation_revision,idempotency_key,actor_id,backend_id,"
    "backend_generation,resource_type,resource_id,expected_revision,"
    "expected_resource_fingerprint,action_family,request_fingerprint,requested_at,"
    "deadline,verification_policy,state,result_reference,updated_at";

bool selectById(
    Database& database,
    const std::string& operationId,
    MutationOperation& operation,
    bool& found)
{
    found = false;
    sqlite3_stmt* statement = nullptr;
    const std::string sql = std::string("SELECT ") + kColumns +
        " FROM mutation_operations WHERE operation_id=? LIMIT 1;";
    if (sqlite3_prepare_v2(database.handle(), sql.c_str(), -1, &statement, nullptr) != SQLITE_OK ||
        !bindText(statement, 1, operationId))
    {
        if (statement != nullptr) sqlite3_finalize(statement);
        return false;
    }
    const int step = sqlite3_step(statement);
    if (step == SQLITE_ROW)
    {
        found = readOperation(statement, operation);
        sqlite3_finalize(statement);
        return found;
    }
    sqlite3_finalize(statement);
    return step == SQLITE_DONE;
}

bool selectPayloadByOperationId(
    Database& database,
    const std::string& operationId,
    MutationOperationPayload& payload,
    bool& found)
{
    found = false;
    sqlite3_stmt* statement = nullptr;
    const char* sql =
        "SELECT operation_id,payload_type,payload_version,payload,payload_fingerprint "
        "FROM mutation_operation_payloads WHERE operation_id=? LIMIT 1;";
    if (sqlite3_prepare_v2(database.handle(), sql, -1, &statement, nullptr) != SQLITE_OK
        || !bindText(statement, 1, operationId))
    {
        if (statement != nullptr) sqlite3_finalize(statement);
        return false;
    }
    const int step = sqlite3_step(statement);
    if (step == SQLITE_ROW)
    {
        found = readPayload(statement, payload);
        sqlite3_finalize(statement);
        return found;
    }
    sqlite3_finalize(statement);
    return step == SQLITE_DONE;
}

bool selectByScope(
    Database& database,
    const std::string& actorId,
    const std::string& backendId,
    const std::string& resourceType,
    const std::string& resourceId,
    const std::string& actionFamily,
    const std::string& idempotencyKey,
    MutationOperation& operation,
    bool& found)
{
    found = false;
    sqlite3_stmt* statement = nullptr;
    const std::string sql = std::string("SELECT ") + kColumns +
        " FROM mutation_operations WHERE actor_id=? AND backend_id=? AND "
        "resource_type=? AND resource_id=? AND action_family=? AND idempotency_key=? LIMIT 1;";
    if (sqlite3_prepare_v2(database.handle(), sql.c_str(), -1, &statement, nullptr) != SQLITE_OK ||
        !bindText(statement, 1, actorId) ||
        !bindText(statement, 2, backendId) ||
        !bindText(statement, 3, resourceType) ||
        !bindText(statement, 4, resourceId) ||
        !bindText(statement, 5, actionFamily) ||
        !bindText(statement, 6, idempotencyKey))
    {
        if (statement != nullptr) sqlite3_finalize(statement);
        return false;
    }
    const int step = sqlite3_step(statement);
    if (step == SQLITE_ROW)
    {
        found = readOperation(statement, operation);
        sqlite3_finalize(statement);
        return found;
    }
    sqlite3_finalize(statement);
    return step == SQLITE_DONE;
}

bool sameLogicalOperation(
    const MutationOperation& left,
    const MutationOperation& right)
{
    return left.operationId == right.operationId &&
        left.idempotencyKey == right.idempotencyKey &&
        left.actorId == right.actorId &&
        left.backendId == right.backendId &&
        left.backendGeneration == right.backendGeneration &&
        left.resourceType == right.resourceType &&
        left.resourceId == right.resourceId &&
        left.expectedRevision == right.expectedRevision &&
        left.expectedResourceFingerprint == right.expectedResourceFingerprint &&
        left.actionFamily == right.actionFamily &&
        left.requestFingerprint == right.requestFingerprint &&
        left.requestedAt == right.requestedAt &&
        left.deadline == right.deadline &&
        left.verificationPolicy == right.verificationPolicy;
}

bool samePayload(
    const MutationOperationPayload& left,
    const MutationOperationPayload& right)
{
    return left.operationId == right.operationId
        && left.payloadType == right.payloadType
        && left.payloadVersion == right.payloadVersion
        && left.payload == right.payload
        && left.payloadFingerprint == right.payloadFingerprint;
}

// The global Media Tools maintenance gate is read in the SAME write
// transaction as admission for Import and HEVC Stage/Publish. A separately
// checked UI/HTTP flag cannot protect against concurrent reservations.
enum class AdmissionGate { permitted, frozen, unavailable };
AdmissionGate mediaToolsAdmissionGate(Database& database)
{
    sqlite3_stmt* statement = nullptr;
    if (sqlite3_prepare_v2(database.handle(),
            "SELECT frozen,revision FROM addon_media_import_maintenance "
            "WHERE module_id='rectools';", -1, &statement, nullptr) != SQLITE_OK)
        return AdmissionGate::unavailable;
    const int step = sqlite3_step(statement);
    AdmissionGate result = AdmissionGate::unavailable;
    if (step == SQLITE_DONE)
        result = AdmissionGate::permitted; // no admin freeze has been set
    else if (step == SQLITE_ROW)
    {
        const int frozen = sqlite3_column_int(statement, 0);
        const auto revision = sqlite3_column_int64(statement, 1);
        const bool wellFormed =
            sqlite3_column_type(statement, 0) == SQLITE_INTEGER &&
            sqlite3_column_type(statement, 1) == SQLITE_INTEGER &&
            (frozen == 0 || frozen == 1) && revision > 0;
        const int tail = sqlite3_step(statement);
        if (tail == SQLITE_DONE && wellFormed)
            result = frozen ? AdmissionGate::frozen : AdmissionGate::permitted;
    }
    sqlite3_finalize(statement);
    return result;
}

bool insertOperation(Database& database, const MutationOperation& durable)
{
    sqlite3_stmt* statement = nullptr;
    const char* sql =
        "INSERT INTO mutation_operations("
        "operation_id,operation_revision,idempotency_key,actor_id,backend_id,backend_generation,"
        "resource_type,resource_id,expected_revision,expected_resource_fingerprint,action_family,"
        "request_fingerprint,requested_at,deadline,verification_policy,state,result_reference,updated_at)"
        " VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?);";
    const bool prepared =
        sqlite3_prepare_v2(database.handle(), sql, -1, &statement, nullptr) == SQLITE_OK;
    const bool bound = prepared &&
        bindText(statement, 1, durable.operationId) &&
        bindInt64(statement, 2, 1) &&
        bindText(statement, 3, durable.idempotencyKey) &&
        bindText(statement, 4, durable.actorId) &&
        bindText(statement, 5, durable.backendId) &&
        bindInt64(statement, 6, static_cast<std::int64_t>(durable.backendGeneration)) &&
        bindText(statement, 7, durable.resourceType) &&
        bindText(statement, 8, durable.resourceId) &&
        bindText(statement, 9, durable.expectedRevision) &&
        bindText(statement, 10, durable.expectedResourceFingerprint) &&
        bindText(statement, 11, durable.actionFamily) &&
        bindText(statement, 12, durable.requestFingerprint) &&
        bindInt64(statement, 13, durable.requestedAt) &&
        bindInt64(statement, 14, durable.deadline) &&
        bindText(statement, 15, mutationOperationVerificationPolicyName(durable.verificationPolicy)) &&
        bindText(statement, 16, mutationOperationStateName(durable.state)) &&
        bindText(statement, 17, durable.resultReference) &&
        bindInt64(statement, 18, durable.updatedAt);
    const int step = bound ? sqlite3_step(statement) : SQLITE_ERROR;
    if (statement != nullptr) sqlite3_finalize(statement);
    return step == SQLITE_DONE;
}

bool insertPayload(Database& database, const MutationOperationPayload& payload)
{
    sqlite3_stmt* statement = nullptr;
    const char* sql =
        "INSERT INTO mutation_operation_payloads("
        "operation_id,payload_type,payload_version,payload,payload_fingerprint)"
        " VALUES(?,?,?,?,?);";
    const bool prepared =
        sqlite3_prepare_v2(database.handle(), sql, -1, &statement, nullptr) == SQLITE_OK;
    const bool bound = prepared
        && bindText(statement, 1, payload.operationId)
        && bindText(statement, 2, payload.payloadType)
        && bindInt64(statement, 3, static_cast<std::int64_t>(payload.payloadVersion))
        && bindText(statement, 4, payload.payload)
        && bindText(statement, 5, payload.payloadFingerprint);
    const int step = bound ? sqlite3_step(statement) : SQLITE_ERROR;
    if (statement != nullptr) sqlite3_finalize(statement);
    return step == SQLITE_DONE;
}

MutationOperationRepositoryResult reserveInCurrentTransactionInternal(
    Database& database,
    const MutationOperation& operation,
    const MutationOperationPayload* payload)
{
    if (!database.transactionActive())
        return statusResult(MutationOperationRepositoryStatus::storageError);

    if (!mutationOperationValidForCreate(operation)
        || (payload != nullptr
            && (!validPayload(*payload)
                || payload->operationId != operation.operationId)))
    {
        return statusResult(MutationOperationRepositoryStatus::invalid);
    }

    MutationOperation durable = operation;
    durable.operationRevision = "1";

    MutationOperation existing;
    bool found = false;
    if (!selectById(database, operation.operationId, existing, found))
    {
        return statusResult(MutationOperationRepositoryStatus::storageError);
    }
    if (found)
    {
        if (!sameLogicalOperation(existing, durable))
        {
            return operationResult(
                MutationOperationRepositoryStatus::operationConflict,
                existing);
        }

        if (payload != nullptr)
        {
            MutationOperationPayload existingPayload;
            bool payloadFound = false;
            if (!selectPayloadByOperationId(
                    database, operation.operationId,
                    existingPayload, payloadFound))
            {
                return statusResult(
                    MutationOperationRepositoryStatus::storageError);
            }
            if (!payloadFound || !samePayload(existingPayload, *payload))
            {
                return operationResult(
                    MutationOperationRepositoryStatus::operationConflict,
                    existing);
            }
        }

        return operationResult(
            MutationOperationRepositoryStatus::idempotentReplay,
            existing);
    }

    if (!selectByScope(
            database, operation.actorId, operation.backendId,
            operation.resourceType, operation.resourceId,
            operation.actionFamily, operation.idempotencyKey,
            existing, found))
    {
        return statusResult(MutationOperationRepositoryStatus::storageError);
    }
    if (found)
    {
        return operationResult(
            MutationOperationRepositoryStatus::idempotencyConflict, existing);
    }

    if (operation.actionFamily == "media.import" ||
        operation.actionFamily == "media.shrink.stage" ||
        operation.actionFamily == "media.shrink.publish")
    {
        const AdmissionGate gate = mediaToolsAdmissionGate(database);
        if (gate == AdmissionGate::frozen)
            return statusResult(MutationOperationRepositoryStatus::maintenanceBlocked);
        if (gate != AdmissionGate::permitted)
            return statusResult(MutationOperationRepositoryStatus::storageError);
    }

    if (!insertOperation(database, durable)
        || (payload != nullptr && !insertPayload(database, *payload)))
    {
        return statusResult(MutationOperationRepositoryStatus::storageError);
    }

    return operationResult(MutationOperationRepositoryStatus::ok, durable);
}

MutationOperationRepositoryResult reserveInternal(
    Database& database,
    const MutationOperation& operation,
    const MutationOperationPayload* payload)
{
    auto lease = database.acquireTransactionLease();
    if (!database.execute("BEGIN IMMEDIATE TRANSACTION;"))
        return statusResult(MutationOperationRepositoryStatus::storageError);

    const MutationOperationRepositoryResult result =
        reserveInCurrentTransactionInternal(
            database,
            operation,
            payload);

    if (result.status != MutationOperationRepositoryStatus::ok)
    {
        database.execute("ROLLBACK;");
        return result;
    }

    if (!database.execute("COMMIT;"))
    {
        database.execute("ROLLBACK;");
        return statusResult(MutationOperationRepositoryStatus::storageError);
    }
    return result;
}

} // namespace

MutationOperationRepository::MutationOperationRepository(Database& database)
    : database_(database)
{
}

bool MutationOperationRepository::ensureSchema()
{
    if (!database_.execute(
            "CREATE TABLE IF NOT EXISTS mutation_operations ("
            "operation_id TEXT PRIMARY KEY,"
            "operation_revision INTEGER NOT NULL,"
            "idempotency_key TEXT NOT NULL,actor_id TEXT NOT NULL,backend_id TEXT NOT NULL,"
            "backend_generation INTEGER NOT NULL,resource_type TEXT NOT NULL,resource_id TEXT NOT NULL,"
            "expected_revision TEXT NOT NULL,expected_resource_fingerprint TEXT NOT NULL DEFAULT '',"
            "action_family TEXT NOT NULL,request_fingerprint TEXT NOT NULL,"
            "requested_at INTEGER NOT NULL,deadline INTEGER NOT NULL,verification_policy TEXT NOT NULL,"
            "state TEXT NOT NULL,result_reference TEXT NOT NULL,updated_at INTEGER NOT NULL,"
            "CHECK(operation_revision>0),CHECK(backend_generation>0),"
            "CHECK(verification_policy IN ('none','readback_required','event_confirmation','reconciliation_required')),"
            "CHECK(state IN ('accepted','rejected','conflict','queued','dispatching','executed_unverified','succeeded','failed_before_dispatch','failed_verified','outcome_unknown','cancelled'))"
            ");"))
        return false;

    if (!hasColumn(database_, "mutation_operations", "expected_resource_fingerprint") &&
        !database_.execute(
            "ALTER TABLE mutation_operations "
            "ADD COLUMN expected_resource_fingerprint TEXT NOT NULL DEFAULT '';"))
        return false;

    if (!database_.execute(
            "CREATE TABLE IF NOT EXISTS mutation_operation_payloads ("
            "operation_id TEXT PRIMARY KEY,"
            "payload_type TEXT NOT NULL,"
            "payload_version INTEGER NOT NULL,"
            "payload TEXT NOT NULL,"
            "payload_fingerprint TEXT NOT NULL,"
            "CHECK(payload_version>0),"
            "FOREIGN KEY(operation_id) REFERENCES mutation_operations(operation_id) ON DELETE CASCADE"
            ");"))
        return false;

    if (!database_.execute(
            "CREATE TABLE IF NOT EXISTS addon_media_import_maintenance ("
            "module_id TEXT PRIMARY KEY CHECK(module_id='rectools'),"
            "frozen INTEGER NOT NULL CHECK(frozen IN (0,1)),"
            "revision INTEGER NOT NULL CHECK(revision>=1),"
            "updated_by_actor_id TEXT NOT NULL"
            ");"))
        return false;

    // Additive, durable owner record. Legacy existing freeze rows are kept
    // intact. Neither package scripts nor an Agent may create an owner.
    // Loss of the holder must not silently unfreeze the Media Import gate.
    if (!database_.execute(
            "CREATE TABLE IF NOT EXISTS addon_media_import_maintenance_owners ("
            "module_id TEXT PRIMARY KEY CHECK(module_id='rectools'),"
            "owner_actor_id TEXT NOT NULL CHECK(length(owner_actor_id)>0),"
            "owner_token TEXT NOT NULL CHECK(length(owner_token)=32),"
            "claimed_revision INTEGER NOT NULL CHECK(claimed_revision>0)"
            ");"))
        return false;

    return database_.execute(
        "CREATE UNIQUE INDEX IF NOT EXISTS idx_mutation_operations_idempotency_scope "
        "ON mutation_operations(actor_id,backend_id,resource_type,resource_id,action_family,idempotency_key);"
        "CREATE INDEX IF NOT EXISTS idx_mutation_operations_backend_state "
        "ON mutation_operations(backend_id,state,updated_at);"
        "CREATE INDEX IF NOT EXISTS idx_mutation_operation_payloads_type_version "
        "ON mutation_operation_payloads(payload_type,payload_version);"
    );
}

MutationOperationRepositoryResult MutationOperationRepository::reserve(
    const MutationOperation& operation)
{
    return reserveInternal(database_, operation, nullptr);
}

MutationOperationRepositoryResult MutationOperationRepository::reserveWithPayload(
    const MutationOperation& operation,
    const MutationOperationPayload& payload)
{
    return reserveInternal(database_, operation, &payload);
}

MutationOperationRepositoryResult
MutationOperationRepository::reserveWithPayloadInCurrentTransaction(
    const MutationOperation& operation,
    const MutationOperationPayload& payload)
{
    auto lease = database_.acquireTransactionLease();
    return reserveInCurrentTransactionInternal(
        database_,
        operation,
        &payload);
}

MutationOperationRepositoryResult MutationOperationRepository::findById(
    const std::string& operationId)
{
    if (!safeIdentity(operationId))
        return statusResult(MutationOperationRepositoryStatus::invalid);
    MutationOperation operation;
    bool found = false;
    if (!selectById(database_, operationId, operation, found))
        return statusResult(MutationOperationRepositoryStatus::storageError);
    return found
        ? operationResult(MutationOperationRepositoryStatus::ok, operation)
        : statusResult(MutationOperationRepositoryStatus::notFound);
}

std::vector<std::string>
MutationOperationRepository::listReadyMediaImportBatchIds(
    std::int64_t seconds) const
{
    if (seconds <= 0) return {};
    // This is a periodic discovery read on the serial HTTP lifecycle owner.
    // A competing writer must not stall unrelated HTTP requests. The next
    // existing batch tick re-reads durable state; no operation is consumed.
    auto lease = database_.tryAcquireTransactionLease();
    if (!lease.owns_lock()) return {};
    const std::string pattern = std::string("mb1_") +
        std::string(32U, '@') + "_[0-9][0-9][0-9]";
    std::string glob;
    for (char ch : pattern)
        glob += ch == '@' ? "[0-9a-f]" : std::string(1U, ch);
    const char* sql =
        "SELECT m.operation_id FROM mutation_operations m "
        "WHERE m.action_family='media.import' AND m.state='accepted' "
        "AND m.idempotency_key GLOB ? AND m.deadline>? "
        "AND NOT EXISTS("
        "SELECT 1 FROM mutation_operations p "
        "WHERE p.actor_id=m.actor_id AND p.backend_id=m.backend_id "
        "AND p.action_family='media.import' "
        "AND substr(p.idempotency_key,1,37)=substr(m.idempotency_key,1,37) "
        "AND p.idempotency_key<m.idempotency_key "
        "AND p.state!='succeeded') "
        "ORDER BY m.requested_at,m.idempotency_key LIMIT 8;";
    sqlite3_stmt* statement = nullptr;
    if (sqlite3_prepare_v2(database_.handle(), sql, -1, &statement, nullptr)
            != SQLITE_OK ||
        !bindText(statement, 1, glob) ||
        !bindInt64(statement, 2, seconds)) {
        if (statement) sqlite3_finalize(statement);
        return {};
    }
    std::vector<std::string> ready;
    for (;;) {
        const int step = sqlite3_step(statement);
        if (step == SQLITE_DONE) break;
        if (step != SQLITE_ROW) {
            ready.clear();
            break;
        }
        const std::string id = columnText(statement, 0);
        if (!id.empty()) ready.push_back(id);
    }
    sqlite3_finalize(statement);
    return ready;
}

MutationOperationRepositoryListResult
MutationOperationRepository::listByActionFamilyAndStates(
    const std::string& actionFamily,
    const std::vector<MutationOperationState>& states,
    std::size_t limit,
    bool deferOnContention) const
{
    MutationOperationRepositoryListResult result;
    if (!safeIdentity(actionFamily) || states.empty() || states.size() > 8 ||
        limit == 0 || limit > 256)
    {
        result.status = MutationOperationRepositoryStatus::invalid;
        return result;
    }

    if (deferOnContention)
    {
        auto lease = database_.tryAcquireTransactionLease();
        if (!lease.owns_lock())
        {
            result.status = MutationOperationRepositoryStatus::maintenanceBlocked;
            return result;
        }
        // Scope the existing lease to candidate discovery, not execution.
        return listByActionFamilyAndStates(actionFamily, states, limit, false);
    }

    std::string sql = std::string("SELECT ") + kColumns +
        " FROM mutation_operations WHERE action_family=? AND state IN (";
    for (std::size_t index = 0; index < states.size(); ++index)
    {
        if (index != 0) sql += ",";
        sql += "?";
    }
    sql += ") ORDER BY updated_at ASC,operation_id ASC LIMIT ?;";

    sqlite3_stmt* statement = nullptr;
    if (sqlite3_prepare_v2(
            database_.handle(), sql.c_str(), -1, &statement, nullptr) != SQLITE_OK ||
        !bindText(statement, 1, actionFamily))
    {
        if (statement != nullptr) sqlite3_finalize(statement);
        result.status = MutationOperationRepositoryStatus::storageError;
        return result;
    }

    bool bound = true;
    for (std::size_t index = 0; index < states.size(); ++index)
    {
        const char* stateName = mutationOperationStateName(states[index]);
        if (stateName == nullptr ||
            sqlite3_bind_text(
                statement,
                static_cast<int>(index + 2),
                stateName,
                -1,
                SQLITE_TRANSIENT) != SQLITE_OK)
        {
            bound = false;
            break;
        }
    }
    if (bound)
    {
        bound = sqlite3_bind_int64(
            statement,
            static_cast<int>(states.size() + 2),
            static_cast<sqlite3_int64>(limit)) == SQLITE_OK;
    }
    if (!bound)
    {
        sqlite3_finalize(statement);
        result.status = MutationOperationRepositoryStatus::storageError;
        return result;
    }

    while (true)
    {
        const int step = sqlite3_step(statement);
        if (step == SQLITE_DONE) break;
        if (step != SQLITE_ROW)
        {
            sqlite3_finalize(statement);
            result.operations.clear();
            result.status = MutationOperationRepositoryStatus::storageError;
            return result;
        }
        MutationOperation operation;
        if (!readOperation(statement, operation))
        {
            sqlite3_finalize(statement);
            result.operations.clear();
            result.status = MutationOperationRepositoryStatus::storageError;
            return result;
        }
        result.operations.push_back(std::move(operation));
    }
    sqlite3_finalize(statement);
    result.status = MutationOperationRepositoryStatus::ok;
    return result;
}

MutationOperationRepositoryListResult
MutationOperationRepository::listMediaImportSourceOperations(
    const std::string& backendId, const std::string& sourceId) const
{
    MutationOperationRepositoryListResult result;
    if (!safeIdentity(backendId) || !safeIdentity(sourceId)) {
        result.status = MutationOperationRepositoryStatus::invalid;
        return result;
    }
    const std::string sql = std::string("SELECT ") + kColumns +
        " FROM mutation_operations WHERE backend_id=? AND resource_type='MediaImportSource'"
        " AND resource_id=? AND action_family='media.import' ORDER BY requested_at DESC,operation_id LIMIT 257;";
    sqlite3_stmt* statement = nullptr;
    if (sqlite3_prepare_v2(database_.handle(), sql.c_str(), -1, &statement, nullptr) != SQLITE_OK ||
        !bindText(statement, 1, backendId) || !bindText(statement, 2, sourceId)) {
        if (statement) sqlite3_finalize(statement);
        return result;
    }
    for (;;) {
        const auto step = sqlite3_step(statement);
        if (step == SQLITE_DONE) break;
        MutationOperation op;
        if (step != SQLITE_ROW || !readOperation(statement, op) ||
            result.operations.size() >= 256) {
            sqlite3_finalize(statement);
            result.operations.clear();
            return result;
        }
        result.operations.push_back(std::move(op));
    }
    sqlite3_finalize(statement);
    result.status = MutationOperationRepositoryStatus::ok;
    return result;
}

MutationOperationRepositoryListResult
MutationOperationRepository::listRecentForActorBackendActionFamily(
    const std::string& actorId, const std::string& backendId,
    const std::string& actionFamily, std::size_t limit) const
{
    MutationOperationRepositoryListResult result;
    if (!safeIdentity(actorId) || !safeIdentity(backendId) ||
        !safeIdentity(actionFamily) || limit == 0 || limit > 128U) {
        result.status = MutationOperationRepositoryStatus::invalid;
        return result;
    }
    const std::string sql = std::string("SELECT ") + kColumns +
        " FROM mutation_operations WHERE actor_id=? AND backend_id=? "
        "AND action_family=? "
        "ORDER BY CASE WHEN state IN ('accepted','queued','dispatching',"
        "'executed_unverified','outcome_unknown') THEN 0 ELSE 1 END ASC,"
        "updated_at DESC,operation_id DESC LIMIT ?;";
    sqlite3_stmt* statement = nullptr;
    if (sqlite3_prepare_v2(database_.handle(), sql.c_str(), -1,
            &statement, nullptr) != SQLITE_OK ||
        !bindText(statement, 1, actorId) ||
        !bindText(statement, 2, backendId) ||
        !bindText(statement, 3, actionFamily) ||
        sqlite3_bind_int64(statement, 4,
            static_cast<sqlite3_int64>(limit)) != SQLITE_OK)
    {
        if (statement) sqlite3_finalize(statement);
        result.status = MutationOperationRepositoryStatus::storageError;
        return result;
    }
    while (true) {
        const int step = sqlite3_step(statement);
        if (step == SQLITE_DONE) break;
        MutationOperation operation;
        if (step != SQLITE_ROW || !readOperation(statement, operation)) {
            sqlite3_finalize(statement);
            result.operations.clear();
            result.status = MutationOperationRepositoryStatus::storageError;
            return result;
        }
        result.operations.push_back(std::move(operation));
    }
    sqlite3_finalize(statement);
    result.status = MutationOperationRepositoryStatus::ok;
    return result;
}

MutationOperationPayloadRepositoryResult
MutationOperationRepository::findPayloadByOperationId(
    const std::string& operationId)
{
    if (!safeIdentity(operationId))
        return payloadStatusResult(MutationOperationRepositoryStatus::invalid);
    MutationOperationPayload payload;
    bool found = false;
    if (!selectPayloadByOperationId(database_, operationId, payload, found))
        return payloadStatusResult(MutationOperationRepositoryStatus::storageError);
    return found
        ? payloadResult(MutationOperationRepositoryStatus::ok, payload)
        : payloadStatusResult(MutationOperationRepositoryStatus::notFound);
}

MutationOperationRepositoryResult MutationOperationRepository::findByIdempotencyScope(
    const std::string& actorId,
    const std::string& backendId,
    const std::string& resourceType,
    const std::string& resourceId,
    const std::string& actionFamily,
    const std::string& idempotencyKey)
{
    if (!safeIdentity(actorId) || !safeIdentity(backendId) ||
        !safeIdentity(resourceType) || !safeIdentity(resourceId) ||
        !safeIdentity(actionFamily) || !safeIdentity(idempotencyKey))
        return statusResult(MutationOperationRepositoryStatus::invalid);
    MutationOperation operation;
    bool found = false;
    if (!selectByScope(
            database_, actorId, backendId, resourceType, resourceId,
            actionFamily, idempotencyKey, operation, found))
        return statusResult(MutationOperationRepositoryStatus::storageError);
    return found
        ? operationResult(MutationOperationRepositoryStatus::ok, operation)
        : statusResult(MutationOperationRepositoryStatus::notFound);
}

MutationOperationRepositoryResult MutationOperationRepository::transition(
    const std::string& operationId,
    const std::string& expectedOperationRevision,
    MutationOperationState expectedState,
    MutationOperationState nextState,
    const std::string& resultReference,
    std::int64_t updatedAt)
{
    std::int64_t expectedRevision = 0;
    if (!safeIdentity(operationId) ||
        !parseRevision(expectedOperationRevision, expectedRevision) ||
        resultReference.size() > kMaxResultReferenceLength || updatedAt <= 0)
        return statusResult(MutationOperationRepositoryStatus::invalid);

    auto lease = database_.acquireTransactionLease();
    if (!database_.execute("BEGIN IMMEDIATE TRANSACTION;"))
        return statusResult(MutationOperationRepositoryStatus::storageError);
    auto rollback = [this]() { database_.execute("ROLLBACK;"); };

    MutationOperation current;
    bool found = false;
    if (!selectById(database_, operationId, current, found))
    {
        rollback();
        return statusResult(MutationOperationRepositoryStatus::storageError);
    }
    if (!found)
    {
        rollback();
        return statusResult(MutationOperationRepositoryStatus::notFound);
    }

    if (current.state == nextState && current.resultReference == resultReference)
    {
        rollback();
        return operationResult(
            MutationOperationRepositoryStatus::idempotentReplay, current);
    }
    if (current.operationRevision != expectedOperationRevision)
    {
        rollback();
        return operationResult(
            MutationOperationRepositoryStatus::revisionConflict, current);
    }
    if (current.state != expectedState ||
        !mutationOperationTransitionAllowed(current.state, nextState))
    {
        rollback();
        return operationResult(
            MutationOperationRepositoryStatus::stateConflict, current);
    }
    if (updatedAt < current.updatedAt ||
        expectedRevision == std::numeric_limits<std::int64_t>::max())
    {
        rollback();
        return statusResult(MutationOperationRepositoryStatus::invalid);
    }

    sqlite3_stmt* statement = nullptr;
    const char* sql =
        "UPDATE mutation_operations SET operation_revision=?,state=?,result_reference=?,updated_at=? "
        "WHERE operation_id=? AND operation_revision=?;";
    const std::int64_t nextRevision = expectedRevision + 1;
    const bool prepared =
        sqlite3_prepare_v2(database_.handle(), sql, -1, &statement, nullptr) == SQLITE_OK;
    const bool bound = prepared &&
        bindInt64(statement, 1, nextRevision) &&
        bindText(statement, 2, mutationOperationStateName(nextState)) &&
        bindText(statement, 3, resultReference) &&
        bindInt64(statement, 4, updatedAt) &&
        bindText(statement, 5, operationId) &&
        bindInt64(statement, 6, expectedRevision);
    const int step = bound ? sqlite3_step(statement) : SQLITE_ERROR;
    const int changed = step == SQLITE_DONE ? sqlite3_changes(database_.handle()) : 0;
    if (statement != nullptr) sqlite3_finalize(statement);
    if (step != SQLITE_DONE || changed != 1)
    {
        rollback();
        return operationResult(
            MutationOperationRepositoryStatus::revisionConflict, current);
    }
    if (!database_.execute("COMMIT;"))
    {
        rollback();
        return statusResult(MutationOperationRepositoryStatus::storageError);
    }

    current.operationRevision = std::to_string(nextRevision);
    current.state = nextState;
    current.resultReference = resultReference;
    current.updatedAt = updatedAt;
    return operationResult(MutationOperationRepositoryStatus::ok, current);
}

}
