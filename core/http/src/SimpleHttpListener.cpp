#include "SimpleHttpListener.h"
#include "HttpListenerWakeup.h"
#include "CoreHomeReadTiming.h"

#include "HttpServerRequest.h"
#include "DvbGuideHttpIngress.h"
#include "HttpServerResponse.h"
#include "DeviceLiveEventHub.h"
#include "BrowserLiveEventSubscription.h"

#include <arpa/inet.h>
#include <algorithm>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <cerrno>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fcntl.h>
#include <iostream>
#include <mutex>
#include <netdb.h>
#include <poll.h>
#include <sstream>
#include <string>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

namespace {

// Bounded diagnostics only: a synchronous listener phase that exceeds the
// Agent's fast-poll timeout must be visible in the daemon journal. This does
// not start a second HTTP handler or let requests race shared Core state.
constexpr auto SLOW_LISTENER_PHASE = std::chrono::seconds(2);

void reportSlowListenerPhase(
    const char* phase,
    std::chrono::steady_clock::time_point started,
    const char* route = nullptr)
{
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - started);
    if (elapsed >= SLOW_LISTENER_PHASE)
        std::cerr << "HTTP_LISTENER_STALL phase=" << phase
                  << " duration_ms=" << elapsed.count()
                  << (route ? " route=" : "") << (route ? route : "") << std::endl;
}

// Trace only fixed phase labels and local monotonic durations. The ordinary
// slow-stall diagnostics remain unchanged.
bool corePerfTrace()
{
    static const bool enabled = [] {
        const char* value = std::getenv("VDR_SUITE_CORE_PERF_TRACE");
        return value && value[0] == '1' && value[1] == '\0';
    }();
    return enabled;
}

void reportCorePerf(const char* phase, std::chrono::microseconds duration)
{
    if (!corePerfTrace()) return;
    std::cerr << ("CORE_PERF phase=" + std::string(phase) +
        " duration_us=" + std::to_string(duration.count()) + "\n");
}

void reportCorePerf(const char* phase, std::chrono::steady_clock::time_point started)
{
    if (!corePerfTrace()) return;
    reportCorePerf(phase, std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - started));
}

const char* coreHandlerPhase(const std::string& path)
{
    if (path == "/api/agent/v1/commands/poll") return "handler.agent_command_poll";
    if (path == "/api/agent/v1/heartbeat") return "handler.agent_heartbeat";
    if (path.rfind("/api/agent/v1/", 0) == 0) return "handler.agent_other";
    if (path.find("recording-playback-sessions") != std::string::npos) return "handler.recording_playback";
    if (path.find("artwork") != std::string::npos) return "handler.artwork";
    if (path.find("genres") != std::string::npos) return "handler.genres";
    if (path.find("recordings") != std::string::npos) return "handler.recordings";
    if (path.find("epg") != std::string::npos) return "handler.epg";
    if (path.find("timers") != std::string::npos) return "handler.timers";
    if (path.find("channels") != std::string::npos) return "handler.channels";
    return "handler.other";
}

// Only direct TCP peers on a private subnet attached to this host are
// eligible for the one-time first-admin browser form. No forwarded headers,
// DNS names or environment-provided network range grants this permission.
bool privateIpv4(uint32_t address)
{
    return (address & 0xff000000U) == 0x0a000000U ||
           (address & 0xfff00000U) == 0xac100000U ||
           (address & 0xffff0000U) == 0xc0a80000U;
}

bool privateIpv6(const in6_addr& address)
{
    return (address.s6_addr[0] & 0xfeU) == 0xfcU ||
           IN6_IS_ADDR_LINKLOCAL(&address);
}

bool directTrustedLanPeer(int clientSocket)
{
    sockaddr_storage peer{};
    socklen_t length = sizeof(peer);
    if (getpeername(clientSocket, reinterpret_cast<sockaddr*>(&peer),
                    &length) != 0) return false;

    if (peer.ss_family == AF_INET) {
        const auto& p = reinterpret_cast<const sockaddr_in&>(peer);
        const uint32_t remote = ntohl(p.sin_addr.s_addr);
        if ((remote & 0xff000000U) == 0x7f000000U) return true;
        if (!privateIpv4(remote)) return false;
    } else if (peer.ss_family == AF_INET6) {
        const auto& p = reinterpret_cast<const sockaddr_in6&>(peer);
        if (IN6_IS_ADDR_LOOPBACK(&p.sin6_addr)) return true;
        if (!privateIpv6(p.sin6_addr)) return false;
    } else {
        return false;
    }

    ifaddrs* interfaces = nullptr;
    if (getifaddrs(&interfaces) != 0) return false;
    bool trusted = false;
    for (ifaddrs* current = interfaces; current != nullptr;
         current = current->ifa_next) {
        if (!current->ifa_addr || !current->ifa_netmask ||
            !(current->ifa_flags & IFF_UP) ||
            (current->ifa_flags & IFF_LOOPBACK) ||
            current->ifa_addr->sa_family != peer.ss_family) continue;

        if (peer.ss_family == AF_INET) {
            const auto& p = reinterpret_cast<const sockaddr_in&>(peer);
            const auto& iface =
                *reinterpret_cast<const sockaddr_in*>(current->ifa_addr);
            const auto& mask =
                *reinterpret_cast<const sockaddr_in*>(current->ifa_netmask);
            const uint32_t remote = ntohl(p.sin_addr.s_addr);
            const uint32_t local = ntohl(iface.sin_addr.s_addr);
            const uint32_t subnetMask = ntohl(mask.sin_addr.s_addr);
            if (privateIpv4(local) && subnetMask != 0 &&
                (remote & subnetMask) == (local & subnetMask)) {
                trusted = true;
                break;
            }
        } else if (peer.ss_family == AF_INET6) {
            const auto& p = reinterpret_cast<const sockaddr_in6&>(peer);
            const auto& iface =
                *reinterpret_cast<const sockaddr_in6*>(current->ifa_addr);
            const auto& mask =
                *reinterpret_cast<const sockaddr_in6*>(current->ifa_netmask);
            if (!privateIpv6(iface.sin6_addr)) continue;
            if (IN6_IS_ADDR_LINKLOCAL(&p.sin6_addr) &&
                p.sin6_scope_id != 0 &&
                p.sin6_scope_id != if_nametoindex(current->ifa_name)) continue;
            bool match = true;
            bool hasMask = false;
            for (std::size_t i = 0; i < 16; ++i) {
                const unsigned char bitMask = mask.sin6_addr.s6_addr[i];
                hasMask = hasMask || bitMask != 0;
                if ((p.sin6_addr.s6_addr[i] & bitMask) !=
                    (iface.sin6_addr.s6_addr[i] & bitMask)) {
                    match = false;
                    break;
                }
            }
            if (match && hasMask) {
                trusted = true;
                break;
            }
        }
    }
    freeifaddrs(interfaces);
    return trusted;
}

