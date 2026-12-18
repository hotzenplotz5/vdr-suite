#include "SnapshotChangeFeedService.h"

#include "SearchTimerPreviewEpgCacheChangeInvalidator.h"

#include <algorithm>

static std::string domainNameForChangeType(VdrChangeType type)
{
    switch (type) {
    case VdrChangeType::StatusChanged:
        return "status";
    case VdrChangeType::ChannelsChanged:
        return "channels";
    case VdrChangeType::RecordingsChanged:
        return "recordings";
    case VdrChangeType::RecordingMarksChanged:
        return "recordingMarks";
    case VdrChangeType::RecordingCutChanged:
        return "recordingCut";
    case VdrChangeType::ContinueWatchingChanged:
        return "continueWatching";
    case VdrChangeType::MediaCheckCompleted:
        return "mediaCheck";
    case VdrChangeType::RecordingIndexChanged:
        return "recordingIndex";
    case VdrChangeType::MediaImportPreviewChanged:
        return "mediaImportPreview";
    case VdrChangeType::MediaImportSourcesChanged:
        return "mediaImportSources";
    case VdrChangeType::TimersChanged:
        return "timers";
    case VdrChangeType::SearchTimersChanged:
        return "searchtimers";
    case VdrChangeType::EpgMetadataChanged:
        return "epgMetadata";
    case VdrChangeType::EventsChanged:
        return "events";
    case VdrChangeType::LiveOverlayChanged:
        return "liveOverlay";
    case VdrChangeType::MusicChanged:
    case VdrChangeType::MusicPlaybackChanged:
        return "music";
    case VdrChangeType::WeatherChanged:
        return "weather";
    case VdrChangeType::IptvChanged:
        return "iptv";
    case VdrChangeType::HbbtvPresentationChanged:
        return "hbbtvPresentation";
    }

    return "";
}

SnapshotChangeFeedEntry SnapshotChangeFeedService::createEntry(
    int sequenceNumber,
    int snapshotGeneration,
    const std::vector<VdrChangeEvent>& changeEvents,
    const std::string& backendId,
    const std::vector<std::string>& recordingNativeIds) const
{
    std::vector<std::string> changedDomains;

    for (const auto& event : changeEvents) {
        const std::string domain = domainNameForChangeType(event.type());

        if (!domain.empty() &&
            std::find(changedDomains.begin(), changedDomains.end(), domain) == changedDomains.end()) {
            changedDomains.push_back(domain);
        }

        // Keep the legacy music domain for existing clients. A catalog
        // marker always wins when both classifications are coalesced.
        const char* musicMarker=event.type()==VdrChangeType::MusicChanged?"musicCatalog":
            event.type()==VdrChangeType::MusicPlaybackChanged?"musicPlayback":nullptr;
        if(musicMarker&&std::find(changedDomains.begin(),changedDomains.end(),musicMarker)==changedDomains.end())
            changedDomains.push_back(musicMarker);

        if ((event.type() == VdrChangeType::StatusChanged ||
             event.type() == VdrChangeType::ChannelsChanged ||
             event.type() == VdrChangeType::TimersChanged ||
             event.type() == VdrChangeType::EventsChanged) &&
            std::find(changedDomains.begin(), changedDomains.end(), "liveOverlay") == changedDomains.end()) {
            changedDomains.push_back("liveOverlay");
        }
    }

    return SnapshotChangeFeedEntry(
        sequenceNumber,
        snapshotGeneration,
        changedDomains,
        backendId,
        recordingNativeIds);
}

SnapshotChangeFeed SnapshotChangeFeedService::createFeed(
    int sequenceNumber,
    int snapshotGeneration,
    const std::vector<VdrChangeEvent>& changeEvents,
    const std::string& backendId,
    const std::vector<std::string>& recordingNativeIds) const
{
    SnapshotChangeFeed feed;

    const auto entry = createEntry(
        sequenceNumber,
        snapshotGeneration,
        changeEvents,
        backendId,
        recordingNativeIds);

    if (entry.hasChanges()) {
        feed.addEntry(entry);
    }

    return feed;
}

void SnapshotChangeFeedService::appendChanges(
    SnapshotChangeFeed& feed,
    int snapshotGeneration,
    const std::vector<VdrChangeEvent>& changeEvents,
    const std::string& backendId,
    const std::vector<std::string>& recordingNativeIds) const
{
    SearchTimerPreviewEpgCacheChangeInvalidator::invalidateRegisteredRuntimeCacheForChangeEvents(
        backendId,
        changeEvents);

    const int nextSequenceNumber = feed.latestSequenceNumber() + 1;
    const auto entry = createEntry(nextSequenceNumber, snapshotGeneration, changeEvents, backendId, recordingNativeIds);

    if (entry.hasChanges()) {
        feed.addEntry(entry);
    }
}
