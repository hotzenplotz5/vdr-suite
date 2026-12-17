#include "MediaCalibrationOperationRuntime.h"

#include "Database.h"
#include "MutationOperationIdentity.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <fstream>
#include <iterator>
#include <optional>
#include <openssl/evp.h>
#include <regex>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace
{
using namespace vdrsuite::operations;
constexpr const char* Family = "media.calibration.preview";
constexpr const char* ApplyFamily = "media.calibration.apply";
constexpr const char* Resource = "MediaCalibration";
constexpr const char* Host = "execution-host";
constexpr const char* Recipe = "generated-live-catalog-v1:15";
std::int64_t nowSeconds()
{
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}
MediaCalibrationOperationSnapshot failure(int status, const char* reason)
{
    MediaCalibrationOperationSnapshot result;
    result.statusCode = status;
    result.errorCode = reason;
    return result;
}
struct PreviewReference
{
    std::string liveStatus, sourceDigest, candidateDigest;
    bool sourceChanged = false;
};

std::optional<PreviewReference> parsePreviewReference(const std::string& value)
{
    static const std::regex pattern(
        R"rx(preview:(complete|partial|skipped|unavailable):(0|1):(missing|[0-9a-f]{64}):([0-9a-f]{64}))rx");
    std::smatch match;
    if (!std::regex_match(value, match, pattern)) return std::nullopt;
    return PreviewReference{match[1].str(), match[3].str(), match[4].str(),
                            match[2].str() == "1"};
}

std::optional<std::string> readBytes(const std::filesystem::path& path)
{
    try {
        std::ifstream input(path, std::ios::binary);
        if (!input) return std::nullopt;
        std::string bytes((std::istreambuf_iterator<char>(input)),
                          std::istreambuf_iterator<char>());
        if (input.bad()) return std::nullopt;
        return bytes;
    } catch (const std::ios_base::failure&) {
        return std::nullopt;
    }
}

std::optional<std::string> digestBytes(const std::string& bytes)
{
    unsigned char digest[EVP_MAX_MD_SIZE]{};
    unsigned int length = 0;
    if (EVP_Digest(bytes.data(), bytes.size(), digest, &length,
                   EVP_sha256(), nullptr) != 1 || length != 32)
        return std::nullopt;
    constexpr char hex[] = "0123456789abcdef";
    std::string result;
    result.reserve(64);
    for (unsigned int i = 0; i < length; ++i) {
        result += hex[digest[i] >> 4];
        result += hex[digest[i] & 15];
    }
    return result;
}

std::optional<std::string> fingerprint(const std::filesystem::path& path)
{
    std::error_code error;
    if (!std::filesystem::exists(path, error))
        return error ? std::nullopt : std::optional<std::string>("missing");
    const auto bytes = readBytes(path);
    return bytes ? digestBytes(*bytes) : std::nullopt;
}

// Match the existing calibrator's same-directory atomic profile writer.
// All paths are deployment/operation owned; an external writer is checked
// again immediately before publication.
const char* activateProfile(const std::filesystem::path& active,
                            const std::string& candidate,
                            const PreviewReference& reference)
{
    auto current = fingerprint(active);
    if (!current) return "calibration_profile_read_failed";
    if (*current == reference.candidateDigest) return "calibration_applied";
    if (*current != reference.sourceDigest) return "calibration_source_changed";
    std::string temporary = (active.parent_path() /
        (".media-calibration-apply-" + active.filename().string() + ".XXXXXX")).string();
    const int fd = ::mkstemp(temporary.data());
    if (fd < 0) return "calibration_profile_write_failed";
    std::size_t written = 0;
    bool ok = true;
    while (written < candidate.size()) {
        const auto count = ::write(fd, candidate.data() + written, candidate.size() - written);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) { ok = false; break; }
        written += static_cast<std::size_t>(count);
    }
    if (::fchmod(fd, 0644) != 0 || ::fsync(fd) != 0) ok = false;
    if (::close(fd) != 0) ok = false;
    if (!ok) {
        ::unlink(temporary.c_str());
        return "calibration_profile_write_failed";
    }
    current = fingerprint(active);
    if (!current || *current != reference.sourceDigest) {
        ::unlink(temporary.c_str());
        return current && *current == reference.candidateDigest ? "calibration_applied" :
            current ? "calibration_source_changed" : "calibration_profile_read_failed";
    }
    if (::rename(temporary.c_str(), active.c_str()) != 0) {
        ::unlink(temporary.c_str());
        return "calibration_profile_write_failed";
    }
    const int directoryFd = ::open(active.parent_path().c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    bool durable = false;
    if (directoryFd >= 0) {
        durable = ::fsync(directoryFd) == 0;
        ::close(directoryFd);
    }
    const auto verified = fingerprint(active);
    return durable && verified && *verified == reference.candidateDigest ?
        "calibration_applied" : "calibration_apply_outcome_unknown";
}

bool privateDirectory(const std::filesystem::path& path)
{
    if (::mkdir(path.c_str(), 0700) != 0 && errno != EEXIST) return false;
    struct stat value{};
    return ::lstat(path.c_str(), &value) == 0 && S_ISDIR(value.st_mode) &&
        value.st_uid == ::geteuid() && (value.st_mode & 0077) == 0;
}
}

