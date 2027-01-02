#include "MediaImport.h"

#include <map>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <fstream>
#include <cstdint>
#include <limits>
#include <memory>
#include <poll.h>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/vfs.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/xattr.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <signal.h>
#include <linux/fs.h>

namespace vdrsuite::mediatools {
namespace {

constexpr auto kMiB = std::uint64_t{1024} * 1024;
constexpr auto kMaxProcessOutput = std::size_t{4096};
// Capture ceiling; individual probes keep their own tighter checks.
constexpr auto kMaxCapturedOutput = std::size_t{1} << 20;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

bool isChild(const fs::path& root, const fs::path& candidate) {
    auto a = root.begin();
    auto b = candidate.begin();
    for (; a != root.end() && b != candidate.end(); ++a, ++b) {
        if (*a != *b) return false;
    }
    return a == root.end() && b != candidate.end();
}

bool isChildOrEqual(const fs::path& root, const fs::path& candidate) {
    return root == candidate || isChild(root, candidate);
}

void rejectSymlinkComponents(const fs::path& path) {
    fs::path current;
    for (const auto& part : path) {
        current /= part;
        require(!fs::is_symlink(fs::symlink_status(current)),
                "symlinked path component is prohibited");
    }
}

fs::path checkedRoot(const fs::path& root) {
    require(root.is_absolute() && root.lexically_normal() == root,
            "root must be an absolute normalized directory");
    rejectSymlinkComponents(root);
    require(fs::is_directory(root), "configured root is not a directory");
    return fs::canonical(root);
}

std::string safeTitle(const std::string& original) {
    std::string title;
    title.reserve(std::min<std::size_t>(original.size(), 120));
    for (const unsigned char c : original) {
        if (title.size() >= 120) break;
        if (c < 32 || c == 127) continue;
        if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' ||
            c == '"' || c == '<' || c == '>' || c == '|') {
            title.push_back('_');
        } else {
            title.push_back(static_cast<char>(c));
        }
    }
    while (!title.empty() && (title.front() == '.' || title.front() == ' ')) title.erase(title.begin());
    while (!title.empty() && (title.back() == '.' || title.back() == ' ')) title.pop_back();
    require(!title.empty() && title != "." && title != "..", "invalid filename title");
    return title;
}

struct Signature {
    dev_t device{};
    ino_t inode{};
    off_t size{};
    std::int64_t seconds{};
    long nanoseconds{};
};

Signature signature(const fs::path& path) {
    struct stat st{};
    require(::lstat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0,
            "source changed or is not a nonempty regular file");
    return {st.st_dev, st.st_ino, st.st_size, st.st_mtim.tv_sec, st.st_mtim.tv_nsec};
}

bool same(const Signature& a, const Signature& b) {
    return a.device == b.device && a.inode == b.inode && a.size == b.size &&
           a.seconds == b.seconds && a.nanoseconds == b.nanoseconds;
}

bool containsRecording(const fs::path& titleDirectory) {
    if (!fs::exists(titleDirectory)) return false;
    require(!fs::is_symlink(fs::symlink_status(titleDirectory)) &&
            fs::is_directory(titleDirectory), "invalid existing title directory");
    for (const auto& item : fs::directory_iterator(titleDirectory)) {
        if (item.path().extension() == ".rec")
            return true; // Conservative: even an incomplete .rec counts as a duplicate.
    }
    return false;
}

std::string recordingLeaf() {
    std::time_t now = std::time(nullptr);
    std::tm local{};
    require(::localtime_r(&now, &local) != nullptr, "localtime failed");
    char buffer[64]{};
    require(std::strftime(buffer, sizeof(buffer), "%Y-%m-%d.%H.%M.1-0.rec", &local) != 0,
            "date formatting failed");
    return buffer;
}

bool nonemptyRegular(const fs::path& path) {
    const auto status = fs::symlink_status(path);
    return fs::is_regular_file(status) && fs::file_size(path) > 0;
}

struct StageCleanup {
    fs::path path;
    ~StageCleanup() {
        if (!path.empty()) {
            std::error_code ec;
            fs::remove_all(path, ec);
        }
    }
};

struct FdGuard {
    int fd;
    explicit FdGuard(int value) : fd(value) {}
    ~FdGuard() { if (fd >= 0) ::close(fd); }
    FdGuard(const FdGuard&) = delete;
    FdGuard& operator=(const FdGuard&) = delete;
};

// Publication permissions are a property of the native target, not the
// intentionally restrictive Agent process umask. Keep temporary input and
// staging private; only newly created title folders and verified .rec output
// inherit the current destination's directory policy. Linux default POSIX
// ACLs, when present, are the explicit native creation policy.
constexpr const char* kDefaultAcl = "system.posix_acl_default";
constexpr const char* kAccessAcl = "system.posix_acl_access";

bool absentAcl(int error) {
    return error == ENODATA || error == ENOTSUP || error == EOPNOTSUPP;
}

bool removeInheritedAcl(int fd, const char* name) {
    return ::fremovexattr(fd, name) == 0 || absentAcl(errno);
}

struct PublicationPermissions {
    mode_t directoryMode = 0700;
    mode_t fileMode = 0600;
    gid_t group{};
    std::vector<char> defaultAcl;
    bool available = false;
};

PublicationPermissions publicationPermissions(const fs::path& parent) {
    PublicationPermissions policy;
    FdGuard fd(::open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (fd.fd < 0) return policy;
    struct stat st{};
    if (::fstat(fd.fd, &st) != 0) return policy;
    policy.group = (st.st_mode & S_ISGID) ? st.st_gid : ::getegid();
    // Without an explicit inherited ACL, use the containing native media
    // directory's sharing bits. Do not copy execute bits onto media files.
    // A writable public parent is not authority for world-writable media.
    // An explicit default ACL, if present, takes precedence over this fallback.
    policy.directoryMode = 0700 | (st.st_mode & (S_ISGID | 0075));
    policy.fileMode = 0600 | (st.st_mode & 0064);
    const ssize_t size = ::fgetxattr(fd.fd, kDefaultAcl, nullptr, 0);
    if (size < 0) {
        if (!absentAcl(errno)) return policy;
    } else if (size > 0) {
        policy.defaultAcl.resize(static_cast<std::size_t>(size));
        if (::fgetxattr(fd.fd, kDefaultAcl, policy.defaultAcl.data(),
                       policy.defaultAcl.size()) != size) return policy;
    }
    policy.available = true;
    return policy;
}

bool applyPublicationPermissions(int fd, const PublicationPermissions& policy,
                                 bool directory) {
    if (!policy.available) return false;
    struct stat st{};
    if (::fstat(fd, &st) != 0) return false;
    // The staging filesystem can have a different setgid parent. Never
    // widen group rights on an unrelated inherited group.
    if (st.st_gid != policy.group && ::fchown(fd, static_cast<uid_t>(-1), policy.group) != 0)
        return false;
    if (policy.defaultAcl.empty()) {
        // An ACL inherited from the video root must not be reactivated by
        // chmod if the actual destination has a different native policy.
        if (directory && !removeInheritedAcl(fd, kDefaultAcl)) return false;
        if (!removeInheritedAcl(fd, kAccessAcl)) return false;
        return ::fchmod(fd, directory ? policy.directoryMode : policy.fileMode) == 0;
    }
    if (directory &&
        ::fsetxattr(fd, kDefaultAcl, policy.defaultAcl.data(),
                    policy.defaultAcl.size(), 0) != 0) return false;
    if (::fsetxattr(fd, kAccessAcl, policy.defaultAcl.data(),
                   policy.defaultAcl.size(), 0) != 0) return false;
    if (::fstat(fd, &st) != 0) return false;
    // Limit a native default ACL as mkdir(0777)/open(0666) would.
    const mode_t mode = directory
        ? (st.st_mode & 0777) | (policy.directoryMode & S_ISGID)
        : st.st_mode & 0666;
    return ::fchmod(fd, mode) == 0;
}

void applyNewTitlePermissions(const fs::path& path) {
    const auto policy = publicationPermissions(path.parent_path());
    FdGuard fd(::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (fd.fd < 0 || !applyPublicationPermissions(fd.fd, policy, true))
        std::fprintf(stderr, "media import: cannot inherit native title permissions\n");
}

void applyRecordingPublicationPermissions(const fs::path& staged,
                                           const fs::path& parent) {
    const auto policy = publicationPermissions(parent);
    FdGuard dir(::open(staged.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (dir.fd < 0 || !policy.available) {
        std::fprintf(stderr, "media import: native recording permissions unavailable\n");
        return;
    }
    // Apply permissions before the atomic rename, while the outer 0700
    // stage still prevents access. No traversal of existing recordings.
    for (const auto& entry : fs::directory_iterator(staged)) {
        const auto name = entry.path().filename().string();
        if (!fs::is_regular_file(entry.symlink_status())) continue;
        FdGuard file(::openat(dir.fd, name.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK));
        if (file.fd < 0) continue;
        struct stat st{};
        if (::fstat(file.fd, &st) != 0 || !S_ISREG(st.st_mode)) continue;
        // The Suite-private identity sidecar is not native recording data.
        if (name == ".vdr-suite-import-origin") {
            (void)::fchmod(file.fd, 0600);
            continue;
        }
        if (!applyPublicationPermissions(file.fd, policy, false))
            std::fprintf(stderr, "media import: cannot inherit native file permissions\n");
    }
    if (!applyPublicationPermissions(dir.fd, policy, true))
        std::fprintf(stderr, "media import: cannot inherit native recording permissions\n");
}

[[noreturn]] void throwPromotionError(int error) {
    switch (error) {
    case ENOSYS: case EINVAL: case EOPNOTSUPP:
        throw std::runtime_error("recording promotion unsupported or invalid");
    case EACCES: case EPERM:
        throw std::runtime_error("recording promotion permission denied");
    case EEXIST: case ENOTEMPTY: case EISDIR: case ENOTDIR:
        throw std::runtime_error("recording promotion destination exists");
    case EXDEV:
        throw std::runtime_error("recording promotion crosses filesystems");
    case EROFS:
        throw std::runtime_error("recording promotion read-only filesystem");
    case ENOSPC:
        throw std::runtime_error("recording promotion no space");
    default:
        throw std::runtime_error("atomic non-overwriting recording promotion failed");
    }
}

// POSIX fallback: the existing per-video-root import flock excludes other
// Suite imports. mkdir reserves the exact leaf without replacing anything,
// including an empty pre-existing directory or symlink. POSIX rename can
// then replace ONLY an empty directory, not an actual populated recording.
// Never use exists()+unconditional rename onto an unreserved destination.
// A non-cooperating writer with access to the parent can still replace an
// empty reservation in the interval between the identity check and rename;
// POSIX has no general conditional directory rename on these filesystems.
void promoteImportRecording(const fs::path& staged, const fs::path& destination) {
    if (::syscall(SYS_renameat2, AT_FDCWD, staged.c_str(), AT_FDCWD,
                  destination.c_str(), RENAME_NOREPLACE) == 0) return;
    const int nativeError = errno;
    if (nativeError != ENOSYS && nativeError != EINVAL &&
        nativeError != EOPNOTSUPP) throwPromotionError(nativeError);

    // Check parent filesystem before creating a visible empty reservation.
    struct stat sourceStat{}, parentStat{};
    if (::lstat(staged.c_str(), &sourceStat) != 0) throwPromotionError(errno);
    if (::stat(destination.parent_path().c_str(), &parentStat) != 0)
        throwPromotionError(errno);
    if (sourceStat.st_dev != parentStat.st_dev) throwPromotionError(EXDEV);
    if (::mkdir(destination.c_str(), 0700) != 0) throwPromotionError(errno);

    // Do not clean up arbitrary paths recursively. Keep the reservation FD
    // open to prevent inode reuse during the identity check and cleanup.
    FdGuard reserved(::open(destination.c_str(),
                           O_PATH | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (reserved.fd < 0) throwPromotionError(errno);
    struct stat identity{};
    if (::fstat(reserved.fd, &identity) != 0) throwPromotionError(errno);
    const auto stillReserved = [&]() {
        struct stat current{};
        return ::lstat(destination.c_str(), &current) == 0 &&
            S_ISDIR(current.st_mode) && current.st_dev == identity.st_dev &&
            current.st_ino == identity.st_ino;
    };
    if (!stillReserved()) throwPromotionError(EEXIST);
    if (::rename(staged.c_str(), destination.c_str()) == 0) return;
    const int fallbackError = errno;
    // rmdir cannot delete populated recordings; never remove a changed inode.
    if (stillReserved()) (void)::rmdir(destination.c_str());
    throwPromotionError(fallbackError);
}

// VDR reads <videoRoot>/.update with *whole-second* timestamps. Its
// cRecordings::NeedsUpdate() compares lastUpdate < st_mtime, while a scanner
// sets lastUpdate = time(NULL). Touching .update immediately after an external
// publish can therefore be invisible when VDR scanned in that same second.
// Advance into the next real second before notifying, without using a future
// timestamp. No second queue, external svdrpsend tool, or service is needed.
// A notification failure cannot undo the committed recording; Core still
// requires independent recording readback before reporting success.
void notifyVdrRecordingsChanged(const fs::path& videoRoot)
{
    const std::time_t publishedSecond = std::time(nullptr);
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::seconds(3);
    while (std::time(nullptr) <= publishedSecond &&
           std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(20));

    if (std::time(nullptr) <= publishedSecond)
        std::fprintf(stderr, "Media Import: clock did not advance to next VDR refresh second\n");

    const fs::path marker = videoRoot / ".update";
    FdGuard fd(::open(marker.c_str(),
                      O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0644));
    if (fd.fd < 0 || ::futimens(fd.fd, nullptr) != 0)
        std::fprintf(stderr, "Media Import: VDR recording refresh notification failed: %s\n",
                     std::strerror(errno));
}

// Copy the exact opened source into private backend-local staging. Both media
// subprocesses operate exclusively on this snapshot, never on a pathname
// that an external importer can swap between probe and remux.
void stageVerifiedSource(const ImportPlan& plan, const Signature& expected,
                         const fs::path& destination) {
    FdGuard input(::open(plan.sourceFile.c_str(),
                         O_RDONLY | O_NOFOLLOW | O_CLOEXEC));
    require(input.fd >= 0, "cannot open source for private staging");
    struct stat initial{};
    require(::fstat(input.fd, &initial) == 0 && S_ISREG(initial.st_mode) &&
            same(expected, {initial.st_dev, initial.st_ino, initial.st_size,
                            initial.st_mtim.tv_sec, initial.st_mtim.tv_nsec}),
            "source identity changed before snapshot");
    FdGuard output(::open(destination.c_str(),
                          O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC,
                          0600));
    require(output.fd >= 0, "cannot create private source snapshot");
    // Fewer read/write syscalls for gigabyte-sized source snapshots; the
    // existing per-byte copy count, source identity and fsync checks stay.
    std::vector<char> buffer(1024U * 1024U);
    std::uintmax_t copied = 0;
    while (true) {
        const ssize_t amount = ::read(input.fd, buffer.data(), buffer.size());
        if (amount < 0 && errno == EINTR) continue;
        require(amount >= 0, "source snapshot read failed");
        if (amount == 0) break;
        require(copied + static_cast<std::uintmax_t>(amount) <= plan.sourceBytes,
                "source grew during snapshot");
        std::size_t offset = 0;
        while (offset < static_cast<std::size_t>(amount)) {
            const ssize_t written = ::write(output.fd, buffer.data() + offset,
                static_cast<std::size_t>(amount) - offset);
            if (written < 0 && errno == EINTR) continue;
            require(written > 0, "source snapshot write failed");
            offset += static_cast<std::size_t>(written);
        }
        copied += static_cast<std::uintmax_t>(amount);
    }
    struct stat after{};
    require(copied == plan.sourceBytes && ::fstat(input.fd, &after) == 0 &&
            same(expected, {after.st_dev, after.st_ino, after.st_size,
                            after.st_mtim.tv_sec, after.st_mtim.tv_nsec}),
            "source changed during snapshot");
    require(::fsync(output.fd) == 0, "cannot sync source snapshot");
}


std::optional<std::string> readOptionalSidecar(const fs::path& file,
                                               std::size_t maxBytes) {
    // The adjacent sidecar is never taken from a browser or an Agent payload.
    // Absence is fine, but a symlink, special file or oversized sidecar is not.
    if (!fs::exists(fs::symlink_status(file))) return std::nullopt;
    FdGuard input(::open(file.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC));
    require(input.fd >= 0, "cannot open trusted adjacent sidecar");
    struct stat before{}, after{};
    require(::fstat(input.fd, &before) == 0 && S_ISREG(before.st_mode) &&
            before.st_size >= 0 &&
            static_cast<std::uint64_t>(before.st_size) <= maxBytes,
            "invalid sidecar type or size");
    std::string content;
    content.reserve(static_cast<std::size_t>(before.st_size));
    std::array<char, 8192> bytes{};
    while (true) {
        const ssize_t amount = ::read(input.fd, bytes.data(), bytes.size());
        if (amount < 0 && errno == EINTR) continue;
        require(amount >= 0 && content.size() +
                static_cast<std::size_t>(amount) <= maxBytes,
                "sidecar changed or grew beyond limit");
        if (amount == 0) break;
        content.append(bytes.data(), static_cast<std::size_t>(amount));
    }
    require(::fstat(input.fd, &after) == 0 &&
            same({before.st_dev, before.st_ino, before.st_size,
                  before.st_mtim.tv_sec, before.st_mtim.tv_nsec},
                 {after.st_dev, after.st_ino, after.st_size,
                  after.st_mtim.tv_sec, after.st_mtim.tv_nsec}),
            "sidecar changed during reading");
    return content;
}

std::string xmlText(const std::string& xml, const std::string& name) {
    const std::string open = "<" + name + ">";
    const std::string close = "</" + name + ">";
    const auto first = xml.find(open);
    if (first == std::string::npos) return {};
    const auto start = first + open.size();
    const auto end = xml.find(close, start);
    require(end != std::string::npos && end - start <= 4096,
            "malformed or excessively long NFO field");
    std::string raw = xml.substr(start, end - start);
    require(raw.find('<') == std::string::npos,
            "nested markup in NFO field is unsupported");
    std::string result;
    for (std::size_t i = 0; i < raw.size();) {
        if (raw[i] != '&') {
            const unsigned char ch = static_cast<unsigned char>(raw[i++]);
            result.push_back(ch < 32 || ch == 127 ? ' ' : static_cast<char>(ch));
            continue;
        }
        bool matched = false;
        for (const auto& entity : {
                std::pair<const char*, char>{"&amp;", '&'},
                {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'},
                {"&apos;", '\''}}) {
            const std::string value(entity.first);
            if (raw.compare(i, value.size(), value) == 0) {
                result.push_back(entity.second);
                i += value.size();
                matched = true;
                break;
            }
        }
        require(matched, "unsupported NFO entity");
    }
    const auto firstCharacter = result.find_first_not_of(' ');
    if (firstCharacter == std::string::npos) return {};
    const auto lastCharacter = result.find_last_not_of(' ');
    return result.substr(firstCharacter, lastCharacter - firstCharacter + 1);
}

ImportLocalMetadata adjacentMetadata(const fs::path& sourceFile) {
    ImportLocalMetadata metadata;
    fs::path file = sourceFile;
    file.replace_extension(".nfo");
    const auto nfo = readOptionalSidecar(file, 65536);
    if (!nfo) return metadata;
    metadata.title = xmlText(*nfo, "title");
    metadata.shortText = xmlText(*nfo, "outline");
    metadata.description = xmlText(*nfo, "plot");
    metadata.year = xmlText(*nfo, "year");
    metadata.genre = xmlText(*nfo, "genre");
    if (!metadata.year.empty()) {
        require(metadata.year.size() == 4 &&
                std::all_of(metadata.year.begin(), metadata.year.end(),
                    [](unsigned char ch) { return std::isdigit(ch); }),
                "invalid year in NFO");
    }
    return metadata;
}

void stageOptionalSubtitle(const fs::path& sourceFile,
                           const fs::path& stage) {
    const auto stem = sourceFile.stem().string();
    const auto prefix = stem + ".";
    std::vector<std::pair<fs::path, std::string>> discovered;
    std::size_t inspected = 0;
    for (const auto& entry : fs::directory_iterator(sourceFile.parent_path())) {
        require(++inspected <= 4096, "too many adjacent source files");
        const std::string name = entry.path().filename().string();
        std::string destination;
        if (name == prefix + "srt") {
            // The existing Suite Sidecar reader gives 00001.srt precedence.
            destination = "00001.srt";
        } else if (name.size() > prefix.size() + 4 &&
                   name.compare(0, prefix.size(), prefix) == 0 &&
                   name.compare(name.size() - 4, 4, ".srt") == 0) {
            const auto language = name.substr(
                prefix.size(), name.size() - prefix.size() - 4);
            if (language.size() < 2 || language.size() > 12 ||
                !std::all_of(language.begin(), language.end(),
                    [](unsigned char ch) {
                        return std::isalnum(ch) || ch == '-';
                    })) continue;
            destination = "subtitles." + language + ".srt";
        } else continue;
        require(!fs::is_symlink(entry.symlink_status()) &&
                entry.is_regular_file(), "unsafe adjacent SRT sidecar");
        require(discovered.size() < 16, "too many adjacent SRT sidecars");
        discovered.emplace_back(entry.path(), destination);
    }
    std::sort(discovered.begin(), discovered.end(),
        [](const auto& a, const auto& b) { return a.first < b.first; });
    std::uint64_t totalSubtitleBytes = 0;
    for (const auto& file : discovered) {
        const auto data = readOptionalSidecar(file.first, 8 * kMiB);
        require(data && !data->empty(), "missing or empty SRT sidecar");
        require(data->size() <= 16 * kMiB - totalSubtitleBytes,
                "total SRT sidecar size exceeds staging budget");
        totalSubtitleBytes += data->size();
        std::ofstream output(stage / file.second,
                             std::ios::binary | std::ios::trunc);
        require(static_cast<bool>(output), "cannot stage SRT sidecar");
        output.write(data->data(), static_cast<std::streamsize>(data->size()));
        output.flush();
        require(static_cast<bool>(output), "cannot write SRT sidecar");
    }
}

double probeDuration(ProcessRunner& runner, const fs::path& file) {
    const auto result = runner.run({
        runner.executable(MediaTool::ffprobe), "-v", "error", "-show_entries",
        "format=duration", "-of", "default=nw=1:nk=1", file.string()
    }, true);
    require(result.exitCode == 0 && result.output.size() < 64,
            "cannot verify media duration");
    std::size_t used = 0;
    double seconds = 0;
    try { seconds = std::stod(result.output, &used); }
    catch (...) { throw std::runtime_error("invalid media duration"); }
    require(used > 0 && result.output.find_first_not_of(" \r\n\t", used) ==
            std::string::npos && std::isfinite(seconds) && seconds > 0.0,
            "invalid media duration");
    return seconds;
}

// End of the video/audio timeline near `from`. A container duration also
// covers subtitle tracks, which are not muxed into the recording. Reads only
// the tail; returns 0 when it cannot be established.
double audioVideoEnd(ProcessRunner& runner, const fs::path& file,
                     double outputDuration) {
    // Packet timestamps are absolute: a source may start far from zero. The
    // relaxation also requires a stream that is not muxed into the recording.
    const auto extra = runner.run({
        runner.executable(MediaTool::ffprobe), "-v", "error",
        "-select_streams", "s", "-show_entries", "stream=index",
        "-of", "default=nw=1", file.string()}, true);
    if (extra.exitCode != 0 || extra.output.find("index=") == std::string::npos)
        return 0.0;
    const auto first = runner.run({
        runner.executable(MediaTool::ffprobe), "-v", "error",
        "-show_entries", "format=start_time",
        "-of", "default=nw=1:nk=1", file.string()}, true);
    double start = 0.0;
    try {
        if (first.exitCode != 0) return 0.0;
        start = std::stod(first.output);
    } catch (...) { return 0.0; }
    if (!std::isfinite(start)) return 0.0;
    const double from = start + outputDuration - 30.0;
    double end = 0.0;
    for (const char* streams : {"v:0", "a"}) {
        const auto result = runner.run({
            runner.executable(MediaTool::ffprobe), "-v", "error",
            "-select_streams", streams,
            "-read_intervals", std::to_string(std::max(0.0, from)) + "%",
            "-show_entries", "packet=pts_time,duration_time",
            "-of", "default=nw=1", file.string()
        }, true);
        // A full capture buffer means the tail was not completely observed.
        if (result.exitCode != 0 || result.output.size() >= kMaxCapturedOutput) return 0.0;
        std::istringstream lines(result.output);
        double pts = -1.0;
        for (std::string line; std::getline(lines, line);) {
            try {
                if (line.rfind("pts_time=", 0) == 0) {
                    pts = std::stod(line.substr(9));
                    end = std::max(end, pts);
                } else if (pts >= 0.0 && line.rfind("duration_time=", 0) == 0) {
                    end = std::max(end, pts + std::stod(line.substr(14)));
                }
            } catch (...) {} // N/A fields carry no timing.
        }
    }
    return std::isfinite(end) && end > start ? end - start : 0.0;
}

void runRequired(ProcessRunner& runner, MediaTool tool,
                 const std::vector<std::string>& argv) {
    const auto result = runner.run(argv, false);
    if (result.exitCode == 0) return;
    if (tool == MediaTool::ffmpeg) {
        if (!result.timedOut && result.output.rfind("ffmpeg_", 0) == 0 &&
            importWorkerDetailedFailure(result.output))
            throw std::runtime_error(result.output);
        throw std::runtime_error(result.timedOut
            ? "ffmpeg_timeout" : "ffmpeg_failed");
    }
    if (tool == MediaTool::vdr)
        throw std::runtime_error("vdr_index_failed");
    throw std::runtime_error("external media command failed");
}

} // namespace

std::string parseProbedVideoCodec(const std::string& output) {
    require(!output.empty() && output.size() <= 4096,
            "invalid video codec probe length");
    std::istringstream lines(output);
    std::string uniqueCodec;
    std::string token;
    std::size_t count = 0;
    while (std::getline(lines, token)) {
        if (!token.empty() && token.back() == '\r') token.pop_back();
        if (token.empty()) continue;
        require(token.size() <= 64 &&
                std::all_of(token.begin(), token.end(), [](unsigned char c) {
                    return std::islower(c) || std::isdigit(c) || c == '_';
                }), "invalid video codec from ffprobe");
        if (!uniqueCodec.empty())
            require(token == uniqueCodec,
                    "inconsistent video codec streams from ffprobe");
        else uniqueCodec = token;
        require(++count <= 64, "too many video codec entries");
    }
    require(!uniqueCodec.empty(), "missing video codec from ffprobe");
    return uniqueCodec;
}

// Preserve the *actual* directories below the approved import root.
// An import root maps to the VDR video root, never to a new root-name folder.
// Invalid VDR folder components are rejected, not silently renamed.
fs::path titleDestination(const fs::path& sourceRoot,
                          const fs::path& videoRoot,
                          const fs::path& sourceFile,
                          const std::string& title) {
    const fs::path relativeParent =
        sourceFile.parent_path().lexically_relative(sourceRoot);
    require(!relativeParent.empty(), "source parent is outside the import root");
    fs::path destination = videoRoot;
    if (relativeParent != fs::path(".")) {
        for (const auto& part : relativeParent) {
            const std::string name = part.string();
            require(!name.empty() && name != "." && name != ".." &&
                    name.find('~') == std::string::npos &&
                    safeTitle(name) == name,
                    "source folder name is not valid for a VDR recording");
            destination /= part;
        }
    }
    require(title.find('~') == std::string::npos,
            "VDR recording title contains a folder separator");
    destination /= title;
    require(destination.lexically_normal() == destination &&
            isChild(videoRoot, destination),
            "import destination escaped the VDR video root");
    rejectSymlinkComponents(destination);
    return destination;
}

// Remove only empty directories created by *this* import if publication fails.
// The source, pre-existing VDR folders, and recordings are never deleted here.
struct CreatedTitleDirectories {
    std::vector<fs::path> paths;
    ~CreatedTitleDirectories() {
        for (auto it = paths.rbegin(); it != paths.rend(); ++it) {
            std::error_code ec;
            fs::remove(*it, ec);
        }
    }
};

ImportPlan inspectImportChecked(const ImportRequest& request,
                                bool rejectDuplicates,
                                bool allowMarkedDuplicate = false) {
    const auto sourceRoot = checkedRoot(request.sourceRoot);
    const auto videoRoot = checkedRoot(request.videoRoot);
    require(!isChildOrEqual(sourceRoot, videoRoot) &&
            !isChildOrEqual(videoRoot, sourceRoot),
            "source and video roots must be separate");
    require(request.sourceFile.is_absolute() &&
            request.sourceFile.lexically_normal() == request.sourceFile,
            "source filename must be absolute and normalized");
    require(isChild(sourceRoot, request.sourceFile),
            "source file is outside the allowed import root");
    // Legacy Rectools uses filename markers as workflow states, not titles:
    // .pc_encode = delegated to desktop/HandBrake, .skipped = declined,
    // .duplicate = already present. Never consume one as ordinary media
    // until the operator explicitly releases it through Core-owned policy.
    std::string stem = request.sourceFile.stem().string();
    std::transform(stem.begin(), stem.end(), stem.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const auto marked = [&](const std::string& marker) {
        return stem.size() >= marker.size() &&
               stem.compare(stem.size() - marker.size(), marker.size(), marker) == 0;
    };
    require(!marked(".pc_encode") && !marked(".skipped") &&
            (!marked(".duplicate") || allowMarkedDuplicate) &&
            (!allowMarkedDuplicate || marked(".duplicate")),
            "source marker is not valid for this operation");
    rejectSymlinkComponents(request.sourceFile);
    const auto resolved = fs::canonical(request.sourceFile);
    require(isChild(sourceRoot, resolved), "source resolves outside import root");
    const auto sourceIdentity = signature(resolved);
    const auto size = sourceIdentity.size;
    std::string extension = resolved.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    require(extension == ".mkv" || extension == ".mp4" || extension == ".ts" ||
            extension == ".mov" || extension == ".avi" || extension == ".webm" ||
            extension == ".m4v" || extension == ".php",
            "unsupported source extension");
    // The original NFO remains adjacent to the original unmarked stem,
    // even after Rectools renames the video to *.duplicate.<ext>.
    fs::path originalName = resolved;
    if (allowMarkedDuplicate) {
        std::string stemBeforeMarker = resolved.stem().string();
        stemBeforeMarker.resize(stemBeforeMarker.size() -
                                std::string(".duplicate").size());
        require(!stemBeforeMarker.empty(), "empty duplicate source title");
        originalName = resolved.parent_path() /
            (stemBeforeMarker + resolved.extension().string());
    }
    const auto metadata = adjacentMetadata(originalName);
    const auto title = safeTitle(metadata.title.empty() ?
        originalName.stem().string() : metadata.title);
    const auto folder = titleDestination(sourceRoot, videoRoot, resolved, title);
    const bool duplicate = containsRecording(folder);
    require(!rejectDuplicates || !duplicate,
            "target already has a VDR recording");
    return {sourceRoot, videoRoot, resolved, folder, title,
            static_cast<std::uintmax_t>(size),
            static_cast<std::uint64_t>(sourceIdentity.device),
            static_cast<std::uint64_t>(sourceIdentity.inode),
            sourceIdentity.seconds,
            sourceIdentity.nanoseconds, duplicate};
}
ImportLocalMetadata readImportLocalMetadata(const ImportPlan& plan) {
    const auto fresh = inspectImportPreview(
        {plan.sourceRoot, plan.videoRoot, plan.sourceFile});
    require(fresh.sourceDevice == plan.sourceDevice &&
            fresh.sourceInode == plan.sourceInode &&
            fresh.sourceBytes == plan.sourceBytes &&
            fresh.sourceMtimeSeconds == plan.sourceMtimeSeconds &&
            fresh.sourceMtimeNanoseconds == plan.sourceMtimeNanoseconds &&
            fresh.titleDirectory == plan.titleDirectory,
            "source changed before NFO preview");
    const auto metadata = adjacentMetadata(plan.sourceFile);
    require(safeTitle(metadata.title.empty() ?
        plan.sourceFile.stem().string() : metadata.title) == plan.title,
        "NFO title changed during preview");
    return metadata;
}

// VDR info is line-oriented. Provider descriptions may contain line breaks;
// treat them as text rather than accidentally creating another native info
// record (such as a second T/S/D line). Keep Unicode UTF-8 bytes unchanged.
// Read the same immutable snapshot that the browser found BEFORE import.
// The Core journal already persists it. This decoder does not use TMDb,
// guess an episode, or modify the filesystem.

// Normalize one VDR info value: arbitrary provider text may include
// physical line breaks or control bytes, never treat those as record headers.
static std::string vdrInfoSingleLine(const std::string& input)
{
    std::string output;
    output.reserve(input.size());
    bool pendingSpace = false;
    for (unsigned char ch : input) {
        if (ch == '\n' || ch == '\r' || ch == '\t' || ch == ' ') {
            pendingSpace = !output.empty();
            continue;
        }
        if (ch < 32 || ch == 127) continue;
        if (pendingSpace) output.push_back(' ');
        pendingSpace = false;
        output.push_back(static_cast<char>(ch));
    }
    return output;
}

std::string renderNativeVdrRecordingInfo(
    const ImportPlan& plan, const ImportLocalMetadata& local,
    const ImportConfirmedMetadata* confirmed)
{
    const bool episode = confirmed && confirmed->mediaType == "episode";
    const bool movie = confirmed && confirmed->mediaType == "movie";
    const bool selected = episode || movie;
    const std::string title = vdrInfoSingleLine(
        episode && !confirmed->seriesTitle.empty()
            ? confirmed->seriesTitle
            : selected && !confirmed->title.empty()
                ? confirmed->title : plan.title);
    const std::string subtitle = vdrInfoSingleLine(
        episode && !confirmed->title.empty()
            ? confirmed->title
            : !local.shortText.empty()
                ? local.shortText
                : movie ? "" : "Imported via VDR-Suite Media Tools");
    std::string description = vdrInfoSingleLine(
        selected && !confirmed->overview.empty()
            ? confirmed->overview : local.description);
    if (!local.year.empty()) {
        if (!description.empty()) description += " | ";
        description += "Year: " + vdrInfoSingleLine(local.year);
    }
    if (!local.genre.empty()) {
        if (!description.empty()) description += " | ";
        description += "Genre: " + vdrInfoSingleLine(local.genre);
    }
    std::string info = "T " + title + "\n";
    if (!subtitle.empty()) info += "S " + subtitle + "\n";
    if (!description.empty()) info += "D " + description + "\n";
    return info;
}

// Pure MT.META6.3 transform of an EXISTING native VDR info file. Retain every
// non-T/S/D record byte-for-byte, especially C, E, F, P and X extension data.
// For a missing TMDb field, retain the existing native value rather than
// clearing it. Multiple old D lines are replaced together only if an explicit
// new description exists. This does not write files or modify TS/index.
std::string mergeConfirmedMetadataIntoNativeVdrInfo(
    const std::string& originalInfo, const ImportConfirmedMetadata& confirmed)
{
    const bool episode = confirmed.mediaType == "episode";
    const bool movie = confirmed.mediaType == "movie";
    if (!episode && !movie) return originalInfo;
    const std::string title = vdrInfoSingleLine(
        episode ? confirmed.seriesTitle : confirmed.title);
    const std::string subtitle = episode
        ? vdrInfoSingleLine(confirmed.title) : std::string{};
    const std::string description = vdrInfoSingleLine(confirmed.overview);
    if (title.empty() && subtitle.empty() && description.empty())
        return originalInfo;

    std::string output;
    output.reserve(originalInfo.size() + title.size() +
                   subtitle.size() + description.size() + 24);
    bool wroteTitle = false;
    bool wroteSubtitle = false;
    bool wroteDescription = false;
    const bool crlf = originalInfo.find("\r\n") != std::string::npos;
    const std::string ending = crlf ? "\r\n" : "\n";
    std::size_t start = 0;
    while (start < originalInfo.size()) {
        const auto end = originalInfo.find('\n', start);
        const bool terminated = end != std::string::npos;
        const auto finish = terminated ? end + 1 : originalInfo.size();
        const auto count = (terminated ? end : finish) - start;
        const std::string line = originalInfo.substr(start, count);
        const char kind = line.size() >= 2 && line[1] == ' '
            ? line[0] : '\0';
        const std::string* value =
            kind == 'T' ? &title : kind == 'S' ? &subtitle
            : kind == 'D' ? &description : nullptr;
        bool* written = kind == 'T' ? &wroteTitle
            : kind == 'S' ? &wroteSubtitle
            : kind == 'D' ? &wroteDescription : nullptr;
        // Only the importer-owned placeholder is expendable for a
        // confirmed movie. Keep genuine local subtitles untouched; a
        // series episode continues to receive the exact episode title.
        const bool oldImportMarker = movie && !title.empty() &&
            kind == 'S' &&
            (line == "S Imported via VDR-Suite Media Tools" ||
             line == "S Imported via VDR-Suite Media Tools\r");
        if (oldImportMarker) {
            // The writer saves legacy source provenance before replacing info.
        } else if (value != nullptr && !value->empty()) {
            if (!*written) {
                output.push_back(kind);
                output += " " + *value;
                if (terminated)
                    output += !line.empty() && line.back() == '\r'
                        ? "\r\n" : "\n";
                *written = true;
            }
            // Skip any remaining old lines of the same replaced field.
        } else {
            output.append(originalInfo, start, finish - start);
        }
        start = finish;
    }
    const auto appendMissing = [&](char kind, const std::string& value,
                                   bool written) {
        if (value.empty() || written) return;
        if (!output.empty() && output.back() != '\n')
            output += ending;
        output.push_back(kind);
        output += " " + value + ending;
    };
    appendMissing('T', title, wroteTitle);
    appendMissing('S', subtitle, wroteSubtitle);
    appendMissing('D', description, wroteDescription);
    return output;
}

// Preserve the already established Media Import provenance when a legacy
// recording had no source-identity sidecar. The original T is read from the
// EXISTING info only if the importer-owned S marker is present.
static std::string legacyImportOrigin(const std::string& originalInfo)
{
    std::istringstream lines(originalInfo);
    std::string title;
    bool imported = false;
    for (std::string line; std::getline(lines, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.compare(0, 2, "T ") == 0 && title.empty())
            title = line.substr(2);
        if (line == "S Imported via VDR-Suite Media Tools")
            imported = true;
    }
    if (!imported || title.empty() || title.size() > 120U ||
        title.find('\r') != std::string::npos ||
        title.find('\n') != std::string::npos)
        return {};
    return "vdr-suite-import-origin/legacy-title " + title + "\n";
}

// Existing-recording correction is private to an already authorized native
// recording owner. No HTTP path input, metadata lookup, FFmpeg or video writes.
bool updateConfirmedNativeVdrInfo(
    const fs::path& backendVideoRoot,
    const fs::path& nativeRecordingPath,
    const ImportConfirmedMetadata& confirmed)
{
    require(confirmed.mediaType == "episode" || confirmed.mediaType == "movie",
            "confirmed metadata type required");
    require(backendVideoRoot.is_absolute() && nativeRecordingPath.is_absolute() &&
            backendVideoRoot.lexically_normal() == backendVideoRoot &&
            nativeRecordingPath.lexically_normal() == nativeRecordingPath,
            "native recording identity must be absolute and normalized");
    const auto root = fs::canonical(backendVideoRoot);
    const auto rec = fs::canonical(nativeRecordingPath);
    require(isChild(root, rec) && rec.extension() == ".rec" &&
            fs::is_directory(fs::symlink_status(nativeRecordingPath)),
            "recording does not belong to selected VDR root");
    require(nonemptyRegular(rec / "00001.ts") &&
            nonemptyRegular(rec / "index"),
            "VDR recording not complete");
    FdGuard dir(::open(rec.c_str(), O_RDONLY | O_DIRECTORY |
                      O_NOFOLLOW | O_CLOEXEC));
    require(dir.fd >= 0, "cannot open native recording");
    FdGuard originalFd(::openat(dir.fd, "info",
                                O_RDONLY | O_NOFOLLOW | O_CLOEXEC));
    require(originalFd.fd >= 0, "cannot open native info");
    struct stat st{};
    constexpr off_t MaxInfo = 1024 * 1024;
    require(::fstat(originalFd.fd, &st) == 0 && S_ISREG(st.st_mode) &&
            st.st_size > 0 && st.st_size <= MaxInfo,
            "invalid native info");
    std::string previous;
    previous.reserve(static_cast<std::size_t>(st.st_size));
    std::array<char,8192> buffer{};
    for (;;) {
        const ssize_t got = ::read(originalFd.fd, buffer.data(), buffer.size());
        if (got < 0 && errno == EINTR) continue;
        require(got >= 0, "native info read failed");
        if (got == 0) break;
        previous.append(buffer.data(), static_cast<std::size_t>(got));
        require(previous.size() <= static_cast<std::size_t>(MaxInfo),
                "native info grew during read");
    }
    struct stat readStat{};
    require(previous.size() == static_cast<std::size_t>(st.st_size) &&
            ::fstat(originalFd.fd, &readStat) == 0 &&
            same({st.st_dev,st.st_ino,st.st_size,st.st_mtim.tv_sec,st.st_mtim.tv_nsec},
                 {readStat.st_dev,readStat.st_ino,readStat.st_size,
                  readStat.st_mtim.tv_sec,readStat.st_mtim.tv_nsec}),
            "native info changed during read");
    const std::string updated =
        mergeConfirmedMetadataIntoNativeVdrInfo(previous, confirmed);
    if (updated == previous) return false;
    require(updated.size() <= static_cast<std::size_t>(MaxInfo),
            "native info correction exceeds maximum size");
    const std::string historicOrigin = legacyImportOrigin(previous);
    const std::string temp = ".vdr-suite-info-" + std::to_string(::getpid()) +
        "-" + std::to_string(std::chrono::steady_clock::now()
                               .time_since_epoch().count());
    FdGuard staged(::openat(dir.fd, temp.c_str(),
                            O_WRONLY | O_CREAT | O_EXCL |
                            O_NOFOLLOW | O_CLOEXEC, 0600));
    require(staged.fd >= 0, "cannot create temporary native info");
    struct TempCleanup {
        int parent; std::string file;
        ~TempCleanup() { if (!file.empty()) ::unlinkat(parent,file.c_str(),0); }
    } cleanup{dir.fd,temp};
    std::size_t offset = 0;
    while (offset < updated.size()) {
        const ssize_t n = ::write(staged.fd, updated.data()+offset,
                                  updated.size()-offset);
        if (n < 0 && errno == EINTR) continue;
        require(n > 0, "native info write failed");
        offset += static_cast<std::size_t>(n);
    }
    require(::fchmod(staged.fd,st.st_mode & 07777) == 0,
            "cannot preserve info mode");
    struct stat tempStat{};
    require(::fstat(staged.fd,&tempStat) == 0,
            "cannot inspect staged info");
    if (tempStat.st_uid != st.st_uid || tempStat.st_gid != st.st_gid)
        require(::fchown(staged.fd,st.st_uid,st.st_gid) == 0,
                "cannot preserve info owner");
    require(::fsync(staged.fd) == 0, "cannot sync staged info");
    struct stat beforeReplace{};
    require(::fstatat(dir.fd,"info",&beforeReplace,AT_SYMLINK_NOFOLLOW) == 0 &&
            S_ISREG(beforeReplace.st_mode) &&
            same({st.st_dev,st.st_ino,st.st_size,st.st_mtim.tv_sec,st.st_mtim.tv_nsec},
                 {beforeReplace.st_dev,beforeReplace.st_ino,beforeReplace.st_size,
                  beforeReplace.st_mtim.tv_sec,beforeReplace.st_mtim.tv_nsec}),
            "native info changed before replacement");

    // Old imports stored their source-derived title only in T and the Suite
    // marker in S. Both will be replaced with real episode metadata. Reuse
    // the EXISTING .vdr-suite-import-origin sidecar contract instead of
    // letting the next duplicate scan forget a verified imported source.
    // New imports already carry the stronger source-signature v1 origin.
    if (!historicOrigin.empty()) {
        struct stat originStat{};
        if (::fstatat(dir.fd, ".vdr-suite-import-origin",
                      &originStat, AT_SYMLINK_NOFOLLOW) != 0) {
            require(errno == ENOENT, "cannot inspect existing import origin");
            FdGuard origin(::openat(dir.fd, ".vdr-suite-import-origin",
                                    O_WRONLY | O_CREAT | O_EXCL |
                                    O_NOFOLLOW | O_CLOEXEC, 0644));
            require(origin.fd >= 0, "cannot preserve legacy import origin");
            std::size_t position = 0;
            while (position < historicOrigin.size()) {
                const ssize_t size =
                    ::write(origin.fd, historicOrigin.data() + position,
                            historicOrigin.size() - position);
                if (size < 0 && errno == EINTR) continue;
                require(size > 0, "cannot save legacy import origin");
                position += static_cast<std::size_t>(size);
            }
            require(::fsync(origin.fd) == 0,
                    "cannot sync legacy import origin");
        }
    }
    require(::renameat(dir.fd,temp.c_str(),dir.fd,"info") == 0,
            "native info atomic replacement failed");
    cleanup.file.clear();
    require(::fsync(dir.fd) == 0, "cannot sync native info directory");
    FdGuard check(::openat(dir.fd,"info",O_RDONLY|O_NOFOLLOW|O_CLOEXEC));
    require(check.fd >= 0, "cannot read back native info");
    std::string readback;
    for (;;) {
        const ssize_t got = ::read(check.fd,buffer.data(),buffer.size());
        if (got < 0 && errno == EINTR) continue;
        require(got >= 0, "native info readback failed");
        if (got == 0) break;
        readback.append(buffer.data(),static_cast<std::size_t>(got));
        require(readback.size() <= updated.size(), "native info readback grew");
    }
    require(readback == updated, "native info readback mismatch");
    notifyVdrRecordingsChanged(root);
    return true;
}

ImportLocalArtwork readImportLocalArtwork(const ImportPlan& plan) {
    const auto fresh = inspectImportPreview(
        {plan.sourceRoot, plan.videoRoot, plan.sourceFile});
    require(fresh.sourceDevice == plan.sourceDevice &&
            fresh.sourceInode == plan.sourceInode &&
            fresh.sourceBytes == plan.sourceBytes &&
            fresh.sourceMtimeSeconds == plan.sourceMtimeSeconds &&
            fresh.sourceMtimeNanoseconds == plan.sourceMtimeNanoseconds &&
            fresh.titleDirectory == plan.titleDirectory,
            "source changed before artwork preview");
    constexpr std::size_t MaxImageBytes = 256U * 1024U;
    const auto encode = [](const std::string& bytes) {
        static constexpr char alphabet[] =
            "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string result;
        result.reserve(((bytes.size() + 2U) / 3U) * 4U);
        for (std::size_t i = 0; i < bytes.size(); i += 3U) {
            const unsigned a = static_cast<unsigned char>(bytes[i]);
            const unsigned b = i + 1U < bytes.size()
                ? static_cast<unsigned char>(bytes[i+1U]) : 0U;
            const unsigned c = i + 2U < bytes.size()
                ? static_cast<unsigned char>(bytes[i+2U]) : 0U;
            result += alphabet[a >> 2U];
            result += alphabet[((a & 3U) << 4U) | (b >> 4U)];
            result += i + 1U < bytes.size()
                ? alphabet[((b & 15U) << 2U) | (c >> 6U)] : '=';
            result += i + 2U < bytes.size() ? alphabet[c & 63U] : '=';
        }
        return result;
    };
    const auto unambiguousFolder = [&]() {
        // Generic poster/fanart is meaningful only for a single unmarked
        // movie, never a series folder containing several episodes.
        try {
            unsigned candidates = 0;
            unsigned visited = 0;
            for (const auto& item :
                 std::filesystem::directory_iterator(plan.sourceFile.parent_path())) {
                if (++visited > 4096U) return false;
                if (!std::filesystem::is_regular_file(item.symlink_status()))
                    continue;
                const auto ext = item.path().extension().string();
                if (ext != ".mkv" && ext != ".mp4" && ext != ".ts" &&
                    ext != ".mov" && ext != ".avi" && ext != ".webm" &&
                    ext != ".m4v" && ext != ".php") continue;
                const auto name = item.path().stem().string();
                if (name.size() >= 10U &&
                    (name.compare(name.size()-10U, 10U, ".pc_encode") == 0))
                    continue;
                if (name.size() >= 8U &&
                    (name.compare(name.size()-8U, 8U, ".skipped") == 0))
                    continue;
                if (name.size() >= 10U &&
                    (name.compare(name.size()-10U, 10U, ".duplicate") == 0))
                    continue;
                if (++candidates > 1U) return false;
            }
            return candidates == 1U;
        } catch (...) { return false; }
    };
    const bool allowGeneric = unambiguousFolder();
    const auto load = [&](const std::string& kind) {
        std::vector<std::filesystem::path> candidates;
        const auto parent = plan.sourceFile.parent_path();
        const auto stem = plan.sourceFile.stem().string();
        for (const auto& suffix : {".jpg", ".jpeg", ".png", ".webp"}) {
            candidates.push_back(parent / (stem + "." + kind + suffix));
            candidates.push_back(parent / (stem + "-" + kind + suffix));
        }
        if (allowGeneric)
            for (const auto& suffix : {".jpg", ".jpeg", ".png", ".webp"})
                candidates.push_back(parent / (kind + suffix));
        for (const auto& file : candidates) {
            try {
                const auto value = readOptionalSidecar(file, MaxImageBytes);
                if (!value || value->empty()) continue;
                const auto& bytes = *value;
                const auto starts = [&](std::initializer_list<unsigned char> magic) {
                    if (bytes.size() < magic.size()) return false;
                    std::size_t i = 0;
                    for (unsigned ch : magic)
                        if (static_cast<unsigned char>(bytes[i++]) != ch) return false;
                    return true;
                };
                const std::string ext = file.extension().string();
                const std::string mime = (ext == ".jpg" || ext == ".jpeg")
                    ? "image/jpeg" : ext == ".png" ? "image/png" : "image/webp";
                const bool matched = mime == "image/jpeg"
                    ? starts({0xff, 0xd8, 0xff})
                    : mime == "image/png"
                    ? starts({0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a})
                    : bytes.size() >= 12U && bytes.compare(0,4,"RIFF") == 0 &&
                        bytes.compare(8,4,"WEBP") == 0;
                if (matched) return "data:" + mime + ";base64," + encode(bytes);
            } catch (...) {
                // Missing/unsafe/oversized artwork is an empty thumbnail.
            }
        }
        return std::string{};
    };
    return {load("poster"), load("fanart")};
}

double probeImportDurationSeconds(const ImportPlan& plan, ProcessRunner& runner) {
    const auto fresh = inspectImportPreview(
        {plan.sourceRoot, plan.videoRoot, plan.sourceFile});
    require(fresh.sourceDevice == plan.sourceDevice &&
            fresh.sourceInode == plan.sourceInode &&
            fresh.sourceBytes == plan.sourceBytes &&
            fresh.sourceMtimeSeconds == plan.sourceMtimeSeconds &&
            fresh.sourceMtimeNanoseconds == plan.sourceMtimeNanoseconds,
            "source changed before duration preview");
    return probeDuration(runner, plan.sourceFile);
}

ImportPlan inspectImport(const ImportRequest& request) {
    return inspectImportChecked(request, true);
}
ImportPlan inspectImportPreview(const ImportRequest& request) {
    return inspectImportChecked(request, false);
}
ImportPlan inspectMarkedDuplicatePreview(const ImportRequest& request) {
    return inspectImportChecked(request, false, true);
}

// A metadata-corrected VDR info deliberately no longer contains the raw
// source filename nor the legacy S provenance. Persist a small, private
// source identity beside the staged recording, before atomic promotion.
// This is NOT a database, an admission gate or another service.
static std::string nativeImportOrigin(const ImportPlan& plan)
{
    return "vdr-suite-import-origin/1 " +
        std::to_string(plan.sourceDevice) + ":" +
        std::to_string(plan.sourceInode) + ":" +
        std::to_string(plan.sourceBytes) + ":" +
        std::to_string(plan.sourceMtimeSeconds) + ":" +
        std::to_string(plan.sourceMtimeNanoseconds) + "\n";
}

std::string mediaImportArchiveIdentity(const fs::path& requested) noexcept
{
    try {
        const auto root = checkedRoot(requested);
        FdGuard fd(::open(root.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
        struct stat opened{}, named{};
        struct statfs filesystem{};
        if (fd.fd < 0 || ::fstat(fd.fd, &opened) != 0 ||
            ::fstatfs(fd.fd, &filesystem) != 0 ||
            ::lstat(root.c_str(), &named) != 0 ||
            !S_ISDIR(opened.st_mode) || opened.st_dev != named.st_dev ||
            opened.st_ino != named.st_ino || checkedRoot(requested) != root)
            return {};
        // Encode path bytes so the private worker proof is one line, even
        // for an unusual configured directory name. No path reaches Core.
        static constexpr char hex[] = "0123456789abcdef";
        std::string path;
        for (const unsigned char ch : root.generic_string()) {
            path += hex[ch >> 4];
            path += hex[ch & 15];
        }
        // fsid may be opaque: preserve its complete object representation.
        std::string fsid;
        const auto* raw = reinterpret_cast<const unsigned char*>(&filesystem.f_fsid);
        // Some virtual filesystems expose no stable filesystem identifier.
        // Device/inode alone are insufficient after a mount or reboot.
        if (std::all_of(raw, raw + sizeof(filesystem.f_fsid),
                        [](unsigned char ch) { return ch == 0; })) return {};
        for (std::size_t i = 0; i < sizeof(filesystem.f_fsid); ++i) {
            fsid += hex[raw[i] >> 4];
            fsid += hex[raw[i] & 15];
        }
        return "archive-v1:" + path + ":" + std::to_string(opened.st_dev) +
            ":" + std::to_string(opened.st_ino) + ":" +
            std::to_string(filesystem.f_type) + ":" + fsid;
    } catch (...) { return {}; }
}

namespace {
constexpr std::size_t kMaxProofEntries = 250000;

bool sameObject(const struct stat& a, const struct stat& b)
{
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}

// Marks every plan for which this recording is, or might be, its publication.
void matchRecording(const fs::path& path, const std::vector<ImportPlan>& plans,
                    std::vector<bool>& clean)
{
    std::vector<std::string> titles;
    std::string origin;
    bool hasOrigin = false, broadcast = false;
    const auto originPath = path / ".vdr-suite-import-origin";
    if (fs::exists(fs::symlink_status(originPath))) {
        require(fs::is_regular_file(fs::symlink_status(originPath)),
                "unproven recording origin");
        // Bound the read even if the file grows after the size check.
        require(fs::file_size(originPath) <= 512U, "oversized recording origin");
        std::ifstream input(originPath, std::ios::binary);
        char bytes[513]{};
        input.read(bytes, sizeof(bytes));
        require(input.eof() && !input.bad() && input.gcount() > 0 &&
                input.gcount() <= 512, "unreadable recording origin");
        origin.assign(bytes, static_cast<std::size_t>(input.gcount()));
        const std::string native = "vdr-suite-import-origin/1 ";
        const std::string legacy = "vdr-suite-import-origin/legacy-title ";
        bool valid = false;
        if (origin.back() == '\n' && origin.rfind(native, 0) == 0) {
            const auto body = origin.substr(native.size(),
                                            origin.size() - native.size() - 1);
            std::istringstream fields(body);
            std::string field;
            unsigned count = 0;
            valid = !body.empty() && body.back() != ':';
            while (valid && std::getline(fields, field, ':')) {
                const bool signedTime = count == 3 && !field.empty() &&
                    field.front() == '-';
                const auto digits = field.substr(signedTime ? 1 : 0);
                valid = !digits.empty() && digits.size() <= 20 &&
                    std::all_of(digits.begin(), digits.end(),
                        [](char c) { return c >= '0' && c <= '9'; });
                if (valid) {
                    try {
                        const auto value = std::stoull(digits);
                        if (count == 4 && value > 999999999ULL) valid = false;
                    } catch (...) { valid = false; }
                }
                ++count;
            }
            valid = valid && count == 5;
        } else if (origin.back() == '\n' && origin.rfind(legacy, 0) == 0) {
            const auto title = origin.substr(legacy.size(),
                                             origin.size() - legacy.size() - 1);
            valid = !title.empty() &&
                std::none_of(title.begin(), title.end(),
                    [](unsigned char c) { return c < 32 || c == 127; });
        }
        require(valid, "malformed recording origin");
        hasOrigin = true;
    }
    // Missing or damaged metadata anywhere leaves the proof incomplete.
    const auto infoPath = path / "info";
    require(fs::is_regular_file(fs::symlink_status(infoPath)),
            "recording without info");
    std::ifstream info(infoPath, std::ios::binary);
    require(static_cast<bool>(info), "unreadable recording info");
    for (std::string line; std::getline(info, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() > 2 && line.rfind("T ", 0) == 0)
            titles.push_back(line.substr(2));
        // The importer writes no channel record; VDR recordings do.
        if (line.rfind("C ", 0) == 0) broadcast = true;
    }
    require(!info.bad() && !titles.empty(), "damaged recording info");
    for (std::size_t i = 0; i < plans.size(); ++i) {
        const auto& plan = plans[i];
        const bool sameTitle = !broadcast &&
            std::find(titles.begin(), titles.end(), plan.title) != titles.end();
        const bool sameOrigin = hasOrigin &&
            (origin == nativeImportOrigin(plan) ||
             origin == "vdr-suite-import-origin/legacy-title " +
                 plan.title + "\n");
        if (sameTitle || sameOrigin) clean[i] = false;
    }
}

// All plans share one video root.
std::vector<bool> proveRootLocked(const std::vector<ImportPlan>& plans,
                                  std::string& archiveIdentity, int lockFd,
                                  bool refuseStaging = false,
                                  const fs::path& ownStage = {})
{
    archiveIdentity.clear();
    std::vector<bool> clean(plans.size(), false);
    const fs::path root = plans.front().videoRoot;
    const auto lockName = root / ".vdr-suite-media-import.lock";
    struct stat rootBefore{}, held{}, namedBefore{};
    if (lockFd < 0 || ::lstat(root.c_str(), &rootBefore) != 0 ||
        ::fstat(lockFd, &held) != 0 || !S_ISREG(held.st_mode) ||
        held.st_nlink != 1 || held.st_dev != rootBefore.st_dev ||
        ::lstat(lockName.c_str(), &namedBefore) != 0 ||
        !sameObject(held, namedBefore))
        return clean;
    const auto identity = mediaImportArchiveIdentity(root);
    if (identity.empty()) return clean;
    clean.assign(plans.size(), true);
    std::size_t entries = 0;
    // Throws on any unreadable directory: an incomplete walk proves nothing.
    for (auto it = fs::recursive_directory_iterator(root);
         it != fs::recursive_directory_iterator(); ++it) {
        require(++entries <= kMaxProofEntries, "recording walk too large");
        const auto& path = it->path();
        const auto status = it->symlink_status();
        // A linked directory may hold or hide a published recording.
        require(!fs::is_symlink(status), "linked entry in video root");
        if (refuseStaging && path.filename().string().rfind(".vdr-suite-import-", 0) == 0) {
            // The one private directory created by this execution is excluded
            // in the second walk. All pre-existing staging blocks new writes.
            require(!ownStage.empty() && path == ownStage && fs::is_directory(status),
                    "historical retry residual staging found");
            it.disable_recursion_pending();
            continue;
        }
        if (!fs::is_directory(status)) continue;
        // Never hide recordings merely because a directory has a staging-like
        // name. Only root lost+found is excluded; residual staging is walked
        // conservatively, without deleting or modifying it.
        if (path.parent_path() == root && path.filename() == "lost+found") {
            it.disable_recursion_pending();
            continue;
        }
        if (path.extension() != ".rec" && path.extension() != ".del") continue;
        it.disable_recursion_pending();
        matchRecording(path, plans, clean);
    }
    // The lock name, the root and every source must still be the same objects.
    struct stat rootAfter{}, named{};
    require(::lstat(root.c_str(), &rootAfter) == 0 &&
            sameObject(rootBefore, rootAfter) &&
            identity == mediaImportArchiveIdentity(root) &&
            ::lstat(lockName.c_str(), &named) == 0 && sameObject(held, named),
            "video root changed during proof");
    for (std::size_t i = 0; i < plans.size(); ++i) {
        struct stat source{};
        rejectSymlinkComponents(plans[i].sourceFile);
        if (::lstat(plans[i].sourceFile.c_str(), &source) != 0 ||
            !S_ISREG(source.st_mode) ||
            static_cast<std::uint64_t>(source.st_dev) != plans[i].sourceDevice ||
            static_cast<std::uint64_t>(source.st_ino) != plans[i].sourceInode ||
            static_cast<std::uint64_t>(source.st_size) != plans[i].sourceBytes ||
            source.st_mtim.tv_sec != plans[i].sourceMtimeSeconds ||
            source.st_mtim.tv_nsec != plans[i].sourceMtimeNanoseconds)
            clean[i] = false;
    }
    require(identity == mediaImportArchiveIdentity(root) &&
            ::lstat(lockName.c_str(), &named) == 0 && sameObject(held, named),
            "video root changed during source verification");
    archiveIdentity = identity;
    return clean;
}

std::vector<bool> proveRoot(const std::vector<ImportPlan>& plans,
                            std::string& archiveIdentity)
{
    archiveIdentity.clear();
    // Never create a lock for read-only historical reconciliation.
    const auto lockName = plans.front().videoRoot / ".vdr-suite-media-import.lock";
    FdGuard lock(::open(lockName.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW));
    if (lock.fd < 0 || ::flock(lock.fd, LOCK_EX | LOCK_NB) != 0)
        return std::vector<bool>(plans.size(), false);
    return proveRootLocked(plans, archiveIdentity, lock.fd);
}

void checkHistoricalImportLocked(const ImportPlan& plan, int lockFd,
                                 const HistoricalImportCheck& check,
                                 const ImportConfirmedMetadata* metadata,
                                 const fs::path& ownStage = {})
{
    try {
        require(!check.archiveIdentity.empty() &&
            check.archiveIdentity == mediaImportArchiveIdentity(plan.videoRoot),
            "historical retry archive identity changed");
        require(!check.sourceSnapshot.empty() &&
            check.sourceSnapshot == mediaImportSourceSnapshotIdentity(
                plan.sourceDevice, plan.sourceInode, plan.sourceBytes,
                plan.sourceMtimeSeconds, plan.sourceMtimeNanoseconds),
            "historical retry source identity changed");
        std::vector<ImportPlan> plans{plan};
        // Check the previous immutable provider title as well as the raw
        // source title and origin marker. An ambiguous legacy episode is
        // deliberately blocked, not automatically overwritten.
        if (metadata) {
            const auto title = vdrInfoSingleLine(metadata->mediaType == "episode"
                ? metadata->seriesTitle : metadata->title);
            if (!title.empty() && title != plan.title) {
                auto projected = plan;
                projected.title = title;
                plans.push_back(std::move(projected));
            }
        }
        std::string identity;
        const auto clean = proveRootLocked(plans, identity, lockFd, true, ownStage);
        require(identity == check.archiveIdentity, "historical retry preflight refused");
        require(std::all_of(clean.begin(), clean.end(), [](bool value) { return value; }),
            "historical retry matching recording or changed source");
    } catch (const std::exception& e) {
        if (historicalImportPreflightExitCode(importWorkerDiagnosticExitCode(e.what()))) throw;
        throw std::runtime_error("historical retry preflight refused");
    }
}
} // namespace

std::vector<std::string> mediaImportUnpublishedArchiveIdentities(
    const std::vector<ImportRequest>& requests,
    const std::vector<ImportPlan>& expectedSources) noexcept
{
    std::vector<std::string> result(requests.size());
    if (!expectedSources.empty() && expectedSources.size() != requests.size())
        return result;
    std::map<fs::path, std::pair<std::vector<ImportPlan>,
                                 std::vector<std::size_t>>> roots;
    for (std::size_t i = 0; i < requests.size(); ++i) {
        try {
            auto plan = inspectImportPreview(requests[i]);
            if (!expectedSources.empty()) {
                const auto& expected = expectedSources[i];
                if (plan.sourceFile != expected.sourceFile ||
                    plan.sourceDevice != expected.sourceDevice ||
                    plan.sourceInode != expected.sourceInode ||
                    plan.sourceBytes != expected.sourceBytes ||
                    plan.sourceMtimeSeconds != expected.sourceMtimeSeconds ||
                    plan.sourceMtimeNanoseconds != expected.sourceMtimeNanoseconds)
                    continue;
            }
            auto& group = roots[plan.videoRoot];
            group.second.push_back(i);
            group.first.push_back(std::move(plan));
        } catch (...) {} // That source stays unproven.
    }
    for (const auto& entry : roots) {
        try {
            std::string identity;
            const auto clean = proveRoot(entry.second.first, identity);
            for (std::size_t i = 0; i < clean.size(); ++i)
                if (clean[i]) result[entry.second.second[i]] = identity;
        } catch (...) {} // The whole root stays unproven.
    }
    return result;
}

std::vector<bool> mediaImportProvablyUnpublished(
    const std::vector<ImportRequest>& requests) noexcept
{
    const auto identities = mediaImportUnpublishedArchiveIdentities(requests);
    std::vector<bool> result;
    result.reserve(identities.size());
    for (const auto& identity : identities) result.push_back(!identity.empty());
    return result;
}

bool confirmedMediaImportDuplicate(const ImportPlan& plan)
{
    if (!plan.duplicateTarget) return false;
    try {
        // The existing duplicateTarget is intentionally conservative: even an
        // incomplete .rec protects the import destination from overwrite.
        // Automatic Rectools .duplicate marking requires stronger evidence.
        const auto titleStatus = fs::symlink_status(plan.titleDirectory);
        if (!fs::is_directory(titleStatus)) return false;
        for (const auto& entry : fs::directory_iterator(plan.titleDirectory)) {
            if (entry.path().extension() != ".rec") continue;
            const auto status = entry.symlink_status();
            if (!fs::is_directory(status)) continue;
            const auto recording = entry.path();
            if (!nonemptyRegular(recording / "info") ||
                !nonemptyRegular(recording / "index") ||
                !nonemptyRegular(recording / "00001.ts"))
                continue;
            // The exact source identity survives a TMDb rewrite of native
            // T/S/D. The original T/S checks remain for legacy recordings.
            const auto originPath = recording / ".vdr-suite-import-origin";
            if (fs::is_regular_file(fs::symlink_status(originPath)) &&
                fs::file_size(originPath) <= 160U) {
                std::ifstream origin(originPath, std::ios::binary);
                const std::string content(
                    (std::istreambuf_iterator<char>(origin)),
                    std::istreambuf_iterator<char>());
                if (content == nativeImportOrigin(plan) ||
                    content == "vdr-suite-import-origin/legacy-title " +
                        plan.title + "\n")
                    return true;
            }
            std::ifstream metadata(recording / "info", std::ios::binary);
            std::string line;
            bool matchingTitle = false;
            bool suiteImportProvenance = false;
            // This is the exact, source-derived VDR target directory, not a
            // fuzzy title search. An operator may subsequently correct T in
            // the native info file (for example to a TMDb episode title).
            // Keep accepting the original exact T; after a correction only
            // accept the importer-owned S marker, never an unrelated title.
            while (std::getline(metadata, line)) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.compare(0, 2, "T ") == 0)
                    matchingTitle = line.substr(2) == plan.title;
                if (line == "S Imported via VDR-Suite Media Tools")
                    suiteImportProvenance = true;
            }
            if (matchingTitle || suiteImportProvenance) return true;
        }
    } catch (...) {
        return false;
    }
    return false;
}

bool importVideoNeedsReencode(const std::string& codec) {
    // An unknown codec must never silently take the stream-copy path.
    return codec != "h264" && codec != "hevc" && codec != "mpeg2video";
}

std::string probeImportVideoCodec(const ImportPlan& plan, ProcessRunner& runner) {
    // Read-only observation. The caller must treat this as a preview:
    // executeRemuxImport repeats the probe on the verified staged snapshot.
    const auto fresh = inspectImportChecked(
        {plan.sourceRoot, plan.videoRoot, plan.sourceFile},
        !plan.duplicateTarget);
    require(fresh.sourceDevice == plan.sourceDevice &&
            fresh.sourceInode == plan.sourceInode &&
            fresh.sourceBytes == plan.sourceBytes &&
            fresh.sourceMtimeSeconds == plan.sourceMtimeSeconds &&
            fresh.sourceMtimeNanoseconds == plan.sourceMtimeNanoseconds &&
            fresh.titleDirectory == plan.titleDirectory,
            "media source changed before codec preview");
    const auto probe = runner.run({
        runner.executable(MediaTool::ffprobe), "-v", "error", "-select_streams", "v:0",
        "-show_entries", "stream=codec_name", "-of", "default=nw=1:nk=1",
        plan.sourceFile.string()
    }, true);
    require(probe.exitCode == 0, "cannot inspect source video codec");
    const auto codec = parseProbedVideoCodec(probe.output);
    const auto after = signature(plan.sourceFile);
    require(static_cast<std::uintmax_t>(after.size) == plan.sourceBytes &&
            static_cast<std::uint64_t>(after.device) == plan.sourceDevice &&
            static_cast<std::uint64_t>(after.inode) == plan.sourceInode &&
            after.seconds == plan.sourceMtimeSeconds &&
            after.nanoseconds == plan.sourceMtimeNanoseconds,
            "source changed during codec preview");
    return codec;
}

ImportPreview inspectImportPreview(const ImportRequest& request,
                                   ProcessRunner& runner) {
    const auto plan = inspectImportPreview(request);
    const auto codec = probeImportVideoCodec(plan, runner);
    return {plan, codec, importVideoNeedsReencode(codec),
            plan.duplicateTarget};
}

const char* importTargetAccessFailure(bool readOnlyMount, int accessError) noexcept {
    if (readOnlyMount || accessError == EROFS) return "target_read_only";
    if (accessError == EACCES || accessError == EPERM) return "target_access_denied";
    return accessError == 0 ? "" : "target_not_writable";
}

ImportCapacityPreview inspectImportCapacity(const ImportPlan& plan) {
    // Free space and temporary working size are informational only. A full
    // filesystem is handled by real write errors and staging cleanup, not by
    // an arbitrary percentage/minimum-free-space admission requirement.
    struct statvfs st{};
    const bool haveStats = ::statvfs(plan.videoRoot.c_str(), &st) == 0;
    std::uint64_t available = 0;
    if (haveStats) {
        const auto block = static_cast<std::uint64_t>(st.f_frsize);
        if (block != 0 && st.f_bavail <= UINT64_MAX / block)
            available = st.f_bavail * block;
    }
    require(plan.sourceBytes <=
            (static_cast<std::uint64_t>(INT64_MAX) - 64 * kMiB) / 3,
            "source too large for bounded preflight");
    const auto budget = static_cast<std::uint64_t>(plan.sourceBytes) * 3 + 64 * kMiB;
    const bool readOnlyMount = haveStats && (st.f_flag & ST_RDONLY) != 0;
    // Preserve the existing short-circuit and actual Agent credential check.
    const int accessError = !readOnlyMount &&
        ::access(plan.videoRoot.c_str(), W_OK | X_OK) != 0 ? errno : 0;
    const char* failureCode = importTargetAccessFailure(readOnlyMount, accessError);
    return {available, budget, 0, failureCode[0] == '\0', true, failureCode};
}

void requireProductionCapacity(const ImportPlan& plan) {
    const auto capacity = inspectImportCapacity(plan);
    require(capacity.writable,
            "destination is not writable by the media worker");
}

namespace {
struct ImportBitmapTrack {
    std::size_t ordinal = 0;
    std::string codec;
    std::string language = "und";
    bool defaultTrack = false;
    bool forced = false;
    bool hearingImpaired = false;
    bool hasPackets = false;
};

std::vector<ImportBitmapTrack> probeImportBitmapTracks(
    ProcessRunner& runner, const fs::path& path, bool readback) {
    std::vector<std::string> argv{runner.executable(MediaTool::ffprobe), "-v", "error"};
    if (readback) argv.push_back("-count_packets");
    argv.insert(argv.end(), {"-select_streams", "s", "-show_entries",
        "stream=codec_name,nb_read_packets:stream_disposition=default,forced,hearing_impaired:stream_tags=language",
        "-of", "compact=p=0:nk=0", path.string()});
    const auto report = runner.run(argv, true);
    require(report.exitCode == 0 && !report.timedOut &&
            report.output.size() < kMaxCapturedOutput,
            "cannot inspect bitmap subtitle inventory");
    std::vector<ImportBitmapTrack> tracks;
    std::istringstream lines(report.output);
    std::size_t ordinal = 0;
    for (std::string line; std::getline(lines, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        ImportBitmapTrack track;
        track.ordinal = ordinal++;
        std::istringstream fields(line);
        for (std::string field; std::getline(fields, field, '|');) {
            const auto eq = field.find('=');
            if (eq == std::string::npos) continue;
            const auto key = field.substr(0, eq);
            const auto value = field.substr(eq + 1);
            if (key == "codec_name") track.codec = value;
            else if (key == "tag:language" && !value.empty()) track.language = value;
            else if (key == "disposition:default") track.defaultTrack = value == "1";
            else if (key == "disposition:forced") track.forced = value == "1";
            else if (key == "disposition:hearing_impaired") track.hearingImpaired = value == "1";
            else if (key == "nb_read_packets") track.hasPackets =
                !value.empty() && value != "0" &&
                std::all_of(value.begin(), value.end(), [](unsigned char ch) {
                    return ch >= '0' && ch <= '9';
                });
        }
        require(!track.codec.empty(), "invalid bitmap subtitle inventory");
        if (track.codec == "hdmv_pgs_subtitle" || track.codec == "dvd_subtitle")
            tracks.push_back(std::move(track));
        else if (readback)
            require(false, "unexpected subtitle codec in import sidecar");
    }
    return tracks;
}

void stageEmbeddedBitmapSubtitles(ProcessRunner& runner, const fs::path& source,
    const fs::path& recording, std::uint64_t remainingOutputBytes) {
    // The existing import turns Matroska video into VDR TS. Keep only the
    // supported embedded bitmap tracks, losslessly, in a recording-local
    // subtitle-only Matroska container; existing SRT sidecars remain intact.
    auto extension = source.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
        [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    // A Matroska file may carry any accepted name; recognise its EBML header.
    if (extension != ".mkv") {
        char magic[4]{};
        std::ifstream input(source, std::ios::binary);
        if (!input.read(magic, sizeof magic) ||
            std::string(magic, sizeof magic) != "\x1a\x45\xdf\xa3")
            return;
    }
    const auto tracks = probeImportBitmapTracks(runner, source, false);
    if (tracks.empty()) return;
    require(remainingOutputBytes > 0, "bitmap subtitle staging budget exhausted");
    const auto output = recording / "subtitles.bitmap.mks";
    std::vector<std::string> argv{runner.executable(MediaTool::ffmpeg),
        "-nostdin", "-hide_banner", "-v", "error", "-i", source.string()};
    for (const auto& track : tracks)
        argv.insert(argv.end(), {"-map", "0:s:" + std::to_string(track.ordinal)});
    argv.insert(argv.end(), {"-c:s", "copy"});
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        std::string disposition;
        const auto append = [&](const char* flag) {
            if (!disposition.empty()) disposition += '+';
            disposition += flag;
        };
        if (tracks[i].defaultTrack) append("default");
        if (tracks[i].forced) append("forced");
        if (tracks[i].hearingImpaired) append("hearing_impaired");
        argv.insert(argv.end(), {"-disposition:s:" + std::to_string(i),
            disposition.empty() ? "0" : disposition});
    }
    argv.insert(argv.end(), {"-default_mode", "passthrough",
        "-avoid_negative_ts", "disabled", "-fs", std::to_string(remainingOutputBytes),
        "-f", "matroska", "-y", output.string()});
    runRequired(runner, MediaTool::ffmpeg, argv);
    require(nonemptyRegular(output) && fs::file_size(output) < remainingOutputBytes,
            "bitmap subtitle sidecar missing or reached output limit");
    const auto actual = probeImportBitmapTracks(runner, output, true);
    require(actual.size() == tracks.size(), "bitmap subtitle track count mismatch");
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        const auto track = std::to_string(i + 1);
        require(actual[i].codec == tracks[i].codec, "bitmap subtitle codec mismatch on track " + track);
        require(actual[i].language == tracks[i].language, "bitmap subtitle language mismatch on track " + track);
        require(actual[i].defaultTrack == tracks[i].defaultTrack, "bitmap subtitle default disposition mismatch on track " + track);
        require(actual[i].forced == tracks[i].forced, "bitmap subtitle forced disposition mismatch on track " + track);
        require(actual[i].hearingImpaired == tracks[i].hearingImpaired, "bitmap subtitle hearing-impaired disposition mismatch on track " + track);
        require(actual[i].hasPackets, "bitmap subtitle packet readback empty on track " + track);
    }
}
// Fixed stage names on stderr for diagnostics only.
bool reportStage(const char* stage) {
    const std::string line = std::string("MEDIA_IMPORT_STAGE=") + stage + "\n";
    return ::write(STDERR_FILENO, line.data(), line.size()) ==
        static_cast<ssize_t>(line.size());
}
} // namespace

fs::path executeRemuxImport(const ImportPlan& plan, ProcessRunner& runner,
                            const std::function<void(const ImportPlan&)>& capacityPreflight,
                            bool allowVideoReencode,
                            const ImportConfirmedMetadata* confirmedMetadata,
                            bool* publicationStarted,
                            std::string* archiveIdentity,
                            const HistoricalImportCheck* historical) {
    if (publicationStarted) *publicationStarted = false;
    // Freeze backend-local settings for the whole job, including FFmpeg retries.
    const auto encoding = runner.encodingSettings();
    require(encoding.valid(), "invalid_media_encoding_settings");
    // Re-inspect at execution time: no untrusted request may reuse a stale plan.
    const auto fresh = historical
        ? inspectImportPreview({plan.sourceRoot, plan.videoRoot, plan.sourceFile})
        : inspectImport({plan.sourceRoot, plan.videoRoot, plan.sourceFile});
    require(fresh.titleDirectory == plan.titleDirectory &&
            fresh.sourceBytes == plan.sourceBytes && fresh.title == plan.title &&
            fresh.sourceDevice == plan.sourceDevice &&
            fresh.sourceInode == plan.sourceInode &&
            fresh.sourceMtimeSeconds == plan.sourceMtimeSeconds &&
            fresh.sourceMtimeNanoseconds == plan.sourceMtimeNanoseconds,
            "import plan is stale");
    const auto before = signature(plan.sourceFile);
    require(static_cast<std::uintmax_t>(before.size) == plan.sourceBytes, "source changed");

    reportStage("start");
    // Per-VDR-root interprocess exclusion. The lock file remains owned by the
    // backend worker; no stale-PID guessing or global /tmp 0777 job directory.
    const auto lockName = plan.videoRoot / ".vdr-suite-media-import.lock";
    FdGuard lock(::open(lockName.c_str(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600));
    if (lock.fd < 0 && (errno == EACCES || errno == EPERM)) {
        const int writeError = errno;
        // The lock is never written to. A readable legacy lock can still
        // participate in the SAME exclusive flock (as historical proof does).
        // Do not create, unlink, chmod, chown, or substitute another inode.
        {
            FdGuard existing(::open(lockName.c_str(), O_RDONLY | O_CLOEXEC |
                                     O_NOFOLLOW | O_NONBLOCK));
            struct stat held{}, named{};
            if (existing.fd >= 0 && ::fstat(existing.fd, &held) == 0 &&
                S_ISREG(held.st_mode) && held.st_nlink == 1 &&
                ::lstat(lockName.c_str(), &named) == 0 && sameObject(held, named)) {
                lock.fd = existing.fd;
                existing.fd = -1;
            }
        }
        if (lock.fd < 0) errno = writeError;
    }
    if (lock.fd < 0) {
        const int error = errno;
        if (historical) throw std::runtime_error("historical retry lock unavailable");
        if (error == EACCES || error == EPERM) {
            // Fixed, path-free observations for the Agent journal. This is
            // diagnostic only: a concurrent filesystem change is possible.
            struct stat info{};
            const char* detail = "lock_lookup_failed";
            if (::lstat(lockName.c_str(), &info) == 0)
                detail = S_ISREG(info.st_mode) ? "lock_present_denied" : "lock_not_regular";
            else if (errno == ENOENT)
                detail = "lock_missing_create_denied";
            const std::string line = std::string("MEDIA_IMPORT_LOCK_DETAIL=") + detail + "\n";
            (void)::write(STDERR_FILENO, line.data(), line.size());
            throw std::runtime_error("backend import lock permission denied");
        }
        if (error == EROFS)
            throw std::runtime_error("backend import lock read-only filesystem");
        throw std::runtime_error("cannot open backend import lock");
    }
    if (::flock(lock.fd, LOCK_EX | LOCK_NB) != 0) {
        const int error = errno;
        if (historical) throw std::runtime_error("historical retry lock unavailable");
        if (error == EWOULDBLOCK || error == EAGAIN)
            throw std::runtime_error("another import owns the backend lock");
        throw std::runtime_error("cannot acquire backend import lock");
    }
    // A changed archive does not prevent an otherwise authorized import;
    // it invalidates only the optional proof about this execution.
    if (archiveIdentity &&
        *archiveIdentity != mediaImportArchiveIdentity(plan.videoRoot))
        archiveIdentity->clear();
    if (historical) checkHistoricalImportLocked(plan, lock.fd, *historical, confirmedMetadata);
    require(!containsRecording(plan.titleDirectory), "target appeared during import");
    capacityPreflight(plan);

    std::string templatePath = (plan.videoRoot / ".vdr-suite-import-XXXXXX").string();
    std::vector<char> buffer(templatePath.begin(), templatePath.end());
    buffer.push_back('\0');
    char* created = ::mkdtemp(buffer.data());
    require(created != nullptr, "cannot create private staging directory");
    StageCleanup stage{fs::path(created)};
    require(::chmod(stage.path.c_str(), 0700) == 0, "staging permissions failed");
    // VDR's --genindex expects an actual recording directory. Keep the
    // canonical timestamped .rec leaf hidden inside the private staging
    // parent until every media/index verification has succeeded.
    const auto leaf = recordingLeaf();
    const auto stagedRecording = stage.path / leaf;
    require(fs::create_directory(stagedRecording),
            "cannot create private VDR recording directory");
    require(::chmod(stagedRecording.c_str(), 0700) == 0,
            "cannot protect private VDR recording directory");

    // The reserve accounts for this complete source snapshot plus remux.
    const auto stagedSource =
        stage.path / ("input" + plan.sourceFile.extension().string());
    reportStage("copy");
    stageVerifiedSource(plan, before, stagedSource);
    reportStage("probe");
    const auto probe = runner.run({
        runner.executable(MediaTool::ffprobe), "-v", "error", "-select_streams", "v:0",
        "-show_entries", "stream=codec_name", "-of", "default=nw=1:nk=1",
        stagedSource.string()
    }, true);
    require(probe.exitCode == 0, "ffprobe failed");
    const std::string codec = parseProbedVideoCodec(probe.output);
    // Compatible HEVC normally keeps the efficient, lossless remux path.
    // An explicit per-film Core 'local' decision may instead request H.264
    // for client compatibility. H.264/MPEG-2 keep their established copy path.
    const bool copyVideo = !importVideoNeedsReencode(codec) &&
        !(allowVideoReencode && codec == "hevc");
    // Local re-encode is an explicit operator decision, not a consequence
    // of selecting an import source in the Core API. In particular the
    // existing Agent's --confirm-writes alone never authorizes encoding.
    require(copyVideo || allowVideoReencode,
            "REENCODE_APPROVAL_REQUIRED: choose local, PC/HandBrake or skip");
    const double inputDuration = probeDuration(runner, stagedSource);
    const auto audio = runner.run({
        runner.executable(MediaTool::ffprobe), "-v", "error", "-select_streams", "a",
        "-show_entries", "stream=codec_name",
        "-of", "default=nw=1:nk=1", stagedSource.string()
    }, true);
    require(audio.exitCode == 0 && audio.output.size() <= 2048,
            "cannot inspect source audio codecs");
    bool copyAudio = true;
    std::istringstream streams(audio.output);
    for (std::string name; std::getline(streams, name);) {
        if (!name.empty() && name.back() == '\r') name.pop_back();
        if (!name.empty() && name != "aac" && name != "ac3" &&
            name != "eac3" && name != "mp2")
            copyAudio = false;
    }

    {
        // VDR's native info sidecar is the only recording metadata writer.
        // NFO stays next to its original media source; no shadow DB exists.
        const auto metadata = adjacentMetadata(plan.sourceFile);
        const std::string currentTitle = safeTitle(metadata.title.empty() ?
            plan.sourceFile.stem().string() : metadata.title);
        require(currentTitle == plan.title, "NFO title changed during import");
        std::ofstream info(stagedRecording / "info", std::ios::binary | std::ios::trunc);
        require(static_cast<bool>(info), "cannot create VDR metadata");
        info << renderNativeVdrRecordingInfo(plan, metadata, confirmedMetadata);
        info.flush();
        require(static_cast<bool>(info), "metadata write failed");
    }
    if (confirmedMetadata != nullptr || historical != nullptr) {
        std::ofstream origin(stagedRecording / ".vdr-suite-import-origin",
            std::ios::binary | std::ios::trunc);
        require(static_cast<bool>(origin), "cannot write import origin");
        origin << nativeImportOrigin(plan);
        origin.flush();
        require(static_cast<bool>(origin), "import origin write failed");
    }
    stageOptionalSubtitle(plan.sourceFile, stagedRecording);

    const auto output = stagedRecording / "00001.ts";
    // FFmpeg may otherwise consume all free space on badly behaved inputs.
    // Its -fs threshold is additionally checked before publishing: hitting
    // the threshold can return exit 0 with a truncated transport stream.
    const auto outputLimit = static_cast<std::uint64_t>(plan.sourceBytes) * 2 +
                             16 * kMiB;
    std::vector<std::string> encode = {
        runner.executable(MediaTool::ffmpeg), "-nostdin", "-hide_banner", "-v", "error",
        "-i", stagedSource.string(), "-map", "0:v:0", "-map", "0:a?",
        "-sn"
    };
    if (copyVideo)
        encode.insert(encode.end(), {"-c:v", "copy"});
    else {
        encode.insert(encode.end(), {
            "-c:v", "libx264", "-preset", encoding.importH264Preset,
            "-crf", std::to_string(encoding.importH264Crf),
            "-profile:v", "main", "-pix_fmt", "yuv420p", "-threads", "2",
            "-g", "50"
        });
    }
    // Compatible video does not imply compatible audio in an MKV/WebM.
    if (copyAudio)
        encode.insert(encode.end(), {"-c:a", "copy"});
    else
        encode.insert(encode.end(), {"-c:a", "aac", "-b:a", "192k"});
    encode.insert(encode.end(), {
        "-fs", std::to_string(outputLimit), "-f", "mpegts",
        "-y", output.string()
    });
    reportStage("remux");
    runRequired(runner, MediaTool::ffmpeg, encode);
    reportStage("verify");
    require(nonemptyRegular(output), "import output missing or empty");
    require(fs::file_size(output) < outputLimit,
            "import output reached size limit; incomplete recording rejected");
    // FFmpeg can exit 0 after writing a partial TS. Compare independently
    // probed output duration before generating a VDR index or publishing.
    const double outputDuration = probeDuration(runner, output);
    const double tolerance = std::max(4.0, inputDuration * 0.02);
    bool complete = std::fabs(inputDuration - outputDuration) <= tolerance;
    if (!complete && outputDuration < inputDuration) {
        const double mediaEnd =
            audioVideoEnd(runner, stagedSource, outputDuration);
        complete = mediaEnd > 0.0 &&
            // Absolute bound: the 2 % container tolerance does not apply here.
            std::fabs(mediaEnd - outputDuration) <= 4.0;
    }
    require(complete,
            "import duration differs from source; incomplete output rejected");
    const auto encodedVideo = runner.run({
        runner.executable(MediaTool::ffprobe), "-v", "error", "-select_streams", "v:0",
        "-show_entries", "stream=codec_name",
        "-of", "default=nw=1:nk=1", output.string()
    }, true);
    const std::string expectedCodec = copyVideo ? codec : "h264";
    require(encodedVideo.exitCode == 0 &&
            parseProbedVideoCodec(encodedVideo.output) == expectedCodec,
            "import output video codec verification failed");
    if (!copyVideo) {
        const auto profile = runner.run({
            runner.executable(MediaTool::ffprobe), "-v", "error",
            "-select_streams", "v:0", "-show_entries", "stream=profile,pix_fmt",
            "-of", "default=nw=1", output.string()
        }, true);
        require(profile.exitCode == 0 && vdrEightBitMainProfile(profile.output),
                "import output is not VDR-compatible H.264 Main 8-bit");
    }
    const auto transport = runner.run({
        runner.executable(MediaTool::ffprobe), "-v", "error",
        "-select_streams", "a", "-show_entries",
        "stream=codec_name:format=format_name", "-of", "default=nw=1",
        output.string()
    }, true);
    require(transport.exitCode == 0 && transport.output.size() <= 2048 &&
            vdrMpegTsAudioReadback(transport.output),
            "import output has incompatible MPEG-TS or audio");
    // Share the established output budget with the sidecar. Both outputs
    // stay private and are promoted together only after readback and indexing.
    reportStage("subtitles");
    stageEmbeddedBitmapSubtitles(runner, stagedSource, stagedRecording,
        outputLimit - fs::file_size(output));
    reportStage("index");
    runRequired(runner, MediaTool::vdr,
                {runner.executable(MediaTool::vdr), "--genindex=" + stagedRecording.string()});
    require(nonemptyRegular(stagedRecording / "index"), "VDR index missing or empty");
    require(same(before, signature(plan.sourceFile)), "source changed during media processing");
    require(fs::remove(stagedSource), "cannot remove private source snapshot");
    if (historical) checkHistoricalImportLocked(plan, lock.fd, *historical,
                                                confirmedMetadata, stage.path);
    rejectSymlinkComponents(plan.titleDirectory);
    require(!containsRecording(plan.titleDirectory), "duplicate appeared before commit");

    // All expensive work is finished before any VDR directory is created.
    // Build only the missing relative hierarchy, retaining pre-existing folders.
    CreatedTitleDirectories newDirectories;
    fs::path current = plan.videoRoot;
    const fs::path relative =
        plan.titleDirectory.lexically_relative(plan.videoRoot);
    require(!relative.empty() && relative != fs::path("."),
            "invalid VDR destination hierarchy");
    for (const auto& part : relative) {
        require(part != "." && part != ".." && !part.empty(),
                "invalid VDR destination component");
        current /= part;
        const auto status = fs::symlink_status(current);
        require(!fs::is_symlink(status), "symlinked VDR folder is prohibited");
        if (fs::exists(status)) {
            require(fs::is_directory(status), "VDR destination is not a directory");
        } else {
            require(fs::create_directory(current), "cannot create VDR folder");
            newDirectories.paths.push_back(current);
            applyNewTitlePermissions(current);
        }
    }
    require(!containsRecording(plan.titleDirectory),
            "duplicate appeared before recording publication");
    const auto destination = plan.titleDirectory / leaf;
    require(!fs::exists(destination), "destination recording already exists");
    // Historical retry also fences against an archive switch while the
    // destination hierarchy was created.
    if (historical) require(historical->archiveIdentity ==
        mediaImportArchiveIdentity(plan.videoRoot), "historical retry archive identity changed");
    // Prefer the kernel's atomic no-replace operation. Older kernels and
    // some filesystems do not implement its flags.
    applyRecordingPublicationPermissions(stagedRecording, plan.titleDirectory);
    if (publicationStarted) *publicationStarted = true;
    reportStage("publish");
    promoteImportRecording(stagedRecording, destination);
    newDirectories.paths.clear(); // retain directories only after visible .rec exists
    notifyVdrRecordingsChanged(plan.videoRoot);
    return destination;
}

NativeProcessRunner::NativeProcessRunner(
    std::chrono::seconds maximum, MediaToolExecutables executables,
    std::function<void()> keepAlive,
    std::chrono::milliseconds keepAliveInterval,
    std::function<MediaEncodingSettings()> encodingProvider)
    : maximum_(maximum), executables_(std::move(executables)),
      keepAlive_(std::move(keepAlive)),
      keepAliveInterval_(keepAliveInterval),
      encodingProvider_(std::move(encodingProvider)) {
    require(keepAliveInterval_.count() >= 1 &&
            keepAliveInterval_ <= std::chrono::seconds(60),
            "invalid media keep-alive interval");
    require(maximum_.count() >= 1 && maximum_.count() <= 24 * 3600,
            "invalid native media command deadline");
    require(executables_.valid(), "invalid backend media tool executable path");
}

bool NativeProcessRunner::refreshForNextJob() {
    if (!encodingProvider_) return true;
    try {
        auto fresh = encodingProvider_();
        if (!fresh.valid()) return false;
        executables_.encoding = std::move(fresh);
        return true;
    } catch (...) { return false; }
}

ProcessResult NativeProcessRunner::run(const std::vector<std::string>& args,
                                       bool captureOutput) {
    // Only the packet-tail probe may return more than the small default.
    // Subtitle inventories grow with the track count (Blu-ray and web
    // releases carry dozens), so they share the larger bounded ceiling.
    const auto selected = std::find(args.begin(), args.end(), "-select_streams");
    const bool packetProbe =
        std::find(args.begin(), args.end(), "-read_intervals") != args.end() ||
        (selected != args.end() && selected + 1 != args.end() &&
         *(selected + 1) == "s");
    const std::size_t captureLimit =
        packetProbe ? kMaxCapturedOutput : kMaxProcessOutput;
    require(!args.empty() && !args[0].empty() && args[0][0] == '/',
            "absolute external command required");
    // Non-probe FFmpeg stderr previously went to /dev/null. Retain only
    // fixed diagnostic categories from a bounded tail, never raw stderr.
    const bool captureDiagnostic = !captureOutput &&
        args[0] == executable(MediaTool::ffmpeg);
    const bool capture = captureOutput || captureDiagnostic;
    int pipefd[2]{-1, -1};
    if (capture)
        require(::pipe2(pipefd, O_CLOEXEC | O_NONBLOCK) == 0,
                "media command pipe failed");
    const pid_t pid = ::fork();
    if (pid < 0) {
        if (capture) { ::close(pipefd[0]); ::close(pipefd[1]); }
        throw std::runtime_error("fork failed");
    }
    if (pid == 0) {
        // Keep the exact protected shared maintenance lock across execv.
        // If the Agent crashes while ffmpeg is still running, the kernel
        // lock must remain held by that child until it terminates.
        if (maintenanceLockFd_ >= 0) {
            const int flags = ::fcntl(maintenanceLockFd_, F_GETFD);
            if (flags < 0 ||
                ::fcntl(maintenanceLockFd_, F_SETFD,
                        flags & ~FD_CLOEXEC) != 0)
                ::_exit(127);
        }
        // The child remains in the Agent handler's process group: the
        // canonical Agent deadline can terminate it even if this parent dies.
        const int nullfd = ::open("/dev/null", O_RDWR | O_CLOEXEC);
        if (nullfd < 0) _exit(127);
        ::dup2(nullfd, STDIN_FILENO);
        ::dup2(nullfd, STDERR_FILENO);
        if (captureDiagnostic) {
            ::close(pipefd[0]);
            // Only the reader is nonblocking; FFmpeg must not lose stderr
            // merely because the bounded pipe is temporarily full.
            const int flags = ::fcntl(pipefd[1], F_GETFL);
            if (flags < 0 || ::fcntl(pipefd[1], F_SETFL, flags & ~O_NONBLOCK) < 0)
                ::_exit(127);
            ::dup2(pipefd[1], STDERR_FILENO);
            ::close(pipefd[1]);
        }
        if (captureOutput) {
            ::close(pipefd[0]);
            ::dup2(pipefd[1], STDOUT_FILENO);
            ::close(pipefd[1]);
        } else {
            ::dup2(nullfd, STDOUT_FILENO);
        }
        ::close(nullfd);
        std::vector<char*> argv;
        for (const auto& arg : args)
            argv.push_back(const_cast<char*>(arg.c_str()));
        argv.push_back(nullptr);
        ::execv(argv[0], argv.data());
        _exit(127);
    }
    if (capture) ::close(pipefd[1]);
    ProcessResult result;
    int status = 0;
    bool exited = false;
    bool eof = !capture;
    bool failed = false;
    const auto limit = std::chrono::steady_clock::now() + maximum_;
    auto nextKeepAlive =
        std::chrono::steady_clock::now() + keepAliveInterval_;
    while (!exited || !eof) {
        // The Agent event loop is blocked while a native media process runs.
        // Renew the existing lease from this SAME thread, without polling a
        // command or spawning a second executor. A transient heartbeat
        // failure must never kill the already-running encoder.
        if (!exited && keepAlive_ &&
            std::chrono::steady_clock::now() >= nextKeepAlive) {
            try { keepAlive_(); } catch (...) {}
            nextKeepAlive =
                std::chrono::steady_clock::now() + keepAliveInterval_;
        }
        if (!exited) {
            const pid_t waited = ::waitpid(pid, &status, WNOHANG);
            if (waited == pid) exited = true;
            else if (waited < 0 && errno != EINTR) { failed = true; break; }
        }
        if (capture && !eof) {
            std::array<char, 512> buffer{};
            for (int round = 0; !captureDiagnostic || round < 256; ++round) {
                const ssize_t count = ::read(pipefd[0], buffer.data(), buffer.size());
                if (count > 0) {
                    if (captureDiagnostic) {
                        result.output.append(buffer.data(), static_cast<std::size_t>(count));
                        if (result.output.size() > 8192)
                            result.output.erase(0, result.output.size() - 8192);
                    } else if (result.output.size() +
                        static_cast<std::size_t>(count) <= captureLimit)
                        result.output.append(buffer.data(), static_cast<std::size_t>(count));
                    else failed = true;
                } else if (count == 0) {
                    eof = true;
                    break;
                } else if (errno == EINTR) continue;
                else if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                else { failed = true; break; }
            }
        }
        const bool timeExpired = std::chrono::steady_clock::now() >= limit;
        if (failed || timeExpired) {
            result.timedOut = timeExpired;
            failed = true;
            break;
        }
        if (exited && eof) break;
        struct pollfd readFd{
            capture && !eof ? pipefd[0] : -1, POLLIN, 0};
        (void)::poll(&readFd, 1, 25);
    }
    if (!exited) {
        (void)::kill(pid, SIGKILL);
        while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    }
    if (capture) ::close(pipefd[0]);
    result.exitCode = !failed && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    if (captureDiagnostic) {
        std::string diagnostic;
        if (!failed && result.exitCode != 0) {
            static constexpr const char* known[][2] = {
                {"No space left", "ffmpeg_no_space"},
                {"Permission denied", "ffmpeg_permission_denied"},
                {"Read-only file system", "ffmpeg_read_only"},
                {"Input/output error", "ffmpeg_io_error"},
                {"Unsupported channel layout", "ffmpeg_audio_channel_layout"},
                {"Error while opening encoder", "ffmpeg_encoder_open_failed"},
                {"Could not write header", "ffmpeg_mux_header_failed"},
                {"Invalid data found", "ffmpeg_invalid_data"}};
            for (const auto& entry : known)
                if (result.output.find(entry[0]) != std::string::npos) {
                    diagnostic = entry[1];
                    break;
                }
        }
        result.output = std::move(diagnostic);
    } else if (failed) result.output = "external media command failed or timed out";
    return result;
}

} // namespace vdrsuite::mediatools
