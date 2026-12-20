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
private:
    std::string directory_;
};
}
