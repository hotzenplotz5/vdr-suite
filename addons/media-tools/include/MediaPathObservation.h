#pragma once

// Advisory local Agent -> local source editor snapshot. No path, title or
// credential is stored. Never used as an authorization or execution input.
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <fcntl.h>
#include <iomanip>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <vector>

namespace vdrsuite::mediatools::paths {
inline constexpr char State[] = "/var/lib/vdr-suite/backend-agent";
inline constexpr char Report[] = "media-paths.status";

inline std::string revision(const std::string& contents) {
    std::uint64_t hash = UINT64_C(14695981039346656037);
    for (unsigned char c : contents) {
        hash ^= c;
        hash *= UINT64_C(1099511628211);
    }
    std::ostringstream result;
    result << std::hex << std::setw(16) << std::setfill('0') << hash;
    return result.str();
}

struct Access {
    bool read = false, write = false, traverse = false;
    int mount = -1; // 0 writable, 1 read-only, -1 unknown
    bool available = false;
};

inline Access observe(const std::string& path) {
    std::error_code ec;
    const auto canonical = std::filesystem::canonical(path, ec);
    if (ec || canonical.string() != path || !std::filesystem::is_directory(canonical, ec))
        return {};
    struct statvfs fs{};
    const int mount = ::statvfs(path.c_str(), &fs) ? -1 : (fs.f_flag & ST_RDONLY ? 1 : 0);
    const auto allowed = [&](int mode) {
        return ::faccessat(AT_FDCWD, path.c_str(), mode, AT_EACCESS) == 0;
    };
    return {allowed(R_OK), allowed(W_OK) && mount != 1, allowed(X_OK), mount, true};
}

inline std::string encode(const std::string& rev, const std::string& backend,
                          const std::vector<std::string>& roots) {
    std::ostringstream out;
    out << "MP1 " << backend << ' ' << rev << ' ' << ::geteuid() << ' ' << ::getegid()
        << ' ' << ::getpid() << '\n';
    for (const auto& root : roots) {
        const auto a = observe(root);
        out << a.available << ' ' << a.read << ' ' << a.write << ' '
            << a.traverse << ' ' << a.mount << '\n';
    }
    return out.str();
}

inline int stateDirectory(const char* directory) {
    int fd = ::open(directory, O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW);
    struct stat st{};
    if (fd >= 0 && (::fstat(fd, &st) || st.st_uid == 0 || (st.st_mode & 0077) ||
                    (::geteuid() && st.st_uid != ::geteuid()))) {
        ::close(fd);
        return -1;
    }
    return fd;
}

inline std::string readReport(int dir) {
    const int fd = ::openat(dir, Report, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return {};
    struct stat st{}, parent{};
    char data[1024];
    const auto now = std::time(nullptr);
    ssize_t n = 0;
    if (!::fstat(dir, &parent) && !::fstat(fd, &st) && S_ISREG(st.st_mode) &&
        st.st_uid == parent.st_uid && st.st_nlink == 1 && !(st.st_mode & 0077) &&
        st.st_size > 0 && st.st_size < 1024 && st.st_mtime <= now && now-st.st_mtime <= 120)
        n = ::read(fd, data, sizeof(data));
    ::close(fd);
    return n > 0 && n == st.st_size ? std::string(data, n) : std::string{};
}

inline void publish(const std::string& bytes, const char* directory = State) {
    const int dir = stateDirectory(directory);
    if (dir < 0) return;
    if (readReport(dir) != bytes) {
        const auto name = std::string(".media-paths.") + std::to_string(::getpid());
        int fd = ::openat(dir, name.c_str(), O_WRONLY | O_CLOEXEC | O_EXCL |
                          O_CREAT | O_NOFOLLOW, 0600);
        if (fd >= 0) {
            const bool ok = ::write(fd, bytes.data(), bytes.size()) == ssize_t(bytes.size());
            if (::close(fd) || !ok || ::renameat(dir, name.c_str(), dir, Report))
                ::unlinkat(dir, name.c_str(), 0);
        }
    }
    ::close(dir);
}

struct Snapshot {
    uid_t uid = 0;
    gid_t gid = 0;
    std::vector<Access> roots;
};
inline Snapshot read(const std::string& backend, const std::string& rev, std::size_t count,
                     const char* directory = State) {
    const int dir = stateDirectory(directory);
    if (dir < 0) return {};
    struct stat parent{};
    std::istringstream input(readReport(dir));
    const bool valid = !::fstat(dir, &parent);
    ::close(dir);
    Snapshot out;
    std::string version, id, revisionText;
    pid_t pid = 0;
    if (!valid || !(input >> version >> id >> revisionText >> out.uid >> out.gid >> pid) ||
        version != "MP1" || id != backend || revisionText != rev || out.uid != parent.st_uid ||
        pid <= 1 || count > 18) return {};
    struct stat process{};
    if (::stat(("/proc/" + std::to_string(pid)).c_str(), &process) ||
        process.st_uid != out.uid) return {};
    for (std::size_t i = 0; i < count; ++i) {
        Access a;
        if (!(input >> a.available >> a.read >> a.write >> a.traverse >> a.mount) ||
            a.mount < -1 || a.mount > 1) return {};
        out.roots.push_back(a);
    }
    input >> std::ws;
    return input.eof() ? out : Snapshot{};
}
}
