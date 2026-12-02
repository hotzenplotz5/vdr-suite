#include "DaemonRuntime.h"

#include "VdrChangeEvent.h"

void DaemonRuntime::publishPendingHbbtvPresentationChanges()
{
    if (!hbbtvPresentationChangedHint_.exchange(false) ||
        hbbtvPresentationChangedBackendId_.empty() ||
        !snapshotChangeFeed_ ||
        !snapshotChangeFeedService_ ||
        !liveTransportService_ ||
        !snapshotCacheService_) {
        return;
    }

    const int previousLatestSequenceNumber =
        snapshotChangeFeed_->latestSequenceNumber();

    snapshotChangeFeedService_->appendChanges(
        *snapshotChangeFeed_,
        snapshotCacheService_->generation(),
        {VdrChangeEvent(VdrChangeType::HbbtvPresentationChanged)},
        hbbtvPresentationChangedBackendId_);

    // appendChanges adds at most one entry. Only the newly appended
    // retained entry can be published; do not scan the replay history per frame.
    const auto& entries = snapshotChangeFeed_->entries();
    if (!entries.empty() && entries.back().sequenceNumber() > previousLatestSequenceNumber)
        liveTransportService_->publishChangeFeedEntry(entries.back());
}
