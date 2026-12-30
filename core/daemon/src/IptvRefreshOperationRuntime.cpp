// SPDX-License-Identifier: GPL-3.0-or-later
#include "IptvRefreshOperationRuntime.h"
#include "Database.h"
#include "MutationOperationIdentity.h"
#include <algorithm>
#include <chrono>
#include <utility>

namespace vdrsuite::iptv {
using namespace operations;
namespace {
constexpr const char* Family="iptv.refresh";
constexpr const char* Native="iptv.import";
constexpr const char* GuideFamily="iptv.guide.publish";
constexpr const char* DvbGuideFamily="dvb.guide.publish";
constexpr const char* Resource="IptvSource";
constexpr const char* DvbResource="DvbGuide";
bool lowerHex(const std::string& value,std::size_t length) {
    return value.size()==length&&std::all_of(value.begin(),value.end(),[](char c) {
        return (c>='0'&&c<='9')||(c>='a'&&c<='f');
    });
}
std::int64_t now() {
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}
RefreshSubmission failure(int status,const char* code) {return {status,code,{}};}
RefreshSubmission accepted(const MutationOperation& op) {return {202,nullptr,op};}
}
IptvRefreshOperationRuntime::IptvRefreshOperationRuntime(Database& database,
    MutationOperationRepository& operations,IptvCatalogRepository& repository,
    M3uSourceRuntime& sourceRuntime,Notify notify,std::function<void()> catalogChanged)
  : database_(database),operations_(operations),repository_(repository),sourceRuntime_(sourceRuntime),
    notify_(std::move(notify)),catalogChanged_(std::move(catalogChanged)) {available_=recover(Family)&&recover(Native);guideAvailable_=recover(GuideFamily);dvbGuideAvailable_=recover(DvbGuideFamily);}
IptvRefreshOperationRuntime::~IptvRefreshOperationRuntime(){stop();}
void IptvRefreshOperationRuntime::runDue(const std::string& backend,const Check& check) {
    if(stopping_||running_)return;
    const auto time=now();
    const auto due=repository_.nextSchedule(backend,time);
    if(!due)return;
    const auto p=*due;
    const auto generation=check(p);
    bool accepted=false;
    if(generation) {
        const auto result=start(backend,p.actor,p.source,p.revision,generation,
            "scheduled-"+std::to_string(p.revision)+"-"+std::to_string(p.version)+"-"+std::to_string(p.due),
            [this,backend,p,generation,check] {
                return !stopping_&&check(p)==generation&&repository_.scheduleCurrent(backend,p);
            });
        accepted=result.statusCode==202;
    }
    repository_.deferSchedule(backend,p,time+(accepted?p.hours*3600:300));
}
void IptvRefreshOperationRuntime::schedule(std::string backend,Check check) {
    if(!available_||backend.empty()||timer_.joinable())return;
    timer_=std::thread([this,backend=std::move(backend),check=std::move(check)] {
        std::unique_lock<std::mutex> lock(timerMutex_);
        while(true) {
            wake_.wait_for(lock,std::chrono::minutes(1),[this]{return stopping_.load()||catalogRequested_;});
            if(stopping_)break;
            const bool load=std::exchange(catalogRequested_,false);
            lock.unlock();
            try {runDue(backend,check);} catch (...) { /* Retry admission on the next tick. */ }
            auto* catalog=sourceRuntime_.catalog();
            if(load&&catalog) {
                try {
                    const auto before=catalog->state();
                    const auto revision=catalog->contentRevision();
                    catalog->refreshIfStale([this]{return stopping_.load();});
                    if((catalog->state()!=before||catalog->contentRevision()!=revision)&&catalogChanged_)
                        catalogChanged_();
                } catch (...) { /* The last good catalog stays. */ }
            }
            // Missing logos in small batches, so scheduled checks stay due.
            bool more=false;
            if(load&&catalog) {
                try {
                    auto* logos=sourceRuntime_.logos();
                    if(logos&&catalog->state()=="ready")
                        more=logos->fetch([this]{return stopping_.load();});
                } catch (...) {}
            }
            lock.lock();
            if(more)catalogRequested_=true;
        }
    });
}
void IptvRefreshOperationRuntime::requestCatalog() {
    {
        std::lock_guard<std::mutex> lock(timerMutex_);
        catalogRequested_=true;
    }
    wake_.notify_all();
}
bool IptvRefreshOperationRuntime::startRead(std::function<void()> task) {
    if(!task)return false;
    std::lock_guard<std::mutex> lock(mutex_);
    if(stopping_||running_)return false;
    if(worker_.joinable())worker_.join();
    running_.store(true);
    try {
        worker_=std::thread([this,task=std::move(task)] {
            try {task();} catch (...) {}
            running_.store(false);
        });
    } catch (...) {
        running_.store(false);
        return false;
    }
    return true;
}
void IptvRefreshOperationRuntime::stop() {
    {
        std::lock_guard<std::mutex> lock(timerMutex_);
        stopping_.store(true);
    }
    wake_.notify_all();
    if(timer_.joinable())timer_.join();
    std::lock_guard<std::mutex> lock(mutex_);
    if(worker_.joinable()) worker_.join();
}
bool IptvRefreshOperationRuntime::advance(Operation& op,State next,const std::string& result) {
    {
        auto lease=database_.acquireTransactionLease();
        const auto changed=operations_.transition(op.operationId,op.operationRevision,op.state,next,
            result,std::max(now(),op.updatedAt));
        if(!changed.ok())return false;
        op=changed.operation;
    }
    try {if(notify_)notify_(op.operationId);} catch (...) {}
    return true;
}
bool IptvRefreshOperationRuntime::recover(const std::string& family) {
    // At most one execution owner was active. Bound startup recovery and
    // fail closed on unexpected journal backlog or failed transitions.
    MutationOperationRepositoryListResult pending;
    {
        auto lease=database_.acquireTransactionLease();
        pending=operations_.listByActionFamilyAndStates(family,
            {State::accepted,State::queued,State::dispatching,State::executedUnverified},64);
    }
    if(!pending.ok()||pending.operations.size()>=64)return false;
    for(auto op:pending.operations) {
        if(op.state==State::accepted||op.state==State::queued) {
            if(!advance(op,State::failedBeforeDispatch,
                family==DvbGuideFamily?"dvb_guide_interrupted":"iptv_refresh_interrupted"))return false;
        } else if(family==DvbGuideFamily) {
            if(!advance(op,State::outcomeUnknown,"dvb_guide_interrupted"))return false;
        } else if(family==GuideFamily) {
            if(!advance(op,State::outcomeUnknown,"iptv_guide_interrupted"))return false;
        } else if(family==Native) {
            if(!advance(op,State::outcomeUnknown,"iptv_import_interrupted"))return false;
        } else if(op.state==State::executedUnverified) {
            const auto current=repository_.read(op.backendId,op.resourceId);
            const bool verified=current&&!op.resultReference.empty()&&
                current->activeGeneration==op.resultReference&&
                std::to_string(current->activeRevision)==op.expectedRevision;
            if(!advance(op,verified?State::succeeded:State::outcomeUnknown,
                verified?op.resultReference:"iptv_refresh_interrupted"))return false;
        } else if(!advance(op,State::outcomeUnknown,"iptv_refresh_interrupted"))return false;
    }
    return true;
}
RefreshSubmission IptvRefreshOperationRuntime::start(const std::string& backend,const std::string& actor,
    const std::string& sourceId,std::int64_t revision,std::uint64_t backendGeneration,
    const std::string& key,Admission admission,Import importTask,std::string fingerprint,Guide guideTask) {
    if((guideTask&&importTask)||((importTask||guideTask)&&fingerprint.empty()))return failure(422,"invalid_iptv_import");
    if(revision<=0)return failure(422,"invalid_iptv_refresh_request");
    return startOperation(backend,actor,sourceId,revision,backendGeneration,key,std::to_string(revision),
        std::move(admission),std::move(importTask),std::move(fingerprint),std::move(guideTask),{});
}
RefreshSubmission IptvRefreshOperationRuntime::startDvbGuide(const std::string& backend,const std::string& actor,
    const std::string& sourceId,std::uint64_t backendGeneration,const std::string& key,
    const std::string& approvalDigest,const std::string& requestDigest,Admission admission,DvbGuide task) {
    if(!task||!lowerHex(sourceId,32)||!lowerHex(approvalDigest,64)||!lowerHex(requestDigest,64))
        return failure(422,"invalid_dvb_guide_request");
    return startOperation(backend,actor,sourceId,0,backendGeneration,key,approvalDigest,
        std::move(admission),{},"dvb.guide.v1:"+approvalDigest+":"+requestDigest,{},std::move(task));
}
RefreshSubmission IptvRefreshOperationRuntime::startOperation(const std::string& backend,const std::string& actor,
    const std::string& sourceId,std::int64_t revision,std::uint64_t backendGeneration,const std::string& key,
    std::string expected,Admission admission,Import importTask,std::string fingerprint,Guide guideTask,DvbGuide dvbTask) {
    const auto family=dvbTask?DvbGuideFamily:guideTask?GuideFamily:importTask?Native:Family;
    const auto resource=dvbTask?DvbResource:Resource;
    if(!backendGeneration||backend.empty()||actor.empty()||actor.size()>160||
        sourceId.empty()||key.empty()||key.size()>160||
        std::any_of(key.begin(),key.end(),[](unsigned char c){return c<0x21||c>0x7e;})||!admission)
        return failure(422,"invalid_iptv_refresh_request");
    std::lock_guard<std::mutex> lock(mutex_);
    if(!(dvbTask?dvbGuideAvailable_:guideTask?guideAvailable_:available_)||stopping_.load())return failure(503,"iptv_refresh_unavailable");
    Operation op;
    std::optional<SourceMetadata> source;
    {
        auto lease=database_.acquireTransactionLease();
        const auto old=operations_.findByIdempotencyScope(actor,backend,resource,sourceId,family,key);
        if(old.ok()) {
            if(old.operation.expectedRevision!=expected||
                ((importTask||guideTask||dvbTask)&&old.operation.requestFingerprint!=fingerprint)||
                (dvbTask&&old.operation.backendGeneration!=backendGeneration))
                return failure(409,"iptv_refresh_idempotency_conflict");
            // Revalidate the existing durable authorization for a DVB replay
            // as well: a revoked actor cannot retrieve a prior submission.
            if(dvbTask&&!admission())return failure(409,"iptv_refresh_admission_changed");
            return accepted(old.operation);
        }
        if(old.status!=MutationOperationRepositoryStatus::notFound)return failure(503,"iptv_refresh_unavailable");
        if(running_.load())return failure(409,"iptv_refresh_busy");
        if(!admission())return failure(409,"iptv_refresh_admission_changed");
        if(!dvbTask) {
            source=repository_.read(backend,sourceId);
            if(!source)return failure(404,"iptv_source_unavailable");
            if(source->revision!=revision)return failure(409,"iptv_source_revision_conflict");
        }
        op.operationId=generateMutationOperationId();
        op.actorId=actor;op.backendId=backend;op.backendGeneration=backendGeneration;
        op.resourceType=resource;op.resourceId=sourceId;op.actionFamily=family;
        op.idempotencyKey=key;op.expectedRevision=expected;
        op.expectedResourceFingerprint=source?source->activeGeneration:expected;
        op.requestFingerprint=(importTask||guideTask||dvbTask)?fingerprint:"iptv.refresh.v1:"+expected;
        op.requestedAt=op.updatedAt=now();
        const auto saved=operations_.reserve(op);
        if(!saved.ok())return failure(503,"iptv_refresh_admission_failed");
        op=saved.operation;
    }
    if(worker_.joinable())worker_.join();
    running_.store(true);
    try {
        worker_=std::thread([this,op,source=std::move(source),admission=std::move(admission),
            importTask=std::move(importTask),guideTask=std::move(guideTask),dvbTask=std::move(dvbTask)] {
            try {execute(op,source,admission,importTask,guideTask,dvbTask);}
            catch (...) {try {interrupted(op.operationId);} catch (...) {}}
            running_.store(false);
        });
    } catch (...) {
        running_.store(false);
        advance(op,State::failedBeforeDispatch,"iptv_refresh_worker_unavailable");
        return failure(503,"iptv_refresh_worker_unavailable");
    }
    return accepted(op);
}
void IptvRefreshOperationRuntime::interrupted(const std::string& id) {
    MutationOperationRepositoryResult found;
    {
        auto lease=database_.acquireTransactionLease();
        found=operations_.findById(id);
    }
    if(!found.ok())return;
    auto op=found.operation;
    const auto reason=op.actionFamily==DvbGuideFamily?"dvb_guide_interrupted":"iptv_refresh_interrupted";
    if(op.state==State::accepted||op.state==State::queued)
        advance(op,State::failedBeforeDispatch,reason);
    else if(op.state==State::dispatching||op.state==State::executedUnverified)
        advance(op,State::outcomeUnknown,reason);
}
void IptvRefreshOperationRuntime::execute(Operation op,const std::optional<SourceMetadata>& sourceMetadata,
    const Admission& admission,const Import& importTask,const Guide& guideTask,const DvbGuide& dvbTask) {
    if(stopping_.load()||!admission()) {
        advance(op,State::failedBeforeDispatch,"iptv_refresh_admission_changed");return;
    }
    if(!advance(op,State::dispatching))return;
    if(guideTask||dvbTask) {
        const Admission allowed=[&]{return !stopping_.load()&&admission();};
        const auto result=dvbTask?dvbTask(allowed):guideTask(*sourceMetadata,allowed);
        const std::string prefix=dvbTask?"dvb_guide_":"iptv_guide_";
        if(result==GuideResult::sent||result==GuideResult::pending) {
            const std::string status=prefix+(result==GuideResult::sent?"sent":"owner_pending");
            if(advance(op,State::executedUnverified,status))advance(op,State::succeeded,status);
        } else if(result==GuideResult::notDispatched) {
            advance(op,State::failedBeforeDispatch,prefix+"not_dispatched");
        } else advance(op,State::outcomeUnknown,prefix+"outcome_unknown");
        try {if(!dvbTask&&catalogChanged_)catalogChanged_();} catch (...) {}
        return;
    }
    const auto& source=*sourceMetadata;
    if(importTask) {
        const auto result=importTask(source,[&]{return !stopping_.load()&&admission();});
        if(result.state==NativeImportState::verified||result.state==NativeImportState::alreadyVerified) {
            if(!advance(op,State::executedUnverified,result.channelId))return;
            advance(op,State::succeeded,result.channelId);
            try {if(catalogChanged_)catalogChanged_();} catch (...) {}
        } else if(result.state==NativeImportState::outcomeUnknown) {
            advance(op,State::outcomeUnknown,"iptv_import_check_vdr");
        } else {
            advance(op,State::failedBeforeDispatch,result.state==NativeImportState::conflict?
                "iptv_import_conflict":result.state==NativeImportState::unavailable?
                "iptv_import_transport_unavailable":"iptv_import_stale");
        }
        return;
    }
    const auto result=sourceRuntime_.refresh(source,{},[this]{return stopping_.load();},admission);
    if(result.state!=PersistentRefreshState::published) {
        if(result.vodPublished)try {if(catalogChanged_)catalogChanged_();} catch (...) {}
        advance(op,State::failedVerified,stopping_.load()?"iptv_refresh_cancelled":"iptv_refresh_not_published");
        return;
    }
    try {if(catalogChanged_)catalogChanged_();} catch (...) {}
    if(!advance(op,State::executedUnverified,result.publishedGeneration))return;
    const auto current=repository_.read(source.backendId,source.sourceId);
    if(current&&!result.publishedGeneration.empty()&&current->activeGeneration==result.publishedGeneration&&
        current->activeRevision==source.revision)
        advance(op,State::succeeded,result.publishedGeneration);
    else advance(op,State::outcomeUnknown,"iptv_refresh_readback_changed");
    // Optional catalog, only after the playlist result is durable. It never
    // changes that result; the download happens on the schedule thread.
    try {
        sourceRuntime_.syncCatalog(source.backendId);
        requestCatalog();
    } catch (...) {}
}
}
