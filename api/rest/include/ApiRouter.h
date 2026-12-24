#pragma once

#include "ContinueWatchingApiRuntime.h"
#include "DashboardController.h"
#include "EpgCacheController.h"
#include "GenreBrowserApiRuntime.h"
#include "GlobalSearchApiRuntime.h"
#include "HbbtvApiRuntime.h"
#include "LiveRemoteApiRuntime.h"
#include "LegacyOsdApiRuntime.h"
#include "ManualRecordingMetadataApiRuntime.h"
#include "PublicApiRuntime.h"
#include "MediaCheckApiRuntime.h"
#include "MediaShrinkPlanApiRuntime.h"
#include "SecurityIdentity.h"
#include "RecordingSeriesHierarchyApiRuntime.h"
#include "MediaTranscodeSettingsApiRuntime.h"
#include "RecordingCutApiRuntime.h"
#include "RecordingMarksApiRuntime.h"
#include "SearchTimerPreviewEpgCache.h"
#include "SearchTimerPreviewEpgInputContext.h"
#include "SeriesArtworkSettingsApiRuntime.h"
#include "TeletextApiRuntime.h"
#include "VdrSnapshotReadService.h"

#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

class BrowserLiveEventSubscription;
class BackendRegistryController;
class CapabilityController;
class EpgController;
class EpgSearchNativeFuzzyStaleProbeAdministrationController;
class EpgSearchNativeFuzzyOperatorRefreshController;
class JobsController;
class LiveTransportController;
class MetadataController;
class PersonController;
class RecordingsController;
class RecordingActionExecutionController;
class RecordingActionPreviewController;
class RecordingPersonSearchController;
class RecordingActionValidationController;
class RuntimeDiagnosticsController;
class SearchTimerPreviewEpgCacheRefreshController;
class SnapshotChangeFeedController;
class ISearchTimerCommandExecutor;
class SearchTimerController;
class SearchTimerDiscoveryController;
class SearchTimerAutomationPreviewController;
class VdrController;
class VdrChannelMoveController;
class VdrRecordingQueryController;
class VdrRecordingFolderController;
class VdrTimerActionController;
class VdrTimerActionExecutorAdapterRegistry;

class SearchTimerPreviewSnapshotReadFacade
{
public:
    explicit SearchTimerPreviewSnapshotReadFacade(
        VdrSnapshotReadService& snapshotReadService)
        : snapshotReadService_(snapshotReadService),
          searchTimerPreviewEpgCache_(nullptr)
    {
    }

    void setSearchTimerPreviewEpgCache(
        SearchTimerPreviewEpgCache* searchTimerPreviewEpgCache)
    {
        searchTimerPreviewEpgCache_ = searchTimerPreviewEpgCache;
    }

    std::vector<VdrRecording> getRecordings() const
    {
        return snapshotReadService_.getRecordings();
    }

    std::vector<VdrRecording> getRecordingsForBackend(
        const std::string& backendId) const
    {
        return snapshotReadService_.getRecordingsForBackend(backendId);
    }

    std::vector<VdrChannel> getChannels() const
    {
        return snapshotReadService_.getChannels();
    }

    std::vector<VdrChannel> getChannelsForBackend(
        const std::string& backendId) const
    {
        return snapshotReadService_.getChannelsForBackend(backendId);
    }

    std::vector<VdrEvent> getEvents() const
    {
        return getEventsForBackend("default");
    }

    std::vector<VdrEvent> getEventsForBackend(
        const std::string& backendId) const
    {
        if (searchTimerPreviewEpgCache_ == nullptr)
        {
            SearchTimerPreviewEpgInputContext::resetReady();
            return snapshotReadService_.getEventsForBackend(backendId);
        }

        // Do not sample cache readiness and its event generation in
        // separate locks: an EPG change can invalidate between the two.
        const auto read =
            searchTimerPreviewEpgCache_->readForBackend(backendId);
        SearchTimerPreviewEpgInputContext::setCacheStatus(
            read.status, backendId);

        if (read.events)
        {
            return *read.events;
        }

        return snapshotReadService_.getEventsForBackend(backendId);
    }

private:
    VdrSnapshotReadService& snapshotReadService_;
    SearchTimerPreviewEpgCache* searchTimerPreviewEpgCache_;
};

