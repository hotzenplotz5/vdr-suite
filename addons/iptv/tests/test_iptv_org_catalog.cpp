// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic fixtures only, no network. With arguments: <directory> [country]
// measures a local set of documents (two refreshes, the first one retained).
#include "IptvOrgCatalog.h"
#include "CurlExternalArtworkHttpTransport.h"

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sys/resource.h>

using namespace vdrsuite::iptv;
using R = OrgRefreshResult;

#define CHECK(x) do { if (!(x)) { \
    std::cerr << "FAIL line " << __LINE__ << ": " #x "\n"; std::exit(1); } } while (0)

namespace {
using Docs = std::array<std::string, orgDocumentCount>;
OrgReader from(const Docs& docs) {
    return [docs](OrgDocument d, std::string& body) {
        body = docs[static_cast<std::size_t>(d)];
        return R::published;
    };
}
Docs fixture() {
    return {
        // channels: ambiguous names, missing fields, duplicate ID, adult flag
        R"([{"id":"News.de","name":"News One","alt_names":["Nachrichten"],"country":"DE",
              "categories":["news"],"owners":["x"],"future":{"a":[1,-2.5e3,null,true]}},
            {"id":"News.at","name":"News  one","country":"AT"},
            {"id":"Bare.de","name":"Bare","country":"DE","alt_names":null},
            {"id":"Old.de","name":"Old","country":"DE","closed":"2020-01-01","replaced_by":"News.de"},
            {"id":"Twice.de","name":"A","country":"DE"},{"id":"Twice.de","name":"B","country":"DE"},
            {"id":"NoName.de"},{},
            {"id":"X.de","name":"Adult","country":"DE","is_nsfw":true}])",
        R"([{"channel":"News.de","id":"SD","name":"SD","is_main":true,"languages":["deu"]},
            {"channel":"News.de","id":"Nord","name":"Nord","alt_names":["N\u00f6rd"],"broadcast_area":["c/DE"]},
                        {"channel":"Gone.de","id":"SD","name":"SD"},
            {"channel":"Bare.de","id":"Dup","name":"first"},{"channel":"Bare.de","id":"Ok","name":"Ok"},
            {"channel":"Bare.de","id":"Dup","name":"second"}])",
        R"([{"channel":"News.de","feed":null,"in_use":true,"url":"https://example.invalid/a.png","width":10},
            {"channel":"News.de","feed":"Nord","in_use":true,"url":"https://example.invalid/n.png"},
            {"channel":"News.de","feed":"SD","in_use":false,"url":"https://example.invalid/old.png"},
            {"channel":"News.de","in_use":true,"url":"file:///etc/passwd"},
            {"channel":"Bare.de","feed":"Dup","in_use":true,"url":"https://example.invalid/d.png"}])",
        R"([{"channel":"News.de","feed":"SD","title":"a","url":"http://example.invalid/1.m3u8","labels":["Not 24/7"]},
            {"channel":"News.de","feed":"SD","title":"b","url":"http://example.invalid/2.m3u8",
             "referrer":null,"user_agent":"Test"},
            {"channel":null,"title":"unassigned","url":"http://example.invalid/3"},
            {"channel":"News.de","url":"http://example.invalid/4","user_agent":"a\r\nX: y"},
            {"channel":"Bare.de","feed":"Dup","url":"http://example.invalid/5"}])",
        R"([{"channel":"News.de","feed":null,"site":"guide.invalid","site_id":"7","lang":"de",
             "sources":[{"host":"h","url":"u"}]},
            {"channel":"News.de","site":"","site_id":"7"}])"};
}

int measure(const std::string& directory, const char* country) {
    OrgOptions options;
    options.guides = true;
    options.maxDocumentBytes = 64 * 1024 * 1024;
    if (country) options.countries = {country};
    const OrgReader reader = [&](OrgDocument d, std::string& body) {
        std::ifstream in(directory + '/' + orgDocumentNames[static_cast<std::size_t>(d)]);
        // Read into one exactly sized buffer so that the file access itself
        // does not add copies to the measured peak.
        if (!in.seekg(0, std::ios::end)) return R::readError;
        body.resize(static_cast<std::size_t>(in.tellg()));
        if (!in.seekg(0) || !in.read(&body[0], static_cast<std::streamsize>(body.size())))
            return R::readError;
        return R::published;
    };
    OrgCatalog catalog;
    std::shared_ptr<const OrgSnapshot> held;
    for (int run = 1; run <= 2; ++run) {
        const auto begin = std::chrono::steady_clock::now();
        const auto result = catalog.refresh(reader, options);
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - begin).count();
        CHECK(result == R::published);
        rusage usage{};
        getrusage(RUSAGE_SELF, &usage);
        std::cout << "run=" << run << " channels=" << catalog.snapshot()->channels().size()
            << " ms=" << ms << " peakRSS_MB=" << usage.ru_maxrss / 1024 << '\n';
        held = catalog.snapshot();  // a reader pins the previous generation
    }
    return 0;
}

