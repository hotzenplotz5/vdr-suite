#ifndef HTTP_SERVER_RESPONSE_H
#define HTTP_SERVER_RESPONSE_H

#include <functional>
#include <future>
#include <map>
#include <memory>

class DeviceLiveEventSubscription;
class BrowserLiveEventSubscription;
#include <string>

struct HttpServerResponse {
    int statusCode = 200;
    std::map<std::string, std::string> headers;
    std::string body;

    // When non-empty the listener sends headers without Content-Length and
    // streams this already-authorized local FIFO/file until EOF or disconnect.
    // The path is never serialized into the HTTP response.
    std::string streamBodyPath;

    // Authenticated, backend-scoped incremental Device events. Never use a
    // media FIFO or a serialized credential URL for this response.
    std::shared_ptr<DeviceLiveEventSubscription> deviceEventSubscription;

    // One authorized browser SSE subscription, drained off the listener
    // thread with bounded backlog and a periodic reconnect for re-admission.
    std::shared_ptr<BrowserLiveEventSubscription> browserEventSubscription;

    // Optional post-auth, image-byte-only work run by the bounded image writer.
    // Never re-enters HTTP routing, authorization, SQLite or VDR state.
    std::function<void(HttpServerResponse&)> deferredArtworkPreview;

    // Exact actor/backend-authorized staged HEVC readback only. No router
    // re-entry or native mutation; complete the body before serialization.
    std::function<std::string()> deferredMediaShrinkReviewBody = {};

    // Private Agent command-ready SSE: separate capacity, same bounded writer.
    std::shared_ptr<BrowserLiveEventSubscription> agentCommandEventSubscription;

    // Already authorized live Timer read; completed by the backend worker.
    std::shared_future<std::string> deferredLiveTimerBody = {};
    // Serial-owner completion after provider-only EPG acquisition. False
    // means pending; cancellation performs no acquired-data publication.
    std::function<bool(HttpServerResponse&, bool)> deferredCacheRefresh = {};
    // Read-only native acquisition; no mutation ordering or outcome audit.
    std::function<bool(HttpServerResponse&, bool)> deferredProviderRead = {};
    // Already authorized, fixed-length media body. Existing stream writer
    // drains bounded chunks; empty ends delivery (including source loss).
    std::function<std::string()> streamBodyRead = {};
};

#endif
