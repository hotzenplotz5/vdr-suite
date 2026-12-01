#pragma once

#include "BackendAgentCommand.h"
#include "SecurityIdentity.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

class BrowserLiveEventSubscription;
class AccountabilityEventRepository;
class BackendAgentRepository;
class Database;

struct BackendAgentLocalProviderOwnershipStatus
{
    bool present = false;
    bool active = false;
    vdrsuite::agent::BackendAgentLocalProviderOwnership ownership;
};

struct BackendAgentRecordingMarksModifyReconciliationCandidate
{
    BackendAgentCommandAssignment assignment;
    std::string recordingKey;
    std::string expectedMarksRevision;
    std::int64_t executorCompletedAt = 0;
};

struct BackendAgentRecordingMarksModifyVerification
{
    bool present = false;
    std::string commandId;
    std::string requestFingerprint;
    std::string operationId;
    std::string backendId;
    std::string recordingKey;
    std::string expectedMarksRevision;
    std::string canonicalMarksRevision;
    std::int64_t verifiedAt = 0;
};

struct BackendAgentRecordingCutReconciliationCandidate
{
    BackendAgentCommandAssignment assignment;
    std::string recordingKey;
    std::string expectedMarksRevision;
    std::string editedRecordingKey;
    std::int64_t executorCompletedAt = 0;
};

struct BackendAgentRecordingCutVerification
{
    bool present = false;
    std::string commandId;
    std::string requestFingerprint;
    std::string operationId;
    std::string backendId;
    std::string recordingKey;
    std::string expectedMarksRevision;
    std::string editedRecordingKey;
    std::int64_t verifiedAt = 0;
};