class ApiRouter
{
public:
    using RecordingMediaSessionHandler =
        std::function<ApiResponse(
            const std::string& body,
            const std::string& actorRef)>;
    using BrowserRecordingPlaybackHandler =
        std::function<ApiResponse(
            const std::string& requestTarget,
            const std::string& body,
            const std::string& actorRef,
            const std::string& authorizedBackendId)>;
    using DeviceRecordingPlaybackHandler =
        std::function<ApiResponse(
            const std::string& requestTarget,
            const std::string& body,
            const RequestSecurityContext& verifiedDevice)>;

    using PublicRecordingActionResolver =
        std::function<bool(const std::string&, const std::string&, VdrRecording&)>;

    void setPublicRecordingActionResolver(PublicRecordingActionResolver resolver)
    {
        // Reuse one persistent rec_ binding across all Recording owners.
        publicRecordingActionResolver_ = resolver;
        RecordingMarksApiRuntime::instance().setPublicRecordingResolver(resolver);
        RecordingCutApiRuntime::instance().setPublicRecordingResolver(
            std::move(resolver));
    }

    // Map a verified native cut result through the existing persistent
    // public Recording identity repository, not a second result-ID store.
    void setPublicRecordingEditedResultResolver(
        RecordingCutApiRuntime::PublicEditedRecordingIdResolver resolver)
    {
        RecordingCutApiRuntime::instance().setPublicEditedRecordingIdResolver(
            std::move(resolver));
    }

    using PublicRecordingFolderResolver =
        std::function<bool(const std::string&, const std::string&, std::string&)>;

    void setPublicRecordingFolderResolver(PublicRecordingFolderResolver resolver)
    {
        publicRecordingFolderResolver_ = std::move(resolver);
    }

    ApiRouter(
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
        ISearchTimerCommandExecutor* searchTimerCommandExecutor = nullptr,
        EpgSearchNativeFuzzyStaleProbeAdministrationController* nativeFuzzyStaleProbeAdministrationController = nullptr,
        EpgSearchNativeFuzzyOperatorRefreshController* nativeFuzzyOperatorRefreshController = nullptr,
        SearchTimerDiscoveryController* searchTimerDiscoveryController = nullptr,
        SearchTimerAutomationPreviewController* searchTimerAutomationPreviewController = nullptr,
        SearchTimerPreviewEpgCacheRefreshController* searchTimerPreviewEpgCacheRefreshController = nullptr,
        IEpgCacheController* epgCacheController = nullptr,
        VdrChannelMoveController* vdrChannelMoveController = nullptr,
        VdrRecordingFolderController* vdrRecordingFolderController = nullptr);

    void setSearchTimerPreviewEpgCache(
        SearchTimerPreviewEpgCache* searchTimerPreviewEpgCache)
    {
        vdrSnapshotReadService_.setSearchTimerPreviewEpgCache(
            searchTimerPreviewEpgCache);
    }

    // Optional, read-only first-run progress for the existing backend health
    // response. Disabled by default: no new endpoint, mutation or permissions.
    using LocalBackendSetupStatusLookup = std::function<std::string()>;
    void setLocalBackendSetupStatusLookup(LocalBackendSetupStatusLookup lookup)
    {
        localBackendSetupStatusLookup_ = std::move(lookup);
    }

    void setRecordingMediaSessionHandler(
        RecordingMediaSessionHandler handler)
    {
        recordingMediaSessionHandler_ = std::move(handler);
    }

    void setBrowserRecordingPlaybackHandler(BrowserRecordingPlaybackHandler handler)
    {
        browserRecordingPlaybackHandler_ = std::move(handler);
    }

