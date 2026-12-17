#include "RestfulApiEventStreamClient.h"
#include "JsonSyntaxValidator.h"
#include "JsonStringDecoder.h"

#include <arpa/inet.h>
#include <cstring>
#include <iostream>
#include <netdb.h>
#include <sstream>
#include <sys/socket.h>
#include <unistd.h>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

RestfulApiEventStreamClient::RestfulApiEventStreamClient(
    std::string backendId,
    std::string host,
    int port,
    std::function<void(const std::string& backendId, const ChangeHint&)> onChangeHint)
    : backendId_(std::move(backendId)),
      host_(std::move(host)),
      port_(port),
      onChangeHint_(std::move(onChangeHint)),
      running_(false)
{
}

RestfulApiEventStreamClient::~RestfulApiEventStreamClient()
{
    stop();
}

void RestfulApiEventStreamClient::start()
{
    if (running_.exchange(true)) {
        return;
    }

    thread_ = std::thread(&RestfulApiEventStreamClient::runLoop, this);
}

void RestfulApiEventStreamClient::stop()
{
    if (!running_.exchange(false)) {
        return;
    }

    if (thread_.joinable()) {
        thread_.join();
    }
}

bool RestfulApiEventStreamClient::running() const
{
    return running_.load();
}

void RestfulApiEventStreamClient::runLoop()
{
    std::cout
        << "restfulapi event stream client starting for backend "
        << backendId_
        << " at "
        << host_
        << ":"
        << port_
        << std::endl;

    while (running_.load()) {
        if (!connectAndReadOnce()) {
            for (int i = 0; i < 50 && running_.load(); ++i) {
                usleep(100000);
            }
        }
    }

    std::cout
        << "restfulapi event stream client stopped for backend "
        << backendId_
        << std::endl;
}

bool RestfulApiEventStreamClient::connectAndReadOnce()
{
    int socketFd = -1;

    if (!connectSocket(socketFd)) {
        return false;
    }

    const bool requestSent = sendRequest(socketFd);
    const bool readOk = requestSent && readLoop(socketFd);

    close(socketFd);
    return readOk;
}

bool RestfulApiEventStreamClient::connectSocket(int& socketFd)
{
    socketFd = -1;

    addrinfo hints;
    std::memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    const std::string portString = std::to_string(port_);

    addrinfo* result = nullptr;
    const int lookupResult =
        getaddrinfo(host_.c_str(), portString.c_str(), &hints, &result);

    if (lookupResult != 0) {
        return false;
    }

    for (addrinfo* entry = result; entry != nullptr; entry = entry->ai_next) {
        socketFd = socket(entry->ai_family, entry->ai_socktype, entry->ai_protocol);

        if (socketFd < 0) {
            continue;
        }

        if (connect(socketFd, entry->ai_addr, entry->ai_addrlen) == 0) {
            freeaddrinfo(result);
            return true;
        }

        close(socketFd);
        socketFd = -1;
    }

    freeaddrinfo(result);
    return false;
}

bool RestfulApiEventStreamClient::sendRequest(int socketFd)
{
    std::ostringstream request;
    request
        << "GET /eventstream HTTP/1.1\r\n"
        << "Host: " << host_ << ":" << port_ << "\r\n"
        << "Accept: text/event-stream\r\n"
        << "Connection: keep-alive\r\n"
        << "\r\n";

    const std::string payload = request.str();
    const char* cursor = payload.c_str();
    std::size_t remaining = payload.size();

    while (remaining > 0) {
        const ssize_t sent = send(socketFd, cursor, remaining, MSG_NOSIGNAL);

        if (sent <= 0) {
            return false;
        }

        cursor += sent;
        remaining -= static_cast<std::size_t>(sent);
    }

    return true;
}