class BackendAgentCommandRepository
{
public:
    explicit BackendAgentCommandRepository(Database& database);
    bool ensureSchema();
    std::shared_ptr<BrowserLiveEventSubscription> subscribeCommandHints(
        const BackendAgentCommandPollRequest& request, const std::string& agentId);
    bool insertAssignment(
        const BackendAgentCommandAssignment& assignment,
        const vdrsuite::agent::BackendAgentLocalProviderSelection* selection = nullptr);
    bool ensureNativeTimerDeleteAssignmentSchema();
    bool ensureNativeTimerModifyAssignmentSchema();
    bool ensureRecordingMarksModifyAssignmentSchema();
    bool ensureRecordingCutAssignmentSchema();
    bool ensureMediaImportAssignmentSchema();
    bool ensureMediaShrinkAssignmentSchema();
    bool ensureRecordingMarksModifyReconciliationSchema();
    bool ensureRecordingCutReconciliationSchema();
    std::optional<BackendAgentCommandAssignment> findAssignment(
        const std::string& commandId) const;
    std::optional<BackendAgentCommandResult> resultForCommand(
        const std::string& commandId) const;
    std::optional<BackendAgentCommandAssignment> findAssignmentForOperation(
        const std::string& backendId,
        const std::string& operationId,
        const std::string& commandType) const;
    std::optional<vdrsuite::agent::BackendAgentLocalProviderSelection>
    localProviderSelectionForCommand(const std::string& commandId) const;
    std::vector<BackendAgentRecordingMarksModifyReconciliationCandidate>
    recordingMarksModifyReconciliationCandidates(
        const std::string& backendId = {}, bool* querySucceeded = nullptr) const;
    BackendAgentRecordingMarksModifyVerification
    recordingMarksModifyVerificationForOperation(
        const std::string& backendId,
        const std::string& operationId) const;
    bool recordingMarksModifyRejectedForOperation(
        const std::string& backendId,
        const std::string& operationId,
        const std::string& commandId,
        const std::string& requestFingerprint) const;
    bool verifyRecordingMarksModifyReadback(
        const std::string& commandId,
        const std::string& requestFingerprint,
        const std::string& recordingKey,
        const std::string& expectedMarksRevision,
        const std::string& canonicalMarksRevision,
        std::int64_t observedAt,
        BackendAgentRecordingMarksModifyVerification& verification,
        std::string& reasonCode);
    std::vector<BackendAgentRecordingCutReconciliationCandidate>
    recordingCutReconciliationCandidates(
        const std::string& backendId = {}, bool* querySucceeded = nullptr) const;
    BackendAgentRecordingCutVerification recordingCutVerificationForOperation(
        const std::string& backendId,
        const std::string& operationId) const;
    bool verifyRecordingCutResult(
        const std::string& commandId,
        const std::string& requestFingerprint,
        const std::string& recordingKey,
        const std::string& expectedMarksRevision,
        const std::string& editedRecordingKey,
        std::int64_t observedAt,
        BackendAgentRecordingCutVerification& verification,
        std::string& reasonCode);
    bool hasCapability(
        const std::string& backendId,
        const std::string& agentId,
        const std::string& agentInstanceId,
        std::uint64_t backendGeneration,
        const std::string& commandType) const;
    std::optional<vdrsuite::agent::BackendAgentLocalProviderSelection>
    selectLocalProvider(
        const std::string& backendId,
        const std::string& agentId,
        const std::string& agentInstanceId,
        std::uint64_t backendGeneration,
        const std::string& authorityDomain,
        const std::string& requiredCapability,
        std::string& reasonCode) const;
    bool localProviderSelectionCurrent(
        const std::string& commandId,
        std::string& reasonCode) const;
    bool setLocalProviderOwnership(
        const std::string& backendId,
        const std::string& authorityDomain,
        const std::string& providerId,
        const std::string& providerKind,
        const std::vector<std::string>& allowedCapabilities,
        std::int64_t updatedAt,
        vdrsuite::agent::BackendAgentLocalProviderOwnership& ownership,
        std::string& reasonCode);
    bool clearLocalProviderOwnership(
        const std::string& backendId,
        const std::string& authorityDomain,
        std::int64_t updatedAt,
        std::string& reasonCode);
    BackendAgentLocalProviderOwnershipStatus localProviderOwnershipStatus(
        const std::string& backendId,
        const std::string& authorityDomain) const;
    BackendAgentCommandPollResult poll(
        const BackendAgentCommandPollRequest& request,
        const std::string& agentId,
        std::int64_t now);
    BackendAgentCommandReceiptResult acceptReceipt(
        const BackendAgentCommandReceipt& receipt);
    BackendAgentCommandResultAck acceptResult(
        const BackendAgentCommandResult& result);
    bool requestReplay(const std::string& backendId, const std::string& commandId);
    bool armFault(const std::string& backendId, const std::string& kind);
    bool consumeFault(const std::string& backendId, const std::string& kind);
    BackendAgentCommandSummary summaryForBackend(const std::string& backendId) const;
private:
    struct CommandHintSubscriber {
        BackendAgentCommandPollRequest scope;
        std::string agentId;
        std::weak_ptr<BrowserLiveEventSubscription> stream;
    };
    void publishCommandHint(const BackendAgentCommandAssignment&) noexcept;
    std::mutex commandHintMutex_;
    std::vector<CommandHintSubscriber> commandHintSubscribers_;
    Database& database_;
};

class BackendAgentCommandDeliveryService
{
public:
    BackendAgentCommandDeliveryService(
        BackendAgentCommandRepository& commandRepository,
        BackendAgentRepository& agentRepository,
        AccountabilityEventRepository& accountabilityRepository,
        BackendAgentCommandRepository* pollRepository = nullptr);

    std::shared_ptr<BrowserLiveEventSubscription> subscribeCommandHints(
        const RequestSecurityContext& context,
        const BackendAgentCommandPollRequest& request,
        std::int64_t now, std::string& reason);
    BackendAgentCommandPollResult poll(
        const RequestSecurityContext& context,
        const BackendAgentCommandPollRequest& request,
        std::int64_t now);
    BackendAgentCommandReceiptResult receipt(
        const RequestSecurityContext& context,
        const BackendAgentCommandReceipt& receipt,
        std::int64_t now);
    using ReceiptFenceCheck = std::function<bool(
        const BackendAgentCommandReceipt&, std::string&)>;

    void setReceiptFenceCheck(ReceiptFenceCheck check);

