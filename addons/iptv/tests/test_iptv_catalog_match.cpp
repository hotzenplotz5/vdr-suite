// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic fixtures only, no network.
#include "IptvBrowseApi.h"
#include "M3uSourceRuntime.h"
#include "IptvCatalogLogos.h"
#include "IExternalArtworkHttpTransport.h"
#include <fstream>
#include <ctime>
#include <fcntl.h>
#include "IptvSourceMutation.h"
#include "Database.h"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <sys/stat.h>
#include <unistd.h>

using namespace vdrsuite::iptv;
using S = CatalogMatchState;
using R = OrgRefreshResult;

#define CHECK(x) do { if (!(x)) { \
    std::cerr << "FAIL line " << __LINE__ << ": " #x "\n"; std::exit(1); } } while (0)

namespace {
const std::string channels = R"([
 {"id":"ZDF.de","name":"ZDF","country":"DE"},
 {"id":"DasErste.de","name":"Das Erste","alt_names":["ARD"],"country":"DE"},
 {"id":"MunchenTV.de","name":"M\u00fcnchen TV","country":"DE"},
 {"id":"WDR.de","name":"WDR Fernsehen","alt_names":["WDR"],"country":"DE"},
 {"id":"Sport.de","name":"Sport","country":"DE"},
 {"id":"SportUHD.de","name":"Sport UHD","country":"DE"},
 {"id":"SportPlus.de","name":"Sport+1","country":"DE"},
 {"id":"NewsA.de","name":"News One","country":"DE"},
 {"id":"NewsB.de","name":"News One","country":"DE"},
 {"id":"News.at","name":"News One","country":"AT"},
 {"id":"BBCOne.uk","name":"BBC One","country":"UK"},
 {"id":"Arte.fr","name":"Arte","country":"FR"},
 {"id":"Gone.de","name":"Gone TV","country":"DE","closed":"2020-01-01"}])";
const std::string feeds = R"([
 {"channel":"ZDF.de","id":"SD","name":"SD"},{"channel":"ZDF.de","id":"HD","name":"HD"},
 {"channel":"WDR.de","id":"Koln","name":"K\u00f6ln"},{"channel":"WDR.de","id":"Aachen","name":"Aachen"},
 {"channel":"WDR.de","id":"SD","name":"SD"},
 {"channel":"WDR.de","id":"Twin","name":"x"},{"channel":"WDR.de","id":"Twin","name":"y"},
 {"channel":"Arte.fr","id":"German","name":"German","broadcast_area":["c/DE"]},
 {"channel":"DasErste.de","id":"Dup","name":"a"},{"channel":"DasErste.de","id":"Dup","name":"b"}])";

const std::string logoList = R"([
 {"channel":"ZDF.de","in_use":true,"url":"https://i.imgur.com/zdf.png"},
 {"channel":"WDR.de","in_use":true,"url":"https://i.imgur.com/wdr.png"},
 {"channel":"WDR.de","feed":"Koln","in_use":true,"url":"https://i.imgur.com/koeln.png"},
 {"channel":"DasErste.de","in_use":true,"url":"https://i.imgur.com/erste.png"},
 {"channel":"NewsA.de","in_use":true,"url":"https://i.imgur.com/news.png"}])";

struct Source {
    std::string channelJson = channels, feedJson = feeds, logoJson = logoList;
    int calls = 0, logoCalls = 0;
    R logoResult = R::published;
    OrgReader reader() {
        return [this](OrgDocument d, std::string& body) {
            if (d == OrgDocument::logos) {
                ++logoCalls;
                body = logoJson;
                return logoResult;
            }
            ++calls;
            CHECK(d == OrgDocument::channels || d == OrgDocument::feeds);
            body = d == OrgDocument::channels ? channelJson : feedJson;
            return R::published;
        };
    }
};

void replacements() {
    Source source;
    source.channelJson=R"([
      {"id":"Old.de","name":"Old","country":"DE","replaced_by":"Mid.de","closed":"2020"},
      {"id":"Mid.de","name":"Mid","country":"DE","replaced_by":"New.de","closed":"2021"},
      {"id":"New.de","name":"New","country":"DE"},
      {"id":"Cycle.de","name":"Cycle","country":"DE","replaced_by":"Cycle.de"},
      {"id":"Foreign.de","name":"Foreign","country":"DE","replaced_by":"Other.at"},
      {"id":"Other.at","name":"Other","country":"AT"},
      {"id":"Missing.de","name":"Missing","country":"DE","replaced_by":"No.de"}])";
    source.feedJson=R"([{"channel":"New.de","id":"HD","name":"HD"},
      {"channel":"New.de","id":"Dup","name":"a"},{"channel":"New.de","id":"Dup","name":"b"}])";
    OrgCatalog catalog;
    OrgOptions options;options.logos=options.streams=false;
    CHECK(catalog.refresh(source.reader(),options)==R::published);
    const auto snapshot=catalog.snapshot();
    CHECK(snapshot->replacement("Old.de@HD").feed->id=="HD");
    for(const auto* key:{"Cycle.de","Foreign.de","Missing.de","Old.de@SD","Old.de@Dup","Unknown.de"})
        CHECK(!snapshot->replacement(key).channel);
    CatalogMatcher matcher(snapshot);
    const auto manual=matcher.match({"Old","","DE","Old.de@HD"});
    CHECK(manual.state==S::manual&&manual.candidates.size()==1&&manual.candidates[0].channel->id=="New.de");
    const auto hint=matcher.match({"New","Old.de@HD","DE",""});
    CHECK(hint.state==S::suggested&&hint.candidates.size()==1&&hint.candidates[0].feed->id=="HD");
    CHECK(matcher.match({"Old","","DE","Old.de@SD"}).candidates.empty());
    CHECK(matcher.match({"New","Cycle.de","DE",""}).state==S::ambiguous);
}

