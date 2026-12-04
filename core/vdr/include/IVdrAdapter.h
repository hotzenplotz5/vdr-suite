#pragma once

#include "VdrChangeState.h"
#include "VdrChannel.h"
#include "VdrEvent.h"
#include "VdrEventQuery.h"
#include "VdrRecording.h"
#include "VdrStatus.h"
#include "VdrTimer.h"
#include "VdrTimerConflict.h"

#include <vector>

class IVdrAdapter {
public:
    virtual ~IVdrAdapter() = default;

    virtual VdrStatus getStatus() const = 0;
    virtual std::vector<VdrEvent> getEvents() const = 0;
    virtual std::vector<VdrEvent> getEvents(const VdrEventQuery& query) const = 0;
    // A refresh owner must distinguish failed acquisition from an empty
    // authoritative result. Compatibility adapters retain their old read.
    virtual std::vector<VdrEvent> getEventsForRefresh(const VdrEventQuery& query) const
    {
        return getEvents(query);
    }
    virtual std::vector<VdrChannel> getChannels() const = 0;
    virtual std::vector<VdrTimer> getTimers() const = 0;
    virtual VdrTimerConflictReport getTimerConflictReport() const
    {
        return {};
    }
    virtual std::vector<VdrRecording> getRecordings() const = 0;
    // Cache refresh must distinguish provider failure from an empty inventory.
    virtual std::vector<VdrRecording> getRecordingsForRefresh() const
    {
        return getRecordings();
    }
    virtual VdrChangeState getChangeState() const = 0;
};
