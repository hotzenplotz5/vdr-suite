#include "SimpleHttpListener.h"
#include "DeviceLiveEventHub.h"
#include "BrowserLiveEventSubscription.h"
#include "BackendPollingCoordinator.h"
#include "HttpListenerWakeup.h"
#include "IVdrAdapter.h"
#include "SnapshotChangeFeedService.h"
#include "VdrService.h"
#include "VdrSnapshotBuilder.h"

#include <arpa/inet.h>
#include <atomic>
#include <cassert>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <iostream>
#include <mutex>
#include <netinet/in.h>
#include <stdexcept>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace {
class FakeAdmittedEventServer final : public IHttpServer {
public:
    explicit FakeAdmittedEventServer(DeviceLiveEventHub& hub)
        : hub_(hub), browser_(std::make_shared<BrowserLiveEventSubscription>(
              "retry: 5000\n\nevent: resync\nid: sse_test:0\ndata: {}\n\n")) {}
    void publishBrowser() const {
        browser_->deliver(
            "event: update\nid: sse_test:1\ndata: {\"sequenceNumber\":1}\n\n",
            "event: resync\ndata: {}\n\n");
    }
    HttpServerResponse handleRequest(const HttpServerRequest& request) const override {
        HttpServerResponse reply;
        reply.headers["Cache-Control"] = "no-store";
        if (request.path == "/browser-events") {
            reply.browserEventSubscription = browser_;
            reply.headers["Content-Type"] = "text/event-stream";
        } else if (request.path == "/agent-command-events") {
            reply.agentCommandEventSubscription = std::make_shared<BrowserLiveEventSubscription>(
                "event: command-ready\ndata: {}\n\n");
            reply.headers["Content-Type"] = "text/event-stream";
        } else if (request.path == "/device-events") {
            reply.deviceEventSubscription = hub_.subscribe("home", {"timers"});
            reply.headers["Content-Type"] = "text/event-stream";
        } else if (request.path == "/operation-events") {
            reply.deviceEventSubscription =
                hub_.subscribeOperation("op_12345678901234567890123456789012");
            reply.headers["Content-Type"] = "text/event-stream";
        } else {
            reply.headers["Content-Type"] = "text/plain";
            if (request.path == "/fixture-agent-heartbeat")
                reply.body = "fixture-heartbeat-accepted";
            else if (request.path == "/fixture-agent-command-poll")
                reply.body = "fixture-command-poll-accepted";
            else
                reply.body = "normal-api-response";
        }
        return reply;
    }
private:
    DeviceLiveEventHub& hub_;
    std::shared_ptr<BrowserLiveEventSubscription> browser_;
};

int portAvailable() {
    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) throw std::runtime_error("socket failed");
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr))) {
        ::close(fd);
        throw std::runtime_error("bind failed");
    }
    socklen_t length = sizeof(addr);
    if (::getsockname(fd, reinterpret_cast<sockaddr*>(&addr), &length)) {
        ::close(fd);
        throw std::runtime_error("getsockname failed");
    }
    int port = ntohs(addr.sin_port);
    ::close(fd);
    return port;
}

int connectPort(int port) {
    for (int attempt = 0; attempt < 100; ++attempt) {
        int fd = ::socket(AF_INET, SOCK_STREAM, 0);
        assert(fd >= 0);
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = htons(static_cast<uint16_t>(port));
        if (::connect(fd, reinterpret_cast<sockaddr*>(&addr),
                      sizeof(addr)) == 0)
            return fd;
        ::close(fd);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    throw std::runtime_error("listener not ready");
}

void request(int fd, const std::string& target) {
    const std::string line = "GET " + target +
        " HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n";
    assert(::send(fd, line.data(), line.size(), 0) ==
           static_cast<ssize_t>(line.size()));
}

std::string readUntil(int fd, const std::string& needle,
                      std::chrono::milliseconds budget) {
    timeval timeout{};
    timeout.tv_usec = 100000;
    assert(::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO,
                        &timeout, sizeof(timeout)) == 0);
    std::string buffer;
    const auto deadline = std::chrono::steady_clock::now() + budget;
    char chunk[8192];
    while (std::chrono::steady_clock::now() < deadline) {
        const ssize_t size = ::recv(fd, chunk, sizeof(chunk), 0);
        if (size > 0) {
            buffer.append(chunk, static_cast<std::size_t>(size));
            if (buffer.find(needle) != std::string::npos) return buffer;
        } else if (size == 0) {
            break;
        } else if (errno != EAGAIN && errno != EWOULDBLOCK &&
                   errno != EINTR) {
            break;
        }
    }
    return buffer;
}

// The real listener and real coordinator run together. This fixture uses
// controlled providers and already-admitted fake routes; it is not an
// authentication, real Agent or daemon-wide maintenance acceptance test.
class HeldProvider final : public IVdrAdapter {
public:
    bool held = false;
    long long timersVersion = 0;
    mutable std::mutex mutex;
    mutable std::condition_variable changed;
    mutable bool entered = false;
    mutable bool released = false;