constexpr auto DEFAULT_CLIENT_IO_TIMEOUT = std::chrono::seconds(5);
// Use the existing kernel listen backlog as the size of each transport's
// in-flight receive set. When full, leave new sockets in that backlog;
// there is no new HTTP rejection or request-size restriction.
constexpr int LISTEN_BACKLOG = 16;
constexpr std::size_t READ_QUANTUM_BYTES = 64U * 1024U;
constexpr std::size_t IMAGE_WRITER_THREAD_COUNT = 4;
constexpr std::size_t IMAGE_WRITER_MAX_PENDING = 16;
constexpr std::size_t STREAM_WRITER_THREAD_COUNT = 4;
constexpr std::size_t STREAM_WRITER_MAX_PENDING = 4;
constexpr std::size_t DEVICE_EVENT_WRITER_THREADS = 4;
constexpr std::size_t DEVICE_EVENT_MAX_PENDING = 4;
constexpr auto STREAM_FIRST_DATA_TIMEOUT = std::chrono::seconds(5);
// Unlike transient SO_SNDTIMEO wakes, continuous lack of write progress
// cannot be retried forever: it occupies a finite stream worker and
// propagates backpressure through the FIFO to the single native receiver.
constexpr auto STREAM_CLIENT_NO_PROGRESS_TIMEOUT = std::chrono::seconds(15);
constexpr auto STREAM_POLL_INTERVAL = std::chrono::milliseconds(100);

timeval socketTimeoutValue(std::chrono::milliseconds timeout)
{
    if (timeout.count() <= 0) {
        timeout = std::chrono::milliseconds(1);
    }

    const auto totalMicroseconds =
        std::chrono::duration_cast<std::chrono::microseconds>(timeout).count();

    timeval value{};
    value.tv_sec = static_cast<time_t>(totalMicroseconds / 1000000);
    value.tv_usec = static_cast<suseconds_t>(totalMicroseconds % 1000000);
    return value;
}

void configureClientSocketTimeouts(
    int socketFd,
    std::chrono::milliseconds timeout)
{
    const timeval value = socketTimeoutValue(timeout);

    if (setsockopt(
            socketFd,
            SOL_SOCKET,
            SO_RCVTIMEO,
            &value,
            sizeof(value)) != 0) {
        std::cerr
            << "failed to configure HTTP client receive timeout: "
            << std::strerror(errno)
            << std::endl;
    }

    if (setsockopt(
            socketFd,
            SOL_SOCKET,
            SO_SNDTIMEO,
            &value,
            sizeof(value)) != 0) {
        std::cerr
            << "failed to configure HTTP client send timeout: "
            << std::strerror(errno)
            << std::endl;
    }
}

int noSignalSendFlags()
{
#ifdef MSG_NOSIGNAL
    return MSG_NOSIGNAL;
#else
    return 0;
#endif
}

std::string lowerAscii(const std::string& value)
{
    std::string lowered;
    lowered.reserve(value.size());

    for (const char character : value) {
        lowered.push_back(
            static_cast<char>(
                std::tolower(
                    static_cast<unsigned char>(character))));
    }

    return lowered;
}

bool hasHeader(
    const HttpServerResponse& response,
    const std::string& headerName)
{
    const std::string wanted = lowerAscii(headerName);

    for (const auto& header : response.headers) {
        if (lowerAscii(header.first) == wanted) {
            return true;
        }
    }

    return false;
}

std::string responseHeaderValue(
    const HttpServerResponse& response,
    const std::string& headerName)
{
    const std::string wanted = lowerAscii(headerName);

    for (const auto& header : response.headers) {
        if (lowerAscii(header.first) == wanted) {
            return header.second;
        }
    }

    return {};
}

bool isImageResponse(const HttpServerResponse& response)
{
    const std::string contentType =
        lowerAscii(responseHeaderValue(response, "Content-Type"));

    return contentType.compare(0, 6, "image/") == 0;
}

std::string serializedHeaderValue(
    const std::string& headerName,
    const std::string& headerValue)
{
    if (lowerAscii(headerName) == "content-type" &&
        lowerAscii(headerValue) == "application/json") {
        return "application/json; charset=utf-8";
    }

    return headerValue;
}

std::string reasonPhrase(int statusCode)
{
    if (statusCode == 200) return "OK";
    if (statusCode == 204) return "No Content";
    if (statusCode == 400) return "Bad Request";
    if (statusCode == 401) return "Unauthorized";
    if (statusCode == 403) return "Forbidden";
    if (statusCode == 404) return "Not Found";
    if (statusCode == 405) return "Method Not Allowed";
    if (statusCode == 409) return "Conflict";
    if (statusCode == 413) return "Payload Too Large";
    if (statusCode == 500) return "Internal Server Error";
    if (statusCode == 503) return "Service Unavailable";
    return "OK";
}

HttpServerRequest parseRequest(const std::string& rawRequest)
{
    HttpServerRequest request;

    const std::size_t headerEnd = rawRequest.find("\r\n\r\n");

    const std::string headerBlock = rawRequest.substr(0, headerEnd);
    if (headerEnd != std::string::npos) {
        request.body = rawRequest.substr(headerEnd + 4);
    }

    std::istringstream stream(headerBlock);
    std::string requestLine;

    if (!std::getline(stream, requestLine)) {
        return request;
    }

    if (!requestLine.empty() && requestLine.back() == '\r') {
        requestLine.pop_back();
    }

    std::istringstream requestLineStream(requestLine);
    std::string httpVersion;

    requestLineStream
        >> request.method
        >> request.path
        >> httpVersion;

    std::string line;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }

        if (line.empty()) {
            break;
        }

        const std::size_t colon = line.find(':');
        if (colon == std::string::npos) {
            continue;
        }

        std::string key = line.substr(0, colon);
        std::string value = line.substr(colon + 1);

        while (!value.empty() && value.front() == ' ') {
            value.erase(value.begin());
        }

        request.headers[key] = value;
    }

    return request;
}

std::string serializeResponse(
    const HttpServerResponse& response,
    bool streaming)
{
    std::ostringstream stream;

    stream
        << "HTTP/1.1 "
        << response.statusCode
        << " "
        << reasonPhrase(response.statusCode)
        << "\r\n";

    for (const auto& header : response.headers) {
        stream
            << header.first
            << ": "
            << serializedHeaderValue(header.first, header.second)
            << "\r\n";
    }

    if (!hasHeader(response, "Cache-Control")) {
        stream << "Cache-Control: no-cache\r\n";
    }

    if (!hasHeader(response, "X-Content-Type-Options")) {
        stream << "X-Content-Type-Options: nosniff\r\n";
    }

    if (!streaming) {
        stream
            << "Content-Length: "
            << response.body.size()
            << "\r\n";
    }

    stream << "Connection: close\r\n";
    stream << "\r\n";
    // Keep the stream header-only: avoid copying a large payload through
    // both the stream buffer and the returned string on the listener thread.
    std::string serialized = stream.str();
    if (!streaming) serialized.append(response.body);
    return serialized;
}

bool hasCompleteHeaders(const std::string& rawRequest)
{
    return rawRequest.find("\r\n\r\n") != std::string::npos;
}

std::size_t contentLength(const HttpServerRequest& request)
{
    auto iterator = request.headers.find("Content-Length");
    if (iterator == request.headers.end()) {
        return 0;
    }

    char* end = nullptr;
    const unsigned long value =
        std::strtoul(iterator->second.c_str(), &end, 10);

    if (end == iterator->second.c_str()) {
        return 0;
    }

    return static_cast<std::size_t>(value);
}

bool hasCompleteBody(
    const HttpServerRequest& request,
    const std::size_t expectedContentLength)
{
    return request.body.size() >= expectedContentLength;
}

// Socket ownership stays on the listener until a complete request is
// dispatched. Only byte assembly is multiplexed, never API handlers.
struct PendingHttpRequest {
    using Clock = std::chrono::steady_clock;
    const bool local;
    int socket;
    const Clock::time_point started = Clock::now();
    Clock::time_point lastProgress = started;
    std::string headers;
    HttpServerRequest request;
    std::size_t expectedContentLength = 0;
    bool parsed = false;
    bool dvbUpload = false;
    int ingressError = 0;

