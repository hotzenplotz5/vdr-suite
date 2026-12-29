#pragma once

#include "CurlExternalArtworkHttpTransport.h"
#include "Database.h"
#include "EmbeddedRecordingCutRuntime.h"
#include "EmbeddedRecordingMarksRuntime.h"
#include "SuiteBridgeRecordingCutTransport.h"
#include "SuiteBridgeRecordingMarksModifyTransport.h"
#include "EpgArtworkEnrichmentService.h"
#include "EpgEventRepository.h"
#include "EpgCacheService.h"
#include "EpgSeriesArtworkFallbackRepository.h"
#include "EpgSeriesArtworkProviderCacheRepository.h"
#include "FilesystemSeriesArtworkFallbackMaterializer.h"
#include "IHttpClient.h"
#include "IVdrAdapter.h"
#include "PersistentEpgScraperMetadataResolver.h"
#include "PersistentSeriesArtworkFallbackResolver.h"
#include "PollingService.h"
#include "RecordingMarksChangeTracker.h"
#include "RestfulApiEventStreamClient.h"
#include "RestfulApiSearchTimerAdapter.h"
#include "SearchTimerPreviewEpgCacheRefreshService.h"
#include "SeriesArtworkBackendSettingsService.h"
#include "SeriesArtworkFallbackMaterializingResolver.h"
#include "SeriesArtworkFallbackResolver.h"
#include "SuiteBridgeEmbeddedAgentRuntime.h"
#include "SuiteBridgeEpgArtworkResolver.h"
#include "SuiteBridgeEpgMetadataResolver.h"
#include "SuiteBridgeHbbtvResolver.h"
#include "SuiteBridgeHbbtvPresentationResolver.h"
#include "SuiteBridgeHbbtvMediaResolver.h"
#include "SuiteBridgeHbbtvRuntimeResolver.h"
#include "SuiteBridgeLocalControlTransport.h"
#include "../../../addons/music/include/MusicRuntime.h"
#include "../../../addons/weather/include/WeatherRuntime.h"
#include "SuiteBridgeRecordingCutStateResolver.h"
#include "SuiteBridgeRecordingMarksResolver.h"
#include "SuiteBridgeRecordingMetadataResolver.h"
#include "SuiteBridgeSvdrpTransport.h"
#include "SuiteBridgeTeletextResolver.h"
#include "VdrRecordingNativeMetadataEnrichmentService.h"
#include "VdrRecordingNativeMetadataRepository.h"
#include "VdrService.h"
#include "VdrSnapshotBuilder.h"

#include <cstdint>
#include <chrono>
#include <memory>
#include <string>

struct BackendRuntimeContext
{
    std::string backendId;
    // The same VDR root already selected for Recording actions.
    std::string nativeRecordingInfoRoot;
    // Filesystem evidence is valid only for a provider on this host.
    bool recordingInventoryLocal = false;
    // Owned by the serial Recording cache worker; preserve the last committed
    // snapshot while an observed partial inventory is being retried.
    bool recordingInventoryDeferred = false;
    std::unique_ptr<vdrsuite::agent::SuiteBridgeRecordingCutTransport> embeddedCutTransport;
    std::unique_ptr<EmbeddedRecordingCutRuntime> embeddedCutRuntime;
    std::unique_ptr<vdrsuite::agent::SuiteBridgeRecordingMarksModifyTransport> embeddedMarksTransport;
    std::unique_ptr<EmbeddedRecordingMarksRuntime> embeddedMarksRuntime;

    std::unique_ptr<IHttpClient> httpClient;
    std::unique_ptr<IVdrAdapter> adapter;
    std::unique_ptr<VdrService> service;

    // Large EPG window reads are intentionally isolated from the normal
    // short-lived backend request path so timer/live/snapshot operations keep
    // their existing timeout behavior.
    std::unique_ptr<IHttpClient> epgHttpClient;
    std::unique_ptr<IVdrAdapter> epgAdapter;
    std::unique_ptr<VdrService> epgService;

