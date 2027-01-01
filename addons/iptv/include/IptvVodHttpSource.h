// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../../../core/media/include/MediaFileSourceRegistry.h"

namespace vdrsuite::iptv {
// Finite HTTP video adapter for the existing MediaSession byte gateway.
// Construct only from the authorized private VOD locator, never request URLs.
// No media URL, cookie, origin header or provider credential is public.
class IptvVodHttpSource final : public MediaByteSource {
public:
    static std::shared_ptr<IptvVodHttpSource> open(const std::string& locator,Clock::time_point deadline);
    std::uint64_t size() const override {return size_;}
    const std::string& contentType() const override {return type_;}
    bool available() const override {return !revoked_.load()&&Clock::now()<deadline_;}
    void revoke() override {revoked_.store(true);}
    bool recentlyRead(Clock::duration interval) const override;
    // Private worker metadata acquisition; never renews playback activity.
    std::string readProbePrefix() const;
    Reader openReader(std::uint64_t offset,std::uint64_t count) const override;
private:
    IptvVodHttpSource(std::string locator,std::uint64_t size,std::string validator,std::string type,Clock::time_point deadline)
        :locator_(std::move(locator)),size_(size),validator_(std::move(validator)),deadline_(deadline),type_(std::move(type)){}
    const std::string locator_;
    const std::uint64_t size_;
    const std::string validator_;
    const Clock::time_point deadline_;
    const std::string type_;
    std::atomic<bool> revoked_{false};
    mutable std::atomic<Clock::duration::rep> lastRead_{0};
};
}