    ApiResponse handleBrowserRecordingPlayback(
        const std::string& requestTarget,
        const std::string& body,
        const std::string& actorRef,
        const std::string& authorizedBackendId)
    {
        if (browserRecordingPlaybackHandler_)
            return browserRecordingPlaybackHandler_(requestTarget, body, actorRef, authorizedBackendId);
        ApiResponse response;
        response.statusCode = 503;
        response.contentType = "application/json";
        response.headers["Cache-Control"] = "no-store";
        response.body = "{\"error\":{\"code\":\"media_session_runtime_unavailable\"}}";
        return response;
    }

    void setDeviceRecordingPlaybackHandler(DeviceRecordingPlaybackHandler handler)
    {
        deviceRecordingPlaybackHandler_ = std::move(handler);
    }

    ApiResponse handleDeviceRecordingPlayback(
        const std::string& requestTarget,
        const std::string& body,
        const RequestSecurityContext& verifiedDevice)
    {
        if (deviceRecordingPlaybackHandler_)
            return deviceRecordingPlaybackHandler_(
                requestTarget, body, verifiedDevice);
        ApiResponse response;
        response.statusCode = 503;
        response.headers["Cache-Control"] = "no-store";
        response.body = "{\"error\":{\"code\":\"device_playback_unavailable\"}}";
        return response;
    }

    void setDeviceLivePlaybackHandler(DeviceRecordingPlaybackHandler handler)
    {
        deviceLivePlaybackHandler_ = std::move(handler);
    }

    ApiResponse handleDeviceLivePlayback(
        const std::string& requestTarget,
        const std::string& body,
        const RequestSecurityContext& verifiedDevice)
    {
        if (deviceLivePlaybackHandler_)
            return deviceLivePlaybackHandler_(
                requestTarget, body, verifiedDevice);
        ApiResponse response;
        response.statusCode = 503;
        response.headers["Cache-Control"] = "no-store";
        response.body = "{\"error\":{\"code\":\"device_live_unavailable\"}}";
        return response;
    }

    ApiResponse getEpgArtwork(
        const std::string& backendId,
        const std::string& channelId,
        const std::string& eventId) const
    {
        if (epgCacheController_ == nullptr)
        {
            ApiResponse response;
            response.statusCode = 503;
            response.contentType = "application/json";
            response.body = "{\"error\":\"epg cache unavailable\"}";
            return response;
        }

        return epgCacheController_->getArtwork(
            backendId,
            channelId,
            eventId);
    }

    // M2: the existing EPG metadata owner selects primary TVScraper
    // preferred artwork and the persisted managed series fallback.
    ApiResponse getEpgPreferredArtwork(
        const std::string& backendId,
        const std::string& channelId,
        const std::string& eventId) const
    {
        if (epgCacheController_ == nullptr)
        {
            ApiResponse response;
            response.statusCode = 503;
            response.contentType = "application/json";
            response.body = "{\"error\":\"epg metadata artwork unavailable\"}";
            return response;
        }
        return epgCacheController_->getMetadataImage(
            backendId, channelId, eventId, "preferred", 0);
    }

    // Genre cards use the same persisted portrait selection as the legacy
    // Genre controller, not an arbitrary client-supplied image kind/index.
    ApiResponse getEpgGenreArtwork(
        const std::string& backendId, const std::string& channelId,
        const std::string& eventId) const
    {
        const auto poster = GenreBrowserApiRuntime::instance().epgPortraitArtwork(
            backendId, channelId, eventId);
        if (poster.available && epgCacheController_ != nullptr)
            return epgCacheController_->getMetadataImage(
                backendId, channelId, eventId, poster.kind, poster.imageIndex);
        return getEpgArtwork(backendId, channelId, eventId);
    }

    // Called only after the normal authenticated GET admission.
    std::shared_ptr<BrowserLiveEventSubscription> subscribeBrowserLive(
        const std::string& lastEventId) const;

