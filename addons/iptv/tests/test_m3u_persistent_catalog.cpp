#include "M3uPersistentCatalog.h"
#include "Database.h"
#include <cassert>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

using namespace vdrsuite::iptv;
int main(int argc, char** argv) {
    auto root=(std::filesystem::temp_directory_path()/"iptv-persistent-XXXXXX").string();
    assert(mkdtemp(root.data()));
    const auto privateDir=(std::filesystem::path(root)/"private").string();
    assert(mkdir(privateDir.c_str(),0700)==0);
    const auto dbPath=(std::filesystem::path(root)/"fixture.db").string();
    Database db;
    assert(db.open(dbPath));
    IptvCatalogRepository repo(db);
    assert(repo.ensureSchema());
    M3uPrivateLocators locators(privateDir);
    M3uPersistentCatalog owner(repo,locators);
    const auto source=repo.create("backend-a","M3U","m3u-file");
    assert(source);
    std::istringstream first("#EXTM3U\n#EXTINF:-1 tvg-id=\"private-hint\",News\nhttps://example.test/stream?token=first\n"
        "#EXTINF:-1 tvg-id=\"duplicate\",One\nhttps://example.test/one\n"
        "#EXTINF:-1 tvg-id=\"duplicate\",Two\nhttps://example.test/two\n");
    assert(owner.refreshStream(*source,first).state==PersistentRefreshState::published);
    const auto active=repo.read("backend-a",source->sourceId);
    assert(active&&active->activeRevision==1);
    const auto page=repo.page(*active,{});
    assert(page&&page->size()==3&&page->at(0).providerHint.empty());
    const auto id=page->at(0).entryId;
    assert(owner.resolve(*active,id)=="https://example.test/stream?token=first");
    auto foreign=*active; foreign.backendId="backend-b";
    assert(!owner.resolve(foreign,id));
    std::istringstream next("#EXTM3U\n#EXTINF:-1 tvg-id=\"duplicate\",One\nhttps://example.test/new-one\n"
        "#EXTINF:-1 tvg-id=\"private-hint\",News\nhttps://example.test/stream?token=second\n"
        "#EXTINF:-1,Unsupported\nfile:///etc/passwd\n");
    assert(owner.refreshStream(*active,next).state==PersistentRefreshState::published);
    const auto latest=repo.read("backend-a",source->sourceId);
    assert(latest&&latest->activeGeneration!=active->activeGeneration);
    assert(!locators.readAll(source->sourceId,active->activeGeneration));
    assert(repo.pruneInactive(*active,active->activeGeneration)==0);
    const auto nextPage=repo.page(*latest,{});
    assert(nextPage&&nextPage->size()==3&&nextPage->at(1).entryId==id);
    assert(nextPage->at(0).entryId!=page->at(1).entryId);
    assert(!owner.resolve(*active,id)&&owner.resolve(*latest,id)=="https://example.test/stream?token=second");
    assert(!owner.resolve(*latest,nextPage->at(2).entryId));
    std::istringstream empty("#EXTM3U\n");
    assert(owner.refreshStream(*latest,empty).state==PersistentRefreshState::acquisitionFailed);
    assert(repo.read("backend-a",source->sourceId)->activeGeneration==latest->activeGeneration);
    assert(chmod(privateDir.c_str(),0755)==0);
    std::istringstream unavailable("#EXTM3U\n#EXTINF:-1,New\nhttps://example.test/new\n");
    assert(owner.refreshStream(*latest,unavailable).state==PersistentRefreshState::privateStorageFailed);
    assert(chmod(privateDir.c_str(),0700)==0);
    assert(owner.resolve(*latest,id));
    db.close();
    assert(db.open(dbPath));
    assert(owner.resolve(*latest,id)=="https://example.test/stream?token=second");
    assert(repo.update(*latest,"Changed provider","m3u-file"));
    const auto edited=repo.read("backend-a",source->sourceId);
    assert(edited&&repo.page(*edited,{})->size()==3&&!owner.resolve(*edited,id)&&!owner.resolve(*latest,id));
    std::istringstream replacement("#EXTM3U\n#EXTINF:-1 tvg-id=\"private-hint\",News\nhttps://example.test/other-provider\n");
    assert(owner.refreshStream(*edited,replacement).state==PersistentRefreshState::published);
    const auto final=repo.read("backend-a",source->sourceId);
    assert(final&&repo.page(*final,{})->at(0).entryId!=id);
    assert(!owner.resolve(*final,id));
    if(argc==2) {
        const auto http=repo.create("backend-a","HTTP","m3u-url");
        assert(http);
        const std::string base=argv[1];
        const auto fetched=owner.refreshHttp(*http,base+"/redirect");
        assert(fetched.state==PersistentRefreshState::published&&fetched.httpStatus==200);
        const auto current=repo.read("backend-a",http->sourceId);
        assert(current);
        const auto rows=repo.page(*current,{});
        assert(rows&&rows->size()==1&&rows->at(0).name=="News");
        assert(owner.resolve(*current,rows->at(0).entryId)=="http://example.test/stream?token=fixture");
        const auto failure=owner.refreshHttp(*current,base+"/error");
        assert(failure.state==PersistentRefreshState::acquisitionFailed&&failure.httpStatus==403);
        assert(repo.read("backend-a",http->sourceId)->activeGeneration==current->activeGeneration);
        assert(owner.resolve(*current,rows->at(0).entryId));
        std::cout<<"IPTV persistent HTTP publication: PASS\n";
    }
    db.close();
    std::filesystem::remove_all(root);
    std::cout<<"IPTV persistent M3U catalog: PASS\n";
}
