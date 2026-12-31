#include "M3uSourceRuntime.h"
#include "Database.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sys/stat.h>
#include <sys/file.h>
#include <fcntl.h>
#include <unistd.h>

using namespace vdrsuite::iptv;
int main(int argc,char** argv) {
    auto root=(std::filesystem::temp_directory_path()/"iptv-source-owner-XXXXXX").string();
    assert(mkdtemp(root.data()));
    const auto privateDir=(std::filesystem::path(root)/"private").string();
    assert(mkdir(privateDir.c_str(),0700)==0);
    const auto dbPath=(std::filesystem::path(root)/"fixture.db").string();
    Database db;
    assert(db.open(dbPath));
    IptvCatalogRepository repo(db);
    M3uSourceRuntime owner(repo,privateDir);
    assert(owner.initialize());
    const std::string statusId(32,'a'),statusFile=privateDir+"/"+statusId+".guide-status";
    std::ofstream(statusFile) << R"("1|sent|1791565200")";
    assert(::chmod(statusFile.c_str(),0600)==0);
    assert(owner.guideStatus(statusId,1)=="sent|1791565200");
    assert(owner.guideStatus(statusId,2).empty());
    std::ofstream(statusFile) << R"("1|private|1791565200")";
    assert(owner.guideStatus(statusId,1).empty());
    std::filesystem::remove(statusFile);
    assert(!owner.create("a","bad","m3u-url","file:///etc/passwd"));
    assert(!owner.create("a","bad","unknown","fixture"));
    assert(repo.list("a")->empty());
    const std::string m3u="#EXTM3U\n#EXTINF:-1 tvg-id=\"hint\",News\nhttps://example.test/a?token=fixture\n";
    assert(chmod(privateDir.c_str(),0755)==0);
    assert(!owner.create("a","bad","m3u-file",m3u)&&repo.list("a")->empty());
    assert(chmod(privateDir.c_str(),0700)==0);
    const auto a=owner.create("a","Playlist","m3u-file",m3u);
    assert(a&&a->revision==1&&repo.list("a")->size()==1);
    assert(!repo.createPrepared("b",a->sourceId,"collision","m3u-file"));
    const auto file=std::filesystem::path(privateDir)/(a->sourceId+".1.source");
    struct stat st{};assert(stat(file.c_str(),&st)==0&&(st.st_mode&07777)==0600);
    db.close();assert(db.open(dbPath));
    M3uSourceRuntime reopened(repo,privateDir);
    assert(reopened.initialize());
    assert(reopened.refresh(*a).state==PersistentRefreshState::published);
    const auto active=repo.read("a",a->sourceId);
    const auto rows=repo.page(*active,{});
    assert(rows&&rows->size()==1&&reopened.resolve(*active,rows->at(0).entryId)=="https://example.test/a?token=fixture");
    using G=M3uSourceRuntime::GuideProviderResult;
    const auto providerPath=std::filesystem::path(privateDir)/(a->sourceId+".1.guide-url");
    assert(reopened.guideProviderVersion(*active)=="none");
    const auto beforeGuide=repo.selection(*active);
    for(const std::string bad:{"http://example.test/guide","https://u@example.test/guide",
        "https://example.test:444/guide","https://example.test//guide","https://example.test/a#fragment",
        "https://example.test/a b","https://example.test/a\\b","file:///etc/passwd"})
        assert(reopened.saveGuideProvider(*active,"none",bad)==G::invalid);
    assert(!std::filesystem::exists(providerPath));
    const std::string guideUrl="https://example.test/guide.xml.gz?token=fixture";
    assert(reopened.saveGuideProvider(*active,"none",guideUrl)==G::saved);
    assert(stat(providerPath.c_str(),&st)==0&&(st.st_mode&07777)==0600&&st.st_nlink==1);
    std::ifstream provider(providerPath);std::string stored;std::getline(provider,stored);
    assert(stored==guideUrl);
    const auto token=reopened.guideProviderVersion(*active);
    assert(token.rfind("configured:",0)==0&&token.find("fixture")==token.npos);
    assert(reopened.saveGuideProvider(*active,"none","off")==G::conflict);
    auto wrong=*active;wrong.backendId="foreign";
    assert(reopened.saveGuideProvider(wrong,token,"off")==G::conflict);
    wrong=*active;wrong.activeGeneration=std::string(32,'d');
    assert(reopened.saveGuideProvider(wrong,token,"off")==G::conflict);
    const int locked=::open((privateDir+"/"+a->sourceId+".guide-lock").c_str(),O_RDWR);
    assert(locked>=0&&::flock(locked,LOCK_EX|LOCK_NB)==0);
    assert(reopened.saveGuideProvider(*active,token,"off")==G::conflict);
    ::close(locked);
    assert(reopened.saveGuideProvider(*active,token,"https://other.example/guide")==G::saved);
    const auto newToken=reopened.guideProviderVersion(*active);
    assert(newToken!=token);
    assert(reopened.saveGuideProvider(*active,token,"off")==G::conflict);
    assert(reopened.saveGuideProvider(*active,newToken,"off")==G::saved);
    assert(reopened.guideProviderVersion(*active)=="none"&&!std::filesystem::exists(providerPath));
    assert(repo.selection(*active)->guide==beforeGuide->guide&&repo.selection(*active)->guideVersion==beforeGuide->guideVersion);
    std::filesystem::create_symlink(file,providerPath);
    assert(reopened.guideProviderVersion(*active).empty());
    assert(reopened.saveGuideProvider(*active,"none",guideUrl)==G::unavailable);
    assert(std::filesystem::is_symlink(providerPath));
    std::filesystem::remove(providerPath);
    auto foreign=*active;foreign.backendId="b";
    assert(reopened.refresh(foreign).state==PersistentRefreshState::stale);
    assert(!reopened.update(foreign,"Other","m3u-file",m3u));
    assert(chmod(file.c_str(),0644)==0);
    assert(reopened.refresh(*active).state==PersistentRefreshState::privateStorageFailed);
    assert(chmod(file.c_str(),0600)==0);
    const auto future=std::filesystem::path(privateDir)/(a->sourceId+".2.source");
    {std::ofstream orphan(future);orphan<<"unpublished";} // simulated crash before SQL
    const std::string second="#EXTM3U\n#EXTINF:-1 group-title=\"News\",Other\nhttps://example.test/b\n"
        "#EXTINF:-1 group-title=\"News\",100%_News\nhttps://example.test/c\n"
        "#EXTINF:-1 group-title=\"Sports\",Match\nhttps://example.test/d\n"
        "#EXTINF:-1,No group\nhttps://example.test/e\n";
    assert(reopened.update(*active,"New","m3u-file",second));
    const auto edited=repo.read("a",a->sourceId);
    assert(edited&&edited->revision==2&&edited->activeRevision==1);
    assert(!reopened.update(*active,"Stale","m3u-file",m3u));
    assert(reopened.refresh(*active).state==PersistentRefreshState::stale);
    assert(!reopened.resolve(*active,rows->at(0).entryId));
    assert(repo.page(*edited,{})->size()==1);
    assert(reopened.refresh(*edited).state==PersistentRefreshState::published);
    const auto latest=repo.read("a",a->sourceId);
    assert(latest&&repo.page(*latest,{})->at(0).name=="Other");
    const auto groups=repo.groups(*latest);
    assert(groups&&groups->size()==3&&groups->at(0).name.empty()&&groups->at(0).count==1);
    assert(groups->at(1).name=="News"&&groups->at(1).count==2);
    const auto groupPage=repo.groups(*latest,std::string(""),1);
    assert(groupPage&&groupPage->size()==1&&groupPage->at(0).name=="News");
    assert(repo.groups(*latest,std::string("News"),100)->at(0).name=="Sports");
    const auto matches=repo.page(*latest,{},-1,100,"nEwS");
    assert(matches&&matches->size()==2&&matches->at(0).name=="Other");
    assert(repo.page(*latest,{},-1,100,"%_")->at(0).name=="100%_News");
    assert(repo.page(*latest,std::string("Sports"),-1,100,"news")->empty());
    assert(repo.page(*latest,std::string("News"),0,100,"news")->size()==1);
    assert(repo.groups(*latest,{},100,"%_")->at(0).count==1);
    assert(!repo.page(*latest,{},-1,100,std::string(257,'x')));
    assert(!repo.groups(*active));
    auto foreignLatest=*latest;foreignLatest.backendId="b";
    assert(!repo.groups(foreignLatest));
    // Worker cancellation and publication admission must not replace the
    // last-good catalog, even after acquisition has succeeded.
    const auto cancelled=reopened.refresh(*latest,{},[]{return true;});
    assert(cancelled.acquisition==M3uRefreshResult::cancelled);
    bool checked=false;
    const auto denied=reopened.refresh(*latest,{}, {},[&]{checked=true;return false;});
    assert(checked&&denied.state!=PersistentRefreshState::published);
    assert(repo.read("a",latest->sourceId)->activeGeneration==latest->activeGeneration);
    assert(repo.page(*latest,{})->size()==4);
    const std::string mixed="#EXTM3U\n#EXTINF:-1 tvg-language=\"English;Deutsch\" tvg-country=\"AT\" group-title=\"AT | SPORT\",One\nhttp://a/1\n"
        "#EXTINF:-1 group-title=\"DE | NEWS\",Two\nhttp://a/2\n#EXTINF:-1 group-title=\"Foreign\",Three\nhttp://a/3\n"
        "#EXTINF:-1 group-title=\"FR | SPORT\",Four\nhttp://a/4\n";
    const auto mix=reopened.create("a","Mixed","m3u-file",mixed);
    assert(mix&&reopened.refresh(*mix).state==PersistentRefreshState::published);
    auto m=*repo.read("a",mix->sourceId);
    auto view=repo.selection(m);
    assert(view&&view->facets.size()==4&&view->choices=="*|*|*");
    assert(!repo.saveSelection(m,0,"de,en|*|*",{{"not present","de"}}));
    assert(!repo.saveSelection(m,0,"de,?x|*|*",{}));
    assert(repo.saveSelection(m,0,"de,en|*|*",{}));
    assert(!repo.saveSelection(m,0,"*|*|*",{}));
    assert(repo.page(m,{},-1,50,"",true)->size()==2);
    assert(repo.groups(m,{},50,"",true)->size()==2);
    assert(repo.page(m,{},0,1,"",true)->at(0).name=="Two");
    assert(repo.page(m,{},-1,50,"Three",true)->empty());
    assert(repo.saveSelection(m,1,"en|AT|sp",{}));
    assert(repo.page(m,{},-1,50,"",true)->at(0).name=="One");
    assert(repo.saveSelection(m,2,"de|*|*",{{"Foreign","de"}}));
    assert(repo.page(m,{},-1,50,"",true)->size()==3);
    assert(repo.page(m,{})->size()==4);
    assert(reopened.refresh(m).state==PersistentRefreshState::published);
    assert(!repo.saveSelection(m,3,"*|*|*",{}));
    m=*repo.read("a",mix->sourceId);
    db.close();assert(db.open(dbPath));
    assert(repo.page(m,{},-1,50,"",true)->size()==3);
    assert(repo.saveSelection(m,3,"xx|*|*",{{"Foreign",""}}));
    assert(repo.page(m,{},-1,50,"",true)->at(0).name=="Three");
    assert(repo.saveSelection(m,4,"*|*|*",{}));
    assert(repo.page(m,{},-1,50,"",true)->size()==4);
    const std::string vodPlaylist="#EXTM3U\n#EXTINF:-1 tvg-type=\"movie\",Film (2024)\nhttp://example.test/movie/u/p/17.mp4\n"
        "#EXTINF:-1 tvg-type=\"series\",Show S01E01 One\nhttp://example.test/series/u/p/19.mkv\n";
    const auto vd=reopened.create("a","Vod","m3u-file",vodPlaylist);
    assert(vd&&reopened.refresh(*vd).state==PersistentRefreshState::published);
    const auto vsource=*repo.read("a",vd->sourceId);const auto vstate=*repo.vodState(vsource);
    const auto vpage=repo.vodPage(vsource,vstate,"movie",{});
    assert(vpage&&vpage->total==1&&vpage->items[0].title=="Film");
    const auto vseries=repo.vodPage(vsource,vstate,"series",{});
    assert(vseries&&vseries->total==1&&repo.vodSeasons(vsource,vstate,vseries->items[0].id)==std::vector<int>{1});
    assert(reopened.refresh(vsource).state==PersistentRefreshState::published);
    assert(repo.vodPage(vsource,*repo.vodState(vsource),"movie",{})->items[0].id==vpage->items[0].id);
    const auto newVod=*repo.vodState(vsource);
    assert(reopened.resolveVod(vsource,newVod,"movie",vpage->items[0].id)=="http://example.test/movie/u/p/17.mp4");
    const auto ep=repo.vodEpisodes(vsource,newVod,vseries->items[0].id,1,{})->items[0].id;
    assert(reopened.resolveVod(vsource,newVod,"episode",ep)=="http://example.test/series/u/p/19.mkv");
    assert(!reopened.resolveVod(vsource,vstate,"movie",vpage->items[0].id));
    assert(!reopened.resolveVod(vsource,newVod,"series",vseries->items[0].id));
    if(argc==2){
        const auto url=std::string(argv[1])+"/get.php?username=u&password=p&type=m3u_plus&output=ts";
        assert(!reopened.create("a","Invalid","xtream",std::string(argv[1])+"/valid"));
        const auto plain=reopened.create("a","Direct","m3u-url",url);
        assert(plain&&reopened.refresh(*plain).state==PersistentRefreshState::published);
        const auto xt=reopened.create("a","Provider","xtream",url);
        assert(xt&&reopened.accounts().json(*xt)=="null");
        assert(reopened.refresh(*xt).state==PersistentRefreshState::published);
        const auto nativeState=*repo.vodState(*xt);
        assert(!nativeState.generation.empty()&&repo.vodPage(*xt,nativeState,"movie",{})->total==1);
        const auto series=repo.vodPage(*xt,nativeState,"series",{})->items[0].id;
        assert(reopened.refreshVodEpisodes(*xt,nativeState,series));
        assert(repo.vodEpisodes(*xt,nativeState,series,1,{})->total==1);
        const auto movie=repo.vodPage(*xt,nativeState,"movie",{})->items[0].id;
        const auto episode=repo.vodEpisodes(*xt,nativeState,series,1,{})->items[0].id;
        assert(reopened.resolveVod(*xt,nativeState,"movie",movie)==std::string(argv[1])+"/movie/u/p/7.mp4");
        assert(reopened.resolveVod(*xt,nativeState,"episode",episode)==std::string(argv[1])+"/series/u/p/11.mkv");
        // The resolver only needs the durable catalog and private definition.
        M3uSourceRuntime restarted(repo, privateDir);
        assert(restarted.initialize());
        assert(restarted.resolveVod(*xt,nativeState,"movie",movie)==std::string(argv[1])+"/movie/u/p/7.mp4");
        assert(!reopened.resolveVod(*xt,nativeState,"series",series));
        assert(!reopened.resolveVod(*xt,nativeState,"movie",episode));
        assert(!reopened.resolveVod(*plain,nativeState,"movie",movie));
        auto wrong=*xt;wrong.backendId="foreign";
        assert(!reopened.resolveVod(wrong,nativeState,"movie",movie));
        auto stale=nativeState;stale.generation="stale";
        assert(!reopened.resolveVod(*xt,stale,"movie",movie));
        const auto status=reopened.accounts().json(*xt);
        assert(status.find(R"("state":"active")")!=std::string::npos);
        assert(status.find(R"("categoryCount":1)")!=std::string::npos);
        assert(status.find("PRIVATE")==std::string::npos);
        const auto x=repo.read("a",xt->sourceId);
        assert(x&&reopened.update(*x,"Changed","xtream",url));
        assert(reopened.accounts().json(*repo.read("a",xt->sourceId))=="null");
        assert(!reopened.resolveVod(*xt,nativeState,"movie",movie));
        assert(!reopened.resolveVod(*repo.read("a",xt->sourceId),nativeState,"movie",movie));
        const auto live=reopened.create("a","Native","xtream-live",url);
        assert(live&&reopened.refresh(*live).state==PersistentRefreshState::published);
        auto activeLive=*repo.read("a",live->sourceId);
        auto liveRows=*repo.page(activeLive,{});
        assert(liveRows.size()==2&&liveRows[0].kind=="live"&&liveRows[0].group=="DE | SPORT");
        const auto firstId=liveRows[0].entryId;
        assert(reopened.resolve(activeLive,firstId)==std::string(argv[1])+"/live/u/p/12.ts");
        assert(repo.saveSelection(activeLive,0,"de|DE|sp",{}));
        assert(repo.page(activeLive,{},-1,50,"",true)->size()==1);
        assert(repo.saveSelection(activeLive,1,"de|*|*",{{"","de"}}));
        assert(reopened.refresh(activeLive).state==PersistentRefreshState::published);
        activeLive=*repo.read("a",live->sourceId);
        assert(repo.page(activeLive,{},-1,50,"",true)->size()==2);
        assert(repo.page(activeLive,{})->at(0).entryId==firstId);
        assert(reopened.refresh(activeLive).state==PersistentRefreshState::acquisitionFailed);
        assert(repo.read("a",live->sourceId)->activeGeneration==activeLive.activeGeneration);
        const auto hls=reopened.create("a","HLS","xtream-live",url.substr(0,url.size()-2)+"m3u8");
        assert(hls&&reopened.refresh(*hls).state==PersistentRefreshState::published);
        const auto hlsSource=*repo.read("a",hls->sourceId);
        const auto second=repo.page(hlsSource,{})->at(1);
        assert(second.classification=="GBot:en:");
        assert(reopened.resolve(hlsSource,second.entryId)==std::string(argv[1])+"/live/u/p/15.m3u8");
        const auto http=reopened.create("a","HTTP","m3u-url",std::string(argv[1])+"/redirect");
        assert(http&&reopened.refresh(*http).state==PersistentRefreshState::published);
        const auto h=repo.read("a",http->sourceId);
        assert(h&&repo.page(*h,{})->at(0).name=="News");
        const auto hrows=repo.page(*h,{});
        assert(hrows&&reopened.resolve(*h,hrows->at(0).entryId)=="http://example.test/stream?token=fixture");
        assert(reopened.update(*h,"HTTP edited","m3u-url",std::string(argv[1])+"/error"));
        const auto changed=repo.read("a",h->sourceId);
        assert(changed&&reopened.refresh(*changed).state==PersistentRefreshState::acquisitionFailed);
        assert(repo.read("a",h->sourceId)->activeGeneration==h->activeGeneration);
        assert(!reopened.resolve(*changed,hrows->at(0).entryId));
    }
    db.close();std::filesystem::remove_all(root);
    std::cout<<"IPTV configured source runtime: PASS\n";
}
