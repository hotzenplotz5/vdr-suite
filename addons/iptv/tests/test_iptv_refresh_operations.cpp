#include "IptvRefreshOperationRuntime.h"
#include "DvbGuideWorker.h"
#include <fstream>
#include "Database.h"
#include "MutationOperationIdentity.h"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>

using namespace vdrsuite::iptv;
using namespace vdrsuite::operations;
int main() {
    auto root=(std::filesystem::temp_directory_path()/"iptv-refresh-op-XXXXXX").string();
    assert(mkdtemp(root.data()));
    const auto dir=(std::filesystem::path(root)/"private").string();
    assert(mkdir(dir.c_str(),0700)==0);
    Database db;
    assert(db.open((std::filesystem::path(root)/"state.db").string()));
    IptvCatalogRepository repository(db);
    M3uSourceRuntime runtime(repository,dir);
    MutationOperationRepository ops(db);
    assert(runtime.initialize()&&ops.ensureSchema());
    const std::string m3u="#EXTM3U\n#EXTINF:-1,News\nhttps://example.test/stream?token=fixture\n";
    const auto source=runtime.create("backend","Source","m3u-file",m3u);
    assert(source);
    // A hanging catalog download must not occupy the refresh worker.
    struct Catalog final : ICatalogSuggestions {
        std::atomic<int> loads{0};
        std::atomic<std::uint64_t> revision{0};
        std::atomic<bool> release{false};
        void configure(bool,const std::string&,bool) override {}
        void refreshIfStale(const OrgCancellation& cancelled) override {
            ++loads;
            while(!release&&!(cancelled&&cancelled()))std::this_thread::sleep_for(std::chrono::milliseconds(5));
            if(release)++revision;
        }
        std::string state() const override {return release?"ready":"loading";}
        std::uint64_t contentRevision() const override {return revision.load();}
        std::optional<std::vector<std::string>> suggest(const std::vector<CatalogMatchInput>&) const override {return {};}
        std::optional<CatalogName> lookup(const std::string&) const override {return {};}
        std::string search(const std::string&) const override {return "[]";}
        std::optional<std::string> logo(const CatalogMatchInput&) const override {return {};}
    };
    const auto catalog=std::make_shared<Catalog>();
    runtime.setCatalog(catalog);
    std::atomic<int> notifications{0};
    IptvRefreshOperationRuntime worker(db,ops,repository,runtime,[&](const std::string&){++notifications;});
    const auto wait=[&](const std::string& id) {
        for(int i=0;i<1000;++i) {
            {
                auto lease=db.acquireTransactionLease();
                const auto found=ops.findById(id);
                assert(found.ok());
                if(mutationOperationStateTerminal(found.operation.state)||
                    found.operation.state==MutationOperationState::outcomeUnknown)return found.operation;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        assert(false);return MutationOperation{};
    };
    const auto start=worker.start("backend","actor",source->sourceId,1,1,"first",[]{return true;});
    assert(start.statusCode==202&&!start.operation.operationId.empty());
    const auto done=wait(start.operation.operationId);
    assert(done.state==MutationOperationState::succeeded);
    const auto active=repository.read("backend",source->sourceId);
    assert(active&&active->activeGeneration==done.resultReference);
    assert(repository.page(*active,{})->size()==1);
    const auto replay=worker.start("backend","actor",source->sourceId,1,1,"first",[]{return true;});
    assert(replay.operation.operationId==done.operationId&&replay.operation.state==MutationOperationState::succeeded);
    assert(worker.start("backend","actor",source->sourceId,2,1,"first",[]{return true;}).statusCode==409);
    // Admission changes after acquisition, immediately before publication.
    std::atomic<int> checks{0};
    RefreshSubmission rejected;
    for(int i=0;i<100;++i) {
        rejected=worker.start("backend","actor",source->sourceId,1,1,"second",[&]{return ++checks<3;});
        if(rejected.statusCode==202)break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    assert(rejected.statusCode==202);
    assert(wait(rejected.operation.operationId).state==MutationOperationState::failedVerified);
    assert(repository.read("backend",source->sourceId)->activeGeneration==active->activeGeneration);
    std::atomic<int> imports{0};
    auto task=[&](const SourceMetadata& s,const IptvRefreshOperationRuntime::Admission& allow) {
        assert(allow()&&s.sourceId==source->sourceId);
        ++imports;
        return NativeImportResult{NativeImportState::verified,"I-1-10001-1",3};
    };
    auto submit=[&](const std::string& fingerprint) {
        return worker.start("backend","actor",source->sourceId,1,1,"first",[]{return true;},task,fingerprint);
    };
    auto imported=submit("entry-a");
    for(int i=0;i<100&&imported.statusCode==409;++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));imported=submit("entry-a");
    }
    assert(imported.statusCode==202);
    const auto verified=wait(imported.operation.operationId);
    assert(verified.state==MutationOperationState::succeeded&&verified.resultReference=="I-1-10001-1");
    assert(submit("entry-a").operation.operationId==verified.operationId&&imports==1);
    assert(submit("entry-b").statusCode==409);
    std::atomic<int> guideCalls{0};
    auto publishGuide=[&](const std::string& fingerprint) {
        return worker.start("backend","actor",source->sourceId,1,1,"guide-key",[]{return true;},{},fingerprint,
            [&](const SourceMetadata& s,const IptvRefreshOperationRuntime::Admission& allowed) {
                assert(allowed()&&s.sourceId==source->sourceId);++guideCalls;
                return IptvRefreshOperationRuntime::GuideResult::pending;
            });
    };
    auto guideOp=publishGuide("approval-a");
    for(int i=0;i<100&&guideOp.statusCode==409;++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));guideOp=publishGuide("approval-a");
    }
    assert(guideOp.statusCode==202);
    const auto guideDone=wait(guideOp.operation.operationId);
    assert(guideDone.state==MutationOperationState::succeeded&&guideDone.actionFamily=="iptv.guide.publish"&&
        guideDone.resultReference=="iptv_guide_owner_pending");
    assert(publishGuide("approval-a").operation.operationId==guideDone.operationId&&guideCalls==1);
    assert(publishGuide("approval-b").statusCode==409);
    // DVB has its own provider identity, not an IPTV playlist row. It
    // shares the same worker/journal and stores only approval/request digests.
    using GuideResult=IptvRefreshOperationRuntime::GuideResult;
    const std::string dvbId(32,'d'),approval(64,'a'),request(64,'b');
    assert(!repository.read("backend",dvbId));
    std::atomic<int> dvbCalls{0};
    const auto dvbTask=[&](const IptvRefreshOperationRuntime::Admission& allowed) {
        assert(allowed());++dvbCalls;return GuideResult::pending;
    };
    const auto submitDvb=[&](const std::string& key,const std::string& digest,
        const std::string& body,const std::uint64_t generation=1) {
        return worker.startDvbGuide("backend","actor",dvbId,generation,key,digest,body,
            []{return true;},dvbTask);
    };
    assert(submitDvb("bad","not-a-digest",request).statusCode==422);
    auto dvb=submitDvb("guide-key",approval,request);
    for(int i=0;i<100&&dvb.statusCode==409;++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));dvb=submitDvb("guide-key",approval,request);
    }
    assert(dvb.statusCode==202);
    const auto dvbDone=wait(dvb.operation.operationId);
    assert(dvbDone.state==MutationOperationState::succeeded&&dvbDone.resourceType=="DvbGuide"&&
        dvbDone.resourceId==dvbId&&dvbDone.actionFamily=="dvb.guide.publish"&&
        dvbDone.expectedRevision==approval&&dvbDone.expectedResourceFingerprint==approval&&
        dvbDone.requestFingerprint=="dvb.guide.v1:"+approval+":"+request&&
        dvbDone.resultReference=="dvb_guide_owner_pending"&&dvbCalls==1);
    assert(submitDvb("guide-key",approval,request).operation.operationId==dvbDone.operationId);
    assert(submitDvb("guide-key",approval,std::string(64,'c')).statusCode==409);
    assert(submitDvb("guide-key",std::string(64,'c'),request).statusCode==409);
    assert(submitDvb("guide-key",approval,request,2).statusCode==409);
    assert(worker.startDvbGuide("backend","actor",dvbId,1,"guide-key",approval,request,
        []{return false;},dvbTask).statusCode==409);
    assert(dvbCalls==1&&!repository.read("backend",dvbId));
    // Same provider ID/key as an IPTV operation must not collide with it.
    assert(source->sourceId.size()==32);
    RefreshSubmission distinct;
    for(int i=0;i<100;++i) {
        distinct=worker.startDvbGuide("backend","actor",source->sourceId,1,"guide-key",approval,request,
            []{return true;},[](const auto& allowed){assert(allowed());return GuideResult::sent;});
        if(distinct.statusCode==202)break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    assert(distinct.statusCode==202&&distinct.operation.operationId!=guideDone.operationId);
    assert(wait(distinct.operation.operationId).resultReference=="dvb_guide_sent");
    // Authorization is checked again by the worker and passed to the actual
    // publisher. Revocation between reservation and dispatch must not publish.
    std::atomic<int> dvbChecks{0},deniedCalls{0};
    RefreshSubmission denied;
    for(int i=0;i<100;++i) {
        denied=worker.startDvbGuide("backend","actor",dvbId,1,"revoked",approval,request,
            [&]{return ++dvbChecks<2;},[&](const auto&){++deniedCalls;return GuideResult::sent;});
        if(denied.statusCode==202)break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    assert(denied.statusCode==202);
    assert(wait(denied.operation.operationId).state==MutationOperationState::failedBeforeDispatch&&deniedCalls==0);
    // A publisher that cannot confirm whether it sent data is not retried.
    RefreshSubmission uncertain;
    for(int i=0;i<100;++i) {
        uncertain=worker.startDvbGuide("backend","actor",dvbId,1,"unknown",approval,request,
            []{return true;},[](const auto&){return GuideResult::unknown;});
        if(uncertain.statusCode==202)break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    assert(uncertain.statusCode==202);
    const auto unknown=wait(uncertain.operation.operationId);
    assert(unknown.state==MutationOperationState::outcomeUnknown&&unknown.resultReference=="dvb_guide_outcome_unknown");
    assert(submitDvb("unknown",approval,request).operation.operationId==unknown.operationId&&dvbCalls==1);
    RefreshSubmission crashed;
    for(int i=0;i<100;++i) {
        crashed=worker.startDvbGuide("backend","actor",dvbId,1,"exception",approval,request,
            []{return true;},[](const auto&)->GuideResult{throw std::runtime_error("fixture");});
        if(crashed.statusCode==202)break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    assert(crashed.statusCode==202);
    const auto crash=wait(crashed.operation.operationId);
    assert(crash.state==MutationOperationState::outcomeUnknown&&crash.resultReference=="dvb_guide_interrupted");
    assert(submitDvb("exception",approval,request).operation.operationId==crash.operationId&&dvbCalls==1);
    // Exercise the new Core-to-helper adapter on the real durable worker.
    // The real Python publisher is separately exercised by its epgd fixture.
    const auto helper=std::filesystem::path(root)/"guide-worker-fixture.py";
    {
        std::ofstream out(helper);
        out << "import json, sys, pathlib, stat\n"
               "args=sys.argv[1:]\n"
               "assert args[0]=='--dvb-web-publish'\n"
               "for flag in ('--mapping-file','--inventory','--xmltv'):\n"
               "    p=pathlib.Path(args[args.index(flag)+1])\n"
               "    assert stat.S_IMODE(p.stat().st_mode)==0o600\n"
               "assert args[args.index('--expected-source')+1]=='"+dvbId+"'\n"
               "print(json.dumps({'status':'pending'}))\n";
    }
    const DvbGuideWorker bridge(helper,std::filesystem::path(root)/"state.db");
    const DvbGuideInputs payload{"backend",dvbId,"epgd","actor","",1,"mapping","guide",{}};
    std::atomic<int> inventoryCalls{0};
    const auto freshInventory=[&]()->std::optional<std::string>{++inventoryCalls;return "catalog";};
    RefreshSubmission handedOff;
    for(int i=0;i<100;++i) {
        handedOff=bridge.submit(worker,payload,freshInventory,[]{return true;},"core-bridge",approval);
        if(handedOff.statusCode==202)break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    assert(handedOff.statusCode==202);
    const auto bridgeDone=wait(handedOff.operation.operationId);
    assert(bridgeDone.state==MutationOperationState::succeeded&&
        bridgeDone.resultReference=="dvb_guide_owner_pending"&&inventoryCalls==1);
    assert(bridgeDone.requestFingerprint=="dvb.guide.v1:"+approval+":"+dvb_guide_detail::requestDigest(payload));
    assert(bridge.submit(worker,payload,freshInventory,[]{return true;},"core-bridge",approval).operation.operationId==bridgeDone.operationId);
    auto modified=payload;modified.xmltv+="x";
    assert(bridge.submit(worker,modified,freshInventory,[]{return true;},"core-bridge",approval).statusCode==409);
    assert(inventoryCalls==1&&!repository.read("backend",dvbId));
    const auto before=*repository.read("backend",source->sourceId);
    PlaylistSchedule plan;
    plan.actor="actor";plan.activation=7;plan.hours=6;
    assert(repository.saveSchedule(before,plan));
    assert(db.execute("UPDATE iptv_schedule SET due=1"));
    const auto allow=[](const PlaylistSchedule& p){return p.activation==7?1u:0u;};
    for(int i=0;i<200&&repository.nextSchedule("backend",2);++i) {
        worker.runDue("backend",allow);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    assert(!repository.nextSchedule("backend",2));
    for(int i=0;i<200&&repository.read("backend",source->sourceId)->activeGeneration==before.activeGeneration;++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    assert(repository.read("backend",source->sourceId)->activeGeneration!=before.activeGeneration);
    worker.schedule("backend",allow);
    // The requested load now hangs on the schedule thread; refreshing still works.
    for(int i=0;i<1000&&!catalog->loads;++i)std::this_thread::sleep_for(std::chrono::milliseconds(10));
    assert(catalog->loads==1&&!catalog->release);
    RefreshSubmission during;
    for(int i=0;i<200;++i) {
        during=worker.start("backend","actor",source->sourceId,1,1,"during-load",[]{return true;});
        if(during.statusCode==202)break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    assert(during.statusCode==202);
    assert(wait(during.operation.operationId).state==MutationOperationState::succeeded);
    assert(!catalog->release);
    // Explicit read uses that same bounded worker, no durable submission.
    std::atomic<bool> reading{false},releaseRead{false};
    bool readStarted=false;
    for(int i=0;i<200&&!readStarted;++i) {
        readStarted=worker.startRead([&]{
            reading=true;
            while(!releaseRead&&!worker.stopRequested())std::this_thread::sleep_for(std::chrono::milliseconds(5));
        });
        if(!readStarted)std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    assert(readStarted);
    for(int i=0;i<200&&!reading;++i)std::this_thread::sleep_for(std::chrono::milliseconds(5));
    assert(reading&&!worker.startRead([]{}));
    assert(worker.start("backend","actor",source->sourceId,1,1,"while-preview",[]{return true;}).statusCode==409);
    assert(submitDvb("busy",approval,request).statusCode==409);
    releaseRead=true;
    worker.stop();  // cancels the hanging load
    assert(notifications>=5&&!worker.startRead([]{}));
    assert(worker.start("backend","actor",source->sourceId,1,1,"third",[]{return true;}).statusCode==503);
    // Publication with state ready -> ready must still emit the existing
    // invalidation notification; a new in-memory content revision is enough.
    const auto readyCatalog=std::make_shared<Catalog>();
    readyCatalog->release=true;
    runtime.setCatalog(readyCatalog);
    std::atomic<int> catalogEvents{0};
    // Simulate process interruption in the existing journal. Startup
    // recovers DVB independently without reading/creating an IPTV source.
    const auto interruptedDvb=[&](const std::string& key,MutationOperationState state) {
        MutationOperation op;
        op.operationId=generateMutationOperationId();
        op.actorId="actor";op.backendId="backend";op.backendGeneration=1;
        op.resourceType="DvbGuide";op.resourceId=dvbId;op.actionFamily="dvb.guide.publish";
        op.idempotencyKey=key;op.expectedRevision=approval;op.expectedResourceFingerprint=approval;
        op.requestFingerprint="dvb.guide.v1:"+approval+":"+request;
        op.requestedAt=op.updatedAt=1;
        const auto reserved=ops.reserve(op);assert(reserved.ok());
        auto saved=reserved.operation;
        if(state!=MutationOperationState::accepted) {
            const auto dispatched=ops.transition(saved.operationId,saved.operationRevision,saved.state,
                MutationOperationState::dispatching,"",2);
            assert(dispatched.ok());saved=dispatched.operation;
            if(state==MutationOperationState::executedUnverified) {
                const auto executed=ops.transition(saved.operationId,saved.operationRevision,saved.state,state,
                    "dvb_guide_sent",3);
                assert(executed.ok());saved=executed.operation;
            }
        }
        return saved.operationId;
    };
    const auto acceptedId=interruptedDvb("crash-before",MutationOperationState::accepted);
    const auto dispatchId=interruptedDvb("crash-during",MutationOperationState::dispatching);
    const auto executedId=interruptedDvb("crash-after",MutationOperationState::executedUnverified);
    IptvRefreshOperationRuntime readyWorker(db,ops,repository,runtime,{},[&]{++catalogEvents;});
    for(const auto& id:{acceptedId,dispatchId,executedId}) {
        const auto recovered=ops.findById(id);assert(recovered.ok());
        assert(recovered.operation.state==(id==acceptedId?MutationOperationState::failedBeforeDispatch:MutationOperationState::outcomeUnknown));
        assert(recovered.operation.resultReference=="dvb_guide_interrupted");
        const auto replayDvb=readyWorker.startDvbGuide("backend","actor",dvbId,1,
            recovered.operation.idempotencyKey,approval,request,[]{return true;},dvbTask);
        assert(replayDvb.statusCode==202&&replayDvb.operation.operationId==id&&dvbCalls==1);
    }
    readyWorker.schedule("backend",allow);
    readyWorker.requestCatalog();
    for(int i=0;i<1000&&catalogEvents.load()<1;++i)std::this_thread::sleep_for(std::chrono::milliseconds(10));
    assert(catalogEvents==1&&readyCatalog->contentRevision()==1);
    readyWorker.requestCatalog();
    for(int i=0;i<1000&&catalogEvents.load()<2;++i)std::this_thread::sleep_for(std::chrono::milliseconds(10));
    assert(catalogEvents==2&&readyCatalog->contentRevision()==2);
    readyWorker.stop();
    db.close();std::filesystem::remove_all(root);
    std::cout<<"IPTV refresh operation lifecycle: PASS\n";
}
