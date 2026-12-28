#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace vdrsuite::mediatools {
namespace fs = std::filesystem;

// This component is not a public or actor-facing API. Only an authorized
// backend-local service may provide these roots in a later integration.
struct ImportRequest {
    fs::path sourceRoot;
    fs::path videoRoot;
    fs::path sourceFile;
};

struct ImportPlan {
    fs::path sourceRoot;
    fs::path videoRoot;
    fs::path sourceFile;
    fs::path titleDirectory;
    std::string title;
    std::uintmax_t sourceBytes = 0;
    std::uint64_t sourceDevice = 0;
    std::uint64_t sourceInode = 0;
    std::int64_t sourceMtimeSeconds = 0;
    std::int64_t sourceMtimeNanoseconds = 0;
    bool duplicateTarget = false; // advisory only; normal import always rejects duplicates
};

struct ProcessResult {
    int exitCode = -1;
    std::string output;
    bool timedOut = false;
};

// Internal pinned-worker exit diagnostics. Existing public failure categories
// and uncertain outcomes stay unchanged. Only fixed labels reach Core and the journal;
// exception text and source paths never cross the process boundary.
struct ImportWorkerDiagnostic {
    int status;
    const char* message;
    const char* reason;
};
inline constexpr ImportWorkerDiagnostic kImportWorkerDiagnostics[] = {
    {76, "VDR index missing or empty", "index_missing_or_empty"},
    {77, "source changed during media processing", "source_changed"},
    {78, "cannot remove private source snapshot", "snapshot_remove_failed"},
    {79, "cannot create VDR folder", "title_directory_create_failed"},
    {80, "duplicate appeared before recording publication", "destination_duplicate"},
    {81, "atomic non-overwriting recording promotion failed", "promotion_failed"},
    {82, "recording promotion unsupported or invalid", "promotion_unsupported_or_invalid"},
    {83, "recording promotion permission denied", "promotion_permission_denied"},
    {84, "recording promotion destination exists", "promotion_destination_exists"},
    {85, "recording promotion crosses filesystems", "promotion_cross_device"},
    {86, "recording promotion read-only filesystem", "promotion_read_only"},
    {87, "filesystem permission denied", "filesystem_permission_denied"},
    {88, "filesystem read-only", "filesystem_read_only"},
    {89, "filesystem operation failed", "filesystem_error"},
    {90, "duplicate appeared before commit", "destination_duplicate"},
    {91, "destination recording already exists", "destination_duplicate"},
    {92, "source changed or is not a nonempty regular file", "source_changed"},
    {93, "symlinked VDR folder is prohibited", "destination_symlink"},
    {94, "VDR destination is not a directory", "destination_not_directory"},
    {95, "recording promotion no space", "promotion_no_space"},
    {96, "filesystem no space", "filesystem_no_space"},
    {97, "import output missing or empty", "output_missing"},
    {98, "import output reached size limit; incomplete recording rejected", "output_size_limit"},
    {99, "import duration differs from source; incomplete output rejected", "output_duration_mismatch"},
    {100, "import output video codec verification failed", "output_video_codec_mismatch"},
    {101, "import output is not VDR-compatible H.264 Main 8-bit", "output_video_profile_mismatch"},
    {102, "import output has incompatible MPEG-TS or audio", "output_transport_audio_invalid"},
    {103, "bitmap subtitle staging budget exhausted", "subtitle_budget_exhausted"},
    {104, "bitmap subtitle track count mismatch", "subtitle_track_count_mismatch"},
    {105, "invalid VDR destination hierarchy", "destination_hierarchy_invalid"},
    {106, "invalid VDR destination component", "destination_component_invalid"},
    {107, "cannot inspect bitmap subtitle inventory", "subtitle_inventory_failed"},
    {108, "bitmap subtitle sidecar missing or reached output limit", "subtitle_output_invalid"},
    {109, "ffprobe failed", "source_probe_failed"},
    {110, "cannot inspect source video codec", "source_probe_failed"},
    {111, "cannot inspect source audio codecs", "source_probe_failed"},
    {112, "cannot verify media duration", "duration_probe_failed"},
    {113, "invalid media duration", "duration_probe_failed"},
    {114, "another import owns the backend lock", "import_lock_busy"},
    {115, "unsupported source extension", "source_extension_unsupported"},
    {116, "bitmap subtitle readback mismatch", "subtitle_readback_mismatch"},
    {117, "source resolves outside import root", "source_outside_root"},
    {118, "NFO title changed during import", "metadata_changed"},
    {119, "cannot create private staging directory", "staging_create_failed"},
    {121, "historical retry preflight refused", "historical_retry_preflight_refused"},
    {122, "historical retry residual staging found", "historical_retry_staging"},
    {123, "historical retry archive identity changed", "historical_retry_archive_changed"},
    {124, "historical retry source identity changed", "historical_retry_source_changed"},
    {125, "historical retry matching recording or changed source", "historical_retry_recording_or_source"},
    {126, "historical retry lock unavailable", "historical_retry_lock_busy"},
    {130, "ffmpeg_no_space", "ffmpeg_no_space"},
    {131, "ffmpeg_permission_denied", "ffmpeg_permission_denied"},
    {132, "ffmpeg_read_only", "ffmpeg_read_only"},
    {133, "ffmpeg_io_error", "ffmpeg_io_error"},
    {134, "ffmpeg_audio_channel_layout", "ffmpeg_audio_channel_layout"},
    {135, "ffmpeg_encoder_open_failed", "ffmpeg_encoder_open_failed"},
    {136, "ffmpeg_mux_header_failed", "ffmpeg_mux_header_failed"},
    {137, "ffmpeg_invalid_data", "ffmpeg_invalid_data"},
    {138, "backend import lock permission denied", "import_lock_permission_denied"},
    {139, "backend import lock read-only filesystem", "import_lock_read_only"},
    {140, "cannot open backend import lock", "import_lock_open_failed"},
    {141, "cannot acquire backend import lock", "import_lock_acquire_failed"}
};
inline bool historicalImportPreflightExitCode(int code) {
    return code >= 121 && code <= 126;
}
inline int importWorkerDiagnosticExitCode(const std::string& message) {
    for (const auto& entry : kImportWorkerDiagnostics)
        if (message == entry.message) return entry.status;
    // Readback messages end in the track number.
    if (message.rfind("bitmap subtitle ", 0) == 0 &&
        message.find(" on track ") != std::string::npos) return 116;
    return 1;
}
inline const char* importWorkerDiagnosticReason(int status) {
    for (const auto& entry : kImportWorkerDiagnostics)
        if (status == entry.status) return entry.reason;
    return nullptr;
}
// Diagnostic classification only; this is never proof of publication or absence.
inline bool importWorkerDetailedFailure(const std::string& reason) {
    for (const auto& entry : kImportWorkerDiagnostics)
        if (!historicalImportPreflightExitCode(entry.status) &&
            reason == entry.reason) return true;
    return false;
}
inline int importWorkerFilesystemExitCode(const std::error_code& error) {
    if (error == std::errc::permission_denied ||
        error == std::errc::operation_not_permitted) return 87;
    if (error == std::errc::read_only_file_system) return 88;
    if (error == std::errc::no_space_on_device) return 96;
    return 89;
}

