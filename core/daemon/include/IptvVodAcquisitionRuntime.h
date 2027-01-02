// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "IptvVodAcquisitionOperation.h"
#include <atomic>
#include <mutex>
#include <optional>
#include <thread>

namespace vdrsuite::iptv {
// One execution-host lane for long finite VOD acquisition, independent of
// the playlist/guide worker. Core MutationOperation remains the only queue
// and state authority. No automatic replay, install, or recording publication.
class IptvVodAcquisitionRuntime final {
public:
    using Admission=IptvVodAcquisitionOperation::Admission;
    using Notify=IptvVodAcquisitionOperation::Notify;
    // The daemon supplies its existing private VOD catalog resolver.
    using Resolve=std::function<std::optional<std::string>(const std::string&,
        const VodPlaybackIdentity&,std::int64_t)>;
    IptvVodAcquisitionRuntime(Database& database,operations::MutationOperationRepository& operations,
        const std::string& privateIptvDirectory,Resolve resolve,Notify notify);
    ~IptvVodAcquisitionRuntime();
    operations::MutationOperationRepositoryResult start(const std::string& backend,
        const std::string& actor,std::uint64_t backendGeneration,const VodPlaybackIdentity& item,
        std::int64_t sourceRevision,const std::string& key,Admission admission);
    // Existing operation's owning actor/backend, already authenticated by
    // caller. Cancelling never deletes staged files or restarts a transfer.
    bool cancel(const std::string& backend,const std::string& actor,const std::string& operationId);
    void stop();
private:
    bool prepareStage();
    Database& database_;
    operations::MutationOperationRepository& operations_;
    Resolve resolve_;
    Notify notify_;
    int parent_=-1,directory_=-1;
    bool recovered_=false;
    std::mutex mutex_;
    std::thread worker_;
    std::string activeId_,activeActor_,activeBackend_;
    std::atomic<bool> running_{false},stopping_{false},cancelled_{false};
};
}
