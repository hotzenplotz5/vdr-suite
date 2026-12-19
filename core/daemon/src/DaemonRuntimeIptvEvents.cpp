// SPDX-License-Identifier: GPL-3.0-or-later
#include "DaemonRuntime.h"
#include "VdrChangeEvent.h"

void DaemonRuntime::publishPendingIptvChanges()
{
    if (!snapshotChangeFeed_ || !snapshotChangeFeedService_ ||
        !snapshotCacheService_ || !liveTransportService_) return;
    if (!iptvCatalogChangedHint_.exchange(false)) return;

    // Serial Core owner allocates the feed sequence. The background source
    // worker supplies only a coalesced hint after durable publication.
    snapshotChangeFeedService_->appendChanges(
        *snapshotChangeFeed_, snapshotCacheService_->generation(),
        {VdrChangeEvent(VdrChangeType::IptvChanged)}, config_.suiteBridge().backendId);
    liveTransportService_->publishChangeFeedEntry(snapshotChangeFeed_->entries().back());
}
