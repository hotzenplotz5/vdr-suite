// SPDX-License-Identifier: GPL-3.0-or-later
#include "IptvVodAcquisitionRuntime.h"
#include "Database.h"
#include <utility>

namespace vdrsuite::iptv {
using namespace operations;
namespace {
constexpr const char* Leaf="vod-acquisitions";
using Status=MutationOperationRepositoryStatus;
bool privateDirectory(int fd) {
    struct stat s{};
    return ::fstat(fd,&s)==0&&S_ISDIR(s.st_mode)&&s.st_uid==::geteuid()&&(s.st_mode&07777)==0700;
}
int openStage(int parent) {
    return ::openat(parent,Leaf,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
}
bool permitted(const IptvVodAcquisitionRuntime::Admission& admission) {
    try{return admission&&admission();}catch(...){return false;}
}
bool sync(int fd) {
    int result;
    do{result=::fsync(fd);}while(result<0&&errno==EINTR);
    return result==0;
}
}
IptvVodAcquisitionRuntime::IptvVodAcquisitionRuntime(Database& database,
    MutationOperationRepository& operations,const std::string& privateIptvDirectory,
    Resolve resolve,Notify notify)
    :database_(database),operations_(operations),resolve_(std::move(resolve)),notify_(std::move(notify)) {
    parent_=::open(privateIptvDirectory.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if(!privateDirectory(parent_))return;
    directory_=openStage(parent_);
    if(directory_<0&&errno!=ENOENT)return;
    if(directory_>=0&&!privateDirectory(directory_))return;
    // Recovery observes only existing state. Do not create a directory or
    // contact a provider during daemon startup.
    IptvVodAcquisitionOperation operation(database_,operations_,directory_,notify_);
    recovered_=operation.recover();
}
IptvVodAcquisitionRuntime::~IptvVodAcquisitionRuntime(){
    stop();
    if(directory_>=0)::close(directory_);
    if(parent_>=0)::close(parent_);
}
bool IptvVodAcquisitionRuntime::prepareStage() {
    if(directory_>=0)return privateDirectory(directory_);
    if(!privateDirectory(parent_))return false;
    // Explicit authorized acquisition only. Never create an ancestor or
    // change existing permissions/ownership.
    if(::mkdirat(parent_,Leaf,0700)!=0&&errno!=EEXIST)return false;
    const int fd=openStage(parent_);
    if(!privateDirectory(fd)||!sync(parent_)){
        if(fd>=0)::close(fd);
        return false;
    }
    directory_=fd;return true;
}
MutationOperationRepositoryResult IptvVodAcquisitionRuntime::start(const std::string& backend,
    const std::string& actor,std::uint64_t generation,const VodPlaybackIdentity& item,
    std::int64_t revision,const std::string& key,Admission admission) {
    std::lock_guard<std::mutex> lock(mutex_);
    if(stopping_||!recovered_||!resolve_)return {Status::storageError,{}};
    if(!permitted(admission))return {Status::invalid,{}};
    const auto previous=operations_.findByIdempotencyScope(actor,backend,
        IptvVodAcquisitionOperation::Resource,item.id,IptvVodAcquisitionOperation::Family,key);
    if(previous.status!=Status::notFound&&!previous.ok())return previous;
    if(!previous.ok()&&running_)return {Status::operationConflict,{}};
    // Replays are read-only and do not prepare staging or contact the origin.
    if(previous.ok()){
        IptvVodAcquisitionOperation operation(database_,operations_,directory_,notify_);
        return operation.reserve(backend,actor,generation,item,revision,key,admission);
    }
    // The resolver is already private and bounded (catalog/locators only).
    // No origin I/O occurs on the submission thread.
    std::optional<std::string> selected;
    try{selected=resolve_(backend,item,revision);}catch(...){}
    if(!selected)return {Status::operationConflict,{}};
    if(!permitted(admission))return {Status::invalid,{}};
    if(!prepareStage())return {Status::storageError,{}};
    IptvVodAcquisitionOperation operation(database_,operations_,directory_,notify_);
    const auto saved=operation.reserve(backend,actor,generation,item,revision,key,admission);
    if(!saved.ok())return saved;
    if(worker_.joinable())worker_.join();
    activeId_=saved.operation.operationId;activeActor_=actor;activeBackend_=backend;
    cancelled_=false;running_=true;
    try{
        worker_=std::thread([this,backend,item,revision,id=activeId_,origin=std::move(*selected),
            admission=std::move(admission)]{
            IptvVodAcquisitionOperation operation(database_,operations_,directory_,notify_);
            const auto stillCurrent=[&]{
                if(stopping_||cancelled_||!permitted(admission))return false;
                try{
                    const auto latest=resolve_(backend,item,revision);
                    return latest&&*latest==origin;
                }catch(...){return false;}
            };
            // Avoid a database/catalog/locator read for each 64 KiB chunk.
            // Revalidate at least once per second while moving bytes and
            // independently, without cache, before durable completion.
            auto last=MediaByteSource::Clock::time_point::min();
            bool accepted=false;
            const auto current=[&]{
                if(stopping_||cancelled_)return false;
                const auto time=MediaByteSource::Clock::now();
                if(last==MediaByteSource::Clock::time_point::min()||time-last>=std::chrono::seconds(1)){
                    accepted=stillCurrent();last=time;
                }
                return accepted;
            };
            try{
                if(!stillCurrent())operation.failBeforeDispatch(id,true);
                else {
                    auto source=IptvVodHttpSource::open(origin,MediaByteSource::Clock::time_point::max(),current);
                    const bool afterProbe=stillCurrent();
                    if(!source||!afterProbe)operation.failBeforeDispatch(id,!afterProbe);
                    else operation.execute(id,*source,current,stillCurrent);
                }
            }catch(...){
                // If execution had already been claimed, leave that durable
                // state and staged bytes for existing recovery rules.
                try{operation.failBeforeDispatch(id,stopping_||cancelled_);}catch(...){}
            }
            running_=false;
        });
    }catch(...){
        running_=false;operation.failBeforeDispatch(activeId_,false);
        // Reservation already committed; return its identity, never invite
        // a blind duplicate submission after a failed thread launch.
    }
    return saved;
}
bool IptvVodAcquisitionRuntime::cancel(const std::string& backend,const std::string& actor,
    const std::string& id) {
    std::lock_guard<std::mutex> lock(mutex_);
    if(!running_||id!=activeId_||backend!=activeBackend_||actor!=activeActor_)return false;
    cancelled_=true;return true;
}
void IptvVodAcquisitionRuntime::stop(){
    stopping_=true;
    std::lock_guard<std::mutex> lock(mutex_);
    if(worker_.joinable())worker_.join();
}
}
