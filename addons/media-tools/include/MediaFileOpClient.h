#pragma once

// Client of vdr-suite-media-fileop. Used only after the kernel refused the
// Agent's own unlink/rename without effect (EACCES, EPERM, EROFS).

#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#ifndef VDR_SUITE_FILEOP_SOCKET
#define VDR_SUITE_FILEOP_SOCKET "/run/vdr-suite-media-fileop.sock"
#endif

namespace vdrsuite::mediatools::fileop {

inline std::vector<std::string> split(const std::string& data)
{
    std::vector<std::string> fields;
    std::size_t start = 0, end = 0;
    while ((end = data.find('\0', start)) != std::string::npos) {
        fields.push_back(data.substr(start, end - start));
        start = end + 1;
    }
    return fields;
}

inline std::string join(const std::vector<std::string>& fields)
{
    std::string data;
    for (const auto& field : fields) { data += field; data += '\0'; }
    return data;
}

inline bool refused(int error)
{
    return error == EACCES || error == EPERM || error == EROFS;
}

// nullopt: request never reached helper (nothing mutated).
// Empty vector: sent, or connection broke/timed out after dispatch (outcome unknown;
// NEVER treat as provably without effect).
inline std::optional<std::vector<std::string>> call(const std::vector<std::string>& request)
{
#ifdef VDR_SUITE_FILEOP_SERVER
    (void)request;
    return std::nullopt;
#else
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    const std::size_t pathLen = std::strlen(VDR_SUITE_FILEOP_SOCKET);
    if (pathLen == 0 || pathLen >= sizeof(address.sun_path))
        return std::nullopt;
    std::memcpy(address.sun_path, VDR_SUITE_FILEOP_SOCKET, pathLen + 1);
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return std::nullopt;
    const timeval timeout{30, 0};
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
    const std::string data = join(request);
    if (::connect(fd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
        ::close(fd);
        return std::nullopt;
    }
    std::size_t sent = 0;
    while (sent < data.size()) {
        const ssize_t n = ::send(fd, data.data() + sent, data.size() - sent, MSG_NOSIGNAL);
        if (n <= 0) {
            ::close(fd);
            return std::vector<std::string>{};
        }
        sent += static_cast<std::size_t>(n);
    }
    ::shutdown(fd, SHUT_WR);
    std::string answer;
    char buffer[512];
    ssize_t count = 0;
    while (answer.size() < 4096 && (count = ::read(fd, buffer, sizeof(buffer))) > 0)
        answer.append(buffer, static_cast<std::size_t>(count));
    ::close(fd);
    // Only a complete response terminated by EOF is authoritative.
    if (count != 0 || answer.empty() || answer.back() != '\0')
        return std::vector<std::string>{};
    return split(answer);
#endif
}

} // namespace vdrsuite::mediatools::fileop