    // Home/EPG cache reads use a dedicated SQLite connection so periodic
    // metadata writers on the primary runtime connection cannot stall them.
    std::unique_ptr<Database> epgReadDatabase;
    std::unique_ptr<EpgEventRepository> epgReadRepository;
    std::unique_ptr<RestfulApiSearchTimerAdapter> searchTimerAdapter;
    std::unique_ptr<VdrSnapshotBuilder> snapshotBuilder;
    std::unique_ptr<SearchTimerPreviewEpgCacheRefreshService> searchTimerPreviewEpgCacheRefreshService;
    std::unique_ptr<vdrsuite::agent::SuiteBridgeSvdrpTransport> suiteBridgeTransport;
    std::unique_ptr<vdrsuite::agent::SuiteBridgeLocalControlTransport>
        hbbtvLocalControlTransport;
    std::unique_ptr<vdrsuite::agent::SuiteBridgePrioritizedHbbtvTransport>
        hbbtvTransport;
    std::unique_ptr<vdrsuite::agent::SuiteBridgePrioritizedTeletextTransport>
        teletextTransport;
    std::unique_ptr<vdrsuite::agent::SuiteBridgeLocalControlTransport>
        providerLocalControlTransport;
    std::unique_ptr<vdrsuite::musicaddon::MusicRuntime> musicRuntime;
    std::unique_ptr<vdrsuite::weatheraddon::WeatherRuntime> weatherRuntime;
    // Serial Core-only SSE observation; no persistent weather cache.
    std::chrono::steady_clock::time_point weatherNextReadback{};
    std::uint64_t weatherChangeRevision=0;
    bool weatherObservedEnabled=false;
    std::string weatherLastFingerprint;
    // Serial Core owner only; provider callback increments the runtime hint.
    bool musicEventsStarted = false;
    std::uint64_t musicPublishedHint = 0;
    std::uint64_t musicPublishedCatalogHint = 0;
    std::unique_ptr<vdrsuite::agent::SuiteBridgePrioritizedArtworkTransport>
        epgArtworkTransport;
    std::unique_ptr<vdrsuite::agent::SuiteBridgePrioritizedMetadataTransport>
        epgMetadataTransport;
    std::unique_ptr<vdrsuite::agent::SuiteBridgePrioritizedRecordingMetadataTransport>
        recordingMetadataTransport;
    std::unique_ptr<vdrsuite::agent::SuiteBridgePrioritizedEpgTypeSnapshotTransport>
        epgTypeSnapshotTransport;
    std::unique_ptr<SuiteBridgeHbbtvResolver> hbbtvResolver;
    std::unique_ptr<SuiteBridgeHbbtvRuntimeResolver> hbbtvRuntimeResolver;
    std::unique_ptr<SuiteBridgeHbbtvPresentationResolver>
        hbbtvPresentationResolver;
    std::unique_ptr<SuiteBridgeHbbtvMediaResolver> hbbtvMediaResolver;
    std::unique_ptr<SuiteBridgeTeletextResolver> teletextResolver;
    std::unique_ptr<SuiteBridgeRecordingMarksResolver> recordingMarksResolver;
    std::unique_ptr<SuiteBridgeRecordingCutStateResolver> recordingCutStateResolver;
    std::unique_ptr<SuiteBridgeEpgArtworkResolver> epgArtworkResolver;
    std::unique_ptr<SuiteBridgeEpgMetadataResolver> epgScraperMetadataDelegate;
    std::unique_ptr<CurlExternalArtworkHttpTransport> epgExternalArtworkHttpTransport;
    std::unique_ptr<EpgSeriesArtworkProviderCacheRepository> epgSeriesArtworkProviderCacheRepository;
    std::unique_ptr<SeriesArtworkBackendSettingsService> epgSeriesArtworkSettingsService;
    std::unique_ptr<SeriesArtworkFallbackResolver> epgSeriesArtworkFallbackResolver;
    std::unique_ptr<FilesystemSeriesArtworkFallbackMaterializer> epgSeriesArtworkFallbackMaterializer;
    std::unique_ptr<SeriesArtworkFallbackMaterializingResolver> epgSeriesArtworkFallbackMaterializingResolver;
    std::unique_ptr<EpgSeriesArtworkFallbackRepository> epgSeriesArtworkFallbackRepository;
    std::unique_ptr<PersistentSeriesArtworkFallbackResolver> epgPersistentSeriesArtworkFallbackResolver;
    std::unique_ptr<PersistentEpgScraperMetadataResolver> epgScraperMetadataResolver;
    std::unique_ptr<EpgArtworkEnrichmentService> epgArtworkEnrichmentService;
    std::unique_ptr<VdrRecordingNativeMetadataRepository> recordingMetadataRepository;
    std::unique_ptr<SuiteBridgeRecordingMetadataResolver> recordingMetadataResolver;
    std::unique_ptr<VdrRecordingNativeMetadataEnrichmentService> recordingMetadataEnrichmentService;
    std::unique_ptr<EpgCacheService> epgCacheService;
    std::unique_ptr<PollingService> pollingService;
    std::unique_ptr<RestfulApiEventStreamClient> eventStreamClient;
    std::unique_ptr<vdrsuite::agent::SuiteBridgeEmbeddedAgentRuntime> suiteBridgeAgentRuntime;
    SuiteBridgeCounterChangeTracker recordingMarksChangeTracker;
    SuiteBridgeCounterChangeTracker recordingListChangeTracker;
    SuiteBridgeCounterChangeTracker recordingHandlerChangeTracker;
    bool recordingEditingSnapshotCurrent = false;
    std::string recordingEditingEpoch;
    bool recordingHandlerSnapshotCurrent = false;
    std::string recordingHandlerEpoch;

