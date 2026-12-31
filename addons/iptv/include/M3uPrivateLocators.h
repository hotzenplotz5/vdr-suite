#pragma once
#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace vdrsuite::iptv {
struct PrivateLocator {
    std::string url, hint;
};
// The owner supplies a pre-existing, service-owned 0700 directory. File names
// are derived only from opaque source/generation IDs; never from provider data.
class M3uPrivateLocators final {
public:
    explicit M3uPrivateLocators(std::string directory) : directory_(std::move(directory)) {}
    void retire(const std::string& source,const std::string& generation) const;
    bool prepare(const std::string& source, const std::string& generation,
                 const std::vector<PrivateLocator>& entries) const;
    std::optional<PrivateLocator> read(const std::string& source, const std::string& generation,
                                      std::size_t position) const;
    std::optional<std::vector<PrivateLocator>> readAll(const std::string& source,
                                                       const std::string& generation) const;
    // VOD generations use the same immutable private file format with a
    // separate suffix. The hint field holds the exact opaque VOD ID.
    // Sorted IDs allow bounded binary lookup without loading the playlist.
    bool prepareVod(const std::string& source,const std::string& generation,
        std::vector<PrivateLocator> entries) const;
    std::optional<std::string> readVod(const std::string& source,const std::string& generation,
        const std::string& vodId) const;
    void retireVod(const std::string& source,const std::string& generation) const;
private:
    bool prepareFile(const std::string& name,const std::vector<PrivateLocator>& entries) const;
    void retireFile(const std::string& name) const;
    std::string directory_;
};
}
