#include "SimpleHttpListener.h"
#include "DvbGuideHttpIngress.h"
#include "HttpListenerWakeup.h"

#include <algorithm>
#include <arpa/inet.h>
#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <sstream>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdexcept>
#include <string>
#include <sys/socket.h>
#include <sys/un.h>
#include <cstdlib>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

namespace {

class FixedResponseServer : public IHttpServer {
public:
    HttpServerResponse handleRequest(
        const HttpServerRequest&) const override
    {
        handledRequests_.fetch_add(1);

        HttpServerResponse response;
        response.statusCode = 200;
        response.headers["Content-Type"] = "text/plain";
        response.body = "healthy";
        return response;
    }

    int handledRequests() const
    {
        return handledRequests_.load();
    }

private:
    mutable std::atomic<int> handledRequests_{0};
};

class LargeOrdinaryResponseServer : public IHttpServer {
public:
    static constexpr std::size_t PayloadBytes = 16U * 1024U * 1024U;

    HttpServerResponse handleRequest(const HttpServerRequest& request) const override
    {
        HttpServerResponse response;
        response.statusCode = 200;
        response.headers["Content-Type"] = "text/plain";
        if (request.path == "/health") response.body = "healthy";
        else response.body.assign(PayloadBytes, 'x');
        return response;
    }
};

class StreamingResponseServer : public IHttpServer {
public:
    explicit StreamingResponseServer(std::string streamPath)
        : streamPath_(std::move(streamPath))
    {
    }

