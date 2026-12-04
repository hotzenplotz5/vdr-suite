#ifndef HTTP_SERVER_REQUEST_H
#define HTTP_SERVER_REQUEST_H

#include <map>
#include <string>

struct HttpServerRequest {
    std::string method;
    std::string path;
    std::map<std::string, std::string> headers;
    std::string body;
    // Set by the TCP listener from getpeername(), never parsed from HTTP headers.
    bool peerIsTrustedLan = false;
    // Kernel-derived direct non-loopback LAN peer, never an HTTP header.
    bool peerIsDirectPrivateLan = false;
    // Native listener opt-in only; never parsed from client headers.
    bool deferArtworkPreview = false;
    // Native listener opt-in for the already-authorized HEVC review body.
    bool deferMediaShrinkReview = false;
    // Set exclusively on the native AF_UNIX listener after SO_PEERCRED verification.
    // Never decoded from HTTP headers or the TCP peer address.
    bool localOsdPeer = false;
    // Native listener opt-in, not an HTTP header.
    bool deferLiveTimerRead = false;
    bool deferCacheRefresh = false;
};

#endif
