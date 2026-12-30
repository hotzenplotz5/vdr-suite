// SPDX-License-Identifier: GPL-3.0-or-later
#include "XtreamProvider.h"
#include <cassert>
#include <iostream>
#include <sstream>

using namespace vdrsuite::iptv;

int main(int argc, char** argv) {
    const std::string source(32, 'a');
    {
        const auto t = normalizeVodTitle("  |DE|  Der   Film (2019) 4K ");
        assert(t.title == "Der Film" && t.year == 2019 && t.language == "de" && t.quality == "4k");
        assert(normalizeVodTitle("1917").title == "1917");
        assert(normalizeVodTitle("Blade Runner 2049").title == "Blade Runner 2049");
        assert(normalizeVodTitle("IT").title == "IT");
    }
    const auto parse = [](const std::string& text) {
        std::istringstream in("#EXTM3U\n" + text);
        return parseM3u(in);
    };
    const auto row = [](const std::string& type, const std::string& name, const std::string& url) {
        return "#EXTINF:-1 tvg-type=\"" + type + "\" group-title=\"G\"," + name + "\n" + url + "\n";
    };
    const auto movie = row("movie", "Alpha (2001)", "http://h/movie/u/SECRET/11.mp4?t=SECRET");
    const auto e1 = row("series", "Show S01E02 Two", "http://h/a/two.mkv");
    const auto e2 = row("series", "Show 1x01", "http://h/a/one.mkv");
    const auto e3 = row("series", "Show S02 E01", "http://h/a/three.mkv");
    const auto live = row("live", "News S01E01", "http://h/news");
    const auto first = vodFromM3u(source, parse(movie + e1 + e2 + e3 + live +
        row("series", "No Marker", "http://h/x.mkv")));
    assert(first.movies.size() == 1 && first.series.size() == 1 && first.episodes.size() == 3);
    assert(first.skipped == 1);
    assert(first.movies[0].id == "vod_" + source + "_m_p11" && first.movies[0].year == 2001);
    const auto& show = first.series[0];
    assert(show.title == "Show");
    assert((vodSeasons(first, show.id) == std::vector<int>{1, 2}));
    const auto episodes = pageVodEpisodes(first, show.id, 1, {});
    assert(episodes.total == 2 && episodes.items[0].episode == 1 && episodes.items[1].title == "Two");
    // Reorder plus changed credentials and host keep every ID.
    const auto again = vodFromM3u(source, parse(e3 + e2 + e1 +
        row("movie", "Alpha (2001)", "http://other/movie/u2/NEW/11.mp4")));
    assert(again.movies[0].id == first.movies[0].id && again.series[0].id == show.id);
    assert(pageVodEpisodes(again, show.id, 1, {}).items[0].id == episodes.items[0].id);
    assert(vodFromM3u(std::string(32, 'b'), parse(movie)).movies[0].id != first.movies[0].id);
    for (const auto& id : {first.movies[0].id, show.id, episodes.items[0].id})
        assert(id.find("SECRET") == std::string::npos);
    // Same title, different file: two entries. Exact repeat: one.
    const auto a = row("movie", "Twin", "http://h/f/a.mp4"), b = row("movie", "Twin", "http://h/f/b.mp4");
    const auto twins = vodFromM3u(source, parse(a + b + a));
    assert(twins.movies.size() == 2 && twins.movies[0].id != twins.movies[1].id && twins.skipped == 1);

    assert(vodFromM3u(source, parse(a)).movies[0].id == twins.movies[0].id);
    assert(vodFromM3u(source, parse(b)).movies[0].id == twins.movies[1].id);

    VodCatalog many;
    for (int i = 0; i < 250; ++i) {
        VodItem item;
        item.id = std::to_string(1000 + i);
        item.title = "Film " + item.id;
        item.category = i % 2 ? "Odd" : "Even";
        many.movies.push_back(item);
    }
    VodQuery q;
    q.limit = 1000;
    auto page = pageVodMovies(many, q);
    assert(page.items.size() == 100 && page.total == 250 && page.nextOffset == 100u);
    q.offset = 200;
    page = pageVodMovies(many, q);
    assert(page.items.size() == 50 && !page.nextOffset);
    q.offset = 999;
    assert(pageVodMovies(many, q).items.empty());
    q = {"fILM 100", "Even", 0, 50};
    assert(pageVodMovies(many, q).total == 5);
    q.limit = 0;
    assert(pageVodMovies(many, q).items.empty() && !pageVodMovies(many, q).nextOffset);

    assert(foldSearch("ÄÖÜ ẞ ŠŁ ΟΔΟΣ ЁЖ") == "äöü ß šł οδοσ ёж");
    assert(foldSearch("straße ×÷") == "straße ×÷");
    assert(foldSearch("\xc3") == "\xc3" && foldSearch("\xff A") == "\xff a");
    VodCatalog unicode;
    VodItem umlaut;
    umlaut.title = "Über den Wölken";
    unicode.movies.push_back(umlaut);
    assert(pageVodMovies(unicode, {"üBER DEN WÖ", "", 0, 50}).total == 1);

    assert(argc == 2);
    XtreamAccount account;
    account.state = XtreamAccount::State::Active;
    const auto url = [&](const char* name) {
        return std::string(argv[1]) + "/" + name +
            "/get.php?username=user&password=SECRET&type=m3u_plus&output=ts";
    };
    const auto vod = fetchXtreamVod(url("ok"), source, account);
    assert(vod && vod->movies.size() == 1 && vod->series.size() == 1 && vod->skipped == 1);
    const auto& m = vod->movies[0];
    assert(m.id == "vod_" + source + "_m_p5" && m.title == "Film" && m.year == 2020);
    assert(m.category == "Kino" && m.rating == 75 && m.container == "mkv" && m.plot == "Text");
    assert(vod->series[0].id == "vod_" + source + "_s_p9" && vod->series[0].year == 2011);
    for (const char* shape : {"ok", "arrays"}) {
        const auto rows = fetchXtreamEpisodes(url(shape), source, account, 9);
        assert(rows && rows->size() == 2);
        assert((*rows)[0].seriesId == vod->series[0].id && (*rows)[0].season == 1);
        assert((*rows)[0].id == "vod_" + source + "_e_p101" && (*rows)[1].season == 2);
    }
    assert(!fetchXtreamVod(url("duplicate"), source, account));
    assert(!fetchXtreamVod(url("broken"), source, account));
    assert(!fetchXtreamEpisodes(url("duplicate"), source, account, 9));
    assert(!fetchXtreamEpisodes(url("broken"), source, account, 9));
    assert(!fetchXtreamVod(url("ok"), source, account, {}, [] { return true; }));
    assert(!fetchXtreamVod(url("ok"), "bad", account));
    assert(!fetchXtreamVod(url("ok"), source, XtreamAccount{}));
    std::cout << "IPTV VOD catalog: PASS\n";
}