    PendingHttpRequest(int fd, bool localPeer) : local(localPeer), socket(fd) {}
    ~PendingHttpRequest() { if (socket >= 0) ::close(socket); }
    PendingHttpRequest(const PendingHttpRequest&) = delete;
    PendingHttpRequest& operator=(const PendingHttpRequest&) = delete;

    enum class Read { incomplete, complete, disconnected };
    Read advance()
    {
        char buffer[4096];
        std::size_t readBytes = 0;
        while (readBytes < READ_QUANTUM_BYTES) {
            const ssize_t count = ::recv(socket, buffer, sizeof(buffer), MSG_DONTWAIT);
            if (count < 0 && errno == EINTR) continue;
            if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
                return Read::incomplete;
            if (count <= 0) return Read::disconnected;
            lastProgress = Clock::now();
            readBytes += static_cast<std::size_t>(count);
            if (!parsed) {
                headers.append(buffer, static_cast<std::size_t>(count));
                if (!hasCompleteHeaders(headers)) continue;
                request = parseRequest(headers);
                dvbUpload = request.method=="POST" && vdrsuite::http::dvb_guide::route(request.path);
                if (dvbUpload) {
                    ingressError = vdrsuite::http::dvb_guide::contentLength(headers,expectedContentLength);
                    if (!ingressError && request.body.size()>expectedContentLength) ingressError=400;
                    if (ingressError) return Read::complete;
                } else expectedContentLength = contentLength(request);
                parsed = true;
                std::string{}.swap(headers);
            } else {
                if (dvbUpload && static_cast<std::size_t>(count)>expectedContentLength-request.body.size()) {
                    ingressError=400;
                    return Read::complete;
                }
                request.body.append(buffer, static_cast<std::size_t>(count));
            }
            if (hasCompleteBody(request, expectedContentLength))
                return Read::complete;
        }
        return Read::incomplete;
    }

    int release() noexcept { return std::exchange(socket, -1); }
};

bool writeAll(int socketFd, const char* data, std::size_t size,
              const HttpListenerWakeup* wakeup = nullptr,
              const std::function<void()>& onWake = {})
{
    std::size_t offset = 0;

    while (offset < size) {
        const ssize_t written = wakeup && onWake
            ? wakeup->send(socketFd, data + offset, size - offset,
                           noSignalSendFlags(), onWake)
            : send(socketFd, data + offset, size - offset, noSignalSendFlags());

        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) return false;
        offset += static_cast<std::size_t>(written);
    }
    return true;
}

bool writeAll(int socketFd, const std::string& data,
              const HttpListenerWakeup* wakeup = nullptr,
              const std::function<void()>& onWake = {})
{
    return writeAll(socketFd, data.data(), data.size(), wakeup, onWake);
}

std::string imageQueueBusyResponse()
{
    HttpServerResponse response;
    response.statusCode = 503;
    response.headers["Content-Type"] = "text/plain";
    response.headers["Cache-Control"] = "no-store";
    response.body = "image response queue is busy";
    return serializeResponse(response, false);
}

std::string streamQueueBusyResponse()
{
    HttpServerResponse response;
    response.statusCode = 503;
    response.headers["Content-Type"] = "application/json";
    response.headers["Cache-Control"] = "no-store";
    response.body = "{\"error\":{\"code\":\"live_stream_writer_capacity_exhausted\"}}";
    return serializeResponse(response, false);
}

class BufferedResponseWriterPool
{
public:
    BufferedResponseWriterPool(
        std::size_t workerCount,
        std::size_t maximumPending, bool drainOnShutdown = false)
        : maximumPending_(maximumPending), drainOnShutdown_(drainOnShutdown)
    {
        workers_.reserve(workerCount);
        for (std::size_t index = 0; index < workerCount; ++index) {
            workers_.emplace_back([this]() { runWorker(); });
        }
    }

    ~BufferedResponseWriterPool() { shutdown(); }

    BufferedResponseWriterPool(const BufferedResponseWriterPool&) = delete;
    BufferedResponseWriterPool& operator=(const BufferedResponseWriterPool&) = delete;

    bool enqueue(int socketFd, std::string response,
                 std::function<std::string()> deferred = {})
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_ || jobs_.size() >= maximumPending_) return false;
        jobs_.push_back(Job{socketFd, std::move(response), std::move(deferred)});
        condition_.notify_one();
        return true;
    }

    // Transfer only after capacity is confirmed; otherwise retain the
    // original bytes and socket for the synchronous transport fallback.
    bool enqueueRemainder(int socketFd, std::string& response, std::size_t offset)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_ || jobs_.size() >= maximumPending_) return false;
        jobs_.emplace_back();
        Job& job = jobs_.back();
        job.socketFd = socketFd;
        job.response.swap(response);
        job.offset = offset;
        job.ordinary = true;
        job.queuedAt = std::chrono::steady_clock::now();
        condition_.notify_one();
        return true;
    }

    void shutdown()
    {
        std::deque<Job> pending;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stopping_) return;
            stopping_ = true;
            if (!drainOnShutdown_) pending.swap(jobs_);
        }
        for (const Job& job : pending) {
            if (job.socketFd >= 0) close(job.socketFd);
        }
        condition_.notify_all();
        for (std::thread& worker : workers_) {
            if (worker.joinable()) worker.join();
        }
        workers_.clear();
    }

private:
    struct Job
    {
        int socketFd = -1;
        std::string response;
        std::function<std::string()> deferred;
        std::size_t offset = 0;
        bool ordinary = false;
        std::chrono::steady_clock::time_point queuedAt{};
    };

    void runWorker()
    {
        while (true) {
            Job job;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                condition_.wait(lock, [this]() {
                    return stopping_ || !jobs_.empty();
                });
                if (stopping_ && jobs_.empty()) return;
                job = std::move(jobs_.front());
                jobs_.pop_front();
            }
            if (job.deferred) job.response = job.deferred();
            if (job.ordinary) reportCorePerf("http.socket_write_queue", job.queuedAt);
            const auto started = std::chrono::steady_clock::now();
            writeAll(job.socketFd, job.response.data() + job.offset,
                     job.response.size() - job.offset);
            if (job.ordinary) reportCorePerf("http.socket_write_async", started);
            close(job.socketFd);
        }
    }

    const std::size_t maximumPending_;
    const bool drainOnShutdown_;
    std::mutex mutex_;
    std::condition_variable condition_;
    std::deque<Job> jobs_;
    std::vector<std::thread> workers_;
    bool stopping_ = false;
};

class StreamResponseWriterPool
{
public:
    StreamResponseWriterPool(
        std::size_t workerCount,
        std::size_t maximumPending)
        : maximumPending_(maximumPending)
    {
        workers_.reserve(workerCount);
        for (std::size_t index = 0; index < workerCount; ++index) {
            workers_.emplace_back([this]() { runWorker(); });
        }
    }

    ~StreamResponseWriterPool() { shutdown(); }

    StreamResponseWriterPool(const StreamResponseWriterPool&) = delete;
    StreamResponseWriterPool& operator=(const StreamResponseWriterPool&) = delete;

    bool enqueue(int socketFd, std::string headers, std::string streamPath,
                 std::function<std::string()> streamRead = {})
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_ || jobs_.size() >= maximumPending_) return false;
        jobs_.push_back(Job{socketFd, std::move(headers), std::move(streamPath), std::move(streamRead),
                            std::chrono::steady_clock::now()});
        condition_.notify_one();
        return true;
    }

    void shutdown()
    {
        std::deque<Job> pending;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stopping_) return;
            stopping_ = true;
            pending.swap(jobs_);
        }
        for (const Job& job : pending) {
            if (job.socketFd >= 0) close(job.socketFd);
        }
        condition_.notify_all();
        for (std::thread& worker : workers_) {
            if (worker.joinable()) worker.join();
        }
        workers_.clear();
    }