// MT.I3.2: backend-local executable profile, never actor/HTTP-controlled.
enum class MediaTool { ffmpeg, ffprobe, vdr };

// Backend-local values only. Codec, VDR MPEG-TS and 8-bit Main profile
// remain fixed by the existing encoding workers.
struct MediaEncodingSettings {
    int importH264Crf = 23;
    std::string importH264Preset = "medium";
    int shrinkH265Crf = 27; // Keep existing production default.
    std::string shrinkH265Preset = "medium";
    std::string vaapiRenderDevice; // No universal renderD128 assumption.
    static bool validPreset(const std::string& value) {
        for (const char* preset : {"ultrafast", "superfast", "veryfast",
                "faster", "fast", "medium", "slow", "slower", "veryslow"})
            if (value == preset) return true;
        return false;
    }
    bool valid() const {
        if (importH264Crf < 0 || importH264Crf > 51 ||
            shrinkH265Crf < 0 || shrinkH265Crf > 51 ||
            !validPreset(importH264Preset) || !validPreset(shrinkH265Preset))
            return false;
        if (vaapiRenderDevice.empty()) return true;
        const fs::path p(vaapiRenderDevice);
        return vaapiRenderDevice.size() <= 1024 && p.is_absolute() &&
            p.lexically_normal() == p && p.has_filename() &&
            std::none_of(vaapiRenderDevice.begin(), vaapiRenderDevice.end(),
                [](unsigned char c) { return c < 0x20U || c == 0x7fU; });
    }
};

