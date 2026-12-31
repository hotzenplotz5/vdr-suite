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
    // Independent VOD publication uses exact opaque keys, not live row
    // positions. Reordering or failed VOD publication cannot rebind a title.
    const auto vodSource=repo.create("backend-a","VOD","m3u-file");
    assert(vodSource);
    const auto playlist=[](const std::string& token,bool reverse) {
        const auto movie="#EXTINF:-1 tvg-type=\"movie\",Movie (2024)\nhttps://example.test/movie/u/p/7.mp4?token="+token+"\n";
        const std::string episode="#EXTINF:-1 tvg-type=\"series\",Show S01E01 One\nhttps://example.test/series/u/p/9.mkv\n";
        return std::string("#EXTM3U\n")+(reverse?episode+movie:movie+episode);
    };
    std::istringstream vodFirst(playlist("first",false));
    assert(owner.refreshStream(*vodSource,vodFirst).state==PersistentRefreshState::published);
    auto vodCurrent=*repo.read("backend-a",vodSource->sourceId);
    const auto firstState=*repo.vodState(vodCurrent);
    const auto movieId=repo.vodPage(vodCurrent,firstState,"movie",{})->items.at(0).id;
    const auto showId=repo.vodPage(vodCurrent,firstState,"series",{})->items.at(0).id;
    const auto episodeId=repo.vodEpisodes(vodCurrent,firstState,showId,1,{})->items.at(0).id;
    assert(owner.resolveVod(vodCurrent,firstState,"movie",movieId)=="https://example.test/movie/u/p/7.mp4?token=first");
    assert(owner.resolveVod(vodCurrent,firstState,"episode",episodeId)=="https://example.test/series/u/p/9.mkv");
    assert(!owner.resolveVod(vodCurrent,firstState,"series",showId));
    assert(!owner.resolveVod(vodCurrent,firstState,"episode",movieId));
    auto foreignVod=vodCurrent;foreignVod.backendId="foreign";
    assert(!owner.resolveVod(foreignVod,firstState,"movie",movieId));
    const auto oldVodFile=std::filesystem::path(privateDir)/(vodSource->sourceId+"."+firstState.generation+".vod-locators");
    assert(std::filesystem::exists(oldVodFile));
    bool blocked=false;
    const auto failAfterPrepare=[&] {
        for(const auto& file:std::filesystem::directory_iterator(privateDir))
            if(file.path()!=oldVodFile&&file.path().filename().string().find(vodSource->sourceId+".")==0&&file.path().extension()==".vod-locators") {
                blocked=true;return false;
            }
        return true;
    };
    std::istringstream vodFailed(playlist("rejected",true));
    assert(owner.refreshStream(vodCurrent,vodFailed,{}, {},failAfterPrepare).state==PersistentRefreshState::published);
    vodCurrent=*repo.read("backend-a",vodSource->sourceId);
    assert(blocked&&repo.vodState(vodCurrent)->generation==firstState.generation);
    assert(failAfterPrepare()); // staged file retired, last-good file retained
    assert(owner.resolveVod(vodCurrent,firstState,"movie",movieId)=="https://example.test/movie/u/p/7.mp4?token=first");
    std::istringstream vodNext(playlist("second",true));
    assert(owner.refreshStream(vodCurrent,vodNext).state==PersistentRefreshState::published);
    vodCurrent=*repo.read("backend-a",vodSource->sourceId);
    const auto nextState=*repo.vodState(vodCurrent);
    assert(nextState.generation!=firstState.generation&&!std::filesystem::exists(oldVodFile));
    assert(!owner.resolveVod(vodCurrent,firstState,"movie",movieId));
    assert(owner.resolveVod(vodCurrent,nextState,"movie",movieId)=="https://example.test/movie/u/p/7.mp4?token=second");
    db.close();assert(db.open(dbPath));
    M3uPrivateLocators reopenedLocators(privateDir);
    M3uPersistentCatalog reopenedOwner(repo,reopenedLocators);
    assert(reopenedOwner.resolveVod(vodCurrent,nextState,"episode",episodeId)=="https://example.test/series/u/p/9.mkv");
    assert(repo.update(vodCurrent,"Edited","m3u-file"));
    auto editedVod=*repo.read("backend-a",vodSource->sourceId);
    assert(!reopenedOwner.resolveVod(editedVod,nextState,"movie",movieId));
    assert(!reopenedOwner.resolveVod(vodCurrent,nextState,"movie",movieId));
    std::istringstream vodEmpty("#EXTM3U\n#EXTINF:-1,Only Live\nhttps://example.test/live\n");
    assert(owner.refreshStream(editedVod,vodEmpty).state==PersistentRefreshState::published);
    editedVod=*repo.read("backend-a",vodSource->sourceId);
    assert(repo.vodPage(editedVod,*repo.vodState(editedVod),"movie",{})->items.empty());
    assert(!std::filesystem::exists(std::filesystem::path(privateDir)/(vodSource->sourceId+"."+nextState.generation+".vod-locators")));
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
        assert(owner.refreshHttp(*current,base+"/vod").state==PersistentRefreshState::published);
        const auto httpVod=*repo.read("backend-a",http->sourceId);
        const auto httpState=*repo.vodState(httpVod);
        const auto movies=repo.vodPage(httpVod,httpState,"movie",{});
        assert(movies&&movies->total==2);
        for(const auto& item:movies->items) {
            const auto locator=owner.resolveVod(httpVod,httpState,"movie",item.id);
            if(item.title=="HTTP Movie")assert(locator=="https://example.test/movie/u/p/42.mp4?token=fixture");
            else {assert(item.title=="Unsupported");assert(!locator);}
        }
        std::cout<<"IPTV persistent HTTP publication: PASS\n";
    }
    db.close();
    std::filesystem::remove_all(root);
    std::cout<<"IPTV persistent M3U catalog: PASS\n";
}