MediaCalibrationOperationRuntime::MediaCalibrationOperationRuntime(
    Database& database, Generation generation, Publish publish)
    : database_(database), operations_(database), generation_(std::move(generation)),
      publish_(std::move(publish))
{
    std::error_code error;
    directory_ = std::filesystem::absolute(
        MediaTranscodePolicy::performanceProfilePath(), error).parent_path() /
        "media-calibration-previews";
    if (error || !database_.isOpen()) return;
    auto lease = database_.acquireTransactionLease();
    available_ = operations_.ensureSchema();
    if (available_) recoverInterrupted();
    if (available_) recoverInterruptedApply();
}

MediaCalibrationOperationRuntime::~MediaCalibrationOperationRuntime()
{
    stopRequested_.store(true);
    if (worker_.joinable()) worker_.join();
}

void MediaCalibrationOperationRuntime::notify(const std::string& id) const
{
    if (publish_) {
        try { publish_(id); } catch (...) { /* readback remains authoritative */ }
    }
}

std::filesystem::path MediaCalibrationOperationRuntime::candidatePath(
    const std::string& id) const
{
    if (!mutationOperationIdCanonical(id)) return {};
    return directory_ / (id + ".conf");
}

void MediaCalibrationOperationRuntime::recoverInterrupted()
{
    // This operation only writes a candidate; no production profile was
    // activated. Never automatically restart an interrupted measurement.
    for (;;) {
        const auto pending = operations_.listByActionFamilyAndStates(Family,
            {State::accepted, State::queued, State::dispatching,
             State::executedUnverified, State::outcomeUnknown}, 128);
        if (!pending.ok()) { available_ = false; return; }
        if (pending.operations.empty()) return;
        for (const auto& operation : pending.operations) {
            const bool recoverable = operation.state == State::executedUnverified &&
                snapshot(operation).candidateAvailable;
            const auto next = recoverable ? State::succeeded :
                operation.state == State::accepted || operation.state == State::queued
                    ? State::failedBeforeDispatch : State::failedVerified;
            const auto closed = operations_.transition(operation.operationId,
                operation.operationRevision, operation.state, next,
                recoverable ? operation.resultReference : "calibration_interrupted",
                std::max(nowSeconds(), operation.updatedAt));
            if (!closed.ok()) { available_ = false; return; }
        }
    }
}

void MediaCalibrationOperationRuntime::recoverInterruptedApply()
{
    // Do not replay an activation after interruption. Exact current-profile
    // readback can settle it; otherwise leave uncertain effects unresolved.
    for (;;) {
        const auto pending = operations_.listByActionFamilyAndStates(ApplyFamily,
            {State::accepted, State::queued, State::dispatching, State::executedUnverified}, 128);
        if (!pending.ok()) { available_ = false; return; }
        if (pending.operations.empty()) return;
        for (auto operation : pending.operations) {
            const auto current = fingerprint(MediaTranscodePolicy::performanceProfilePath());
            const bool verified = current && *current == operation.requestFingerprint;
            const auto advance = [&](State next, const char* reason) {
                const auto changed = operations_.transition(operation.operationId,
                    operation.operationRevision, operation.state, next, reason,
                    std::max(nowSeconds(), operation.updatedAt));
                if (!changed.ok()) return false;
                operation = changed.operation;
                return true;
            };
            bool closed = false;
            if (operation.state == State::accepted || operation.state == State::queued)
                closed = advance(State::failedBeforeDispatch, "calibration_interrupted");
            else if (verified) {
                closed = (operation.state == State::executedUnverified ||
                    advance(State::executedUnverified, "calibration_applied")) &&
                    advance(State::succeeded, "calibration_applied");
            } else {
                closed = advance(State::outcomeUnknown, "calibration_apply_outcome_unknown");
            }
            if (!closed) { available_ = false; return; }
        }
    }
}

