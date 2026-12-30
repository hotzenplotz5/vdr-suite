#include "IptvCatalogRepository.h"
#include "Database.h"
#include <cassert>
#include <iostream>
#include <filesystem>
#include <cstdlib>
#include <unistd.h>

using namespace vdrsuite::iptv;
int main() {
    auto pattern = (std::filesystem::temp_directory_path() / "iptv-repository-XXXXXX").string();
    const auto* folder = mkdtemp(pattern.data());
    assert(folder);
    const auto path = (std::filesystem::path(folder) / "fixture.db").string();
    Database db;
    assert(db.open(path));
    IptvCatalogRepository repo(db);
    assert(repo.ensureSchema() && repo.ensureSchema());
    const auto a = repo.create("a", "Playlist", "m3u-url");
    const auto b = repo.create("b", "Playlist", "m3u-file");
    assert(a && b && a->sourceId != b->sourceId && a->revision == 1);
    assert(!repo.read("b",a->sourceId) && repo.list("a")->size()==1);
    const auto g = repo.begin(*a);
    assert(g && repo.append(*a,*g,{{"id1","News","Live","live","news",0}}));
    assert(repo.page(*a,{})->empty());
    assert(!repo.publish(*a,*g,2));
    assert(!repo.append(*a,*g,{{"id2","Film","VOD","vod","",1},{"id1","Duplicate","Live","live","",2}}));
    assert(repo.append(*a,*g,{{"id2","Film","VOD","vod","",1}}));
    assert(repo.publish(*a,*g,2));
    assert(!repo.publish(*a,*g,2));
    assert(!repo.page(*a,{}));
    auto active = repo.read("a",a->sourceId);
    assert(active && active->activeRevision==1 && active->activeGeneration==*g);
    const auto page = repo.page(*active,{},-1,1);
    assert(page && page->size()==1 && page->at(0).entryId=="id1");
    assert(repo.page(*active,{},0,100)->at(0).entryId=="id2");
    assert(repo.page(*active,std::string("VOD"))->at(0).name=="Film");
    std::int64_t nativeCount=-1;
    assert(repo.page(*active,{},-1,50,{},true,{},&nativeCount,true)->empty()&&nativeCount==0);
    assert(!repo.append(*b,*g,{{"id3","Wrong","Live","live","",0}}));
    const auto abandoned = repo.begin(*active);
    const auto next = repo.begin(*active);
    assert(abandoned && next && *abandoned!=*next);
    assert(!repo.append(*active,*abandoned,{{"id1","Old","Live","live","",0}}));
    assert(repo.append(*active,*next,{{"id1","Renamed","Live","live","news",0}}));
    assert(repo.update(*active,"New source","m3u-url"));
    assert(!repo.publish(*active,*next,1) && !repo.update(*active,"Stale","m3u-url"));
    const auto updated = repo.read("a",a->sourceId);
    assert(updated && updated->revision==2 && updated->activeRevision==1);
    assert(repo.page(*updated,{})->size()==2);
    const auto replacement = repo.begin(*updated);
    assert(replacement && repo.append(*updated,*replacement,{{"id1","Renamed","Live","live","news",0}}));
    assert(repo.publish(*updated,*replacement,1));
    const auto latest = repo.read("a",a->sourceId);
    assert(latest && latest->activeRevision==2 && !repo.page(*updated,{}));
    assert(repo.page(*latest,{})->at(0).entryId=="id1");
    assert(repo.page(*b,{})->empty());
    const auto gap = repo.begin(*latest);
    assert(gap && repo.append(*latest,*gap,{{"id1","Gap","Live","live","",1}}));
    assert(!repo.publish(*latest,*gap,1));
    assert(repo.pruneInactive(*latest,*gap)==0);
    assert(repo.abandon(*latest,*gap));
    assert(!repo.abandon(*latest,*gap) && !repo.publish(*latest,*gap,1));
    assert(repo.pruneInactive(*latest,*gap)==1);
    assert(repo.pruneInactive(*latest,*replacement)==0);
    assert(repo.pruneInactive(*latest,*g)==2);
    const auto large = repo.begin(*latest);
    std::vector<CatalogRow> rows;
    for (int i=0;i<201;++i) rows.push_back({"entry"+std::to_string(i),"Channel","Group","live","",i});
    assert(large && repo.append(*latest,*large,rows) && repo.publish(*latest,*large,201));
    const auto final = repo.read("a",a->sourceId);
    assert(final && repo.page(*final,{},-1,1000)->size()==100);
    assert(repo.page(*final,std::string("Group"),99,100)->size()==100);
    assert(repo.page(*final,{},199,100)->size()==1);
    assert(repo.pruneInactive(*final,*large)==0);
    assert(repo.pruneInactive(*final,*replacement)==1);
    assert(repo.pruneInactive(*final,*replacement)==0);
    db.close();
    assert(db.open(path));
    // Reinitializing the schema on an existing catalog must preserve published rows.
    assert(repo.ensureSchema() && repo.ensureSchema());
    const auto reopened = repo.read("a",a->sourceId);
    assert(reopened && reopened->activeGeneration==*large && reopened->revision==2);
    assert(repo.page(*reopened,{},199,100)->at(0).entryId=="entry200");
    // Unicode case folding in entry and group search, after a reconnect.
    const auto unicode = repo.begin(*reopened);
    assert(unicode && repo.append(*reopened,*unicode,{{"u1","ÜBER DEN WOLKEN","Ärzte","vod","",0},
        {"u2","Plain","Group","vod","",1}}) && repo.publish(*reopened,*unicode,2));
    const auto folded = repo.read("a",a->sourceId);
    std::int64_t matches = 0;
    assert(folded && repo.page(*folded,{},-1,50,"über den",false,{},&matches)->size()==1 && matches==1);
    assert(repo.page(*folded,{},-1,50,"ärZTE")->at(0).entryId=="u1");
    assert(repo.groups(*folded,{},50,"über")->at(0).name=="Ärzte");
    assert(repo.groups(*folded,std::string("A"),50,"ÄRZ")->size()==1);
    db.close();
    std::filesystem::remove_all(folder);
    std::cout << "IPTV SQLite catalog repository: PASS\n";
}
