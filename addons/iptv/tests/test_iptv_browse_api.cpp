#include "IptvBrowseApi.h"
#include "Database.h"
#include <cassert>
#include <iostream>

using namespace vdrsuite::iptv;
void testGuidePreviewContract() {
    const std::string source(32,'a'),gen(32,'b');
    const auto base="/api/v1/addons/iptv/sources?backendId=local&sourceId="+source+"&generation="+gen;
    const auto scope=base+"&guidePreview=1&expectedRevision=1&guideVersion=3&providerVersion=configured%3A1%3A2%3A3&nativeIds=";
    BrowseRequest q;
    assert(parseBrowseRequest(scope+"I-1-10001-1",q)&&q.guidePreview&&q.previewRevision==1&&q.guideVersion==3);
    const auto body="{\"source\":\""+source+"\",\"generation\":\""+gen+
        "\",\"revision\":1,\"guideVersion\":3,\"provider\":\"https\",\"rows\":[";
    const std::string row=R"({"nativeId":"I-1-10001-1","currentId":"One.de","currentState":"valid","currentOrigin":"playlist","catalogId":null,"catalogState":"none","conflict":false})";
    const std::string missing=R"({"nativeId":"I-1-10001-1","currentId":null,"currentState":"missing","currentOrigin":null,"catalogId":"One.de","catalogState":"suggested","conflict":false})";
    assert(validGuidePreviewResult(q,body+row+"]}")&&validGuidePreviewResult(q,body+missing+"]}"));
    assert(!validGuidePreviewResult(q,body+"]}")&&!validGuidePreviewResult(q,body+row+","+row+"]}"));
    assert(!validGuidePreviewResult(q,body+row+"]}trailing"));
    auto foreign=row;foreign.replace(foreign.find("10001"),5,"10002");
    assert(!validGuidePreviewResult(q,body+foreign+"]}"));
    auto secret=row;secret.replace(secret.find("One.de"),6,"https://secret");
    assert(!validGuidePreviewResult(q,body+secret+"]}"));
    auto feed=row;feed.replace(feed.find("One.de"),6,"One.de@Koln");
    assert(validGuidePreviewResult(q,body+feed+"]}"));
    for (const std::string bad : {"@Koln", "One.de@", "a@b@c", "a@-b", "a@.b", "-a", ".a"}) {
        auto malformed = row;
        malformed.replace(malformed.find("One.de"),6,bad);
        assert(!validGuidePreviewResult(q,body+malformed+"]}"));
    }
    assert(validXmltvGuideId("a@" + std::string(126,'b')));
    assert(!validXmltvGuideId("a@" + std::string(127,'b')));
    assert(!parseBrowseRequest(base+"&guidePreview=1",q));
    assert(!parseBrowseRequest(scope+"I-1-10001-1,I-1-10001-1",q));
    assert(!parseBrowseRequest(scope+"I-1-65536-1",q)&&!parseBrowseRequest(scope+"I-1-10001-1,",q));
    assert(!parseBrowseRequest(scope+"I-1-10001-1&url=https%3A%2F%2Fsecret",q));
}
void testGuideDiscoveryContract() {
    const std::string source(32,'a'),gen(32,'b');
    const auto base="/api/v1/addons/iptv/sources?backendId=local&sourceId="+source+"&generation="+gen;
    BrowseRequest q;
    const auto scope=base+"&guideDiscovery=1&expectedRevision=1";
    assert(parseBrowseRequest(scope,q)&&q.guideDiscovery&&!q.guidePreview&&q.previewRevision==1);
    assert(browseApi(q,true,nullptr).statusCode==503);
    assert(!parseBrowseRequest(base+"&guideDiscovery=1",q));
    assert(!parseBrowseRequest(base+"&guideDiscovery=0&expectedRevision=1",q));
    assert(!parseBrowseRequest(scope+"&port=123",q));
    assert(!parseBrowseRequest(scope+"&guidePreview=1",q));
    const std::string body=R"({"automaticSwitch":false,"epgd":{"importVerified":false,"publication":"owner_integration_required","state":"running_observed","xmltvPlugin":"observed"},"existingPublicationBackend":"extepg","extepg":{"importVerified":false,"state":"api_ready"},"sourcePublication":"epgd_checkpoint"})";
    assert(validGuideDiscoveryResult(body+"\n"));
    auto other=body;other.replace(other.find("api_ready"),9,"secret_url");
    assert(!validGuideDiscoveryResult(other));
    other=body;other.replace(other.find("false"),5,"true");
    assert(!validGuideDiscoveryResult(other));
    assert(!validGuideDiscoveryResult(body.substr(0,body.size()-1)+R"(,"path":"private"})"));
    assert(!validGuideDiscoveryResult(body+"garbage"));
}
void testPublicationPreviewContract() {
    const std::string source(32,'a'),gen(32,'b');
    const auto uri="/api/v1/addons/iptv/sources?backendId=local&sourceId="+source+"&generation="+gen+
        "&publicationPreview=1&expectedRevision=1&guideVersion=3&providerVersion=configured%3A1%3A2%3A3";
    BrowseRequest q;
    assert(parseBrowseRequest(uri,q)&&q.publicationPreview);
    assert(!parseBrowseRequest(uri+"&port=8080",q));
    const auto prefix=std::string(R"({"source":")")+source+R"(","generation":")"+gen+
        R"(","revision":1,"guideVersion":3,"backend":"epgd","previousBackend":"extepg","mapped":)";
    assert(validPublicationPreviewResult(q,prefix+R"(1,"total":1,"digest":")"+std::string(64,'c')+"\"}"));
    assert(validPublicationPreviewResult(q,prefix+R"(0,"total":1,"digest":""})"));
    assert(!validPublicationPreviewResult(q,prefix+R"(0,"total":1,"digest":")"+std::string(64,'c')+"\"}"));
    assert(!validPublicationPreviewResult(q,prefix+R"(1,"total":1,"digest":""})"));
}
int main() {
    testGuidePreviewContract();
    testGuideDiscoveryContract();
    testPublicationPreviewContract();
    Database db;
    assert(db.open(":memory:"));
    IptvCatalogRepository repo(db);
    assert(repo.ensureSchema());
    const auto xt=repo.create("xt","Provider","xtream");
    assert(xt);
    XtreamStatus accounts;
    XtreamAccount info;
    info.state=XtreamAccount::State::Active;
    info.maxConnections=3;
    accounts.record(*xt,info);
    BrowseRequest request;
    request.backendId="xt";
    request.endpoint=BrowseEndpoint::Sources;
    assert(browseApi(request,true,&repo,&accounts).body.find(R"("maxConnections":3)")!=std::string::npos);
    assert(browseApi(request,false,&repo,&accounts).body.find("maxConnections")==std::string::npos);
    request.endpoint=BrowseEndpoint::Library;
    assert(browseApi(request,true,&repo,&accounts).body.find("maxConnections")==std::string::npos);
    const auto source=repo.create("a","My \"source\"","m3u-url");
    assert(source&&repo.create("b","Other backend","m3u-url"));
    const auto gen=repo.begin(*source);
    assert(gen&&repo.append(*source,*gen,{{"id1","News \"HD\"","News","live","SECRET_HINT",0},
        {"iptv_0123456789abcdef0123456789abcdef","Sport","Sport","live","SECRET_HINT",1},{"id3","News radio","News","radio","SECRET_HINT",2}}));
    assert(repo.publish(*source,*gen,3));
    const auto base=std::string("/api/v1/addons/iptv/");
    const auto scope="?backendId=a&sourceId="+source->sourceId+"&generation="+*gen;
    auto read=[&](const std::string& path,bool enabled=true){BrowseRequest q;assert(parseBrowseRequest(base+path,q));return browseApi(q,enabled,&repo);};
    const auto selection=read("sources"+scope);
    assert(selection.statusCode==200&&selection.body.find("SECRET_HINT")==std::string::npos);
    assert(selection.body.find("ZZot:xx:")!=std::string::npos);
    auto result=read("library?backendId=a",false);
    assert(result.statusCode==200&&result.body.find("\"enabled\":false")!=std::string::npos&&result.body.find(source->sourceId)==std::string::npos);
    result=read("library?backendId=a");
    assert(result.statusCode==200&&result.body.find(source->sourceId)!=std::string::npos&&result.body.find("Other backend")==std::string::npos&&result.body.find("\"revision\"")==std::string::npos);
    assert(result.body.find("My \\\"source\\\"")!=std::string::npos&&result.headers.at("Cache-Control")=="no-store");
    assert(read("sources?backendId=a",false).body.find("\"revision\":1")!=std::string::npos);
    result=read("channels"+scope+"&group=News&limit=1");
    assert(result.statusCode==200&&result.body.find("id1")!=std::string::npos&&result.body.find("iptv_0123456789abcdef0123456789abcdef")==std::string::npos&&result.body.find("SECRET_HINT")==std::string::npos&&result.body.find("\"nextAfter\":0")!=std::string::npos);
    assert(result.body.find("nativeChannelId")==std::string::npos);
    assert(result.body.find(R"("total":2)")!=std::string::npos);
    const auto fav="channels"+scope+"&entries=0123456789abcdef0123456789abcdef";
    assert(read(fav).body.find("Sport")!=std::string::npos);
    assert(read(fav).body.find(R"("total":1)")!=std::string::npos);
    assert(read(fav+"&group=News").body.find(R"("total":0)")!=std::string::npos);
    assert(read(fav+"&search=News").body.find("Sport")==std::string::npos);
    assert(db.execute("CREATE TABLE iptv_native_binding AS SELECT backend_id backend,source_id source,"
        "entry_id entry,1 revision,10001 tid,entry_id='id1' verified FROM iptv_catalog_entries"));
    const auto active=*repo.read("a",source->sourceId);
    PlaylistSchedule schedule;
    schedule.actor="admin";schedule.activation=3;schedule.hours=6;
    assert(repo.saveSchedule(active,schedule)&&!repo.saveSchedule(active,schedule));
    const auto plan=repo.nextSchedule("a",INT64_MAX);
    assert(plan&&plan->hours==6&&plan->version==1&&repo.scheduleCurrent("a",*plan));
    assert(!repo.nextSchedule("b",INT64_MAX));
    const auto next=repo.begin(active);
    assert(next&&!repo.scheduleCurrent("a",*plan));
    assert(repo.append(active,*next,{{"id1","News","News","live","",0}}));
    assert(repo.scheduleCurrent("a",*plan)&&repo.abandon(active,*next));
    schedule.hours=0;schedule.version=1;
    assert(repo.saveSchedule(active,schedule)&&!repo.scheduleCurrent("a",*plan));
    assert(!repo.nextSchedule("a",INT64_MAX));
    assert(repo.saveGuide(active,0,"6|-60|I-1-10001-1=One.de"));
    assert(!repo.saveGuide(active,0,"12|0|"));
    assert(!repo.saveGuide(active,1,"6|0|I-1-10002-1=Unknown"));
    assert(!repo.saveGuide(active,1,"6|0|I-1-10001-1=https://provider"));
    assert(!repo.saveGuide(active,1,"6||"));
    assert(!repo.saveGuide(active,1,"1|0|"));
    assert(!repo.saveGuide(active,1,"6|1441|"));
    assert(read("sources"+scope).body.find("6|-60|I-1-10001-1=One.de")!=std::string::npos);
    assert(repo.saveGuide(active,1,"0|0|"));
    assert(!repo.saveGuide(active,2,"6|0||unknown"));
    assert(!repo.saveGuide(active,2,"6|0||epgd|extepg"));
    assert(!repo.saveGuide(active,2,"6|0|I-1-10001-1=One.de,|epgd"));
    assert(repo.saveGuide(active,2,"6|0|I-1-10001-1=One.de|epgd"));
    assert(repo.selection(active)->guide=="6|0|I-1-10001-1=One.de|epgd");
    assert(!repo.saveGuide(active,2,"6|0||extepg")); // stale revision
    assert(repo.saveGuide(active,3,"12|0|")); // legacy client preserves choice
    assert(repo.selection(active)->guide=="12|0||epgd");
    assert(repo.saveGuide(active,4,"12|0||server"));
    assert(repo.selection(active)->guide=="12|0|");
    result=read("channels"+scope);
    assert(result.body.find("I-1-10001-1")!=std::string::npos);
    assert(result.body.find("nativeChannelId")==result.body.rfind("nativeChannelId"));
    result=read("channels"+scope+"&group=News&after=0&search=RADIO");
    assert(result.statusCode==200&&result.body.find("id3")!=std::string::npos&&result.body.find("\"nextAfter\":null")!=std::string::npos);
    assert(read("groups"+scope+"&limit=1").body.find("\"count\":2")!=std::string::npos);
    assert(read("groups"+scope+"&after=News").body.find("Sport")!=std::string::npos);
    assert(read("channels"+scope,false).statusCode==404);
    BrowseRequest q;
    for(const auto& invalid : {base+"library?backendId=a&backendId=b",base+"library?backendId=%61",base+"library?backendId=*",
         base+"channels"+scope+"&entries=invalid",base+"channels"+scope+"&limit=101",base+"channels"+scope+"&limit=0",base+"channels"+scope+"&search=%00",
         base+"channels"+scope+"&search=%ff",base+"channels"+scope+"&after=-1",base+"channels"+scope+"&url=secret",
         base+"groups"+scope+"&group=News",base+"channels?backendId=a&sourceId="+source->sourceId})
        assert(!parseBrowseRequest(invalid,q));
    assert(parseBrowseRequest(base+"channels"+scope,q));
    q.backendId="b";assert(browseApi(q,true,&repo).statusCode==404);
    q.backendId="a";q.generation=std::string(32,'0');assert(browseApi(q,true,&repo).statusCode==409);
    assert(browseApi(q,true,nullptr).statusCode==503);
    VodCatalog vod;VodItem item;item.id="vod_"+active.sourceId+"_m_p1";item.title="Über";item.providerId=1;vod.movies.push_back(item);
    assert(repo.publishVod(active,*repo.vodState(active),vod));
    auto state=repo.vodState(active);assert(state&&!state->generation.empty());
    const auto vscope="?backendId=a&sourceId="+active.sourceId+"&generation="+state->generation;
    const auto vquery=base+"channels"+vscope+"&vod=movie&search=%C3%BCber";
    assert(parseBrowseRequest(vquery,q));
    const auto vres=browseApi(q,true,&repo);assert(vres.statusCode==200&&vres.body.find(item.id)!=std::string::npos);
    assert(browseApi(q,false,&repo).statusCode==404);
    assert(!parseBrowseRequest(vquery+"&url=secret",q));
    const auto series="vod_"+active.sourceId+"_s_p7";
    const auto expand=base+"channels"+vscope+"&vod=seasons&seriesId="+series+"&loadEpisodes=1";
    assert(parseBrowseRequest(expand,q)&&q.loadVodEpisodes&&q.vodSeries==series);
    assert(!parseBrowseRequest(vquery+"&loadEpisodes=1",q));
    assert(!parseBrowseRequest(expand+"&url=secret",q));
    q.generation=std::string(32,'0');assert(browseApi(q,true,&repo).statusCode==409);
    std::cout<<"IPTV browse API: PASS\n";
    return 0;
}
