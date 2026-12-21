#include "SnapshotRefreshPlanner.h"

SnapshotRefreshPlanner::SnapshotRefreshPlanner()
    : refreshPolicy_()
{
}

SnapshotRefreshPlanner::SnapshotRefreshPlanner(DomainRefreshPolicy refreshPolicy)
    : refreshPolicy_(refreshPolicy)
{
}

SnapshotUpdatePlan SnapshotRefreshPlanner::createPlan(
    const std::vector<VdrChangeEvent>& changeEvents) const
{
    SnapshotUpdatePlan plan;

    for (const auto& event : changeEvents) {
        switch (event.type()) {
        case VdrChangeType::StatusChanged:
            if (refreshPolicy_.allowsAutomaticFullRefresh(RefreshDomain::Status)) {
                plan.markStatusRefresh();
            }
            break;
        case VdrChangeType::ChannelsChanged:
            if (refreshPolicy_.allowsAutomaticFullRefresh(RefreshDomain::Channels)) {
                plan.markChannelsRefresh();
            }
            break;
        case VdrChangeType::RecordingsChanged:
            if (refreshPolicy_.allowsAutomaticFullRefresh(RefreshDomain::Recordings)) {
                plan.markRecordingsRefresh();
            }
            break;
        case VdrChangeType::EpgMetadataChanged:
            // Materialized detail data is a narrow presentation invalidation.
            // It never refreshes VDR snapshot domains.
            break;
        case VdrChangeType::MediaCheckCompleted:
            // Completed reports are actor-authorized independent readbacks.
            break;
        case VdrChangeType::RecordingIndexChanged:
            // Playback index readiness is an independent narrow readback.
            break;
        case VdrChangeType::MediaImportPreviewChanged:
        case VdrChangeType::MediaImportSourcesChanged:
            // Narrow invalidation for the authorized Media Import catalog.
            // Never schedule a VDR snapshot refresh for filesystem sources.
            break;
        case VdrChangeType::ContinueWatchingChanged:
            // Actor-owned playback progress is stored independently of VDR
            // snapshots; this narrow hint must not trigger a VDR refresh.
            break;
        case VdrChangeType::RecordingCutChanged:
        case VdrChangeType::RecordingMarksChanged:
            // Recording marks are resolved independently from the cached
            // recording snapshot. Their change event is a narrow SSE hint and
            // must not trigger recording-domain refresh work.
            break;
        case VdrChangeType::TimersChanged:
            if (refreshPolicy_.allowsAutomaticFullRefresh(RefreshDomain::Timers)) {
                plan.markTimersRefresh();
            }
            break;
        case VdrChangeType::SearchTimersChanged:
            plan.markSearchTimersRefresh();
            break;
        case VdrChangeType::EventsChanged:
            if (refreshPolicy_.allowsAutomaticFullRefresh(RefreshDomain::Events)) {
                plan.markEventsRefresh();
            } else if (refreshPolicy_.requiresSelectiveRefresh(RefreshDomain::Events)) {
                VdrEventQuery query;
                query.channelEventLimit = 2;
                plan.markSelectiveEventRefresh(query);
            }
            break;
        case VdrChangeType::IptvChanged:
            // IPTV has its own generation-scoped catalog and change feed.
            break;
        case VdrChangeType::WeatherChanged:
            // Optional weather snapshot only, never VDR media/EPG refresh.
            break;
        case VdrChangeType::MusicChanged:
        case VdrChangeType::MusicPlaybackChanged:
            // Native Music hints invalidate the optional Music read model only.
            // No VDR snapshot, EPG or recordings refresh is needed.
            break;
        case VdrChangeType::HbbtvPresentationChanged:
            // HbbTV presentation has its own narrow SSE readback.
            break;
        case VdrChangeType::LiveOverlayChanged:
            // The live overlay is a separately resolved read model. Its change
            // event tells SSE clients to reload /api/vdr/live/overlay and must
            // not trigger work against the cached VDR snapshot domains.
            break;
        }
    }

    return plan;
}