MediaCalibrationOperationSnapshot MediaCalibrationOperationRuntime::snapshot(
    const Operation& operation) const
{
    MediaCalibrationOperationSnapshot result;
    result.operationId = operation.operationId;
    result.state = mutationOperationStateName(operation.state);
    if (operation.state == State::dispatching) {
        static const std::regex progressPattern(R"rx(progress:([0-6]):6)rx");
        std::smatch match;
        if (std::regex_match(operation.resultReference, match, progressPattern)) {
            result.completedFixtures = static_cast<unsigned>(match[1].str()[0] - '0');
            result.totalFixtures = 6;
        }
    }
    if (operation.state != State::succeeded && operation.state != State::executedUnverified) {
        if (mutationOperationStateTerminal(operation.state))
            result.errorCode = operation.resultReference;
        return result;
    }
    // Only the canonical operation can expose its private result. The
    // reference carries immutable report metadata, not a second lifecycle.
    const auto reference = parsePreviewReference(operation.resultReference);
    const auto candidate = candidatePath(operation.operationId);
    const auto candidateDigest = candidate.empty() ? std::nullopt : fingerprint(candidate);
    if (!reference || !candidateDigest || *candidateDigest != reference->candidateDigest) {
        result.errorCode = "calibration_result_unavailable";
        return result;
    }
    result.liveStatus = reference->liveStatus;
    if (result.liveStatus == "complete" || result.liveStatus == "partial") {
        result.completedFixtures = 6;
        result.totalFixtures = 6;
    }
    const auto activeDigest = fingerprint(MediaTranscodePolicy::performanceProfilePath());
    result.profileActive = activeDigest && *activeDigest == reference->candidateDigest;
    result.sourceChanged = reference->sourceChanged ||
        (!result.profileActive && (!activeDigest || *activeDigest != reference->sourceDigest));
    const auto current = MediaTranscodePolicy::fromEnvironment();
    result.diagnostics = MediaTranscodePolicy::fromEnvironment(
        current.videoEncoderMode(), current.diagnostics().vaapiAvailable,
        candidate.string()).diagnostics();
    result.candidateAvailable = result.diagnostics.calibrationProfilePresent &&
        result.diagnostics.calibrationProfileValid;
    if (!result.candidateAvailable) result.errorCode = "calibration_result_unavailable";
    return result;
}

MediaCalibrationOperationSnapshot MediaCalibrationOperationRuntime::latest(
    const std::string& backend, const std::string& actor)
{
    if (!available_) return failure(503, "calibration_operations_unavailable");
    if (actor.empty() || !MediaTranscodeBackendSettingsService::validBackendId(backend))
        return failure(400, "invalid_calibration_context");
    Operation operation;
    {
        auto lease = database_.acquireTransactionLease();
        const auto recent = operations_.listRecentForActorBackendActionFamily(
            actor, backend, Family, 1);
        if (!recent.ok()) return failure(503, "calibration_operations_unavailable");
        if (recent.operations.empty()) return {};
        operation = recent.operations.front();
    }
    return snapshot(operation);
}