// Post-encode FFprobe readback. The actual output plugin's decoder support
// remains a separate host requirement, especially for HEVC.
inline bool vdrEightBitMainProfile(const std::string& report) {
    bool profile = false, pixels = false;
    std::istringstream input(report);
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("profile=", 0) == 0) {
            if (line != "profile=Main") return false;
            profile = true;
        } else if (line.rfind("pix_fmt=", 0) == 0) {
            if (line != "pix_fmt=yuv420p") return false;
            pixels = true;
        }
    }
    return profile && pixels;
}

// FFprobe readback of the finished transport stream. Checking source audio
// alone cannot prove that FFmpeg emitted VDR-compatible audio/container bytes.
// A video-only MPEG-TS (no audio stream) remains valid.
inline bool vdrMpegTsAudioReadback(const std::string& report) {
    bool hasMpegTs = false;
    std::istringstream input(report);
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("format_name=", 0) == 0) {
            if (hasMpegTs || line != "format_name=mpegts") return false;
            hasMpegTs = true;
        } else if (line.rfind("codec_name=", 0) == 0) {
            if (line != "codec_name=aac" && line != "codec_name=ac3" &&
                line != "codec_name=eac3" && line != "codec_name=mp2")
                return false;
        } else if (!line.empty()) {
            return false;
        }
    }
    return hasMpegTs;
}

struct MediaToolExecutables {
    std::string ffmpeg = "/usr/bin/ffmpeg";
    std::string ffprobe = "/usr/bin/ffprobe";
    std::string vdr = "/usr/bin/vdr";
    MediaEncodingSettings encoding;

    // Preserve the existing three-path callers after MT.ENC3.1 added the
    // optional encoding profile: no aggregate missing-field warning under
    // -Werror, and all original defaults remain unchanged.
    MediaToolExecutables() = default;
    MediaToolExecutables(std::string ffmpegPath, std::string ffprobePath,
                         std::string vdrPath,
                         MediaEncodingSettings settings = {})
        : ffmpeg(std::move(ffmpegPath)),
          ffprobe(std::move(ffprobePath)),
          vdr(std::move(vdrPath)),
          encoding(std::move(settings)) {}

    std::string forTool(MediaTool tool) const {
        switch (tool) {
        case MediaTool::ffmpeg: return ffmpeg;
        case MediaTool::ffprobe: return ffprobe;
        case MediaTool::vdr: return vdr;
        }
        return {};
    }
    static bool validPath(const std::string& value) {
        if (value.empty() || value.size() > 1024) return false;
        const fs::path path(value);
        return path.is_absolute() && path.lexically_normal() == path &&
            path.has_filename() &&
            std::none_of(value.begin(), value.end(), [](unsigned char ch) {
                return ch < 0x20U || ch == 0x7fU;
            });
    }
    bool valid() const {
        return validPath(ffmpeg) && validPath(ffprobe) && validPath(vdr) &&
            encoding.valid();
    }
};

// No shell interpolation: implementation uses execv with backend-owned absolute executable paths.
// Local video encoding uses an explicitly longer runner timeout; quick
// stream-copy imports retain the original default.
struct ProcessRunner {
    virtual ~ProcessRunner() = default;
    virtual ProcessResult run(const std::vector<std::string>& argv, bool captureOutput) = 0;
    virtual std::string executable(MediaTool tool) const {
        return MediaToolExecutables{}.forTool(tool);
    }
    virtual MediaEncodingSettings encodingSettings() const { return {}; }
    virtual bool refreshForNextJob() { return true; }
};

