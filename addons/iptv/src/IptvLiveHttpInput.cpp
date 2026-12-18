#include "IptvLiveHttpInput.h"
#include "M3uHttpTransfer.h"

#include <curl/curl.h>
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <memory>
#include <limits>
#include <string_view>
#include <thread>
#include <utility>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace vdrsuite::iptv {
namespace {

enum class Result { pending, streaming, complete, httpFailed, hls, cancelled };

bool matchesPrefix(std::string_view value, std::string_view expected) {
    return expected.substr(0, std::min(value.size(), expected.size())) ==
        value.substr(0, std::min(value.size(), expected.size()));
}

} // namespace

struct IptvLiveHttpInput::State {
    int readFd = -1;
    int writeFd = -1;
    std::atomic<bool> cancelled{false};
    std::atomic<Result> result{Result::pending};
    std::thread transfer;
    CURL* handle = nullptr; // used only in transfer thread
    std::string prefix;
    bool initial = true;

    ~State() {
        cancelled = true;
        if (writeFd >= 0) ::shutdown(writeFd, SHUT_RDWR);
        if (transfer.joinable()) transfer.join();
        if (readFd >= 0) ::close(readFd);
        if (writeFd >= 0) ::close(writeFd);
    }

    bool sendBytes(const char* data, std::size_t count) {
        while (count && !cancelled.load()) {
            const auto sent = ::send(writeFd, data, count, MSG_NOSIGNAL | MSG_DONTWAIT);
            if (sent > 0) {
                data += sent;
                count -= static_cast<std::size_t>(sent);
            } else if (sent < 0 && errno == EINTR) {
                continue;
            } else if (sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
                pollfd fd{writeFd, POLLOUT, 0};
                const auto ready = ::poll(&fd, 1, 100);
                if (ready > 0 && (fd.revents & (POLLERR | POLLHUP | POLLNVAL))) return false;
                if (ready < 0 && errno != EINTR) return false;
            } else {
                return false;
            }
        }
        return count == 0;
    }

    static std::size_t receive(char* data, std::size_t size, std::size_t count,
                               void* opaque) noexcept {
        auto& self = *static_cast<State*>(opaque);
        if (self.cancelled.load() || (size && count > std::numeric_limits<std::size_t>::max() / size))
            return 0;
        const auto bytes = size * count;
        long status = 0;
        curl_easy_getinfo(self.handle, CURLINFO_RESPONSE_CODE, &status);
        // Ignore intermediate redirect bodies; never feed an HTTP error page.
        if (status >= 300 && status < 400) return bytes;
        if (status < 200 || status >= 300) return 0;
        try {
            if (self.initial) {
                // A channel URL can itself point to HLS. Do not pipe its
                // playlist to the TS demuxer or open unverified nested URLs.
                std::size_t taken = 0;
                constexpr std::string_view hls = "#EXTM3U";
                constexpr std::string_view withBom = "\xef\xbb\xbf#EXTM3U";
                while (taken < bytes && self.initial) {
                    self.prefix += data[taken++];
                    if (self.prefix == hls || self.prefix == withBom) {
                        self.result = Result::hls;
                        return 0;
                    }
                    if (!matchesPrefix(self.prefix, hls) &&
                        !matchesPrefix(self.prefix, withBom)) {
                        self.initial = false;
                        self.result = Result::streaming;
                        if (!self.sendBytes(self.prefix.data(), self.prefix.size())) return 0;
                        self.prefix.clear();
                    }
                }
                if (self.initial) return bytes;
                if (!self.sendBytes(data + taken, bytes - taken)) return 0;
            } else if (!self.sendBytes(data, bytes)) return 0;
        } catch (...) { return 0; }
        return bytes;
    }

    static int progress(void* opaque, curl_off_t, curl_off_t, curl_off_t, curl_off_t) noexcept {
        return static_cast<State*>(opaque)->cancelled.load() ? 1 : 0;
    }

    void run(const std::string& locator) noexcept {
        try {
            std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> curl(curl_easy_init(), curl_easy_cleanup);
            handle = curl.get();
            if (handle) {
                const auto set = [&](CURLoption option, auto value) {
                    return curl_easy_setopt(handle, option, value) == CURLE_OK;
                };
                // The playlist acquisition owner has the same HTTP(S), TLS
                // and redirect policy. Only the transfer lifetime differs.
                if (http_detail::configure(handle, locator) &&
                    set(CURLOPT_LOW_SPEED_LIMIT, 1L) && set(CURLOPT_LOW_SPEED_TIME, 5L) &&
                    set(CURLOPT_FAILONERROR, 1L) &&
                    set(CURLOPT_WRITEFUNCTION, receive) && set(CURLOPT_WRITEDATA, this) &&
                    set(CURLOPT_NOPROGRESS, 0L) &&
                    set(CURLOPT_XFERINFOFUNCTION, progress) && set(CURLOPT_XFERINFODATA, this)) {
                    const auto code = curl_easy_perform(handle);
                    if (code == CURLE_OK && result.load() == Result::streaming)
                        result = Result::complete;
                }
            }
        } catch (...) {}
        handle = nullptr;
        if (cancelled.load()) result = Result::cancelled;
        else if (result.load() != Result::complete && result.load() != Result::hls)
            result = Result::httpFailed;
        ::shutdown(writeFd, SHUT_WR);
    }
};

IptvLiveHttpInput::IptvLiveHttpInput(std::unique_ptr<State> state)
    : state_(std::move(state)) {}

IptvLiveHttpInput::~IptvLiveHttpInput() = default;

std::unique_ptr<IptvLiveHttpInput> IptvLiveHttpInput::open(const std::string& locator) {
    if (locator.empty() || locator.find('\0') != std::string::npos || !http_detail::initializeCurl()) return {};
    auto state = std::make_unique<State>();
    int sockets[2];
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets) != 0) return {};
    state->readFd = sockets[0];
    state->writeFd = sockets[1];
    try {
        state->transfer = std::thread([owner=state.get(), locator] { owner->run(locator); });
    } catch (...) { return {}; }
    return std::unique_ptr<IptvLiveHttpInput>(new IptvLiveHttpInput(std::move(state)));
}

int IptvLiveHttpInput::takeReadFd() {
    const auto fd = state_->readFd;
    state_->readFd = -1;
    return fd;
}

std::string IptvLiveHttpInput::failureReason() const {
    switch (state_->result.load()) {
    case Result::hls: return "iptv_hls_input_not_available";
    case Result::httpFailed: return "iptv_stream_http_failed";
    case Result::cancelled: return "iptv_stream_cancelled";
    default: return {};
    }
}

} // namespace vdrsuite::iptv
