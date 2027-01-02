#include "PinnedMediaImportAgentExecutor.h"

#include "AddonRootApproval.h"
#include "AddonInstalledManifest.h"
#include "MediaImportRecordingEvidence.h"
#include "MediaToolsImportRunLock.h"
#include "MediaImportDecisionMarker.h"
#include "MediaImport.h"

#include <openssl/rand.h>
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <fcntl.h>
#include <cstring>
#include <cstdio>
#include <iomanip>
#include <sstream>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

namespace vdrsuite::mediatools {
namespace {
// Bounded view of the Worker's stderr. Only fixed stage names and fixed
// keywords ever leave this class; raw text is never journalled or persisted.
struct WorkerStderr {
    std::string tail;
    const char* stage = "unknown";
    bool started = false;
    bool publishing = false;

    void drain(int fd) {
        char bytes[1024];
        // Bounded per call so a chatty child cannot starve supervision.
        for (int round = 0; round < 256; ++round) {
            const ssize_t count = ::read(fd, bytes, sizeof bytes);
            if (count < 0 && errno == EINTR) continue;
            if (count <= 0) break;
            tail.append(bytes, static_cast<std::size_t>(count));
            for (const char* name : {"start", "copy", "probe", "remux",
                     "verify", "subtitles", "index", "publish"}) {
                const std::string marker =
                    std::string("MEDIA_IMPORT_STAGE=") + name + "\n";
                const auto at = tail.find(marker);
                if (at == std::string::npos) continue;
                stage = name;
                if (std::string(name) == "start") started = true;
                if (std::string(name) == "publish") publishing = true;
                tail.erase(at, marker.size());
            }
            if (tail.size() > 8192) tail.erase(0, tail.size() - 8192);
        }
    }

