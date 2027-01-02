// SPDX-License-Identifier: GPL-3.0-or-later
#include "IptvVodAcquisitionOperation.h"
#include "IptvVodAcquisitionRuntime.h"
#include "Database.h"
#include <cassert>
#include <filesystem>
#include <iostream>
#include <vector>
#include <thread>
#include <condition_variable>

using namespace vdrsuite::iptv;
using namespace vdrsuite::operations;
using State=MutationOperationState;
using Status=MutationOperationRepositoryStatus;
namespace {
constexpr std::uint64_t Length=2*1024*1024+57;
struct StageDirectory {
    std::string path;
    int fd=-1;
    StageDirectory(){
        char tmp[]="/tmp/iptv-vod-ops-XXXXXX";
        assert(::mkdtemp(tmp));path=tmp;
        fd=::open(path.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);assert(fd>=0);
    }
    ~StageDirectory(){::close(fd);std::filesystem::remove_all(path);}
    std::string stage(const std::string& id) const {return path+"/"+id+".part";}
    std::uint64_t bytes(const std::string& id) const {return std::filesystem::file_size(stage(id));}
};
}
namespace {
void exerciseRuntime(const std::string& base){
    StageDirectory parent;
    Database db;assert(db.open(parent.path+"/runtime.sqlite"));
    MutationOperationRepository journal(db);assert(journal.ensureSchema());
    const std::string source(32,'d'),generation(32,'e');
    const VodPlaybackIdentity item{source,generation,"movie","vod_"+source+"_m_2"};
    std::mutex eventMutex;std::condition_variable changed;
    std::vector<MutationOperation> events;
    std::atomic<int> resolves{0};
    std::atomic<bool> authorized{true};
    std::string locator=base+"/runtime-ok";
    const auto notify=[&](const std::string& id){
        auto op=journal.findById(id);assert(op.ok());
        {std::lock_guard<std::mutex> lock(eventMutex);events.push_back(op.operation);}
        changed.notify_all();
    };
    const auto resolve=[&](const std::string& backend,const VodPlaybackIdentity& request,std::int64_t rev)
        ->std::optional<std::string>{
        ++resolves;
        if(backend!="local"||request.generation!=generation||request.id!=item.id||rev!=7)return {};
        return locator;
    };
    const auto allowed=[&]{return authorized.load();};
    const auto wait=[&](const std::string& id,bool progress=false){
        std::unique_lock<std::mutex> lock(eventMutex);
        const auto find=[&]()->std::optional<MutationOperation>{
            for(const auto& row:events)if(row.operationId==id&&
                (progress?row.resultReference.rfind("iptv_vod_bytes:",0)==0:
                    mutationOperationStateTerminal(row.state)||row.state==State::outcomeUnknown))return row;
            return {};
        };
        assert(changed.wait_for(lock,std::chrono::seconds(10),[&]{return find().has_value();}));
        return *find();
    };
    const auto staging=parent.path+"/vod-acquisitions";
    std::string completed,cancelled;
    {
        IptvVodAcquisitionRuntime runtime(db,journal,parent.path,resolve,notify);
        assert(!std::filesystem::exists(staging));
        authorized=false;
        assert(runtime.start("local","actor",1,item,7,"denied",allowed).status==Status::invalid);
        assert(!std::filesystem::exists(staging));authorized=true;
        const auto first=runtime.start("local","actor",1,item,7,"ok",allowed);
        assert(first.ok());completed=first.operation.operationId;
        assert(wait(completed).state==State::succeeded);
        // Joining is deterministic for the first worker before preparing the
        // next controlled task; no provider request or new staging on replay.
        const int before=resolves.load();
        const auto replay=runtime.start("local","actor",1,item,7,"ok",allowed);
        assert(replay.status==Status::idempotentReplay&&replay.operation.operationId==completed);
        assert(resolves.load()==before);
    }
    {
        // Startup reconciliation doesn't create or contact the origin.
        const int before=resolves.load();
        IptvVodAcquisitionRuntime runtime(db,journal,parent.path,resolve,notify);
        assert(resolves.load()==before);
        locator=base+"/runtime-cancel";
        const auto second=runtime.start("local","actor",1,item,7,"cancel",allowed);
        assert(second.ok());cancelled=second.operation.operationId;
        wait(cancelled,true);
        assert(runtime.start("local","actor",1,item,7,"busy",allowed).status==Status::operationConflict);
        assert(runtime.start("local","actor",1,item,7,"cancel",allowed).status==Status::idempotentReplay);
        assert(!runtime.cancel("local","foreign",cancelled));
        assert(runtime.cancel("local","actor",cancelled));
        assert(wait(cancelled).state==State::failedVerified);
        runtime.stop();
    }
    assert(std::filesystem::file_size(staging+"/"+completed+".part")==Length);
    const auto partial=std::filesystem::file_size(staging+"/"+cancelled+".part");
    assert(partial>0&&partial<Length);
    {
        IptvVodAcquisitionRuntime runtime(db,journal,parent.path,resolve,notify);
        locator=base+"/runtime-stop";
        const auto third=runtime.start("local","actor",1,item,7,"shutdown",allowed);
        assert(third.ok());wait(third.operation.operationId,true);
        runtime.stop();assert(wait(third.operation.operationId).state==State::failedVerified);
    }
    // A symlink in place of the private stage directory never receives writes.
    StageDirectory wrong;
    assert(::symlink(staging.c_str(),(wrong.path+"/vod-acquisitions").c_str())==0);
    IptvVodAcquisitionRuntime invalid(db,journal,wrong.path,resolve,{});
    assert(invalid.start("local","actor",1,item,7,"bad-dir",allowed).status==Status::storageError);
    std::cout<<"IPTV VOD runtime dispatch, independent worker, cancellation, shutdown and private staging: PASS\n";
}
}

