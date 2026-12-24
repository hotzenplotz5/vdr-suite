#include "BackendAgentMediaImportRuntime.h"
#include "AddonInstallSnapshot.h"
#include "MediaImport.h"
#include "MediaImportRecordingEvidence.h"
#include "MediaToolsImportRunLock.h"
#include <utility>
#include <algorithm>
#include <chrono>
#include <limits>
namespace vdrsuite::agent {

BackendAgentMediaImportRuntime::BackendAgentMediaImportRuntime(
    std::string trustedRoot, std::string backendId, std::string statePath,
    IBackendAgentControlPlaneTransport& transport,
    CurrentContext context, KeepAlive keepAlive,
    vdrsuite::mediatools::MediaToolExecutables executables,
    EncodingProvider encodingProvider)
    : trustedRoot_(std::move(trustedRoot)), backendId_(std::move(backendId)),
      currentContext_(std::move(context)), keepAlive_(std::move(keepAlive)),
      executables_(std::move(executables)),
      encodingProvider_(std::move(encodingProvider)), inventory_(trustedRoot_),
      authorization_(std::move(statePath), transport, currentContext_) {}

bool BackendAgentMediaImportRuntime::available()
{
    try {
        if (!currentContext_) return false;
        const auto context = currentContext_();
        if (context.backendId != backendId_ ||
            context.agentId.empty() || context.agentInstanceId.empty() ||
            context.credentialSecret.empty() ||
            context.backendGeneration == 0 ||
            !vdrsuite::addons::inspectMediaToolsInstallSnapshot(
                trustedRoot_).bytesVerified() ||
            !vdrsuite::mediatools::MediaToolsImportRunLock::tryAcquire(
                trustedRoot_,
                vdrsuite::mediatools::MediaToolsImportRunLock::Mode::sharedExecution))
            return false;
        return inventory_.hasTrustedSource(backendId_);
    } catch (...) { return false; }
}

bool BackendAgentMediaImportRuntime::verifiedInstallation(
    vdrsuite::mediatools::MediaToolsInstallationEvidence& out)
{
    out = {};
    out.diagnostic = "handler_unavailable";
    try {
        if (!currentContext_) return false;
        const auto context = currentContext_();
        if (context.backendId != backendId_ || context.agentId.empty() ||
            context.agentInstanceId.empty() || context.backendGeneration == 0 ||
            context.credentialSecret.empty()) return false;
        // Missing payload and invalid handler are different diagnostics;
        // neither path makes an installation trusted.
        const auto workerDir = std::filesystem::path(trustedRoot_) /
            "usr/libexec/vdr-suite/addons/rectools";
        const auto missing = [](const std::filesystem::path& path) {
            std::error_code ec;
            const auto status = std::filesystem::symlink_status(path, ec);
            return status.type() == std::filesystem::file_type::not_found &&
                (!ec || ec == std::errc::no_such_file_or_directory);
        };
        if (missing(workerDir / "addon.json") &&
            missing(workerDir / "vdr-suite-media-import")) {
            out.diagnostic = "addon_not_installed";
            return false;
        }
        auto lock = vdrsuite::mediatools::MediaToolsImportRunLock::tryAcquire(
            trustedRoot_,
            vdrsuite::mediatools::MediaToolsImportRunLock::Mode::sharedExecution);
        if (!lock) {
            out.diagnostic = "import_lock_unavailable";
            return false;
        }
        const auto snapshot = vdrsuite::addons::inspectMediaToolsInstallSnapshot(
            trustedRoot_);
        if (!snapshot.bytesVerified()) return false;
        using vdrsuite::addons::InstallOrigin;
        if (snapshot.origin != InstallOrigin::manual &&
            snapshot.origin != InstallOrigin::debian &&
            snapshot.origin != InstallOrigin::package) return false;
        out.origin = snapshot.origin == InstallOrigin::package ? "package" :
            snapshot.origin == InstallOrigin::manual ? "manual" : "debian";
        out.version = snapshot.approvedVersion;
        out.sha256 = snapshot.approvedSha256;
        out.diagnostic.clear();
        return true;
    } catch (...) { return false; }
}

bool BackendAgentMediaImportRuntime::listTrustedSourceIds(
    std::vector<std::string>& out)
{
    out.clear();
    // available() would scan the entire inventory before this read scans it
    // again. Preserve install/context validation and the nonempty contract.
    vdrsuite::mediatools::MediaToolsInstallationEvidence installed;
    if (!verifiedInstallation(installed)) return false;
    try {
        return inventory_.listTrustedSourceIds(backendId_, out) && !out.empty();
    } catch (...) {
        out.clear();
        return false;
    }
}

bool BackendAgentMediaImportRuntime::listTrustedSourceLabels(
    std::vector<vdrsuite::mediatools::MediaImportSourceLabel>& out)
{
    out.clear();
    // A single inventory read supplies the labels; available() needlessly
    // walked all source roots again just to test for a nonempty listing.
    vdrsuite::mediatools::MediaToolsInstallationEvidence installed;
    if (!verifiedInstallation(installed)) return false;
    try {
        return inventory_.listTrustedSourceLabels(backendId_, out) && !out.empty();
    } catch (...) {
        out.clear();
        return false;
    }
}

bool BackendAgentMediaImportRuntime::listTrustedSourceSnapshot(
    std::vector<std::string>& ids,
    std::vector<vdrsuite::mediatools::MediaImportSourceLabel>& labels,
    bool& partial)
{
    vdrsuite::mediatools::MediaImportSourcePreview ignored;
    return listTrustedSourceObservation(ids, labels, partial, {}, ignored);
}

bool BackendAgentMediaImportRuntime::listTrustedSourceObservation(
    std::vector<std::string>& ids,
    std::vector<vdrsuite::mediatools::MediaImportSourceLabel>& labels,
    bool& partial, const std::string& selectedSourceId,
    vdrsuite::mediatools::MediaImportSourcePreview& preview)
{
    return listTrustedSourceObservationCached(
        ids, labels, partial, selectedSourceId, {}, 0, preview);
}

bool BackendAgentMediaImportRuntime::listTrustedSourceObservationCached(
    std::vector<std::string>& ids,
    std::vector<vdrsuite::mediatools::MediaImportSourceLabel>& labels,
    bool& partial, const std::string& selectedSourceId,
    const std::string& codecHint, std::uint64_t durationHint,
    vdrsuite::mediatools::MediaImportSourcePreview& preview)
{
    vdrsuite::mediatools::MediaToolsInstallationEvidence installed;
    return listTrustedSourceObservationWithEvidence(
        ids, labels, partial, selectedSourceId,
        codecHint, durationHint, preview, installed);
}

std::vector<std::string> BackendAgentMediaImportRuntime::unpublishedArchiveTokens(
    const std::vector<std::string>& tokens)
{
    using namespace vdrsuite::mediatools;
    try {
        auto maintenance = MediaToolsImportRunLock::tryAcquire(
            trustedRoot_, MediaToolsImportRunLock::Mode::sharedExecution);
        if (!maintenance) return {};
        std::vector<std::string> probes, proofs;
        std::vector<ImportRequest> requests;
        std::vector<ImportPlan> expected;
        for (const auto& token : tokens) {
            std::string id, proof;
            if (!parseMediaImportArchiveProbe(token, id, proof)) continue;
            LocalMediaImportSource local;
            if (!inventory_.resolve(backendId_, id, local)) continue;
            probes.push_back(token);
            proofs.push_back(proof);
            requests.push_back({local.sourceRoot, local.videoRoot, local.sourceFile});
            ImportPlan plan;
            plan.sourceFile = local.sourceFile;
            plan.sourceDevice = local.sourceDevice;
            plan.sourceInode = local.sourceInode;
            plan.sourceBytes = local.sourceBytes;
            plan.sourceMtimeSeconds = local.sourceMtimeSeconds;
            plan.sourceMtimeNanoseconds = local.sourceMtimeNanoseconds;
            expected.push_back(std::move(plan));
        }
        const auto identities = mediaImportUnpublishedArchiveIdentities(requests, expected);
        std::vector<std::string> result;
        for (std::size_t i = 0; i < probes.size(); ++i) {
            const auto& source = expected[i];
            const auto observed = mediaImportFailureEvidence(
                mediaImportArchiveProof(identities[i]),
                mediaImportSourceEvidence(source.sourceFile, source.sourceDevice,
                    source.sourceInode, source.sourceBytes,
                    source.sourceMtimeSeconds, source.sourceMtimeNanoseconds));
            if (observed.empty() || observed != proofs[i]) continue;
            // Do not respond for a source mapping that changed while walking
            // the archive. Re-resolve only successful probes (rare).
            std::string id, proof;
            LocalMediaImportSource current;
            if (parseMediaImportArchiveProbe(probes[i], id, proof) &&
                inventory_.resolve(backendId_, id, current) &&
                mediaImportFailureEvidence(
                    mediaImportArchiveProof(mediaImportArchiveIdentity(current.videoRoot)),
                    mediaImportSourceEvidence(current.sourceFile, current.sourceDevice,
                        current.sourceInode, current.sourceBytes,
                        current.sourceMtimeSeconds, current.sourceMtimeNanoseconds)) == proof)
                result.push_back(probes[i]);
        }
        return result;
    } catch (...) {
        return {};
    }
}

bool BackendAgentMediaImportRuntime::listTrustedSourceObservationWithEvidence(
    std::vector<std::string>& ids,
    std::vector<vdrsuite::mediatools::MediaImportSourceLabel>& labels,
    bool& partial, const std::string& selectedSourceId,
    const std::string& codecHint, std::uint64_t durationHint,
    vdrsuite::mediatools::MediaImportSourcePreview& preview,
    vdrsuite::mediatools::MediaToolsInstallationEvidence& installed)
{
    using namespace vdrsuite::mediatools;
    installed = {};
    ids.clear();
    labels.clear();
    partial = true;
    preview = {};
    preview.sourceId = selectedSourceId;
    // Reuse the existing installation/context check but avoid available(),
    // whose inventory.hasTrustedSource() performs another complete scan.
    if (!verifiedInstallation(installed)) return false;
    try {
        auto lock = MediaToolsImportRunLock::tryAcquire(
            trustedRoot_, MediaToolsImportRunLock::Mode::sharedExecution);
        if (!lock) {
            // No current lock proof: do not publish earlier installation
            // evidence as ready after a concurrent maintenance transition.
            installed = {};
            installed.diagnostic = "import_lock_unavailable";
            return false;
        }
        LocalMediaImportSource selected;
        if (!inventory_.listTrustedSourceSnapshot(
                backendId_, labels, partial, selectedSourceId, &selected,
                &installed.diagnostic))
            return false;
        for (const auto& item : labels) ids.push_back(item.sourceId);
        if (!selectedSourceId.empty()) {
            if (selected.sourceFile.empty()) {
                preview.status = "unavailable";
                preview.failureCode = "inventory_missing";
            } else if (!inspectResolvedSource(
                    selectedSourceId, selected, preview, codecHint, durationHint)) {
                // Keep diagnostic failures in the existing preview protocol.
                // An empty status is rejected by the Core observation reader
                // and leaves the browser waiting for an answer.
                preview.status = "unavailable";
                if (preview.failureCode.empty())
                    preview.failureCode = "inspection_failed";
            }
        }
        return true;
    } catch (...) {
        ids.clear();
        labels.clear();
        partial = true;
        preview = {};
        preview.sourceId = selectedSourceId;
        return false;
    }
}

bool BackendAgentMediaImportRuntime::inspectTrustedSource(
    const std::string& sourceId,
    vdrsuite::mediatools::MediaImportSourcePreview& out)
{
    using namespace vdrsuite::mediatools;
    out = {};
    out.sourceId = sourceId;
    if (sourceId.size() < 16U || sourceId.size() > 64U ||
        !std::all_of(sourceId.begin(), sourceId.end(),
            [](unsigned char c) {
                return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
                    (c >= 'A' && c <= 'Z') || c == '_' || c == '-';
            })) {
        out.failureCode = "source_invalid";
        return false;
    }
    // Resolve and preview the selected source through one inventory walk.
    // The existing install/context/maintenance proof still applies.
    vdrsuite::mediatools::MediaToolsInstallationEvidence installed;
    if (!verifiedInstallation(installed)) {
        out.failureCode = "agent_unavailable";
        return false;
    }
    try {
        out.failureCode = "maintenance_busy";
        auto lock = MediaToolsImportRunLock::tryAcquire(
            trustedRoot_, MediaToolsImportRunLock::Mode::sharedExecution);
        if (!lock) return false;
        out.failureCode = "inventory_missing";
        LocalMediaImportSource local;
        if (!inventory_.resolve(backendId_, sourceId, local)) return false;
        return inspectResolvedSource(sourceId, local, out);
    } catch (...) {
        const std::string stage = out.failureCode;
        out = {};
        out.sourceId = sourceId;
        out.failureCode = stage.empty() ? "inspection_failed" : stage;
        return false;
    }
}

bool BackendAgentMediaImportRuntime::inspectResolvedSource(
    const std::string& sourceId,
    const vdrsuite::mediatools::LocalMediaImportSource& local,
    vdrsuite::mediatools::MediaImportSourcePreview& out,
    const std::string& codecHint, std::uint64_t durationHint)
{
    using namespace vdrsuite::mediatools;
    out = {};
    out.sourceId = sourceId;
    try {
        out.failureCode = "source_invalid";
        const auto plan = [&]() {
            try {
                return inspectImportPreview(
                    {local.sourceRoot, local.videoRoot, local.sourceFile});
            } catch (const std::exception& error) {
                out.failureCode = mediaImportSourceInspectionFailure(error);
                throw;
            }
        }();
        out.failureCode = "source_changed";
        if (plan.sourceDevice != local.sourceDevice ||
            plan.sourceInode != local.sourceInode ||
            plan.sourceBytes != local.sourceBytes ||
            plan.sourceMtimeSeconds != local.sourceMtimeSeconds ||
            plan.sourceMtimeNanoseconds != local.sourceMtimeNanoseconds)
            return false;
        out.failureCode = "target_invalid";
        const auto relative =
            plan.titleDirectory.lexically_relative(plan.videoRoot);
        if (relative.empty() || relative == "." ||
            relative.is_absolute() || relative.generic_string().size() > 512)
            return false;
        out.title = plan.title;
        out.targetFolder = relative.generic_string();
        out.sourceBytes = static_cast<std::uint64_t>(plan.sourceBytes);
        const auto metadata = readImportLocalMetadata(plan);
        out.nfoOutline = metadata.shortText;
        out.nfoPlot = metadata.description;
        out.nfoYear = metadata.year;
        out.nfoGenre = metadata.genre;
        const auto artwork = readImportLocalArtwork(plan);
        out.posterDataUri = artwork.posterDataUri;
        out.fanartDataUri = artwork.fanartDataUri;
        // A protected destination collision is not itself proof of a duplicate.
        if (plan.duplicateTarget) {
            out.status = confirmedMediaImportDuplicate(plan)
                ? "duplicate" : "unavailable";
            out.failureCode = out.status == "duplicate" ? "" : "target_collision";
            return true;
        }
        out.failureCode = "ffprobe_failed";
        // The hint belongs to this exact source fingerprint; only dynamic
        // capacity, destination and adjacent metadata need reinspection.
        const bool reusableCodec = sourceId.rfind("scan_", 0) == 0 &&
            !codecHint.empty();
        NativeProcessRunner probe(std::chrono::seconds(5), executables_);
        const std::string codec = reusableCodec ? codecHint
            : probeImportVideoCodec(plan, probe);
        out.failureCode = "capacity_failed";
        const auto capacity = inspectImportCapacity(plan);
        out.videoCodec = codec;
        // Duration is display-only: unsupported duration is not an import error.
        if (reusableCodec) {
            out.durationSeconds = durationHint;
        } else {
            try {
                const double seconds = probeImportDurationSeconds(plan, probe);
                if (seconds > 0.0 && seconds <= 4294967295.0)
                    out.durationSeconds = static_cast<std::uint64_t>(seconds + 0.5);
            } catch (...) {}
        }
        out.availableBytes = capacity.availableBytes;
        if (capacity.reserveBytes >
            std::numeric_limits<std::uint64_t>::max() - capacity.requiredBytes)
            return false;
        out.requiredBytes = capacity.requiredBytes + capacity.reserveBytes;
        out.videoReencodeRequired = importVideoNeedsReencode(codec);
        out.status = !capacity.writable ? "unavailable" :
            capacity.sufficient ? "ready" : "insufficient";
        out.failureCode = capacity.failureCode;
        return true;
    } catch (...) {
        // Preserve the existing stage-only result; no filesystem path is
        // added to the public preview response.
        const std::string stage = out.failureCode;
        out = {};
        out.sourceId = sourceId;
        out.failureCode = stage.empty() ? "inspection_failed" : stage;
        return false;
    }
}

bool BackendAgentMediaImportRuntime::authorize(
    const BackendAgentCommandAssignment& assignment,
    const std::string& backendId, std::uint64_t generation)
{
    currentExecution_.reset();
    executionConsumed_ = false;
    if (backendId != backendId_ || !available()) return false;
    try {
        const auto context = currentContext_();
        if (context.backendGeneration != generation ||
            context.agentId != assignment.agentId ||
            context.agentInstanceId != assignment.agentInstanceId ||
            context.backendGeneration != assignment.backendGeneration)
            return false;
        auto selected = executables_;
        if (encodingProvider_) selected.encoding = encodingProvider_();
        if (!selected.valid()) return false;
        auto pinned = std::make_unique<
            vdrsuite::mediatools::PinnedMediaImportAgentExecutor>(
                trustedRoot_, backendId_, generation,
                inventory_, authorization_, keepAlive_, std::move(selected));
        if (!pinned->authorize(assignment, backendId, generation)) return false;
        currentExecution_ = std::move(pinned);
        return true;
    } catch (...) { return false; }
}

vdrsuite::mediatools::MediaImportAgentOutcome
BackendAgentMediaImportRuntime::execute(
    const BackendAgentCommandAssignment& assignment)
{
    using Outcome = vdrsuite::mediatools::MediaImportAgentOutcome;
    if (executionConsumed_ || !currentExecution_) return Outcome::rejected;
    executionConsumed_ = true;
    try {
        // The Agent identity and backend generation may change between
        // authorize() and execute(). Reject before touching the pinned
        // executable, independently of the server receipt revalidation.
        if (!available()) return Outcome::rejected;
        const auto context = currentContext_();
        if (context.backendId != backendId_ ||
            context.backendId != assignment.backendId ||
            context.backendGeneration != assignment.backendGeneration ||
            context.agentId != assignment.agentId ||
            context.agentInstanceId != assignment.agentInstanceId ||
            context.credentialSecret.empty())
            return Outcome::rejected;
        // A changed root approval, source or effective server grant is denied
        // again inside the pinned executor immediately before fexecve.
        const auto outcome = currentExecution_->execute(assignment);
        // VDR does not reliably notice the .update marker; tell it directly.
        if (outcome == Outcome::submitted) {
            try { refreshRecordings(); } catch (...) {}
        }
        return outcome;
    } catch (...) { return Outcome::unknown; }
}

std::string BackendAgentMediaImportRuntime::takeFailureArchiveEvidence()
{
    if (!executionConsumed_ || !currentExecution_) return {};
    try { return currentExecution_->takeFailureArchiveEvidence(); }
    catch (...) { return {}; }
}

std::string BackendAgentMediaImportRuntime::takeFailureCode()
{
    if (!executionConsumed_ || !currentExecution_) return {};
    try { return currentExecution_->takeFailureCode(); }
    catch (...) { return {}; }
}

std::string BackendAgentMediaImportRuntime::takeMarkerEvidence()
{
    if (!executionConsumed_ || !currentExecution_) return {};
    try {
        return currentExecution_->takeMarkerEvidence();
    } catch (...) { return {}; }
}

std::string BackendAgentMediaImportRuntime::takeRecordingEvidence()
{
    if (!executionConsumed_ || !currentExecution_) return {};
    try {
        return currentExecution_->takeRecordingEvidence();
    } catch (...) { return {}; }
}
} // namespace vdrsuite::agent