void matching() {
    Source source;
    OrgCatalog catalog;
    OrgOptions options;
    options.logos = options.streams = false;
    CHECK(catalog.refresh(source.reader(), options) == R::published);
    const CatalogMatcher matcher(catalog.snapshot());
    const auto run = [&](const char* name, const char* hint = "", const char* country = "DE",
                         const char* manual = "") {
        return matcher.match({name, hint, country, manual});
    };
    const auto is = [](const CatalogMatch& m, S state, const char* id) {
        return m.state == state && m.total == 1 && m.candidates[0].channel->id == id;
    };
    // XMLTV ID with corroboration.
    CHECK(is(run("ZDF HD", "ZDF.de"), S::strong, "ZDF.de"));
    CHECK(!run("ZDF HD", "ZDF.de").candidates[0].feed);  // quality picks no feed
    CHECK(run("ZDF", "ZDF.de@HD").candidates[0].feed->id == "HD");
    CHECK(is(run("ZDF", "zdf.de"), S::suggested, "ZDF.de"));  // other case
    CHECK(is(run("ZDF", "ZDF.de@Typo"), S::suggested, "ZDF.de"));
    CHECK(is(run("Something", "ZDF.de"), S::suggested, "ZDF.de"));  // title differs
    CHECK(is(run("ZDF", "ZDF.de", "AT"), S::suggested, "ZDF.de"));  // country conflicts
    CHECK(run("ARD", "DasErste.de@Dup").state == S::ambiguous);
    CHECK(run("Das Erste", "ZDF.de").state == S::ambiguous);  // ID against title
    // Names never establish identity on their own.
    CHECK(is(run("ZDF"), S::suggested, "ZDF.de"));
    CHECK(is(run("ZDF", "", ""), S::weak, "ZDF.de"));
    CHECK(is(run("ZDF", "", "ZZ"), S::weak, "ZDF.de"));
    CHECK(run("News One").state == S::ambiguous && run("News One").total == 2);
    CHECK(run("News One", "", "").total == 3);
    CHECK(is(run("News One", "", "AT"), S::suggested, "News.at"));
    CHECK(is(run("News One", "NewsB.de"), S::strong, "NewsB.de"));
    // Spelling variants.
    for (const char* name : {"DE: ZDF", "|DE| zdf", "[DE] Z D F", "DE - ZDF (1080p)",
                             "ZDF FHD [Not 24/7]", "ZDF (Germany) [Geo-blocked]"})
        CHECK(is(run(name), S::suggested, "ZDF.de"));
    CHECK(is(run("Muenchen.TV"), S::suggested, "MunchenTV.de"));
    CHECK(is(run("M\xc3\x9cNCHEN-TV"), S::suggested, "MunchenTV.de"));
    CHECK(is(run("DasErste SD"), S::suggested, "DasErste.de"));
    CHECK(catalogNameKey("Deluxe TV", true) == "deluxetv");  // "De" is no prefix here
    // HD/SD/UHD and timeshift.
    CHECK(is(run("Sport HD"), S::suggested, "Sport.de"));
    CHECK(is(run("Sport UHD"), S::suggested, "SportUHD.de"));
    CHECK(is(run("Sport +1"), S::suggested, "SportPlus.de"));
    // Regional variants.
    const auto koeln = run("WDR K\xc3\xb6ln HD");
    CHECK(is(koeln, S::suggested, "WDR.de") && koeln.candidates[0].feed->id == "Koln");
    CHECK(run("WDR Fernsehen Aachen").candidates[0].feed->id == "Aachen");
    CHECK(!run("WDR").candidates[0].feed);
    CHECK(run("WDR Bonn").state == S::none);
    // The ID and the title naming different feeds is never resolved by either.
    for (const char* hint : {"WDR.de@Aachen", "wdr.de@Aachen", "WDR.de@SD"}) {
        const auto clash = run("WDR K\xc3\xb6ln", hint);
        CHECK(clash.state == S::ambiguous && clash.total == 2);
        CHECK(clash.candidates[0].channel->id == "WDR.de" && clash.candidates[1].channel->id == "WDR.de");
        CHECK(clash.candidates[0].byXmltvId && !clash.candidates[0].byName);
        CHECK(clash.candidates[1].byName && !clash.candidates[1].byXmltvId);
        CHECK(clash.candidates[1].feed->id == "Koln");
    }
    CHECK(run("WDR K\xc3\xb6ln", "WDR.de@Aachen").candidates[0].feed->id == "Aachen");
    // Agreement, and a title or ID without a region, stay resolved.
    CHECK(is(run("WDR K\xc3\xb6ln", "WDR.de@Koln"), S::strong, "WDR.de"));
    CHECK(run("WDR K\xc3\xb6ln", "WDR.de").candidates[0].feed->id == "Koln");
    CHECK(run("WDR", "WDR.de@Aachen").state == S::strong);
    // Unknown feed: never strong; only the feed named by the title is offered.
    const auto unknown = run("WDR K\xc3\xb6ln", "WDR.de@Bonn");
    CHECK(is(unknown, S::suggested, "WDR.de") && unknown.candidates[0].feed->id == "Koln");
    // Ambiguous upstream feed ID: unresolved and without any feed.
    const auto twin = run("WDR K\xc3\xb6ln", "WDR.de@Twin");
    CHECK(is(twin, S::ambiguous, "WDR.de") && !twin.candidates[0].feed);
    // A manual mapping still wins over the contradiction.
    const auto kept = run("WDR K\xc3\xb6ln", "WDR.de@Aachen", "DE", "WDR.de@Koln");
    CHECK(is(kept, S::manual, "WDR.de") && kept.candidates[0].feed->id == "Koln");
    CHECK(is(run("Arte"), S::suggested, "Arte.fr"));  // broadcast area
    CHECK(is(run("BBC One", "", "GB"), S::suggested, "BBCOne.uk"));
    // Missing catalog data and closed channels.
    CHECK(run("Unknown").state == S::none && run("").state == S::none);
    CHECK(run("Gone TV").state == S::none);
    CHECK(run("Unknown", "Nothing.de").state == S::none);
    CHECK(is(run("ZDF", "12345"), S::suggested, "ZDF.de"));
    CHECK(is(run("Gone TV", "Gone.de"), S::suggested, "Gone.de"));
    // A manual mapping wins and is never replaced by a suggestion.
    CHECK(is(run("ZDF", "ZDF.de", "DE", "DasErste.de"), S::manual, "DasErste.de"));
    const auto foreign = run("ZDF", "ZDF.de", "DE", "my-own-key");
    CHECK(foreign.state == S::manual && foreign.candidates.empty());
    CHECK(CatalogMatcher(nullptr).match({"ZDF", "", "DE", ""}).state == S::none);
}

void catalogBrowsing() {
    Source source;
    source.channelJson=R"([{"id":"A.de","name":"First","alt_names":["Ein Sender"],"country":"DE","categories":["news"]},
        {"id":"B.at","name":"Second","country":"AT","categories":["news","sports"]},
        {"id":"C.de","name":"Closed","country":"DE","closed":"2025-01-01","categories":["movies"]},
        {"id":"D.de","name":"No language","country":"DE","categories":["news"]},
        {"id":"E.de","name":"Duplicate feeds","country":"DE","categories":["news"]}])";
    source.feedJson=R"([{"channel":"A.de","id":"HD","name":"HD","languages":["deu","eng"]},
        {"channel":"B.at","id":"AT","name":"AT","languages":["deu"]},
        {"channel":"E.de","id":"Duplicate","name":"a","languages":["deu"]},
        {"channel":"E.de","id":"Duplicate","name":"b","languages":["eng"]}])";
    CatalogSuggestions catalog(source.reader());
    CHECK(catalog.browse({}).state=="disabled"&&source.calls==0);
    catalog.configure(true,"");
    CHECK(catalog.browse({}).state=="loading"&&source.calls==0);
    catalog.refreshIfStale({});
    const auto all=catalog.browse({});
    CHECK(all.state=="ready"&&all.results.find("Closed")==std::string::npos);
    CHECK(all.facets==R"({"countries":["AT","DE"],"languages":["deu","eng"],"categories":["news","sports"]})");
    const auto filtered=catalog.browse({"","DE","deu","news",0});
    CHECK(filtered.results.find("A.de")!=std::string::npos&&filtered.results.find("B.at")==std::string::npos);
    CHECK(filtered.results.find("D.de")==std::string::npos&&filtered.results.find("E.de")==std::string::npos);
    CHECK(filtered.results.find("url")==std::string::npos&&filtered.results.find("feedId")==std::string::npos);
    CHECK(catalog.browse({"Ein Sender","","","",0}).results.find("A.de")!=std::string::npos);
    CHECK(catalog.browse({"","AT","eng","sports",0}).results=="[]");
    CHECK(source.calls==2&&source.logoCalls==0);
    // Configuration country limits apply to the browsing snapshot too.
    catalog.configure(true,"AT");
    catalog.refreshIfStale({});
    CHECK(catalog.browse({}).facets.find("DE")==std::string::npos);
    CHECK(catalog.browse({}).results.find("B.at")!=std::string::npos);
    // A later catalog page does not repeat the preceding page.
    source.channelJson="[";
    for(int i=10;i<35;++i) {
        if(i>10)source.channelJson+=',';
        source.channelJson+="{\"id\":\"Test"+std::to_string(i)+".de\",\"name\":\"Test "+std::to_string(i)+"\",\"country\":\"DE\"}";
    }
    source.channelJson+=']';
    source.feedJson=R"([{"channel":"Test10.de","id":"hd","name":"HD"}])";
    catalog.configure(true,"DE");
    catalog.refreshIfStale({});
    const auto first=catalog.browse({});
    CHECK(first.nextOffset&&*first.nextOffset==20&&first.results.find("Test29.de")!=std::string::npos);
    CHECK(first.results.find("Test30.de")==std::string::npos);
    const auto second=catalog.browse({"","","","",*first.nextOffset});
    CHECK(!second.nextOffset&&second.results.find("Test30.de")!=std::string::npos);
    CHECK(second.results.find("Test29.de")==std::string::npos);
    CHECK(catalog.browse({"","","","",25}).results=="[]");
    catalog.configure(false,"DE");
    CHECK(catalog.browse({}).results=="[]"&&catalog.browse({}).state=="disabled");
}