MediaCalibrationOperationSnapshot MediaCalibrationOperationRuntime::start(
    const std::string& backend, const std::string& actor, const std::string& key)
{
    if (!available_) return failure(503, "calibration_operations_unavailable");
    if (actor.empty() || actor.size() > 160U || key.empty() || key.size() > 160U ||
        !MediaTranscodeBackendSettingsService::validBackendId(backend))
        return failure(400, "invalid_calibration_context");
    std::lock_guard<std::mutex> lock(mutex_);
    Operation operation;
    {
        auto lease = database_.acquireTransactionLease();
        const auto previous = operations_.findByIdempotencyScope(
            actor, backend, Resource, Host, Family, key);
        if (previous.ok()) {
            auto result = snapshot(previous.operation);
            result.statusCode = 202;
            return result;
        }
        if (previous.status != MutationOperationRepositoryStatus::notFound)
            return failure(503, "calibration_operations_unavailable");
        // Concurrent measurements on the same host would contaminate each
        // other's throughput. This does not block any playback or settings.
        if (running_.load()) return failure(409, "calibration_already_running");
        const auto generation = generation_ ? generation_(backend) : 0;
        if (!generation) return failure(503, "calibration_backend_context_unavailable");
        operation.operationId = generateMutationOperationId();
        operation.idempotencyKey = key;
        operation.actorId = actor;
        operation.backendId = backend;
        operation.backendGeneration = generation;
        operation.resourceType = Resource;
        operation.resourceId = Host;
        operation.expectedRevision = "profile-source-at-execution";
        operation.actionFamily = Family;
        operation.requestFingerprint = Recipe;
        operation.requestedAt = operation.updatedAt = nowSeconds();
        const auto reserved = operations_.reserve(operation);
        if (!reserved.ok()) return failure(503, "calibration_admission_failed");
        operation = reserved.operation;
    }
    // Previous worker has finished its database writes and does not take
    // mutex_; join before replacing its handle.
    if (worker_.joinable()) worker_.join();
    running_.store(true);
    try {
        worker_ = std::thread([this, operation] {
            try { execute(operation); }
            catch (...) {
                auto lease = database_.acquireTransactionLease();
                const auto found = operations_.findById(operation.operationId);
                if (found.ok() && !mutationOperationStateTerminal(found.operation.state)) {
                    const auto state = found.operation.state;
                    const auto next = state == State::accepted || state == State::queued
                        ? State::failedBeforeDispatch : State::failedVerified;
                    const auto failed = operations_.transition(operation.operationId,
                        found.operation.operationRevision, state, next,
                        "calibration_execution_failed",
                        std::max(nowSeconds(), found.operation.updatedAt));
                    if (failed.ok()) {
                        running_.store(false);
                        notify(operation.operationId);
                    }
                }
            }
            running_.store(false);
        });
    } catch (...) {
        running_.store(false);
        const auto failed = operations_.transition(operation.operationId,
            operation.operationRevision, State::accepted, State::failedBeforeDispatch,
            "calibration_worker_unavailable", std::max(nowSeconds(), operation.updatedAt));
        if (failed.ok()) notify(operation.operationId);
        return failure(503, "calibration_worker_unavailable");
    }
    auto result = snapshot(operation);
    result.statusCode = 202;
    return result;
}

void MediaCalibrationOperationRuntime::execute(Operation operation)
{
    const auto advance = [&](State next, const std::string& reference) {
        const auto changed = operations_.transition(operation.operationId,
            operation.operationRevision, operation.state, next, reference,
            std::max(nowSeconds(), operation.updatedAt));
        if (!changed.ok()) return false;
        operation = changed.operation;
        if (mutationOperationStateTerminal(next)) running_.store(false);
        notify(operation.operationId);
        return true;
    };
    const auto candidate = candidatePath(operation.operationId);
    if (candidate.empty() || !privateDirectory(directory_)) {
        advance(State::failedBeforeDispatch, "calibration_workspace_unavailable");
        return;
    }
    if (!advance(State::dispatching, "")) return;
    MediaTranscodeBackendSettingsService settings(database_, operation.backendId);
    const auto prepared = settings.prepareCalibrationPreview(candidate.string(), &stopRequested_,
        [&](unsigned completed, unsigned total) {
            (void)advance(State::dispatching, "progress:" + std::to_string(completed) +
                ":" + std::to_string(total));
        });
    if (!prepared.candidateAvailable) {
        advance(State::failedVerified, prepared.reason.empty() ?
            "calibration_execution_failed" : prepared.reason);
        return;
    }
    const auto digest = fingerprint(candidate);
    if (!digest || *digest == "missing") {
        advance(State::failedVerified, "calibration_candidate_read_failed");
        return;
    }
    const std::string reference = "preview:" + prepared.liveStatus + ":" +
        (prepared.sourceChanged ? "1:" : "0:") +
        prepared.sourceSha256.value_or("missing") + ":" + *digest;
    if (advance(State::executedUnverified, reference))
        advance(State::succeeded, reference);
}


