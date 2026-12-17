// SPDX-License-Identifier: GPL-3.0-or-later
#include "DaemonRuntime.h"
#include "MusicMediaSessionRuntime.h"
#include "VdrChangeEvent.h"

#include <cstdlib>
#include <filesystem>

bool DaemonRuntime::musicPayloadAvailable()
{
    std::vector<std::filesystem::path> roots{
        "web/frontend", "/usr/share/vdr-suite/web/frontend",
        "/usr/local/share/vdr-suite/web/frontend"};
    if (const char* root = std::getenv("VDR_SUITE_FRONTEND_ROOT"))
        roots.emplace_back(root);
    for (const auto& root : roots) {
        std::error_code error;
        if (std::filesystem::is_regular_file(root / "modules/music.js", error))
            return true;
    }
    return false;
}

void DaemonRuntime::publishPendingMusicChanges()
{
    if (!backendRegistryService_ || !mediaImportActivationIntents_ ||
        !snapshotChangeFeed_ || !snapshotChangeFeedService_ ||
        !snapshotCacheService_ || !liveTransportService_) return;
    const bool refresh = musicEventRefreshHint_.exchange(false);
    for (const auto& context : backendRuntimeContexts_) {
        if (!context || !context->musicRuntime) continue;
        auto& runtime = *context->musicRuntime;
        const auto hint = runtime.hintRevision();
        if (!refresh && hint == context->musicPublishedHint) continue;
        const auto backend = backendRegistryService_->getBackend(context->backendId);
        const auto intent = mediaImportActivationIntents_->readForAdmission(
            "music", context->backendId);
        const bool enabled = backend && backend->enabled &&
            intent.status == vdrsuite::addons::IntentStatus::ok &&
            intent.intent.desiredEnabled && musicPayloadAvailable();
        if (!enabled) {
            if(musicMediaSessionRuntime_) musicMediaSessionRuntime_->revokeBackend(context->backendId);
            const bool wasStarted = context->musicEventsStarted;
            if (wasStarted) runtime.stopEvents();
            context->musicEventsStarted = false;
            context->musicPublishedHint = runtime.hintRevision();
            context->musicPublishedCatalogHint = runtime.catalogHintRevision();
            if (wasStarted) {
                // Invalidate the client's effective state when disabled.
                snapshotChangeFeedService_->appendChanges(
                    *snapshotChangeFeed_, snapshotCacheService_->generation(),
                    {VdrChangeEvent(VdrChangeType::MusicChanged)}, context->backendId);
                liveTransportService_->publishChangeFeedEntry(snapshotChangeFeed_->entries().back());
            }
            continue;
        }
        if (!context->musicEventsStarted) {
            try {
                context->musicEventsStarted = runtime.startEvents(
                    [this] { recordingCompletionWakeup_.notify(); });
            } catch (...) {
                // Optional provider failure must not stop Core HTTP.
                // A later authorized request can request subscription again.
                context->musicEventsStarted = false;
            }
        }
        if (hint == context->musicPublishedHint) continue;
        context->musicPublishedHint = hint;
        const auto catalogHint=runtime.catalogHintRevision();
        const bool catalogMayHaveChanged=catalogHint!=context->musicPublishedCatalogHint;
        context->musicPublishedCatalogHint=catalogHint;
        snapshotChangeFeedService_->appendChanges(
            *snapshotChangeFeed_, snapshotCacheService_->generation(),
            {VdrChangeEvent(catalogMayHaveChanged?VdrChangeType::MusicChanged:
                VdrChangeType::MusicPlaybackChanged)}, context->backendId);
        liveTransportService_->publishChangeFeedEntry(snapshotChangeFeed_->entries().back());
    }
}
