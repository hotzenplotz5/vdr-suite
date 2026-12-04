#pragma once

#include "IHttpClient.h"
#include "IVdrAdapter.h"
#include "VdrChannel.h"
#include "VdrConfig.h"
#include "VdrEvent.h"
#include "VdrEventQuery.h"
#include "VdrRecording.h"
#include "VdrStatus.h"
#include "VdrTimer.h"
#include "VdrTimerConflict.h"

#include <string>
#include <vector>

class RestfulApiVdrAdapter : public IVdrAdapter {
public:
    RestfulApiVdrAdapter(VdrConfig config, IHttpClient& httpClient);

    VdrStatus getStatus() const override;
    std::vector<VdrEvent> getEvents() const override;
    std::vector<VdrEvent> getEvents(const VdrEventQuery& query) const override;
    std::vector<VdrEvent> getEventsForRefresh(const VdrEventQuery& query) const override;
    std::vector<VdrChannel> getChannels() const override;
    std::vector<VdrTimer> getTimers() const override;
    VdrTimerConflictReport getTimerConflictReport() const override;
    std::vector<VdrRecording> getRecordings() const override;
    std::vector<VdrRecording> getRecordingsForRefresh() const override;
    VdrChangeState getChangeState() const override;

private:
    VdrConfig config_;
    IHttpClient& httpClient_;

    std::vector<VdrEvent> readEvents(const VdrEventQuery& query, bool refresh) const;
    std::vector<VdrRecording> readRecordings(bool refresh) const;
    static std::string buildEventsUrl(const VdrEventQuery& query);
};