void catalogBrowseRequests() {
    const auto uri="/api/v1/addons/iptv/channels?backendId=a&sourceId="+std::string(32,'a')+
        "&generation="+std::string(32,'b');
    BrowseRequest request;
    CHECK(parseBrowseRequest(uri+"&catalogBrowse=1",request)&&request.catalogBrowse);
    CHECK(parseBrowseRequest(uri+"&catalogBrowse=1&catalogCountry=DE&catalogLanguage=deu&catalogCategory=news&catalogOffset=20&catalogQuery=K%C3%B6ln",request));
    CHECK(request.catalogFilter.country=="DE"&&request.catalogFilter.language=="deu"&&
          request.catalogFilter.category=="news"&&request.catalogFilter.offset==20&&request.catalogFilter.text=="Köln");
    for(const auto* suffix:{"&catalogCountry=DE","&catalogBrowse=0","&catalogBrowse=1&matches=1",
        "&catalogBrowse=1&catalogLanguage=DE","&catalogBrowse=1&catalogCountry=DEU",
        "&catalogBrowse=1&catalogCategory=../x","&catalogBrowse=1&catalogOffset=-1",
        "&catalogBrowse=1&catalogOffset=500001","&catalogBrowse=1&catalogCountry=AT&catalogCountry=DE"})
        CHECK(!parseBrowseRequest(uri+suffix,request));
    CHECK(parseBrowseRequest(uri+"&matches=1&catalogQuery=ZDF",request)&&!request.catalogBrowse&&request.matches);
    CHECK(parseBrowseRequest(uri+"&nativeOnly=1&matches=1",request)&&request.nativeOnly&&request.matches);
    CHECK(!parseBrowseRequest(uri+"&nativeOnly=0",request));
    CHECK(!parseBrowseRequest(uri+"&nativeOnly=1&catalogBrowse=1",request));
}

void conditionalCatalog() {
    auto root=(std::filesystem::temp_directory_path()/"iptv-conditional-XXXXXX").string();
    CHECK(mkdtemp(root.data()));
    Source upstream;
    auto now=std::chrono::steady_clock::now();
    const auto clock=[&]{return now;};
    int calls=0,mode=0;
    const OrgConditionalReader reader=[&](OrgDocument doc,const OrgValidators& known,std::string& body,OrgValidators& received){
        ++calls;
        const bool channel=doc==OrgDocument::channels;
        CHECK(channel||doc==OrgDocument::feeds);
        const std::string tag=channel?"\"channels\"":"\"feeds\"";
        if(mode==0) CHECK(known.empty());
        else CHECK(known.etag==tag&&known.lastModified=="Mon, 28 Dec 2026 00:00:00 GMT");
        if(mode==3&&!channel)return R::readError;
        if(mode!=0&&(mode!=2||!channel))return R::notModified;
        received={tag,"Mon, 28 Dec 2026 00:00:00 GMT"};
        body=channel?upstream.channelJson:upstream.feedJson;
        return R::published;
    };
    CatalogSuggestions first(upstream.reader(),clock,root,reader);
    first.configure(true,"DE");first.refreshIfStale({});
    CHECK(calls==2&&first.lookup("ZDF.de")&&first.contentRevision()==1);
    mode=1;now+=std::chrono::hours(25);first.refreshIfStale({});
    CHECK(calls==4&&first.lookup("ZDF.de")&&first.contentRevision()==1);
    // Persisted validators survive restart and mixed 200/304.
    CatalogSuggestions again(upstream.reader(),clock,root,reader);
    again.configure(true,"DE");again.refreshIfStale({});
    CHECK(calls==4&&again.lookup("ZDF.de"));
    mode=2;upstream.channelJson=R"([{"id":"New.de","name":"New","country":"DE"}])";
    now+=std::chrono::hours(25);again.refreshIfStale({});
    CHECK(calls==6&&again.lookup("New.de")&&!again.lookup("ZDF.de")&&again.contentRevision()==2);
    mode=3;now+=std::chrono::hours(25);again.refreshIfStale({});
    CHECK(calls==8&&again.lookup("New.de")&&again.contentRevision()==2);
    // A cold 304 cannot yield a published catalog.
    CatalogSuggestions cold(upstream.reader(),clock,{},[](OrgDocument,const OrgValidators&,std::string&,OrgValidators&){return R::notModified;});
    cold.configure(true,"DE");cold.refreshIfStale({});
    CHECK(cold.state()=="unavailable"&&cold.contentRevision()==0);
    std::filesystem::remove_all(root);
}

