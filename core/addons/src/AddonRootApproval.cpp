#include "AddonRootApproval.h"
#include "AddonInstalledManifest.h"

#include <cerrno>
#include <fcntl.h>
#include <map>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace vdrsuite::addons {
namespace {
struct Fd {
    int value = -1;
    explicit Fd(int v = -1) : value(v) {}
    ~Fd() { if (value >= 0) ::close(value); }
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    Fd(Fd&& other) noexcept : value(other.value) { other.value = -1; }
    Fd& operator=(Fd&& other) noexcept {
        if (this != &other) {
            if (value >= 0) ::close(value);
            value = other.value;
            other.value = -1;
        }
        return *this;
    }
};

bool components(const std::string& path, std::vector<std::string>& out)
{
    if (path.empty() || path.front() != '/' || path.size() > 4096 ||
        path.find('\0') != std::string::npos)
        return false;
    if (path == "/") return true;
    if (path.back() == '/') return false;
    std::size_t at = 1;
    while (at < path.size()) {
        const auto end = path.find('/', at);
        const auto item = path.substr(
            at, end == std::string::npos ? end : end - at);
        if (item.empty() || item == "." || item == "..") return false;
        out.push_back(item);
        if (end == std::string::npos) break;
        at = end + 1;
    }
    return true;
}

bool safeDirectory(int fd)
{
    struct stat st{};
    return ::fstat(fd, &st) == 0 &&
        S_ISDIR(st.st_mode) && st.st_uid == 0 &&
        (st.st_mode & 0022) == 0;
}

bool stable(const struct stat& a, const struct stat& b)
{
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino &&
        a.st_size == b.st_size && a.st_uid == b.st_uid &&
        a.st_mode == b.st_mode && a.st_nlink == b.st_nlink &&
        a.st_mtim.tv_sec == b.st_mtim.tv_sec &&
        a.st_mtim.tv_nsec == b.st_mtim.tv_nsec &&
        a.st_ctim.tv_sec == b.st_ctim.tv_sec &&
        a.st_ctim.tv_nsec == b.st_ctim.tv_nsec;
}

bool validBackendId(const std::string& backendId)
{
    if (backendId.empty() || backendId.size() > 128 ||
        backendId == "." || backendId == "..") return false;
    for (const unsigned char c : backendId)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '-' || c == '_' ||
              c == '.' || c == ':'))
            return false;
    return true;
}

bool validDigest(const std::string& digest)
{
    if (digest.size() != 64) return false;
    for (const auto ch : digest)
        if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f')))
            return false;
    return true;
}

bool parseApproval(const std::string& data, const std::string& backendId,
                   RootApprovalResult& result)
{
    using installed_manifest_detail::Field;
    using installed_manifest_detail::Parser;
    std::map<std::string, Field> fields;
    if (!Parser(data).parse(fields)) return false;

    // The filename remains the authority for scope. Accept the redundant
    // backendId emitted by some package tools only when it agrees.
    const auto scope = fields.find("backendId");
    if (scope != fields.end()) {
        if (backendId.empty() || scope->second.kind != Field::Kind::string ||
            scope->second.text != backendId) return false;
        fields.erase(scope);
    }
    if (fields.size() != 7) return false;
    const auto getString = [&](const char* key) -> const std::string* {
        const auto it = fields.find(key);
        return it != fields.end() && it->second.kind == Field::Kind::string
            ? &it->second.text : nullptr;
    };
    const auto schema = fields.find("schemaVersion");
    const auto* id = getString("id");
    const auto* package = getString("package");
    const auto* origin = getString("origin");
    const auto* sha256 = getString("sha256");
    const auto* state = getString("state");
    const auto* version = getString("version");
    if (schema == fields.end() || schema->second.kind != Field::Kind::number ||
        schema->second.text != "1" || !id || *id != "rectools" ||
        !package || *package != "vdr-suite-addon-media-tools" ||
        !origin || (*origin != "manual" && *origin != "debian" &&
                    (*origin != "package" || backendId.empty())) ||
        !sha256 || !validDigest(*sha256) ||
        !version || !installed_manifest_detail::validVersion(*version) ||
        !state || (*state != "approved" && *state != "revoked"))
        return false;
    if (*state == "revoked") {
        result.status = RootApprovalStatus::revoked;
        return true;
    }
    result.status = RootApprovalStatus::approved;
    result.origin = *origin == "package" ? InstallOrigin::package :
        *origin == "manual" ? InstallOrigin::manual : InstallOrigin::debian;
    result.version = *version;
    result.sha256 = *sha256;
    return true;
}
} // namespace