    // Authenticated Agent receipts for an add-on may not authorize execution
    // unless the Core operation/grant authority explicitly accepts the exact
    // reserved command and backend/claim fence. Default is DENY.
    using MediaImportReceiptFenceCheck = std::function<bool(
        const BackendAgentCommandAssignment&,
        const BackendAgentCommandReceipt&, std::string&)>;
    void setMediaImportReceiptFenceCheck(MediaImportReceiptFenceCheck check);
    using MediaImportResultApply = std::function<bool(
        const BackendAgentCommandAssignment&,
        const BackendAgentCommandResult&, std::string&)>;
    void setMediaImportResultApply(MediaImportResultApply apply);
    // A committed readback-command result updates the existing Public-v1
    // sourceCleanup projection. Emit only a hint after durable persistence.
    using MediaImportCleanupPublished =
        std::function<void(const std::string& operationId)>;
    void setMediaImportCleanupPublished(MediaImportCleanupPublished publish);
    using RecordingEditingResultPublished = std::function<void(const BackendAgentCommandAssignment&)>;
    void setRecordingEditingResultPublished(RecordingEditingResultPublished publish);

    // Stage and publish require distinct canonical Core authority checks.
    // The shipped daemon registers none: missing handlers deny every HEVC
    // command receipt/result even when a test executor is injected.
    using MediaShrinkReceiptFenceCheck = std::function<bool(
        const BackendAgentCommandAssignment&,
        const BackendAgentCommandReceipt&, std::string&)>;
    void setMediaShrinkReceiptFenceCheck(MediaShrinkReceiptFenceCheck check);
    using MediaShrinkResultApply = std::function<bool(
        const BackendAgentCommandAssignment&,
        const BackendAgentCommandResult&, std::string&)>;
    void setMediaShrinkResultApply(MediaShrinkResultApply apply);

    BackendAgentCommandResultAck result(
        const RequestSecurityContext& context,
        const BackendAgentCommandResult& result,
        std::int64_t now);

    std::optional<BackendAgentCommandAssignment> assignProbe(
        const RequestSecurityContext& context,
        const std::string& backendId,
        std::int64_t now,
        std::int64_t deadline,
        std::string& reasonCode);
    std::optional<BackendAgentCommandAssignment> assignNativeProbe(
        const RequestSecurityContext& context,
        const std::string& backendId,
        std::int64_t now,
        std::int64_t deadline,
        std::string& reasonCode);
    bool requestReplay(
        const RequestSecurityContext& context,
        const std::string& backendId,
        const std::string& commandId,
        std::int64_t now,
        std::string& reasonCode);
    bool armFault(
        const RequestSecurityContext& context,
        const std::string& backendId,
        const std::string& kind,
        std::int64_t now,
        std::string& reasonCode);
    BackendAgentCommandSummary summaryForBackend(const std::string& backendId) const;

private:
    bool agentContextMatches(
        const RequestSecurityContext& context,
        const std::string& backendId,
        const std::string& agentId,
        const std::string& agentInstanceId,
        std::uint64_t backendGeneration,
        bool requireLease,
        std::int64_t now,
        std::string& reasonCode) const;
    bool appendEvent(
        const RequestSecurityContext& context,
        const std::string& eventType,
        const std::string& backendId,
        const std::string& operationId,
        const std::string& action,
        const std::string& decision,
        const std::string& reasonCode,
        const std::string& outcome,
        std::int64_t now) const;

    BackendAgentCommandRepository& commandRepository_;
    BackendAgentCommandRepository* pollRepository_;
    BackendAgentRepository& agentRepository_;
    AccountabilityEventRepository& accountabilityRepository_;
    ReceiptFenceCheck receiptFenceCheck_;
    MediaImportReceiptFenceCheck mediaImportReceiptFenceCheck_;
    MediaImportResultApply mediaImportResultApply_;
    MediaImportCleanupPublished mediaImportCleanupPublished_;
    RecordingEditingResultPublished recordingEditingResultPublished_;
    MediaShrinkReceiptFenceCheck mediaShrinkReceiptFenceCheck_;
    MediaShrinkResultApply mediaShrinkResultApply_;
};
