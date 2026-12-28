// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../../../addons/iptv/include/M3uSourceRuntime.h"
#include "MutationOperationRepository.h"
#include "../../../addons/iptv/include/IptvNativeImport.h"
#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

class Database;
namespace vdrsuite::iptv {
struct RefreshSubmission {
    int statusCode=503;
    const char* errorCode="iptv_refresh_unavailable";
    operations::MutationOperation operation{};
};

// One bounded local source-owner worker, no second journal or polling lane.
// A durable request is never replayed implicitly after process interruption.
class IptvRefreshOperationRuntime final {
public:
    using Admission=std::function<bool()>;
    using Import=std::function<NativeImportResult(const SourceMetadata&,const Admission&)>;
    enum class GuideResult { sent, pending, notDispatched, unknown };
    using Guide=std::function<GuideResult(const SourceMetadata&,const Admission&)>;
    using Notify=std::function<void(const std::string&)>;
    IptvRefreshOperationRuntime(Database& database,operations::MutationOperationRepository& operations,
        IptvCatalogRepository& repository,M3uSourceRuntime& sourceRuntime,Notify notify,
        std::function<void()> catalogChanged = {});
    ~IptvRefreshOperationRuntime();
    RefreshSubmission start(const std::string& backend,const std::string& actor,
        const std::string& sourceId,std::int64_t revision,std::uint64_t backendGeneration,
        const std::string& idempotencyKey,Admission admission,
        Import importTask={},std::string fingerprint={},Guide guideTask={});
    using Check=std::function<std::uint64_t(const PlaylistSchedule&)>;
    void schedule(std::string backend,Check check);
    void runDue(const std::string& backend,const Check& check);
    void stop();
    // Loads the optional catalog on the schedule thread, never on the refresh
    // worker. loaded is called when the catalog state changed.
    void requestCatalog();
    // Read-only, bounded work shares the existing single worker. No journal
    // entry or replay; the request owner receives the result via its future.
    bool startRead(std::function<void()> task);
    const std::atomic<bool>& stopRequested() const { return stopping_; }
private:
    using Operation=operations::MutationOperation;
    using State=operations::MutationOperationState;
    bool recover(const std::string& family);
    bool advance(Operation& op,State next,const std::string& result={});
    void execute(Operation op,const SourceMetadata& source,const Admission& admission,const Import& importTask,const Guide& guideTask);
    void interrupted(const std::string& id);
    Database& database_;
    operations::MutationOperationRepository& operations_;
    IptvCatalogRepository& repository_;
    M3uSourceRuntime& sourceRuntime_;
    Notify notify_;
    std::function<void()> catalogChanged_;
    std::mutex mutex_;
    std::thread worker_,timer_;
    std::mutex timerMutex_;
    std::condition_variable wake_;
    bool catalogRequested_=false;
    std::atomic<bool> stopping_{false},running_{false};
    bool available_=false,guideAvailable_=false;
};
}
