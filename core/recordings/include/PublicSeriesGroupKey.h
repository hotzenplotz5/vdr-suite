#pragma once

#include <openssl/sha.h>

#include <array>
#include <string>
#include <vector>

// One presentation key for cached Series members and persisted Web cover
// settings. The legacy key remains the settings owner's storage identity.
namespace PublicSeriesGroupKey
{
inline std::string fromLegacy(
    const std::string& backendId, const std::string& legacyKey)
{
    if (backendId.empty() || legacyKey.empty()) return {};
    const std::string input = "recording-series-group/1|" + backendId +
        std::string(1, '\0') + legacyKey;
    std::array<unsigned char, SHA256_DIGEST_LENGTH> digest{};
    if (!SHA256(reinterpret_cast<const unsigned char*>(input.data()),
                input.size(), digest.data())) return {};
    constexpr char hex[] = "0123456789abcdef";
    std::string out = "sg1_";
    for (std::size_t i = 0; i < 16U; ++i)
    {
        const auto byte = digest[i];
        out += hex[byte >> 4U];
        out += hex[byte & 15U];
    }
    return out;
}

// A separate opaque presentation namespace for a persisted native movie
// collection. Provider and backend scope prevent same-name/ID collisions.
inline std::string movieCollection(const std::string& backendId,
    const std::string& provider, long long collectionId)
{
    if (provider.empty() || collectionId <= 0) return {};
    const auto key = fromLegacy(backendId, "movie-collection:" + provider + ":" +
        std::to_string(collectionId));
    return key.empty() ? std::string{} : "mc1_" + key.substr(4);
}

// Web settings index both the stored key and its public alias. A cover
// created by the public-backed Web Series rail can already use an sg1_ key.
inline std::vector<std::string> coverKeys(
    const std::string& backendId, const std::string& storedKey)
{
    std::vector<std::string> keys;
    if (storedKey.size() == 36U && storedKey.rfind("sg1_", 0U) == 0U &&
        storedKey.find_first_not_of("0123456789abcdef", 4U) == std::string::npos)
        keys.push_back(storedKey);
    const auto alias = fromLegacy(backendId, storedKey);
    if (!alias.empty() && (keys.empty() || keys.front() != alias))
        keys.push_back(alias);
    return keys;
}
}
