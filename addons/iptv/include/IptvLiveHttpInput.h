#pragma once

#include <memory>
#include <string>

namespace vdrsuite::iptv {

// One private HTTP(S) input, feeding the existing live media consumer.
// HLS playlists and whole TS or fMP4 segments use the same libcurl transport.
// The URL is held by libcurl, never by FFmpeg or a public MediaSession.
class IptvLiveHttpInput final {
public:
    static std::unique_ptr<IptvLiveHttpInput> open(const std::string& locator,
        int maxWidth = 0, int maxHeight = 0, int preferredHeight = 0);
    ~IptvLiveHttpInput();
    IptvLiveHttpInput(const IptvLiveHttpInput&) = delete;
    IptvLiveHttpInput& operator=(const IptvLiveHttpInput&) = delete;

    // Transfer ownership of the sole reader to the existing socket probe.
    int takeReadFd();
    bool fragmentedMp4() const;
    // Stable non-secret terminal error; empty while input is usable.
    std::string failureReason() const;

private:
    struct State;
    explicit IptvLiveHttpInput(std::unique_ptr<State> state);
    std::unique_ptr<State> state_;
};

} // namespace vdrsuite::iptv
