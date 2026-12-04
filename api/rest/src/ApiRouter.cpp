#include <algorithm>
#include <charconv>
#include <map>
#include "ApiRouter.h"

#include "BackendRegistryController.h"
#include "CapabilityController.h"
#include "EpgCacheController.h"
#include "EpgController.h"
#include "EpgSearchNativeFuzzyStaleProbeAdministrationController.h"
#include "EpgSearchNativeFuzzyOperatorRefreshController.h"
#include "ISearchTimerCommandExecutor.h"
#include "JobsController.h"
#include "LiveTransportController.h"
#include "MetadataController.h"
#include "PersonController.h"
#include "Person.h"
#include "RecordingsController.h"
#include "RecordingActionExecutionController.h"
#include "RecordingActionPreviewController.h"
#include "RecordingActionValidationController.h"
#include "RecordingActionValidationRequestParser.h"
#include "RecordingActionValidationResult.h"
#include "RecordingActionValidationResultJsonSerializer.h"
#include "RecordingActionExecutionController.h"
#include "PublicRecordingActionProviderPreflight.h"
#include "PublicProblemDetails.h"
#include "PublicResourcePreconditions.h"
#include "RecordingPersonSearchController.h"
#include "RestQueryParameters.h"
#include "RestfulApiRecordingActionBackendConfig.h"
#include "RuntimeDiagnosticsController.h"
#include "SearchTimerController.h"
#include "SearchTimerDiscoveryController.h"
#include "SearchTimerAutomationPreviewController.h"
#include "SearchTimerPreviewEpgCacheRefreshController.h"
#include "SearchTimerResult.h"
#include "SnapshotChangeFeedController.h"
#include "VdrController.h"
#include "VdrChannelMoveController.h"
#include "OsdJsonCursor.h"
#include <limits>
#include "VdrEventQuery.h"
#include "VdrRecordingQueryController.h"
#include "VdrRecordingFolderController.h"
#include "VdrSnapshotReadService.h"
#include "VdrTimerActionController.h"
#include "VdrTimerActionExecutorAdapterRegistry.h"

#include <string>
#include <vector>