class NativeProcessRunner final : public ProcessRunner {
public:
    explicit NativeProcessRunner(
        std::chrono::seconds maximum = std::chrono::seconds(540),
        MediaToolExecutables executables = {},
        std::function<void()> keepAlive = {},
        std::chrono::milliseconds keepAliveInterval =
            std::chrono::seconds(10),
        std::function<MediaEncodingSettings()> encodingProvider = {});
    ProcessResult run(const std::vector<std::string>& argv, bool captureOutput) override;
    std::string executable(MediaTool tool) const override {
        return executables_.forTool(tool);
    }
    MediaEncodingSettings encodingSettings() const override {
        return executables_.encoding;
    }
    bool refreshForNextJob() override;
    // Used only by the backend Agent's scoped Media Tools maintenance guard.
    // -1 clears the binding. The Runner never owns or closes the descriptor.
    void bindMaintenanceLockFd(int fd) noexcept { maintenanceLockFd_ = fd; }
private:
    std::chrono::seconds maximum_;
    MediaToolExecutables executables_;
    std::function<void()> keepAlive_;
    std::chrono::milliseconds keepAliveInterval_;
    std::function<MediaEncodingSettings()> encodingProvider_;
    int maintenanceLockFd_ = -1;
};

// FFprobe on MPEG-TS can repeat one stream under stream/program entries.
// Accept only one consistent, strictly checked video codec token, even if
// repeated; never take the first value if later entries disagree.
std::string parseProbedVideoCodec(const std::string& text);

ImportPlan inspectImport(const ImportRequest& request);
// Preview-only observation: allow identifying an existing target recording
// without accidentally granting write authority or creating directories.
struct ImportPreview {
    ImportPlan plan;
    std::string videoCodec;
    bool videoReencodeRequired = false;
    bool duplicate = false;
    // Capacity is reported as a separate observation below.
};
ImportPreview inspectImportPreview(const ImportRequest& request,
                                   ProcessRunner& runner);
// Identical path/source validation, but returns duplicate status for a
// read-only browser preview instead of rejecting it as a write attempt.
ImportPlan inspectImportPreview(const ImportRequest& request);

// Read-only consistency check for an import that already has positive evidence
// of a pre-publication failure; absence of a recording alone proves nothing.
// Backend-local, canonical archive identity (path, device, inode, filesystem).
// Never send the raw identity over the network; the Agent hashes it.
std::string mediaImportArchiveIdentity(const fs::path& root) noexcept;

// Return the exact identity observed INSIDE the exclusive archive proof,
// or empty for an unproven request. Expected plans bind the inventory's
// original source snapshot to the subsequent archive walk.
std::vector<std::string> mediaImportUnpublishedArchiveIdentities(
    const std::vector<ImportRequest>& requests,
    const std::vector<ImportPlan>& expectedSources = {}) noexcept;

// True only for an unchanged source while this video root's import lock is held
// exclusively and ONE complete walk finds no trace of its publication. Any
// doubt returns false. One walk serves all requests of one video root.
std::vector<bool> mediaImportProvablyUnpublished(
    const std::vector<ImportRequest>& requests) noexcept;
inline bool mediaImportProvablyUnpublished(const ImportRequest& request) noexcept
{
    const auto result = mediaImportProvablyUnpublished(
        std::vector<ImportRequest>{request});
    return result.size() == 1 && result[0];
}
// Read-only reinspection of an explicitly selected .duplicate source.
// Reconstruct the pre-marker title and require a matching complete VDR recording.
ImportPlan inspectMarkedDuplicatePreview(const ImportRequest& request);

// The existing bounded adjacent .nfo parser, reused for read-only display.
struct ImportLocalMetadata {
    std::string title, shortText, description, year, genre;
};
ImportLocalMetadata readImportLocalMetadata(const ImportPlan& plan);

