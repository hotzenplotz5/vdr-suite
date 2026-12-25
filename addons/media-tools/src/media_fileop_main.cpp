// vdr-suite-media-fileop: one delete or marker rename per socket connection.
// Hardened against TOCTOU, symlink traversal, malformed integers, and peer spoofing.

#include "MediaFileOpClient.h"
#include "MediaImportDecisionMarker.h"

#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace vdrsuite::mediatools;

namespace {

bool hasDotDot(const fs::path& p)
{
    for (const auto& part : p) {
        if (part == "..") return true;
    }
    return false;
}

bool within(const fs::path& tree, const fs::path& path)
{
    if (!tree.is_absolute() || !path.is_absolute()) return false;
    if (hasDotDot(tree) || hasDotDot(path)) return false;
    const auto [tIt, pIt] = std::mismatch(tree.begin(), tree.end(), path.begin(), path.end());
    return tIt == tree.end();
}

bool systemPath(const fs::path& source)
{
    if (within("/run/media", source) && source != "/run/media") return false;
    for (const char* tree : {"/bin", "/boot", "/dev", "/etc", "/home", "/lib",
             "/lib64", "/proc", "/root", "/run", "/sbin", "/sys", "/usr",
             "/var/lib/vdr", "/var/lib/vdr-suite"}) {
        const fs::path t(tree);
        if (within(t, source) || within(source, t)) return true;
    }
    return false;
}

bool parseU64(const std::string& s, unsigned long long& out)
{
    if (s.empty()) return false;
    char* end = nullptr;
    errno = 0;
    const unsigned long long v = std::strtoull(s.c_str(), &end, 10);
    if (errno != 0 || end == s.c_str() || *end != '\0') return false;
    out = v;
    return true;
}

bool parseI64(const std::string& s, long long& out)
{
    if (s.empty()) return false;
    char* end = nullptr;
    errno = 0;
    const long long v = std::strtoll(s.c_str(), &end, 10);
    if (errno != 0 || end == s.c_str() || *end != '\0') return false;
    out = v;
    return true;
}

bool registered(const char* ledger, const std::string& source, const std::string& video)
{
    const int fd = ::open(ledger, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return false;
    struct stat info{};
    std::string text;
    bool ok = ::fstat(fd, &info) == 0 && S_ISREG(info.st_mode) && info.st_uid == 0 &&
        !(info.st_mode & 022) && info.st_size >= 0 && info.st_size <= 32768;
    char buffer[4096];
    ssize_t count = 0;
    while (ok && text.size() <= 32768 && (count = ::read(fd, buffer, sizeof(buffer))) > 0)
        text.append(buffer, static_cast<std::size_t>(count));
    ::close(fd);
    if (!ok || count < 0 || text.size() > 32768) return false;
    std::istringstream rows(text);
    for (std::string row; std::getline(rows, row);) {
        std::istringstream columns(row);
        std::string backend, id, rowSource, rowVideo;
        if (std::getline(columns, backend, '\t') && std::getline(columns, id, '\t') &&
            std::getline(columns, rowSource, '\t') &&
            std::getline(columns, rowVideo, '\t') &&
            rowSource == source && rowVideo == video)
            return true;
    }
    return false;
}

bool authorizedPeer(const char* stateDir)
{
    ucred peer{};
    socklen_t size = sizeof(peer);
    if (::getsockopt(0, SOL_SOCKET, SO_PEERCRED, &peer, &size) != 0 ||
        size != sizeof(peer) || peer.uid == 0)
        return false;
    const int fd = ::open(stateDir, O_PATH | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return false;
    struct stat st{};
    const int rc = ::fstat(fd, &st);
    ::close(fd);
    return rc == 0 && S_ISDIR(st.st_mode) && st.st_uid != 0 && peer.uid == st.st_uid;
}

std::vector<std::string> handle(const std::vector<std::string>& f, const char* ledger)
{
    if (f.size() != 11 || f[0] != "1" || f[10] != "end") return {"denied"};
    unsigned long long dev = 0, ino = 0, bytes = 0;
    long long sec = 0, nsec = 0;
    if (!parseU64(f[5], dev) || !parseU64(f[6], ino) || !parseU64(f[7], bytes) ||
        !parseI64(f[8], sec) || !parseI64(f[9], nsec))
        return {"denied"};
    LocalMediaImportSource source;
    source.sourceRoot = f[2];
    source.videoRoot = f[3];
    source.sourceFile = f[4];
    source.sourceDevice = dev;
    source.sourceInode = ino;
    source.sourceBytes = bytes;
    source.sourceMtimeSeconds = sec;
    source.sourceMtimeNanoseconds = nsec;
    if (!within(source.sourceRoot, source.sourceFile) ||
        !registered(ledger, f[2], f[3]) || systemPath(source.sourceRoot) ||
        within(source.videoRoot, source.sourceFile))
        return {"denied"};
    if (f[1] == "delete" || f[1] == "delete_duplicate") {
        const auto evidence = mediaImportSourceEvidence(
            source.sourceFile, source.sourceDevice, source.sourceInode,
            source.sourceBytes, source.sourceMtimeSeconds,
            source.sourceMtimeNanoseconds);
        MediaImportCleanupDiagnostic detail;
        const auto outcome = f[1] == "delete"
            ? cleanupMediaImportSource(source, evidence, &detail)
            : cleanupConfirmedDuplicateSource(source, evidence, &detail);
        return {std::to_string(static_cast<int>(outcome)), detail.step,
                std::to_string(detail.error), detail.unlinked ? "1" : "0"};
    }
    MediaImportMarkerDecision decision;
    if (f[1] == "desktop") decision = MediaImportMarkerDecision::desktop;
    else if (f[1] == "skip") decision = MediaImportMarkerDecision::skip;
    else if (f[1] == "duplicate") decision = MediaImportMarkerDecision::duplicate;
    else if (f[1] == "release") decision = MediaImportMarkerDecision::release;
    else return {"denied"};
    return {std::to_string(static_cast<int>(markMediaImportSource(source, decision)))};
}

} // namespace

int main(int argc, char** argv)
{
    if (argc != 3) return 2;
    const bool allowed = authorizedPeer(argv[2]);
    const timeval timeout{10, 0};
    ::setsockopt(0, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    std::string request;
    char buffer[4096];
    ssize_t count = 0;
    while (request.size() <= 16384 && (count = ::read(0, buffer, sizeof(buffer))) > 0)
        request.append(buffer, static_cast<std::size_t>(count));
    if (count != 0 || request.size() > 16384) return 1;
    std::vector<std::string> answer{"denied"};
    try { if (allowed) answer = handle(fileop::split(request), argv[1]); } catch (...) {}
    std::fprintf(stderr, "MEDIA_FILEOP=%s\n", !allowed ? "PEER_DENIED" :
                 (answer[0] == "denied" ? "DENIED" : "HANDLED"));
    const std::string data = fileop::join(answer);
    std::size_t sent = 0;
    while (sent < data.size()) {
        const ssize_t n = ::send(0, data.data() + sent, data.size() - sent, MSG_NOSIGNAL);
        if (n <= 0) return 1;
        sent += static_cast<std::size_t>(n);
    }
    return 0;
}
