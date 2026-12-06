#pragma once

#include <atomic>
#include <functional>
#include <optional>
#include <string>
#include <thread>

class RestfulApiEventStreamClient
{
public:
    struct ChangeHint
    {
        bool channels = false;
        bool recordings = false;
        bool timers = false;
        bool events = false;
        bool broadFallback = false;

        bool refreshEpg() const { return channels || events || broadFallback; }
        bool refreshRecordings() const { return recordings || broadFallback; }
    };

    static std::optional<ChangeHint> parseChangeHint(const std::string& block);

    RestfulApiEventStreamClient(
        std::string backendId,
        std::string host,
        int port,
        std::function<void(const std::string& backendId, const ChangeHint&)> onChangeHint);

    ~RestfulApiEventStreamClient();

    void start();
    void stop();
    bool running() const;

private:
    void runLoop();
    bool connectAndReadOnce();
    bool connectSocket(int& socketFd);
    bool sendRequest(int socketFd);
    bool readLoop(int socketFd);
    void handleSseBlock(const std::string& block);

    std::string backendId_;
    std::string host_;
    int port_;
    std::function<void(const std::string& backendId, const ChangeHint&)> onChangeHint_;

    std::atomic<bool> running_;
    std::thread thread_;
};
