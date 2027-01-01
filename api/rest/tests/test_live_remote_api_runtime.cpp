#include "BackendRegistry.h"
#include "LiveRemoteApiRuntime.h"
#include "MockHttpClient.h"
#include "RestfulApiLiveChannelStateProvider.h"
#include "SnapshotAccessService.h"
#include "SnapshotCache.h"

#include <cassert>
#include <iostream>

class LiveChannelHttpClient : public IHttpClient
{
public:
    std::string info = R"({"devices":[{"channel":"not-live"}],"channel":"C-2"})";
    std::string details = R"({"channels":[{"channel_id":"C-2","number":7,"name":"WDR HD"}]})";
    int detailsStatus = 200;
    mutable std::vector<std::string> urls;

    HttpResponse execute(const HttpRequest& request) const override
    {
        assert(request.method == "GET");
        urls.push_back(request.url);
        HttpResponse result;
        if (request.url == "/info.json")
        {
            result.statusCode = 200;
            result.body = info;
        }
        else
        {
            assert(request.url == "/channels/C-2.json");
            result.statusCode = detailsStatus;
            result.body = details;
        }
        return result;
    }
};

int main()
{
    BackendNode node;
    node.backendId = "default";
    node.backendName = "Default";
    node.accessMode = "read-write";
    node.enabled = true;
    node.capabilities.remoteControl = true;
    node.capabilities.liveOverlayRead = true;

    BackendRegistry registry;
    registry.addBackend(node);
    BackendRegistryService registryService(registry);

    VdrSnapshot snapshot;
    snapshot.backendId = "default";
    VdrChannel channel;
    channel.id = "C-1";
    channel.number = 1;
    channel.name = "Das Erste HD";
    snapshot.channels.push_back(channel);

    SnapshotCache cache;
    SnapshotCacheService cacheService(cache);
    cacheService.updateSnapshotForBackend("default", snapshot);
    SnapshotAccessService accessService(cacheService);
    VdrSnapshotReadService readService(accessService);

    MockHttpClient httpClient;
    HttpResponse response;
    response.statusCode = 200;
    response.body = "{\"channel\":\"C-1\"}";
    httpClient.setResponse(response);

    int published = 0;
    LiveRemoteApiRuntime& runtime = LiveRemoteApiRuntime::instance();
    runtime.configure(
        registryService,
        readService,
        cacheService,
        [&published](const std::string& backendId)
        {
            assert(backendId == "default");
            ++published;
        });
    runtime.registerRestfulApiBackend("default", httpClient);

    ApiResponse apiResponse;
    bool handled = runtime.tryHandlePost(
        "/api/vdr/remote/actions",
        "{\"backendId\":\"default\",\"operationId\":\"route-1\",\"action\":\"ok\"}",
        apiResponse);
    assert(handled);
    assert(apiResponse.statusCode == 200);
    assert(httpClient.lastRequest().url == "/remote/ok");
    assert(published == 1);
    std::vector<std::string> pipOptions;
    int pipCode=900;
    runtime.registerRestfulApiBackend("default", httpClient, [&](const std::string& option){
        pipOptions.push_back(option);
        return RestfulApiRemoteActionExecutor::PipReply{true,pipCode,
            pipCode==900 ? "Picture in picture: off" : "No free device"};
    });
    const auto remote = [&](const std::string& action, const std::string& channel = "") {
        assert(runtime.tryHandlePost("/api/vdr/remote/actions",
            "{\"backendId\":\"default\",\"operationId\":\"pip-1\",\"action\":\""+action+
            "\",\"channelId\":\""+channel+"\"}",apiResponse));
        return apiResponse.statusCode;
    };
    assert(remote("pipStatus")==200 && pipOptions.back().empty());
    assert(apiResponse.body.find("Picture in picture: off")!=std::string::npos);
    assert(published==1); // status read must not publish a mutation/SSE loop
    for (const auto& action : std::vector<std::pair<std::string,std::string>>{
        {"pipOn","on"},{"pipOff","off"},{"pipNext","up"},{"pipPrevious","down"},
        {"pipCorner","corner"},{"pipSwap","swap"},{"pipShow","show"}}) {
        assert(remote(action.first)==200 && pipOptions.back()==action.second);
    }
    assert(remote("pipChannel","C-1-2-3")==200 && pipOptions.back()=="C-1-2-3");
    const auto before=pipOptions.size();
    assert(remote("pipChannel","swap")==400 && pipOptions.size()==before);
    pipCode=550;
    assert(remote("pipNext")==422 && apiResponse.body.find("No free device")!=std::string::npos);
    runtime.registerRestfulApiBackend("default",httpClient);
    assert(remote("pipStatus")==503);
    assert(httpClient.lastRequest().url=="/remote/ok");
    std::cout << "REMOTE_PIP_ROUTE=PASS" << std::endl;


    response.statusCode = 200;
    response.body = "{\"channel\":\"C-1\"}";
    httpClient.setResponse(response);
    handled = runtime.tryHandleGet(
        "/api/vdr/live/overlay?backend=default",
        apiResponse);
    assert(handled);
    assert(apiResponse.statusCode == 200);
    assert(apiResponse.body.find("\"backendId\":\"default\"") != std::string::npos);
    assert(apiResponse.body.find("\"id\":\"C-1\"") != std::string::npos);

    std::function<void()> acquisition;
    CacheRefreshScheduler schedule = [&](const std::string& id, std::function<void()> work) {
        assert(id == "default");
        acquisition = std::move(work);
        return true;
    };
    DeferredProviderRead deferred;
    assert(runtime.tryHandleGet("/api/vdr/live/overlay?backend=default",
        apiResponse, schedule, &deferred));
    assert(deferred && acquisition && !deferred(false));
    acquisition();
    const auto completed = deferred(false);
    assert(completed && completed->statusCode == 200);
    assert(completed->body.find("\"id\":\"C-1\"") != std::string::npos);

    assert(runtime.tryHandleGet("/api/vdr/live/overlay?backend=default",
        apiResponse, schedule, &deferred));
    acquisition();
    auto capabilities = node.capabilities;
    capabilities.liveOverlayRead = false;
    assert(registryService.updateBackendCapabilities("default", capabilities));
    const auto changed = deferred(false);
    assert(changed && changed->statusCode == 409);
    assert(changed->body.find("\"id\":\"C-1\"") == std::string::npos);
    assert(registryService.updateBackendCapabilities("default", node.capabilities));
    std::cout << "LIVE_OVERLAY_DEFERRED_PROVIDER_OWNER_PROJECTION=PASS" << std::endl;

    // The native ID may be ahead of the Suite channel inventory.
    LiveChannelHttpClient liveHttp;
    runtime.registerRestfulApiBackend("default", liveHttp);
    assert(runtime.tryHandleGet("/api/vdr/live/overlay?backend=default", apiResponse));
    assert(apiResponse.statusCode == 200);
    assert(apiResponse.body.find("\"id\":\"C-2\"") != std::string::npos);
    assert(apiResponse.body.find("WDR HD") != std::string::npos);
    assert((liveHttp.urls == std::vector<std::string>{"/info.json", "/channels/C-2.json"}));
    assert(!readService.getChannelForBackend("default", "C-2"));

    // The same lookup runs in the deferred provider worker. Neither HTTP
    // request runs while the serial owner is preparing the projection.
    liveHttp.urls.clear();
    assert(runtime.tryHandleGet("/api/vdr/live/overlay?backend=default",
        apiResponse, schedule, &deferred));
    assert(liveHttp.urls.empty());
    acquisition();
    const auto nativeCompleted = deferred(false);
    assert(nativeCompleted && nativeCompleted->body.find("WDR HD") != std::string::npos);
    assert(liveHttp.urls.size() == 2);

    // Normal channel switches continue to use a single info request.
    liveHttp.urls.clear();
    liveHttp.info = R"({"channel":"C-1"})";
    assert(runtime.tryHandleGet("/api/vdr/live/overlay?backend=default", apiResponse));
    assert(apiResponse.body.find("Das Erste HD") != std::string::npos);
    assert((liveHttp.urls == std::vector<std::string>{"/info.json"}));

    // A replay/nested channel is not a live-channel observation.
    liveHttp.urls.clear();
    liveHttp.info = R"({"video":{"channel":"C-1"},"devices":[{"channel":"C-2"}]})";
    assert(runtime.tryHandleGet("/api/vdr/live/overlay?backend=default", apiResponse));
    assert(apiResponse.body.find("contains no live channel") != std::string::npos);
    assert((liveHttp.urls == std::vector<std::string>{"/info.json"}));

    // A wrong detail ID or an unavailable detail must never invent a channel.
    liveHttp.info = R"({"channel":"C-2"})";
    liveHttp.details = R"({"channels":[{"channel_id":"C-1","number":7,"name":"Wrong channel"}]})";
    assert(runtime.tryHandleGet("/api/vdr/live/overlay?backend=default", apiResponse));
    assert(apiResponse.body.find("live channel is not present") != std::string::npos);
    assert(apiResponse.body.find("Wrong channel") == std::string::npos);
    liveHttp.detailsStatus = 403;
    assert(runtime.tryHandleGet("/api/vdr/live/overlay?backend=default", apiResponse));
    assert(apiResponse.body.find("live channel is not present") != std::string::npos);
    assert(RestfulApiLiveChannelStateProvider::parseChannelId(
        R"({"title":"escaped \"channel\" text","channel":42})").empty());

    handled = runtime.tryHandleGet("/api/vdr/channels", apiResponse);
    assert(!handled);
    return 0;
}