void durableCatalog() {
    auto root=(std::filesystem::temp_directory_path()/"iptv-metadata-XXXXXX").string();
    CHECK(mkdtemp(root.data()));
    const auto file=root+"/catalog-metadata-v1";
    auto now=std::chrono::steady_clock::now();
    const auto clock=[&]{return now;};
    Source upstream;
    {
        CatalogSuggestions first(upstream.reader(),clock,root);
        first.configure(true,"DE");first.refreshIfStale({});
        CHECK(first.state()=="ready"&&first.lookup("ZDF.de")&&!first.lookup("Arte.fr"));
        CHECK(first.contentRevision()==1&&!first.refreshDue()&&upstream.calls==2&&upstream.logoCalls==0);
        struct stat st{};
        CHECK(::lstat(file.c_str(),&st)==0&&S_ISREG(st.st_mode)&&(st.st_mode&07777)==0600);
        const auto revision=first.contentRevision();
        now+=std::chrono::hours(25);
        CHECK(first.refreshDue());first.refreshIfStale({});
        CHECK(first.contentRevision()==revision&&upstream.calls==4&&!first.refreshDue());
        // Malformed second document cannot replace the last-good pair.
        now+=std::chrono::hours(25);
        upstream.feedJson="<html>";
        first.refreshIfStale({});
        CHECK(first.state()=="ready"&&first.contentRevision()==revision&&first.lookup("ZDF.de"));
    }
    // Existing v1 caches have the same header/body layout, without the
    // v2 validator trailer. Retain them across an upgrade.
    {
        std::fstream legacy(file,std::ios::in|std::ios::out|std::ios::binary);
        legacy.seekp(7);legacy.put('1');CHECK(legacy.good());
    }
    // This fixture used the nonconditional reader: four empty validator lines.
    CHECK(::truncate(file.c_str(),static_cast<off_t>(std::filesystem::file_size(file)-12))==0);
    const auto priorCalls=upstream.calls;
    CatalogSuggestions restored(upstream.reader(),clock,root);
    restored.refreshIfStale({});
    CHECK(restored.state()=="disabled"&&upstream.calls==priorCalls&&!restored.refreshDue());
    // Raw documents are re-filtered for current settings, not the old country.
    restored.configure(true,"FR");restored.refreshIfStale({});
    CHECK(restored.state()=="ready"&&restored.lookup("Arte.fr")&&!restored.lookup("ZDF.de"));
    CHECK(restored.contentRevision()==1&&upstream.calls==priorCalls&&!restored.refreshDue());
    // A restart with a stale file publishes the cached stand before network.
    const auto wall=std::time(nullptr);
    const struct timespec times[2]{{wall-172800,0},{wall-172800,0}};
    CHECK(::utimensat(AT_FDCWD,file.c_str(),times,0)==0);
    CatalogSuggestions stale(upstream.reader(),clock,root);
    stale.configure(true,"DE");stale.refreshIfStale({});
    CHECK(stale.state()=="ready"&&stale.lookup("ZDF.de")&&stale.refreshDue());
    CHECK(upstream.calls==priorCalls);
    stale.refreshIfStale({}); // current upstream failure
    CHECK(stale.state()=="ready"&&stale.contentRevision()==1&&!stale.refreshDue());
    now+=std::chrono::hours(2);
    upstream.feedJson=feeds;
    upstream.channelJson=R"([{"id":"New.de","name":"New","country":"DE"}])";
    stale.refreshIfStale({});
    CHECK(stale.state()=="ready"&&stale.lookup("New.de")&&!stale.lookup("ZDF.de"));
    CHECK(stale.contentRevision()==2&&!stale.refreshDue());
    // Uncommitted crash orphan is ignored, then removed on the next write.
    {std::ofstream orphan(file+".tmp");orphan<<"partial";}
    CatalogSuggestions again(upstream.reader(),clock,root);
    again.configure(true,"DE");again.refreshIfStale({});
    CHECK(again.lookup("New.de")&&!again.lookup("ZDF.de"));
    now+=std::chrono::hours(25);
    again.refreshIfStale({});
    CHECK(!std::filesystem::exists(file+".tmp")&&again.contentRevision()==1);
    // Truncated/corrupt cache falls back to network, not bogus matches.
    CHECK(::truncate(file.c_str(),17)==0);
    CatalogSuggestions broken(upstream.reader(),clock,root);
    broken.configure(true,"DE");
    const auto before=upstream.calls;
    broken.refreshIfStale({});
    CHECK(broken.lookup("New.de")&&upstream.calls==before+2);
    // A same-size damaged document is caught by the checksum before parsing.
    {
        std::fstream damage(file,std::ios::in|std::ios::out|std::ios::binary);
        damage.seekp(40);damage.put('X');CHECK(damage.good());
    }
    CatalogSuggestions damaged(upstream.reader(),clock,root);
    damaged.configure(true,"DE");
    const auto damagedCalls=upstream.calls;
    damaged.refreshIfStale({});
    CHECK(damaged.lookup("New.de")&&upstream.calls==damagedCalls+2);
    // Cancellation after a complete response may not publish or overwrite.
    bool cancelled=false;
    const auto baseReader=upstream.reader();
    CatalogSuggestions cancelledLoad([&](OrgDocument doc,std::string& body){
        const auto result=baseReader(doc,body);
        if(doc==OrgDocument::feeds)cancelled=true;
        return result;
    },clock,root);
    cancelledLoad.configure(true,"DE");cancelledLoad.refreshIfStale({});
    CHECK(cancelledLoad.lookup("New.de")&&!cancelled);
    now+=std::chrono::hours(25);
    upstream.channelJson=R"([{"id":"Other.de","name":"Other","country":"DE"}])";
    cancelledLoad.refreshIfStale([&]{return cancelled;});
    CHECK(cancelled&&cancelledLoad.lookup("New.de")&&!cancelledLoad.lookup("Other.de"));
    CatalogSuggestions afterCancel(upstream.reader(),clock,root);
    afterCancel.configure(true,"DE");afterCancel.refreshIfStale({});
    CHECK(afterCancel.lookup("New.de")&&!afterCancel.lookup("Other.de"));
    upstream.channelJson=R"([{"id":"New.de","name":"New","country":"DE"}])";
    // Symlinks cannot be read as cache files; they may be safely replaced in
    // the private owner, without touching the target or existing access modes.
    CHECK(::rename(file.c_str(),(file+".other").c_str())==0);
    CHECK(::symlink((file+".other").c_str(),file.c_str())==0);
    CatalogSuggestions symlink(upstream.reader(),clock,root);
    symlink.configure(true,"DE");
    const auto calls=upstream.calls;
    symlink.refreshIfStale({});
    CHECK(symlink.lookup("New.de")&&upstream.calls==calls+2&&!std::filesystem::is_symlink(file));
    CHECK(std::filesystem::exists(file+".other"));
    // An unavailable cache location degrades to the original memory-only mode.
    CatalogSuggestions unwritable(upstream.reader(),clock,root+"/not-present");
    unwritable.configure(true,"DE");unwritable.refreshIfStale({});
    CHECK(unwritable.lookup("New.de"));
    std::filesystem::remove_all(root);
}