MediaCalibrationOperationSnapshot MediaCalibrationOperationRuntime::apply(
    const std::string& backend, const std::string& actor, const std::string& key,
    const std::string& previewId)
{
    if (!available_) return failure(503, "calibration_operations_unavailable");
    if (actor.empty() || actor.size() > 160U || key.empty() || key.size() > 160U ||
        !MediaTranscodeBackendSettingsService::validBackendId(backend) ||
        !mutationOperationIdCanonical(previewId))
        return failure(400, "invalid_calibration_context");

    std::lock_guard<std::mutex> lock(mutex_);
    Operation preview, operation;
    std::optional<PreviewReference> reference;
    std::optional<std::string> candidate;
    {
        auto lease = database_.acquireTransactionLease();
        const auto found = operations_.findById(previewId);
        if (!found.ok() || found.operation.actorId != actor ||
            found.operation.backendId != backend || found.operation.actionFamily != Family)
            return failure(404, "calibration_preview_not_found");
        preview = found.operation;
        const auto previous = operations_.findByIdempotencyScope(
            actor, backend, Resource, previewId, ApplyFamily, key);
        if (previous.ok()) {
            if (previous.operation.state == State::succeeded) return snapshot(preview);
            if (previous.operation.state == State::failedVerified &&
                previous.operation.resultReference == "calibration_source_changed")
                return failure(409, "calibration_source_changed");
            return failure(409, "calibration_apply_not_completed");
        }
        if (previous.status != MutationOperationRepositoryStatus::notFound)
            return failure(503, "calibration_operations_unavailable");
        if (running_.load()) return failure(409, "calibration_already_running");
        reference = parsePreviewReference(preview.resultReference);
        candidate = readBytes(candidatePath(previewId));
        const auto digest = candidate ? digestBytes(*candidate) : std::nullopt;
        if (preview.state != State::succeeded || !reference || !digest ||
            *digest != reference->candidateDigest || !snapshot(preview).candidateAvailable)
            return failure(409, "calibration_preview_unavailable");
        const auto generation = generation_ ? generation_(backend) : 0;
        if (!generation) return failure(503, "calibration_backend_context_unavailable");
        operation.operationId = generateMutationOperationId();
        operation.idempotencyKey = key;
        operation.actorId = actor;
        operation.backendId = backend;
        operation.backendGeneration = generation;
        operation.resourceType = Resource;
        operation.resourceId = previewId;
        operation.expectedRevision = preview.operationRevision;
        operation.expectedResourceFingerprint = reference->sourceDigest;
        operation.actionFamily = ApplyFamily;
        operation.requestFingerprint = reference->candidateDigest;
        operation.requestedAt = operation.updatedAt = nowSeconds();
        const auto reserved = operations_.reserve(operation);
        if (!reserved.ok()) return failure(503, "calibration_admission_failed");
        operation = reserved.operation;
    }
    const auto advance = [&](State next, const std::string& reason) {
        const auto changed = operations_.transition(operation.operationId,
            operation.operationRevision, operation.state, next, reason,
            std::max(nowSeconds(), operation.updatedAt));
        if (!changed.ok()) return false;
        operation = changed.operation;
        notify(operation.operationId);
        return true;
    };
    if (!advance(State::dispatching, ""))
        return failure(503, "calibration_apply_not_completed");
    std::error_code error;
    const auto active = std::filesystem::absolute(MediaTranscodePolicy::performanceProfilePath(), error);
    const std::string reason = error ? "calibration_profile_write_failed" :
        activateProfile(active, *candidate, *reference);
    if (reason != "calibration_applied") {
        advance(reason == "calibration_apply_outcome_unknown" ?
            State::outcomeUnknown : State::failedVerified, reason);
        return failure(reason == "calibration_source_changed" ? 409 : 503, reason.c_str());
    }
    if (!advance(State::executedUnverified, reason) || !advance(State::succeeded, reason))
        return failure(503, "calibration_apply_outcome_unknown");
    notify(previewId);
    return snapshot(preview);
}