    ApiResponse handleGet(
        const std::string& path,
        const std::string& lastEventId = "",
        std::shared_future<std::string>* deferredLiveRead = nullptr,
        DeferredProviderRead* deferredProviderRead = nullptr);

    ApiResponse handlePost(
        const std::string& path,
        const std::string& body,
        const std::string& ifMatch = "",
        const std::string& requestId = "",
        const std::string& correlationId = "",
        DeferredCacheRefresh* deferredCacheRefresh = nullptr);

    void setCacheRefreshScheduler(CacheRefreshScheduler scheduler,
        std::string legacyEpgBackend = {})
    {
        cacheRefreshScheduler_ = std::move(scheduler);
        legacyEpgBackend_ = std::move(legacyEpgBackend);
    }

    ApiResponse handleClientGet(
        const std::string& requestTarget,
        const std::string& actorRef = "",
        const std::string& clientRef = "",
        const std::string& requestRef = "",
        const std::string& correlationRef = "",
        const std::string& ifNoneMatch = "",
        const std::string& authorizedBackendRef = "",
        const std::vector<std::string>& authorizedBackendRefs = {},
        const std::string& pairingToken = "",
        const std::string& lastEventId = "",
        bool browserAuthenticated = false,
        MediaShrinkPlanApiRuntime::DeferredReviewBody* deferredReview = nullptr,
        std::shared_future<std::string>* deferredLiveRead = nullptr,
        DeferredProviderRead* deferredProviderRead = nullptr)
    {
        ApiResponse response;

        if (isBrowserEventStreamTarget(requestTarget))
            return handleBrowserEventStream(requestTarget, actorRef, lastEventId,
                requestRef, correlationRef, "GET");

        if (isBrowserBackendSelectorTarget(requestTarget))
            return handleBrowserBackendSelector(requestTarget, actorRef,
                requestRef, correlationRef, "GET");

        if (isBrowserEpgCacheTarget(requestTarget))
            return handleBrowserEpgCacheRead(requestTarget, actorRef,
                requestRef, correlationRef, "GET");

        if (isPublicBackendSnapshotTarget(requestTarget))
            return handlePublicBackendSnapshot(requestTarget, actorRef,
                authorizedBackendRefs, requestRef, correlationRef, "GET");

        if (MediaCheckApiRuntime::instance().tryHandleGet(
                requestTarget, actorRef, authorizedBackendRef,
                authorizedBackendRefs, response))
        {
            return response;
        }

        if (MediaShrinkPlanApiRuntime::instance().tryHandleGet(
                requestTarget, actorRef, authorizedBackendRef,
                authorizedBackendRefs, response, deferredReview))
        {
            return response;
        }

        // Native Recording edit handlers run before Public-v1's catch-all.
        if (RecordingCutApiRuntime::instance().tryHandleGet(
                requestTarget,
                response))
        {
            return response;
        }

        if (RecordingMarksApiRuntime::instance().tryHandleGet(
                requestTarget,
                response))
        {
            return response;
        }

        // The existing metadata owner serves Public-v1 Genre reads before
        // the general Public-v1 fallback and receives the admitted scope.
        ManualRecordingMetadataApiRuntime::instance().registerController(
            metadataController_);
        if (ManualRecordingMetadataApiRuntime::instance().tryHandleGet(
                requestTarget, response, authorizedBackendRefs))
        {
            return response;
        }

        // Reuse the existing TMDB artwork owner within the
        // explicitly authorized backend scope.
        {
            const std::string prefix = "/api/v1/backends/";
            const std::string suffix = "/metadata/artwork";
            const auto query = requestTarget.find('?');
            const auto path = requestTarget.substr(0, query);

            if (path.compare(0, prefix.size(), prefix) == 0 &&
                path.size() > prefix.size() + suffix.size() &&
                path.compare(path.size() - suffix.size(),
                             suffix.size(), suffix) == 0)
            {
                const auto backendId = path.substr(
                    prefix.size(),
                    path.size() - prefix.size() - suffix.size());

                if (!actorRef.empty() &&
                    !backendId.empty() &&
                    backendId != "*" &&
                    authorizedBackendRef == backendId &&
                    authorizedBackendRefs.size() == 1U &&
                    authorizedBackendRefs.front() == backendId)
                {
                    const auto target =
                        "/api/backends/" + backendId +
                        "/settings/series-artwork/candidate-image" +
                        (query == std::string::npos
                            ? std::string()
                            : requestTarget.substr(query));

                    if (SeriesArtworkSettingsApiRuntime::instance()
                            .tryHandleGet(target, response))
                    {
                        // Same bounded private image policy as recording
                        // artwork, only after the existing actor/backend
                        // authorization and successful materialization.
                        if (response.statusCode == 200 && !response.body.empty() &&
                            (response.contentType == "image/jpeg" ||
                             response.contentType == "image/png" ||
                             response.contentType == "image/webp"))
                        {
                            response.headers.emplace("Cache-Control", "private, max-age=300");
                            response.headers.emplace("X-Content-Type-Options", "nosniff");
                        }
                        return response;
                    }
                }

                response.statusCode = 403;
                response.contentType = "application/json";
                response.body =
                    R"({"error":"metadata_artwork_scope_denied"})";
                return response;
            }
        }

        if (PublicApiRuntime::instance().tryHandleGet(
                requestTarget,
                actorRef,
                requestRef,
                correlationRef,
                response,
                ifNoneMatch,
                authorizedBackendRef,
                authorizedBackendRefs,
                pairingToken,
                browserAuthenticated))
        {
            return response;
        }

        if (LegacyOsdApiRuntime::instance().tryHandleGet(
                requestTarget,
                response,
                actorRef,
                clientRef))
        {
            return response;
        }

        if (HbbtvApiRuntime::instance().tryHandleGet(
                requestTarget,
                response,
                actorRef,
                clientRef,
                cacheRefreshScheduler_,
                deferredProviderRead))
        {
            return response;
        }

        if (TeletextApiRuntime::instance().tryHandleGet(
                requestTarget,
                response))
        {
            return response;
        }

        if (RecordingSeriesHierarchyApiRuntime::instance().tryHandleGet(
                requestTarget,
                response))
        {
            return response;
        }

        if (MediaTranscodeSettingsApiRuntime::instance().tryHandleGet(
                requestTarget,
                response, actorRef))
        {
            return response;
        }

        if (SeriesArtworkSettingsApiRuntime::instance().tryHandleGet(
                requestTarget,
                response))
        {
            return response;
        }

        if (LiveRemoteApiRuntime::instance().tryHandleGet(
                requestTarget, response, cacheRefreshScheduler_, deferredProviderRead))
        {
            return response;
        }

        if (GlobalSearchApiRuntime::instance().tryHandleGet(
                requestTarget,
                response))
        {
            return response;
        }

        if (GenreBrowserApiRuntime::instance().tryHandleGet(
                requestTarget,
                response))
        {
            return response;
        }

        // Preserve the existing canonical route spelling for the Public-v1
        // inventory; query strings do not create additional endpoints.
        if (!lastEventId.empty() &&
            requestTarget.substr(0, requestTarget.find('?')) == "/api/vdr/live")
            return handleGet(requestTarget, lastEventId);
        if (deferredLiveRead || deferredProviderRead)
            return handleGet(requestTarget, "", deferredLiveRead, deferredProviderRead);
        return handleGet(requestTarget);
    }