    VdrStatus getStatus() const override { return {}; }
    std::vector<VdrEvent> getEvents() const override { return {}; }
    std::vector<VdrEvent> getEvents(const VdrEventQuery&) const override { return {}; }
    std::vector<VdrChannel> getChannels() const override { return {}; }
    std::vector<VdrRecording> getRecordings() const override { return {}; }
    std::vector<VdrTimer> getTimers() const override {
        VdrTimer timer;
        timer.id = "fixture-timer";
        return {timer};
    }

    VdrChangeState getChangeState() const override {
        if (held) {
            std::unique_lock<std::mutex> lock(mutex);
            entered = true;
            changed.notify_all();
            changed.wait(lock, [this] { return released; });
        }
        VdrChangeState state;
        state.timersVersion = timersVersion;
        return state;
    }

    void waitEntered() const {
        std::unique_lock<std::mutex> lock(mutex);
        assert(changed.wait_for(lock, std::chrono::seconds(5), [this] { return entered; }));
    }

    void release() {
        std::lock_guard<std::mutex> lock(mutex);
        released = true;
        changed.notify_all();
    }
};

void testHeldProviderDoesNotBlockListenerAndSse()
{
    HeldProvider slow, fast;
    VdrService slowService(slow), fastService(fast);
    VdrSnapshotBuilder slowBuilder(slowService), fastBuilder(fastService);
    SnapshotCache cache;
    SnapshotCacheService snapshots(cache);
    PollingService slowPolling(slowBuilder, slowService, snapshots, "slow");
    PollingService fastPolling(fastBuilder, fastService, snapshots, "home");
    SnapshotChangeFeed feed;
    SnapshotChangeFeedService feedService;
    BackendPollingCoordinator coordinator;
    coordinator.addPollingService("slow", slowPolling);
    coordinator.addPollingService("home", fastPolling);
    coordinator.pollAll();
    slow.held = true;
    fast.timersVersion = 1;

    DeviceLiveEventHub hub;
    FakeAdmittedEventServer server(hub);
    const int port = portAvailable();
    HttpListenerWakeup wake;
    assert(wake.available());
    std::atomic<bool> stopping{false}, schedule{false};
    const auto generation = [](const std::string&) { return std::string("fixture-generation"); };

    SimpleHttpListener listener("127.0.0.1", port, server,
        [&] { return stopping.load(); },
        [&] {
            for (const auto& backend : coordinator.publishCompleted(generation)) {
                if (backend != "home" || fastPolling.changeEvents().empty()) continue;
                feedService.appendChanges(feed, snapshots.generation(),
                    fastPolling.changeEvents(), backend);
                hub.publish(LiveUpdateEvent(feed.entries().back()));
                server.publishBrowser();
            }
            if (schedule.exchange(false)) {
                coordinator.requestAll(generation, [&] { wake.notify(); });
            }
        },
        std::chrono::milliseconds(1000));
    listener.configureLifecycleWakeup(wake);
    std::thread owner([&] { assert(listener.runUntilStopped() == 0); });

    int device = connectPort(port);
    request(device, "/device-events");
    assert(readUntil(device, "event: hello", std::chrono::milliseconds(1500))
        .find("event: hello") != std::string::npos);
    int browser = connectPort(port);
    request(browser, "/browser-events");
    assert(readUntil(browser, "event: resync", std::chrono::milliseconds(1500))
        .find("event: resync") != std::string::npos);

    schedule.store(true);
    wake.notify();
    slow.waitEntered();

    // All assertions happen BEFORE release. No elapsed sleep is used to
    // manufacture overlap or a provider timeout.
    const auto deviceUpdate = readUntil(device, "\"changedDomains\":[\"timers\"]",
        std::chrono::milliseconds(1500));
    assert(deviceUpdate.find("\"changedDomains\":[\"timers\"]") != std::string::npos);
    const auto browserUpdate = readUntil(browser, "\"sequenceNumber\":1",
        std::chrono::milliseconds(1500));
    assert(browserUpdate.find("event: update") != std::string::npos);
    const auto checkRoute = [&](const std::string& path, const std::string& body) {
        const int fd = connectPort(port);
        request(fd, path);
        const auto reply = readUntil(fd, body, std::chrono::milliseconds(1500));
        assert(reply.find("HTTP/1.1 200 OK") == 0);
        assert(reply.find(body) != std::string::npos);
        ::close(fd);
    };
    checkRoute("/ping", "normal-api-response");
    checkRoute("/fixture-agent-heartbeat", "fixture-heartbeat-accepted");
    checkRoute("/fixture-agent-command-poll", "fixture-command-poll-accepted");
    int agent = connectPort(port);
    request(agent, "/agent-command-events");
    assert(readUntil(agent, "event: command-ready", std::chrono::milliseconds(1500))
        .find("event: command-ready") != std::string::npos);

    slow.release();
    hub.disconnectAll();
    stopping.store(true);
    wake.notify();
    owner.join();
    coordinator.stop();
    ::close(device);
    ::close(browser);
    ::close(agent);
    std::cout << "POLL_HELD_PROVIDER_HTTP_SSE_TRANSPORT_ISOLATION=PASS" << std::endl;
}
}

