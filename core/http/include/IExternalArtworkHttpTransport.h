#pragma once

#include <cstddef>
#include <string>

// Validators must be bounded and contain no control characters.
inline bool safeHttpValidator(const std::string& value)
{
    if (value.size() > 1024U) return false;
    for (unsigned char c : value) if (c < 32 || c >= 127) return false;
    return true;
}

inline bool safeHttpETag(const std::string& value)
{
    if (value.empty()) return true;
    if (!safeHttpValidator(value)) return false;
    const std::size_t start = value.compare(0, 2, "W/") == 0 ? 2 : 0;
    return value.size() >= start + 2 && value[start] == '"' && value.back() == '"' &&
        value.find('"', start + 1) == value.size() - 1 &&
        value.find(' ') == std::string::npos;
}

struct ExternalArtworkHttpRequest
{
    std::string url;
    std::string bearerToken;
    std::string accept;
    int connectTimeoutMs = 2000;
    int totalTimeoutMs = 8000;
    std::size_t maximumResponseBytes = 512U * 1024U;
    std::string ifNoneMatch{}, ifModifiedSince{};
};

struct ExternalArtworkHttpResponse
{
    bool attempted = false;
    bool transportError = false;
    long statusCode = 0;
    long retryAfterSeconds = 0;
    std::string contentType;
    std::string location;
    std::string body;
    std::string etag{}, lastModified{};
};

class IExternalArtworkHttpTransport
{
public:
    virtual ~IExternalArtworkHttpTransport() = default;

    virtual ExternalArtworkHttpResponse perform(
        const ExternalArtworkHttpRequest& request) = 0;
};