int main(int argc,char** argv){
    assert(argc==2);const std::string base=argv[1];
    StageDirectory dir;const std::string databaseName=dir.path+"/journal.sqlite";
    Database db;assert(db.open(databaseName));
    MutationOperationRepository journal(db);assert(journal.ensureSchema());
    const std::string sourceId(32,'a'),generation(32,'b');
    const VodPlaybackIdentity movie{sourceId,generation,"movie","vod_"+sourceId+"_m_1"};
    const auto yes=[]{return true;}; const auto no=[]{return false;};
    bool cancel=false,allowed=true;
    std::vector<MutationOperation> updates;
    IptvVodAcquisitionOperation owner(db,journal,dir.fd,[&](const std::string& id){
        auto row=journal.findById(id);assert(row.ok());updates.push_back(row.operation);
        if(cancel&&row.operation.resultReference.rfind("iptv_vod_bytes:",0)==0)allowed=false;
    });
    const auto reserve=[&](const std::string& key){
        auto r=owner.reserve("local","actor",1,movie,7,key,yes);
        assert(r.ok());return r.operation.operationId;
    };
    const auto row=[&](const std::string& id){auto r=journal.findById(id);assert(r.ok());return r.operation;};
    const auto open=[&](const std::string& path){
        auto s=IptvVodHttpSource::open(base+path,MediaByteSource::Clock::now()+std::chrono::minutes(1));assert(s);return s;
    };
    assert(owner.reserve("local","actor",1,movie,7,"denied",no).status==Status::invalid);
    auto id=reserve("first");
    auto replay=owner.reserve("local","actor",1,movie,7,"first",yes);
    assert(replay.status==Status::idempotentReplay&&replay.operation.operationId==id);
    assert(owner.reserve("local","actor",2,movie,7,"first",yes).status==Status::idempotencyConflict);
    auto other=movie;other.generation=std::string(32,'c');
    assert(owner.reserve("local","actor",1,other,7,"first",yes).status==Status::idempotencyConflict);
    auto src=open("/operation-ok?provider=private");
    assert(owner.execute(id,*src,yes));assert(row(id).state==State::succeeded);
    assert(row(id).resultReference.rfind("iptv-vod-stage-v1:mp4:",0)==0);
    assert(owner.verifiedStage(id,yes)&&!owner.verifiedStage(id,no)&&dir.bytes(id)==Length);
    assert(!owner.execute(id,*src,yes));
    assert(updates.front().state==State::accepted&&updates.back().state==State::succeeded);
    unsigned progress=0;for(const auto& r:updates){
        assert(r.resultReference.find("private")==std::string::npos);
        if(r.resultReference.rfind("iptv_vod_bytes:",0)==0)++progress;
    }assert(progress>=2);
    // Two simultaneous claims must not dispatch the same durable operation twice.
    const auto racing=reserve("race");auto raceSource=open("/operation-race");
    bool one=false,two=false;
    std::thread a([&]{one=owner.execute(racing,*raceSource,yes);});
    std::thread b([&]{two=owner.execute(racing,*raceSource,yes);});
    a.join();b.join();assert(one!=two&&row(racing).state==State::succeeded);
    assert(owner.verifiedStage(racing,yes)&&dir.bytes(racing)==Length);
    // Cancellation after a real staged chunk uses the current authority,
    // not a second status table; the interrupted file remains private.
    const auto interrupted=reserve("cancel");auto cancelSource=open("/operation-cancel");
    cancel=true;assert(owner.execute(interrupted,*cancelSource,[&]{return allowed;}));cancel=false;allowed=true;
    assert(row(interrupted).state==State::failedVerified);
    assert(row(interrupted).resultReference.rfind("iptv_vod_interrupted:",0)==0);
    assert(dir.bytes(interrupted)>0&&dir.bytes(interrupted)<Length&&!owner.verifiedStage(interrupted,yes));
    // Existing file/symlink must not be overwritten or imported.
    const auto collision=reserve("collision");
    assert(::symlink(dir.stage(id).c_str(),dir.stage(collision).c_str())==0);
    assert(owner.execute(collision,*src,yes));
    assert(row(collision).state==State::failedVerified&&owner.verifiedStage(id,yes));
    assert(!owner.verifiedStage(collision,yes));
    const auto early=reserve("early");
    assert(owner.execute(early,*src,no)&&row(early).state==State::failedBeforeDispatch);
    assert(!std::filesystem::exists(dir.stage(early)));
    // Simulate process interruption exactly after the durable completion
    // evidence transition. Prevent only the final state in this test DB.
    assert(db.execute("CREATE TRIGGER stop_finish BEFORE UPDATE ON mutation_operations "
        "WHEN NEW.state='succeeded' AND NEW.action_family='iptv.vod.acquire' "
        "BEGIN SELECT RAISE(ABORT,'fixture interrupted'); END;"));
    const auto ready=reserve("ready"),changed=reserve("changed");
    auto readySource=open("/operation-ready"),changedSource=open("/operation-changed");
    assert(!owner.execute(ready,*readySource,yes)&&row(ready).state==State::executedUnverified);
    assert(!owner.execute(changed,*changedSource,yes)&&row(changed).state==State::executedUnverified);
    assert(db.execute("DROP TRIGGER stop_finish;"));
    int changedFd=::open(dir.stage(changed).c_str(),O_WRONLY|O_NOFOLLOW);assert(changedFd>=0);
    assert(::pwrite(changedFd,"x",1,13)==1);::close(changedFd);
    const auto queued=reserve("queued"),partial=reserve("partial");
    auto pending=row(partial);
    assert(journal.transition(partial,pending.operationRevision,State::accepted,State::dispatching,"",pending.updatedAt).ok());
    int part=::open(dir.stage(partial).c_str(),O_WRONLY|O_CREAT|O_EXCL,0600);assert(part>=0);
    assert(::write(part,"partial",7)==7);::close(part);
    // Renew the SQLite connection itself, not just the adapter instance.
    db.close();assert(db.open(databaseName));
    IptvVodAcquisitionOperation restarted(db,journal,dir.fd,{});
    assert(restarted.recover()&&restarted.recover());
    assert(row(ready).state==State::succeeded&&restarted.verifiedStage(ready,yes));
    assert(row(changed).state==State::outcomeUnknown&&!restarted.verifiedStage(changed,yes));
    assert(row(queued).state==State::failedBeforeDispatch);
    assert(row(partial).state==State::outcomeUnknown&&dir.bytes(partial)==7);
    assert(dir.bytes(interrupted)>0&&!restarted.verifiedStage(interrupted,yes));
    std::cout<<"IPTV VOD acquisition operation, progress, idempotency, interruption and durable recovery: PASS\n";
    exerciseRuntime(base);
}
