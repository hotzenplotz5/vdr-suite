#pragma once

#include "IVdrAdapter.h"
#include "IRuntimeLogger.h"
#include "RuntimeLogEntry.h"
#include "RuntimeLogLevel.h"
#include "VdrChangeState.h"
#include "VdrChannel.h"
#include "VdrEvent.h"
#include "VdrEventQuery.h"
#include "VdrRecording.h"
#include "VdrStatus.h"
#include "VdrTimer.h"
#include "VdrTimerConflict.h"

#include <string>
#include <vector>

class VdrService
{
public:
    explicit VdrService(IVdrAdapter& adapter, IRuntimeLogger* logger = nullptr);

    VdrStatus getStatus() const;
    std::vector<VdrChannel> getChannels() const;
    std::vector<VdrEvent> getEvents() const;
    std::vector<VdrEvent> getEvents(const VdrEventQuery& query) const;
    std::vector<VdrEvent> getEventsForRefresh(const VdrEventQuery& query) const;
    std::vector<VdrTimer> getTimers() const;
    VdrTimerConflictReport getTimerConflictReport() const;
    std::vector<VdrRecording> getRecordings() const;
    std::vector<VdrRecording> getRecordingsForRefresh() const;
    VdrChangeState getChangeState() const;

private:
    IVdrAdapter& adapter_;
    IRuntimeLogger* logger_;

    void log(RuntimeLogLevel level, const std::string& message) const;
};