int main() {
    testHeldProviderDoesNotBlockListenerAndSse();
    // The optional timestamp is queue age, not the socket write or browser latency.
    BrowserLiveEventSubscription timing("initial");
    std::string timedFrame;
    std::chrono::microseconds queueAge{};
    assert(timing.next(timedFrame, std::chrono::milliseconds(0), &queueAge));
    assert(timedFrame == "initial" && queueAge.count() >= 0);
    timing.deliver("update", "resync");
    assert(timing.next(timedFrame, std::chrono::milliseconds(0), &queueAge));
    assert(timedFrame == "update" && queueAge.count() >= 0);
    queueAge = std::chrono::microseconds(42);
    assert(timing.next(timedFrame, std::chrono::milliseconds(0), &queueAge));
    assert(timedFrame.empty() && queueAge.count() == 0);
    timing.resyncAndClose("resync");
    assert(timing.next(timedFrame, std::chrono::milliseconds(0), &queueAge));
    assert(timedFrame == "resync" && queueAge.count() >= 0);
    assert(!timing.next(timedFrame, std::chrono::milliseconds(0), &queueAge));

    DeviceLiveEventHub hub;
    FakeAdmittedEventServer server(hub);
    const int port = portAvailable();
    std::atomic<bool> stopping(false);
    SimpleHttpListener listener("127.0.0.1", port, server,
        [&stopping]() { return stopping.load(); }, []() {},
        std::chrono::milliseconds(1000));
    std::thread worker([&listener]() {
        assert(listener.runUntilStopped() == 0);
    });
    int stream = connectPort(port);
    request(stream, "/device-events");
    const auto hello = readUntil(stream, "event: hello",
        std::chrono::milliseconds(1500));
    assert(hello.find("HTTP/1.1 200 OK") == 0);
    assert(hello.find("text/event-stream") != std::string::npos);
    assert(hello.find("Content-Length") == std::string::npos);

    hub.publish(LiveUpdateEvent(17, 19, {"timers", "events"}, "home"));
    const auto update = readUntil(stream, "\"changedDomains\":[\"timers\"]",
        std::chrono::milliseconds(1500));
    assert(update.find("\"changedDomains\":[\"timers\"]") !=
           std::string::npos);
    // An unrelated Operation cannot wake the authenticated stream.
    int operationStream = connectPort(port);
    request(operationStream, "/operation-events");
    const auto opHello = readUntil(operationStream, "event: hello",
        std::chrono::milliseconds(1500));
    assert(opHello.find("text/event-stream") != std::string::npos);
    hub.publishOperation("op_aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    hub.publishOperation("op_12345678901234567890123456789012");
    const auto opUpdate = readUntil(operationStream,
        "event: operation", std::chrono::milliseconds(1500));
    assert(opUpdate.find("event: operation") != std::string::npos);
    assert(opUpdate.find("op_12345678901234567890123456789012") != std::string::npos);
    assert(opUpdate.find("op_aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa") == std::string::npos);

    // Occupy all four existing writer slots in the independent Agent pool.
    // The Browser and Device lanes must remain immediately usable.
    std::vector<int> agents;
    for (int i = 0; i < 4; ++i) {
        const int fd = connectPort(port);
        request(fd, "/agent-command-events");
        const auto ready = readUntil(fd, "event: command-ready", std::chrono::milliseconds(1500));
        assert(ready.find("HTTP/1.1 200 OK") == 0);
        assert(ready.find("event: command-ready") != std::string::npos);
        assert(ready.find("Content-Length") == std::string::npos);
        agents.push_back(fd);
    }

    int browserStream = connectPort(port);
    request(browserStream, "/browser-events");
    const auto browserHello = readUntil(browserStream, "event: resync",
        std::chrono::milliseconds(1500));
    assert(browserHello.find("HTTP/1.1 200 OK") == 0);
    assert(browserHello.find("text/event-stream") != std::string::npos);
    assert(browserHello.find("Content-Length") == std::string::npos);
    server.publishBrowser();
    const auto browserUpdate = readUntil(browserStream, "\"sequenceNumber\":1",
        std::chrono::milliseconds(1500));
    assert(browserUpdate.find("event: update") != std::string::npos);

    int normal = connectPort(port);
    request(normal, "/ping");
    const auto response = readUntil(normal, "normal-api-response",
        std::chrono::milliseconds(1500));
    assert(response.find("HTTP/1.1 200 OK") == 0);
    ::close(normal);

    hub.disconnectAll();
    stopping.store(true);
    worker.join();
    ::close(stream);
    ::close(operationStream);
    ::close(browserStream);
    for (int fd : agents) ::close(fd);
    return 0;
}
