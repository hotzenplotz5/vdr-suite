#include "VdrChangeEvent.h"

VdrChangeEvent::VdrChangeEvent(VdrChangeType type)
    : type_(type)
{
}

VdrChangeType VdrChangeEvent::type() const
{
    return type_;
}

std::string VdrChangeEvent::typeName() const
{
    switch (type_) {
    case VdrChangeType::StatusChanged:
        return "StatusChanged";
    case VdrChangeType::ChannelsChanged:
        return "ChannelsChanged";
    case VdrChangeType::RecordingsChanged:
        return "RecordingsChanged";
    case VdrChangeType::RecordingMarksChanged:
        return "RecordingMarksChanged";
    case VdrChangeType::RecordingCutChanged:
        return "RecordingCutChanged";
    case VdrChangeType::ContinueWatchingChanged:
        return "ContinueWatchingChanged";
    case VdrChangeType::MediaCheckCompleted:
        return "MediaCheckCompleted";
    case VdrChangeType::RecordingIndexChanged:
        return "RecordingIndexChanged";
    case VdrChangeType::MediaImportPreviewChanged:
        return "MediaImportPreviewChanged";
    case VdrChangeType::MediaImportSourcesChanged:
        return "MediaImportSourcesChanged";
    case VdrChangeType::TimersChanged:
        return "TimersChanged";
    case VdrChangeType::SearchTimersChanged:
        return "SearchTimersChanged";
    case VdrChangeType::EpgMetadataChanged:
        return "EpgMetadataChanged";
    case VdrChangeType::EventsChanged:
        return "EventsChanged";
    case VdrChangeType::LiveOverlayChanged:
        return "LiveOverlayChanged";
    case VdrChangeType::MusicChanged:
        return "MusicChanged";
    case VdrChangeType::MusicPlaybackChanged:
        return "MusicPlaybackChanged";
    case VdrChangeType::WeatherChanged:
        return "WeatherChanged";
    case VdrChangeType::IptvChanged:
        return "IptvChanged";
    case VdrChangeType::HbbtvPresentationChanged:
        return "HbbtvPresentationChanged";
    }

    return "Unknown";
}
