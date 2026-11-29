#pragma once

#include <cerrno>
#include <cstdint>
#include <sys/eventfd.h>
#include <sys/select.h>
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

    int includeIn(fd_set& readSet, int maxDescriptor) const noexcept
    {
        if (!available()) return maxDescriptor;
        FD_SET(fd_, &readSet);
        return fd_ > maxDescriptor ? fd_ : maxDescriptor;
    }

    bool consumeIfReady(const fd_set& readSet) const noexcept
    {
        if (!available() || !FD_ISSET(fd_, &readSet)) return false;
        std::uint64_t pending = 0;
        ssize_t result;
        do {
            result = ::read(fd_, &pending, sizeof(pending));
        } while (result < 0 && errno == EINTR);
        return result == sizeof(pending);
    }

private:
    int fd_;
};
