#pragma once

#include <array>
#include <cstddef>
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace vdrsuite::iptv {

// One private HTTP(S) input, feeding the existing live media consumer.
// HLS playlists and whole TS or fMP4 segments use the same libcurl transport.
// The URL is held by libcurl, never by FFmpeg or a public MediaSession.
// Source-declared finite playlist metadata, not a measured presentation
// duration or a promise of arbitrary seek. It contains no provider URLs.
using IptvVodManifestFingerprint = std::array<unsigned char,32>;

struct IptvFiniteVodInfo {
    std::uint64_t firstMediaSequence = 0;
    std::size_t segmentCount = 0;
    bool fragmentedMp4 = false;
    bool independentSegments = false;
    std::uint64_t selectedMediaSequence = 0;
    std::uint64_t selectedStartMicroseconds = 0;
    // Internal comparison only. Never publish this in the playback contract.
    std::optional<IptvVodManifestFingerprint> manifestFingerprint;
    std::optional<std::uint64_t> declaredDurationMicroseconds;
};

class IptvLiveHttpInput final {
public:
    static std::unique_ptr<IptvLiveHttpInput> open(const std::string& locator,
        int maxWidth = 0, int maxHeight = 0, int preferredHeight = 0);
    // Same private transport and parser, but only a complete finite HLS
    // media playlist, from its first segment. Never follows a live window.
    static std::unique_ptr<IptvLiveHttpInput> openFiniteVod(const std::string& locator,
        int maxWidth = 0, int maxHeight = 0, int preferredHeight = 0);
    // A replacement acquisition may select an independent segment before
    // the requested time, only from the same exact selected finite manifest.
    static std::unique_ptr<IptvLiveHttpInput> openFiniteVodAt(const std::string& locator,
        const IptvVodManifestFingerprint& expectedManifest,std::uint64_t targetMicroseconds,
        int maxWidth = 0,int maxHeight = 0,int preferredHeight = 0);
    std::optional<IptvFiniteVodInfo> finiteVodInfo() const;
    // Completion of the requested suffix is not completion from film start.
    bool finiteVodSelectionComplete() const;
    bool finiteVodComplete() const;
    bool recentlyRead(std::chrono::steady_clock::duration interval) const;
    ~IptvLiveHttpInput();
    IptvLiveHttpInput(const IptvLiveHttpInput&) = delete;
    IptvLiveHttpInput& operator=(const IptvLiveHttpInput&) = delete;

    // Transfer ownership of the sole reader to the existing socket probe.
    int takeReadFd();
    bool fragmentedMp4() const;
    // Stable non-secret terminal error; empty while input is usable.
    std::string failureReason() const;

private:
    struct Seek { IptvVodManifestFingerprint manifest; std::uint64_t target; };
    static std::unique_ptr<IptvLiveHttpInput> openMode(const std::string& locator,
        int maxWidth, int maxHeight, int preferredHeight, bool finiteVod,std::optional<Seek> seek=std::nullopt);
    struct State;
    explicit IptvLiveHttpInput(std::unique_ptr<State> state);
    std::unique_ptr<State> state_;
};

} // namespace vdrsuite::iptv