// MT.META6: typed, already-confirmed provider selection. Only a trusted
// Core/Agent import binding may supply this value; normal imports continue
// to use adjacent NFO without behavioral change. This is NOT an API payload
// or an authorization to locate or mutate an arbitrary existing recording.
struct ImportConfirmedMetadata {
    std::string mediaType; // "episode" or "movie"
    std::string title; // episode or movie title
    std::string seriesTitle; // required presentation title for episodes
    std::string overview;
    // Optional identity from the same pre-import TMDb response (v2 only).
    // v1 remains fully readable, with these fields left empty.
    std::string externalNamespace;
    std::string externalId;
    std::string posterReference;
    int seasonNumber = 0;
    int episodeNumber = 0;
};

// Shared, header-only decoder: the daemon can read the SAME immutable
// metadata bytes after a browser exits, without linking the media worker,
// adding a database, or querying TMDb.
inline bool parseFrozenImportMetadata(
    const std::string& snapshot, ImportConfirmedMetadata& output)
{
    output = {};
    if (snapshot.size() < 12U || snapshot.size() > 4096U) return false;
    const bool version1 = snapshot.compare(0, 3, "v1|") == 0;
    const bool version2 = snapshot.compare(0, 3, "v2|") == 0;
    if (!version1 && !version2) return false;
    std::array<std::string, 10> parts{};
    const std::size_t count = version2 ? 10U : 7U;
    std::size_t from = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const auto end = snapshot.find('|', from);
        if ((i + 1 < count && end == std::string::npos) ||
            (i + 1 == count && end != std::string::npos)) return false;
        parts[i] = snapshot.substr(from,
            (end == std::string::npos ? snapshot.size() : end) - from);
        from = end == std::string::npos ? snapshot.size() : end + 1;
    }
    if ((parts[1] != "episode" && parts[1] != "movie")) return false;
    const auto decode = [](const std::string& input, std::string& value) {
        const auto nibble = [](unsigned char ch) -> int {
            if (ch >= '0' && ch <= '9') return ch - '0';
            if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
            if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
            return -1;
        };
        value.clear();
        for (std::size_t i = 0; i < input.size(); ++i) {
            unsigned char ch = static_cast<unsigned char>(input[i]);
            if (ch == '%') {
                if (i + 2 >= input.size()) return false;
                const int high = nibble(static_cast<unsigned char>(input[++i]));
                const int low = nibble(static_cast<unsigned char>(input[++i]));
                if (high < 0 || low < 0) return false;
                ch = static_cast<unsigned char>((high << 4) | low);
            } else if (!(std::isalnum(ch) || ch == '_' || ch == '.' ||
                         ch == '~' || ch == '!' || ch == '*' ||
                         ch == 39 || ch == '(' || ch == ')' || ch == '-'))
                return false;
            if (ch == 0) return false;
            value.push_back(static_cast<char>(ch));
        }
        return true;
    };
    const auto number = [](const std::string& input, int& result) {
        if (input.empty() || input.size() > 5 ||
            !std::all_of(input.begin(), input.end(), [](unsigned char ch) {
                return ch >= '0' && ch <= '9';
            })) return false;
        try { result = std::stoi(input); }
        catch (...) { return false; }
        return result >= 0;
    };
    if (!decode(parts[2], output.seriesTitle) ||
        !decode(parts[3], output.title) ||
        !decode(parts[4], output.overview) ||
        !number(parts[5], output.seasonNumber) ||
        !number(parts[6], output.episodeNumber) ||
        output.title.empty()) return false;
    output.mediaType = parts[1];
    if (version2) {
        // The external TMDb identity is already part of the candidate that
        // produced this snapshot. No provider request is made by the worker.
        output.externalNamespace = parts[7];
        output.externalId = parts[8];
        if (!decode(parts[9], output.posterReference)) return false;
        const bool numeric = !output.externalId.empty() &&
            output.externalId.size() <= 16U &&
            std::all_of(output.externalId.begin(), output.externalId.end(),
                [](unsigned char ch) { return ch >= '0' && ch <= '9'; });
        if (!numeric ||
            output.externalNamespace !=
                (output.mediaType == "episode" ? "tv-episode" : "movie") ||
            (output.posterReference.size() > 255U) ||
            (!output.posterReference.empty() &&
             (output.posterReference.front() != '/' ||
              output.posterReference.find("..") != std::string::npos)))
            return false;
    }
    if (output.mediaType == "episode")
        return !output.seriesTitle.empty() && output.episodeNumber > 0;
    return output.seriesTitle.empty() && output.seasonNumber == 0 &&
        output.episodeNumber == 0;
}