    ISuiteBridgeHbbtvTransport* effectiveHbbtvTransport()
    {
        if (hbbtvTransport)
            return hbbtvTransport.get();
        return suiteBridgeTransport.get();
    }

    SuiteBridgeHbbtvResolver* ensureHbbtvResolver()
    {
        ISuiteBridgeHbbtvTransport* const transport =
            effectiveHbbtvTransport();
        if (transport == nullptr)
            return nullptr;
        if (!hbbtvResolver) {
            hbbtvResolver =
                std::make_unique<SuiteBridgeHbbtvResolver>(*transport);
        }
        return hbbtvResolver.get();
    }

    SuiteBridgeHbbtvRuntimeResolver* ensureHbbtvRuntimeResolver()
    {
        ISuiteBridgeHbbtvTransport* const transport =
            effectiveHbbtvTransport();
        if (transport == nullptr)
            return nullptr;
        if (!hbbtvRuntimeResolver) {
            hbbtvRuntimeResolver =
                std::make_unique<SuiteBridgeHbbtvRuntimeResolver>(*transport);
        }
        return hbbtvRuntimeResolver.get();
    }

    SuiteBridgeHbbtvPresentationResolver* ensureHbbtvPresentationResolver()
    {
        ISuiteBridgeHbbtvTransport* const transport =
            effectiveHbbtvTransport();
        if (transport == nullptr)
            return nullptr;
        if (!hbbtvPresentationResolver) {
            hbbtvPresentationResolver =
                std::make_unique<SuiteBridgeHbbtvPresentationResolver>(
                    *transport);
        }
        return hbbtvPresentationResolver.get();
    }

    SuiteBridgeHbbtvMediaResolver* ensureHbbtvMediaResolver()
    {
        ISuiteBridgeHbbtvTransport* const transport =
            effectiveHbbtvTransport();
        if (transport == nullptr)
            return nullptr;
        if (!hbbtvMediaResolver) {
            hbbtvMediaResolver =
                std::make_unique<SuiteBridgeHbbtvMediaResolver>(*transport);
        }
        return hbbtvMediaResolver.get();
    }

    SuiteBridgeTeletextResolver* ensureTeletextResolver()
    {
        ISuiteBridgeTeletextTransport* const transport =
            teletextTransport
                ? static_cast<ISuiteBridgeTeletextTransport*>(
                    teletextTransport.get())
                : static_cast<ISuiteBridgeTeletextTransport*>(
                    suiteBridgeTransport.get());
        if (transport == nullptr)
            return nullptr;
        if (!teletextResolver) {
            teletextResolver =
                std::make_unique<SuiteBridgeTeletextResolver>(*transport);
        }
        return teletextResolver.get();
    }

    SuiteBridgeRecordingMarksResolver* ensureRecordingMarksResolver()
    {
        if (!suiteBridgeTransport) {
            return nullptr;
        }
        if (!recordingMarksResolver) {
            recordingMarksResolver =
                std::make_unique<SuiteBridgeRecordingMarksResolver>(
                    *suiteBridgeTransport);
        }
        return recordingMarksResolver.get();
    }

    SuiteBridgeRecordingCutStateResolver* ensureRecordingCutStateResolver()
    {
        if (!suiteBridgeTransport) {
            return nullptr;
        }
        if (!recordingCutStateResolver) {
            recordingCutStateResolver =
                std::make_unique<SuiteBridgeRecordingCutStateResolver>(
                    *suiteBridgeTransport);
        }
        return recordingCutStateResolver.get();
    }

    std::int64_t epgTypeSnapshotFrom = 0;
    std::int64_t epgTypeSnapshotUntil = 0;
    std::uint64_t epgTypeSnapshotOffset = 0;
    bool epgTypeSnapshotComplete = true;
    bool epgTypeSnapshotSupported = true;
    std::chrono::steady_clock::time_point epgTypeSnapshotRetryAt{};
    std::chrono::seconds epgTypeSnapshotRetryDelay{5};
};