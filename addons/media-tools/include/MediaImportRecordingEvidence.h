#pragma once

#include "MediaImport.h"
#include <openssl/sha.h>
#include <algorithm>
#include <cctype>
#include <cstddef>
#include <filesystem>
#include <cstdint>
#include <sstream>
#include <string>

namespace vdrsuite::mediatools {

// A digest of the handler's committed absolute VDR .rec directory.
// This is a correlation hint only; independent recording-cache readback
// and fresh successful inventory refresh are mandatory for success.
inline constexpr const char* kRecordingEvidencePrefix =
    "media-import-path-sha256-v1:";

inline std::string recordingPathEvidence(const std::string& absolutePath)
{
    if (absolutePath.empty() || absolutePath.front() != '/' ||
        absolutePath.size() > 4096 || absolutePath.find('\0') != std::string::npos)
        return {};
    const std::filesystem::path path(absolutePath);
    if (path.lexically_normal() != path || path.extension() != ".rec")
        return {};
    for (const auto& part : path)
        if (part == ".." || part == ".") return {};
    unsigned char digest[SHA256_DIGEST_LENGTH];
    SHA256(reinterpret_cast<const unsigned char*>(absolutePath.data()),
           absolutePath.size(), digest);
    static constexpr char hex[] = "0123456789abcdef";
    std::string evidence(kRecordingEvidencePrefix);
    for (unsigned char byte : digest)
    {
        evidence.push_back(hex[byte >> 4]);
        evidence.push_back(hex[byte & 15]);
    }
    return evidence;
}

inline bool validRecordingPathEvidence(const std::string& text)
{
    const std::string prefix(kRecordingEvidencePrefix);
    return text.size() == prefix.size() + 64 &&
        text.compare(0, prefix.size(), prefix) == 0 &&
        std::all_of(text.begin() + static_cast<std::ptrdiff_t>(prefix.size()),
                    text.end(), [](unsigned char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        });
}

inline constexpr const char* kMediaImportSourceEvidencePrefix =
    "media-import-source-sha256-v1:";

// Agent-local snapshot of the *executed* source, never a path authority.
// The source path is hashed together with the observed device, inode, size
// and nanosecond mtime. Only the digest crosses the Core boundary.
inline std::string mediaImportSourceEvidence(
    const std::filesystem::path& path, std::uint64_t device,
    std::uint64_t inode, std::uintmax_t bytes,
    std::int64_t seconds, std::int64_t nanoseconds)
{
    if (!path.is_absolute() || path.empty() ||
        path.lexically_normal() != path || device == 0 || inode == 0 ||
        bytes == 0 || nanoseconds < 0 || nanoseconds >= 1000000000)
        return {};
    std::ostringstream identity;
    identity << path.generic_string().size() << ':' << path.generic_string()
             << ':' << device << ':' << inode << ':' << bytes
             << ':' << seconds << ':' << nanoseconds;
    const auto input = identity.str();
    unsigned char digest[SHA256_DIGEST_LENGTH];
    SHA256(reinterpret_cast<const unsigned char*>(input.data()),
           input.size(), digest);
    static constexpr char hex[] = "0123456789abcdef";
    std::string proof(kMediaImportSourceEvidencePrefix);
    for (unsigned char byte : digest) {
        proof.push_back(hex[byte >> 4]);
        proof.push_back(hex[byte & 15]);
    }
    return proof;
}

inline bool validMediaImportSourceEvidence(const std::string& proof)
{
    const std::string prefix(kMediaImportSourceEvidencePrefix);
    return proof.size() == prefix.size() + 64 &&
        proof.compare(0, prefix.size(), prefix) == 0 &&
        std::all_of(proof.begin() + static_cast<std::ptrdiff_t>(prefix.size()),
            proof.end(), [](unsigned char ch) {
                return (ch >= '0' && ch <= '9') ||
                       (ch >= 'a' && ch <= 'f');
            });
}

inline std::string mediaImportProofDigest(const std::string& input)
{
    unsigned char digest[SHA256_DIGEST_LENGTH];
    SHA256(reinterpret_cast<const unsigned char*>(input.data()), input.size(), digest);
    static constexpr char hex[] = "0123456789abcdef";
    std::string value;
    for (const auto byte : digest) {
        value += hex[byte >> 4];
        value += hex[byte & 15];
    }
    return value;
}

inline bool validMediaImportProofDigest(const std::string& value)
{
    return value.size() == 64 && std::all_of(value.begin(), value.end(),
        [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

inline constexpr const char* kMediaImportArchiveProofPrefix = "media-import-archive-sha256-v1:";
inline std::string mediaImportArchiveProof(const std::string& identity)
{
    return identity.empty() ? std::string{} :
        kMediaImportArchiveProofPrefix + mediaImportProofDigest(identity);
}

inline bool validMediaImportArchiveProof(const std::string& value)
{
    const std::string prefix(kMediaImportArchiveProofPrefix);
    return value.rfind(prefix, 0) == 0 &&
        validMediaImportProofDigest(value.substr(prefix.size()));
}

// Source and archive are independent identities; a fixed legacy source ID
// (even if it happens to start with scan_) cannot substitute for them.
inline std::string mediaImportFailureEvidence(const std::string& archive,
    const std::string& source)
{
    if (!validMediaImportArchiveProof(archive) ||
        !validMediaImportSourceEvidence(source)) return {};
    return archive + "|" + source;
}

inline bool validMediaImportFailureEvidence(const std::string& evidence)
{
    const auto split = evidence.find('|');
    return split != std::string::npos &&
        validMediaImportArchiveProof(evidence.substr(0, split)) &&
        validMediaImportSourceEvidence(evidence.substr(split + 1));
}

// The source and archive digests follow the ID, so legacy source-only Agents cannot
// accidentally respond to a V2 token (they require the last field as ID).
inline bool parseMediaImportArchiveProbe(const std::string& token,
    std::string& sourceId, std::string& archiveProof)
{
    sourceId.clear();
    archiveProof.clear();
    if (token.rfind("v2|", 0) != 0) return false;
    const auto first = token.find('|', 3);
    if (first == std::string::npos ||
        !validMediaImportProofDigest(token.substr(3, first - 3))) return false;
    const auto second = token.find('|', first + 1);
    if (second == std::string::npos) return false;
    const auto id = token.substr(first + 1, second - first - 1);
    const auto proof = token.substr(second + 1);
    if (id.size() != 37 || id.rfind("scan_", 0) != 0 ||
        !std::all_of(id.begin() + 5, id.end(), [](unsigned char ch) {
            return (ch >= 'a' && ch <= 'f') || (ch >= '0' && ch <= '9');
        }) || !validMediaImportFailureEvidence(proof)) return false;
    sourceId = id;
    archiveProof = proof;
    return true;
}

// Only the new worker's pre-publication evidence can bind an archive.
// Keep existing detailed failure categories, not generic worker_failed.
inline bool mediaImportPrePublicationDiagnostic(const std::string& value)
{
    const std::string prefix = "media_import_failure:";
    // The code alone is not evidence; callers must still validate the
    // nonce-bound archive/source receipt, and fresh inventory readback.
    return (value.compare(0, prefix.size(), prefix) == 0 &&
            importWorkerDetailedFailure(value.substr(prefix.size()))) ||
        value == "media_import_failure:pre_publication_failed" ||
        value == "media_import_failure:ffmpeg_failed" ||
        value == "media_import_failure:ffmpeg_timeout" ||
        value == "media_import_failure:vdr_index_failed" ||
        value == "media_import_failure:worker_launch_failed" ||
        value == "media_import_failure:vdr_incompatible_video_profile" ||
        value == "media_import_failure:invalid_media_encoding_settings";
}

// The pinned worker stopped while taking the per-video-root lock: before
// staging, ffmpeg and publication. With its nonce-bound receipt this attempt
// is a confirmed no-effect failure and needs no archive scan.
inline bool mediaImportNotStartedDiagnostic(const std::string& value)
{
    for (const char* reason : {
             "import_lock_busy", "import_lock_permission_denied",
             "import_lock_read_only", "import_lock_open_failed",
             "import_lock_acquire_failed"})
        if (value == std::string("media_import_failure:") + reason) return true;
    return false;
}

// Retain the original recording proof, adding an independently checked
// local source snapshot only for imports produced by the new Agent.
inline std::string mediaImportResultEvidence(
    const std::string& recording, const std::string& source)
{
    if (!validRecordingPathEvidence(recording) ||
        !validMediaImportSourceEvidence(source)) return {};
    return recording + "|" + source;
}

inline bool parseMediaImportResultEvidence(
    const std::string& input, std::string& recording,
    std::string& source)
{
    recording.clear();
    source.clear();
    if (validRecordingPathEvidence(input)) {
        recording = input; // Old journal entries remain readback-compatible.
        return true;
    }
    const auto split = input.find('|');
    if (split == std::string::npos ||
        input.find('|', split + 1) != std::string::npos) return false;
    recording = input.substr(0, split);
    source = input.substr(split + 1);
    if (validRecordingPathEvidence(recording) &&
        validMediaImportSourceEvidence(source)) return true;
    recording.clear();
    source.clear();
    return false;
}

// Core refresh scheduling accepts both the historical recording-only proof
 // and the current recording+source snapshot. Final success still requires a
 // fresh independent native VDR recording-cache readback.
inline bool validMediaImportResultRecordingEvidence(const std::string& input)
{
    std::string recording, source;
    return parseMediaImportResultEvidence(input, recording, source);
}

} // namespace vdrsuite::mediatools