void lifecycle() {
    Source source;
    auto now = std::chrono::steady_clock::now();
    CatalogSuggestions catalog(source.reader(), [&] { return now; });
    const std::vector<CatalogMatchInput> zdf{{"ZDF", "ZDF.de", "DE", ""}};
    catalog.refreshIfStale({});
    CHECK(catalog.state() == "disabled" && source.calls == 0);  // off until enabled
    catalog.configure(true, "");
    CHECK(catalog.state() == "loading" && !catalog.suggest(zdf) && source.calls == 0);
    source.channelJson = "<html>";
    catalog.refreshIfStale({});
    CHECK(catalog.state() == "unavailable" && source.calls == 1);
    catalog.refreshIfStale({});
    CHECK(source.calls == 1);  // no retry within an hour
    now += std::chrono::hours(2);
    source.channelJson = channels;
    catalog.refreshIfStale({});
    const auto good = catalog.suggest(zdf);
    CHECK(catalog.state() == "ready" && good->at(0).find("\"match\":\"strong\"") != std::string::npos);
    const int loaded = source.calls;
    catalog.configure(true, "");  // unchanged configuration keeps the data
    catalog.refreshIfStale({});
    CHECK(source.calls == loaded);  // fresh for 24 h
    now += std::chrono::hours(25);
    source.channelJson = "[{}]";
    catalog.refreshIfStale({});
    CHECK(source.calls > loaded && catalog.suggest(zdf) == good);  // last good kept
    CHECK(catalog.lookup("ZDF.de@HD")->feed == "HD" && !catalog.lookup("No.de"));
    CHECK(!catalog.lookup("ZDF.de@No") && !catalog.lookup("DasErste.de@Dup"));
    CHECK(catalog.search("WDR K\xc3\xb6ln").find("\"feedId\":\"Koln\"") != std::string::npos);
    CHECK(catalog.search("port").find("SportUHD.de") != std::string::npos);
    CHECK(catalog.search("x") == "[]" && catalog.search("nothing here") == "[]");
    catalog.configure(false, "");
    CHECK(catalog.state() == "disabled" && !catalog.suggest(zdf) && !catalog.lookup("ZDF.de"));
    // Country change reloads with the filter; a result for an old setting is dropped.
    source.channelJson = channels;
    catalog.configure(true, "AT");
    catalog.refreshIfStale({});
    CHECK(catalog.lookup("News.at") && !catalog.lookup("ZDF.de"));
    CatalogSuggestions* self = nullptr;
    CatalogSuggestions racing([&](OrgDocument, std::string& body) {
        self->configure(false, "");
        body = channels;
        return R::published;
    });
    self = &racing;
    racing.configure(true, "");
    racing.refreshIfStale({});
    CHECK(racing.state() == "disabled" && !racing.lookup("ZDF.de"));
    CHECK(makeIptvCatalogSuggestions()->state() == "disabled");
}

struct FakeTransport final : IExternalArtworkHttpTransport {
    std::string body = "\x89PNG\r\n\x1a\nsource";
    long status = 200;
    std::vector<ExternalArtworkHttpRequest> seen;
    std::function<void()> during;
    ExternalArtworkHttpResponse perform(const ExternalArtworkHttpRequest& request) override {
        seen.push_back(request);
        if (during) during();
        ExternalArtworkHttpResponse response;
        response.statusCode = status;
        response.body = body;
        return response;
    }
};

void logos() {
    auto root = (std::filesystem::temp_directory_path() / "iptv-logo-XXXXXX").string();
    CHECK(mkdtemp(root.data()));
    const auto transport = std::make_shared<FakeTransport>();
    auto now = std::chrono::steady_clock::now();
    int converted = 0;
    CatalogLogos cache(root, transport,
        [&](const std::string&, const std::string&) {
            ++converted;
            return std::string("\x89PNG\r\n\x1a\nsmall");
        },
        [&] { return now; });
    cache.allow(true);
    const std::string url = "https://i.imgur.com/a.png";
    CHECK(cache.served("http://i.imgur.com/a.png").empty() && !cache.pending());
    CHECK(cache.served(url).empty() && cache.served(url).empty() && cache.pending());
    CHECK(transport->seen.empty());  // reading a list never downloads
    CHECK(!cache.fetch({}));
    CHECK(transport->seen.size() == 1 && converted == 1);
    CHECK(transport->seen[0].maximumResponseBytes == 1024 * 1024 && transport->seen[0].bearerToken.empty());
    const auto path = cache.served(url);
    CHECK(browse_detail::logoName(path));
    CHECK(cache.read(path).has_value());
    CHECK(!cache.read("../" + path) && !cache.read("1.svg"));
    CHECK(std::filesystem::file_size(root + "/catalog-logos/" + path) == 13);
    cache.fetch({});
    CHECK(transport->seen.size() == 1);  // cached logos are not fetched again
    // Failures and non-raster content wait a day.
    transport->status = 404;
    cache.served("https://i.imgur.com/gone.png");
    cache.fetch({});
    transport->status = 200;
    transport->body = "<svg/>";
    cache.served("https://i.imgur.com/vector.svg");
    cache.fetch({});
    CHECK(converted == 1 && transport->seen.size() == 3);
    CHECK(cache.served("https://i.imgur.com/gone.png").empty() && !cache.pending());
    now += std::chrono::hours(25);
    cache.served("https://i.imgur.com/gone.png");
    CHECK(cache.pending());
    CHECK(!cache.fetch([] { return true; }) && transport->seen.size() == 3);  // shutdown
    cache.fetch({});
    // Bounded batches and queue.
    for (int i = 0; i < 500; ++i) cache.served("https://i.imgur.com/" + std::to_string(i) + ".png");
    const auto before = transport->seen.size();
    CHECK(cache.fetch({}) && transport->seen.size() == before + CatalogLogos::batch);
    int batches = 1;
    while (cache.fetch({})) ++batches;
    CHECK(transport->seen.size() == before + CatalogLogos::maximumQueued);

    // The approved hosts of the real transport: everything else never connects.
    const auto real = makeIptvCatalogLogos(root);
    real->allow(true);
    CHECK(real->served("https://127.0.0.1/a.png").empty());
    CHECK(!real->fetch({}) && real->served("https://127.0.0.1/a.png").empty());

    // Real bounded thumbnail: transparency survives as PNG.
    const auto sample = root + "/sample.png";
    CHECK(std::system(("/usr/bin/ffmpeg -v error -f lavfi -i color=c=red@0.0:s=800x400,format=rgba "
                       "-frames:v 1 " + sample).c_str()) == 0);
    std::ifstream in(sample, std::ios::binary);
    transport->body.assign(std::istreambuf_iterator<char>(in), {});
    CHECK(mkdir((root+"/real").c_str(),0700)==0);
    CatalogLogos converting(root + "/real", transport);
    converting.allow(true);
    converting.served(url);
    converting.fetch({});
    const auto stored = converting.served(url);
    CHECK(!stored.empty());
    std::ifstream out(root + "/real/catalog-logos/" + stored, std::ios::binary);
    const std::string image(std::istreambuf_iterator<char>(out), {});
    CHECK(image.size() > 26 && static_cast<unsigned char>(image[19]) == 240);  // IHDR width
    CHECK(image[25] == 6);  // PNG colour type RGBA
    std::filesystem::remove_all(root);
}