static RootApprovalResult readLegacyMediaToolsApproval(
    const std::string& root, const std::string& backendId)
{
    if (!backendId.empty() && !validBackendId(backendId))
        return {RootApprovalStatus::invalidRoot, InstallOrigin::absent, {}, {}};
    const std::string approvalName = backendId.empty()
        ? "rectools.json" : "rectools." + backendId + ".json";
    std::vector<std::string> parts;
    if (!components(root, parts))
        return {RootApprovalStatus::invalidRoot, InstallOrigin::absent, {}, {}};
    for (const auto* part : {"etc", "vdr-suite", "addon-approvals"})
        parts.emplace_back(part);
    Fd current(::open("/", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (current.value < 0)
        return {RootApprovalStatus::ioError, InstallOrigin::absent, {}, {}};
    for (const auto& part : parts) {
        if (!safeDirectory(current.value))
            return {RootApprovalStatus::unsafeDirectory, InstallOrigin::absent, {}, {}};
        Fd next(::openat(current.value, part.c_str(),
                         O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
        if (next.value < 0)
            return {errno == ENOENT ? RootApprovalStatus::missing :
                RootApprovalStatus::unsafeDirectory, InstallOrigin::absent, {}, {}};
        current = std::move(next);
    }
    if (!safeDirectory(current.value))
        return {RootApprovalStatus::unsafeDirectory, InstallOrigin::absent, {}, {}};
    Fd record(::openat(current.value, approvalName.c_str(),
                       O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
    if (record.value < 0)
        return {errno == ENOENT ? RootApprovalStatus::missing :
            RootApprovalStatus::unsafeRecord, InstallOrigin::absent, {}, {}};
    struct stat first{};
    if (::fstat(record.value, &first) != 0)
        return {RootApprovalStatus::ioError, InstallOrigin::absent, {}, {}};
    if (!S_ISREG(first.st_mode) || first.st_uid != 0 ||
        (first.st_mode & 0022) != 0 || first.st_nlink != 1 ||
        first.st_size <= 0 || first.st_size > 4096)
        return {RootApprovalStatus::unsafeRecord, InstallOrigin::absent, {}, {}};
    std::string raw(static_cast<std::size_t>(first.st_size), '\0');
    std::size_t readBytes = 0;
    while (readBytes < raw.size()) {
        const ssize_t n = ::read(record.value, &raw[readBytes],
                                 raw.size() - readBytes);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0)
            return {RootApprovalStatus::changedDuringRead, InstallOrigin::absent, {}, {}};
        readBytes += static_cast<std::size_t>(n);
    }
    struct stat last{};
    if (::fstat(record.value, &last) != 0 || !stable(first, last))
        return {RootApprovalStatus::changedDuringRead, InstallOrigin::absent, {}, {}};

    RootApprovalResult result;
    if (!parseApproval(raw, backendId, result))
        return {RootApprovalStatus::invalidRecord, InstallOrigin::absent, {}, {}};
    return result;
}

RootApprovalResult readRootMediaToolsApproval(
    const std::string& root, const std::string& backendId)
{
    const auto legacy = readLegacyMediaToolsApproval(root, backendId);
    // Scoped administrator records remain independent Core evidence.
    // Never use an Agent-local legacy record as a scoped fallback.
    if (!backendId.empty() ||
        (legacy.status != RootApprovalStatus::missing && !legacy.approved()))
        return legacy;
    std::string packageSha;
    // The distribution package supplies this checksum at build time, in
    // the existing protected manifest. Never compute an approval from the
    // live executable or an Agent observation.
    const std::string version(kMediaToolsHandlerVersion);
    if (installedMediaToolsManifestMatches(root, version, &packageSha) &&
        !packageSha.empty())
        return {RootApprovalStatus::approved, InstallOrigin::package,
                version, packageSha};
    return legacy;
}
} // namespace vdrsuite::addons
