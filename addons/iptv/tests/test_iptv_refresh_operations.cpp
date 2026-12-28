#include "IptvRefreshOperationRuntime.h"
#include "Database.h"
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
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
    IptvRefreshOperationRuntime readyWorker(db,ops,repository,runtime,{},[&]{++catalogEvents;});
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
