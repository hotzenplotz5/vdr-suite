#include "MediaProcessRunner.h"

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fcntl.h>
#include <unistd.h>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <sys/socket.h>

namespace
{

std::string readFile(const std::filesystem::path& path)
{
    std::ifstream stream(path.string(), std::ios::binary);
    std::ostringstream content;
    content << stream.rdbuf();
    return content.str();
}

} // namespace

int main()
{
    MediaProcessRunner runner;
    const std::string workingDirectory =
        std::filesystem::temp_directory_path().string();

    {
        const auto limited = runner.runAndCapture(
            {"/bin/sh", "-c", "ulimit -v; ulimit -t"}, workingDirectory,
            std::chrono::seconds(1), 100, {128 * 1024 * 1024, 2});
        assert(limited.success && limited.output == "131072\n2\n");
        const auto memory = runner.runAndCapture(
            {"/usr/bin/python3", "-c", "x = bytearray(256 * 1024 * 1024)"}, workingDirectory,
            std::chrono::seconds(2), 100, {128 * 1024 * 1024, 1});
        assert(!memory.success);
        const auto cpu = runner.runAndCapture(
            {"/usr/bin/python3", "-c", "while True: pass"}, workingDirectory,
            std::chrono::seconds(4), 100, {128 * 1024 * 1024, 1});
        assert(!cpu.success && !cpu.timedOut);
    }

    {
        const auto result = runner.runAndCapture(
            {"/usr/bin/printf", "codec_name=h264|codec_type=video\\n"},
            workingDirectory,
            std::chrono::milliseconds(1000),
            4096);
        assert(result.started);
        assert(result.completed);
        assert(result.success);
        assert(result.exitCode == 0);
        assert(result.output == "codec_name=h264|codec_type=video\n");
    }

    {
        const int sourceFd = ::open("/dev/null", O_RDONLY);
        assert(sourceFd >= 0);
        const int inheritedFd = ::fcntl(sourceFd, F_DUPFD, 100);
        assert(inheritedFd >= 100);
        ::close(sourceFd);

        const auto result = runner.runAndCapture(
            {"/bin/sh", "-c",
             "if [ -e /proc/self/fd/" + std::to_string(inheritedFd) +
             " ]; then printf inherited; else printf closed; fi"},
            workingDirectory,
            std::chrono::milliseconds(1000),
            4096);

        ::close(inheritedFd);

        assert(result.started);
        assert(result.completed);
        assert(result.success);
        assert(result.output == "closed");
    }

    {
        int fds[2];
        assert(::pipe2(fds, O_CLOEXEC) == 0);
        const std::string input = "private media bytes";
        assert(::write(fds[1], input.data(), input.size()) == static_cast<ssize_t>(input.size()));
        ::close(fds[1]);
        const auto result = runner.runAndCapture({"/bin/cat"}, workingDirectory,
            std::chrono::seconds(1), 4096, {}, nullptr, {}, fds[0]);
        ::close(fds[0]);
        assert(result.success && result.output == input);
    }

    {
        const auto result = runner.runAndCapture(
            {"printf", "unsafe"},
            workingDirectory,
            std::chrono::milliseconds(1000),
            4096);
        assert(!result.started);
        assert(!result.success);
        assert(result.reasonCode == "invalid_process_invocation");
    }

    {
        const auto result = runner.runAndCapture(
            {"/usr/bin/printf", "0123456789"},
            workingDirectory,
            std::chrono::milliseconds(1000),
            4);
        assert(result.started);
        assert(!result.success);
        assert(result.outputLimitExceeded);
        assert(result.reasonCode == "process_output_limit_exceeded");
    }

    {
        std::atomic<bool> stop{false};
        std::thread cancel([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            stop.store(true);
        });
        const auto result = runner.runAndCapture(
            {"/bin/sh", "-c", "sleep 30 & wait"}, workingDirectory,
            std::chrono::seconds(5), 4096, {}, &stop);
        cancel.join();
        assert(result.started && result.completed && !result.success);
        assert(!result.timedOut && result.reasonCode == "process_cancelled");
    }

    const std::filesystem::path testRoot =
        std::filesystem::temp_directory_path() /
        "vdr-suite-phase65-process-runner-test";
    std::error_code ignored;
    std::filesystem::remove_all(testRoot, ignored);
    std::filesystem::create_directories(testRoot);

    {
        const std::filesystem::path logPath = testRoot / "worker.log";
        const pid_t pid = runner.spawnLogged(
            {"/usr/bin/printf", "worker-finished\\n"},
            testRoot.string(),
            logPath.string());
        assert(pid > 0);
        assert(runner.terminateAndWait(pid, std::chrono::milliseconds(1000)));
        assert(readFile(logPath).find("worker-finished") != std::string::npos);
    }

    {
        const std::filesystem::path logPath = testRoot / "sleep.log";
        const pid_t pid = runner.spawnLogged(
            {"/usr/bin/sleep", "5"},
            testRoot.string(),
            logPath.string());
        assert(pid > 0);
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        assert(runner.terminateAndWait(pid, std::chrono::milliseconds(200)));
    }

    {
        const int sourceFd = ::open("/dev/null", O_RDONLY);
        assert(sourceFd >= 0);
        const int inheritedFd = ::fcntl(sourceFd, F_DUPFD, 100);
        assert(inheritedFd >= 100);
        ::close(sourceFd);

        const std::filesystem::path logPath =
            testRoot / "descriptor-isolation.log";
        const pid_t pid = runner.spawnLogged(
            {"/bin/sh", "-c",
             "if [ -e /proc/self/fd/" + std::to_string(inheritedFd) +
             " ]; then printf inherited; else printf closed; fi"},
            testRoot.string(),
            logPath.string());

        assert(pid > 0);
        assert(runner.terminateAndWait(
            pid,
            std::chrono::milliseconds(1000)));
        ::close(inheritedFd);
        assert(readFile(logPath) == "closed");
    }

    {
        int pair[2];
        assert(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, pair) == 0);
        const std::string payload = "single-consumer TS prefix and remainder";
        assert(::write(pair[0], payload.data(), payload.size()) ==
               static_cast<ssize_t>(payload.size()));
        assert(::shutdown(pair[0], SHUT_WR) == 0);
        const auto log = testRoot / "inherited-input.log";
        const pid_t pid = runner.spawnLogged({"/bin/cat"}, testRoot.string(),
                                              log.string(), pair[1]);
        assert(pid > 0);
        ::close(pair[1]);
        ::close(pair[0]);
        assert(runner.terminateAndWait(pid, std::chrono::milliseconds(1000)));
        assert(readFile(log) == payload);
    }

    std::filesystem::remove_all(testRoot, ignored);
    return 0;
}
