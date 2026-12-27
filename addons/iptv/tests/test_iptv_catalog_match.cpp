// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic fixtures only, no network.
#include "IptvBrowseApi.h"
#include "M3uSourceRuntime.h"
#include "Database.h"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <sys/stat.h>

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
 {"channel":"Arte.fr","id":"German","name":"German","broadcast_area":["c/DE"]},
 {"channel":"DasErste.de","id":"Dup","name":"a"},{"channel":"DasErste.de","id":"Dup","name":"b"}])";

struct Source {
    std::string channelJson = channels, feedJson = feeds;
    int calls = 0;
    OrgReader reader() {
        return [this](OrgDocument d, std::string& body) {
            ++calls;
            CHECK(d == OrgDocument::channels || d == OrgDocument::feeds);
            body = d == OrgDocument::channels ? channelJson : feedJson;
            return R::published;
        };
    }
};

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

void lifecycle() {
    Source source;
    auto now = std::chrono::steady_clock::now();
    CatalogSuggestions catalog(source.reader(), {}, [&] { return now; });
    const std::vector<CatalogMatchInput> zdf{{"ZDF", "ZDF.de", "DE", ""}};
    CHECK(!catalog.suggest(zdf) && source.calls == 0);  // nothing without a refresh
    source.channelJson = "<html>";
    catalog.refreshIfStale({});
    CHECK(!catalog.suggest(zdf) && source.calls == 1);
    catalog.refreshIfStale({});
    CHECK(source.calls == 1);  // no retry within an hour
    now += std::chrono::hours(2);
    source.channelJson = channels;
    catalog.refreshIfStale({});
    const auto good = catalog.suggest(zdf);
    CHECK(good && good->at(0).find("\"match\":\"strong\"") != std::string::npos);
    const int loaded = source.calls;
    for (int i = 0; i < 3; ++i) catalog.refreshIfStale({});
    CHECK(source.calls == loaded);  // fresh for 24 h
    now += std::chrono::hours(25);
    source.channelJson = "[{}]";
    catalog.refreshIfStale({});
    CHECK(source.calls > loaded && catalog.suggest(zdf) == good);  // last good kept
    now += std::chrono::hours(2);
    source.channelJson = channels;
    catalog.refreshIfStale({});
    CHECK(catalog.suggest(zdf) == good);  // repeated refresh is stable
    CHECK(!makeIptvCatalogSuggestions("", ""));
    CHECK(!makeIptvCatalogSuggestions("http://catalog.invalid", ""));
    CHECK(!makeIptvCatalogSuggestions("https://", ""));
    CHECK(makeIptvCatalogSuggestions("https://catalog.invalid/api", "de, gb"));
}

// Real source owner, repository and browse projection around the catalog.
void composition() {
    auto root = (std::filesystem::temp_directory_path() / "iptv-match-XXXXXX").string();
    CHECK(mkdtemp(root.data()));
    const auto privateDir = root + "/private";
    CHECK(mkdir(privateDir.c_str(), 0700) == 0);
    Database db;
    CHECK(db.open(root + "/fixture.db"));
    IptvCatalogRepository repository(db);
    M3uSourceRuntime owner(repository, privateDir);
    CHECK(owner.initialize());
    const auto created = owner.create("a", "List", "m3u-file",
        "#EXTM3U\n#EXTINF:-1 tvg-type=\"live\" tvg-id=\"ZDF.de\" tvg-country=\"DE\",ZDF HD\nhttps://example.invalid/a.ts?token=x\n"
        "#EXTINF:-1 tvg-id=\"private-hint\" tvg-country=\"DE\",News One\nhttps://example.invalid/b.ts\n");
    CHECK(created && owner.refresh(*created).state == PersistentRefreshState::published);
    const auto source = *repository.read("a", created->sourceId);
    BrowseRequest request;
    const auto uri = "/api/v1/addons/iptv/channels?backendId=a&sourceId=" + source.sourceId +
        "&generation=" + source.activeGeneration;
    CHECK(parseBrowseRequest(uri, request) && !request.matches);
    const auto plain = browseApi(request, true, &repository);
    CHECK(plain.body.find("catalog") == std::string::npos);
    CHECK(!parseBrowseRequest(uri + "&matches=0", request));
    CHECK(parseBrowseRequest(uri + "&matches=1", request) && request.matches);
    const CatalogSuggest suggest = [&](const SourceMetadata& s, const std::vector<CatalogRow>& rows) {
        return owner.suggest(s, rows);
    };
    const auto body = [&](const CatalogSuggest& with) {
        return browseApi(request, true, &repository, nullptr, {}, with).body;
    };
    CHECK(body({}).find("\"catalogState\":\"disabled\"") != std::string::npos);
    Source upstream;
    auto catalog = std::make_shared<CatalogSuggestions>(upstream.reader(), std::set<std::string>{});
    owner.setCatalog(catalog);
    CHECK(body(suggest).find("\"catalogState\":\"unavailable\"") != std::string::npos);
    catalog->refreshIfStale({});
    const auto ready = body(suggest);
    CHECK(ready.find("\"catalogState\":\"ready\"") != std::string::npos);
    CHECK(ready.find("\"match\":\"strong\"") != std::string::npos);
    CHECK(ready.find("\"match\":\"ambiguous\"") != std::string::npos);
    CHECK(ready.find("private-hint") == std::string::npos);
    CHECK(ready.find("example.invalid") == std::string::npos);
    CHECK(body(suggest) == ready);

    // Existing manual guide mapping of a verified channel.
    const std::string mapping = "6|0|I-1-10001-1=DasErste.de";
    auto rows = *repository.page(source, {});
    // The binding table as the native import owner creates it.
    CHECK(db.execute("CREATE TABLE iptv_native_binding(backend TEXT,source TEXT,entry TEXT,"
        "revision INTEGER,tid INTEGER,verified INTEGER)"));
    CHECK(db.execute("INSERT INTO iptv_native_binding VALUES('a','" + source.sourceId + "','" +
        rows[0].entryId + "'," + std::to_string(source.revision) + ",10001,1)"));
    CHECK(repository.saveGuide(source, 0, mapping));
    rows = *repository.page(source, {}, -1, 50, {}, true);
    CHECK(rows[0].verifiedTid == 10001);
    const auto manual = owner.suggest(source, rows);
    CHECK(manual && manual->at(0).find("\"match\":\"manual\"") != std::string::npos);
    CHECK(manual->at(0).find("DasErste.de") != std::string::npos);
    CHECK(repository.selection(source)->guide == mapping);
    // A playlist refresh leaves both the mapping and the entry identity.
    CHECK(owner.refresh(source).state == PersistentRefreshState::published);
    const auto next = *repository.read("a", source.sourceId);
    CHECK(repository.selection(next)->guide == mapping);
    CHECK(repository.page(next, {})->at(0).entryId == rows[0].entryId);
    db.close();
    std::filesystem::remove_all(root);
}
}  // namespace

int main() {
    matching();
    lifecycle();
    composition();
    std::cout << "IPTV catalog matching: PASS\n";
}
