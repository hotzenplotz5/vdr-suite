// SPDX-License-Identifier: GPL-3.0-or-later
#include "DaemonRuntime.h"
#include "../../../addons/weather/include/WeatherApi.h"
#include "VdrChangeEvent.h"

#include <cstdlib>
#include <filesystem>

bool DaemonRuntime::weatherPayloadAvailable()
{
    std::vector<std::filesystem::path> roots{
        "web/frontend", "/usr/share/vdr-suite/web/frontend",
        "/usr/local/share/vdr-suite/web/frontend"};
    if (const char* root=std::getenv("VDR_SUITE_FRONTEND_ROOT"))
        roots.emplace_back(root);
    for(const auto& root:roots) {
        std::error_code error;
        if(std::filesystem::is_regular_file(root/"modules/weather.js",error)) return true;
    }
    return false;
}

void DaemonRuntime::publishWeatherChange(const std::string& backendId)
{
    if(!snapshotChangeFeed_||!snapshotChangeFeedService_||
       !snapshotCacheService_||!liveTransportService_)return;
    snapshotChangeFeedService_->appendChanges(
        *snapshotChangeFeed_,snapshotCacheService_->generation(),
        {VdrChangeEvent(VdrChangeType::WeatherChanged)},backendId);
    liveTransportService_->publishChangeFeedEntry(snapshotChangeFeed_->entries().back());
}

void DaemonRuntime::notifyWeatherChanged(const std::string& backendId)
{
    // Serial Core owner: fence an in-flight passive readback after a settings
    // or activation mutation, and let clients reread their authorized state.
    for(const auto& context:backendRuntimeContexts_) {
        if(!context||context->backendId!=backendId||!context->weatherRuntime)continue;
        ++context->weatherChangeRevision;
        context->weatherNextReadback={};
        context->weatherLastFingerprint.clear();
        context->weatherRuntime->invalidateCache();
        publishWeatherChange(backendId);
        break;
    }
}

void DaemonRuntime::appendWeatherReadbackCandidates(
    std::vector<BackendPollingCoordinator::ReadbackCandidate>& candidates)
{
    // Weatherforecast 0.3.2 has a bounded in-memory snapshot but no event
    // service. Reuse the existing passive readback lane and maintenance tick
    // instead of adding browser polling, a worker, or another HTTP client.
    using namespace vdrsuite::weatheraddon;
    if(!backendRegistryService_||!mediaImportActivationIntents_||
       !snapshotChangeFeed_||!snapshotChangeFeedService_||
       !snapshotCacheService_||!liveTransportService_)return;
    const auto now=std::chrono::steady_clock::now();
    for(const auto& owned:backendRuntimeContexts_) {
        auto* context=owned.get();
        if(!context||!context->weatherRuntime||now<context->weatherNextReadback)continue;
        const auto backend=backendRegistryService_->getBackend(context->backendId);
        const auto intent=mediaImportActivationIntents_->readForAdmission("weather",context->backendId);
        const bool enabled=backend&&backend->enabled&&
            intent.status==vdrsuite::addons::IntentStatus::ok&&
            intent.intent.desiredEnabled&&weatherPayloadAvailable();
        if(!enabled) {
            if(context->weatherObservedEnabled) {
                context->weatherObservedEnabled=false;
                ++context->weatherChangeRevision;
                context->weatherLastFingerprint.clear();
                context->weatherRuntime->invalidateCache();
                publishWeatherChange(context->backendId);
            }
            context->weatherNextReadback=now+std::chrono::minutes(1);
            continue;
        }
        context->weatherObservedEnabled=true;
        const auto stamp=providerPollGeneration(context->backendId);
        if(!stamp)continue;
        const auto revision=context->weatherChangeRevision;
        const auto intentRevision=intent.intent.revision;
        const Request query{Endpoint::Forecast,context->backendId};
        auto* runtime=context->weatherRuntime.get();
        candidates.push_back({context->backendId,
            BackendPollingCoordinator::ReadbackLane::passiveFreshness,
            "weather-snapshot",*stamp,
            [this,context,runtime,query,revision,intentRevision]()
                ->BackendPollingCoordinator::ReadbackPublication {
                // Acquisition owns only the native read. No DB, feed or UI
                // access on the backend worker.
                auto response=readApi(query,true,[runtime]{return runtime->snapshot();});
                auto fingerprint=std::to_string(response.statusCode)+":"+response.body;
                return [this,context,runtime,query,revision,intentRevision,
                        fingerprint=std::move(fingerprint)] {
                    // Coordinator already checked backend generation. Also
                    // fence the optional add-on preference and local mutation.
                    if(context->weatherRuntime.get()!=runtime||
                       context->weatherChangeRevision!=revision||
                       !backendRegistryService_||!mediaImportActivationIntents_)return;
                    const auto backend=backendRegistryService_->getBackend(query.backendId);
                    const auto intent=mediaImportActivationIntents_->readForAdmission("weather",query.backendId);
                    if(!backend||!backend->enabled||!weatherPayloadAvailable()||
                       intent.status!=vdrsuite::addons::IntentStatus::ok||
                       !intent.intent.desiredEnabled||intent.intent.revision!=intentRevision)return;
                    context->weatherNextReadback=std::chrono::steady_clock::now()+std::chrono::minutes(1);
                    if(context->weatherLastFingerprint==fingerprint)return;
                    context->weatherLastFingerprint=std::move(fingerprint);
                    publishWeatherChange(query.backendId);
                };
            }});
    }
}