void logoData() {
    const CatalogMatchInput zdf{"ZDF", "ZDF.de", "DE", ""};
    for (const char* broken : {"", "[]", "<html>", "[{}]", "[{\"channel\":1}]", "unreachable"}) {
        Source source;
        const bool unreachable = std::string(broken) == "unreachable";
        if (unreachable) source.logoResult = R::readError;
        else source.logoJson = broken;
        CatalogSuggestions catalog(source.reader());
        catalog.configure(true, "", true);
        catalog.refreshIfStale({});
        CHECK(catalog.state() == "ready" && catalog.lookup("ZDF.de"));
        CHECK(catalog.suggest({zdf})->at(0).find("\"match\":\"strong\"") != std::string::npos);
        CHECK(source.logoCalls == 1 && !catalog.logo(zdf) && !catalog.logosDue());
    }
    // A throwing logo request is contained as well.
    Source source;
    const auto reader = source.reader();
    CatalogSuggestions throwing([&](OrgDocument d, std::string& body) {
        if (d == OrgDocument::logos) throw 1;
        return reader(d, body);
    });
    throwing.configure(true, "", true);
    throwing.refreshIfStale({});
    CHECK(throwing.state() == "ready");
    // Without consent logos.json is never requested.
    Source quiet;
    auto now = std::chrono::steady_clock::now();
    CatalogSuggestions catalog(quiet.reader(), [&] { return now; });
    catalog.configure(true, "");
    catalog.refreshIfStale({});
    now += std::chrono::hours(48);
    catalog.refreshIfStale({});
    CHECK(quiet.logoCalls == 0 && !catalog.logo(zdf) && !catalog.logosDue());
    // Consent loads only the logo data; revoking drops it, the catalog stays.
    const int catalogCalls = quiet.calls;
    catalog.configure(true, "", true);
    CHECK(catalog.state() == "ready" && catalog.logosDue());
    catalog.refreshIfStale({});
    CHECK(quiet.calls == catalogCalls && quiet.logoCalls == 1 && catalog.logo(zdf));
    catalog.configure(true, "", false);
    CHECK(catalog.state() == "ready" && !catalog.logo(zdf));
    // A later failure retries after an hour and recovers.
    quiet.logoResult = R::readError;
    catalog.configure(true, "", true);
    catalog.refreshIfStale({});
    catalog.refreshIfStale({});
    CHECK(quiet.logoCalls == 2);
    now += std::chrono::hours(2);
    quiet.logoResult = R::published;
    catalog.refreshIfStale({});
    CHECK(quiet.logoCalls == 3 && catalog.logo(zdf));
}

// Revoked permission: nothing queued, nothing downloaded, nothing left behind.
void permission() {
    auto root = (std::filesystem::temp_directory_path() / "iptv-consent-XXXXXX").string();
    CHECK(mkdtemp(root.data()));
    const auto transport = std::make_shared<FakeTransport>();
    CatalogLogos cache(root, transport,
        [](const std::string&, const std::string&) { return std::string("\x89PNG\r\n\x1a\nx"); });
    const auto url = [](int i) { return "https://i.imgur.com/" + std::to_string(i) + ".png"; };
    CHECK(cache.served(url(0)).empty() && !cache.pending());  // none without consent
    cache.allow(true);
    cache.served(url(0));
    cache.fetch({});
    const auto stored = cache.served(url(0));
    CHECK(!stored.empty());
    for (int i = 1; i < 30; ++i) cache.served(url(i));
    cache.allow(false);
    CHECK(!cache.pending() && !cache.fetch({}) && transport->seen.size() == 1);
    CHECK(cache.served(url(0)).empty());
    CHECK(!std::filesystem::exists(root + "/catalog-logos/" + stored));
    // Revoked while a download runs: its result is discarded, the batch stops.
    cache.allow(true);
    for (int i = 1; i < 5; ++i) cache.served(url(i));
    transport->during = [&] { cache.allow(false); };
    CHECK(!cache.fetch({}) && transport->seen.size() == 2);
    CHECK(std::filesystem::is_empty(root + "/catalog-logos"));
    transport->during = {};
    cache.allow(true);
    CHECK(!cache.pending() && !cache.fetch({}));
    std::filesystem::remove_all(root);
}

void cleanupRegression() {
    auto root=(std::filesystem::temp_directory_path()/"iptv-cleanup-XXXXXX").string();
    CHECK(mkdtemp(root.data()));
    const auto transport=std::make_shared<FakeTransport>();
    int converted=0;
    bool throwConversion=false;
    CatalogLogos cache(root,transport,[&](const std::string&,const std::string&)->std::string {
        ++converted;
        if(throwConversion)throw std::runtime_error("conversion failed");
        return "\x89PNG\r\n\x1a\nx";
    });
    const auto url=[](int n){return "https://i.imgur.com/"+std::to_string(n)+".png";};
    cache.allow(true);
    cache.served(url(0));cache.fetch({});
    const auto name=cache.served(url(0));
    CHECK(!name.empty()&&cache.read(name));
    const auto dir=root+"/catalog-logos";
    const auto file=dir+"/"+name;
    // Simulated inaccessible cache directory: deny reads regardless of cleanup.
    CHECK(chmod(dir.c_str(),0555)==0);
    cache.allow(false);
    CHECK(!cache.read(name)&&std::filesystem::exists(file));
    cache.allow(true); // re-enable must not bypass failed revocation cleanup
    CHECK(!cache.read(name)&&cache.served(url(0)).empty()&&!cache.pending());
    CHECK(chmod(dir.c_str(),0700)==0);
    cache.allow(false);
    CHECK(!std::filesystem::exists(file)&&!cache.read(name));
    // A revocation inside the transport must prevent conversion and writes.
    cache.allow(true);
    cache.served(url(1));
    transport->during=[&]{cache.allow(false);};
    CHECK(!cache.fetch({})&&converted==1&&std::filesystem::is_empty(dir));
    transport->during={};
    // A throwing conversion cannot strand a private source temporary.
    cache.allow(true);
    cache.served(url(2));
    throwConversion=true;
    CHECK(!cache.fetch({})&&converted==2&&std::filesystem::is_empty(dir));
    cache.allow(false);
    CHECK(std::filesystem::is_empty(dir));
    std::filesystem::remove_all(root);
}
void logoRequest() {
    BrowseRequest request;
    const std::string base="/api/v1/addons/iptv/catalog-logo?backendId=a&name=";
    CHECK(parseBrowseRequest(base+"123.png",request)&&request.endpoint==BrowseEndpoint::Logo);
    CHECK(request.backendId=="a"&&request.logoName=="123.png");
    for(const auto* name:{"../123.png","123.svg","%31.png","123.png&backendId=b","123.png&name=9.png","123.png&x=1"})
        CHECK(!parseBrowseRequest(base+name,request));
    const auto denied=catalogLogoApi(false,std::string("image"));
    CHECK(denied.statusCode==404);
    CHECK(catalogLogoApi(true,{}).statusCode==404);
    const auto image=catalogLogoApi(true,std::string("image"));
    CHECK(image.statusCode==200&&image.body=="image"&&image.contentType=="image/png");
    CHECK(image.headers.at("Cache-Control")=="private, no-store");
}
void requests() {
    SourceMutationRequest q;
    const std::string head = "{\"backendId\":\"a\",\"sourceId\":\"" + std::string(32, 'a') +
        "\",\"expectedRevision\":1,\"name\":\"mapping\",\"kind\":\"mapping\",\"input\":";
    const std::string tail = ",\"generation\":\"" + std::string(32, 'b') + "\",\"entryId\":\"iptv_" +
        std::string(32, 'c') + "\"}";
    CHECK(parseSourceMutation(head + "\"ZDF.de@HD\"" + tail, q) && q.entryId.size() == 37);
    CHECK(parseSourceMutation(head + "\"-\"" + tail, q));
    CHECK(!parseSourceMutation(head + "\"a/b\"" + tail, q));
    CHECK(!parseSourceMutation(head + "\"ZDF.de\"}", q));
    const auto config = [&](const std::string& input, const std::string& source = "") {
        return parseSourceMutation("{\"backendId\":\"a\",\"sourceId\":\"" + source +
            "\",\"expectedRevision\":0,\"name\":\"catalog\",\"kind\":\"catalog\",\"input\":\"" +
            input + "\",\"version\":0}", q);
    };
    CHECK(config("off") && config("on") && config("on:DE,AT"));
    CHECK(config("on+logos") && config("on+logos:DE,AT"));
    CHECK(!config("off+logos") && !config("off:DE") && !config("on+x"));
    CHECK(!config("on:de") && !config("https://x.invalid") && !config("on", std::string(32, 'a')));
}

