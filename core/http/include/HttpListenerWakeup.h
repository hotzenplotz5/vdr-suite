#pragma once

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <sys/eventfd.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

// One coalescing, nonblocking wake-up owned by the daemon, not a work queue.
// The lifecycle thread still owns publication and drains the canonical queues.
class HttpListenerWakeup final {
public:
    HttpListenerWakeup() noexcept : fd_(::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC))
    {
        // select() cannot represent descriptors beyond FD_SETSIZE. Preserve
        // the existing timed lifecycle tick if the optional wake-up is unavailable.
        if (fd_ >= FD_SETSIZE) {
            ::close(fd_);
            fd_ = -1;
        }
    }
    ~HttpListenerWakeup() { if (fd_ >= 0) ::close(fd_); }
    HttpListenerWakeup(const HttpListenerWakeup&) = delete;
    HttpListenerWakeup& operator=(const HttpListenerWakeup&) = delete;

    bool available() const noexcept { return fd_ >= 0; }

    void notify() const noexcept
    {
        if (!available()) return;
        const std::uint64_t one = 1;
        // EAGAIN means a wake-up is already pending. Never block the producer.
        while (::write(fd_, &one, sizeof(one)) < 0 && errno == EINTR) {}
    }

    // The canonical flag remains the work owner; wake only on its first
    // pending transition. A new hint after the owner drains it wakes again.
    void notifyPending(std::atomic<bool>& pending) const noexcept
    {
        if (!pending.exchange(true)) notify();
    }

    int includeIn(fd_set& readSet, int maxDescriptor) const noexcept
    {
        if (!available()) return maxDescriptor;
        FD_SET(fd_, &readSet);
        return fd_ > maxDescriptor ? fd_ : maxDescriptor;
    }

    int descriptor() const noexcept { return fd_; }

    bool consumeIfReady(const fd_set& readSet) const noexcept
    {
        return available() && FD_ISSET(fd_, &readSet) && consume();
    }

    bool consume() const noexcept
    {
        if (!available()) return false;
        std::uint64_t pending = 0;
        ssize_t result;
        do {
            result = ::read(fd_, &pending, sizeof(pending));
        } while (result < 0 && errno == EINTR);
        return result == sizeof(pending);
    }

    // Only used before request dispatch, while the lifecycle owner waits for
    // raw socket bytes. Preserve the actual socket's per-read timeout, including
    // an unlimited timeout. No concurrent handler or new polling interval.
    template <typename OnWake>
    ssize_t receive(int client, void* buffer, std::size_t size, OnWake onWake) const
    {
        timeval timeout{};
        socklen_t length = sizeof(timeout);
        if (!available() || client < 0 || client >= FD_SETSIZE ||
            ::getsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &timeout, &length) != 0)
            return ::recv(client, buffer, size, 0);

        using Clock = std::chrono::steady_clock;
        const bool bounded = timeout.tv_sec != 0 || timeout.tv_usec != 0;
        const auto deadline = Clock::now() + std::chrono::seconds(timeout.tv_sec) +
            std::chrono::microseconds(timeout.tv_usec);
        for (;;) {
            fd_set reads;
            FD_ZERO(&reads);
            FD_SET(client, &reads);
            const int maxFd = includeIn(reads, client);
            timeval remaining{};
            if (bounded && Clock::now() < deadline) {
                const auto micros = std::chrono::ceil<std::chrono::microseconds>(
                    deadline - Clock::now()).count();
                if (micros > 0) {
                    remaining.tv_sec = micros / 1000000;
                    remaining.tv_usec = micros % 1000000;
                }
            }
            const int ready = ::select(maxFd + 1, &reads, nullptr, nullptr,
                                       bounded ? &remaining : nullptr);
            if (ready < 0) return -1;
            if (ready > 0) {
                if (consumeIfReady(reads)) onWake();
                // The client may also have become readable during the tick.
                // Never enter another blocking recv after consuming a wake.
                const auto received = ::recv(client, buffer, size, MSG_DONTWAIT);
                if (received >= 0 || (errno != EAGAIN && errno != EWOULDBLOCK))
                    return received;
            }
            if (ready == 0 || (bounded && Clock::now() >= deadline)) {
                errno = EAGAIN;
                return -1;
            }
        }
    }

    // The response is already serialized and authorized. Service lifecycle
    // notifications while waiting for socket capacity, not during API dispatch.
    template <typename OnWake>
    ssize_t send(int client, const void* buffer, std::size_t size, int flags,
                 OnWake onWake) const
    {
        timeval timeout{};
        socklen_t length = sizeof(timeout);
        if (!available() || client < 0 || client >= FD_SETSIZE ||
            ::getsockopt(client, SOL_SOCKET, SO_SNDTIMEO, &timeout, &length) != 0)
            return ::send(client, buffer, size, flags);

        using Clock = std::chrono::steady_clock;
        const bool bounded = timeout.tv_sec != 0 || timeout.tv_usec != 0;
        const auto deadline = Clock::now() + std::chrono::seconds(timeout.tv_sec) +
            std::chrono::microseconds(timeout.tv_usec);
        for (;;) {
            const auto written = ::send(client, buffer, size, flags | MSG_DONTWAIT);
            if (written >= 0 || (errno != EAGAIN && errno != EWOULDBLOCK))
                return written;
            fd_set reads, writes;
            FD_ZERO(&reads);
            FD_ZERO(&writes);
            FD_SET(client, &writes);
            const int maxFd = includeIn(reads, client);
            timeval remaining{};
            if (bounded) {
                const auto now = Clock::now();
                if (now >= deadline) return -1;
                const auto micros = std::chrono::ceil<std::chrono::microseconds>(
                    deadline - now).count();
                remaining.tv_sec = micros / 1000000;
                remaining.tv_usec = micros % 1000000;
            }
            const int ready = ::select(maxFd + 1, &reads, &writes, nullptr,
                                       bounded ? &remaining : nullptr);
            if (ready < 0) return -1;
            if (ready == 0) {
                errno = EAGAIN;
                return -1;
            }
            if (consumeIfReady(reads)) onWake();
        }
    }

private:
    int fd_;
};