void transportContract() {
    struct Fake final : IExternalArtworkHttpTransport {
        Docs docs = fixture();
        long status = 200;
        bool error = false;
        std::vector<ExternalArtworkHttpRequest> seen;
        ExternalArtworkHttpResponse perform(const ExternalArtworkHttpRequest& q) override {
            seen.push_back(q);
            ExternalArtworkHttpResponse r;
            r.statusCode = status;
            r.etag = "W/\"metadata\"";
            r.lastModified = "Mon, 28 Dec 2026 00:00:00 GMT";
            r.transportError = error;
            r.body = docs[(seen.size() - 1) % 4];
            return r;
        }
    } fake;
    OrgCatalog catalog;
    const auto reader = iptvOrgHttpReader(fake, "https://catalog.invalid/api/");
    CHECK(catalog.refresh(reader) == R::published);
    CHECK(fake.seen.size() == 4);  // guides is opt-in
    CHECK(fake.seen[0].url == "https://catalog.invalid/api/channels.json");
    CHECK(fake.seen[0].bearerToken.empty());
    CHECK(fake.seen[0].maximumResponseBytes == 32U * 1024U * 1024U);
    CHECK(fake.seen[0].totalTimeoutMs <= 30000);
    const auto good = catalog.snapshot();
    for (long status : {302L, 404L, 503L}) {
        fake.status = status;
        CHECK(catalog.refresh(reader) == R::readError);
    }
    fake.status = 200;
    fake.error = true;
    CHECK(catalog.refresh(reader) == R::readError);

    const auto conditional=iptvOrgConditionalHttpReader(fake,"https://catalog.invalid/api");
    std::string body;
    OrgValidators received;
    fake.error=false;fake.status=200;
    CHECK(conditional(OrgDocument::channels,{},body,received)==R::published);
    CHECK(received.etag=="W/\"metadata\""&&!received.lastModified.empty());
    fake.status=304;
    const auto known=received;
    CHECK(conditional(OrgDocument::channels,known,body,received)==R::notModified);
    CHECK(fake.seen.back().ifNoneMatch==known.etag&&fake.seen.back().ifModifiedSince==known.lastModified);
    CHECK(conditional(OrgDocument::channels,{},body,received)==R::readError);
    CHECK(conditional(OrgDocument::channels,{"*","x\r\nInjected: y"},body,received)==R::readError);
    CHECK(fake.seen.back().ifNoneMatch.empty()&&fake.seen.back().ifModifiedSince.empty());

    // The real owner refuses these before any connection is attempted.
    CurlExternalArtworkHttpTransport real({{"catalog.invalid"}, "test"});
    for (const char* url : {"http://catalog.invalid", "https://other.invalid",
                            "https://user@catalog.invalid", "https://catalog.invalid:8443",
                            "file:///tmp"})
        CHECK(catalog.refresh(iptvOrgHttpReader(real, url)) == R::readError);
    CHECK(catalog.snapshot() == good);
}
}  // namespace

