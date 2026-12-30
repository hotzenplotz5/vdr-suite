#pragma once

#include "MutationOperation.h"
#include "BackendAgentCommand.h"
#include "VdrRecordingCacheRepository.h"

#include <vector>
#include <optional>
#include <atomic>
#include <mutex>
#include <map>
#include <functional>
#include <utility>

#include <cstdint>
#include <string>

class BackendAccessPolicy;
namespace vdrsuite::addons { class AddonActivationIntentRepository; }
class BackendAgentCommandRepository;
class BackendAgentRepository;
class BackendRegistryService;
class SecurityIdentityRepository;
class SecurityPermissionGrantRepository;

namespace vdrsuite::operations {
class MutationOperationRepository;
}

namespace vdrsuite::addons {

// Production Core authorization at the Agent's existing durable RECEIPT
// boundary. This reads the *same* operation, actor/grant and command stores
// used elsewhere in Suite. It never schedules jobs or executes an add-on.
class MediaImportOperationFence {
public:
    MediaImportOperationFence(
        vdrsuite::operations::MutationOperationRepository& operations,
        SecurityIdentityRepository& identities,
        SecurityPermissionGrantRepository& grants,
        BackendAgentRepository& agents,
        BackendAgentCommandRepository& commands,
        BackendRegistryService& backendRegistry,
        BackendAccessPolicy& backendAccess,
        const AddonActivationIntentRepository& activationIntents,
        std::function<std::string(const std::string&, std::int64_t)> trustedProviderCheck);

    bool check(const BackendAgentCommandAssignment& assignment,
               const BackendAgentCommandReceipt& receipt,
               std::int64_t now, std::string& reason) const;

    // Used by the existing Agent CommandRepository assignment service.
    // No synthetic receipt or extra queue is created during reservation.
    bool checkCandidate(const BackendAgentCommandAssignment& assignment,
                        std::int64_t now, std::string& reason) const;

    // A7: backend- and actor-specific live discovery. The same authoritative
    // Agent capability, Core actor/grant and audited activation gates as
    // dispatch; no manifest, stored intent or administrator role is enough.
    // Returns the exact immutable original selection only for legacy,
    // outcome-unknown imports with an authenticated, non-published result
    // and no original archive proof. Does not close or modify the old job.
    std::string historicalRetrySelection(
        const std::string& actorId, const std::string& backendId,
        const std::string& sourceId, const std::string& reference,
        std::int64_t now, const std::string& retryOperationId = {}) const;

    // True only for an uncertain import whose worker demonstrably ended and
    // whose source was later imported and confirmed. Admission uses it for
    // duplicate deletion only; the old operation is never changed.
    bool endedImportSuperseded(
        const vdrsuite::operations::MutationOperation& pending,
        const std::vector<vdrsuite::operations::MutationOperation>& history) const;

    bool effectiveMediaImportCapability(const std::string& actorId,
                                        const std::string& backendId,
                                        std::int64_t now,
                                        std::string& reason) const;

    // Read-only source directory access: actor grant and enabled backend
    // only. Never depend on Agent lease, capability, handler activation or
    // dispatch approval for showing a previously observed listing.
    bool mayBrowseSources(const std::string& actorId,
                          const std::string& backendId,
                          std::string& reason) const;

    // Advisory navigation state, independent of the current Agent lease.
    // Only expose explicit administrator disable to an authorized browser.
    bool explicitlyDisabledForBrowse(const std::string& actorId,
                                     const std::string& backendId) const;

    // Called only AFTER the existing Agent result repository durably stores
    // the result. Never equate handler exit with a verified VDR recording.
    void setOperationChanged(std::function<void(
        const std::string&, const std::string&)> publish) {
        operationChanged_ = std::move(publish);
    }

    bool applyResult(const BackendAgentCommandAssignment& assignment,
                     const BackendAgentCommandResult& result,
                     std::int64_t now, std::string& reason) const;

    // Invoked after the existing native-provider refresh successfully commits.
    // No new scheduler, readback database, or daemon-side media filesystem IO.
    // Only a fresh ready cache with one correlated native recording may
    // promote the canonical ADR-0042 operation to succeeded.
    // Closes uncertain source DELETIONS that provably removed nothing. The
    // caller passes IDs from a live, fenced Agent observation just received.
    // A content-identity scan_ ID binds path, device, inode, size and mtime,
    // so its presence after the durable result proves the exact file remains.
    // Absence proves nothing. Never replays or dispatches a command.
    std::size_t reconcileUnremovedSources(
        const std::string& backendId,
        const std::vector<std::string>& observedSourceIds,
        std::int64_t observedAt) const;

    // Versioned proof requests bound to the operation, source, archive and both Agent generations for
    // uncertain imports whose Agent saw a pre-publication failure. Rotates so
    // unprovable older operations cannot starve others.
    std::vector<std::string> unpublishedImportCandidates(
        const std::string& backendId, std::uint64_t backendGeneration) const;

    // Stored lock-stage failures of this backend; no filesystem access.
    std::size_t reconcileNotStartedImports(
        const std::string& backendId, std::int64_t now) const;

    // Accepts only tokens that still match the operation exactly, from the
    // current authenticated generation of the original Agent, after Core received the result.
    // Never replays a command or touches a file.
    std::size_t reconcileUnpublishedImports(
        const std::string& backendId, std::uint64_t backendGeneration,
        const std::vector<std::string>& provenTokens,
        std::int64_t observedAt) const;

    // True while a published import still waits for its recording readback;
    // answers at most once per minute and backend.
    bool recordingReadbackDue(const std::string& backendId,
                              std::int64_t now) const;

    std::size_t reconcileRecordingCache(
        const std::string& backendId,
        const VdrRecordingCacheStatus& cacheStatus,
        const std::vector<VdrRecording>& recordings,
        std::int64_t now) const;

private:
    // Durable result bound to this uncertain import or local encode.
    std::optional<BackendAgentCommandResult> boundImportResult(
        const vdrsuite::operations::MutationOperation& operation) const;
    bool uncertainImport(
        const vdrsuite::operations::MutationOperation& operation) const;
    // Empty when the operation is not eligible for an unpublished proof.
    std::string unpublishedProofToken(
        const vdrsuite::operations::MutationOperation& operation,
        std::uint64_t currentGeneration, std::int64_t observedAt) const;
    mutable std::atomic<std::size_t> proofRotation_{0};
    mutable std::mutex readbackMutex_;
    mutable std::map<std::string, std::int64_t> readbackNudgedAt_;

    bool checkCore(const BackendAgentCommandAssignment& assignment,
                   std::int64_t now, bool requireDispatching,
                   std::string& reason) const;
    bool actorBackendAllowed(const std::string& actorId,
                             const std::string& backendId,
                             std::int64_t now, std::string& reason) const;

    vdrsuite::operations::MutationOperationRepository& operations_;
    SecurityIdentityRepository& identities_;
    SecurityPermissionGrantRepository& grants_;
    BackendAgentRepository& agents_;
    BackendAgentCommandRepository& commands_;
    BackendRegistryService& backendRegistry_;
    BackendAccessPolicy& backendAccess_;
    const AddonActivationIntentRepository& activationIntents_;
    std::function<std::string(const std::string&, std::int64_t)> trustedProviderCheck_;
    std::function<void(const std::string&, const std::string&)> operationChanged_;
};

} // namespace vdrsuite::addons
