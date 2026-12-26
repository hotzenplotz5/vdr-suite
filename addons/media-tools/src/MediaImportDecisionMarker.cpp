#include "MediaImportDecisionMarker.h"
#include "MediaFileOpClient.h"
#include "MediaImportRecordingEvidence.h"

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cctype>
#include <fcntl.h>
#include <filesystem>
#include <string>
#include <utility>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <linux/fs.h>
#include <unistd.h>
#include <vector>

namespace vdrsuite::mediatools {
namespace {
class Fd {
public:
    explicit Fd(int value = -1) : value_(value) {}
    ~Fd() { if (value_ >= 0) ::close(value_); }
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    Fd(Fd&& other) noexcept : value_(other.value_) { other.value_ = -1; }
    Fd& operator=(Fd&& other) noexcept {
        if (this != &other) {
            if (value_ >= 0) ::close(value_);
            value_ = other.value_;
            other.value_ = -1;
        }
        return *this;
    }
    int get() const { return value_; }
private:
    int value_;
};

bool safeAbsolute(const std::filesystem::path& path)
{
    if (!path.is_absolute() || path.lexically_normal() != path ||
        path.string().size() > 4096 || path.string().find('\0') != std::string::npos)
        return false;
    for (const auto& p : path)
        if (p == "." || p == "..") return false;
    return true;
}

bool insideRoot(const std::filesystem::path& root,
                const std::filesystem::path& child)
{
    if (!safeAbsolute(root) || !safeAbsolute(child) || root == child)
        return false;
    const auto relative = child.lexically_relative(root);
    if (relative.empty() || relative == "." || relative.is_absolute())
        return false;
    for (const auto& part : relative)
        if (part == ".." || part == ".") return false;
    return true;
}

Fd openDirectoryWithoutSymlinks(const std::filesystem::path& absolute,
                                MediaImportCleanupDiagnostic* diagnostic = nullptr)
{
    Fd current(::open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
    if (current.get() < 0) {
        if (diagnostic) *diagnostic = {"open_root", errno};
        return Fd{};
    }
    if (!safeAbsolute(absolute)) return Fd{};
    for (const auto& part : absolute.relative_path()) {
        if (part.empty()) continue;
        Fd next(::openat(current.get(), part.c_str(),
                         O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
        if (next.get() < 0) {
            if (diagnostic) *diagnostic = {"open_directory", errno};
            return Fd{};
        }
        current = std::move(next);
    }
    return current;
}

bool sameIdentity(const struct stat& st, const LocalMediaImportSource& src)
{
    return S_ISREG(st.st_mode) && st.st_nlink == 1 &&
        static_cast<std::uint64_t>(st.st_dev) == src.sourceDevice &&
        static_cast<std::uint64_t>(st.st_ino) == src.sourceInode &&
        st.st_size >= 0 &&
        static_cast<std::uintmax_t>(st.st_size) == src.sourceBytes &&
        st.st_mtim.tv_sec == src.sourceMtimeSeconds &&
        st.st_mtim.tv_nsec == src.sourceMtimeNanoseconds;
}

bool safeExtension(const std::string& extension)
{
    return extension == ".mkv" || extension == ".mp4" ||
        extension == ".ts" || extension == ".mov" ||
        extension == ".avi" || extension == ".webm" ||
        extension == ".m4v" || extension == ".php";
}

bool markedBefore(const std::string& stem)
{
    const auto has = [&](const char* marker) {
        const std::string text(marker);
        return stem.size() >= text.size() &&
            stem.compare(stem.size() - text.size(), text.size(), text) == 0;
    };
    return has(".pc_encode") || has(".skipped") || has(".duplicate");
}

std::optional<std::vector<std::string>> askHelper(
    const char* operation, const LocalMediaImportSource& s)
{
    return fileop::call({"1", operation, s.sourceRoot.string(), s.videoRoot.string(),
        s.sourceFile.string(), std::to_string(s.sourceDevice),
        std::to_string(s.sourceInode), std::to_string(s.sourceBytes),
        std::to_string(s.sourceMtimeSeconds),
        std::to_string(s.sourceMtimeNanoseconds), "end"});
}

struct RenameFallbackResult {
    long status = -1;
    bool usedFallback = false;
    bool rollbackFailed = false;
};

RenameFallbackResult renameNoReplace(int directory, const char* before, const char* after)
{
    if (::syscall(SYS_renameat2, directory, before, directory, after,
                  RENAME_NOREPLACE) == 0)
        return {0, false, false};
    if (errno != EINVAL && errno != ENOSYS && errno != EOPNOTSUPP)
        return {-1, false, false};
    if (::linkat(directory, before, directory, after, 0) != 0)
        return {-1, true, false};
    if (::unlinkat(directory, before, 0) == 0)
        return {0, true, false};
    const int error = errno;
    struct stat beforeSt{}, afterSt{};
    const bool beforeExists = ::fstatat(directory, before, &beforeSt, AT_SYMLINK_NOFOLLOW) == 0;
    const bool afterExists = ::fstatat(directory, after, &afterSt, AT_SYMLINK_NOFOLLOW) == 0;
    bool rollbackFailed = false;
    if (beforeExists && afterExists && beforeSt.st_dev == afterSt.st_dev &&
        beforeSt.st_ino == afterSt.st_ino && afterSt.st_nlink >= 2) {
        if (::unlinkat(directory, after, 0) != 0) rollbackFailed = true;
    } else {
        rollbackFailed = true;
    }
    errno = rollbackFailed ? EIO : error;
    return {-1, true, rollbackFailed};
}

const char* knownStep(const std::string& step)
{
    for (const char* known : {"validation", "open_root", "open_directory",
             "open_source", "fstat", "opened_identity", "flock", "fstatat",
             "path_identity", "unlinkat", "directory_fsync", "complete"})
        if (step == known) return known;
    return "helper";
}
} // namespace


MediaImportCleanupOutcome cleanupMediaImportSourceImpl(
    const LocalMediaImportSource& source, const std::string& sourceEvidence,
    bool markedDuplicate, MediaImportCleanupDiagnostic* diagnostic)
{
    if (diagnostic) *diagnostic = {};
    using Outcome = MediaImportCleanupOutcome;
    const auto report = [diagnostic](const char* step, int error, Outcome outcome,
                                     bool unlinked = false) {
        if (diagnostic) *diagnostic = {step, error, unlinked};
        return outcome;
    };
    const auto failed = [&](const char* step, int error) {
        return report(step, error, error == ENOENT ? Outcome::alreadyAbsent : Outcome::failed);
    };
    if (!validMediaImportSourceEvidence(sourceEvidence) ||
        !insideRoot(source.sourceRoot, source.sourceFile) ||
        !safeAbsolute(source.videoRoot) ||
        source.sourceDevice == 0 || source.sourceInode == 0 ||
        source.sourceBytes == 0 ||
        mediaImportSourceEvidence(
            source.sourceFile, source.sourceDevice, source.sourceInode,
            source.sourceBytes, source.sourceMtimeSeconds,
            source.sourceMtimeNanoseconds) != sourceEvidence)
        return MediaImportCleanupOutcome::notPerformed;

    const auto name = source.sourceFile.filename().string();
    std::string extension = source.sourceFile.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::string stem = source.sourceFile.stem().string();
    std::transform(stem.begin(), stem.end(), stem.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const std::string duplicateSuffix = ".duplicate";
    const bool isDuplicate = stem.size() > duplicateSuffix.size() &&
        stem.compare(stem.size() - duplicateSuffix.size(),
                     duplicateSuffix.size(), duplicateSuffix) == 0;
    if (name.empty() || name.front() == '.' ||
        !safeExtension(extension) ||
        (markedDuplicate ? !isDuplicate : markedBefore(stem)))
        return MediaImportCleanupOutcome::notPerformed;

    Fd directory = openDirectoryWithoutSymlinks(
        source.sourceFile.parent_path(), diagnostic);
    if (directory.get() < 0) return MediaImportCleanupOutcome::notPerformed;
    Fd input(::openat(directory.get(), name.c_str(),
        O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW));
    if (input.get() < 0) return failed("open_source", errno);

    struct stat opened{}, atName{};
    if (::fstat(input.get(), &opened) != 0)
        return report("fstat", errno, Outcome::notPerformed);
    if (!sameIdentity(opened, source))
        return report("opened_identity", 0, Outcome::notPerformed);
    if (::flock(input.get(), LOCK_EX | LOCK_NB) != 0)
        return report("flock", errno, Outcome::notPerformed);
    // Same inode, device, bytes and nanosecond mtime at both the opened fd
    // and pathname. A replaced basename or configured source ID is not a
    // deletion permit.
    if (::fstatat(directory.get(), name.c_str(), &atName,
                  AT_SYMLINK_NOFOLLOW) != 0)
        return failed("fstatat", errno);
    if (!sameIdentity(atName, source))
        return report("path_identity", 0, Outcome::notPerformed);
    if (::unlinkat(directory.get(), name.c_str(), 0) != 0) {
        const int error = errno;
        if (!fileop::refused(error)) return failed("unlinkat", error);
        input = Fd{};
        const auto answer = askHelper(
            markedDuplicate ? "delete_duplicate" : "delete", source);
        if (!answer) return failed("unlinkat", error);
        if (answer->empty()) return report("helper_disconnect", EIO, Outcome::failed, false);
        if (answer->size() == 1 && (*answer)[0] == "denied")
            return failed("unlinkat", error);
        if (answer->size() != 4) return report("helper", EIO, Outcome::failed);
        return report(knownStep((*answer)[1]), std::atoi((*answer)[2].c_str()),
            static_cast<Outcome>(std::atoi((*answer)[0].c_str())),
            (*answer)[3] == "1");
    }
    if (::fsync(directory.get()) != 0)
        return report("directory_fsync", errno, Outcome::failed, true);
    return report("complete", 0, Outcome::removed, true);
}

MediaImportCleanupOutcome cleanupMediaImportSource(
    const LocalMediaImportSource& source, const std::string& evidence,
    MediaImportCleanupDiagnostic* diagnostic)
{
    return cleanupMediaImportSourceImpl(source, evidence, false, diagnostic);
}
MediaImportCleanupOutcome cleanupConfirmedDuplicateSource(
    const LocalMediaImportSource& source, const std::string& evidence,
    MediaImportCleanupDiagnostic* diagnostic)
{
    return cleanupMediaImportSourceImpl(source, evidence, true, diagnostic);
}

MediaImportMarkerOutcome markMediaImportSource(
    const LocalMediaImportSource& source,
    MediaImportMarkerDecision decision)
{
    namespace fs = std::filesystem;
    if (!insideRoot(source.sourceRoot, source.sourceFile) ||
        !safeAbsolute(source.videoRoot) ||
        !safeAbsolute(source.sourceFile.parent_path()) ||
        source.sourceDevice == 0 || source.sourceInode == 0 ||
        source.sourceBytes == 0 ||
        (decision != MediaImportMarkerDecision::desktop &&
         decision != MediaImportMarkerDecision::skip &&
         decision != MediaImportMarkerDecision::duplicate &&
         decision != MediaImportMarkerDecision::release))
        return MediaImportMarkerOutcome::rejected;

    const fs::path filename = source.sourceFile.filename();
    const std::string beforeName = filename.string();
    std::string extension = filename.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
        [](unsigned char ch) {
            return static_cast<char>(ch >= 'A' && ch <= 'Z' ? ch + 32 : ch);
        });
    std::string stem = filename.stem().string();
    std::transform(stem.begin(), stem.end(), stem.begin(),
        [](unsigned char ch) {
            return static_cast<char>(ch >= 'A' && ch <= 'Z' ? ch + 32 : ch);
        });
    const bool release = decision == MediaImportMarkerDecision::release;
    const std::string originalStem = filename.stem().string();
    std::string matchedMarker;
    for (const char* candidate : {".pc_encode", ".skipped", ".duplicate"}) {
        const std::string marker(candidate);
        if (stem.size() >= marker.size() &&
            stem.compare(stem.size() - marker.size(), marker.size(), marker) == 0) {
            matchedMarker = marker;
            break;
        }
    }
    if (!safeExtension(extension) || beforeName.empty() ||
        beforeName.front() == '.' ||
        beforeName.find_first_of("\r\n\t") != std::string::npos ||
        (release ? matchedMarker.empty() : !matchedMarker.empty()))
        return MediaImportMarkerOutcome::rejected;
    const std::string baseStem = release
        ? originalStem.substr(0, originalStem.size() - matchedMarker.size())
        : originalStem;
    std::string checkedStem = baseStem;
    std::transform(checkedStem.begin(), checkedStem.end(), checkedStem.begin(),
        [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    if (baseStem.empty() || baseStem.front() == '.' ||
        markedBefore(checkedStem))
        return MediaImportMarkerOutcome::rejected;
    const std::string suffix = release ? "" :
        decision == MediaImportMarkerDecision::desktop ? ".pc_encode" :
        decision == MediaImportMarkerDecision::duplicate ? ".duplicate" : ".skipped";
    const std::string afterName =
        baseStem + suffix + filename.extension().string();
    if (afterName.size() > 255 || afterName == beforeName)
        return MediaImportMarkerOutcome::rejected;

    // Open every ancestor with O_NOFOLLOW. The source is fixed by dev/inode,
    // size and mtime from the independently resolved backend inventory.
    Fd directory = openDirectoryWithoutSymlinks(source.sourceFile.parent_path());
    if (directory.get() < 0)
        return MediaImportMarkerOutcome::rejected;
    Fd input(::openat(directory.get(), beforeName.c_str(),
        O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW));
    struct stat first{}, fresh{};
    if (input.get() < 0 || ::fstat(input.get(), &first) != 0 ||
        !sameIdentity(first, source) ||
        ::flock(input.get(), LOCK_EX | LOCK_NB) != 0 ||
        ::fstatat(directory.get(), beforeName.c_str(), &fresh,
                  AT_SYMLINK_NOFOLLOW) != 0 ||
        !sameIdentity(fresh, source))
        return MediaImportMarkerOutcome::rejected;

    // The target is in the SAME directory. RENAME_NOREPLACE means neither a
    // pre-existing skipped item nor a symlink nor a duplicate is overwritten.
    RenameFallbackResult renameRes = renameNoReplace(
        directory.get(), beforeName.c_str(), afterName.c_str());
    if (renameRes.status != 0 && fileop::refused(errno)) {
        input = Fd{};
        const auto answer = askHelper(
            decision == MediaImportMarkerDecision::desktop ? "desktop" :
            decision == MediaImportMarkerDecision::skip ? "skip" :
            decision == MediaImportMarkerDecision::duplicate ? "duplicate" : "release",
            source);
        if (!answer) return MediaImportMarkerOutcome::rejected;
        if (answer->empty()) return MediaImportMarkerOutcome::outcomeUnknown;
        if (answer->size() == 1 && (*answer)[0] == "denied")
            return MediaImportMarkerOutcome::rejected;
        return answer->size() == 1
            ? static_cast<MediaImportMarkerOutcome>(std::atoi((*answer)[0].c_str()))
            : MediaImportMarkerOutcome::outcomeUnknown;
    }
    if (renameRes.status != 0) {
        if (renameRes.rollbackFailed || errno == EINTR || errno == EIO)
            return MediaImportMarkerOutcome::outcomeUnknown;
        return MediaImportMarkerOutcome::rejected;
    }
    const bool found = ::fstatat(directory.get(), afterName.c_str(), &fresh,
                                 AT_SYMLINK_NOFOLLOW) == 0;
    if (!found || ::fsync(directory.get()) != 0)
        return MediaImportMarkerOutcome::outcomeUnknown;
    if (!sameIdentity(fresh, source)) {
        // Only tolerate FUSE link+unlink st_nlink==2 when no extra hardlink
        // existed before (first.st_nlink == 1) and all other identity fields match.
        const bool fallbackTolerated = renameRes.usedFallback &&
            first.st_nlink == 1 && fresh.st_nlink == 2 &&
            S_ISREG(fresh.st_mode) &&
            fresh.st_dev == source.sourceDevice &&
            fresh.st_ino == source.sourceInode &&
            static_cast<std::uintmax_t>(fresh.st_size) == source.sourceBytes &&
            fresh.st_mtim.tv_sec == source.sourceMtimeSeconds &&
            fresh.st_mtim.tv_nsec == source.sourceMtimeNanoseconds;
        if (!fallbackTolerated)
            return MediaImportMarkerOutcome::outcomeUnknown;
    }
    return MediaImportMarkerOutcome::marked;
}
} // namespace vdrsuite::mediatools
