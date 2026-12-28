#include "RestfulApiLiveChannelStateProvider.h"

#include "HttpRequest.h"
#include "HttpResponse.h"
#include "JsonStringDecoder.h"
#include "RestfulApiChannelMapper.h"

#include <algorithm>

#include <cctype>
#include <exception>

RestfulApiLiveChannelStateProvider::RestfulApiLiveChannelStateProvider(
    IHttpClient& httpClient)
    : httpClient_(httpClient)
{
}

namespace
{
std::size_t skipSpace(const std::string& json, std::size_t pos)
{
    while (pos < json.size() &&
           std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
    return pos;
}

std::size_t stringEnd(const std::string& json, std::size_t quote)
{
    for (std::size_t i = quote + 1; i < json.size(); ++i)
    {
        if (json[i] == '\\') ++i;
        else if (json[i] == '"') return i;
    }
    return std::string::npos;
}

std::string pathSegment(const std::string& value)
{
    const char* digits = "0123456789ABCDEF";
    std::string encoded;
    for (unsigned char c : value)
    {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' ||
            c == '.' || c == '~')
            encoded += static_cast<char>(c);
        else
        {
            encoded += '%';
            encoded += digits[c >> 4];
            encoded += digits[c & 15];
        }
    }
    return encoded;
}
}

std::string RestfulApiLiveChannelStateProvider::parseChannelId(
    const std::string& json)
{
    // RESTfulAPI /info.json has a top-level "channel" only for live
    // viewing. Nested device/event fields must never identify the live TV.
    const auto root = skipSpace(json, 0);
    if (root == json.size() || json[root] != '{') return "";
    int depth = 1;
    for (std::size_t i = root + 1; i < json.size() && depth > 0; ++i)
    {
        if (json[i] == '"')
        {
            const auto end = stringEnd(json, i);
            if (end == std::string::npos) return "";
            const auto colon = skipSpace(json, end + 1);
            if (depth == 1 && json.compare(i + 1, end - i - 1, "channel") == 0 &&
                colon < json.size() && json[colon] == ':')
            {
                const auto start = skipSpace(json, colon + 1);
                if (start == json.size() || json[start] != '"') return "";
                const auto last = stringEnd(json, start);
                if (last == std::string::npos) return "";
                return vdrsuite::decodeJsonStringEscapes(
                    json.substr(start + 1, last - start - 1));
            }
            i = end;
        }
        else if (json[i] == '{' || json[i] == '[') ++depth;
        else if (json[i] == '}' || json[i] == ']') --depth;
    }
    return "";
}

LiveChannelState RestfulApiLiveChannelStateProvider::getState() const
{
    LiveChannelState state;
    HttpRequest request;
    request.method = "GET";
    request.url = "/info.json";
    request.headers["Accept"] = "application/json";

    try
    {
        const HttpResponse response = httpClient_.execute(request);

        if (response.statusCode != 200)
        {
            state.message = "RESTfulAPI live channel source returned HTTP " +
                std::to_string(response.statusCode);
            return state;
        }

        state.channelId = parseChannelId(response.body);
        state.available = !state.channelId.empty();
        state.message = state.available
            ? "RESTfulAPI live channel available"
            : "RESTfulAPI info response contains no live channel";
        return state;
    }
    catch (const std::exception& error)
    {
        state.message = error.what();
        return state;
    }
    catch (...)
    {
        state.message = "RESTfulAPI live channel transport failed";
        return state;
    }
}

LiveChannelState RestfulApiLiveChannelStateProvider::getStateForSnapshot(
    const std::vector<VdrChannel>& channels) const
{
    auto state = getState();
    if (!state.available || std::any_of(channels.begin(), channels.end(),
        [&state](const VdrChannel& channel) { return channel.id == state.channelId; }))
        return state;

    // The native channel can be valid before the Suite inventory catches up.
    // RESTfulAPI supports the exact channel-ID lookup; never enumerate all
    // channels again or match a different channel by number or display name.
    HttpRequest request;
    request.method = "GET";
    request.url = "/channels/" + pathSegment(state.channelId) + ".json";
    request.headers["Accept"] = "application/json";
    try
    {
        const auto response = httpClient_.execute(request);
        if (response.statusCode == 200)
        {
            const auto details = RestfulApiChannelMapper::parseChannels(response.body);
            if (details.size() == 1 && details.front().id == state.channelId)
                state.nativeChannel = details.front();
        }
    }
    catch (...)
    {
        // Preserve the actual native ID even if its optional detail read
        // fails; projection may still find it in the latest owner snapshot.
    }
    return state;
}