    const char* detail() const {
        for (const char* value : {"lock_present_denied", "lock_missing_create_denied",
                                  "lock_not_regular", "lock_lookup_failed"}) {
            if (tail.find(std::string("MEDIA_IMPORT_LOCK_DETAIL=") + value + "\n")
                != std::string::npos) return value;
        }
        static constexpr const char* known[][2] = {
            {"No space left", "no_space"},
            {"Permission denied", "permission_denied"},
            {"Read-only file system", "read_only"},
            {"Input/output error", "io_error"},
            {"Unsupported channel layout", "audio_channel_layout"},
            {"Error while opening encoder", "encoder_open_failed"},
            {"Could not write header", "mux_header_failed"},
            {"Invalid data found", "invalid_data"}};
        for (const auto& entry : known)
            if (tail.find(entry[0]) != std::string::npos) return entry[1];
        return "none";
    }
};

} // namespace

namespace {
std::int64_t unixNow()
{
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

const char* cleanupErrorName(int error)
{
    switch (error) {
    case 0: return "none";
    case EACCES: return "EACCES";
    case EPERM: return "EPERM";
    case EROFS: return "EROFS";
    case EIO: return "EIO";
    case ENOENT: return "ENOENT";
    case EAGAIN: return "EAGAIN";
    case EBUSY: return "EBUSY";
    case ENOSPC: return "ENOSPC";
    case EINVAL: return "EINVAL";
    case ELOOP: return "ELOOP";
    case ENOTDIR: return "ENOTDIR";
    default: return "other";
    }
}

// One-line, bounded, path-free diagnostics in the EXISTING backend-agent
// journal. No new authority, gate, retry, persistence or network request.
// Every reason is a fixed literal; never print file paths or HTTP secrets.
void logDuplicateDelete(const BackendAgentCommandAssignment& assignment,
                        const char* stage, const char* reason,
                        const MediaImportCleanupDiagnostic& detail = {"not_started", 0, false})
{
    if (!backendAgentCommandValidAssignment(assignment)) return;
    std::fprintf(stderr,
        "MEDIA_IMPORT_DELETE_DIAG operation=%s backend=%s stage=%s result=%s"
        " step=%s error=%s errno=%d unlinked=%s\n",
        assignment.operationId.c_str(), assignment.backendId.c_str(),
        stage, reason, detail.step, cleanupErrorName(detail.error), detail.error,
        detail.unlinked ? "yes" : "no");
}

bool safePath(const std::filesystem::path& path)
{
    if (!path.is_absolute() || path.empty() ||
        path.string().size() > 4096 ||
        path.string().find('\0') != std::string::npos)
        return false;
    for (const auto& part : path)
        if (part == "." || part == "..") return false;
    return true;
}

// The handler runs through the reviewed pinned descriptor. Its stdout is
// observed only to correlate a freshly promoted .rec with Suite's readback;
// neither exit 0 nor stdout alone verifies a recording.
std::string parseCommittedRecording(
    const std::string& stdoutText, const LocalMediaImportSource& source)
{
    const std::string marker = "RECORDING=";
    const auto pos = stdoutText.find(marker);
    if (pos == std::string::npos ||
        (pos != 0 && stdoutText[pos - 1] != '\n') ||
        stdoutText.find(marker, pos + marker.size()) != std::string::npos ||
        stdoutText.find("IMPORT_STATUS=COMMITTED\n") == std::string::npos)
        return {};
    const auto last = stdoutText.find('\n', pos);
    if (last == std::string::npos) return {};
    const std::string field =
        stdoutText.substr(pos + marker.size(),
                          last - (pos + marker.size()));
    std::string destination = field;
    // C++17 ostream << std::filesystem::path uses std::quoted. Accept that
    // precise format (including escaped quotation marks), never strip
    // delimiters loosely or reinterpret an untrusted arbitrary pathname.
    if (!field.empty() && field.front() == '"')
    {
        std::istringstream input(field);
        if (!(input >> std::quoted(destination)) ||
            input.peek() != std::char_traits<char>::eof())
            return {};
    }
    const std::filesystem::path path(destination);
    if (!safePath(path) || path.lexically_normal() != path ||
        path.extension() != ".rec")
        return {};
    const auto relative = path.lexically_relative(source.videoRoot);
    if (relative.empty() || relative == "." || relative.is_absolute())
        return {};
    for (const auto& component : relative)
        if (component == "." || component == "..") return {};
    return recordingPathEvidence(destination);
}

MediaImportAgentOutcome runPinned(
    int fd, const LocalMediaImportSource& source, std::int64_t deadline,
    MediaToolsImportRunLock& runLock, std::string& recordingEvidence,
    bool approveVideoReencode, const std::string& frozenMetadata,
    const MediaToolExecutables& executables,
    const std::function<void()>& keepAlive, std::string& failureCode,
    const BackendAgentCommandAssignment& assignment,
    std::string& failureArchiveEvidence)
{
    recordingEvidence.clear();
    failureCode.clear();
    failureArchiveEvidence.clear();
    if (fd < 0 || !executables.valid() || !safePath(source.sourceRoot) ||
        !safePath(source.videoRoot) || !safePath(source.sourceFile))
        return MediaImportAgentOutcome::rejected;
    const auto now = unixNow();
    if (deadline <= now || deadline > now + 24 * 3600)
        return MediaImportAgentOutcome::rejected;

    std::string executable = "vdr-suite-media-import";
    const bool historical = !mediaImportHistoricalReference(assignment.payload).empty();
    std::string action = historical ? "import-historical-retry" : "import";
    std::string sourceRoot = source.sourceRoot.string();
    std::string videoRoot = source.videoRoot.string();
    std::string sourceFile = source.sourceFile.string();
    std::string confirmation = "--confirm-writes";
    std::string encodingApproval = "--approve-video-reencode";
    std::string metadataArgument = "--metadata=" + frozenMetadata;
    std::vector<char*> argv = {
        executable.data(), action.data(), sourceRoot.data(), videoRoot.data(),
        sourceFile.data(), confirmation.data()
    };
    if (approveVideoReencode) argv.push_back(encodingApproval.data());
    if (!frozenMetadata.empty()) argv.push_back(metadataArgument.data());
    argv.push_back(nullptr);
    char environmentPath[] = "PATH=/usr/bin:/bin";
    char environmentLocale[] = "LC_ALL=C";
    // fexecve receives an explicit environment: only paths parsed from the
    // protected Agent configuration reach the verified pinned handler.
    std::string ffmpegEnv = "VDR_SUITE_MEDIA_FFMPEG=" + executables.ffmpeg;
    std::string ffprobeEnv = "VDR_SUITE_MEDIA_FFPROBE=" + executables.ffprobe;
    std::string vdrEnv = "VDR_SUITE_MEDIA_VDR=" + executables.vdr;
    // Exact, already validated Agent configuration is frozen in this one
    // pinned child. Config edits cannot alter its running FFmpeg arguments.
    std::string h264Crf = "VDR_SUITE_MEDIA_IMPORT_H264_CRF=" +
        std::to_string(executables.encoding.importH264Crf);
    std::string h264Preset = "VDR_SUITE_MEDIA_IMPORT_H264_PRESET=" +
        executables.encoding.importH264Preset;
    std::string h265Crf = "VDR_SUITE_MEDIA_SHRINK_H265_CRF=" +
        std::to_string(executables.encoding.shrinkH265Crf);
    std::string h265Preset = "VDR_SUITE_MEDIA_SHRINK_H265_PRESET=" +
        executables.encoding.shrinkH265Preset;
    std::string vaapiDevice = "VDR_SUITE_MEDIA_VAAPI_RENDER_DEVICE=" +
        executables.encoding.vaapiRenderDevice;
    const auto archiveIdentity = mediaImportArchiveIdentity(source.videoRoot);
    unsigned char random[16]{};
    const std::string nonce = RAND_bytes(random, sizeof random) == 1
        ? mediaImportProofDigest(std::string(reinterpret_cast<const char*>(random),
                                            sizeof random)) : std::string{};
    std::string proofEnv = "VDR_SUITE_MEDIA_IMPORT_PROOF_NONCE=" + nonce;
    const auto sourceIdentity = mediaImportSourceSnapshotIdentity(
        source.sourceDevice, source.sourceInode, source.sourceBytes,
        source.sourceMtimeSeconds, source.sourceMtimeNanoseconds);
    if (historical && (archiveIdentity.empty() || sourceIdentity.empty() || nonce.empty()))
        return MediaImportAgentOutcome::rejected;
    std::string expectedArchive = "VDR_SUITE_MEDIA_IMPORT_EXPECTED_ARCHIVE=" + archiveIdentity;
    std::string expectedSource = "VDR_SUITE_MEDIA_IMPORT_EXPECTED_SOURCE=" + sourceIdentity;
    char* const environment[] = {
        environmentPath, environmentLocale, ffmpegEnv.data(),
        ffprobeEnv.data(), vdrEnv.data(), h264Crf.data(), h264Preset.data(),
        h265Crf.data(), h265Preset.data(), vaapiDevice.data(), proofEnv.data(),
        expectedArchive.data(), expectedSource.data(), nullptr
    };

    int capture[2] = {-1, -1};
    if (::pipe(capture) != 0) {
        failureCode = "worker_launch_failed";
        return MediaImportAgentOutcome::unknown;
    }
    (void)::fcntl(capture[0], F_SETFD, FD_CLOEXEC);
    (void)::fcntl(capture[1], F_SETFD, FD_CLOEXEC);
    int diagnostics[2] = {-1, -1};
    if (::pipe(diagnostics) != 0) {
        ::close(capture[0]);
        ::close(capture[1]);
        failureCode = "worker_launch_failed";
        return MediaImportAgentOutcome::unknown;
    }
    (void)::fcntl(diagnostics[0], F_SETFD, FD_CLOEXEC);
    (void)::fcntl(diagnostics[1], F_SETFD, FD_CLOEXEC);
    if (::fcntl(capture[0], F_SETFL, O_NONBLOCK) != 0 ||
        ::fcntl(diagnostics[0], F_SETFL, O_NONBLOCK) != 0)
    {
        ::close(capture[0]);
        ::close(capture[1]);
        ::close(diagnostics[0]);
        ::close(diagnostics[1]);
        failureCode = "worker_launch_failed";
        return MediaImportAgentOutcome::unknown;
    }
    const pid_t pid = ::fork();
    if (pid < 0)
    {
        ::close(capture[0]);
        ::close(capture[1]);
        ::close(diagnostics[0]);
        ::close(diagnostics[1]);
        failureCode = "worker_launch_failed";
        return MediaImportAgentOutcome::unknown;
    }
    if (pid == 0)
    {
        ::close(capture[0]);
        // This shared kernel lock must live for the *handler* lifetime,
        // including ffmpeg descendants if the Agent parent crashes.
        if (!runLock.inheritInExecChild() || ::setsid() < 0) ::_exit(127);
        if (::dup2(capture[1], STDOUT_FILENO) < 0 ||
            ::dup2(diagnostics[1], STDERR_FILENO) < 0)
            ::_exit(127);
        ::close(capture[1]);
        ::close(diagnostics[0]);
        ::close(diagnostics[1]);
        ::fexecve(fd, argv.data(), environment);
        ::_exit(127);
    }
    ::close(capture[1]);
    ::close(diagnostics[1]);
    WorkerStderr errors;
    std::string output;
    bool overflow = false;
    const auto drain = [&]() {
        errors.drain(diagnostics[0]);
        char bytes[1024];
        while (true)
        {
            const ssize_t count = ::read(capture[0], bytes, sizeof bytes);
            if (count > 0)
            {
                if (output.size() + static_cast<std::size_t>(count) <= 8192)
                    output.append(bytes, static_cast<std::size_t>(count));
                else
                    overflow = true;
                continue;
            }
            if (count < 0 && errno == EINTR) continue;
            break;
        }
    };

    // Do not invent a second six-hundred-second limit in the worker.
    const auto until = std::chrono::steady_clock::now() +
        std::chrono::seconds(deadline - now);
    auto nextKeepAlive = std::chrono::steady_clock::now() +
        std::chrono::seconds(10);
    int status = 0;
    while (std::chrono::steady_clock::now() < until)
    {
        // A direct import can also run for hours. Keep its Agent transport
        // lease alive just like an approved local encoder; lease failure must
        // never terminate the already running pinned worker.
        if (keepAlive &&
            std::chrono::steady_clock::now() >= nextKeepAlive) {
            try { keepAlive(); } catch (...) {} // Do not terminate FFmpeg on transient lease failures.
            nextKeepAlive = std::chrono::steady_clock::now() +
                std::chrono::seconds(10);
        }
        drain();
        const pid_t waited = ::waitpid(pid, &status, WNOHANG);
        if (waited == pid)
        {
            drain();
            ::close(capture[0]);
            ::close(diagnostics[0]);
            if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
                failureCode = WIFSIGNALED(status)
                    ? "worker_signaled" :
                    WIFEXITED(status) && WEXITSTATUS(status) == 71
                        ? "ffmpeg_timeout" :
                    WIFEXITED(status) && WEXITSTATUS(status) == 72
                        ? "ffmpeg_failed" :
                    WIFEXITED(status) && WEXITSTATUS(status) == 73
                        ? "vdr_index_failed" :
                    WIFEXITED(status) && WEXITSTATUS(status) == 74
                        ? "vdr_incompatible_video_profile" :
                    WIFEXITED(status) && WEXITSTATUS(status) == 75
                        ? "invalid_media_encoding_settings" :
                    WIFEXITED(status) && WEXITSTATUS(status) == 120
                        ? "pre_publication_failed" :
                    // The rename itself failed without a definitive errno.
                    WIFEXITED(status) && WEXITSTATUS(status) == 81
                        ? "publication_uncertain" : "worker_failed";
                const int exitStatus = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
                // The worker already has a fixed, path-free exit vocabulary.
                // Keep it instead of collapsing e.g. index/permission errors
                // to worker_failed. Outcome and proof remain independent.
                if (exitStatus != 81 && !historicalImportPreflightExitCode(exitStatus))
                    if (const char* reason = importWorkerDiagnosticReason(exitStatus))
                        failureCode = reason;
                // Only a nonce-bound assertion by the pinned Worker on its
                // normal pre-promotion exception is evidence. Raw stderr and
                // an old Worker's numeric exit code alone are not.
                const std::string proofLine = "MEDIA_IMPORT_PREPUBLICATION=" +
                    nonce + ":" + archiveIdentity + "\n";
                if (WIFEXITED(status) && exitStatus != 81 && !overflow &&
                    !nonce.empty() && !archiveIdentity.empty() &&
                    output.size() >= proofLine.size() &&
                    output.compare(output.size() - proofLine.size(),
                                   proofLine.size(), proofLine) == 0 &&
                    archiveIdentity == mediaImportArchiveIdentity(source.videoRoot)) {
                    failureArchiveEvidence = mediaImportFailureEvidence(
                        mediaImportArchiveProof(archiveIdentity),
                        mediaImportSourceEvidence(source.sourceFile, source.sourceDevice,
                            source.sourceInode, source.sourceBytes,
                            source.sourceMtimeSeconds, source.sourceMtimeNanoseconds));
                    if (failureCode == "worker_failed")
                        failureCode = "pre_publication_failed";
                }
                // Refusal applies only to this new attempt. The pinned
                // worker's nonce-bound preflight assertion is phase evidence,
                // independent of the unverifiable historical archive.
                const std::string refusalLine = "MEDIA_IMPORT_HISTORICAL_REFUSED=" +
                    nonce + ":" + std::to_string(exitStatus) + "\n";
                const bool refused = historical && historicalImportPreflightExitCode(exitStatus) &&
                    !nonce.empty() && !overflow && output.size() >= refusalLine.size() &&
                    output.compare(output.size() - refusalLine.size(), refusalLine.size(), refusalLine) == 0;
                if (refused) {
                    failureCode = importWorkerDiagnosticReason(exitStatus);
                    failureArchiveEvidence.clear();
                }
                int diagnosticExit = exitStatus;
                if (exitStatus == 81 && !nonce.empty() && !overflow) {
                    for (int code = 71; code <= 119; ++code) {
                        const std::string line = "MEDIA_IMPORT_POSTPUBLICATION=" +
                            nonce + ":" + std::to_string(code) + "\n";
                        if (output.size() >= line.size() &&
                            output.compare(output.size() - line.size(), line.size(), line) == 0) {
                            diagnosticExit = code;
                            break;
                        }
                    }
                }
                const char* diagnostic = importWorkerDiagnosticReason(diagnosticExit);
                // Only a nonce-bound post-publication receipt can refine 81.
                // No archive failure evidence is generated for this phase.
                if (exitStatus == 81 && diagnosticExit != 81 && diagnostic)
                    failureCode = diagnostic;
                if (backendAgentCommandValidAssignment(assignment)) {
                    std::fprintf(stderr,
                        "MEDIA_IMPORT_WORKER_DIAG operation=%s backend=%s exit=%d reason=%s stage=%s detail=%s diagnostic_exit=%d\n",
                        assignment.operationId.c_str(), assignment.backendId.c_str(),
                        exitStatus, diagnostic ? diagnostic : failureCode.c_str(),
                        errors.stage, errors.detail(), diagnosticExit);
                }
                return refused ? MediaImportAgentOutcome::rejected : MediaImportAgentOutcome::unknown;
            }
            if (!overflow)
                recordingEvidence = parseCommittedRecording(output, source);
            // No evidence -> still unverified, never a false success.
            return MediaImportAgentOutcome::submitted;
        }
        if (waited < 0)
        {
            ::close(capture[0]);
            ::close(diagnostics[0]);
            failureCode = "worker_interrupted";
            return MediaImportAgentOutcome::unknown;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    ::kill(-pid, SIGKILL);
    ::kill(pid, SIGKILL);
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    ::close(capture[0]);
    ::close(diagnostics[0]);
    failureCode = "worker_time_limit";
    return MediaImportAgentOutcome::unknown;
}
} // namespace

PinnedMediaImportAgentExecutor::PinnedMediaImportAgentExecutor(
    std::string approvalRoot, std::string backendId,
    std::uint64_t backendGeneration, ILocalMediaImportInventory& inventory,
    ILocalMediaImportAuthorization& authorization,
    std::function<void()> keepAlive, MediaToolExecutables executables)
    : root_(std::move(approvalRoot)),
      backendId_(std::move(backendId)),
      generation_(backendGeneration),
      inventory_(inventory),
      authorization_(authorization), keepAlive_(std::move(keepAlive)),
      executables_(std::move(executables))
{
}

bool PinnedMediaImportAgentExecutor::available()
{
    // This read never authorizes execution. A fresh pinned read at authorize()
    // and a root-owned approval recheck at execute() are still required.
    return !backendId_.empty() && generation_ != 0 &&
        vdrsuite::addons::inspectMediaToolsInstallSnapshot(root_).bytesVerified() &&
        MediaToolsImportRunLock::tryAcquire(
            root_, MediaToolsImportRunLock::Mode::sharedExecution).has_value();
}

bool PinnedMediaImportAgentExecutor::authorize(
    const BackendAgentCommandAssignment& assignment,
    const std::string& backendId, std::uint64_t generation)
{
    pinned_.reset();
    recordingEvidence_.clear();
    pendingCommandId_.clear();
    pendingFingerprint_.clear();
    pendingSource_ = {};
    pendingSourceValid_ = false;
    pendingDecision_ = MediaImportDecision::import;
    markerEvidence_.clear();
    failureCode_.clear();
    failureArchiveEvidence_.clear();
    std::string sourceId;
    MediaImportDecision decision = MediaImportDecision::import;
    if (backendId != backendId_ || generation != generation_ ||
        assignment.backendId != backendId_ ||
        assignment.backendGeneration != generation_ ||
        assignment.deadline <= unixNow() ||
        assignment.verificationPolicy != "reconciliation_required" ||
        assignment.commandType != kMediaImportCommandType ||
        !backendAgentCommandValidAssignment(assignment) ||
        !parseMediaImportSelection(
            assignment.payload, sourceId, decision) ||
        assignment.payloadVersion !=
            mediaImportSelectionVersion(decision, assignment.payload) ||
        !authorization_.granted(assignment))
        return false;

    // Never accept source/path from the assignment. Verify an inventory key.
    LocalMediaImportSource local;
    if (!inventory_.resolve(backendId_, sourceId, local) ||
        !safePath(local.sourceRoot) ||
        !safePath(local.videoRoot) ||
        !safePath(local.sourceFile))
        return false;

    auto snapshot = std::make_unique<vdrsuite::addons::MediaToolsInstallSnapshot>(
        vdrsuite::addons::inspectMediaToolsInstallSnapshot(root_));
    if (!snapshot->bytesVerified()) return false;
    pinned_ = std::move(snapshot);
    pendingCommandId_ = assignment.commandId;
    pendingFingerprint_ = assignment.requestFingerprint;
    pendingSource_ = local;
    pendingSourceValid_ = true;
    pendingDecision_ = decision;
    return true;
}

MediaImportAgentOutcome PinnedMediaImportAgentExecutor::execute(
    const BackendAgentCommandAssignment& assignment)
{
    // One-shot permit: even direct repeated calls never run the same handler.
    auto snapshot = std::move(pinned_);
    const auto approvedSource = std::move(pendingSource_);
    const MediaImportDecision approvedDecision = pendingDecision_;
    const bool matching = pendingSourceValid_ &&
        snapshot && snapshot->bytesVerified() &&
        assignment.commandId == pendingCommandId_ &&
        assignment.requestFingerprint == pendingFingerprint_ &&
        assignment.backendId == backendId_ &&
        assignment.backendGeneration == generation_ &&
        assignment.deadline > unixNow();
    pendingCommandId_.clear();
    pendingFingerprint_.clear();
    pendingSource_ = {};
    pendingSourceValid_ = false;
    pendingDecision_ = MediaImportDecision::import;
    markerEvidence_.clear();
    failureCode_.clear();
    failureArchiveEvidence_.clear();
    if (!matching) {
        if (approvedDecision == MediaImportDecision::deleteDuplicate)
            logDuplicateDelete(assignment, "authorization", "pinned_request_mismatch");
        return MediaImportAgentOutcome::rejected;
    }
    // Grab the kernel lock BEFORE rechecking installed approval, metadata,
    // and source identity. An exclusive maintainer cannot replace anything
    // until this handler and its descendants have stopped.
    auto runLock = MediaToolsImportRunLock::tryAcquire(
        root_, MediaToolsImportRunLock::Mode::sharedExecution);
    if (!runLock) {
        if (approvedDecision == MediaImportDecision::deleteDuplicate)
            logDuplicateDelete(assignment, "authorization", "maintenance_lock_unavailable");
        return MediaImportAgentOutcome::rejected;
    }
    const auto approval = vdrsuite::addons::readRootMediaToolsApproval(root_);
    if (!approval.approved() || approval.sha256 != snapshot->approvedSha256 ||
        approval.version != snapshot->approvedVersion ||
        approval.origin != snapshot->origin ||
        !vdrsuite::addons::installedMediaToolsManifestMatches(
            root_, snapshot->approvedVersion) ||
        // A root-controlled file may have been modified in place since
        // authorization. Do not re-open by name: hash the SAME pinned fd
        // under the child-inherited shared package-maintenance lock.
        !vdrsuite::addons::pinnedMediaToolsHandlerBytesCurrent(
            snapshot->pinnedBinary.get(), snapshot->approvedSha256) ||
        !authorization_.granted(assignment)) {
        if (approvedDecision == MediaImportDecision::deleteDuplicate)
            logDuplicateDelete(assignment, "authorization", "approval_or_grant_invalid");
        return MediaImportAgentOutcome::rejected;
    }

    std::string sourceId;
    MediaImportDecision requestedDecision = MediaImportDecision::import;
    LocalMediaImportSource local;
    if (!parseMediaImportSelection(
            assignment.payload, sourceId, requestedDecision) ||
        requestedDecision != approvedDecision ||
        !inventory_.resolve(backendId_, sourceId, local) ||
        !safePath(local.sourceRoot) || !safePath(local.videoRoot) ||
        !safePath(local.sourceFile) ||
        local.sourceRoot != approvedSource.sourceRoot ||
        local.videoRoot != approvedSource.videoRoot ||
        local.sourceFile != approvedSource.sourceFile ||
        local.sourceDevice != approvedSource.sourceDevice ||
        local.sourceInode != approvedSource.sourceInode ||
        local.sourceBytes != approvedSource.sourceBytes ||
        local.sourceMtimeSeconds != approvedSource.sourceMtimeSeconds ||
        local.sourceMtimeNanoseconds != approvedSource.sourceMtimeNanoseconds) {
        if (approvedDecision == MediaImportDecision::deleteDuplicate)
            logDuplicateDelete(assignment, "inventory", "source_identity_changed_or_missing");
        return MediaImportAgentOutcome::rejected;
    }

    if (requestedDecision == MediaImportDecision::deleteDuplicate) {
        // The confirmation is explicit and never deletes the VDR recording.
        // A previously imported film may retain its unmarked source when
        // the optional .duplicate rename failed. Both source forms use the
        // same Core Operation and independent complete-recording proof.
        std::string stem = local.sourceFile.stem().string();
        std::transform(stem.begin(), stem.end(), stem.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        const std::string suffix = ".duplicate";
        const bool marked = stem.size() > suffix.size() &&
            stem.compare(stem.size() - suffix.size(),
                         suffix.size(), suffix) == 0;
        try {
            const ImportRequest request{
                local.sourceRoot, local.videoRoot, local.sourceFile};
            const auto plan = marked
                ? inspectMarkedDuplicatePreview(request)
                : inspectImportPreview(request);
            if (plan.sourceDevice != local.sourceDevice ||
                plan.sourceInode != local.sourceInode ||
                plan.sourceBytes != local.sourceBytes ||
                plan.sourceMtimeSeconds != local.sourceMtimeSeconds ||
                plan.sourceMtimeNanoseconds != local.sourceMtimeNanoseconds) {
                logDuplicateDelete(assignment, "preflight", "source_changed");
                return MediaImportAgentOutcome::rejected;
            }
            if (!confirmedMediaImportDuplicate(plan)) {
                logDuplicateDelete(assignment, "preflight", "recording_not_confirmed");
                return MediaImportAgentOutcome::rejected;
            }
        } catch (...) {
            logDuplicateDelete(assignment, "preflight", "inspection_exception");
            return MediaImportAgentOutcome::rejected;
        }
        const auto evidence = mediaImportSourceEvidence(
            local.sourceFile, local.sourceDevice, local.sourceInode,
            local.sourceBytes, local.sourceMtimeSeconds,
            local.sourceMtimeNanoseconds);
        MediaImportCleanupDiagnostic detail;
        const auto removed = marked
            ? cleanupConfirmedDuplicateSource(local, evidence, &detail)
            : cleanupMediaImportSource(local, evidence, &detail);
        if (removed == MediaImportCleanupOutcome::removed) {
            logDuplicateDelete(assignment, "cleanup", "source_removed", detail);
            markerEvidence_ = mediaImportMarkerEvidence(
                sourceId, MediaImportDecision::deleteDuplicate);
            return MediaImportAgentOutcome::marked;
        }
        // A failed directory sync can follow an effective unlink and stays
        // uncertain. A refused unlink (read-only namespace, missing DAC) had
        // no effect and must not leave the Operation waiting forever.
        // ENOENT from unlinkat itself can follow an effective (retransmitted)
        // unlink, so it is uncertain too.
        const bool uncertain =
            (removed == MediaImportCleanupOutcome::failed &&
             !mediaImportCleanupProvablyWithoutEffect(detail)) ||
            (removed == MediaImportCleanupOutcome::alreadyAbsent &&
             (!detail.step || std::strcmp(detail.step, "unlinkat") == 0));
        // Persisted with the result: Core never closes this from observation.
        if (uncertain) failureCode_ = "source_removal_uncertain";
        logDuplicateDelete(assignment, "cleanup",
            uncertain ? "filesystem_operation_unconfirmed"
                : removed == MediaImportCleanupOutcome::failed
                ? "filesystem_operation_refused"
                : removed == MediaImportCleanupOutcome::alreadyAbsent
                    ? "source_already_absent"
                    : "cleanup_not_performed", detail);
        return uncertain
            ? MediaImportAgentOutcome::unknown
            : MediaImportAgentOutcome::rejected;
    }

    if (requestedDecision == MediaImportDecision::duplicate) {
        // The preview is read-only and can become stale. Reprove the target
        // recording against this *same* pinned source immediately before rename.
        // A mere name collision, empty .rec, or changed source is never enough.
        try {
            const auto plan = inspectImportPreview(
                {local.sourceRoot, local.videoRoot, local.sourceFile});
            if (plan.sourceDevice != local.sourceDevice ||
                plan.sourceInode != local.sourceInode ||
                plan.sourceBytes != local.sourceBytes ||
                plan.sourceMtimeSeconds != local.sourceMtimeSeconds ||
                plan.sourceMtimeNanoseconds != local.sourceMtimeNanoseconds ||
                !confirmedMediaImportDuplicate(plan))
                return MediaImportAgentOutcome::rejected;
        } catch (...) {
            return MediaImportAgentOutcome::rejected;
        }
    }
    if (requestedDecision == MediaImportDecision::desktop ||
        requestedDecision == MediaImportDecision::skip ||
        requestedDecision == MediaImportDecision::duplicate ||
        requestedDecision == MediaImportDecision::release) {
        const auto outcome = markMediaImportSource(
            local, requestedDecision == MediaImportDecision::desktop
                ? MediaImportMarkerDecision::desktop
                : requestedDecision == MediaImportDecision::skip
                    ? MediaImportMarkerDecision::skip
                    : requestedDecision == MediaImportDecision::duplicate
                        ? MediaImportMarkerDecision::duplicate
                        : MediaImportMarkerDecision::release);
        if (outcome == MediaImportMarkerOutcome::marked) {
            markerEvidence_ = mediaImportMarkerEvidence(sourceId, requestedDecision);
            return MediaImportAgentOutcome::marked;
        }
        return outcome == MediaImportMarkerOutcome::rejected
            ? MediaImportAgentOutcome::rejected
            : MediaImportAgentOutcome::unknown;
    }
    const auto outcome = runPinned(
        snapshot->pinnedBinary.get(), local, assignment.deadline,
        *runLock, recordingEvidence_,
        requestedDecision == MediaImportDecision::local,
        mediaImportSelectionMetadata(assignment.payload),
        executables_, keepAlive_, failureCode_, assignment, failureArchiveEvidence_);
    if (outcome == MediaImportAgentOutcome::submitted &&
        mediaImportHistoricalReference(assignment.payload).empty() &&
        validRecordingPathEvidence(recordingEvidence_)) {
        const auto sourceProof = mediaImportSourceEvidence(
            local.sourceFile, local.sourceDevice, local.sourceInode,
            local.sourceBytes, local.sourceMtimeSeconds,
            local.sourceMtimeNanoseconds);
        // A missing source snapshot prevents cleanup, not independent
        // native VDR readback. Preserve the already validated recording
        // proof in the existing recording-only result format.
        if (validMediaImportSourceEvidence(sourceProof))
            recordingEvidence_ = mediaImportResultEvidence(
                recordingEvidence_, sourceProof);
    }
    return outcome;
}

MediaImportCleanupOutcome PinnedMediaImportAgentExecutor::cleanupConfirmedSource(
    const std::string& sourceId, const std::string& sourceEvidence)
{
    if (!validMediaImportSourceEvidence(sourceEvidence) ||
        !available())
        return MediaImportCleanupOutcome::notPerformed;
    LocalMediaImportSource source;
    if (!inventory_.resolve(backendId_, sourceId, source) ||
        !safePath(source.sourceRoot) || !safePath(source.sourceFile) ||
        !safePath(source.videoRoot) ||
        mediaImportSourceEvidence(
            source.sourceFile, source.sourceDevice, source.sourceInode,
            source.sourceBytes, source.sourceMtimeSeconds,
            source.sourceMtimeNanoseconds) != sourceEvidence)
        return MediaImportCleanupOutcome::notPerformed;
    auto lock = MediaToolsImportRunLock::tryAcquire(
        root_, MediaToolsImportRunLock::Mode::sharedExecution);
    if (!lock) return MediaImportCleanupOutcome::notPerformed;
    const auto approval = vdrsuite::addons::readRootMediaToolsApproval(root_);
    const auto snapshot = vdrsuite::addons::inspectMediaToolsInstallSnapshot(root_);
    if (!approval.approved() || !snapshot.bytesVerified() ||
        approval.sha256 != snapshot.approvedSha256 ||
        !vdrsuite::addons::installedMediaToolsManifestMatches(
            root_, snapshot.approvedVersion))
        return MediaImportCleanupOutcome::notPerformed;
    return cleanupMediaImportSource(source, sourceEvidence);
}

std::string PinnedMediaImportAgentExecutor::takeFailureArchiveEvidence()
{
    return std::exchange(failureArchiveEvidence_, {});
}

std::string PinnedMediaImportAgentExecutor::takeFailureCode()
{
    return std::exchange(failureCode_, {});
}

std::string PinnedMediaImportAgentExecutor::takeMarkerEvidence()
{
    auto value = std::move(markerEvidence_);
    markerEvidence_.clear();
    return value;
}

std::string PinnedMediaImportAgentExecutor::takeRecordingEvidence()
{
    auto evidence = std::move(recordingEvidence_);
    recordingEvidence_.clear();
    return evidence;
}

} // namespace vdrsuite::mediatools
