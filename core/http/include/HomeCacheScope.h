#pragma once

#include "ArtworkCacheValidation.h"
#include "AuthorizationService.h"
#include "RestQueryParameters.h"
#include <set>

namespace vdrsuite::http
{
// Shared grant partition; the caller must first establish the authenticated identity.
inline std::string homeCacheGrantScope(const RequestSecurityContext& context,
                                       const std::string& backend,
                                       const std::string& identity)
{
    std::vector<std::string> grants;
    for (const auto& grant : context.grants) {
        std::string tuple;
        appendArtworkField(tuple, grant.permission);
        appendArtworkField(tuple, grant.backendId);
        grants.push_back(std::move(tuple));
    }
    return artworkCacheScope(identity, backend, std::move(grants));
}

// F8: an opaque media-cache partition, not a credential or permission.
// Stable for the same authenticated actor, backend and resolved grants.
// Current session authentication and client session fences remain mandatory.
inline std::string browserHomeCacheScope(const RequestSecurityContext& context,
                                         const std::string& backend)
{
    if (!context.authenticated() || !context.session || context.session->sessionId.empty() ||
        context.actor.type != ActorType::User ||
        context.permissionGrantResolution != PermissionGrantResolutionState::Resolved) return {};
    std::string identity = "browser-media-v3";
    appendArtworkField(identity, context.actor.actorId);
    return homeCacheGrantScope(context, backend, identity);
}

// Device-app proof is separate from the browser partition and bound to the
// canonical device and credential. Never use a secret or a pairing token.
inline std::string deviceHomeCacheScope(const RequestSecurityContext& context,
                                        const std::string& backend)
{
    if (!context.authenticated() || context.session ||
        context.actor.type != ActorType::Service ||
        !context.device || context.device->deviceId.empty() ||
        !context.credential || context.credential->credentialId.empty() ||
        context.permissionGrantResolution != PermissionGrantResolutionState::Resolved) return {};
    std::string identity = "device-media-v1";
    appendArtworkField(identity, context.actor.actorId);
    appendArtworkField(identity, context.device->deviceId);
    appendArtworkField(identity, context.credential->credentialId);
    return homeCacheGrantScope(context, backend, identity);
}

// Cache-only canonical query scope. Ambiguous query identities stay online.
inline std::string canonicalHomeCacheBackend(const std::string& raw,
                                             bool publicV1 = false)
{
    std::size_t backends = 0, backendIds = 0;
    for (std::size_t start = 0; start < raw.size();) {
        const auto end = raw.find('&', start);
        const auto item = raw.substr(start, end == std::string::npos ? end : end - start);
        const auto key = item.substr(0, item.find('='));
        if (key.find('%') != std::string::npos) return {};
        if (key == "backend") ++backends;
        if (key == "backendId") ++backendIds;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    const auto query = RestQueryParameters::parse(raw);
    if (publicV1)
        return backends == 0 && backendIds == 1 ? query.get("backendId") : std::string{};
    const auto backend = query.get("backend");
    if (backends != 1 || backendIds > 1 || (backendIds && query.get("backendId") != backend)) return {};
    return backend;
}

// The direct artwork service owns the bytes after the HTTP router's
// 404 fallback. Only canonical Home previews may carry a cache partition
// across that existing boundary.
inline std::string directHomeArtworkBackend(const std::string& target)
{
    const std::string prefix = "/recording-artwork/";
    const std::string suffix = "?variant=home";
    if (target.compare(0, prefix.size(), prefix) != 0 ||
        target.size() <= prefix.size() + suffix.size() ||
        target.compare(target.size() - suffix.size(), suffix.size(), suffix) != 0) return {};
    const auto end = target.find('/', prefix.size());
    const auto query = target.find('?');
    if (end == std::string::npos || query == std::string::npos || end >= query ||
        query - end - 1 != 32U || target.substr(query) != suffix) return {};
    const auto backend = target.substr(prefix.size(), end - prefix.size());
    const auto asset = target.substr(end + 1, query - end - 1);
    if (backend.empty() || backend.size() > 128U || backend == "." || backend == ".." ||
        !std::all_of(backend.begin(), backend.end(), [](unsigned char c) {
            return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
        }) ||
        !std::all_of(asset.begin(), asset.end(), [](unsigned char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
                (c >= 'A' && c <= 'F');
        })) return {};
    return backend;
}

inline void addDirectHomeArtworkFallbackScope(const HttpServerRequest& request,
    HttpServerResponse& response, const RequestSecurityContext& context, bool browserAuthenticated)
{
    if (request.method != "GET" || response.statusCode != 404 || !browserAuthenticated) return;
    const auto backend = directHomeArtworkBackend(request.path);
    if (backend.empty() || !AuthorizationService{}.authorize(context,
        {"recordings.view", backend, "recordings.view"}).allowed) return;
    const auto partition = browserHomeCacheScope(context, backend);
    if (partition.empty()) return;
    // Opaque cache eligibility only. The decorator must resolve the actual
    // asset and generate a validator for the final representation.
    response.headers["X-VDR-Suite-Artwork-Scope"] = partition;
    response.headers["Cache-Control"] = "private, no-store";
    response.headers["Vary"] = "Cookie, Authorization";
}

// Cache eligibility only; never change the existing EPG route admission.
inline std::string canonicalEpgArtworkBackend(const std::string& target)
{
    const auto at = target.find('?');
    if (at == std::string::npos || target.size() > 4096U) return {};
    const auto path = target.substr(0, at);
    const bool metadata = path == "/api/epg/cache/metadata/image";
    if (!metadata && path != "/api/epg/cache/artwork") return {};
    const auto raw = target.substr(at + 1);
    const auto query = RestQueryParameters::parse(raw);
    std::set<std::string> keys;
    if (raw.empty() || raw.back() == '&') return {};
    for (std::size_t start = 0; start < raw.size();) {
        const auto end = raw.find('&', start);
        const auto item = raw.substr(start, end == std::string::npos ? end : end - start);
        const auto eq = item.find('=');
        const auto key = item.substr(0, eq);
        if (eq == std::string::npos || eq + 1 == item.size() ||
            (key != "backend" && key != "channelId" && key != "eventId" && key != "variant" &&
             (!metadata || (key != "kind" && key != "index"))) || !keys.insert(key).second) return {};
        if (end == std::string::npos) break;
        start = end + 1;
    }
    const auto backend = canonicalHomeCacheBackend(raw);
    if (backend.empty() || backend.size() > 128U || backend == "." || backend == ".." ||
        !std::all_of(backend.begin(), backend.end(), [](unsigned char c) {
            return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
        }) || query.get("channelId").empty() || query.get("eventId").empty() ||
        (query.has("variant") && query.get("variant") != "home")) return {};
    if (metadata) {
        const auto index = query.get("index");
        if (query.get("kind").empty() || index.empty() || index.size() > 9U ||
            !std::all_of(index.begin(), index.end(), [](unsigned char c) {
                return c >= '0' && c <= '9';
            })) return {};
    }
    return backend;
}

inline void addEpgArtworkScope(const HttpServerRequest& request,
    HttpServerResponse& response, const RequestSecurityContext& context, bool browserAuthenticated)
{
    if (request.method != "GET" || !browserAuthenticated ||
        (response.statusCode != 200 && !(response.statusCode == 404 &&
          request.path.rfind("/api/epg/cache/artwork?", 0) == 0))) return;
    const auto backend = canonicalEpgArtworkBackend(request.path);
    if (backend.empty() || !AuthorizationService{}.authorize(context,
        {"epg.view", backend, "epg.view"}).allowed) return;
    const auto partition = browserHomeCacheScope(context, backend);
    if (partition.empty()) return;
    response.headers["X-VDR-Suite-Artwork-Scope"] = partition;
    // A 404 may reach the existing authorized compatibility owner; the
    // error itself is never a cacheable image.
    response.headers["Cache-Control"] = response.statusCode == 200
        ? "private, no-cache" : "private, no-store";
    response.headers["Vary"] = "Cookie, Authorization";
}

// Only successful, already authorized Public-v1 Home image reads may join
// the existing Browser cache partition. The final byte decorator remains
// responsible for the validator and size limit. No public detail image or
// failed request becomes cacheable.
inline void addPublicHomeArtworkScope(const HttpServerRequest& request,
    HttpServerResponse& response, const RequestSecurityContext& context,
    bool browserAuthenticated, const std::vector<std::string>& authorizedBackends)
{
    if (request.method != "GET" || response.statusCode != 200 ||
        !browserAuthenticated || authorizedBackends.size() != 1U ||
        request.path.size() > 4096U) return;
    const auto at = request.path.find('?');
    if (at == std::string::npos) return;
    const auto path = request.path.substr(0, at);
    if (path != "/api/v1/epg/artwork" && path != "/api/v1/epg/preferred-artwork" &&
        path.rfind("/api/v1/recordings/rec_", 0) != 0) return;
    const auto raw = request.path.substr(at + 1);
    const auto query = RestQueryParameters::parse(raw);
    const auto backend = canonicalHomeCacheBackend(raw, true);
    if (backend.empty() || backend != authorizedBackends.front() ||
        backend.size() > 128U || backend == "." || backend == ".." ||
        !std::all_of(backend.begin(), backend.end(), [](unsigned char c) {
            return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
        }) || query.get("variant") != "home") return;

    std::string permission;
    if (path == "/api/v1/epg/artwork" || path == "/api/v1/epg/preferred-artwork") {
        std::set<std::string> keys;
        if (raw.empty() || raw.back() == '&') return;
        for (std::size_t start = 0; start < raw.size();) {
            const auto end = raw.find('&', start);
            const auto item = raw.substr(start, end == std::string::npos ? end : end - start);
            const auto eq = item.find('=');
            const auto key = item.substr(0, eq);
            if (eq == std::string::npos || eq + 1 == item.size() ||
                (key != "backendId" && key != "channelId" && key != "eventId" &&
                 key != "variant") || !keys.insert(key).second) return;
            if (end == std::string::npos) break;
            start = end + 1;
        }
        if (keys.size() != 4U || query.get("channelId").empty() ||
            query.get("eventId").empty()) return;
        permission = "epg.view";
    } else {
        const std::string prefix = "/api/v1/recordings/rec_";
        const std::string marker = "/artwork/";
        if (path.compare(0, prefix.size(), prefix) != 0 ||
            path.size() != prefix.size() + 32U + marker.size() + 32U ||
            path.compare(prefix.size() + 32U, marker.size(), marker) != 0) return;
        const auto hex = [](unsigned char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        };
        const auto recording = path.substr(prefix.size(), 32U);
        const auto image = path.substr(prefix.size() + 32U + marker.size());
        if (!std::all_of(recording.begin(), recording.end(), hex) ||
            !std::all_of(image.begin(), image.end(), hex)) return;
        if (raw != "backendId=" + backend + "&variant=home" &&
            raw != "variant=home&backendId=" + backend) return;
        permission = "recordings.view";
    }
    if (!AuthorizationService{}.authorize(context,
        {permission, backend, permission}).allowed) return;
    const auto partition = browserHomeCacheScope(context, backend);
    if (partition.empty()) return;
    response.headers["X-VDR-Suite-Artwork-Scope"] = partition;
    response.headers["Cache-Control"] = "private, no-cache";
    response.headers["Vary"] = "Cookie, Authorization";
}

// Cache-only grammar matching the selected cover URL emitted by the series
// service and the Home preview helper. Never change legacy route admission.
inline std::string seriesHomeArtworkBackend(const std::string& target,
                                          const std::string& revision)
{
    if (revision.empty() || revision.size() > 19U || revision.front() == '0' ||
        !std::all_of(revision.begin(), revision.end(), [](unsigned char c) {
            return c >= '0' && c <= '9';
        })) return {};
    const std::string prefix = "/api/backends/";
    const std::string suffix = "/settings/series-artwork/image";
    const auto at = target.find('?');
    if (at == std::string::npos || target.size() > 4096U) return {};
    const auto path = target.substr(0, at);
    if (path.size() <= prefix.size() + suffix.size() ||
        path.compare(0, prefix.size(), prefix) != 0 ||
        path.compare(path.size() - suffix.size(), suffix.size(), suffix) != 0) return {};
    const auto backend = path.substr(prefix.size(), path.size() - prefix.size() - suffix.size());
    if (backend.empty() || backend.size() > 128U || backend == "." || backend == ".." ||
        !std::all_of(backend.begin(), backend.end(), [](unsigned char c) {
            return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
        })) return {};
    const auto raw = target.substr(at + 1);
    const std::string key = "seriesKey=";
    const std::string tail = "&revision=" + revision + "&variant=home";
    if (raw.size() <= key.size() + tail.size() || raw.compare(0, key.size(), key) != 0 ||
        raw.compare(raw.size() - tail.size(), tail.size(), tail) != 0 ||
        raw.find('&') != raw.size() - tail.size()) return {};
    return backend;
}

inline void addSeriesHomeArtworkScope(const HttpServerRequest& request,
    HttpServerResponse& response, const RequestSecurityContext& context, bool browserAuthenticated)
{
    const auto marker = response.headers.find("X-VDR-Suite-Series-Cover-Revision");
    if (marker == response.headers.end()) return;
    const auto revision = marker->second;
    response.headers.erase(marker); // Internal evidence, not a public credential/header.
    if (request.method != "GET" || response.statusCode != 200 || !browserAuthenticated) return;
    const auto backend = seriesHomeArtworkBackend(request.path, revision);
    if (backend.empty() || !AuthorizationService{}.authorize(context,
        {"recordings.view", backend, "recordings.view"}).allowed) return;
    const auto partition = browserHomeCacheScope(context, backend);
    if (partition.empty()) return;
    response.headers["X-VDR-Suite-Artwork-Scope"] = partition;
    response.headers["Cache-Control"] = "private, no-cache";
    response.headers["Vary"] = "Cookie, Authorization";
}

// Music uses the existing opaque browser artwork partition, with proof
// from an enabled native provider. No new permission or route admission.
inline void addMusicArtworkScope(const HttpServerRequest& request,
    HttpServerResponse& response, const RequestSecurityContext& context,
    bool browserAuthenticated, const std::string& authorizedBackend)
{
    const auto marker=response.headers.find("X-VDR-Suite-Music-Artwork-Eligible");
    const bool eligible=marker!=response.headers.end() && marker->second=="1";
    if(marker!=response.headers.end()) response.headers.erase(marker);
    if(request.method!="GET" || response.statusCode!=200 || !browserAuthenticated ||
       authorizedBackend.empty() || request.path.size()>4096U) return;
    const auto at=request.path.find('?');
    if(at==std::string::npos) return;
    const auto path=request.path.substr(0,at),raw=request.path.substr(at+1);
    if(path!="/api/v1/addons/music/capabilities" &&
       path!="/api/v1/addons/music/artwork") return;
    const auto backend=canonicalHomeCacheBackend(raw,true);
    if(backend!=authorizedBackend || backend.size()>128U || backend=="." || backend==".." ||
       !std::all_of(backend.begin(),backend.end(),[](unsigned char c) {
           return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||
               (c>='0'&&c<='9')||c=='_'||c=='-'||c=='.';
       })) return;
    const auto partition=browserHomeCacheScope(context,backend);
    if(partition.empty()) return;
    if(path=="/api/v1/addons/music/capabilities") {
        if(raw!="backendId="+backend || !eligible) return;
        response.headers["X-VDR-Suite-Home-Backend"]=backend;
        response.headers["X-VDR-Suite-Home-Music-Scope"]=partition;
        response.headers["Cache-Control"]="private, no-store";
        return;
    }
    const auto query=RestQueryParameters::parse(raw);
    const auto id=query.get("trackId");
    if(id.empty()||id.size()>19U||id.front()=='0'||
       !std::all_of(id.begin(),id.end(),[](unsigned char c){return c>='0'&&c<='9';})||
       (id.size()==19U && id>"9223372036854775807") ||
       (raw!="backendId="+backend+"&trackId="+id && raw!="trackId="+id+"&backendId="+backend)) return;
    const auto type=response.headers.find("Content-Type");
    if(type==response.headers.end()||type->second!="image/png")return;
    response.headers["X-VDR-Suite-Artwork-Scope"]=partition;
    revalidateScopedArtwork(request,response);
}

// Cache eligibility only: the original HTTP status/body and authorization
// decision remain untouched. The opaque scope is not an access credential.
inline void addHomeCacheScope(const HttpServerRequest& request, HttpServerResponse& response,
                              const RequestSecurityContext& context, bool browserAuthenticated,
                              const std::string& authorizedBackend,
                              bool deviceAuthenticated = false)
{
    if (!context.authenticated() ||
        context.permissionGrantResolution != PermissionGrantResolutionState::Resolved ||
        response.statusCode != 200) return;
    const auto at = request.path.find('?');
    const auto path = request.path.substr(0, at);
    const bool native = !browserAuthenticated && deviceAuthenticated;
    if (native) {
        // Only canonical Public-v1 recording projections; no browser routes,
        // legacy aliases, history POSTs, or cache permission from local peer trust.
        if (request.method != "GET" || at == std::string::npos ||
            (path != "/api/v1/genres" && path != "/api/v1/recordings" &&
             path != "/api/v1/genres/recordings")) return;
    } else if (!browserAuthenticated || !context.session ||
               context.actor.type != ActorType::User) return;
    std::string backend;
    bool recording = false, history = false, epg = false;
    const bool publicSnapshot = path.rfind("/api/v1/backends/", 0) == 0;
    const std::string prefix = publicSnapshot ? "/api/v1/backends/" : "/api/backends/";
    const std::string suffix = "/snapshot";
    if (request.method == "GET" && at == std::string::npos &&
        path.size() > prefix.size() + suffix.size() &&
        path.compare(0, prefix.size(), prefix) == 0 &&
        path.compare(path.size() - suffix.size(), suffix.size(), suffix) == 0) {
        backend = path.substr(prefix.size(), path.size() - prefix.size() - suffix.size());
        if (publicSnapshot && backend != authorizedBackend) return;
        recording = history = epg = true;
    } else if (request.method == "GET" && at != std::string::npos &&
               (path == "/api/v1/genres" || path == "/api/v1/recordings" || path == "/api/v1/genres/recordings")) {
        const auto raw = request.path.substr(at + 1);
        const auto view = RestQueryParameters::parse(raw).get("view");
        if (path == "/api/v1/recordings" && view != "movies" && view != "new" && view != "folders") return;
        if (path == "/api/v1/genres/recordings" && RestQueryParameters::parse(raw).get("genreId") != "series") return;
        // Reuse the authenticated Public-v1 scope; this decorates the response
        // only, without changing route admission or the returned projection.
        backend = canonicalHomeCacheBackend(raw, true);
        if (backend.empty() || backend != authorizedBackend) return;
        recording = true;
    } else if (request.method == "GET" && at != std::string::npos &&
        (path == "/api/vdr/recordings/query" || path == "/api/vdr/recordings/folder" ||
         path == "/api/metadata/genres" || path == "/api/metadata/genres/recordings")) {
        const auto raw = request.path.substr(at + 1);
        const auto query = RestQueryParameters::parse(raw);
        if (path == "/api/metadata/genres" && query.get("scope") != "recordings") return;
        backend = canonicalHomeCacheBackend(raw);
        if (backend.empty()) return;
        recording = true;
    } else if (request.method == "GET" && at != std::string::npos &&
        (path == "/api/epg/cache/now-next-artwork" || path == "/api/epg/cache/now-next" ||
         path == "/api/v1/browser/epg/now-next-artwork" || path == "/api/v1/browser/epg/now-next" ||
         path == "/api/epg/cache/window" || path == "/api/v1/browser/epg/window" || path == "/api/epg/cache/metadata" || path == "/api/v1/browser/epg/metadata")) {
        backend = canonicalHomeCacheBackend(request.path.substr(at + 1));
        if (backend.empty()) return;
        epg = true;
    } else if (request.method == "POST" &&
               (path == "/api/media/continue-watching" ||
                path == "/api/v1/browser/recording-playback-sessions/progress") &&
               at == std::string::npos) {
        backend = authorizedBackend;
        // Only the existing first-party list read, never a mutation response.
        if (request.body != "{\"operation\":\"list\",\"backendId\":\"" + backend + "\"}") return;
        history = true;
    } else return;

    if (backend.empty() || backend.size() > 128U || backend == "." || backend == ".." ||
        !std::all_of(backend.begin(), backend.end(), [](unsigned char c) {
            return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
        })) return;
    const AuthorizationService authorization;
    recording = recording && authorization.authorize(context,
        {"recordings.view", backend, "recordings.view"}).allowed;
    history = history && authorization.authorize(context,
        {"media.recording.play", backend, "media.recording.play"}).allowed;
    epg = epg && authorization.authorize(context,
        {"epg.view", backend, "epg.view"}).allowed;
    if (!recording && !history && !epg) return;
    const auto scope = native ? deviceHomeCacheScope(context, backend)
                              : browserHomeCacheScope(context, backend);
    if (scope.empty()) return;
    response.headers["X-VDR-Suite-Home-Backend"] = backend;
    if (recording) response.headers["X-VDR-Suite-Home-Recording-Scope"] = scope;
    if (history) response.headers["X-VDR-Suite-Home-History-Scope"] = scope;
    if (epg) response.headers["X-VDR-Suite-Home-Epg-Scope"] = scope;
    response.headers["Cache-Control"] = "private, no-store";
}
}
