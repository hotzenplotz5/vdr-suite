#include "BasicHttpClient.h"
#include <arpa/inet.h>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

using namespace std::chrono_literals;

int main(int argc, char**)
{
    const bool traceEnabled = argc == 1;
    if (traceEnabled) assert(setenv("VDR_SUITE_CORE_PERF_TRACE", "1", 1) == 0);
    else assert(unsetenv("VDR_SUITE_CORE_PERF_TRACE") == 0);
    std::ostringstream traceOutput;
    auto* previous = std::cerr.rdbuf(traceOutput.rdbuf());
    int listener = socket(AF_INET, SOCK_STREAM, 0);
    assert(listener >= 0);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    assert(bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0);
    assert(listen(listener, 2) == 0);
    socklen_t length = sizeof(address);
    assert(getsockname(listener, reinterpret_cast<sockaddr*>(&address), &length) == 0);
    const int port = ntohs(address.sin_port);
    HttpRequest request;
    request.method = "GET";
    request.url = "/info.json";
    std::thread server([&]() {
        for (int i = 0; i < 2; ++i) {
            const int fd = accept(listener, nullptr, nullptr);
            assert(fd >= 0);
            char buffer[1024];
            assert(recv(fd, buffer, sizeof(buffer), 0) > 0);
            if (i == 1) {
                const std::string response = "HTTP/1.0 200 OK\r\nContent-Length: 2\r\n\r\n{}";
                assert(send(fd, response.data(), response.size(), 0) == static_cast<ssize_t>(response.size()));
            } else {
                std::this_thread::sleep_for(350ms);
            }
            close(fd);
        }
        close(listener);
    });
    BasicHttpClient client("127.0.0.1", port, nullptr, nullptr, {}, 100ms);
    const auto started = std::chrono::steady_clock::now();
    bool timedOut = false;
    try { client.execute(request); }
    catch (const std::runtime_error& error) {
        timedOut = std::string(error.what()) == "HTTP request timed out";
    }
    assert(timedOut);
    const std::string failedTrace = traceOutput.str();
    if (traceEnabled) {
        for (const char* phase : {"dns", "connect", "send", "receive", "total", "failure"})
            assert(failedTrace.find(std::string("CORE_PERF phase=provider.http.") +
                phase + " duration_us=") != std::string::npos);
        assert(failedTrace.find("provider.http.parse") == std::string::npos);
        assert(failedTrace.find(request.url) == std::string::npos);
    } else assert(failedTrace.empty());
    traceOutput.str("");
    traceOutput.clear();
    assert(std::chrono::steady_clock::now() - started < 1000ms);
    BasicHttpClient normal("127.0.0.1", port);
    const auto response = normal.execute(request);
    assert(response.statusCode == 200);
    assert(response.body == "{}");
    const std::string successfulTrace = traceOutput.str();
    if (traceEnabled) {
        for (const char* phase : {"dns", "connect", "send", "receive", "parse", "total"})
            assert(successfulTrace.find(std::string("CORE_PERF phase=provider.http.") +
                phase + " duration_us=") != std::string::npos);
        assert(successfulTrace.find("provider.http.failure") == std::string::npos);
        assert(successfulTrace.find(request.url) == std::string::npos);
    } else assert(successfulTrace.empty());
    std::cerr.rdbuf(previous);
    server.join();
    bool rejected = false;
    try { BasicHttpClient invalid("127.0.0.1", port, nullptr, nullptr, {}, 0ms); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
    return 0;
}