private:
    struct Job
    {
        int socketFd = -1;
        std::string headers;
        std::string streamPath;
        std::function<std::string()> streamRead;
        std::chrono::steady_clock::time_point enqueued;
    };

    bool stopping() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return stopping_;
    }

    bool writeStreamAll(
        int socketFd, const char* data, std::size_t size,
        const std::string& workspaceCorrelation) const
    {
        std::size_t offset = 0;
        auto lastProgress = std::chrono::steady_clock::now();
        while (offset < size) {
            if (stopping()) return false;

            const ssize_t written = send(
                socketFd,
                data + offset,
                size - offset,
                noSignalSendFlags());
            if (written > 0) {
                offset += static_cast<std::size_t>(written);
                lastProgress = std::chrono::steady_clock::now();
                continue;
            }
            if (written < 0 && errno == EINTR) continue;
            if (written < 0 &&
                (errno == EAGAIN || errno == EWOULDBLOCK)) {
                // SO_SNDTIMEO is a wake-up bound, not a stream deadline.
                // But a peer that never consumes bytes must release this
                // worker and FIFO before the upstream receiver overflows.
                if (std::chrono::steady_clock::now() - lastProgress <
                    STREAM_CLIENT_NO_PROGRESS_TIMEOUT)
                    continue;
                std::cerr << "media_stream_terminal workspace="
                          << workspaceCorrelation
                          << " reason=client_send_no_progress" << std::endl;
                return false;
            }
            std::cerr << "media_stream_terminal workspace="
                      << workspaceCorrelation
                      << " reason=client_send_error errno="
                      << (written < 0 ? errno : 0) << std::endl;
            return false;
        }
        return true;
    }

    void stream(Job& job)
    {
        const auto started = std::chrono::steady_clock::now();
        if (!writeAll(job.socketFd, job.headers)) return;
        if (job.streamRead) {
            try {
                while (!stopping()) {
                    const auto bytes = job.streamRead();
                    if (bytes.empty() || !writeStreamAll(job.socketFd,bytes.data(),bytes.size(),"file")) break;
                }
            } catch (...) { /* Source loss terminates the current response. */ }
            return;
        }

        struct stat status {};
        if (::lstat(job.streamPath.c_str(), &status) != 0 || !S_ISFIFO(status.st_mode))
            return;

        const int input = ::open(
            job.streamPath.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (input < 0) return;

        const auto fifoOpened = std::chrono::steady_clock::now();
        const auto firstDataDeadline = fifoOpened + STREAM_FIRST_DATA_TIMEOUT;
        bool sawData = false;
        const std::string correlation =
            std::filesystem::path(job.streamPath).parent_path().filename().string();
        const bool live = std::filesystem::path(job.streamPath).filename() == "live.fmp4";
        const auto ms = [](auto from, auto to) {
            return std::chrono::duration_cast<std::chrono::milliseconds>(to - from).count();
        };
        char buffer[64 * 1024];

        while (!stopping()) {
            pollfd descriptor {};
            descriptor.fd = input;
            descriptor.events = POLLIN;
            const int ready = ::poll(
                &descriptor,
                1,
                static_cast<int>(STREAM_POLL_INTERVAL.count()));
            if (ready < 0) {
                if (errno == EINTR) continue;
                break;
            }

            if (ready > 0 && (descriptor.revents & POLLIN) != 0) {
                const ssize_t received = ::read(input, buffer, sizeof(buffer));
                if (received > 0) {
                    const bool first = !sawData;
                    sawData = true;
                    const auto readAt = first && live ? std::chrono::steady_clock::now() : fifoOpened;
                    if (!writeStreamAll(
                            job.socketFd,
                            buffer,
                            static_cast<std::size_t>(received),
                            correlation)) {
                        break;
                    }
                    if (first && live) {
                        const auto sent = std::chrono::steady_clock::now();
                        std::cerr << "live_first_http_bytes workspace=" << correlation
                                  << " queue_ms=" << ms(job.enqueued, started)
                                  << " headers_fifo_ms=" << ms(started, fifoOpened)
                                  << " fifo_wait_ms=" << ms(fifoOpened, readAt)
                                  << " first_write_ms=" << ms(readAt, sent)
                                  << " total_writer_ms=" << ms(job.enqueued, sent)
                                  << " bytes=" << received << std::endl;
                    }
                    continue;
                }
                if (received < 0 &&
                    (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) {
                    continue;
                }
                if (received == 0 && sawData) break;
            }

            if (ready > 0 &&
                (descriptor.revents & (POLLERR | POLLNVAL)) != 0) {
                break;
            }
            if (ready > 0 && (descriptor.revents & POLLHUP) != 0 && sawData)
                break;

            if (!sawData && std::chrono::steady_clock::now() >= firstDataDeadline)
                break;
        }

        if (live && !sawData)
            std::cerr << "live_first_http_bytes_missing workspace=" << correlation
                      << " elapsed_ms=" << ms(job.enqueued, std::chrono::steady_clock::now())
                      << std::endl;
        ::close(input);
    }

    void runWorker()
    {
        while (true) {
            Job job;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                condition_.wait(lock, [this]() {
                    return stopping_ || !jobs_.empty();
                });
                if (stopping_ && jobs_.empty()) return;
                job = std::move(jobs_.front());
                jobs_.pop_front();
            }
            stream(job);
            close(job.socketFd);
        }
    }

    const std::size_t maximumPending_;
    mutable std::mutex mutex_;
    std::condition_variable condition_;
    std::deque<Job> jobs_;
    std::vector<std::thread> workers_;
    bool stopping_ = false;
};


// Device events have a separate, bounded writer pool. Streaming clients may
// occupy a worker for up to two minutes but must never exhaust media FIFO or
// image writers. Every queued job already passed SecurityHttpGate admission.
class DeviceEventResponseWriterPool {
public:
    explicit DeviceEventResponseWriterPool(bool agentCommands = false)
        : agentCommands_(agentCommands)
    {
        try {
            workers_.reserve(DEVICE_EVENT_WRITER_THREADS);
            for (std::size_t i = 0; i < DEVICE_EVENT_WRITER_THREADS; ++i)
                workers_.emplace_back([this]() { runWorker(); });
        } catch (...) {
            shutdown();
            throw;
        }
    }

    ~DeviceEventResponseWriterPool() { shutdown(); }

    bool enqueue(int fd, std::string headers,
                 std::shared_ptr<DeviceLiveEventSubscription> subscriber)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_ || jobs_.size() >= DEVICE_EVENT_MAX_PENDING)
            return false;
        jobs_.push_back(Job{fd, std::move(headers), std::move(subscriber), nullptr});
        condition_.notify_one();
        return true;
    }

    bool enqueue(int fd, std::string headers,
                 std::shared_ptr<BrowserLiveEventSubscription> subscriber)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_ || jobs_.size() >= DEVICE_EVENT_MAX_PENDING)
            return false;
        jobs_.push_back(Job{fd, std::move(headers), nullptr, std::move(subscriber)});
        condition_.notify_one();
        return true;
    }

    void shutdown()
    {
        std::deque<Job> pending;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stopping_) return;
            stopping_ = true;
            pending.swap(jobs_);
        }
        for (auto& job : pending) {
            if (job.subscriber) job.subscriber->close();
            if (job.browserSubscriber) job.browserSubscriber->close();
            ::close(job.fd);
        }
        condition_.notify_all();
        for (auto& worker : workers_)
            if (worker.joinable()) worker.join();
    }