bool RestfulApiEventStreamClient::readLoop(int socketFd)
{
    std::string buffer;
    char chunk[1024];

    while (running_.load()) {
        const ssize_t received = recv(socketFd, chunk, sizeof(chunk), 0);

        if (received <= 0) {
            return false;
        }

        buffer.append(chunk, static_cast<std::size_t>(received));

        std::size_t headerEnd = buffer.find("\r\n\r\n");
        if (headerEnd != std::string::npos) {
            buffer.erase(0, headerEnd + 4);
        }

        while (true) {
            std::size_t blockEnd = buffer.find("\n\n");

            if (blockEnd == std::string::npos) {
                break;
            }

            const std::string block = buffer.substr(0, blockEnd);
            buffer.erase(0, blockEnd + 2);

            handleSseBlock(block);
        }
    }

    return true;
}

void RestfulApiEventStreamClient::handleSseBlock(const std::string& block)
{
    const auto hint = parseChangeHint(block);
    if (!hint) return;

    std::cout << "restfulapi event stream change hint for backend " << backendId_
        << " channels=" << hint->channels << " recordings=" << hint->recordings
        << " timers=" << hint->timers << " events=" << hint->events
        << " broadFallback=" << hint->broadFallback << std::endl;

    if (onChangeHint_) onChangeHint_(backendId_, *hint);
}

std::optional<RestfulApiEventStreamClient::ChangeHint>
RestfulApiEventStreamClient::parseChangeHint(const std::string& block)
{
    std::istringstream lines(block);
    std::string line, event, data;
    while (std::getline(lines, line))
    {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.compare(0, 6, "event:") == 0)
        {
            event = line.substr(6);
            if (!event.empty() && event.front() == ' ') event.erase(0, 1);
        }
        else if (line.compare(0, 5, "data:") == 0)
        {
            auto value = line.substr(5);
            if (!value.empty() && value.front() == ' ') value.erase(0, 1);
            if (!data.empty()) data += '\n';
            data += value;
        }
    }
    if (event != "vdr-change") return std::nullopt;

    // Unknown or malformed change events retain the old conservative
    // invalidation path. Never silently lose a possibly relevant change.
    ChangeHint fallback;
    fallback.broadFallback = true;
    vdrsuite::JsonSyntaxValidator validator(data);
    if (!validator.valid()) return fallback;

    std::size_t p = 0;
    const auto skip = [&] {
        p = data.find_first_not_of(" \t\r\n", p);
        if (p == std::string::npos) p = data.size();
    };
    const auto consume = [&](char ch) {
        skip();
        if (p >= data.size() || data[p] != ch) return false;
        ++p;
        return true;
    };
    const auto readString = [&](std::string& value) {
        skip();
        std::size_t end = p;
        if (p >= data.size() || data[p] != '"' ||
            !validator.valueEnd(p, end)) return false;
        value = vdrsuite::decodeJsonStringEscapes(data.substr(p + 1, end - p - 2));
        p = end;
        return true;
    };

    if (!consume('{')) return fallback;
    ChangeHint hint;
    bool seenDomains = false;
    bool anyDomain = false;
    while (!consume('}'))
    {
        std::string key;
        if (!readString(key) || !consume(':')) return fallback;
        if (key == "domains")
        {
            if (seenDomains || !consume('[')) return fallback;
            seenDomains = true;
            if (!consume(']'))
            {
                do {
                    std::string domain;
                    if (!readString(domain)) return fallback;
                    anyDomain = true;
                    if (domain == "channels") hint.channels = true;
                    else if (domain == "recordings") hint.recordings = true;
                    else if (domain == "timers") hint.timers = true;
                    else if (domain == "events") hint.events = true;
                    else return fallback;
                } while (consume(','));
                if (!consume(']')) return fallback;
            }
        }
        else
        {
            std::size_t end = p;
            if (!validator.valueEnd(p, end)) return fallback;
            p = end;
        }
        if (!consume(',')) {
            if (!consume('}')) return fallback;
            break;
        }
    }
    if (!seenDomains || !anyDomain) return fallback;
    return hint;
}