namespace {

std::string requestPath(const std::string& requestTarget)
{
    const std::size_t queryStart = requestTarget.find('?');

    if (queryStart == std::string::npos)
    {
        return requestTarget;
    }

    return requestTarget.substr(0, queryStart);
}

std::string requestQueryString(const std::string& requestTarget)
{
    const std::size_t queryStart = requestTarget.find('?');

    if (queryStart == std::string::npos)
    {
        return "";
    }

    return requestTarget.substr(queryStart + 1);
}

std::string normalizeBackendId(const std::string& backendId)
{
    if (backendId.empty())
    {
        return "default";
    }

    return backendId;
}

bool isTruthy(const std::string& value)
{
    return value == "true" ||
        value == "1" ||
        value == "yes";
}

bool queryBoolOrDefault(
    const RestQueryParameters& queryParameters,
    const std::string& key,
    bool defaultValue)
{
    if (!queryParameters.has(key))
    {
        return defaultValue;
    }

    return isTruthy(queryParameters.get(key));
}

ApiResponse makeEpgUnavailableResponse()
{
    ApiResponse response;

    response.statusCode = 503;
    response.contentType = "application/json";
    response.body = "{\"error\":\"epg backend unavailable\"}";

    return response;
}

ApiResponse makeEpgCacheUnavailableResponse()
{
    ApiResponse response;

    response.statusCode = 503;
    response.contentType = "application/json";
    response.body = "{\"error\":\"epg cache unavailable\"}";

    return response;
}

ApiResponse makePersonUnavailableResponse()
{
    ApiResponse response;

    response.statusCode = 503;
    response.contentType = "application/json";
    response.body = "{\"error\":\"person search unavailable\"}";

    return response;
}

ApiResponse makeRecordingPersonSearchUnavailableResponse()
{
    ApiResponse response;

    response.statusCode = 503;
    response.contentType = "application/json";
    response.body = "{\"error\":\"recording person search unavailable\"}";

    return response;
}

ApiResponse makeSearchTimerUnavailableResponse()
{
    ApiResponse response;

    response.statusCode = 503;
    response.contentType = "application/json";
    response.body = "{\"error\":\"searchtimer backend unavailable\"}";

    return response;
}

ApiResponse makeSearchTimerDiscoveryUnavailableResponse()
{
    ApiResponse response;

    response.statusCode = 503;
    response.contentType = "application/json";
    response.body = "{\"error\":\"searchtimer discovery unavailable\"}";

    return response;
}

ApiResponse makeSearchTimerAutomationPreviewUnavailableResponse()
{
    ApiResponse response;

    response.statusCode = 503;
    response.contentType = "application/json";
    response.body = "{\"error\":\"searchtimer automation preview unavailable\"}";

    return response;
}

ApiResponse makeSearchTimerPreviewEpgCacheRefreshUnavailableResponse()
{
    ApiResponse response;

    response.statusCode = 503;
    response.contentType = "application/json";
    response.body = "{\"error\":\"searchtimer preview epg cache refresh unavailable\"}";

    return response;
}

ApiResponse makeNativeFuzzyStaleProbeAdministrationUnavailableResponse()
{
    ApiResponse response;

    response.statusCode = 503;
    response.contentType = "application/json";
    response.body =
        "{\"error\":\"native fuzzy stale probe administration unavailable\"}";

    return response;
}

ApiResponse makeNativeFuzzyOperatorRefreshUnavailableResponse()
{
    ApiResponse response;

    response.statusCode = 503;
    response.contentType = "application/json";
    response.body =
        "{\"error\":\"native fuzzy operator refresh unavailable\"}";

    return response;
}

ApiResponse makeFrontendShellResponse()
{
    ApiResponse response;

    response.statusCode = 200;
    response.contentType = "text/html; charset=utf-8";
    response.body = R"FRONTEND(<!doctype html>
<html lang="de">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>VDR-Suite Frontend</title>
  <style>
    body { margin: 0; font-family: system-ui, sans-serif; background: #111827; color: #f9fafb; }
    header { padding: 1rem; background: #020617; border-bottom: 1px solid #334155; }
    main { padding: 1rem; }
    pre { white-space: pre-wrap; padding: 1rem; background: #1e293b; border-radius: 0.75rem; }
    .error { color: #fecaca; }
  </style>
</head>
<body>
  <header><h1>VDR-Suite Frontend</h1></header>
  <main>
    <p id="status">Lade Backend-Auswahl...</p>
    <pre id="backends"></pre>
  </main>
  <script>
    const statusElement = document.getElementById('status');
    const backendsElement = document.getElementById('backends');
    fetch('/api/backends')
      .then(response => {
        if (!response.ok) {
          throw new Error('HTTP ' + response.status);
        }
        return response.json();
      })
      .then(data => {
        const backends = Array.isArray(data.backends) ? data.backends : [];
        statusElement.textContent = backends.length + ' Backend(s) gefunden';
        backendsElement.textContent = JSON.stringify(data, null, 2);
      })
      .catch(error => {
        statusElement.className = 'error';
        statusElement.textContent = 'Backend-Auswahl konnte nicht geladen werden: ' + error.message;
      });
  </script>
</body>
</html>)FRONTEND";

    return response;
}

static bool parseBackendSnapshotRoute(
    const std::string& path,
    std::string& backendId,
    std::string& endpoint)
{
    const std::string prefix = "/api/backends/";
    if (path.rfind(prefix, 0) != 0)
    {
        return false;
    }

    const std::string remainder =
        path.substr(prefix.size());

    const std::size_t separator =
        remainder.find('/');

    if (separator == std::string::npos)
    {
        return false;
    }

    backendId = remainder.substr(0, separator);
    endpoint = remainder.substr(separator + 1);

    return !backendId.empty() && !endpoint.empty();
}

}


std::shared_ptr<BrowserLiveEventSubscription>
ApiRouter::subscribeBrowserLive(const std::string& lastEventId) const
{
    return liveTransportController_.subscribeBrowser(lastEventId);
}

ApiRouter::ApiRouter(
    DashboardController& dashboardController,
    JobsController& jobsController,
    RecordingsController& recordingsController,
    MetadataController& metadataController,
    VdrController& vdrController,
    VdrRecordingQueryController& vdrRecordingQueryController,
    VdrSnapshotReadService& vdrSnapshotReadService,
    EpgController* epgController,
    PersonController* personController,
    RecordingPersonSearchController* recordingPersonSearchController,
    BackendRegistryController& backendRegistryController,
    CapabilityController& capabilityController,
    RecordingActionValidationController& recordingActionValidationController,
    RecordingActionExecutionController& recordingActionExecutionController,
    RecordingActionPreviewController& recordingActionPreviewController,
    VdrTimerActionController& vdrTimerActionController,
    VdrTimerActionExecutorAdapterRegistry& vdrTimerActionExecutorAdapterRegistry,
    RuntimeDiagnosticsController& runtimeDiagnosticsController,
    SnapshotChangeFeedController& snapshotChangeFeedController,
    SearchTimerController* searchTimerController,
    LiveTransportController& liveTransportController,
    ISearchTimerCommandExecutor* searchTimerCommandExecutor,
    EpgSearchNativeFuzzyStaleProbeAdministrationController* nativeFuzzyStaleProbeAdministrationController,
    EpgSearchNativeFuzzyOperatorRefreshController* nativeFuzzyOperatorRefreshController,
    SearchTimerDiscoveryController* searchTimerDiscoveryController,
    SearchTimerAutomationPreviewController* searchTimerAutomationPreviewController,
    SearchTimerPreviewEpgCacheRefreshController* searchTimerPreviewEpgCacheRefreshController,
    IEpgCacheController* epgCacheController,
    VdrChannelMoveController* vdrChannelMoveController,
    VdrRecordingFolderController* vdrRecordingFolderController)
    : dashboardController_(dashboardController),
      jobsController_(jobsController),
      recordingsController_(recordingsController),
      metadataController_(metadataController),
      vdrController_(vdrController),
      vdrRecordingQueryController_(vdrRecordingQueryController),
      vdrSnapshotReadService_(vdrSnapshotReadService),
      epgController_(epgController),
      personController_(personController),
      recordingPersonSearchController_(recordingPersonSearchController),
      backendRegistryController_(backendRegistryController),
      capabilityController_(capabilityController),
      recordingActionValidationController_(recordingActionValidationController),
      recordingActionExecutionController_(recordingActionExecutionController),
      recordingActionPreviewController_(recordingActionPreviewController),
      vdrTimerActionController_(vdrTimerActionController),
      vdrTimerActionExecutorAdapterRegistry_(vdrTimerActionExecutorAdapterRegistry),
      runtimeDiagnosticsController_(runtimeDiagnosticsController),
      snapshotChangeFeedController_(snapshotChangeFeedController),
      searchTimerController_(searchTimerController),
      searchTimerDiscoveryController_(searchTimerDiscoveryController),
      searchTimerAutomationPreviewController_(searchTimerAutomationPreviewController),
      searchTimerPreviewEpgCacheRefreshController_(
          searchTimerPreviewEpgCacheRefreshController),
      epgCacheController_(epgCacheController),
      liveTransportController_(liveTransportController),
      searchTimerCommandExecutor_(searchTimerCommandExecutor),
      nativeFuzzyStaleProbeAdministrationController_(
          nativeFuzzyStaleProbeAdministrationController),
      nativeFuzzyOperatorRefreshController_(nativeFuzzyOperatorRefreshController),
      vdrChannelMoveController_(vdrChannelMoveController),
      vdrRecordingFolderController_(vdrRecordingFolderController)
{
}




bool ApiRouter::isBrowserEventStreamTarget(const std::string& requestTarget)
{
    return requestPath(requestTarget) == "/api/v1/browser/events";
}

ApiResponse ApiRouter::handleBrowserEventStream(
    const std::string& requestTarget, const std::string& actorRef,
    const std::string& lastEventId, const std::string& requestId,
    const std::string& correlationId, const std::string& method)
{
    const std::string path = requestPath(requestTarget);
    const auto problem = [&](int status, const char* code, const char* detail) {
        PublicProblemDetails issue;
        issue.statusCode = status;
        issue.code = code;
        issue.detail = detail;
        issue.instance = path;
        issue.requestId = requestId;
        issue.correlationId = correlationId;
        ApiResponse response;
        response.statusCode = status;
        response.contentType = PublicProblemDetails::contentType();
        response.headers["Cache-Control"] = "no-store";
        response.body = issue.serialize();
        return response;
    };
    if (method != "GET")
    {
        auto response = problem(405, "method_not_allowed", "Browser event stream supports GET only.");
        response.headers["Allow"] = "GET";
        return response;
    }
    if (actorRef.empty())
        return problem(401, "authentication_required", "An authenticated actor is required.");

    // Same replay and streaming owner as the retained first-party route.
    return liveTransportController_.getStream(lastEventId);
}

bool ApiRouter::isBrowserBackendSelectorTarget(const std::string& requestTarget)
{
    return requestPath(requestTarget) == "/api/v1/browser/backends";
}

ApiResponse ApiRouter::handleBrowserBackendSelector(
    const std::string& requestTarget, const std::string& actorRef,
    const std::string& requestId, const std::string& correlationId,
    const std::string& method)
{
    const std::string path = requestPath(requestTarget);
    const auto problem = [&](int status, const char* code, const char* detail) {
        PublicProblemDetails issue;
        issue.statusCode = status;
        issue.code = code;
        issue.detail = detail;
        issue.instance = path;
        issue.requestId = requestId;
        issue.correlationId = correlationId;
        ApiResponse response;
        response.statusCode = status;
        response.contentType = PublicProblemDetails::contentType();
        response.headers["Cache-Control"] = "no-store";
        response.body = issue.serialize();
        return response;
    };
    if (method != "GET")
    {
        auto response = problem(405, "method_not_allowed", "Backend selector supports GET only.");
        response.headers["Allow"] = "GET";
        return response;
    }
    if (actorRef.empty())
        return problem(401, "authentication_required", "An authenticated actor is required.");

    // Preserve the existing first-party registry projection and order.
    auto response = backendRegistryController_.getBackends();
    response.headers["Cache-Control"] = "no-store";
    return response;
}

bool ApiRouter::isBrowserEpgCacheTarget(const std::string& requestTarget)
{
    const auto path = requestPath(requestTarget);
    return path == "/api/v1/browser/epg/now-next" ||
           path == "/api/v1/browser/epg/now-next-artwork" ||
           path == "/api/v1/browser/epg/window" ||
           path == "/api/v1/browser/epg/channel-window" ||
           path == "/api/v1/browser/epg/metadata";
}

ApiResponse ApiRouter::handleBrowserEpgCacheRead(
    const std::string& requestTarget, const std::string& actorRef,
    const std::string& requestId, const std::string& correlationId,
    const std::string& method)
{
    const auto path = requestPath(requestTarget);
    if (method != "GET" || actorRef.empty())
    {
        PublicProblemDetails issue;
        issue.statusCode = method != "GET" ? 405 : 401;
        issue.code = method != "GET" ? "method_not_allowed" : "authentication_required";
        issue.detail = method != "GET" ? "Browser EPG cache reads support GET only." :
            "An authenticated actor is required.";
        issue.instance = path;
        issue.requestId = requestId;
        issue.correlationId = correlationId;
        ApiResponse response;
        response.statusCode = issue.statusCode;
        response.contentType = PublicProblemDetails::contentType();
        response.headers["Cache-Control"] = "no-store";
        if (method != "GET") response.headers["Allow"] = "GET";
        response.body = issue.serialize();
        return response;
    }
    // Same query parser and cache owner; no additional provider or channel reads.
    const std::string legacy =
        path == "/api/v1/browser/epg/metadata" ? "/api/epg/cache/metadata" :
        path == "/api/v1/browser/epg/window" ? "/api/epg/cache/window" :
        path == "/api/v1/browser/epg/channel-window" ? "/api/epg/channel-window" :
        path == "/api/v1/browser/epg/now-next-artwork" ? "/api/epg/cache/now-next-artwork" :
        "/api/epg/cache/now-next";
    auto response = handleGet(legacy + requestTarget.substr(path.size()));
    response.headers["Cache-Control"] = "no-store";
    return response;
}

bool ApiRouter::isPublicBackendSnapshotTarget(const std::string& requestTarget)
{
    const std::string path = requestPath(requestTarget);
    const std::string prefix = "/api/v1/backends/", suffix = "/snapshot";
    return path.size() > prefix.size() + suffix.size() &&
        path.compare(0, prefix.size(), prefix) == 0 &&
        path.compare(path.size() - suffix.size(), suffix.size(), suffix) == 0 &&
        path.find('/', prefix.size()) == path.size() - suffix.size();
}

ApiResponse ApiRouter::handlePublicBackendSnapshot(
    const std::string& requestTarget, const std::string& actorRef,
    const std::vector<std::string>& authorizedBackendIds,
    const std::string& requestId, const std::string& correlationId,
    const std::string& method)
{
    const std::string path = requestPath(requestTarget);
    const std::string prefix = "/api/v1/backends/", suffix = "/snapshot";
    const std::string backendId = path.substr(prefix.size(),
        path.size() - prefix.size() - suffix.size());
    const auto problem = [&](int status, const char* code, const char* detail) {
        PublicProblemDetails issue;
        issue.statusCode = status;
        issue.code = code;
        issue.detail = detail;
        issue.instance = path;
        issue.requestId = requestId;
        issue.correlationId = correlationId;
        ApiResponse response;
        response.statusCode = status;
        response.contentType = PublicProblemDetails::contentType();
        response.headers["Cache-Control"] = "no-store";
        response.body = issue.serialize();
        return response;
    };
    if (method != "GET")
    {
        auto response = problem(405, "method_not_allowed", "Snapshot supports GET only.");
        response.headers["Allow"] = "GET";
        return response;
    }
    if (actorRef.empty())
        return problem(401, "authentication_required", "An authenticated actor is required.");
    if (requestTarget != path || backendId.size() > 128U ||
        backendId == "." || backendId == ".." ||
        backendId.find_first_not_of(
            "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-") != std::string::npos)
        return problem(400, "invalid_request", "A canonical backend ID without query parameters is required.");
    if (authorizedBackendIds.size() != 1U || authorizedBackendIds.front() != backendId)
        return problem(403, "backend_scope_denied", "The selected backend is not authorized.");
    auto response = vdrController_.getSnapshotSummaryForBackend(backendId);
    response.headers["Cache-Control"] = "no-store";
    return response;
}

ApiResponse ApiRouter::handlePublicChannelMove(
    const std::string& requestTarget, const std::string& body,
    const std::string& actorRef, const std::string& authorizedBackendId,
    const std::string& requestId, const std::string& correlationId)
{
    const auto problem = [&](int status, const char* code, const char* detail) {
        PublicProblemDetails issue;
        issue.statusCode = status;
        issue.code = code;
        issue.detail = detail;
        issue.instance = "/api/v1/channels/actions/move";
        issue.requestId = requestId;
        issue.correlationId = correlationId;
        ApiResponse response;
        response.statusCode = status;
        response.contentType = PublicProblemDetails::contentType();
        response.headers["Cache-Control"] = "no-store";
        response.body = issue.serialize();
        return response;
    };
    if (actorRef.empty())
        return problem(401, "authentication_required", "An authenticated actor is required.");
    // Compare the exact transport scope with the scope admitted by the gate.
    // No implicit default backend or alternate write path.
    if (authorizedBackendId.empty() ||
        authorizedBackendId.find_first_not_of(
            "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-") != std::string::npos ||
        authorizedBackendId == "." || authorizedBackendId == ".." ||
        authorizedBackendId.size() > 128U ||
        requestQueryString(requestTarget) != "backendId=" + authorizedBackendId)
        return problem(403, "backend_scope_denied", "One authorized backend is required.");

    VdrChannelMoveRequest request;
    request.backendId = authorizedBackendId;
    vdrsuite::agent::osd_json::Cursor json(body);
    const auto invalid = [&]() {
        return problem(400, "invalid_request", "Distinct positive sourceNumber and targetNumber are required; dryRun is optional.");
    };
    if (body.size() > 4096U || !json.consume('{'))
        return invalid();
    std::vector<std::string> seen;
    for (;;)
    {
        std::string key;
        if (!json.string(key, 64U) ||
            std::find(seen.begin(), seen.end(), key) != seen.end() ||
            !json.consume(':'))
            return invalid();
        seen.push_back(key);
        if (key == "dryRun")
        {
            if (!json.boolean(request.dryRun)) return invalid();
        }
        else if (key == "sourceNumber" || key == "targetNumber")
        {
            std::uint64_t number = 0;
            if (!json.unsignedInteger(number) || number == 0 ||
                number > static_cast<std::uint64_t>(std::numeric_limits<int>::max()))
                return invalid();
            (key == "sourceNumber" ? request.sourceNumber : request.targetNumber) =
                static_cast<int>(number);
        }
        else
            return invalid();
        if (json.consumeIf('}')) break;
        if (!json.consume(',')) return invalid();
    }
    if (!json.finished() || request.sourceNumber <= 0 ||
        request.targetNumber <= 0 || request.sourceNumber == request.targetNumber)
        return invalid();
    if (!vdrChannelMoveController_)
        return problem(503, "service_unavailable", "Channel move is unavailable.");
    const auto result = vdrChannelMoveController_->move(request);
    if (!result.success)
        return problem(409, "channel_move_rejected", "The backend rejected the channel move.");
    ApiResponse response;
    response.statusCode = 200;
    response.contentType = "application/json";
    response.headers["Cache-Control"] = "no-store";
    response.body = "{\"success\":true,\"backendId\":\"" + request.backendId +
        "\",\"sourceNumber\":" + std::to_string(request.sourceNumber) +
        ",\"targetNumber\":" + std::to_string(request.targetNumber) +
        ",\"dryRun\":" + (request.dryRun ? "true" : "false") + "}";
    return response;
}

ApiResponse ApiRouter::handlePublicSearchTimerPreviewCacheRefresh(
    const std::string& requestTarget, const std::string& body,
    const std::string& actorRef, const std::string& authorizedBackendId,
    const std::string& requestId, const std::string& correlationId)
{
    const auto problem = [&](int status, const char* code, const char* detail) {
        PublicProblemDetails issue;
        issue.statusCode = status;
        issue.code = code;
        issue.detail = detail;
        issue.instance = "/api/v1/search-timers/preview-cache/refresh";
        issue.requestId = requestId;
        issue.correlationId = correlationId;
        ApiResponse result;
        result.statusCode = status;
        result.contentType = PublicProblemDetails::contentType();
        result.headers["Cache-Control"] = "no-store";
        result.body = issue.serialize();
        return result;
    };
    if (actorRef.empty())
        return problem(401, "authentication_required", "An authenticated actor is required.");
    if (!body.empty())
        return problem(400, "invalid_request", "Refresh accepts query parameters only.");

    // Public transport has a single explicit scope and the same refresh
    // arguments/defaults as the established controller. No second cache.
    const std::string query = requestQueryString(requestTarget);
    std::map<std::string, int> values = {
        {"from", -1}, {"timespan", 7200}, {"start", -1},
        {"limit", 0}, {"channelEventLimit", 50}
    };
    std::vector<std::string> seen;
    std::string backendId;
    std::size_t offset = 0;
    while (offset < query.size())
    {
        const auto end = query.find('&', offset);
        const auto item = query.substr(offset, end == std::string::npos
            ? std::string::npos : end - offset);
        const auto separator = item.find('=');
        if (separator == std::string::npos)
            return problem(400, "invalid_request", "Invalid refresh query parameter.");
        const auto name = item.substr(0, separator);
        const auto value = item.substr(separator + 1);
        if (std::find(seen.begin(), seen.end(), name) != seen.end())
            return problem(400, "invalid_request", "Duplicate refresh query parameter.");
        seen.push_back(name);
        if (name == "backendId")
            backendId = value;
        else
        {
            const auto found = values.find(name);
            if (found == values.end())
                return problem(400, "invalid_request", "Unknown refresh query parameter.");
            int parsed = 0;
            const auto converted = std::from_chars(value.data(), value.data() + value.size(), parsed);
            if (converted.ec != std::errc{} || converted.ptr != value.data() + value.size())
                return problem(400, "invalid_request", "Refresh query requires integer values.");
            found->second = parsed;
        }
        if (end == std::string::npos) break;
        offset = end + 1;
        if (offset == query.size())
            return problem(400, "invalid_request", "Invalid refresh query parameter.");
    }
    if (backendId.empty() || backendId != authorizedBackendId)
        return problem(403, "backend_scope_denied", "The selected backend is not authorized.");
    if (!searchTimerPreviewEpgCacheRefreshController_)
        return problem(503, "service_unavailable", "Preview cache refresh is unavailable.");
    auto result = searchTimerPreviewEpgCacheRefreshController_->refreshBackend(
        backendId, values["from"], values["timespan"], values["start"],
        values["limit"], values["channelEventLimit"]);
    if (result.statusCode == 404)
        return problem(404, "backend_not_found", "The selected backend has no preview cache service.");
    if (result.statusCode != 200)
        return problem(503, "service_unavailable", "Preview EPG cache refresh failed.");
    result.headers["Cache-Control"] = "no-store";
    return result;
}

ApiResponse ApiRouter::handlePost(
    const std::string& requestTarget,
    const std::string& body,
    const std::string& ifMatch,
    const std::string& requestId,
    const std::string& correlationId,
    DeferredCacheRefresh* deferredCacheRefresh)
{
    (void)body;

    const std::string path =
        requestPath(requestTarget);

    const RestQueryParameters queryParameters =
        RestQueryParameters::parse(
            requestQueryString(requestTarget));

    if (path == "/api/v1/recordings/actions/validate")
        return handlePublicRecordingAction(body, false, ifMatch,
                                           requestId, correlationId);
    if (path == "/api/v1/recordings/actions/execute")
        return handlePublicRecordingAction(body, true, ifMatch,
                                           requestId, correlationId);

    if (path == "/api/recordings/actions/validate" ||
        path == "/api/vdr/recordings/actions/validate")
    {
        return recordingActionValidationController_.validateBody(body);
    }

    if (path == "/api/recordings/actions/execute" ||
        path == "/api/vdr/recordings/actions/execute")
    {
        return recordingActionExecutionController_.executeBody(body);
    }

    if (path == "/api/recordings/actions/preview" ||
        path == "/api/vdr/recordings/actions/preview")
    {
        RestfulApiRecordingActionBackendConfig config;
        config.backendId = "default";
        config.basePath = "";
        config.allowExecution = false;
        config.readOnly = true;

        return recordingActionPreviewController_.previewBody(
            body,
            config);
    }

    if (path == "/api/vdr/timers/actions/create")
    {
        return vdrTimerActionController_.createBody(
            body,
            vdrTimerActionExecutorAdapterRegistry_);
    }

    if (path == "/api/vdr/timers/actions/update")
    {
        return vdrTimerActionController_.updateBody(
            body,
            vdrTimerActionExecutorAdapterRegistry_);
    }

    if (path == "/api/vdr/timers/actions/delete")
    {
        return vdrTimerActionController_.removeBody(
            body,
            vdrTimerActionExecutorAdapterRegistry_);
    }

    if (path == "/api/vdr/channels/move" ||
        path == "/api/vdr/channels/actions/move")
    {
        if (vdrChannelMoveController_ == nullptr)
        {
            ApiResponse response;
            response.statusCode = 503;
            response.contentType = "application/json";
            response.body = "{\"error\":\"vdr channel move controller unavailable\"}";
            return response;
        }

        return vdrChannelMoveController_->moveBody(body);
    }

    if (path == "/api/epg/cache/refresh")
    {
        if (epgCacheController_ == nullptr)
        {
            return makeEpgCacheUnavailableResponse();
        }

        VdrEventQuery query;
        query.channelId = queryParameters.get("channelId");
        query.eventId = queryParameters.get("eventId");
        query.from = queryParameters.getInt("from", -1);
        query.timespan = queryParameters.getInt("timespan", 0);
        query.start = queryParameters.getInt("start", -1);
        query.limit = queryParameters.getInt("limit", 0);
        query.channelEventLimit = queryParameters.getInt(
            "channelEventLimit",
            queryParameters.getInt("chevents", 0));
        query.onlyCount = isTruthy(queryParameters.get("only_count")) ||
            isTruthy(queryParameters.get("onlyCount"));

        const auto backendId = normalizeBackendId(queryParameters.get("backend"));
        if (deferredCacheRefresh && epgCacheController_->tryDeferRefreshBackendWindow(
                backendId, query, cacheRefreshScheduler_, *deferredCacheRefresh))
            return ApiResponse{};
        return epgCacheController_->refreshBackendWindow(backendId, query);
    }

    if (path == "/api/searchtimers/preview/cache/refresh" ||
        path == "/api/vdr/searchtimers/preview/cache/refresh")
    {
        if (searchTimerPreviewEpgCacheRefreshController_ == nullptr)
        {
            return makeSearchTimerPreviewEpgCacheRefreshUnavailableResponse();
        }

        const std::string backendId =
            queryParameters.get("backend").empty()
                ? "default"
                : queryParameters.get("backend");

        return searchTimerPreviewEpgCacheRefreshController_->refreshBackend(
            backendId,
            queryParameters.getInt("from", -1),
            queryParameters.getInt("timespan", 7200),
            queryParameters.getInt("start", -1),
            queryParameters.getInt("limit", 0),
            queryParameters.getInt(
                "channelEventLimit",
                queryParameters.getInt("chevents", 50)),
            cacheRefreshScheduler_, deferredCacheRefresh);
    }

    if (path == "/api/searchtimers/real-test" ||
        path == "/api/vdr/searchtimers/real-test")
    {
        if (searchTimerController_ == nullptr)
        {
            return makeSearchTimerUnavailableResponse();
        }

        return searchTimerController_->realTestSearchTimerWorkflow(body);
    }

    if (path == "/api/searchtimers/execute" ||
        path == "/api/vdr/searchtimers/execute")
    {
        if (searchTimerController_ == nullptr)
        {
            return makeSearchTimerUnavailableResponse();
        }

        return searchTimerController_->executeSearchTimerWorkflow(body);
    }

    if (path == "/api/searchtimers/plan" ||
        path == "/api/vdr/searchtimers/plan")
    {
        if (searchTimerController_ == nullptr)
        {
            return makeSearchTimerUnavailableResponse();
        }

        return searchTimerController_->planSearchTimerWorkflow(body);
    }

    if (path == "/api/searchtimers/validate" ||
        path == "/api/vdr/searchtimers/validate")
    {
        if (searchTimerController_ == nullptr)
        {
            return makeSearchTimerUnavailableResponse();
        }

        return searchTimerController_->validateSearchTimerWorkflow(body);
    }

    if (path == "/api/searchtimers/update" ||
        path == "/api/vdr/searchtimers/update")
    {
        if (searchTimerController_ == nullptr)
        {
            return makeSearchTimerUnavailableResponse();
        }

        if (searchTimerCommandExecutor_ == nullptr)
        {
            return makeSearchTimerUnavailableResponse();
        }

        return searchTimerController_->updateSearchTimer(
            body,
            *searchTimerCommandExecutor_);
    }

    if (path == "/api/searchtimers/delete" ||
        path == "/api/vdr/searchtimers/delete")
    {
        if (searchTimerController_ == nullptr)
        {
            return makeSearchTimerUnavailableResponse();
        }

        if (searchTimerCommandExecutor_ == nullptr)
        {
            return makeSearchTimerUnavailableResponse();
        }

        return searchTimerController_->deleteSearchTimer(
            body,
            *searchTimerCommandExecutor_);
    }

    if (path == "/api/searchtimers" ||
        path == "/api/vdr/searchtimers")
    {
        if (searchTimerController_ == nullptr)
        {
            return makeSearchTimerUnavailableResponse();
        }

        if (searchTimerCommandExecutor_ == nullptr)
        {
            return makeSearchTimerUnavailableResponse();
        }

        return searchTimerController_->createSearchTimer(
            body,
            *searchTimerCommandExecutor_);
    }

    if (path == "/api/epgsearch/native-fuzzy/refresh" ||
        path == "/api/vdr/epgsearch/native-fuzzy/refresh")
    {
        if (nativeFuzzyOperatorRefreshController_ == nullptr)
        {
            return makeNativeFuzzyOperatorRefreshUnavailableResponse();
        }

        return nativeFuzzyOperatorRefreshController_->refreshBody(body);
    }

    if (path == "/api/epgsearch/native-fuzzy/stale-probes/delete" ||
        path == "/api/vdr/epgsearch/native-fuzzy/stale-probes/delete")
    {
        if (nativeFuzzyStaleProbeAdministrationController_ == nullptr)
        {
            return makeNativeFuzzyStaleProbeAdministrationUnavailableResponse();
        }

        return nativeFuzzyStaleProbeAdministrationController_
            ->deleteStaleProbeResults();
    }

    ApiResponse response;

    response.statusCode = 404;
    response.contentType = "application/json";
    response.body = "{\"error\":\"not found\"}";

    return response;
}

ApiResponse ApiRouter::handleGet(
    const std::string& requestTarget,
    const std::string& lastEventId,
    std::shared_future<std::string>* deferredLiveRead,
    DeferredProviderRead* deferredProviderRead)
{
    const std::string path =
        requestPath(requestTarget);

    const RestQueryParameters queryParameters =
        RestQueryParameters::parse(
            requestQueryString(requestTarget));

    if (path == "/" ||
        path == "/frontend")
    {
        return makeFrontendShellResponse();
    }

    if (path == "/api/dashboard")
    {
        return dashboardController_.getDashboard();
    }

    if (path == "/api/jobs")
    {
        return jobsController_.getJobs();
    }

    if (path == "/api/recordings")
    {
        return recordingsController_.getRecordings();
    }

    if (path == "/api/metadata")
    {
        return metadataController_.getMetadata();
    }

    if (path == "/api/vdr" ||
        path == "/api/vdr/overview")
    {
        return vdrController_.getOverview();
    }

    if (path == "/api/vdr/status")
    {
        return vdrController_.getStatus();
    }

    if (path == "/api/vdr/health")
    {
        return vdrController_.getHealth();
    }

    if (path == "/api/vdr/snapshot")
    {
        return vdrController_.getSnapshotSummary();
    }

    if (path == "/api/vdr/snapshots")
    {
        return vdrController_.getSnapshots();
    }

    if (path == "/api/vdr/capabilities")
    {
        return capabilityController_.getCapabilities();
    }

    if (path == "/api/vdr/recordings")
    {
        return vdrController_.getRecordings();
    }

    if (path == "/api/vdr/recordings/cache/status")
    {
        if (vdrRecordingFolderController_ == nullptr)
        {
            ApiResponse response;
            response.statusCode = 503;
            response.contentType = "application/json";
            response.body = "{\"error\":\"recording folder cache unavailable\"}";
            return response;
        }

        return vdrRecordingFolderController_->getStatus(
            normalizeBackendId(queryParameters.get("backend")));
    }

    if (path == "/api/vdr/recordings/folder" ||
        path == "/api/vdr/recordings/folders")
    {
        if (vdrRecordingFolderController_ == nullptr)
        {
            ApiResponse response;
            response.statusCode = 503;
            response.contentType = "application/json";
            response.body = "{\"error\":\"recording folder cache unavailable\"}";
            return response;
        }

        // This is the established private Web browse endpoint, not a
        // Public-v1 response. Preserve its existing authorization boundary.
        const std::string publicId = queryParameters.get("recordingId");
        if (!publicId.empty())
        {
            return vdrRecordingFolderController_->getRecordingForBrowser(
                normalizeBackendId(queryParameters.get("backend")), publicId);
        }
        // Native identities stay inside the established private Web route.
        // No inventory page, metadata lookup or new authorization boundary.
        if (queryParameters.get("view") == "identity")
        {
            return vdrRecordingFolderController_->getPublicIdentityForBrowser(
                normalizeBackendId(queryParameters.get("backend")),
                queryParameters.get("backendNativeId"));
        }
        return vdrRecordingFolderController_->getFolder(
            normalizeBackendId(queryParameters.get("backend")),
            queryParameters.get("path"),
            queryParameters.getInt("limit", 50),
            queryParameters.getInt("offset", 0),
            queryParameters.get("homeCards") == "1");
    }

    if (path == "/api/recordings/metadata/image" ||
        path == "/api/vdr/recordings/metadata/image")
    {
        if (vdrRecordingFolderController_ == nullptr)
        {
            ApiResponse response;
            response.statusCode = 503;
            response.contentType = "application/json";
            response.body =
                "{\"error\":\"recording metadata unavailable\"}";
            return response;
        }

        return vdrRecordingFolderController_->getMetadataImage(
            normalizeBackendId(queryParameters.get("backend")),
            queryParameters.get("backendNativeId"),
            queryParameters.get("kind"),
            queryParameters.getInt("index", 0));
    }

    if (path == "/api/recordings/metadata" ||
        path == "/api/vdr/recordings/metadata")
    {
        if (vdrRecordingFolderController_ == nullptr)
        {
            ApiResponse response;
            response.statusCode = 503;
            response.contentType = "application/json";
            response.body =
                "{\"error\":\"recording metadata unavailable\"}";
            return response;
        }

        return vdrRecordingFolderController_->getMetadata(
            normalizeBackendId(queryParameters.get("backend")),
            queryParameters.get("backendNativeId"));
    }

    if (path == "/api/vdr/recordings/query")
    {
        return vdrRecordingQueryController_.getRecordings(
            queryParameters.get("title"),
            queryParameters.get("backend"),
            queryParameters.get("path"),
            queryParameters.get("sort"),
            queryParameters.get("order"),
            queryParameters.get("from"),
            queryParameters.get("to"),
            queryParameters.getInt("durationMin", 0),
            queryParameters.getInt("durationMax", 0),
            queryParameters.getInt("limit", 0),
            queryParameters.getInt("offset", 0),
            queryParameters.getInt("movieReleaseYearFrom", 0),
            queryParameters.getInt("movieReleaseYearTo", 0));
    }

    if (path == "/api/persons" ||
        path == "/api/vdr/persons")
    {
        if (personController_ == nullptr)
        {
            return makePersonUnavailableResponse();
        }

        return personController_->searchPersons(
            PersonCollection::createEmpty(),
            queryParameters.get("name"),
            queryParameters.get("normalizedName"),
            queryParameters.get("role"),
            queryParameters.get("source"),
            queryParameters.get("providerReference"),
            queryParameters.getInt("limit", 0),
            queryParameters.getInt("offset", 0));
    }

    if (path == "/api/recordings/persons/search" ||
        path == "/api/vdr/recordings/persons/search")
    {
        if (recordingPersonSearchController_ == nullptr)
        {
            return makeRecordingPersonSearchUnavailableResponse();
        }

        const std::string backendId =
            normalizeBackendId(
                queryParameters.get("backend"));

        std::vector<VdrRecording> fallbackRecordings;

        if (!recordingPersonSearchController_
                 ->usesPersistentSearch())
        {
            fallbackRecordings =
                backendId == "default"
                    ? vdrSnapshotReadService_.getRecordings()
                    : vdrSnapshotReadService_
                          .getRecordingsForBackend(
                              backendId);
        }

        return recordingPersonSearchController_
            ->searchRecordingPersons(
                backendId,
                fallbackRecordings,
                queryParameters.get("name"),
                queryParameters.get("normalizedName"),
                queryParameters.get("characterName"),
                queryParameters.get("role"),
                queryParameters.get("source"),
                queryParameters.get("providerReference"),
                queryParameters.getInt("limit", 0),
                queryParameters.getInt("offset", 0));
    }

    if (path == "/api/vdr/timers/live")
    {
        if (deferredLiveRead && vdrController_.tryDeferLiveRead(false, *deferredLiveRead))
            return ApiResponse{};
        return vdrController_.getLiveTimers();
    }

    if (path == "/api/vdr/timer-conflicts/live" ||
        path == "/api/vdr/timers/conflicts/live")
    {
        if (deferredLiveRead && vdrController_.tryDeferLiveRead(true, *deferredLiveRead))
            return ApiResponse{};
        return vdrController_.getLiveTimerConflicts();
    }

    if (path == "/api/vdr/timers")
    {
        return vdrController_.getTimers();
    }

    if (path == "/api/vdr/channels")
    {
        return vdrController_.getChannels();
    }

    if (path == "/api/vdr/events")
    {
        return vdrController_.getEvents();
    }

    if (path == "/api/epg/now-next")
    {
        if (epgController_ == nullptr)
            return makeEpgUnavailableResponse();

        // Keep the canonical Home now-next route explicit. The same
        // controller owns synchronous and deferred reads.
        const auto read = [this, queryParameters]() {
            return epgController_->getNowNext(queryParameters.get("channelId"),
                queryParameters.getInt("from", -1));
        };
        if (deferredProviderRead && !legacyEpgBackend_.empty() &&
            tryDeferProviderRead<ApiResponse>(cacheRefreshScheduler_, legacyEpgBackend_, read,
                [](ApiResponse result) { return result; }, *deferredProviderRead))
            return ApiResponse{};
        return read();
    }

    if (path == "/api/epg/search" ||
        path == "/api/epg/time-window" || path == "/api/epg/channel-window")
    {
        if (epgController_ == nullptr)
            return makeEpgUnavailableResponse();

        // The legacy controller is bound to the first configured backend,
        // not to a newly inferred backend query. Preserve that contract.
        const auto read = [controller = epgController_, path, queryParameters]() {
            if (path == "/api/epg/search")
                return controller->search(
                    queryParameters.get("query"), queryParameters.get("backend"),
                    queryParameters.get("channelId"), queryParameters.getInt("from", -1),
                    queryParameters.getInt("timespan", 7200), queryParameters.getInt("limit", 0),
                    queryParameters.getInt("offset", 0), queryParameters.get("sort"),
                    queryParameters.get("order"), queryParameters.get("mode"),
                    queryParameters.get("tolerance"));
            if (path == "/api/epg/time-window")
                return controller->getTimeWindow(queryParameters.get("channelId"),
                    queryParameters.getInt("from", -1), queryParameters.getInt("timespan", 7200));
            return controller->getChannelWindow(queryParameters.get("channelId"),
                queryParameters.getInt("from", -1), queryParameters.getInt("timespan", 7200),
                queryParameters.getInt("limit", 5));
        };
        if (deferredProviderRead && !legacyEpgBackend_.empty() &&
            tryDeferProviderRead<ApiResponse>(cacheRefreshScheduler_, legacyEpgBackend_, read,
                [](ApiResponse result) { return result; }, *deferredProviderRead))
            return ApiResponse{};
        return read();
    }

    if (path == "/api/epg/cache/status")
    {
        if (epgCacheController_ == nullptr)
        {
            return makeEpgCacheUnavailableResponse();
        }

        return epgCacheController_->getStatus(
            normalizeBackendId(queryParameters.get("backend")));
    }

    if (path == "/api/epg/cache/now-next-artwork")
    {
        if (epgCacheController_ == nullptr)
        {
            return makeEpgCacheUnavailableResponse();
        }

        const std::string channelIds =
            queryParameters.get(
                "channelIds",
                queryParameters.get("channelId"));

        return epgCacheController_->getNowNextArtworkManifest(
            normalizeBackendId(
                queryParameters.get("backend")),
            channelIds,
            queryParameters.get("fromTime"),
            queryParameters.getInt(
                "perChannelLimit",
                2));
    }

    if (path == "/api/epg/cache/now-next")
    {
        if (epgCacheController_ == nullptr)
        {
            return makeEpgCacheUnavailableResponse();
        }

        const std::string channelIds =
            queryParameters.get(
                "channelIds",
                queryParameters.get("channelId"));

        const int perChannelLimit =
            queryParameters.getInt(
                "perChannelLimit",
                0);

        if (perChannelLimit > 0)
        {
            return epgCacheController_->getNowNextPerChannel(
                normalizeBackendId(
                    queryParameters.get("backend")),
                channelIds,
                queryParameters.get("fromTime"),
                perChannelLimit);
        }

        return epgCacheController_->getNowNext(
            normalizeBackendId(
                queryParameters.get("backend")),
            channelIds,
            queryParameters.get("fromTime"),
            queryParameters.getInt("limit", 50));
    }

    if (path == "/api/epg/cache/artwork")
    {
        if (epgCacheController_ == nullptr)
        {
            return makeEpgCacheUnavailableResponse();
        }

        return epgCacheController_->getArtwork(
            normalizeBackendId(queryParameters.get("backend")),
            queryParameters.get("channelId"),
            queryParameters.get("eventId"));
    }

    if (path == "/api/epg/cache/metadata")
    {
        if (epgCacheController_ == nullptr)
        {
            return makeEpgCacheUnavailableResponse();
        }

        return epgCacheController_->getMetadata(
            normalizeBackendId(queryParameters.get("backend")),
            queryParameters.get("channelId"),
            queryParameters.get("eventId"));
    }

    if (path == "/api/epg/cache/metadata/image")
    {
        if (epgCacheController_ == nullptr)
        {
            return makeEpgCacheUnavailableResponse();
        }

        return epgCacheController_->getMetadataImage(
            normalizeBackendId(queryParameters.get("backend")),
            queryParameters.get("channelId"),
            queryParameters.get("eventId"),
            queryParameters.get("kind"),
            queryParameters.getInt("index", -1));
    }

    if (path == "/api/epg/cache/window")
    {
        if (epgCacheController_ == nullptr)
        {
            return makeEpgCacheUnavailableResponse();
        }

        return epgCacheController_->getWindow(
            normalizeBackendId(queryParameters.get("backend")),
            queryParameters.get("channelIds", queryParameters.get("channelId")),
            queryParameters.get("fromTime"),
            queryParameters.get("untilTime"),
            queryParameters.getInt("limit", 50));
    }

    if (path == "/api/searchtimers/discovery" ||
        path == "/api/vdr/searchtimers/discovery")
    {
        if (searchTimerDiscoveryController_ == nullptr)
        {
            return makeSearchTimerDiscoveryUnavailableResponse();
        }

        const std::string backendId =
            queryParameters.get("backend").empty()
                ? "default"
                : queryParameters.get("backend");

        return searchTimerDiscoveryController_->getDiscovery(backendId);
    }

    if (path == "/api/searchtimers/automation/preview" ||
        path == "/api/vdr/searchtimers/automation/preview")
    {
        if (searchTimerAutomationPreviewController_ == nullptr)
        {
            return makeSearchTimerAutomationPreviewUnavailableResponse();
        }

        const std::string backendId =
            queryParameters.get("backend").empty()
                ? "default"
                : queryParameters.get("backend");

        return searchTimerAutomationPreviewController_->getPreview(
            backendId,
            queryParameters.getInt("limit", 50));
    }

    if (path == "/api/searchtimers/preview" ||
        path == "/api/vdr/searchtimers/preview")
    {
        if (searchTimerController_ == nullptr)
        {
            return makeSearchTimerUnavailableResponse();
        }

        const std::string backendId =
            queryParameters.get("backend").empty()
                ? "default"
                : queryParameters.get("backend");

        const std::string queryText =
            queryParameters.get("query").empty()
                ? queryParameters.get("text")
                : queryParameters.get("query");

        const std::string name =
            queryParameters.get("name").empty()
                ? "Preview SearchTimer"
                : queryParameters.get("name");

        SearchTimer previewSearchTimer =
            SearchTimer::create(
                SearchTimerId::fromBackendNativeId(
                    backendId,
                    "preview"),
                name,
                queryText,
                SearchTimerState::Active);

        previewSearchTimer.comparisonOptions().setCompareTitle(
            queryBoolOrDefault(queryParameters, "compareTitle", true));
        previewSearchTimer.comparisonOptions().setCompareSubtitle(
            queryBoolOrDefault(queryParameters, "compareSubtitle", true));
        previewSearchTimer.comparisonOptions().setCompareSummary(
            queryBoolOrDefault(queryParameters, "compareSummary", false));
        previewSearchTimer.matchOptions().setMode(
            queryParameters.getInt("mode", 0));
        previewSearchTimer.matchOptions().setTolerance(
            queryParameters.getInt("tolerance", 0));

        const int channelMode = queryParameters.getInt("useChannel", 0);
        previewSearchTimer.filterOptions().setUseChannel(channelMode != 0);
        previewSearchTimer.filterOptions().setChannelMode(channelMode);
        previewSearchTimer.channelOptions().setChannels(
            queryParameters.get("channels"));
        previewSearchTimer.channelOptions().setChannelMinId(
            queryParameters.get("channelMin"));
        previewSearchTimer.channelOptions().setChannelMaxId(
            queryParameters.get("channelMax"));
        previewSearchTimer.filterOptions().setUseDuration(
            queryBoolOrDefault(queryParameters, "useDuration", false));
        previewSearchTimer.filterOptions().setDurationMinMinutes(
            queryParameters.getInt("durationMinMinutes", 0));
        previewSearchTimer.filterOptions().setDurationMaxMinutes(
            queryParameters.getInt("durationMaxMinutes", 0));
        previewSearchTimer.filterOptions().setUseTime(
            queryBoolOrDefault(queryParameters, "useTime", false));
        previewSearchTimer.filterOptions().setStartTime(
            queryParameters.getInt("startTime", 0));
        previewSearchTimer.filterOptions().setStopTime(
            queryParameters.getInt("stopTime", 0));
        previewSearchTimer.filterOptions().setUseDayOfWeek(
            queryBoolOrDefault(queryParameters, "useDayOfWeek", false));
        previewSearchTimer.filterOptions().setDayOfWeek(
            queryParameters.getInt("dayOfWeek", 0));

        const std::vector<VdrEvent> events =
            queryParameters.get("backend").empty()
                ? vdrSnapshotReadService_.getEvents()
                : vdrSnapshotReadService_.getEventsForBackend(backendId);

        const std::vector<VdrChannel> channels =
            queryParameters.get("backend").empty()
                ? vdrSnapshotReadService_.getChannels()
                : vdrSnapshotReadService_.getChannelsForBackend(backendId);

        return searchTimerController_->previewSearchTimer(
            previewSearchTimer,
            events,
            queryParameters.getInt("limit", 0),
            queryParameters.getInt("offset", 0),
            channels);
    }

    if (path == "/api/searchtimers" ||
        path == "/api/vdr/searchtimers")
    {
        if (searchTimerController_ == nullptr)
        {
            return makeSearchTimerUnavailableResponse();
        }

        return searchTimerController_->searchSearchTimers(
            queryParameters.get("backend"),
            queryParameters.get("state"),
            queryParameters.get("text"),
            queryParameters.getInt("limit", 0),
            queryParameters.getInt("offset", 0));
    }

    if (path == "/api/vdr/changes")
    {
        return snapshotChangeFeedController_.getFeed();
    }

    if (path == "/api/vdr/live")
    {
        return liveTransportController_.getStream(lastEventId);
    }

    if (path == "/api/backends")
    {
        return backendRegistryController_.getBackends();
    }

    if (path == "/api/backends/default")
    {
        return backendRegistryController_.getDefaultBackend();
    }

    std::string backendId;
    std::string backendEndpoint;

    if (parseBackendSnapshotRoute(path, backendId, backendEndpoint))
    {
        if (backendEndpoint == "status")
        {
            return vdrController_.getStatusForBackend(backendId);
        }

        if (backendEndpoint == "health")
        {
            ApiResponse response = vdrController_.getHealthForBackend(backendId);
            // Reuse the already authenticated backend-health GET. The optional
            // setup status is daemon-derived, never supplied by the browser.
            if (backendId == "default" && localBackendSetupStatusLookup_ &&
                response.statusCode == 200 && !response.body.empty() &&
                response.body.back() == '}')
            {
                const std::string status = localBackendSetupStatusLookup_();
                if (!status.empty())
                {
                    response.body.pop_back();
                    response.body += ",\"localBackendSetup\":{\"status\":\""
                        + status + "\"}}";
                    response.headers["Cache-Control"] = "no-store";
                }
            }
            return response;
        }

        if (backendEndpoint == "snapshot")
        {
            return vdrController_.getSnapshotSummaryForBackend(backendId);
        }
    }

    if (path == "/api/runtime/summary" ||
        path == "/api/runtime/diagnostics/summary")
    {
        return runtimeDiagnosticsController_.getRuntimeDiagnosticsSummary();
    }

    if (path == "/api/runtime" ||
        path == "/api/runtime/diagnostics")
    {
        return runtimeDiagnosticsController_.getRuntimeDiagnostics();
    }

    ApiResponse response;

    response.statusCode = 404;
    response.contentType = "application/json";
    response.body = "{\"error\":\"not found\"}";

    return response;
}
