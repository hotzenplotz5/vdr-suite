#include "DaemonRecordingCutReconciliation.h"
#include "RecordingEditingReconciliationSchedule.h"

#include <cassert>
#include <string>

int main()
{
    RecordingEditingReconciliationSchedule schedule;
    std::set<std::string> requested;
    assert(schedule.take(requested, 100).empty());
    assert(schedule.nextDeadline() == 0); // Idle worker has no timer.
    schedule.schedule("a", 120);
    schedule.schedule("a", 125);
    schedule.schedule("b", 130);
    assert(schedule.nextDeadline() == 120);
    requested.insert("b"); requested.insert("b");
    assert(schedule.take(requested, 110) == std::set<std::string>{"b"});
    assert(requested.empty() && schedule.nextDeadline() == 120);
    assert(schedule.take(requested, 119).empty());
    assert(schedule.take(requested, 120) == std::set<std::string>{"a"});
    assert(schedule.nextDeadline() == 0);
    requested.insert("a");
    assert(schedule.take(requested, 500) == std::set<std::string>{"a"});
    assert(schedule.nextDeadline() == 0);

    const std::string source = "0123456789abcdef0123456789abcdef";
    const std::string edited = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";

    VdrRecordingNativeCutState state;
    state.availability = VdrRecordingNativeCutStateAvailability::Available;
    state.found = true;
    state.recordingKey = source;
    state.reason = "edited-destination-exists";
    state.editedRecordingKey = edited;
    state.editedDestinationExists = true;
    state.editedRecordingFound = true;
    assert(daemonRecordingCutResultMatches(source, edited, state));

    state.handlerUsage = 36;
    assert(!daemonRecordingCutResultMatches(source, edited, state));
    state.handlerUsage = 0;

    state.editedRecordingFound = false;
    assert(!daemonRecordingCutResultMatches(source, edited, state));
    state.editedRecordingFound = true;

    state.editedRecordingKey = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
    assert(!daemonRecordingCutResultMatches(source, edited, state));
    state.editedRecordingKey = edited;

    state.recordingKey = "cccccccccccccccccccccccccccccccc";
    assert(!daemonRecordingCutResultMatches(source, edited, state));
    state.recordingKey = source;

    state.availability = VdrRecordingNativeCutStateAvailability::TransportError;
    assert(!daemonRecordingCutResultMatches(source, edited, state));
    state.availability = VdrRecordingNativeCutStateAvailability::Available;

    state.editedDestinationExists = false;
    state.editedRecordingFound = false;
    assert(!daemonRecordingCutResultMatches(source, edited, state));
    assert(daemonRecordingCutVerifiedResultWasRemoved(source, edited, state));

    state.handlerUsage = 4;
    assert(!daemonRecordingCutVerifiedResultWasRemoved(source, edited, state));
    state.handlerUsage = 0;

    state.editedRecordingKey = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
    assert(!daemonRecordingCutVerifiedResultWasRemoved(source, edited, state));
    state.editedRecordingKey = edited;

    state.editedDestinationExists = true;
    assert(!daemonRecordingCutVerifiedResultWasRemoved(source, edited, state));
    state.editedDestinationExists = false;

    state.ready = true;
    state.editedRecordingFound = false;
    state.handlerUsage = 0;
    assert(!daemonRecordingCutAcceptedStartExpired(
        source, edited, 100, 129, state));
    assert(daemonRecordingCutAcceptedStartExpired(
        source, edited, 100, 130, state));
    state.handlerUsage = 4;
    assert(!daemonRecordingCutAcceptedStartExpired(
        source, edited, 100, 200, state));
    state.handlerUsage = 0;
    state.editedDestinationExists = true;
    assert(!daemonRecordingCutAcceptedStartExpired(
        source, edited, 100, 200, state));
    state.editedDestinationExists = false;
    state.ready = false;
    assert(!daemonRecordingCutAcceptedStartExpired(
        source, edited, 100, 200, state));
    state.ready = true;

    state.availability = VdrRecordingNativeCutStateAvailability::Available;
    state.found = true;
    state.handlerUsage = 4;
    state.editedDestinationExists = false;
    state.editedRecordingFound = false;
    assert(daemonRecordingCutStateBlocksSourceDelete(state));

    state.handlerUsage = 0;
    state.editedDestinationExists = true;
    state.editedRecordingFound = false;
    assert(daemonRecordingCutStateBlocksSourceDelete(state));

    state.editedRecordingFound = true;
    assert(!daemonRecordingCutStateBlocksSourceDelete(state));

    state.editedDestinationExists = false;
    state.editedRecordingFound = false;
    assert(!daemonRecordingCutStateBlocksSourceDelete(state));

    state.availability = VdrRecordingNativeCutStateAvailability::TransportError;
    state.handlerUsage = 4;
    assert(!daemonRecordingCutStateBlocksSourceDelete(state));

    assert(!daemonRecordingCutResultMatches("/srv/vdr/video/source.rec", edited, state));
    assert(!daemonRecordingCutResultMatches(source, "/srv/vdr/video/edited.rec", state));

    return 0;
}
