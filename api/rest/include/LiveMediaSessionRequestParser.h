#pragma once

#include "MediaCapabilities.h"

#include <string>

struct LiveMediaSessionRequest
{
    bool valid = false;
    std::string reasonCode;
    std::string backendId;
    std::string channelId;
    std::string replacesSessionId;
    ClientMediaCapabilities capabilities;
    int preferredHlsHeight = 0;
};

class LiveMediaSessionRequestParser
{
public:
    LiveMediaSessionRequest parse(const std::string& body) const;
    static bool requestsLiveChannel(const std::string& body);
};