// Pure writer; no VDR filesystem access. The verified provider selection
// takes priority for present fields; local NFO supplies missing fields.
std::string renderNativeVdrRecordingInfo(
    const ImportPlan& plan, const ImportLocalMetadata& local,
    const ImportConfirmedMetadata* confirmed = nullptr);

// MT.META6.3 pure transform for an already imported Recording. Preserve
// all VDR fields other than T/S/D, their order and their values. No file IO
// or mutation authority is provided by this helper.
std::string mergeConfirmedMetadataIntoNativeVdrInfo(
    const std::string& originalInfo, const ImportConfirmedMetadata& confirmed);

// Backend-internal MT.META6.3 writer: the recording identity MUST originate
// from the authenticated native VDR inventory, never browser input.
// Returns false for identical info. Does not reimport or query TMDb.
bool updateConfirmedNativeVdrInfo(
    const fs::path& backendVideoRoot,
    const fs::path& nativeRecordingPath,
    const ImportConfirmedMetadata& confirmed);
struct ImportLocalArtwork { std::string posterDataUri, fanartDataUri; };
ImportLocalArtwork readImportLocalArtwork(const ImportPlan& plan);
// Optional FFprobe duration, never import authority.
double probeImportDurationSeconds(const ImportPlan& plan, ProcessRunner& runner);

// Stronger read-only evidence than duplicateTarget: a structurally complete
// VDR recording with matching info title, index and first TS segment. An
// incomplete .rec still prevents overwriting, but must not be auto-marked.
bool confirmedMediaImportDuplicate(const ImportPlan& plan);

// Read-only source classification for an explicit local/desktop/skip decision.
// This is informative only; execution probes the pinned source again.
// An unknown/unsupported video codec never counts as copy-compatible.
std::string probeImportVideoCodec(const ImportPlan& plan, ProcessRunner& runner);
bool importVideoNeedsReencode(const std::string& codec);

// Agent-pinned current identities (not proof of the historical archive).
struct HistoricalImportCheck {
    std::string archiveIdentity;
    std::string sourceSnapshot;
};
inline std::string mediaImportSourceSnapshotIdentity(
    std::uint64_t device, std::uint64_t inode, std::uintmax_t bytes,
    std::int64_t seconds, std::int64_t nanos)
{
    if (!device || !inode || !bytes || nanos < 0 || nanos > 999999999) return {};
    return std::to_string(device) + ":" + std::to_string(inode) + ":" +
        std::to_string(bytes) + ":" + std::to_string(seconds) + ":" + std::to_string(nanos);
}

// Import is intentionally a separate call. Preflight is supplied by the
// backend-local caller; the CLI always passes the hard reserve policy.
// Video re-encoding is opt-in. Agent callers get fail-closed by default;
// a separately authenticated Core decision is required before setting true.
fs::path executeRemuxImport(const ImportPlan& plan, ProcessRunner& runner,
                            const std::function<void(const ImportPlan&)>& capacityPreflight,
                            bool allowVideoReencode = false,
                            const ImportConfirmedMetadata* confirmedMetadata = nullptr,
                            bool* publicationStarted = nullptr,
                            std::string* archiveIdentity = nullptr,
                            const HistoricalImportCheck* historical = nullptr);

// Read-only capacity calculation using the exact same budget as production
// admission. A preview can report insufficient space without staging files.
struct ImportCapacityPreview {
    std::uint64_t availableBytes = 0;
    std::uint64_t requiredBytes = 0;
    std::uint64_t reserveBytes = 0;
    bool writable = false;
    bool sufficient = false;
    std::string failureCode; // diagnostic only; no additional admission check
};
// Classify the existing mount/access observations without filesystem writes.
const char* importTargetAccessFailure(bool readOnlyMount, int accessError) noexcept;
ImportCapacityPreview inspectImportCapacity(const ImportPlan& plan);

void requireProductionCapacity(const ImportPlan& plan);

} // namespace vdrsuite::mediatools