    HttpServerResponse handleRequest(
        const HttpServerRequest&) const override
    {
        HttpServerResponse response;
        response.statusCode = 200;
        response.headers["Content-Type"] = "video/mp4";
        response.headers["Cache-Control"] = "no-store";
        response.streamBodyPath = streamPath_;
        return response;
    }

private:
    std::string streamPath_;
};

int reserveAvailablePort()
{
    const int socketFd = socket(AF_INET, SOCK_STREAM, 0);
    if (socketFd < 0) {
        throw std::runtime_error("failed to create port reservation socket");
    }

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;

    if (bind(
            socketFd,
            reinterpret_cast<sockaddr*>(&address),
            sizeof(address)) != 0) {
        close(socketFd);
        throw std::runtime_error("failed to reserve test port");
    }

    socklen_t addressLength = sizeof(address);
    if (getsockname(
            socketFd,
            reinterpret_cast<sockaddr*>(&address),
            &addressLength) != 0) {
        close(socketFd);
        throw std::runtime_error("failed to read reserved test port");
    }

    const int port = ntohs(address.sin_port);
    close(socketFd);
    return port;
}

int connectWithRetry(int port, int receiveBufferBytes = 0)
{
    for (int attempt = 0; attempt < 100; ++attempt) {
        const int socketFd = socket(AF_INET, SOCK_STREAM, 0);
        if (socketFd < 0) {
            throw std::runtime_error("failed to create test client socket");
        }

        if (receiveBufferBytes > 0 &&
            setsockopt(
                socketFd,
                SOL_SOCKET,
                SO_RCVBUF,
                &receiveBufferBytes,
                sizeof(receiveBufferBytes)) != 0) {
            close(socketFd);
            throw std::runtime_error("failed to configure test receive buffer");
        }

        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = htons(static_cast<uint16_t>(port));

        if (connect(
                socketFd,
                reinterpret_cast<sockaddr*>(&address),
                sizeof(address)) == 0) {
            return socketFd;
        }

        close(socketFd);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    throw std::runtime_error("listener did not accept connections");
}

void sendAll(int socketFd, const std::string& data)
{
    std::size_t offset = 0;

    while (offset < data.size()) {
#ifdef MSG_NOSIGNAL
        const int flags = MSG_NOSIGNAL;
#else
        const int flags = 0;
#endif
        const ssize_t written = send(
            socketFd,
            data.data() + offset,
            data.size() - offset,
            flags);

        if (written <= 0) {
            throw std::runtime_error(
                "failed to send test request: " +
                std::string(std::strerror(errno)));
        }

        offset += static_cast<std::size_t>(written);
    }
}

std::string receiveAll(int socketFd)
{
    timeval timeout{};
    timeout.tv_sec = 5;

    if (setsockopt(
            socketFd,
            SOL_SOCKET,
            SO_RCVTIMEO,
            &timeout,
            sizeof(timeout)) != 0) {
        throw std::runtime_error("failed to configure test receive timeout");
    }

    std::string response;
    std::array<char, 64 * 1024> buffer{};

    while (true) {
        const ssize_t received = recv(
            socketFd,
            buffer.data(),
            buffer.size(),
            0);

        if (received == 0) {
            break;
        }

        if (received < 0) {
            throw std::runtime_error(
                "failed to receive response: " +
                std::string(std::strerror(errno)));
        }

        response.append(buffer.data(), static_cast<std::size_t>(received));
    }

    return response;
}

bool writeStreamPayload(const std::string& path, std::size_t bytes)
{
    const int output = ::open(path.c_str(), O_WRONLY | O_CLOEXEC);
    if (output < 0) return false;

    std::array<char, 64 * 1024> payload{};
    payload.fill('x');
    std::size_t remaining = bytes;

    while (remaining > 0) {
        const std::size_t requested = std::min(remaining, payload.size());
        const ssize_t written = ::write(output, payload.data(), requested);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) {
            close(output);
            return false;
        }
        remaining -= static_cast<std::size_t>(written);
    }

    return close(output) == 0;
}

void testNativeOsdPeerTransport()
{
    class PeerServer : public IHttpServer {
    public:
        HttpServerResponse handleRequest(const HttpServerRequest& r) const override {
            HttpServerResponse response;
            response.statusCode=200;
            response.body=r.localOsdPeer?"native":"tcp";
            return response;
        }
    } server;
    char directory[]="/tmp/vdr-osd-test-XXXXXX";
    assert(::mkdtemp(directory));
    // Parent is daemon-owned, and not writable by other users.
    const std::string path=std::string(directory)+"/osd.sock";
    const int port=reserveAvailablePort();
    std::atomic<bool> stopped(false);
    SimpleHttpListener listener("127.0.0.1",port,server,[&]{return stopped.load();});
    listener.configureLocalOsdSocket(path,::getuid());
    std::thread worker([&]{assert(listener.runUntilStopped()==0);});
    int fd=-1;
    for (int i=0;i<100;++i) {
        fd=::socket(AF_UNIX,SOCK_STREAM,0);assert(fd>=0);
        sockaddr_un address{};address.sun_family=AF_UNIX;
        std::strcpy(address.sun_path,path.c_str());
        if (::connect(fd,reinterpret_cast<sockaddr*>(&address),sizeof(address))==0) break;
        ::close(fd);fd=-1;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    assert(fd>=0);
    const std::string request="GET /api/search HTTP/1.1\r\nHost: localhost\r\nX-Local-OSD-Peer: true\r\nConnection: close\r\n\r\n";
    sendAll(fd,request);assert(receiveAll(fd).find("\r\n\r\nnative")!=std::string::npos);::close(fd);
    fd=connectWithRetry(port);
    sendAll(fd,request);assert(receiveAll(fd).find("\r\n\r\ntcp")!=std::string::npos);::close(fd);
    stopped.store(true);worker.join();
    assert(::access(path.c_str(),F_OK)!=0);
    assert(::rmdir(directory)==0);
}

void testPartialRequestTimeout()
{
    const int port = reserveAvailablePort();
    std::atomic<bool> stopRequested(false);
    FixedResponseServer server;

    SimpleHttpListener listener(
        "127.0.0.1",
        port,
        server,
        [&stopRequested]() {
            return stopRequested.load();
        },
        []() {},
        std::chrono::milliseconds(150));

    std::thread listenerThread([&listener]() {
        assert(listener.runUntilStopped() == 0);
    });

    const int stalledClient = connectWithRetry(port);
    sendAll(
        stalledClient,
        "POST /api/recordings/actions/execute HTTP/1.1\r\n"
        "Host: 127.0.0.1\r\n"
        "Content-Type: application/json\r\n"
        "Content-Length: 100\r\n"
        "Connection: close\r\n"
        "\r\n"
        "{");

    std::this_thread::sleep_for(std::chrono::milliseconds(400));

    const int healthyClient = connectWithRetry(port);
    sendAll(
        healthyClient,
        "GET /health HTTP/1.1\r\n"
        "Host: 127.0.0.1\r\n"
        "Connection: close\r\n"
        "\r\n");

    const std::string response = receiveAll(healthyClient);

    assert(response.find("HTTP/1.1 200 OK") != std::string::npos);
    assert(response.find("healthy") != std::string::npos);
    assert(server.handledRequests() == 1);

    close(healthyClient);
    close(stalledClient);

    stopRequested.store(true);
    listenerThread.join();
}

// A healthy request must finish BEFORE either partial request is
// completed, not merely after the old inactivity timeout.
void testIncompleteRequestsDoNotBlockDispatch()
{
    const int port = reserveAvailablePort();
    FixedResponseServer server;
    HttpListenerWakeup wakeup;
    std::atomic<bool> stop(false);
    SimpleHttpListener listener("127.0.0.1", port, server,
        [&] { return stop.load(); }, [] {}, std::chrono::seconds(8));
    listener.configureLifecycleWakeup(wakeup);
    std::thread worker([&] { assert(listener.runUntilStopped() == 0); });

    const int header = connectWithRetry(port);
    sendAll(header, "GET /health HTTP/1.1\r\nHost: localhost\r\n");
    const int body = connectWithRetry(port);
    sendAll(body, "POST /health HTTP/1.1\r\nHost: localhost\r\n"
                  "Content-Length: 2\r\n\r\n{");
    const int healthy = connectWithRetry(port);
    sendAll(healthy, "GET /health HTTP/1.1\r\nHost: localhost\r\n\r\n");
    pollfd ready{healthy, POLLIN, 0};
    assert(::poll(&ready, 1, 2000) == 1 && (ready.revents & POLLIN));
    assert(receiveAll(healthy).find("\r\n\r\nhealthy") != std::string::npos);
    close(healthy);
    assert(server.handledRequests() == 1);

    // Incomplete requests remain admitted: they are neither dispatched
    // early nor discarded when another client completes.
    sendAll(body, "}");
    assert(receiveAll(body).find("\r\n\r\nhealthy") != std::string::npos);
    close(body);
    sendAll(header, "\r\n");
    assert(receiveAll(header).find("\r\n\r\nhealthy") != std::string::npos);
    close(header);
    assert(server.handledRequests() == 3);

    // Disconnect before completion never dispatches, including at shutdown.
    const int abandoned = connectWithRetry(port);
    sendAll(abandoned, "POST /health HTTP/1.1\r\nContent-Length: 50\r\n\r\n{");
    close(abandoned);
    stop.store(true);
    wakeup.notify();
    worker.join();
    assert(server.handledRequests() == 3);
    std::cout << "HTTP_INCOMPLETE_REQUEST_ISOLATION=PASS" << std::endl;
}

void testFragmentedRequestBodyPreservesBytes()
{
    class EchoServer : public IHttpServer {
    public:
        HttpServerResponse handleRequest(const HttpServerRequest& request) const override
        {
            assert(request.method == "POST");
            assert(request.path == "/echo");
            assert(request.headers.at("X-Echo-Test") == "fragmented");
            HttpServerResponse response;
            response.headers["Content-Type"] = "application/octet-stream";
            response.body = request.body;
            return response;
        }
    } server;
    const int port = reserveAvailablePort();
    std::atomic<bool> stopped(false);
    HttpListenerWakeup wakeup;
    SimpleHttpListener listener("127.0.0.1", port, server,
        [&] { return stopped.load(); }, [] {}, std::chrono::seconds(5));
    listener.configureLifecycleWakeup(wakeup);
    std::thread worker([&] { assert(listener.runUntilStopped() == 0); });
    std::string payload(2U * 1024U * 1024U, '\0');
    for (std::size_t i = 0; i < payload.size(); ++i)
        payload[i] = static_cast<char>(i % 251);
    const int client = connectWithRetry(port);
    sendAll(client, "POST /echo HTTP/1.1\r\nHost: localhost\r\n"
        "X-Echo-Test: fragmented\r\nContent-Length: " +
        std::to_string(payload.size()) + "\r\nConnection: close\r\n\r\n");
    for (std::size_t offset = 0; offset < payload.size(); offset += 3072)
        sendAll(client, payload.substr(offset, 3072));
    const auto response = receiveAll(client);
    close(client);
    stopped.store(true);
    wakeup.notify();
    worker.join();
    const auto end = response.find("\r\n\r\n");
    assert(response.find("HTTP/1.1 200 OK") == 0);
    assert(end != std::string::npos);
    assert(response.find("Content-Length: " + std::to_string(payload.size()) + "\r\n") != std::string::npos);
    assert(response.substr(end + 4) == payload);
}

void testDvbGuideUploadIngress()
{
    using namespace vdrsuite::http::dvb_guide;
    class EchoServer : public IHttpServer {
    public:
        mutable std::atomic<int> calls{0};
        HttpServerResponse handleRequest(const HttpServerRequest& request) const override {
            ++calls;
            HttpServerResponse response;
            response.body=request.body;
            return response;
        }
    } server;
    const int port=reserveAvailablePort();
    std::atomic<bool> stopped{false};
    HttpListenerWakeup wakeup;
    SimpleHttpListener listener("127.0.0.1",port,server,[&]{return stopped.load();},[]{},std::chrono::seconds(5));
    listener.configureLifecycleWakeup(wakeup);
    std::thread worker([&]{assert(listener.runUntilStopped()==0);});
    const auto request=[&](const std::string& path,const std::string& headers,const std::string& body) {
        const int client=connectWithRetry(port);
        sendAll(client,"POST "+path+" HTTP/1.1\r\nHost: localhost\r\n"+headers+"Connection: close\r\n\r\n"+body);
        const auto result=receiveAll(client);
        close(client);
        return result;
    };
    const std::string path(Preview);
    assert(request(path,"Content-Length: "+std::to_string(BodyLimit+1)+"\r\n","").find("HTTP/1.1 413")==0);
    assert(request(path+"?x=1","content-length: 9999999999999999999999999\r\n","").find("HTTP/1.1 413")==0);
    assert(request(path,"Content-Length: 4\r\ncontent-length: 4\r\n","").find("HTTP/1.1 400")==0);
    assert(request(path,"Transfer-Encoding: chunked\r\nContent-Length: 4\r\n","").find("HTTP/1.1 400")==0);
    assert(request(path,"","").find("HTTP/1.1 400")==0);
    assert(server.calls==0);
    const std::string binary("a\0b\n",4);
    const auto valid=request(path,"content-length: 4\r\n",binary);
    assert(valid.find("HTTP/1.1 200")==0&&valid.substr(valid.find("\r\n\r\n")+4)==binary);
    assert(request("/echo","Content-Length: 4\r\n",binary).find("HTTP/1.1 200")==0);
    assert(server.calls==2);
    stopped=true;wakeup.notify();worker.join();
}

void testWorkerWakePrecedesSimultaneouslyReadyClient()
{
    const int port = reserveAvailablePort();
    std::atomic<bool> stopRequested(false);
    FixedResponseServer server;
    HttpListenerWakeup wakeup;
    assert(wakeup.available());
    std::mutex mutex;
    std::condition_variable condition;
    bool firstTickEntered = false;
    bool releaseFirstTick = false;
    bool pending = false;
    bool publishedBeforeRequest = false;

    SimpleHttpListener listener(
        "127.0.0.1", port, server,
        [&] { return stopRequested.load(); },
        [&] {
            std::unique_lock<std::mutex> lock(mutex);
            if (!firstTickEntered) {
                firstTickEntered = true;
                condition.notify_one();
                condition.wait(lock, [&] { return releaseFirstTick; });
                return;
            }
            if (pending) {
                publishedBeforeRequest = server.handledRequests() == 0;
                pending = false;
            }
        });
    listener.configureLifecycleWakeup(wakeup);
    std::thread listenerThread([&] { assert(listener.runUntilStopped() == 0); });

    {
        std::unique_lock<std::mutex> lock(mutex);
        assert(condition.wait_for(lock, std::chrono::seconds(5),
                                  [&] { return firstTickEntered; }));
    }
    // Both descriptors are ready before the first select. The first tick
    // cannot consume the pending publication because it is held above.
    const int client = connectWithRetry(port);
    sendAll(client,
        "GET /health HTTP/1.1\r\nHost: 127.0.0.1\r\n"
        "Connection: close\r\n\r\n");
    {
        std::lock_guard<std::mutex> lock(mutex);
        pending = true;
        wakeup.notify();
        releaseFirstTick = true;
    }
    condition.notify_one();
    const std::string reply = receiveAll(client);
    close(client);
    stopRequested.store(true);
    wakeup.notify();
    listenerThread.join();

    assert(reply.find("HTTP/1.1 200 OK") == 0);
    assert(server.handledRequests() == 1);
    assert(publishedBeforeRequest);
    assert(!pending);
}

void testWorkerWakeDuringPartialRequest(bool partialBody)
{
    const int port = reserveAvailablePort();
    std::atomic<bool> stopRequested(false);
    FixedResponseServer server;
    HttpListenerWakeup wakeup;
    assert(wakeup.available());
    std::mutex mutex;
    std::condition_variable condition;
    bool pending = false;
    bool published = false;

    SimpleHttpListener listener(
        "127.0.0.1", port, server,
        [&] { return stopRequested.load(); },
        [&] {
            std::lock_guard<std::mutex> lock(mutex);
            if (pending) {
                pending = false;
                published = true;
                condition.notify_one();
            }
        },
        std::chrono::milliseconds(2500));
    listener.configureLifecycleWakeup(wakeup);
    std::thread listenerThread([&] { assert(listener.runUntilStopped() == 0); });

    const int client = connectWithRetry(port);
    if (partialBody) {
        sendAll(client,
            "POST /health HTTP/1.1\r\nHost: 127.0.0.1\r\n"
            "Content-Length: 2\r\nConnection: close\r\n\r\n{");
    } else {
        sendAll(client, "GET /health HTTP/1.1\r\nHost: 127.0.0.1\r\n");
    }
    // Leave the accepted request incomplete, while the worker signals.
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    {
        std::lock_guard<std::mutex> lock(mutex);
        pending = true;
        wakeup.notify();
    }
    {
        std::unique_lock<std::mutex> lock(mutex);
        assert(condition.wait_for(lock, std::chrono::milliseconds(1200),
                                  [&] { return published; }));
    }
    assert(server.handledRequests() == 0);
    // Publication must not consume, reject or dispatch the partial request.
    sendAll(client, partialBody ? "}" : "Connection: close\r\n\r\n");
    const auto reply = receiveAll(client);
    close(client);
    stopRequested.store(true);
    wakeup.notify();
    listenerThread.join();
    assert(reply.find("HTTP/1.1 200 OK") == 0);
    assert(reply.find("healthy") != std::string::npos);
    assert(server.handledRequests() == 1);
}

void testSlowTickIsDiagnosedWithoutChangingHttpResponses()
{
    const int port = reserveAvailablePort();
    std::atomic<bool> stopRequested(false);
    std::atomic<bool> tickStarted(false);
    FixedResponseServer server;
    std::ostringstream diagnostics;
    auto* originalStderr = std::cerr.rdbuf(diagnostics.rdbuf());

    SimpleHttpListener listener(
        "127.0.0.1", port, server,
        [&stopRequested]() { return stopRequested.load(); },
        [&tickStarted]() {
            if (!tickStarted.exchange(true)) {
                // Reproduce a synchronous onTick stall longer than the Agent
                // command-poll budget, without changing any live service.
                std::this_thread::sleep_for(std::chrono::milliseconds(2100));
            }
        });
    std::thread listenerThread([&listener]() {
        assert(listener.runUntilStopped() == 0);
    });

    const int client = connectWithRetry(port);
    sendAll(client,
        "GET /health HTTP/1.1\r\n"
        "Host: 127.0.0.1\r\n"
        "Connection: close\r\n\r\n");
    const std::string reply = receiveAll(client);
    close(client);
    stopRequested.store(true);
    listenerThread.join();
    std::cerr.rdbuf(originalStderr);

    assert(reply.find("HTTP/1.1 200 OK") != std::string::npos);
    assert(reply.find("healthy") != std::string::npos);
    assert(server.handledRequests() == 1);
    assert(diagnostics.str().find(
        "HTTP_LISTENER_STALL phase=tick duration_ms=") != std::string::npos);
}

void testWorkerWakeDuringOrdinaryResponseBackpressure()
{
    const int port = reserveAvailablePort();
    std::atomic<bool> stopRequested(false);
    LargeOrdinaryResponseServer server;
    HttpListenerWakeup wakeup;
    assert(wakeup.available());
    std::mutex mutex;
    std::condition_variable condition;
    bool pending = false;
    bool published = false;

    SimpleHttpListener listener(
        "127.0.0.1", port, server,
        [&] { return stopRequested.load(); },
        [&] {
            std::lock_guard<std::mutex> lock(mutex);
            if (pending) {
                pending = false;
                published = true;
                condition.notify_one();
            }
        },
        std::chrono::milliseconds(5000));
    listener.configureLifecycleWakeup(wakeup);
    std::thread listenerThread([&] { assert(listener.runUntilStopped() == 0); });

    const int client = connectWithRetry(port, 4096);
    sendAll(client, "GET /large HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                    "Connection: close\r\n\r\n");
    // The first response byte proves the handler completed. The large
    // remaining body cannot fit in the deliberately small receive window.
    timeval timeout{5, 0};
    assert(setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == 0);
    char first;
    assert(recv(client, &first, 1, 0) == 1);
    {
        std::lock_guard<std::mutex> lock(mutex);
        pending = true;
        wakeup.notify();
    }
    {
        std::unique_lock<std::mutex> lock(mutex);
        assert(condition.wait_for(lock, std::chrono::milliseconds(2000),
                                  [&] { return published; }));
    }
    // Keep the large response unread until an independent request completes.
    const int health = connectWithRetry(port);
    sendAll(health, "GET /health HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n");
    pollfd healthReady{health, POLLIN, 0};
    assert(poll(&healthReady, 1, 2000) == 1 && (healthReady.revents & POLLIN));
    const auto healthResponse = receiveAll(health);
    close(health);
    assert(healthResponse.find("HTTP/1.1 200 OK") == 0);
    assert(healthResponse.find("\r\n\r\nhealthy") != std::string::npos);
    std::string response(1, first);
    response += receiveAll(client);
    close(client);
    stopRequested.store(true);
    wakeup.notify();
    listenerThread.join();

    assert(response.find("HTTP/1.1 200 OK") == 0);
    const auto headerEnd = response.find("\r\n\r\n");
    assert(headerEnd != std::string::npos);
    assert(response.size() - headerEnd - 4 == LargeOrdinaryResponseServer::PayloadBytes);
    assert(std::all_of(response.begin() + headerEnd + 4, response.end(),
                       [](char value) { return value == 'x'; }));
}

void testStreamingBackpressureSurvivesSocketSendTimeout()
{
    constexpr std::size_t PayloadBytes = 16U * 1024U * 1024U;
    const std::string streamPath =
        "/tmp/vdr-suite-http-stream-backpressure-" +
        std::to_string(static_cast<long long>(::getpid())) + ".fifo";
    ::unlink(streamPath.c_str());
    assert(::mkfifo(streamPath.c_str(), 0600) == 0);

    const int port = reserveAvailablePort();
    std::atomic<bool> stopRequested(false);
    StreamingResponseServer server(streamPath);
    SimpleHttpListener listener(
        "127.0.0.1",
        port,
        server,
        [&stopRequested]() {
            return stopRequested.load();
        },
        []() {},
        std::chrono::milliseconds(100));

    std::thread listenerThread([&listener]() {
        assert(listener.runUntilStopped() == 0);
    });

    const int client = connectWithRetry(port, 4096);
    sendAll(
        client,
        "GET /stream HTTP/1.1\r\n"
        "Host: 127.0.0.1\r\n"
        "Connection: close\r\n"
        "\r\n");

    std::atomic<bool> producerSucceeded(false);
    std::thread producer([&]() {
        producerSucceeded.store(writeStreamPayload(streamPath, PayloadBytes));
    });

    // Deliberately exceed the listener's socket send timeout while the client
    // does not consume the response. Continuous media must treat this as
    // backpressure, not as a disconnect.
    std::this_thread::sleep_for(std::chrono::milliseconds(600));

    const std::string response = receiveAll(client);
    producer.join();

    assert(producerSucceeded.load());
    assert(response.find("HTTP/1.1 200 OK") == 0);
    const std::size_t headerEnd = response.find("\r\n\r\n");
    assert(headerEnd != std::string::npos);
    const std::size_t bodyOffset = headerEnd + 4;
    assert(response.size() - bodyOffset == PayloadBytes);
    assert(std::all_of(
        response.begin() + static_cast<std::string::difference_type>(bodyOffset),
        response.end(),
        [](char value) { return value == 'x'; }));

    close(client);
    stopRequested.store(true);
    listenerThread.join();
    ::unlink(streamPath.c_str());
}


void testDeferredMediaShrinkReviewDoesNotBlockControlPlane()
{
    class ReviewServer : public IHttpServer {
    public:
        mutable std::mutex mutex;
        mutable std::condition_variable changed;
        mutable bool entered = false, release = false;
        HttpServerResponse handleRequest(const HttpServerRequest& request) const override
        {
            HttpServerResponse response;
            response.headers["Content-Type"] = "application/json";
            if (request.path != "/review") {
                response.body = "healthy";
                return response;
            }
            if (request.headers.count("Authorization") == 0) {
                response.statusCode = 401;
                response.body = "authentication required";
                return response;
            }
            assert(request.deferMediaShrinkReview);
            response.deferredMediaShrinkReviewBody = [this] {
                std::unique_lock<std::mutex> lock(mutex);
                entered = true;
                changed.notify_all();
                changed.wait(lock, [this] { return release; });
                return std::string("{\"state\":\"staged\"}");
            };
            return response;
        }
    } server;
    const int port = reserveAvailablePort();
    std::atomic<bool> stop(false);
    HttpListenerWakeup wakeup;
    std::mutex eventMutex;
    std::condition_variable eventChanged;
    bool pending = false, published = false;
    SimpleHttpListener listener("127.0.0.1", port, server,
        [&] { return stop.load(); }, [&] {
            std::lock_guard<std::mutex> lock(eventMutex);
            if (pending) {
                pending = false;
                published = true;
                eventChanged.notify_one();
            }
        });
    listener.configureLifecycleWakeup(wakeup);
    std::thread worker([&] { assert(listener.runUntilStopped() == 0); });
    const int review = connectWithRetry(port);
    sendAll(review, "GET /review HTTP/1.1\r\nHost: localhost\r\n"
                    "Authorization: Basic accepted\r\nConnection: close\r\n\r\n");
    {
        std::unique_lock<std::mutex> lock(server.mutex);
        assert(server.changed.wait_for(lock, std::chrono::seconds(5),
                                       [&] { return server.entered; }));
    }
    {
        std::lock_guard<std::mutex> lock(eventMutex);
        pending = true;
        wakeup.notify();
    }
    const int health = connectWithRetry(port);
    sendAll(health, "GET /health HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n");
    assert(receiveAll(health).find("\r\n\r\nhealthy") != std::string::npos);
    close(health);
    const int denied = connectWithRetry(port);
    sendAll(denied, "GET /review HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n");
    assert(receiveAll(denied).find("HTTP/1.1 401 Unauthorized") == 0);
    close(denied);
    {
        std::unique_lock<std::mutex> lock(eventMutex);
        assert(eventChanged.wait_for(lock, std::chrono::seconds(5),
                                     [&] { return published; }));
    }
    {
        std::lock_guard<std::mutex> lock(server.mutex);
        server.release = true;
        server.changed.notify_all();
    }
    const auto response = receiveAll(review);
    close(review);
    stop.store(true);
    wakeup.notify();
    worker.join();
    assert(response.find("HTTP/1.1 200 OK") == 0);
    assert(response.find("\r\n\r\n{\"state\":\"staged\"}") != std::string::npos);
    std::cout << "DEFERRED_MEDIA_SHRINK_REVIEW_CONTROL_PLANE=PASS" << std::endl;
}

void testDeferredLiveTimerReadDoesNotBlockControlPlane()
{
    class TimerServer : public IHttpServer {
    public:
        mutable std::promise<std::string> body;
        mutable std::promise<void> admitted;
        mutable std::promise<std::string> failedBody;
        HttpServerResponse handleRequest(const HttpServerRequest& request) const override
        {
            HttpServerResponse response;
            response.headers["Content-Type"] = "application/json";
            if (request.path != "/timers" && request.path != "/timer-error") {
                response.body = "healthy";
                return response;
            }
            if (request.headers.count("Authorization") == 0) {
                response.statusCode = 401;
                return response;
            }
            assert(request.deferLiveTimerRead);
            if (request.path == "/timer-error") {
                response.deferredLiveTimerBody = failedBody.get_future().share();
                return response;
            }
            response.deferredLiveTimerBody = body.get_future().share();
            admitted.set_value();
            return response;
        }
    } server;
    const int port = reserveAvailablePort();
    std::atomic<bool> stop(false);
    HttpListenerWakeup wakeup;
    SimpleHttpListener listener("127.0.0.1", port, server,
        [&] { return stop.load(); });
    listener.configureLifecycleWakeup(wakeup);
    std::thread worker([&] { assert(listener.runUntilStopped() == 0); });
    const int timers = connectWithRetry(port);
    sendAll(timers, "GET /timers HTTP/1.1\r\nHost: localhost\r\n"
                    "Authorization: Basic accepted\r\nConnection: close\r\n\r\n");
    assert(server.admitted.get_future().wait_for(std::chrono::seconds(5)) == std::future_status::ready);
    const int health = connectWithRetry(port);
    sendAll(health, "GET /health HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n");
    assert(receiveAll(health).find("\r\n\r\nhealthy") != std::string::npos);
    close(health);
    const int denied = connectWithRetry(port);
    sendAll(denied, "GET /timers HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n");
    assert(receiveAll(denied).find("HTTP/1.1 401 Unauthorized") == 0);
    close(denied);
    server.body.set_value("{\"timers\":[]}");
    wakeup.notify();
    const auto response = receiveAll(timers);
    close(timers);
    const int failed = connectWithRetry(port);
    sendAll(failed, "GET /timer-error HTTP/1.1\r\nHost: localhost\r\n"
                    "Authorization: Basic accepted\r\nConnection: close\r\n\r\n");
    server.failedBody.set_exception(std::make_exception_ptr(std::runtime_error("provider unavailable")));
    wakeup.notify();
    assert(receiveAll(failed).find("HTTP/1.1 503 Service Unavailable") == 0);
    close(failed);
    stop.store(true);
    wakeup.notify();
    worker.join();
    assert(response.find("HTTP/1.1 200 OK") == 0);
    assert(response.find("\r\n\r\n{\"timers\":[]}") != std::string::npos);
    std::cout << "DEFERRED_LIVE_TIMER_CONTROL_PLANE=PASS" << std::endl;
}

void testDeferredCacheRefreshCompletesOnListenerOwnerInOrder()
{
    class RefreshServer : public IHttpServer {
    public:
        mutable std::atomic<bool> ready{false};
        mutable std::promise<void> firstAdmitted;
        mutable std::promise<void> secondAdmitted;
        mutable std::promise<void> thirdAdmitted;
        mutable std::atomic<int> completed{0};
        mutable std::atomic<int> cancelledCount{0};
        mutable std::atomic<bool> secondStarted{false};
        HttpServerResponse handleRequest(const HttpServerRequest& request) const override
        {
            HttpServerResponse response;
            response.headers["Content-Type"] = "application/json";
            if (request.path == "/health") {
                response.body = "healthy";
                return response;
            }
            if (request.headers.count("Authorization") == 0) {
                response.statusCode = 401;
                return response;
            }
            assert(request.deferCacheRefresh);
            auto owner = std::this_thread::get_id();
            if (request.path == "/read") {
                response.deferredProviderRead = [this, owner](HttpServerResponse& out, bool cancelled) {
                    assert(std::this_thread::get_id() == owner && !cancelled);
                    assert(completed.load() == 0);
                    out.body = "independent-read";
                    return true;
                };
                return response;
            }
            int number = request.path == "/refresh/1" ? 1 :
                         request.path == "/refresh/2" ? 2 : 3;
            response.deferredCacheRefresh = [this, owner, number](HttpServerResponse& out, bool cancelled) {
                assert(std::this_thread::get_id() == owner);
                if (cancelled) {
                    ++cancelledCount;
                    out.statusCode = 503;
                    return true;
                }
                if (number == 1 && !ready.load()) return false;
                if (number == 2) {
                    secondStarted.store(true);
                    assert(completed.load() == 1);
                }
                if (number == 3) return false;
                ++completed;
                out.body = "stored-" + std::to_string(number);
                return true;
            };
            if (number == 1) firstAdmitted.set_value();
            else if (number == 2) secondAdmitted.set_value();
            else thirdAdmitted.set_value();
            return response;
        }
    } server;
    const int port = reserveAvailablePort();
    std::atomic<bool> stop(false);
    HttpListenerWakeup wakeup;
    SimpleHttpListener listener("127.0.0.1", port, server, [&] { return stop.load(); });
    listener.configureLifecycleWakeup(wakeup);
    std::thread worker([&] { assert(listener.runUntilStopped() == 0); });
    const auto request = [&](const std::string& path, bool authorized) {
        const int fd = connectWithRetry(port);
        sendAll(fd, "POST " + path + " HTTP/1.1\r\nHost: localhost\r\n" +
            (authorized ? "Authorization: Basic accepted\r\n" : "") +
            "Content-Length: 0\r\nConnection: close\r\n\r\n");
        return fd;
    };
    const int first = request("/refresh/1", true);
    assert(server.firstAdmitted.get_future().wait_for(std::chrono::seconds(5)) == std::future_status::ready);
    const int second = request("/refresh/2", true);
    assert(server.secondAdmitted.get_future().wait_for(std::chrono::seconds(5)) == std::future_status::ready);
    const int health = connectWithRetry(port);
    sendAll(health, "GET /health HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n");
    assert(receiveAll(health).find("\r\n\r\nhealthy") != std::string::npos);
    close(health);
    const int denied = request("/refresh/1", false);
    assert(receiveAll(denied).find("HTTP/1.1 401 Unauthorized") == 0);
    close(denied);
    assert(server.completed.load() == 0 && !server.secondStarted.load());
    const int independent = connectWithRetry(port);
    sendAll(independent, "GET /read HTTP/1.1\r\nHost: localhost\r\n"
        "Authorization: Basic accepted\r\nConnection: close\r\n\r\n");
    assert(receiveAll(independent).find("\r\n\r\nindependent-read") != std::string::npos);
    close(independent);
    assert(server.completed.load() == 0 && !server.secondStarted.load());
    server.ready.store(true);
    wakeup.notify();
    assert(receiveAll(first).find("\r\n\r\nstored-1") != std::string::npos);
    assert(receiveAll(second).find("\r\n\r\nstored-2") != std::string::npos);
    close(first);
    close(second);
    const int third = request("/refresh/3", true);
    assert(server.thirdAdmitted.get_future().wait_for(std::chrono::seconds(5)) == std::future_status::ready);
    stop.store(true);
    wakeup.notify();
    worker.join();
    close(third);
    assert(server.completed.load() == 2 && server.cancelledCount.load() == 1);
    std::cout << "DEFERRED_CACHE_REFRESH_OWNER_COMPLETION=PASS" << std::endl;
}

class DeferredArtworkServer : public IHttpServer {
public:
    mutable std::atomic<int> activeConversions{0};
    mutable std::atomic<int> peakConversions{0};

    HttpServerResponse handleRequest(
        const HttpServerRequest& request) const override
    {
        HttpServerResponse response;
        if (request.path == "/health") {
            response.headers["Content-Type"] = "text/plain";
            response.body = "healthy";
            return response;
        }
        if (request.headers.find("Authorization") == request.headers.end()) {
            response.statusCode = 401;
            response.headers["Content-Type"] = "application/json";
            response.body = "authentication required";
            return response;
        }
        if (request.path == "/artwork/forbidden") {
            response.statusCode = 403;
            response.headers["Content-Type"] = "application/json";
            response.body = "forbidden";
            return response;
        }
        response.headers["Content-Type"] = "image/png";
        response.headers["X-VDR-Suite-Artwork-Scope"] = "authorized-test-scope";
        response.body = "original-image";
        if (request.deferArtworkPreview) {
            const bool fail = request.path == "/artwork/fail";
            response.deferredArtworkPreview =
                [this, fail](HttpServerResponse& image) {
                    const int active = activeConversions.fetch_add(1) + 1;
                    int peak = peakConversions.load();
                    while (active > peak &&
                           !peakConversions.compare_exchange_weak(peak, active)) {}
                    std::this_thread::sleep_for(std::chrono::milliseconds(500));
                    activeConversions.fetch_sub(1);
                    if (fail) throw std::runtime_error("simulated converter failure");
                    image.body = "converted-image";
                    image.headers["Content-Type"] = "image/jpeg";
                    image.headers["Cache-Control"] = "private, no-cache";
                };
        }
        return response;
    }
};

void testDeferredArtworkDoesNotStarveOrdinaryRequests()
{
    const int port = reserveAvailablePort();
    std::atomic<bool> stopRequested(false);
    DeferredArtworkServer server;
    SimpleHttpListener listener(
        "127.0.0.1", port, server,
        [&stopRequested]() { return stopRequested.load(); },
        []() {}, std::chrono::milliseconds(1000));
    std::thread listenerThread([&listener]() {
        assert(listener.runUntilStopped() == 0);
    });

    std::vector<int> artworkClients;
    for (int index = 0; index < 6; ++index) {
        const int fd = connectWithRetry(port);
        sendAll(fd,
            "GET /artwork/cover HTTP/1.1\r\n"
            "Host: 127.0.0.1\r\n"
            "Authorization: Basic accepted\r\n"
            "Connection: close\r\n\r\n");
        artworkClients.push_back(fd);
    }
    const auto deadline = std::chrono::steady_clock::now() +
        std::chrono::seconds(3);
    while (server.activeConversions.load() == 0 &&
           std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    assert(server.activeConversions.load() > 0);

    const auto started = std::chrono::steady_clock::now();
    const int health = connectWithRetry(port);
    sendAll(health,
        "GET /health HTTP/1.1\r\nHost: 127.0.0.1\r\n"
        "Connection: close\r\n\r\n");
    const auto healthy = receiveAll(health);
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - started).count();
    close(health);
    assert(healthy.find("HTTP/1.1 200 OK") == 0);
    assert(healthy.find("healthy") != std::string::npos);
    // Six slow conversions would take >=3s if performed on the listener.
    assert(elapsed < 900);
    std::cout << "DEFERRED_ARTWORK_HEALTH_MS=" << elapsed << std::endl;

    for (const int fd : artworkClients) {
        const auto image = receiveAll(fd);
        assert(image.find("HTTP/1.1 200 OK") == 0);
        assert(image.find("Content-Type: image/jpeg") != std::string::npos);
        assert(image.find("\r\n\r\nconverted-image") != std::string::npos);
        close(fd);
    }
    assert(server.peakConversions.load() >= 2);
    assert(server.peakConversions.load() <= 4);

    const int forbidden = connectWithRetry(port);
    sendAll(forbidden,
        "GET /artwork/forbidden HTTP/1.1\r\n"
        "Host: 127.0.0.1\r\n"
        "Authorization: Basic accepted\r\n\r\n");
    assert(receiveAll(forbidden).find("HTTP/1.1 403 Forbidden") == 0);
    close(forbidden);
    const int unauthorized = connectWithRetry(port);
    sendAll(unauthorized,
        "GET /artwork/cover HTTP/1.1\r\n"
        "Host: 127.0.0.1\r\n\r\n");
    assert(receiveAll(unauthorized).find("HTTP/1.1 401 Unauthorized") == 0);
    close(unauthorized);

    const int failed = connectWithRetry(port);
    sendAll(failed,
        "GET /artwork/fail HTTP/1.1\r\n"
        "Host: 127.0.0.1\r\n"
        "Authorization: Basic accepted\r\n\r\n");
    const auto fallback = receiveAll(failed);
    close(failed);
    assert(fallback.find("HTTP/1.1 200 OK") == 0);
    assert(fallback.find("\r\n\r\noriginal-image") != std::string::npos);
    assert(fallback.find("Cache-Control: no-store") != std::string::npos);
    assert(fallback.find("X-VDR-Suite-Artwork-Scope") == std::string::npos);

    stopRequested.store(true);
    listenerThread.join();
}

void testFixedLengthMediaWriter()
{
    class FileServer : public IHttpServer {
    public:
        HttpServerResponse handleRequest(const HttpServerRequest&) const override {
            HttpServerResponse response;
            response.statusCode=206;
            response.headers["Content-Type"]="audio/flac";
            response.headers["Content-Length"]="131077";
            response.headers["Content-Range"]="bytes 10-131086/200000";
            response.streamBodyRead=[remaining=131077]() mutable {
                const int n=std::min(remaining,65536); remaining-=n;
                return std::string(static_cast<std::size_t>(n),'z');
            };
            return response;
        }
    } server;
    const int port=reserveAvailablePort();
    std::atomic<bool> stopped(false);
    SimpleHttpListener listener("127.0.0.1",port,server,[&]{return stopped.load();});
    std::thread worker([&]{assert(listener.runUntilStopped()==0);});
    const int client=connectWithRetry(port);
    sendAll(client,"GET /audio HTTP/1.1\r\nHost: localhost\r\n\r\n");
    const auto response=receiveAll(client);
    close(client);
    stopped.store(true); worker.join();
    const auto end=response.find("\r\n\r\n");
    assert(response.find("HTTP/1.1 206")==0 && end!=std::string::npos);
    const auto headers=response.substr(0,end);
    assert(headers.find("Content-Length: 131077")!=std::string::npos);
    assert(headers.find("Content-Length:",headers.find("Content-Length:")+1)==std::string::npos);
    assert(response.substr(end+4)==std::string(131077,'z'));
    std::cout << "HTTP_FIXED_LENGTH_MEDIA=PASS" << std::endl;
}
void testHomeReadTimingsAreAddedWithoutReplacingExistingMetrics()
{
    class TimingServer : public IHttpServer {
    public:
        HttpServerResponse handleRequest(const HttpServerRequest&) const override {
            HttpServerResponse response;
            response.statusCode = 503;
            response.headers["Server-Timing"] = "artwork-read;dur=2.000";
            response.body = "unavailable";
            return response;
        }
    } server;
    const int port = reserveAvailablePort();
    std::atomic<bool> stopped(false);
    SimpleHttpListener listener("127.0.0.1", port, server, [&]{return stopped.load();});
    std::thread worker([&]{assert(listener.runUntilStopped()==0);});
    const int fd = connectWithRetry(port);
    sendAll(fd, "GET /api/v1/recordings/rec_fixture/artwork/a?backendId=secret-fixture HTTP/1.1\r\nHost: localhost\r\n\r\n");
    const auto response = receiveAll(fd);
    close(fd);
    stopped.store(true);
    worker.join();
    assert(response.find("HTTP/1.1 503") == 0);
    assert(response.find("artwork-read;dur=2.000, core-receive;dur=") != std::string::npos);
    assert(response.find("core-handler;dur=") != std::string::npos);
    assert(response.find("secret-fixture") == std::string::npos);
    assert(response.find("\r\n\r\nunavailable") != std::string::npos);
}
void testLiveFirstHttpBytes()
{
    char directory[]="/tmp/vdr-live-writer-XXXXXX";
    assert(::mkdtemp(directory));
    const std::string path=std::string(directory)+"/live.fmp4";
    assert(::mkfifo(path.c_str(),0600)==0);
    StreamingResponseServer server(path);
    const int port=reserveAvailablePort();
    std::atomic<bool> stopped(false);
    HttpListenerWakeup wakeup;
    std::ostringstream diagnostics;
    auto* originalStderr=std::cerr.rdbuf(diagnostics.rdbuf());
    SimpleHttpListener listener("127.0.0.1",port,server,[&]{return stopped.load();});
    listener.configureLifecycleWakeup(wakeup);
    std::thread worker([&]{assert(listener.runUntilStopped()==0);});
    const int client=connectWithRetry(port);
    sendAll(client,"GET /live HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n");
    std::thread producer([&]{assert(writeStreamPayload(path,131077));});
    const auto response=receiveAll(client);
    close(client);
    producer.join();
    stopped.store(true);
    wakeup.notify();
    worker.join();
    std::cerr.rdbuf(originalStderr);
    const auto end=response.find("\r\n\r\n");
    assert(response.find("HTTP/1.1 200")==0 && end!=std::string::npos);
    assert(response.substr(end+4)==std::string(131077,'x'));
    const auto log=diagnostics.str();
    const auto first=log.find("live_first_http_bytes workspace=");
    assert(first!=std::string::npos);
    assert(log.find("live_first_http_bytes workspace=",first+1)==std::string::npos);
    for(const auto* field:{"queue_ms=","headers_fifo_ms=","fifo_wait_ms=",
                           "first_write_ms=","total_writer_ms=","bytes="})
        assert(log.find(field,first)!=std::string::npos);
    assert(log.find(path)==std::string::npos);
    assert(log.find("live_first_http_bytes_missing")==std::string::npos);
    assert(::unlink(path.c_str())==0);
    assert(::rmdir(directory)==0);
    std::cout << "LIVE_FIRST_HTTP_BYTES=PASS" << std::endl;
}
} // namespace

int main()
{
    ::signal(SIGPIPE, SIG_IGN);
    testNativeOsdPeerTransport();
    testHomeReadTimingsAreAddedWithoutReplacingExistingMetrics();
    testPartialRequestTimeout();
    testIncompleteRequestsDoNotBlockDispatch();
    testFragmentedRequestBodyPreservesBytes();
    testDvbGuideUploadIngress();
    testWorkerWakePrecedesSimultaneouslyReadyClient();
    testWorkerWakeDuringPartialRequest(false);
    testWorkerWakeDuringPartialRequest(true);
    testSlowTickIsDiagnosedWithoutChangingHttpResponses();
    testWorkerWakeDuringOrdinaryResponseBackpressure();
    testStreamingBackpressureSurvivesSocketSendTimeout();
    testFixedLengthMediaWriter();
    testLiveFirstHttpBytes();
    testDeferredMediaShrinkReviewDoesNotBlockControlPlane();
    testDeferredLiveTimerReadDoesNotBlockControlPlane();
    testDeferredCacheRefreshCompletesOnListenerOwnerInOrder();
    testDeferredArtworkDoesNotStarveOrdinaryRequests();
    return 0;
}