    ApiResponse handleClientDelete(
        const std::string& target,
        const std::string& actorRef,
        const std::string& requestId,
        const std::string& correlationId,
        const std::string& ifMatch,
        const std::string& idempotencyKey,
        const std::string& backendId)
    {
        ApiResponse response;
        if (isBrowserEventStreamTarget(target))
            return handleBrowserEventStream(target, "", "", requestId, correlationId, "DELETE");
        if (isBrowserBackendSelectorTarget(target))
            return handleBrowserBackendSelector(target, "", requestId, correlationId, "DELETE");

        if (isBrowserEpgCacheTarget(target))
            return handleBrowserEpgCacheRead(target, "",
                requestId, correlationId, "DELETE");
        if (PublicApiRuntime::instance().tryHandleDelete(
                target, actorRef, requestId, correlationId,
                ifMatch, idempotencyKey, backendId, response))
            return response;
        return handleClientUnsupportedMethod(
            "DELETE", target, requestId, correlationId);
    }

    ApiResponse handleClientUnsupportedMethod(
        const std::string& method,
        const std::string& requestTarget,
        const std::string& requestRef = "",
        const std::string& correlationRef = "")
    {
        ApiResponse response;

        if (isBrowserEventStreamTarget(requestTarget))
            return handleBrowserEventStream(requestTarget, "", "",
                requestRef, correlationRef, method);

        if (isBrowserBackendSelectorTarget(requestTarget))
            return handleBrowserBackendSelector(requestTarget, "",
                requestRef, correlationRef, method);

        if (isBrowserEpgCacheTarget(requestTarget))
            return handleBrowserEpgCacheRead(requestTarget, "",
                requestRef, correlationRef, method);

        if (isPublicBackendSnapshotTarget(requestTarget))
            return handlePublicBackendSnapshot(requestTarget, "", {},
                requestRef, correlationRef, method);

        if (PublicApiRuntime::instance().tryHandleUnsupportedMethod(
                method,
                requestTarget,
                requestRef,
                correlationRef,
                response))
        {
            return response;
        }

        response.statusCode = 405;
        response.contentType = "application/json";
        response.body = "{\"error\":\"method not allowed\"}";
        return response;
    }