private:
    struct Job {
        int fd;
        std::string headers;
        std::shared_ptr<DeviceLiveEventSubscription> subscriber;
        std::shared_ptr<BrowserLiveEventSubscription> browserSubscriber;
    };

    bool stopping() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return stopping_;
    }

    bool sendBounded(int fd, const std::string& data) const {
        std::size_t offset = 0;
        int timeoutCount = 0;
        while (offset < data.size()) {
            if (stopping()) return false;
            const ssize_t sent = ::send(fd, data.data() + offset,
                data.size() - offset, noSignalSendFlags());
            if (sent > 0) {
                offset += static_cast<std::size_t>(sent);
                timeoutCount = 0;
            } else if (sent < 0 && errno == EINTR) {
                continue;
            } else if (sent < 0 &&
                      (errno == EAGAIN || errno == EWOULDBLOCK) &&
                      ++timeoutCount < 2) {
                continue;
            } else {
                return false;
            }
        }
        return true;
    }

    void write(Job& job) {
        if (!sendBounded(job.fd, job.headers)) return;
        auto lastHeartbeat = std::chrono::steady_clock::now();
        while (!stopping()) {
            std::string frame;
            std::chrono::microseconds queueAge{};
            const bool ready = job.subscriber
                ? job.subscriber->next(frame, std::chrono::milliseconds(250))
                : job.browserSubscriber->next(frame, std::chrono::milliseconds(250),
                    corePerfTrace() ? &queueAge : nullptr);
            if (!ready) break;
            if (!frame.empty()) {
                if (job.browserSubscriber) reportCorePerf(agentCommands_
                    ? "sse.agent_queue" : "sse.browser_queue", queueAge);
                const auto sendStarted = std::chrono::steady_clock::now();
                const bool sent = sendBounded(job.fd, frame);
                reportCorePerf(agentCommands_
                    ? (sent ? "sse.agent_socket_write" : "sse.agent_socket_write_failed")
                    : (sent ? "sse.socket_write" : "sse.socket_write_failed"), sendStarted);
                if (!sent) break;
                lastHeartbeat = std::chrono::steady_clock::now();
            } else if (std::chrono::steady_clock::now() - lastHeartbeat >=
                       std::chrono::seconds(10)) {
                if (!sendBounded(job.fd, ": keepalive\n\n")) break;
                lastHeartbeat = std::chrono::steady_clock::now();
            }
        }
        if (job.subscriber) job.subscriber->close();
        if (job.browserSubscriber) job.browserSubscriber->close();
    }

    void runWorker() {
        while (true) {
            Job job{};
            {
                std::unique_lock<std::mutex> lock(mutex_);
                condition_.wait(lock, [this]() {
                    return stopping_ || !jobs_.empty();
                });
                if (stopping_ && jobs_.empty()) return;
                job = std::move(jobs_.front());
                jobs_.pop_front();
            }
            write(job);
            ::close(job.fd);
        }
    }

    mutable std::mutex mutex_;
    std::condition_variable condition_;
    std::deque<Job> jobs_;
    std::vector<std::thread> workers_;
    bool stopping_ = false;
    const bool agentCommands_;
};

} // namespace

SimpleHttpListener::SimpleHttpListener(
    std::string host,
    int port,
    IHttpServer& server)
    : SimpleHttpListener(
          std::move(host),
          port,
          server,
          []() { return false; },
          []() {})
{
}

SimpleHttpListener::SimpleHttpListener(
    std::string host,
    int port,
    IHttpServer& server,
    std::function<bool()> shouldStop)
    : SimpleHttpListener(
          std::move(host),
          port,
          server,
          std::move(shouldStop),
          []() {})
{
}

SimpleHttpListener::SimpleHttpListener(
    std::string host,
    int port,
    IHttpServer& server,
    std::function<bool()> shouldStop,
    std::function<void()> onTick)
    : SimpleHttpListener(
          std::move(host),
          port,
          server,
          std::move(shouldStop),
          std::move(onTick),
          DEFAULT_CLIENT_IO_TIMEOUT)
{
}

SimpleHttpListener::SimpleHttpListener(
    std::string host,
    int port,
    IHttpServer& server,
    std::function<bool()> shouldStop,
    std::function<void()> onTick,
    std::chrono::milliseconds clientIoTimeout)
    : host_(std::move(host)),
      port_(port),
      server_(server),
      shouldStop_(std::move(shouldStop)),
      onTick_(std::move(onTick)),
      clientIoTimeout_(clientIoTimeout)
{
}

void SimpleHttpListener::configureLocalOsdSocket(std::string path,uid_t uid)
{
    localOsdPath_ = std::move(path);
    localOsdUid_ = uid;
}

