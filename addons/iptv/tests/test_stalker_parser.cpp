// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic fixtures only: no portal, credentials or network.
#include "StalkerProvider.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>

using namespace vdrsuite::iptv;
using Status = StalkerParseStatus;

namespace {
std::string fixture(const std::string& directory, const char* name) {
    std::ifstream in(directory+"/"+name);
    assert(in);
    return {std::istreambuf_iterator<char>(in),{}};
}
std::string channels(const std::string& rows) { return "{\"js\":{\"data\":["+rows+"]}}"; }
const std::string one = "{\"id\":\"1\",\"name\":\"A\",\"cmd\":\"c\"}";
const std::string two = "{\"id\":\"2\",\"name\":\"B\",\"cmd\":\"c\"}";
void rejected(const std::string& body, Status status, const M3uLimits& limits = {}) {
    const auto result = parseStalkerChannels(body,{},limits);
    assert(result.status == status);
    assert(result.catalog.entries.empty() && !result.totalItems && !result.pageSize);
    assert(result.catalog.limitExceeded == (status == Status::LimitExceeded));
}
}

int main(int argc, char** argv) {
    assert(argc == 2);
    const std::string directory = argv[1];

    const auto genres = parseStalkerGenres(fixture(directory,"genres.json"));
    assert(genres.status == Status::Ok && genres.genres.size() == 3);
    assert(genres.genres[0].id == "1" && genres.genres[0].title == "News" && !genres.genres[0].censored);
    assert(genres.genres[1].id == "2" && genres.genres[1].title == "Sport \xf0\x9f\x8f\x86");
    assert(genres.genres[2].censored);

    const auto all = parseStalkerChannels(fixture(directory,"all_channels.json"),genres.genres);
    assert(all.status == Status::Ok && all.totalItems == 4u && all.pageSize == 4u);
    assert(all.catalog.entries.size() == 3 && all.catalog.incomplete == 1);
    const auto& news = all.catalog.entries[0];
    assert(news.group == "News" && news.url == "ffmpeg http://localhost/ch/101_");
    assert((news.attributes == Attributes{{"media","false"},{"stalker-id","101"},
        {"tvg-id","news.example"},{"tvg-chno","1"},{"tvg-logo","https://images.invalid/101.png"},
        {"stalker-tmp-link","1"},{"stalker-load-balancing","0"}}));
    const auto& sport = all.catalog.entries[1];
    assert(sport.name == "Sport \xc3\xa4 \xf0\x9f\x98\x80" && sport.group == "Sport \xf0\x9f\x8f\x86");
    assert(sport.url == "ffmpeg http://media.invalid/102.ts");
    assert(sport.attributes.at("stalker-id") == "102" && sport.attributes.at("stalker-tmp-link") == "0");
    assert(sport.attributes.at("stalker-load-balancing") == "0");
    assert(!sport.attributes.count("tvg-logo") && !sport.attributes.count("tvg-id"));
    const auto& unknown = all.catalog.entries[2];
    assert(unknown.group.empty() && !unknown.attributes.count("tvg-chno"));
    assert(!unknown.attributes.count("stalker-tmp-link") && !unknown.attributes.count("stalker-load-balancing"));


    // Real portals can wrap their genres in js.data.
    const auto wrapped = parseStalkerGenres(R"({"js":{"data":[{"id":1,"title":"News"}]}})");
    assert(wrapped.status == Status::Ok && wrapped.genres.size() == 1 && wrapped.genres[0].id == "1");
    assert(parseStalkerGenres(R"({"js":{"data":[],"error":"denied"}})").status == Status::PortalError);
    // Exact 64-bit IDs, no numeric rounding or invented command strings.
    const auto wide = parseStalkerChannels(channels(
        R"({"id":9007199254740992,"name":"A","cmd":"c"},{"id":9007199254740993,"name":"B","cmd":"d"})"),{});
    assert(wide.status == Status::Ok && wide.catalog.entries.size() == 2);
    assert(wide.catalog.entries[0].attributes.at("stalker-id") == "9007199254740992");
    assert(wide.catalog.entries[1].attributes.at("stalker-id") == "9007199254740993");
    const auto invalid = parseStalkerChannels(channels(
        R"({"id":"1","name":"A","cmd":42},{"id":"2","name":42,"cmd":"c"})"),{});
    assert(invalid.status == Status::Ok && invalid.catalog.entries.empty() && invalid.catalog.incomplete == 2);
    rejected(channels(R"({"id":"1","name":"A","cmd":""})"+std::string(",")+one),Status::Malformed);
    rejected(channels(R"({"id":1.5,"name":"A","cmd":"c"})"),Status::Malformed);
    assert(parseStalkerGenres(R"({"js":[{"id":"1","title":""},{"id":"1","title":"A"}]})").status == Status::Malformed);

    // A bare array payload and an empty page are valid replies.
    assert(parseStalkerChannels("{\"js\":["+one+"]}",{}).catalog.entries.size() == 1);
    assert(parseStalkerChannels(channels(""),{}).status == Status::Ok);
    // An escaped backslash before "u" is literal text, not a surrogate pair.
    assert(parseStalkerChannels(channels(
        "{\"id\":\"1\",\"name\":\"\\\\ud83d\\\\ude00\",\"cmd\":\"c\"}"),{})
        .catalog.entries.at(0).name == "\\ud83d\\ude00");

    rejected(fixture(directory,"portal_error.json"),Status::PortalError);
    assert(parseStalkerGenres(fixture(directory,"portal_error.json")).status == Status::PortalError);
    for (const auto& body : {std::string{}, std::string("Authorization failed."),
            std::string("{\"js\":false}"), std::string("{\"js\":{}}"), std::string("{}"),
            std::string("{\"js\":[]}x"), channels(one+","+one), channels(one+","),
            channels("{\"id\":\"1\",\"id\":\"2\",\"name\":\"A\",\"cmd\":\"c\"}"),
            channels("{\"id\":\"1\",\"name\":\"\\ud83d\",\"cmd\":\"c\"}")}) {
        rejected(body,Status::Malformed);
        assert(parseStalkerGenres(body).status != Status::Ok || body == "{\"js\":[]}x");
    }
    assert(parseStalkerChannels(channels(
        "{\"id\":\"1\",\"name\":\"A\\nB\",\"cmd\":\"c\"}"),{}).catalog.incomplete == 1);

    M3uLimits limits;
    limits.maxEntries = 1;
    rejected(channels(one+","+two),Status::LimitExceeded,limits);
    assert(parseStalkerGenres(fixture(directory,"genres.json"),limits).status == Status::LimitExceeded);
    limits = {};
    limits.maxBytes = 8;
    rejected(channels(one),Status::LimitExceeded,limits);
    limits = {};
    limits.maxLineBytes = 8;
    rejected(channels(one),Status::LimitExceeded,limits);
    assert(parseStalkerGenres(fixture(directory,"genres.json"),limits).status == Status::LimitExceeded);

    int checks = 0;
    const auto stop = [&] { return ++checks > 2; };
    const auto cancelled = parseStalkerChannels(channels(one+","+two),{},{},stop);
    assert(cancelled.status == Status::Cancelled && cancelled.catalog.cancelled);
    assert(cancelled.catalog.entries.empty());
    assert(parseStalkerGenres(fixture(directory,"genres.json"),{},[] { return true; }).status == Status::Cancelled);

    std::cout << "stalker parser tests passed\n";
}