    ApiResponse handleClientPost(
        const std::string& requestTarget,
        const std::string& body,
        const std::string& actorRef = "",
        const std::string& clientRef = "",
        const std::string& correlationRef = "",
        const std::string& requestRef = "",
        const std::string& ifMatch = "",
        const std::string& idempotencyKey = "",
        const std::string& contentType = "",
        const std::string& authorizedBackendRef = "",
        const std::string& pairingToken = "",
        DeferredCacheRefresh* deferredCacheRefresh = nullptr)
    {
        ApiResponse response;

        if (isBrowserEventStreamTarget(requestTarget))
            return handleBrowserEventStream(requestTarget, "", "",
                requestRef, correlationRef, "POST");

        if (isBrowserBackendSelectorTarget(requestTarget))
            return handleBrowserBackendSelector(requestTarget, "",
                requestRef, correlationRef, "POST");

        if (isBrowserEpgCacheTarget(requestTarget))
            return handleBrowserEpgCacheRead(requestTarget, "",
                requestRef, correlationRef, "POST");

        if (isPublicBackendSnapshotTarget(requestTarget))
            return handlePublicBackendSnapshot(requestTarget, "", {},
                requestRef, correlationRef, "POST");

        if (MediaCheckApiRuntime::instance().tryHandlePost(
                requestTarget, body, actorRef, authorizedBackendRef,
                contentType, response))
        {
            return response;
        }

        if (MediaShrinkPlanApiRuntime::instance().tryHandlePost(
                requestTarget, body, actorRef, authorizedBackendRef,
                contentType, response, idempotencyKey))
        {
            return response;
        }

        // Register the existing MetadataController before the Public-v1
        // metadata resolver can dispatch to its read-only façade.
        ManualRecordingMetadataApiRuntime::instance().registerController(
            metadataController_);
        PublicApiRuntime::instance().registerMetadataResolveCallback(
            [](const std::string& backendId,
               const std::string& body,
               const std::string& actorRef) {
                ApiResponse resolved;
                ManualRecordingMetadataApiRuntime::instance()
                    .resolveReadOnly(backendId, body, actorRef, resolved);
                return resolved;
            });

        // Reuse the protected, native Marks/Cut runtimes for public paths.
        if (RecordingCutApiRuntime::instance().tryHandlePost(
                requestTarget,
                body,
                response))
        {
            return response;
        }

        if (RecordingMarksApiRuntime::instance().tryHandlePost(
                requestTarget,
                body,
                response))
        {
            return response;
        }

        if (requestTarget.substr(0, requestTarget.find('?')) ==
            "/api/v1/channels/actions/move")
        {
            return handlePublicChannelMove(requestTarget, body, actorRef,
                authorizedBackendRef, requestRef, correlationRef);
        }

        if (requestTarget.substr(0, requestTarget.find('?')) ==
            "/api/v1/search-timers/preview-cache/refresh")
        {
            return handlePublicSearchTimerPreviewCacheRefresh(
                requestTarget, body, actorRef, authorizedBackendRef,
                requestRef, correlationRef);
        }

        if (PublicApiRuntime::instance().tryHandlePost(
                requestTarget,
                requestRef,
                correlationRef,
                response,
                body,
                actorRef,
                ifMatch,
                idempotencyKey,
                contentType,
                authorizedBackendRef,
                pairingToken))
        {
            return response;
        }

        if (LegacyOsdApiRuntime::instance().tryHandlePost(
                requestTarget,
                body,
                actorRef,
                clientRef,
                correlationRef,
                response))
        {
            return response;
        }

        if (HbbtvApiRuntime::instance().tryHandlePost(
                requestTarget,
                body,
                actorRef,
                clientRef,
                correlationRef,
                response))
        {
            return response;
        }

        if (requestTarget == "/api/media/sessions")
        {
            if (!recordingMediaSessionHandler_)
            {
                response.statusCode = 503;
                response.contentType = "application/json";
                response.headers["Cache-Control"] = "no-store";
                response.body =
                    "{\"error\":{\"code\":\"media_session_runtime_unavailable\"}}";
                return response;
            }

            return recordingMediaSessionHandler_(body, actorRef);
        }

        if (ContinueWatchingApiRuntime::instance().tryHandlePost(
                requestTarget,
                body,
                actorRef,
                response))
        {
            return response;
        }

        if (ManualRecordingMetadataApiRuntime::instance().tryHandlePost(
                requestTarget,
                body,
                actorRef,
                response,
                authorizedBackendRef,
                contentType))
        {
            return response;
        }

        if (RecordingSeriesHierarchyApiRuntime::instance().tryHandlePost(
                requestTarget,
                body,
                actorRef,
                response,
                authorizedBackendRef,
                contentType))
        {
            return response;
        }

        if (MediaTranscodeSettingsApiRuntime::instance().tryHandlePost(
                requestTarget,
                body,
                response, actorRef, idempotencyKey))
        {
            return response;
        }

        if (SeriesArtworkSettingsApiRuntime::instance().tryHandlePost(
                requestTarget,
                body,
                response))
        {
            return response;
        }

        if (LiveRemoteApiRuntime::instance().tryHandlePost(
                requestTarget,
                body,
                response))
        {
            return response;
        }

        if (deferredCacheRefresh)
            return handlePost(requestTarget, body, ifMatch, requestRef, correlationRef,
                              deferredCacheRefresh);
        return handlePost(requestTarget, body, ifMatch,
                          requestRef, correlationRef);
    }

private:
    static bool isBrowserEventStreamTarget(const std::string& requestTarget);
    ApiResponse handleBrowserEventStream(
        const std::string& requestTarget, const std::string& actorRef,
        const std::string& lastEventId, const std::string& requestId,
        const std::string& correlationId, const std::string& method);
    static bool isBrowserBackendSelectorTarget(const std::string& requestTarget);
    ApiResponse handleBrowserBackendSelector(
        const std::string& requestTarget, const std::string& actorRef,
        const std::string& requestId, const std::string& correlationId,
        const std::string& method);
    static bool isBrowserEpgCacheTarget(const std::string& requestTarget);
    ApiResponse handleBrowserEpgCacheRead(
        const std::string& requestTarget, const std::string& actorRef,
        const std::string& requestId, const std::string& correlationId,
        const std::string& method);
    static bool isPublicBackendSnapshotTarget(const std::string& requestTarget);
    ApiResponse handlePublicBackendSnapshot(
        const std::string& requestTarget, const std::string& actorRef,
        const std::vector<std::string>& authorizedBackendIds,
        const std::string& requestId, const std::string& correlationId,
        const std::string& method);
    ApiResponse handlePublicChannelMove(
        const std::string& requestTarget, const std::string& body,
        const std::string& actorRef, const std::string& authorizedBackendId,
        const std::string& requestId, const std::string& correlationId);
    ApiResponse handlePublicSearchTimerPreviewCacheRefresh(
        const std::string& requestTarget, const std::string& body,
        const std::string& actorRef, const std::string& authorizedBackendId,
        const std::string& requestId, const std::string& correlationId);
    ApiResponse handlePublicRecordingAction(
        const std::string& body, bool execute,
        const std::string& ifMatch,
        const std::string& requestId,
        const std::string& correlationId);