int SimpleHttpListener::createLocalOsdSocket() const
{
    if (localOsdPath_.empty()) return -1;
    sockaddr_un address{};
    const auto parent = std::filesystem::path(localOsdPath_).parent_path();
    struct stat info{};
    if (localOsdPath_[0] != '/' || localOsdPath_.size() >= sizeof(address.sun_path) ||
        parent.empty() || ::stat(parent.c_str(), &info) != 0 ||
        !S_ISDIR(info.st_mode) || info.st_uid != ::geteuid() || (info.st_mode & 0022)) {
        std::cerr << "Local OSD socket parent must be daemon-owned and not writable by other users" << std::endl;
        return -1;
    }
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    address.sun_family = AF_UNIX;
    std::memcpy(address.sun_path, localOsdPath_.c_str(), localOsdPath_.size()+1);
    // Never remove an existing file or potentially active socket on startup.
    if (::bind(fd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
        std::cerr << "Local OSD socket bind failed: " << std::strerror(errno) << std::endl;
        ::close(fd);
        return -1;
    }
    if (::chmod(localOsdPath_.c_str(), 0600) != 0 ||
        ::chown(localOsdPath_.c_str(), localOsdUid_, static_cast<gid_t>(-1)) != 0 ||
        ::listen(fd, LISTEN_BACKLOG) != 0) {
        std::cerr << "Local OSD socket setup failed: " << std::strerror(errno) << std::endl;
        ::close(fd);
        ::unlink(localOsdPath_.c_str());
        return -1;
    }
    return fd;
}

void SimpleHttpListener::configureLifecycleWakeup(const HttpListenerWakeup& wakeup)
{
    lifecycleWakeup_ = &wakeup;
    if (!wakeup.available())
        std::cerr << "Lifecycle wake-up unavailable; retaining timed tick" << std::endl;
}

void SimpleHttpListener::runLifecycleTick() const
{
    if (onTick_) {
        const auto started = std::chrono::steady_clock::now();
        onTick_();
        reportCorePerf("http.lifecycle_tick", started);
        reportSlowListenerPhase("tick", started);
    }
}

int SimpleHttpListener::runUntilStopped()
{
    const int listenSocket = createListeningSocket();
    if (listenSocket < 0) return 1;
    const int localSocket = createLocalOsdSocket();
    bool preferLocal = true;
    if (localSocket >= 0) std::cout << "Local OSD HTTP socket ready" << std::endl;

    BufferedResponseWriterPool imageWriters(
        IMAGE_WRITER_THREAD_COUNT,
        IMAGE_WRITER_MAX_PENDING);
    // Allocate a separate writer only on ordinary response backpressure.
    // Never consume artwork, stream or SSE writer capacity for this traffic.
    std::unique_ptr<BufferedResponseWriterPool> ordinaryWriters;
    // Staged HEVC reviews can independently probe media for a long time.
    // Reuse the buffered writer type with separate lazy capacity so this
    // readback never consumes artwork, ordinary-response or SSE workers.
    std::unique_ptr<BufferedResponseWriterPool> reviewWriters;
    StreamResponseWriterPool streamWriters(
        STREAM_WRITER_THREAD_COUNT,
        STREAM_WRITER_MAX_PENDING);
    DeviceEventResponseWriterPool deviceEventWriters;
    // Independent bounded workers: browser EventSources cannot starve
    // authenticated Device and Operation event delivery.
    DeviceEventResponseWriterPool browserEventWriters;
    // Instantiate the same transport writer only when an Agent subscribes.
    // Long-lived command streams never consume Browser/Device capacity.
    std::unique_ptr<DeviceEventResponseWriterPool> agentCommandWriters;

    std::cout
        << "simple HTTP listener running on "
        << host_
        << ":"
        << port_
        << std::endl;

    const auto sendOrdinaryResponse = [&](int clientSocket, std::string& rawResponse) {
        // Fast responses stay inline; only socket backpressure uses a writer.
        // Transfer only the unsent suffix of an already authorized response.
        const auto started = std::chrono::steady_clock::now();
        ssize_t firstWrite;
        do {
            firstWrite = send(clientSocket, rawResponse.data(), rawResponse.size(),
                              noSignalSendFlags() | MSG_DONTWAIT);
        } while (firstWrite < 0 && errno == EINTR);
        if (firstWrite >= 0 || errno == EAGAIN || errno == EWOULDBLOCK) {
            const auto offset = firstWrite > 0 ? static_cast<std::size_t>(firstWrite) : 0U;
            if (offset < rawResponse.size()) {
                bool transferred = false;
                try {
                    if (!ordinaryWriters)
                        ordinaryWriters = std::make_unique<BufferedResponseWriterPool>(1, 4, true);
                    transferred = ordinaryWriters->enqueueRemainder(clientSocket, rawResponse, offset);
                } catch (...) { /* Preserve the original synchronous transport fallback. */ }
                if (transferred) {
                    reportCorePerf("http.socket_write", started);
                    return;
                }
                writeAll(clientSocket, rawResponse.data() + offset,
                         rawResponse.size() - offset, lifecycleWakeup_,
                         [this] { runLifecycleTick(); });
            }
        }
        reportCorePerf("http.socket_write", started);
        close(clientSocket);
    };
    struct PendingProviderResponse {
        std::unique_ptr<PendingHttpRequest> client;
        HttpServerResponse response;
    };
    std::vector<PendingProviderResponse> pendingProviderResponses;
    std::vector<std::unique_ptr<PendingHttpRequest>> receiving;
    while (!shouldStop_()) {
        runLifecycleTick();
        if (shouldStop_()) break;

        // Worker completion uses the existing lifecycle eventfd. No wait on
        // a future, provider I/O or router re-entry on the listener.
        bool refreshPending = false;
        for (auto it = pendingProviderResponses.begin(); it != pendingProviderResponses.end();) {
            auto& response = it->response;
            if (response.deferredCacheRefresh) {
                // Keep the original serial ordering of explicit refreshes.
                // The provider-only wait does not prevent other HTTP work.
                if (refreshPending) {
                    ++it;
                    continue;
                }
                auto complete = std::move(response.deferredCacheRefresh);
                const auto started = std::chrono::steady_clock::now();
                if (!complete(response, false)) {
                    response.deferredCacheRefresh = std::move(complete);
                    refreshPending = true;
                    ++it;
                    continue;
                }
                reportCorePerf("http.deferred_cache_refresh_owner", started);
                reportCorePerf("http.deferred_cache_refresh_total", it->client->started);
                reportSlowListenerPhase("deferred-cache-refresh", started);
            } else if (response.deferredProviderRead) {
                auto complete = std::move(response.deferredProviderRead);
                const auto started = std::chrono::steady_clock::now();
                if (!complete(response, false)) {
                    response.deferredProviderRead = std::move(complete);
                    ++it;
                    continue;
                }
                reportCorePerf("http.deferred_provider_read_owner", started);
                reportCorePerf("http.deferred_provider_read_total", it->client->started);
                reportSlowListenerPhase("deferred-provider-read", started);
            } else {
                if (response.deferredLiveTimerBody.wait_for(std::chrono::seconds(0)) !=
                    std::future_status::ready) {
                    ++it;
                    continue;
                }
                try {
                    response.body = response.deferredLiveTimerBody.get();
                } catch (...) {
                    response.statusCode = 503;
                    response.body = "{\"error\":\"live timer provider unavailable\"}";
                }
            }
            auto raw = serializeResponse(response, false);
            sendOrdinaryResponse(it->client->release(), raw);
            it = pendingProviderResponses.erase(it);
        }

        // One poll owns the kernel accept queues, lifecycle wake and every
        // incomplete request. A stalled header/body no longer holds the
        // dispatcher. Keep the existing per-read inactivity timeout.
        std::size_t localReceiving = 0;
        for (const auto& pending : receiving)
            if (pending->local) ++localReceiving;
        // Pending explicit refresh sockets use the existing per-listener
        // receive budget; no unbounded second admission queue.
        std::size_t localRefreshes = 0;
        std::size_t tcpRefreshes = 0;
        for (const auto& pending : pendingProviderResponses) {
            if (!pending.response.deferredCacheRefresh) continue;
            if (pending.client->local) ++localRefreshes;
            else ++tcpRefreshes;
        }
        std::vector<pollfd> reads;
        reads.reserve(3 + receiving.size());
        reads.push_back({receiving.size() - localReceiving + tcpRefreshes < LISTEN_BACKLOG
                            ? listenSocket : -1, POLLIN, 0});
        reads.push_back({localReceiving + localRefreshes < LISTEN_BACKLOG ? localSocket : -1,
                         POLLIN, 0});
        reads.push_back({lifecycleWakeup_ ? lifecycleWakeup_->descriptor() : -1,
                         POLLIN, 0});
        int timeoutMs = 1000;
        const auto now = PendingHttpRequest::Clock::now();
        for (const auto& pending : receiving) {
            reads.push_back({pending->socket, POLLIN, 0});
            if (clientIoTimeout_.count() > 0) {
                const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(
                    pending->lastProgress + clientIoTimeout_ - now).count();
                timeoutMs = std::min(timeoutMs, static_cast<int>(
                    std::max<std::int64_t>(0, std::min<std::int64_t>(1000, remaining))));
            }
        }

        const int ready = ::poll(reads.data(), reads.size(), timeoutMs);
        if (ready < 0) {
            if (errno == EINTR) break;
            std::cerr << "poll failed: " << std::strerror(errno) << std::endl;
            continue;
        }

        // Publish committed results before dispatching a simultaneously
        // ready request. A wake never consumes or admits client bytes.
        if (lifecycleWakeup_ && (reads[2].revents & POLLIN) &&
            lifecycleWakeup_->consume()) {
            runLifecycleTick();
            if (shouldStop_()) break;
        }

        // Snapshot readiness corresponds to the pre-accept receive set.
        // Move at most one complete request to the single dispatch owner.
        std::unique_ptr<PendingHttpRequest> completed;
        std::size_t pollIndex = 3;
        for (auto it = receiving.begin(); it != receiving.end();) {
            auto& pending = *it;
            const auto events = reads[pollIndex++].revents;
            if (events && !completed) {
                const auto state = pending->advance();
                if (state == PendingHttpRequest::Read::complete) {
                    completed = std::move(pending);
                    it = receiving.erase(it);
                    continue;
                }
                if (state == PendingHttpRequest::Read::disconnected ||
                    (events & (POLLERR | POLLNVAL))) {
                    it = receiving.erase(it);
                    continue;
                }
            }
            // Do not discard ready data simply because an unrelated
            // handler or a completed request delayed this iteration.
            if (!events && clientIoTimeout_.count() > 0 &&
                PendingHttpRequest::Clock::now() - pending->lastProgress >= clientIoTimeout_) {
                it = receiving.erase(it);
                continue;
            }
            ++it;
        }

        const bool tcpReady = (reads[0].revents & POLLIN) != 0;
        const bool localReady = (reads[1].revents & POLLIN) != 0;
        if (tcpReady || localReady) {
            const bool useLocal = localReady && (preferLocal || !tcpReady);
            preferLocal = !useLocal;
            const int accepted = ::accept(useLocal ? localSocket : listenSocket,
                                          nullptr, nullptr);
            if (accepted >= 0) {
                auto pending = std::make_unique<PendingHttpRequest>(accepted, useLocal);
                bool admitted = true;
                if (useLocal) {
                    struct ucred peer{};
                    socklen_t peerLength = sizeof(peer);
                    admitted = ::getsockopt(accepted, SOL_SOCKET, SO_PEERCRED,
                                &peer, &peerLength) == 0 &&
                        peerLength == sizeof(peer) && peer.uid == localOsdUid_;
                }
                if (admitted) {
                    configureClientSocketTimeouts(accepted, clientIoTimeout_);
                    if (!completed) {
                        const auto state = pending->advance();
                        if (state == PendingHttpRequest::Read::complete)
                            completed = std::move(pending);
                        else if (state == PendingHttpRequest::Read::incomplete)
                            receiving.push_back(std::move(pending));
                    } else {
                        receiving.push_back(std::move(pending));
                    }
                }
            } else if (errno != EINTR) {
                std::cerr << "accept failed: " << std::strerror(errno) << std::endl;
            }
        }

        if (!completed) continue;
        if (shouldStop_()) break;
        reportCorePerf("http.request_read_parse", completed->started);
        const bool useLocal = completed->local;
        const int clientSocket = completed->release();
        const auto writeClientResponse = [&](const std::string& response) {
            const auto started = std::chrono::steady_clock::now();
            const bool written = writeAll(clientSocket, response, lifecycleWakeup_,
                                          [this] { runLifecycleTick(); });
            reportCorePerf("http.socket_write", started);
            return written;
        };

        if (completed->ingressError) {
            HttpServerResponse invalid;
            invalid.statusCode=completed->ingressError;
            invalid.headers["Content-Type"]="application/json";
            invalid.headers["Cache-Control"]="no-store";
            invalid.body=completed->ingressError==413?R"({"error":{"code":"dvb_guide_upload_too_large"}})":
                R"({"error":{"code":"invalid_dvb_guide_upload_length"}})";
            writeClientResponse(serializeResponse(invalid,false));
            close(clientSocket);
            continue;
        }

        std::string rawResponse;
        bool imageResponse = false;
        std::function<std::string()> deferredImageResponse;
        std::function<std::string()> deferredMediaShrinkReview;
        HttpServerResponse deferredProviderResponse;
        std::string streamBodyPath;
        std::function<std::string()> streamBodyRead;
        std::shared_ptr<DeviceLiveEventSubscription> deviceEvents;
        std::shared_ptr<BrowserLiveEventSubscription> browserEvents;
        std::shared_ptr<BrowserLiveEventSubscription> agentCommandEvents;

        if (!prepareClientResponse(
                clientSocket,
                useLocal,
                completed->started,
                std::move(completed->request),
                rawResponse,
                imageResponse,
                deferredImageResponse,
                deferredMediaShrinkReview,
                deferredProviderResponse,
                streamBodyPath,
                streamBodyRead,
                deviceEvents,
                browserEvents,
                agentCommandEvents)) {
            close(clientSocket);
            continue;
        }

        if (deferredProviderResponse.deferredLiveTimerBody.valid() ||
            deferredProviderResponse.deferredCacheRefresh ||
            deferredProviderResponse.deferredProviderRead) {
            completed->socket = clientSocket;
            pendingProviderResponses.push_back({std::move(completed), std::move(deferredProviderResponse)});
            continue;
        }

        if (deferredMediaShrinkReview) {
            bool transferred = false;
            try {
                if (!reviewWriters)
                    reviewWriters = std::make_unique<BufferedResponseWriterPool>(1, 4);
                // Copy the small callback until the queue accepts ownership.
                transferred = reviewWriters->enqueue(
                    clientSocket, {}, deferredMediaShrinkReview);
            } catch (...) { /* Preserve synchronous review delivery on resource failure. */ }
            if (transferred) continue;
            writeClientResponse(deferredMediaShrinkReview());
            close(clientSocket);
            continue;
        }

        if (deviceEvents) {
            if (deviceEventWriters.enqueue(
                    clientSocket, std::move(rawResponse),
                    std::move(deviceEvents))) continue;
            // No SSE headers were written: fail closed with an ordinary 503.
            writeClientResponse(streamQueueBusyResponse());
            close(clientSocket);
            continue;
        }

        if (agentCommandEvents) {
            if (!agentCommandWriters) {
                try { agentCommandWriters = std::make_unique<DeviceEventResponseWriterPool>(true); }
                catch (...) { /* Optional push unavailable; retain existing Agent recovery. */ }
            }
            if (agentCommandWriters && agentCommandWriters->enqueue(
                    clientSocket, std::move(rawResponse), std::move(agentCommandEvents))) continue;
            writeClientResponse(streamQueueBusyResponse());
            close(clientSocket);
            continue;
        }

        if (browserEvents) {
            if (browserEventWriters.enqueue(
                    clientSocket, std::move(rawResponse),
                    std::move(browserEvents))) continue;
            writeClientResponse(streamQueueBusyResponse());
            close(clientSocket);
            continue;
        }

        if (!streamBodyPath.empty() || streamBodyRead) {
            if (streamWriters.enqueue(
                    clientSocket,
                    std::move(rawResponse),
                    std::move(streamBodyPath), std::move(streamBodyRead))) {
                continue;
            }
            writeClientResponse(streamQueueBusyResponse());
            close(clientSocket);
            continue;
        }

        if (imageResponse) {
            if (imageWriters.enqueue(
                    clientSocket,
                    std::move(rawResponse),
                    std::move(deferredImageResponse))) {
                continue;
            }
            std::cerr << "CORE_HOME_PERF phase=image_writer_capacity status=503\n";
            writeClientResponse(imageQueueBusyResponse());
            close(clientSocket);
            continue;
        }

        sendOrdinaryResponse(clientSocket, rawResponse);
    }

    // Provider acquisition cannot mutate the cache. Account for cancelled
    // refreshes on the serial owner before closing their client sockets.
    for (auto& pending : pendingProviderResponses) {
        if (pending.response.deferredCacheRefresh) {
            auto complete = std::move(pending.response.deferredCacheRefresh);
            complete(pending.response, true);
        }
    }
    pendingProviderResponses.clear();
    receiving.clear();
    if (agentCommandWriters) agentCommandWriters->shutdown();
    browserEventWriters.shutdown();
    deviceEventWriters.shutdown();
    streamWriters.shutdown();
    imageWriters.shutdown();
    if (ordinaryWriters) ordinaryWriters->shutdown();
    if (reviewWriters) reviewWriters->shutdown();
    if (localSocket >= 0) {
        ::close(localSocket);
        ::unlink(localOsdPath_.c_str());
    }
    close(listenSocket);
    return 0;
}

int SimpleHttpListener::createListeningSocket() const
{
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;

    addrinfo* result = nullptr;
    const std::string port = std::to_string(port_);

    const int lookup = getaddrinfo(
        host_.c_str(),
        port.c_str(),
        &hints,
        &result);

    if (lookup != 0) {
        std::cerr
            << "getaddrinfo failed: "
            << gai_strerror(lookup)
            << std::endl;
        return -1;
    }

    int listenSocket = -1;

    for (addrinfo* current = result; current != nullptr; current = current->ai_next) {
        listenSocket = socket(
            current->ai_family,
            current->ai_socktype,
            current->ai_protocol);

        if (listenSocket < 0) continue;

        int reuseAddress = 1;
        setsockopt(
            listenSocket,
            SOL_SOCKET,
            SO_REUSEADDR,
            &reuseAddress,
            sizeof(reuseAddress));

        if (bind(listenSocket, current->ai_addr, current->ai_addrlen) == 0)
            break;

        close(listenSocket);
        listenSocket = -1;
    }

    freeaddrinfo(result);

    if (listenSocket < 0) {
        std::cerr
            << "failed to bind HTTP listener to "
            << host_
            << ":"
            << port
            << std::endl;
        return -1;
    }

    if (listen(listenSocket, LISTEN_BACKLOG) != 0) {
        std::cerr
            << "listen failed: "
            << std::strerror(errno)
            << std::endl;
        close(listenSocket);
        return -1;
    }

    return listenSocket;
}

bool SimpleHttpListener::prepareClientResponse(
    int clientSocket,
    bool localOsdPeer,
    std::chrono::steady_clock::time_point acceptedAt,
    HttpServerRequest request,
    std::string& rawResponse,
    bool& imageResponse,
    std::function<std::string()>& deferredImageResponse,
    std::function<std::string()>& deferredMediaShrinkReview,
    HttpServerResponse& deferredProviderResponse,
    std::string& streamBodyPath,
    std::function<std::string()>& streamBodyRead,
    std::shared_ptr<DeviceLiveEventSubscription>& deviceEvents,
    std::shared_ptr<BrowserLiveEventSubscription>& browserEvents,
    std::shared_ptr<BrowserLiveEventSubscription>& agentCommandEvents) const
{
    request.peerIsTrustedLan = directTrustedLanPeer(clientSocket);
    if (request.peerIsTrustedLan) {
        sockaddr_storage peer{};
        socklen_t peerLength = sizeof(peer);
        if (getpeername(clientSocket, reinterpret_cast<sockaddr*>(&peer),
                        &peerLength) == 0) {
            if (peer.ss_family == AF_INET) {
                const auto& ipv4 = reinterpret_cast<const sockaddr_in&>(peer);
                request.peerIsDirectPrivateLan =
                    (ntohl(ipv4.sin_addr.s_addr) & 0xff000000U) != 0x7f000000U;
            } else if (peer.ss_family == AF_INET6) {
                const auto& ipv6 = reinterpret_cast<const sockaddr_in6&>(peer);
                request.peerIsDirectPrivateLan =
                    !IN6_IS_ADDR_LOOPBACK(&ipv6.sin6_addr);
            }
        }
    }
    request.localOsdPeer = localOsdPeer;
    request.deferArtworkPreview = true;
    request.deferMediaShrinkReview = true;
    request.deferLiveTimerRead = lifecycleWakeup_ && lifecycleWakeup_->available();
    request.deferCacheRefresh = request.deferLiveTimerRead;
    const auto handlerStarted = std::chrono::steady_clock::now();
    HttpServerResponse response = server_.handleRequest(request);
    if (const auto* route = vdrsuite::http::homeReadRoute(request.method, request.path)) {
        const auto finished = std::chrono::steady_clock::now();
        const auto receiveUs = vdrsuite::http::homePerfUs(acceptedAt, handlerStarted);
        const auto handlerUs = vdrsuite::http::homePerfUs(handlerStarted, finished);
        // Pre-accept kernel backlog is NOT included in receiveUs. Deferred
        // image work keeps its independent artwork-queue/preview timings.
        vdrsuite::http::appendHomeTiming(response.headers, "core-receive", receiveUs);
        vdrsuite::http::appendHomeTiming(response.headers, "core-handler", handlerUs);
        if (receiveUs + handlerUs >= 250000 || response.statusCode == 503)
            std::cerr << ("CORE_HOME_PERF route=" + std::string(route) +
                " receive_us=" + std::to_string(receiveUs) +
                " handler_us=" + std::to_string(handlerUs) +
                " status=" + std::to_string(response.statusCode) + "\n");
    }
    if (corePerfTrace()) reportCorePerf(coreHandlerPhase(request.path), handlerStarted);
    reportSlowListenerPhase(
        request.path.rfind("/api/agent/v1/", 0) == 0
            ? "agent-handler" : "http-handler",
        handlerStarted, coreHandlerPhase(request.path));
    if (response.deferredLiveTimerBody.valid() || response.deferredCacheRefresh ||
        response.deferredProviderRead) {
        deferredProviderResponse = std::move(response);
        return true;
    }
    if (response.deferredMediaShrinkReviewBody) {
        auto body = std::move(response.deferredMediaShrinkReviewBody);
        response.deferredMediaShrinkReviewBody = {};
        const auto queued = std::chrono::steady_clock::now();
        deferredMediaShrinkReview =
            [authorized = std::move(response), body = std::move(body), queued]()
                mutable -> std::string {
                reportCorePerf("http.media_shrink_review_queue", queued);
                const auto started = std::chrono::steady_clock::now();
                try {
                    authorized.body = body();
                } catch (...) {
                    authorized.statusCode = 503;
                    authorized.body = "{\"error\":\"Media Shrink review unavailable.\"}";
                }
                reportCorePerf("http.media_shrink_review_readback", started);
                return serializeResponse(authorized, false);
            };
        return true;
    }
    if (response.deferredArtworkPreview && isImageResponse(response)) {
        auto transform = std::move(response.deferredArtworkPreview);
        response.deferredArtworkPreview = {};
        deferredImageResponse =
            [authorized = std::move(response), transform = std::move(transform)]()
                mutable -> std::string {
                try {
                    transform(authorized);
                } catch (...) {
                    // Preserve the original representation without publishing
                    // an unvalidated actor-scoped HTTP cache entry.
                    authorized.headers.erase("X-VDR-Suite-Artwork-Scope");
                    authorized.headers.erase("ETag");
                    authorized.headers.erase("Last-Modified");
                    authorized.headers["Cache-Control"] = "no-store";
                }
                return serializeResponse(authorized, false);
            };
        imageResponse = true;
        return true;
    }
    imageResponse = isImageResponse(response);
    streamBodyPath = response.streamBodyPath;
    streamBodyRead = std::move(response.streamBodyRead);
    deviceEvents = response.deviceEventSubscription;
    browserEvents = response.browserEventSubscription;
    agentCommandEvents = response.agentCommandEventSubscription;
    const auto serializationStarted = std::chrono::steady_clock::now();
    rawResponse = serializeResponse(
        response, !streamBodyPath.empty() || static_cast<bool>(streamBodyRead) || static_cast<bool>(deviceEvents) ||
                  static_cast<bool>(browserEvents) || static_cast<bool>(agentCommandEvents));
    reportCorePerf("http.serialization", serializationStarted);
    return true;
}
