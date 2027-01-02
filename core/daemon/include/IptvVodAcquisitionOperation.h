// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "MutationOperationRepository.h"
#include "../../../addons/iptv/include/IptvPlaybackIdentity.h"
#include "../../../addons/iptv/include/IptvVodHttpSource.h"

class Database;
namespace vdrsuite::iptv {
// Worker-side adapter to the existing Core operation authority. No scheduler,
// HTTP route, permission or additional journal. The caller supplies the pinned
// private staging directory and the existing authoritative admission callback
// (actor/backend/source revision/catalog generation). Never run on HTTP thread.
class IptvVodAcquisitionOperation {
public:
    using Admission=std::function<bool()>;
    using Notify=std::function<void(const std::string&)>;
    static constexpr const char* Family="iptv.vod.acquire";
    static constexpr const char* Resource="IptvVod";
    IptvVodAcquisitionOperation(Database& database,operations::MutationOperationRepository& operations,
        int stagingDirectory,Notify notify);
    operations::MutationOperationRepositoryResult reserve(const std::string& backend,
        const std::string& actor,std::uint64_t backendGeneration,const VodPlaybackIdentity& item,
        std::int64_t sourceRevision,const std::string& key,const Admission& allowed);
    // Exactly one worker may claim a newly reserved operation. The source must
    // have been resolved privately from the same authorized item by the caller.
    // True means a terminal state was durably recorded, not necessarily success.
    bool execute(const std::string& operationId,const IptvVodHttpSource& source,
        const Admission& allowed,const Admission& finalAllowed={});
    // The acquired source could not be opened or the task was cancelled
    // before claim. No second dispatch or client-supplied diagnostic.
    bool failBeforeDispatch(const std::string& operationId,bool interrupted);
    // Startup-only, after prior workers have stopped. Never fetch/replay or
    // delete partial bytes. Reconcile only a previously recorded completion.
    bool recover();
    // Fresh diagnostic evidence check, not a path or execution authority.
    // Future Media Tools handoff must pin and revalidate the actual source.
    bool verifiedStage(const std::string& operationId,const Admission& allowed);
private:
    using Operation=operations::MutationOperation;
    using State=operations::MutationOperationState;
    bool advance(Operation& op,State next,const std::string& reference);
    bool matchesStage(const Operation& op) const;
    Database& database_;
    operations::MutationOperationRepository& operations_;
    int directory_; // borrowed; owner keeps pinned private directory open
    Notify notify_;
};
}