    PublicRecordingActionResolver publicRecordingActionResolver_;
    PublicRecordingFolderResolver publicRecordingFolderResolver_;
    std::mutex publicRecordingWriteMutex_;
    DashboardController& dashboardController_;
    JobsController& jobsController_;
    RecordingsController& recordingsController_;
    MetadataController& metadataController_;
    VdrController& vdrController_;
    VdrRecordingQueryController& vdrRecordingQueryController_;
    SearchTimerPreviewSnapshotReadFacade vdrSnapshotReadService_;
    EpgController* epgController_;
    PersonController* personController_;
    RecordingPersonSearchController* recordingPersonSearchController_;
    BackendRegistryController& backendRegistryController_;
    CapabilityController& capabilityController_;
    RecordingActionValidationController& recordingActionValidationController_;
    RecordingActionExecutionController& recordingActionExecutionController_;
    RecordingActionPreviewController& recordingActionPreviewController_;
    VdrTimerActionController& vdrTimerActionController_;
    VdrTimerActionExecutorAdapterRegistry& vdrTimerActionExecutorAdapterRegistry_;
    RuntimeDiagnosticsController& runtimeDiagnosticsController_;
    SnapshotChangeFeedController& snapshotChangeFeedController_;
    SearchTimerController* searchTimerController_;
    SearchTimerDiscoveryController* searchTimerDiscoveryController_;
    SearchTimerAutomationPreviewController* searchTimerAutomationPreviewController_;
    SearchTimerPreviewEpgCacheRefreshController* searchTimerPreviewEpgCacheRefreshController_;
    IEpgCacheController* epgCacheController_;
    CacheRefreshScheduler cacheRefreshScheduler_;
    std::string legacyEpgBackend_;
    LiveTransportController& liveTransportController_;
    ISearchTimerCommandExecutor* searchTimerCommandExecutor_;
    EpgSearchNativeFuzzyStaleProbeAdministrationController* nativeFuzzyStaleProbeAdministrationController_;
    EpgSearchNativeFuzzyOperatorRefreshController* nativeFuzzyOperatorRefreshController_;
    VdrChannelMoveController* vdrChannelMoveController_;
    VdrRecordingFolderController* vdrRecordingFolderController_;
    LocalBackendSetupStatusLookup localBackendSetupStatusLookup_;
    RecordingMediaSessionHandler recordingMediaSessionHandler_;
    BrowserRecordingPlaybackHandler browserRecordingPlaybackHandler_;
    DeviceRecordingPlaybackHandler deviceRecordingPlaybackHandler_;
    DeviceRecordingPlaybackHandler deviceLivePlaybackHandler_;
};