// Real source owner, repository and browse projection, including a restart.
void composition() {
    auto root = (std::filesystem::temp_directory_path() / "iptv-match-XXXXXX").string();
    CHECK(mkdtemp(root.data()));
    const auto privateDir = root + "/private";
    CHECK(mkdir(privateDir.c_str(), 0700) == 0);
    const auto list = [](const std::string& token, const std::string& first) {
        return "#EXTM3U\n#EXTINF:-1 tvg-type=\"live\" tvg-id=\"ZDF.de\" tvg-country=\"DE\"," + first +
            "\nhttps://example.invalid/a?token=" + token +
            "\n#EXTINF:-1 tvg-type=\"live\" tvg-country=\"DE\",News One\nhttps://example.invalid/b?" + token + "\n";
    };
    Source upstream;
    const auto mapped = [](const CatalogView& view, std::size_t row) {
        return view.rows.at(row).find("\"mapped\":true") != std::string::npos;
    };
    std::string sourceId, entry;
    {
        Database db;
        CHECK(db.open(root + "/fixture.db"));
        IptvCatalogRepository repository(db);
        M3uSourceRuntime owner(repository, privateDir);
        CHECK(owner.initialize());
        auto catalog = std::make_shared<CatalogSuggestions>(upstream.reader());
        owner.setCatalog(catalog);
        const auto created = owner.create("a", "List", "m3u-file", list("one", "ZDF HD"));
        CHECK(created && owner.refresh(*created).state == PersistentRefreshState::published);
        sourceId = created->sourceId;
        const auto source = *repository.read("a", sourceId);
        BrowseRequest request;
        const auto uri = "/api/v1/addons/iptv/channels?backendId=a&sourceId=" + sourceId +
            "&generation=" + source.activeGeneration;
        CHECK(parseBrowseRequest(uri, request) && !request.matches);
        CHECK(browseApi(request, true, &repository).body.find("catalog") == std::string::npos);
        CHECK(!parseBrowseRequest(uri + "&matches=0", request));
        CHECK(!parseBrowseRequest(uri + "&catalogQuery=zdf", request));
        CHECK(parseBrowseRequest(uri + "&matches=1&catalogQuery=WDR%20Aachen", request));
        const auto transport = std::make_shared<FakeTransport>();
        const auto cache = std::make_shared<CatalogLogos>(privateDir, transport,
            [](const std::string&, const std::string&) { return std::string("\x89PNG\r\n\x1a\nx"); });
        owner.setLogos(cache);
        const CatalogSuggest suggest = [&](const SourceMetadata& s, const std::vector<CatalogRow>& rows,
                                           const std::string& query, bool details) {
            return owner.suggest(s, rows, query, details);
        };
        const auto plain = [&] {
            BrowseRequest list;
            CHECK(parseBrowseRequest(uri, list));
            return browseApi(list, true, &repository, nullptr, {}, suggest).body;
        };
        CHECK(plain().find("logoUrl") == std::string::npos && !cache->pending());
        const auto body = [&] { return browseApi(request, true, &repository, nullptr, {}, suggest).body; };
        CHECK(body().find("\"catalogState\":\"disabled\"") != std::string::npos);
        CHECK(!repository.catalogConfig("a").enabled);
        CHECK(repository.saveCatalogConfig("a", 0, true, "DE"));
        CHECK(!repository.saveCatalogConfig("a", 0, false, ""));  // stale version
        CHECK(!repository.saveCatalogConfig("a", 1, true, "de;"));
        CHECK(!repository.catalogConfig("a").logos);
        CHECK(body().find("\"catalogState\":\"loading\"") != std::string::npos);
        CHECK(owner.catalogStatus("a") ==
            "{\"enabled\":true,\"logos\":false,\"countries\":\"DE\",\"version\":1,\"state\":\"loading\"}");
        catalog->refreshIfStale({});
        BrowseRequest discovery;
        CHECK(parseBrowseRequest(uri+"&catalogBrowse=1&catalogCountry=DE",discovery));
        const auto discovered=browseApi(discovery,true,&repository,nullptr,{}, {}, {},
            [&](const std::string& backend,const CatalogBrowseQuery& filter){return owner.browseCatalog(backend,filter);});
        CHECK(discovered.statusCode==200&&discovered.body.find("\"catalogState\":\"ready\"")!=std::string::npos);
        CHECK(discovered.body.find("\"items\":[]")!=std::string::npos&&discovered.body.find("ZDF.de")!=std::string::npos);
        CHECK(discovered.body.find("example.invalid")==std::string::npos&&!cache->pending());
        CHECK(browseApi(discovery,false,&repository).statusCode==404);
        const auto ready = body();
        CHECK(ready.find("\"catalogState\":\"ready\"") != std::string::npos);
        CHECK(ready.find("\"match\":\"strong\"") != std::string::npos);
        CHECK(ready.find("\"match\":\"ambiguous\"") != std::string::npos);
        if (ready.find("catalogResults\":[{") == std::string::npos) std::cerr << ready << "\n";
    CHECK(ready.find("\"catalogResults\":[{\"channelId\":\"WDR.de\"") != std::string::npos);
        CHECK(ready.find("example.invalid") == std::string::npos);
        // An existing opt-in without logo consent requests no logo at all.
        CHECK(!cache->pending() && upstream.logoCalls == 0 && ready.find("logoUrl") == std::string::npos);
        CHECK(repository.saveCatalogConfig("a", 1, true, "DE", true));
        CHECK(repository.catalogConfig("a").logos);
        owner.syncCatalog("a");
        catalog->refreshIfStale({});
        CHECK(upstream.logoCalls == 1);
        body();
        // Only the strong ZDF entry gets a logo; the ambiguous one never does.
        CHECK(cache->pending());
        cache->fetch({});
        CHECK(transport->seen.size() == 1 && transport->seen[0].url == "https://i.imgur.com/zdf.png");
        const auto listed = plain();
        CHECK(listed.find("\"logoUrl\":\"/api/v1/addons/iptv/catalog-logo?backendId=a&name=") != std::string::npos);
        CHECK(listed.find("logoUrl") == listed.rfind("logoUrl"));
        CHECK(listed.find("catalog\":{") == std::string::npos && listed.find("catalogState") == std::string::npos);
        BrowseRequest inventory;
        CHECK(parseBrowseRequest("/api/v1/addons/iptv/sources?backendId=a", inventory));
        CHECK(browseApi(inventory, true, &repository, nullptr, {}, {},
            [&](const std::string& b) { return owner.catalogStatus(b); }).body.find(
                "\"catalog\":{\"enabled\":true") != std::string::npos);

        using M = M3uSourceRuntime::MappingResult;
        auto rows = *repository.page(source, {});
        entry = rows[1].entryId;  // no tvg-id: the entry ID changes on refresh
        CHECK(owner.saveMapping(source, entry, "No.de") == M::unknownChannel);
        CHECK(owner.saveMapping(source, "iptv_" + std::string(32, '0'), "NewsA.de") == M::unknownEntry);
        CHECK(owner.saveMapping(source, entry, "NewsA.de") == M::saved);
        CHECK(owner.saveMapping(source, entry, "NewsB.de") == M::saved);  // correction
        CHECK(owner.saveMapping(source, rows[0].entryId, "DasErste.de") == M::saved);
        auto view = owner.suggest(source, rows);
        CHECK(mapped(view, 0) && mapped(view, 1));
        CHECK(view.rows[0].find("DasErste.de") != std::string::npos);  // beats the tvg-id
        CHECK(view.rows[1].find("NewsB.de") != std::string::npos);
        CHECK(repository.catalogMappings(source).size() == 2);
        // Mapped entries use the logo of the user's choice.
        transport->seen.clear();
        owner.suggest(source, rows, {}, false);
        CHECK(cache->pending());
        cache->fetch({});
        CHECK(transport->seen.size() == 1 && transport->seen[0].url == "https://i.imgur.com/erste.png");
        // Disabling the catalog cancels what is queued and revokes consent.
        for (int i = 0; i < 3; ++i) cache->served("https://i.imgur.com/q" + std::to_string(i) + ".png");
        CHECK(cache->pending());
        CHECK(repository.saveCatalogConfig("a", 2, false, "", true));
        CHECK(!repository.catalogConfig("a").logos);
        owner.syncCatalog("a");
        transport->seen.clear();
        CHECK(!cache->pending() && !cache->fetch({}) && transport->seen.empty());
        CHECK(repository.saveCatalogConfig("a", 3, true, "DE"));
        db.close();
    }
    // Restart: new owner objects, no catalog loaded, then a changed source URL.
    Database db;
    CHECK(db.open(root + "/fixture.db"));
    IptvCatalogRepository repository(db);
    M3uSourceRuntime owner(repository, privateDir);
    CHECK(owner.initialize());
    owner.setCatalog(std::make_shared<CatalogSuggestions>(upstream.reader()));
    auto source = *repository.read("a", sourceId);
    auto view = owner.suggest(source, *repository.page(source, {}));
    CHECK(view.state == "loading" && mapped(view, 0) && mapped(view, 1));
    CHECK(owner.refresh(source).state == PersistentRefreshState::published);
    CHECK(owner.update(*repository.read("a", sourceId), "List", "m3u-file", list("two", "ZDF HD")));
    CHECK(owner.refresh(*repository.read("a", sourceId)).state == PersistentRefreshState::published);
    source = *repository.read("a", sourceId);
    auto rows = *repository.page(source, {});
    CHECK(source.revision == 2 && rows[1].entryId != entry);
    view = owner.suggest(source, rows);
    CHECK(mapped(view, 0) && mapped(view, 1));
    CHECK(owner.saveMapping(source, rows[1].entryId, "-") == M3uSourceRuntime::MappingResult::saved);
    CHECK(!mapped(owner.suggest(source, rows), 1));
    // A renamed entry is a different entry: nothing is guessed.
    CHECK(owner.update(source, "List", "m3u-file", list("two", "Other")));
    CHECK(owner.refresh(*repository.read("a", sourceId)).state == PersistentRefreshState::published);
    source = *repository.read("a", sourceId);
    CHECK(!mapped(owner.suggest(source, *repository.page(source, {})), 0));
    CHECK(repository.saveCatalogConfig("a", 4, false, ""));
    CHECK(owner.suggest(source, *repository.page(source, {})).state == "disabled");

    // Existing manual guide mapping of a verified channel still wins.
    CHECK(repository.saveCatalogConfig("a", 5, true, ""));
    rows = *repository.page(source, {});
    CHECK(db.execute("CREATE TABLE iptv_native_binding(backend TEXT,source TEXT,entry TEXT,"
        "revision INTEGER,tid INTEGER,verified INTEGER)"));
    CHECK(db.execute("INSERT INTO iptv_native_binding VALUES('a','" + sourceId + "','" +
        rows[0].entryId + "'," + std::to_string(source.revision) + ",10001,1)"));
    CHECK(db.execute("INSERT INTO iptv_native_binding VALUES('a','" + sourceId + "','" +
        rows[1].entryId + "'," + std::to_string(source.revision-1) + ",10002,1)"));
    CHECK(db.execute("INSERT INTO iptv_native_binding VALUES('other','" + sourceId + "','" +
        rows[1].entryId + "'," + std::to_string(source.revision) + ",10003,1)"));
    std::int64_t nativeTotal=-1;
    auto verified=repository.page(source,{},-1,50,{},true,{},&nativeTotal,true);
    CHECK(verified&&verified->size()==1&&verified->front().entryId==rows[0].entryId&&nativeTotal==1);
    CHECK(verified->front().verifiedTid==10001);
    CHECK(repository.page(source,{},verified->front().position,50,{},true,{},nullptr,true)->empty());
    CHECK(repository.page(source,{},-1,50,{},true,{rows[1].entryId},&nativeTotal,true)->empty()&&nativeTotal==0);
    BrowseRequest only;
    CHECK(parseBrowseRequest("/api/v1/addons/iptv/channels?backendId=a&sourceId="+sourceId+
        "&generation="+source.activeGeneration+"&nativeOnly=1",only));
    const auto nativeBody=browseApi(only,true,&repository).body;
    CHECK(nativeBody.find("I-1-10001-1")!=std::string::npos&&nativeBody.find(rows[1].entryId)==std::string::npos);

    const std::string guide = "6|0|I-1-10001-1=DasErste.de";
    for (const char* bad : {"@Koln", "a@", "a@b@c", "a@-b", "a@.b"})
        CHECK(!repository.saveGuide(source, 0, std::string("6|0|I-1-10001-1=") + bad));
    CHECK(repository.saveGuide(source, 0, "6|0|I-1-10001-1=WDR.de@Koln"));
    CHECK(repository.selection(source)->guide == "6|0|I-1-10001-1=WDR.de@Koln");
    CHECK(repository.saveGuide(source, 1, guide));
    rows = *repository.page(source, {}, -1, 50, {}, true);
    owner.syncCatalog("a");
    owner.catalog()->refreshIfStale({});
    view = owner.suggest(source, rows);
    CHECK(view.rows[0].find("\"match\":\"manual\"") != std::string::npos);
    CHECK(view.rows[0].find("DasErste.de") != std::string::npos && !mapped(view, 0));
    CHECK(repository.selection(source)->guide == guide);
    db.close();
    std::filesystem::remove_all(root);
}
}  // namespace

int main() {
    matching();
    replacements();
    conditionalCatalog();
    lifecycle();
    catalogBrowsing();
    catalogBrowseRequests();
    durableCatalog();
    requests();
    logos();
    logoData();
    permission();
    cleanupRegression();
    logoRequest();
    composition();
    std::cout << "IPTV catalog matching: PASS\n";
}
