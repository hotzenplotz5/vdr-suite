#ifndef VDR_CHANGE_STATE_H
#define VDR_CHANGE_STATE_H

#include <string>

class VdrChangeState {
public:
    VdrChangeState();

    bool hasChangesComparedTo(const VdrChangeState& other) const;
    bool isEmpty() const;

    std::string bootId;
    long long statusVersion;
    long long channelsVersion;
    long long recordingsVersion;
    long long timersVersion;
    long long searchTimersVersion;
    long long eventsVersion;
    // Transport observation only, not a native counter or capability.
    // Keep the historical empty-state value for adapters without the
    // change-state endpoint while distinguishing a failed HTTP read.
    bool readAvailable = true;
};

#endif
