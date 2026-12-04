#pragma once

#include "VdrRecording.h"

#include <string>
#include <vector>

class RestfulApiRecordingMapper {
public:
    static std::vector<VdrRecording> parseRecordings(const std::string& json);
    // The authoritative cache refresh must distinguish invalid inventory from an empty one.
    static std::vector<VdrRecording> parseRecordingsForRefresh(const std::string& json);
};
