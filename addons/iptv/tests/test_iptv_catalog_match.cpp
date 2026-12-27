// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic fixtures only, no network.
#include "IptvBrowseApi.h"
#include "M3uSourceRuntime.h"
#include "IptvSourceMutation.h"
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
 {"channel":"WDR.de","id":"SD","name":"SD"},
 {"channel":"WDR.de","id":"Twin","name":"x"},{"channel":"WDR.de","id":"Twin","name":"y"},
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
        const CatalogSuggest suggest = [&](const SourceMetadata& s, const std::vector<CatalogRow>& rows,
                                           const std::string& query) {
            return owner.suggest(s, rows, query);
        };
        const auto body = [&] { return browseApi(request, true, &repository, nullptr, {}, suggest).body; };
        CHECK(body().find("\"catalogState\":\"disabled\"") != std::string::npos);
        CHECK(!repository.catalogConfig("a").enabled);
        CHECK(repository.saveCatalogConfig("a", 0, true, "DE"));
        CHECK(!repository.saveCatalogConfig("a", 0, false, ""));  // stale version
        CHECK(!repository.saveCatalogConfig("a", 1, true, "de;"));
        CHECK(body().find("\"catalogState\":\"loading\"") != std::string::npos);
        CHECK(owner.catalogStatus("a") ==
            "{\"enabled\":true,\"countries\":\"DE\",\"version\":1,\"state\":\"loading\"}");
        catalog->refreshIfStale({});
        const auto ready = body();
        CHECK(ready.find("\"catalogState\":\"ready\"") != std::string::npos);
        CHECK(ready.find("\"match\":\"strong\"") != std::string::npos);
        CHECK(ready.find("\"match\":\"ambiguous\"") != std::string::npos);
        if (ready.find("catalogResults\":[{") == std::string::npos) std::cerr << ready << "\n";
    CHECK(ready.find("\"catalogResults\":[{\"channelId\":\"WDR.de\"") != std::string::npos);
        CHECK(ready.find("example.invalid") == std::string::npos);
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
    CHECK(repository.saveCatalogConfig("a", 1, false, ""));
    CHECK(owner.suggest(source, *repository.page(source, {})).state == "disabled");

    // Existing manual guide mapping of a verified channel still wins.
    CHECK(repository.saveCatalogConfig("a", 2, true, ""));
    rows = *repository.page(source, {});
    CHECK(db.execute("CREATE TABLE iptv_native_binding(backend TEXT,source TEXT,entry TEXT,"
        "revision INTEGER,tid INTEGER,verified INTEGER)"));
    CHECK(db.execute("INSERT INTO iptv_native_binding VALUES('a','" + sourceId + "','" +
        rows[0].entryId + "'," + std::to_string(source.revision) + ",10001,1)"));
    const std::string guide = "6|0|I-1-10001-1=DasErste.de";
    CHECK(repository.saveGuide(source, 0, guide));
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
    lifecycle();
    requests();
    composition();
    std::cout << "IPTV catalog matching: PASS\n";
}
