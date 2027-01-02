// SPDX-License-Identifier: GPL-3.0-or-later
#include "IptvVodAcquisitionOperation.h"
#include "MutationOperationIdentity.h"
#include "Database.h"
#include <openssl/sha.h>
#include <algorithm>
#include <chrono>
#include <sstream>

namespace vdrsuite::iptv {
using namespace operations;
namespace {
using State=MutationOperationState;
using Status=MutationOperationRepositoryStatus;
struct Fd {
    int value=-1;
    ~Fd(){if(value>=0)::close(value);}
};
std::int64_t now(){
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}
bool permitted(const IptvVodAcquisitionOperation::Admission& allowed) {
    try{return allowed&&allowed();}catch(...){return false;}
}
bool privateDir(int fd) {
    struct stat s{};
    return ::fstat(fd,&s)==0&&S_ISDIR(s.st_mode)&&s.st_uid==::geteuid()&&(s.st_mode&0077)==0;
}
std::string stageName(const std::string& id) {
    return mutationOperationIdCanonical(id)?id+".part":std::string{};
}
bool owned(const MutationOperation& op) {
    return op.actionFamily==IptvVodAcquisitionOperation::Family&&
        op.resourceType==IptvVodAcquisitionOperation::Resource&&mutationOperationIdCanonical(op.operationId);
}
std::string extension(const std::string& type) {
    if(type=="video/mp4")return "mp4";
    if(type=="video/webm")return "webm";
    if(type=="video/x-matroska")return "mkv";
    return {};
}
std::string evidence(const MutationOperation& op,int fd,const std::string& kind) {
    struct stat s{};
    if((kind!="mp4"&&kind!="webm"&&kind!="mkv")||::fstat(fd,&s)!=0||
        !S_ISREG(s.st_mode)||s.st_uid!=::geteuid()||(s.st_mode&0077)||s.st_nlink!=1||s.st_size<=0)return {};
    // Correlation to the exact private staged inode, not a content hash
    // or a claim that FFmpeg/native VDR validated the media.
    std::ostringstream data;
    data<<op.operationId<<':'<<kind<<':'<<s.st_dev<<':'<<s.st_ino<<':'<<s.st_size
        <<':'<<s.st_mtim.tv_sec<<':'<<s.st_mtim.tv_nsec<<':'<<s.st_ctim.tv_sec<<':'<<s.st_ctim.tv_nsec;
    const auto bytes=data.str();
    unsigned char digest[SHA256_DIGEST_LENGTH];
    if(!SHA256(reinterpret_cast<const unsigned char*>(bytes.data()),bytes.size(),digest))return {};
    std::string out="iptv-vod-stage-v1:"+kind+":";
    constexpr char hex[]="0123456789abcdef";
    for(unsigned char c:digest){out+=hex[c>>4];out+=hex[c&15];}
    return out;
}
bool syncDirectory(int fd) {
    int rc;
    do{rc=::fsync(fd);}while(rc<0&&errno==EINTR);
    return rc==0;
}
}
IptvVodAcquisitionOperation::IptvVodAcquisitionOperation(Database& database,MutationOperationRepository& operations,
    int stagingDirectory,Notify notify):database_(database),operations_(operations),directory_(stagingDirectory),notify_(std::move(notify)){}
MutationOperationRepositoryResult IptvVodAcquisitionOperation::reserve(const std::string& backend,
    const std::string& actor,std::uint64_t backendGeneration,const VodPlaybackIdentity& item,
    std::int64_t revision,const std::string& key,const Admission& allowed) {
    const auto parsed=parseVodPlaybackIdentity("iptv-vod:"+item.sourceId+":"+item.generation+":"+item.type+":"+item.id);
    if(!parsed||parsed->sourceId!=item.sourceId||parsed->generation!=item.generation||
        parsed->type!=item.type||parsed->id!=item.id||revision<=0||!permitted(allowed))
        return {Status::invalid,{}};
    // Reuse the canonical item ID and source/catalog revision. Never persist
    // a provider URL or a staging path in the operation.
    MutationOperation op;
    op.operationId=generateMutationOperationId();op.actorId=actor;op.backendId=backend;
    op.backendGeneration=backendGeneration;op.resourceType=Resource;op.resourceId=item.id;
    op.expectedRevision=std::to_string(revision);op.expectedResourceFingerprint=item.generation;
    op.requestFingerprint="iptv.vod.acquire.v1:"+item.generation+":"+op.expectedRevision;
    op.actionFamily=Family;op.idempotencyKey=key;op.requestedAt=op.updatedAt=now();
    if(!mutationOperationValidForCreate(op))return {Status::invalid,{}};
    // An idempotency replay must retain the exact approved source generation
    // and backend generation, even after restart; reserve() supplies the
    // canonical race/conflict handling if a competing caller wins.
    auto lease=database_.acquireTransactionLease();
    if(!permitted(allowed))return {Status::invalid,{}};
    const auto previous=operations_.findByIdempotencyScope(actor,backend,Resource,item.id,Family,key);
    if(previous.ok()){
        const auto& old=previous.operation;
        if(old.expectedRevision!=op.expectedRevision||old.expectedResourceFingerprint!=item.generation||
            old.backendGeneration!=backendGeneration||old.requestFingerprint!=op.requestFingerprint)
            return {Status::idempotencyConflict,old};
        return {Status::idempotentReplay,old};
    }
    if(previous.status!=Status::notFound)return previous;
    if(!permitted(allowed)||!privateDir(directory_))return {Status::invalid,{}};
    const auto saved=operations_.reserve(op);
    lease.unlock();
    try{if(saved.ok()&&notify_)notify_(saved.operation.operationId);}catch(...){}
    return saved;
}
bool IptvVodAcquisitionOperation::advance(Operation& op,State next,const std::string& reference) {
    const auto result=operations_.transition(op.operationId,op.operationRevision,op.state,next,reference,
        std::max(now(),op.updatedAt));
    // A replay of dispatching is not a successful new claim.
    if(!result.ok())return false;
    op=result.operation;
    try{if(notify_)notify_(op.operationId);}catch(...){} // durable readback is authoritative
    return true;
}
bool IptvVodAcquisitionOperation::execute(const std::string& id,const IptvVodHttpSource& source,
    const Admission& allowed,const Admission& finalAllowed) {
    const auto found=operations_.findById(id);
    if(!found.ok()||!owned(found.operation))return false;
    auto op=found.operation;
    if(op.state!=State::accepted&&op.state!=State::queued)return false;
    if(!permitted(allowed)||!privateDir(directory_))
        return advance(op,State::failedBeforeDispatch,"iptv_vod_acquire_unavailable");
    if(!advance(op,State::dispatching,""))return false;
    const auto name=stageName(id);
    Fd fd{::openat(directory_,name.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600)};
    if(fd.value<0)return advance(op,State::failedVerified,"iptv_vod_staging_create_failed");
    bool current=true;
    const auto check=[&]{return current&&permitted(allowed);};
    auto last=MediaByteSource::Clock::now();
    std::uint64_t reported=0;
    const auto result=source.acquireTo(fd.value,check,[&](std::uint64_t bytes,std::uint64_t total){
        const auto time=MediaByteSource::Clock::now();
        // Bound journal/SSE traffic on fast or very slow sources; progress
        // is event-driven from actual writes, not timer/status polling.
        if(reported==0||bytes==total||time-last>=std::chrono::seconds(2)){
            current=advance(op,State::dispatching,"iptv_vod_bytes:"+std::to_string(bytes)+":"+std::to_string(total));
            reported=bytes;last=time;
        }
    });
    if(!current)return false; // ownership/revision lost: do not overwrite newer state
    const auto finalCheck=[&]{return check()&&(!finalAllowed||permitted(finalAllowed));};
    if(result.state!=VodAcquisitionState::complete||!finalCheck()) {
        const auto reason=result.state==VodAcquisitionState::stagingFailed?"staging_failed":
            result.state==VodAcquisitionState::originFailed?"origin_failed":"interrupted";
        return advance(op,State::failedVerified,"iptv_vod_"+std::string(reason)+":"+std::to_string(result.bytes));
    }
    const auto proof=evidence(op,fd.value,extension(source.contentType()));
    if(proof.empty()||!syncDirectory(directory_)||!finalCheck())
        return advance(op,State::failedVerified,"iptv_vod_staging_unconfirmed:"+std::to_string(result.bytes));
    if(!advance(op,State::executedUnverified,proof))return false;
    // The operation describes acquisition, never a successful local import.
    if(!matchesStage(op)||!finalCheck())return advance(op,State::failedVerified,"iptv_vod_staging_changed");
    return advance(op,State::succeeded,proof);
}
bool IptvVodAcquisitionOperation::failBeforeDispatch(const std::string& id,bool interrupted) {
    const auto found=operations_.findById(id);
    if(!found.ok()||!owned(found.operation))return false;
    auto op=found.operation;
    if(op.state!=State::accepted&&op.state!=State::queued)return false;
    return advance(op,interrupted?State::cancelled:State::failedBeforeDispatch,
        interrupted?"iptv_vod_interrupted_before_dispatch":"iptv_vod_origin_unavailable");
}
bool IptvVodAcquisitionOperation::matchesStage(const Operation& op) const {
    if(!owned(op)||!privateDir(directory_))return false;
    const std::string prefix="iptv-vod-stage-v1:";
    if(op.resultReference.rfind(prefix,0)!=0)return false;
    const auto end=op.resultReference.find(':',prefix.size());
    if(end==std::string::npos)return false;
    const auto kind=op.resultReference.substr(prefix.size(),end-prefix.size());
    Fd fd{::openat(directory_,stageName(op.operationId).c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC)};
    return fd.value>=0&&evidence(op,fd.value,kind)==op.resultReference;
}
bool IptvVodAcquisitionOperation::verifiedStage(const std::string& id,const Admission& allowed) {
    const auto found=operations_.findById(id);
    return permitted(allowed)&&found.ok()&&found.operation.state==State::succeeded&&
        matchesStage(found.operation)&&permitted(allowed);
}
bool IptvVodAcquisitionOperation::recover() {
    // No implicit replay. Retain the operation-specific staging file even if
    // the process stopped after its final write but before recording proof.
    const auto pending=operations_.listByActionFamilyAndStates(Family,
        {State::accepted,State::queued,State::dispatching,State::executedUnverified},64);
    if(!pending.ok())return false;
    for(auto op:pending.operations) {
        if(!owned(op))return false;
        if(op.state==State::accepted||op.state==State::queued) {
            if(!advance(op,State::failedBeforeDispatch,"iptv_vod_interrupted_before_dispatch"))return false;
        }else if(op.state==State::executedUnverified&&matchesStage(op)) {
            if(!advance(op,State::succeeded,op.resultReference))return false;
        }else {
            if(!advance(op,State::outcomeUnknown,"iptv_vod_interrupted_staging_retained"))return false;
        }
    }
    // A full batch is not evidence that recovery is finished. Caller may
    // repeat this bounded read during startup; no worker is started here.
    return pending.operations.size()<64;
}
}
