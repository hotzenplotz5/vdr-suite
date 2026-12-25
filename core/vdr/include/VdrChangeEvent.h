#ifndef VDR_CHANGE_EVENT_H
#define VDR_CHANGE_EVENT_H

#include <string>

enum class VdrChangeType {
    StatusChanged,
    ChannelsChanged,
    RecordingsChanged,
    RecordingMarksChanged,
    TimersChanged,
    SearchTimersChanged,
    EventsChanged,
    LiveOverlayChanged,
    HbbtvPresentationChanged,
    ContinueWatchingChanged,
    MediaImportSourcesChanged,
    EpgMetadataChanged,
    RecordingIndexChanged,
    MediaImportPreviewChanged,
    RecordingCutChanged,
    MediaCheckCompleted,
    MusicChanged,
    MusicPlaybackChanged,
    WeatherChanged,
    IptvChanged
};

class VdrChangeEvent {
public:
    explicit VdrChangeEvent(VdrChangeType type);

    VdrChangeType type() const;
    std::string typeName() const;

private:
    VdrChangeType type_;
};

#endif