int main(int argc, char** argv) {
    if (argc > 1) return measure(argv[1], argc > 2 ? argv[2] : nullptr);

    OrgCatalog catalog;
    CHECK(!catalog.snapshot());
    OrgOptions everything;
    everything.guides = true;
    CHECK(catalog.refresh(from(fixture()), everything) == R::published);
    const auto s = catalog.snapshot();
    CHECK(s->channels().size() == 4);  // duplicate, incomplete and adult dropped
    CHECK(!s->channel("Twice.de") && !s->channel("X.de") && !s->channel("Gone.de"));
    CHECK(s->rejected() == 11);
    const auto* news = s->channel("News.de");
    CHECK(news && news->categories == std::vector<std::string>{"news"});
    CHECK(news->feeds.size() == 2 && news->feeds[1].altNames[0] == "N\xc3\xb6rd");
    CHECK(news->streams.size() == 2 && news->streams[1].userAgent == "Test");
    CHECK(news->guides.size() == 1 && news->guides[0].site == "guide.invalid");
    const auto* bare = s->channel("Bare.de");
    CHECK(bare->altNames.empty());
    // A repeated feed ID keeps neither record nor anything referring to it.
    CHECK(bare->feeds.size() == 1 && bare->feeds[0].id == "Ok");
    CHECK(bare->logos.empty() && bare->streams.empty());
    CHECK(s->xmltv("Bare.de@Dup").ambiguousFeed && !s->xmltv("Bare.de@Dup").feed);
    CHECK(!s->xmltv("Bare.de@Dup").unknownFeed);
    CHECK(!OrgSnapshot::logo(*bare, "Dup"));
    CHECK(s->channel("Old.de")->closed && s->channel("Old.de")->replacedBy == "News.de");

    CHECK(s->named("news one").size() == 2);  // ambiguous stays ambiguous
    CHECK(s->named(" NEWS ONE ", "DE").size() == 1);
    CHECK(s->named("nachrichten").front() == news);
    CHECK(s->named("News").empty() && s->named("").empty());

    CHECK(s->xmltv("News.de").channel == news && !s->xmltv("News.de").feed);
    CHECK(s->xmltv("News.de@Nord").feed->id == "Nord");
    CHECK(s->xmltv("News.de@Typo").unknownFeed && !s->xmltv("News.de@Typo").feed);
    CHECK(!s->xmltv("Nothing.de@SD").channel);

    CHECK(OrgSnapshot::logo(*news, "Nord")->url == "https://example.invalid/n.png");
    CHECK(OrgSnapshot::logo(*news, "SD")->url == "https://example.invalid/a.png");

    // Every failure keeps the last good snapshot.
    for (const char* bad : {"", "{}", "[", "[{]", "[{\"id\":1}]", "[] x", "<html>"}) {
        auto docs = fixture();
        docs[4] = bad;
        CHECK(catalog.refresh(from(docs), everything) == R::invalidDocument);
    }
    // Empty or wholly incomplete sources are failures, for every wanted document.
    for (std::size_t i = 0; i < orgDocumentCount; ++i) {
        auto docs = fixture();
        docs[i] = "[]";
        CHECK(catalog.refresh(from(docs), everything) == R::emptyCatalog);
        docs[i] = R"([{},{"name":"incomplete"}])";
        CHECK(catalog.refresh(from(docs), everything) == R::invalidDocument);
    }
    auto docs = fixture();
    docs[4] = "[{\"x\":" + std::string(10000, '[') + "}]";
    CHECK(catalog.refresh(from(docs), everything) == R::invalidDocument);
    OrgOptions options;
    options.maxRecords = 2;
    CHECK(catalog.refresh(from(fixture()), options) == R::limitExceeded);
    options = {};
    options.maxDocumentBytes = 16;
    CHECK(catalog.refresh(from(fixture()), options) == R::limitExceeded);
    CHECK(catalog.refresh([](OrgDocument, std::string&) -> R { throw 1; }) == R::readError);
    CHECK(catalog.refresh(from(fixture()), {}, [] { return true; }) == R::cancelled);
    CHECK(catalog.refresh([&](OrgDocument d, std::string& body) {
        catalog.cancel();
        return from(fixture())(d, body);
    }) == R::stale);
    CHECK(catalog.snapshot() == s);

    // Country filter and optional documents.
    options = {};
    options.countries = {"AT"};
    options.logos = options.streams = false;
    CHECK(catalog.refresh([&](OrgDocument d, std::string& body) {
        CHECK(d == OrgDocument::channels || d == OrgDocument::feeds);
        return from(fixture())(d, body);
    }, options) == R::published);
    CHECK(catalog.snapshot()->channels().size() == 1);
    CHECK(s->channels().size() == 4);  // readers keep their snapshot

    // A valid selection without any match is published as an empty catalog.
    options = {};
    options.countries = {"FR"};
    options.guides = true;
    CHECK(catalog.refresh(from(fixture()), options) == R::published);
    CHECK(catalog.snapshot() && catalog.snapshot()->channels().empty());
    docs = fixture();
    docs[1] = "[]";
    CHECK(catalog.refresh(from(docs), options) == R::emptyCatalog);

    // Large catalog.
    std::string many = "[";
    for (int i = 0; i < 100000; ++i)
        many += std::string(i ? "," : "") + "{\"id\":\"C" + std::to_string(i) +
            ".de\",\"name\":\"Channel " + std::to_string(i) + "\",\"country\":\"DE\"}";
    many += "]";
    options = {};
    options.logos = options.streams = false;
    CHECK(catalog.refresh(from({many, R"([{"channel":"C1.de","id":"SD"}])", "", "", ""}),
                          options) == R::published);
    CHECK(catalog.snapshot()->channels().size() == 100000);
    CHECK(catalog.snapshot()->channel("C99999.de"));
    CHECK(catalog.snapshot()->named("channel 4242").size() == 1);
    transportContract();
    std::cout << "IPTV optional channel catalog: PASS\n";
}
