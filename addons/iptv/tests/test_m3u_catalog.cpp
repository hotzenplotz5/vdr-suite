#include "M3uCatalog.h"
#include <cassert>
#include <sstream>
#include <iostream>
using vdrsuite::iptv::parseM3u;
int main() {
    std::istringstream input("\xef\xbb\xbf#EXTM3U url-tvg=\"https://example.test/guide.xml\"\r\n"
        "#EXTINF:-1 tvg-id=\"news\" group-title='News, HD' catchup=shift,News, Live\r\n"
        "#EXTVLCOPT:http-user-agent=Test Agent\r\nhttps://example.test/live?token=one\r\n"
        "#EXTINF:-1 tvg-name=\"Film\",\n#EXTGRP:Movies\nhttps://example.test/movie/a.mp4\n"
        "#EXTINF:-1,Missing\n#EXTINF:-1,Duplicate\nhttps://example.test/b\n"
        "#EXTINF:-1,Duplicate\nhttps://example.test/c\n#EXTINF:-1,Trailing\n");
    const auto c = parseM3u(input);
    assert(c.header && !c.hls && !c.readError && c.incomplete == 2 && c.entries.size() == 4);
    assert(c.defaults.at("url-tvg") == "https://example.test/guide.xml");
    assert(c.entries[0].name == "News, Live" && c.entries[0].group == "News, HD");
    assert(c.entries[0].attributes.at("tvg-id") == "news" && c.entries[0].attributes.at("catchup") == "shift");
    assert(c.entries[0].attributes.at("vlc:http-user-agent") == "Test Agent");
    assert(c.entries[0].url == "https://example.test/live?token=one");
    assert(c.entries[1].name == "Film" && c.entries[1].group == "Movies");
    assert(c.entries[2].name == c.entries[3].name && c.entries[2].url != c.entries[3].url);
    std::istringstream properties("#EXTM3U\n#EXTINF:-1 radio=\"true\",Radio\n"
        "#KODIPROP:mimetype=audio/aac\n#KODIPROP:inputstream=inputstream.ffmpeg\n"
        "#KODIPROP:custom=value=with=equals\n#KODIPROP: =ignored\n"
        "#EXTVLCOPT:http-referrer=https://example.test/a?x=y\nhttps://example.test/radio\n"
        "#EXTINF:-1 media=\"true\",Film\nhttps://example.test/movie/a.mp4\n"
        "#EXTINF:-1,Incomplete\n#KODIPROP:mimetype=video/mp2t\n"
        "#EXTINF:-1,Live\nhttps://example.test/live\n");
    const auto props = parseM3u(properties);
    assert(props.entries.size() == 3 && props.incomplete == 1);
    assert(props.entries[0].attributes.at("radio") == "true");
    assert(props.entries[0].attributes.at("kodi:mimetype") == "audio/aac");
    assert(props.entries[0].attributes.at("kodi:inputstream") == "inputstream.ffmpeg");
    assert(props.entries[0].attributes.at("kodi:custom") == "value=with=equals");
    assert(props.entries[0].attributes.count("kodi:") == 0);
    assert(props.entries[0].attributes.at("vlc:http-referrer") == "https://example.test/a?x=y");
    assert(props.entries[1].attributes.at("media") == "true");
    assert(props.entries[1].attributes.count("kodi:mimetype") == 0);
    assert(props.entries[2].attributes.count("kodi:mimetype") == 0);
    std::istringstream hls("#EXTM3U\n#EXT-X-TARGETDURATION:5\n#EXTINF:5,Segment\npart.ts\n");
    const auto h = parseM3u(hls);
    assert(h.hls && h.entries.empty());
    std::istringstream html("<html>error</html>");
    const auto invalid = parseM3u(html);
    assert(!invalid.header && invalid.entries.empty());
    std::istringstream bad; bad.setstate(std::ios::badbit);
    assert(parseM3u(bad).readError);
    const std::string one = "#EXTM3U\n#EXTINF:-1,One\nhttps://example.test/one";
    const std::string two = one + "\n#EXTINF:-1,Two\nhttps://example.test/two\n";
    using vdrsuite::iptv::M3uLimits;
    std::istringstream exact(one);
    const auto exactCatalog = parseM3u(exact, M3uLimits{one.size(), 24, 1});
    assert(!exactCatalog.limitExceeded && !exactCatalog.readError && exactCatalog.entries.size() == 1);
    std::istringstream total(two);
    const auto totalCatalog = parseM3u(total, M3uLimits{one.size(), 100, 10});
    assert(totalCatalog.limitExceeded && totalCatalog.entries.empty() && totalCatalog.defaults.empty());
    std::istringstream longLine(one + "\n" + std::string(1000, 'x'));
    const auto lineCatalog = parseM3u(longLine, M3uLimits{2000, 24, 10});
    assert(lineCatalog.limitExceeded && lineCatalog.entries.empty());
    std::istringstream entries(two);
    const auto entryCatalog = parseM3u(entries, M3uLimits{2000, 100, 1});
    assert(entryCatalog.limitExceeded && entryCatalog.entries.empty());
    std::istringstream empty("");
    assert(!parseM3u(empty, M3uLimits{0, 0, 0}).limitExceeded);
    std::istringstream zero(one);
    assert(parseM3u(zero, M3uLimits{0, 100, 1}).limitExceeded);
    std::istringstream cancelled(two);
    int checks = 0;
    const auto cancelledCatalog = parseM3u(cancelled, {}, [&] { return ++checks == 6; });
    assert(cancelledCatalog.cancelled && cancelledCatalog.entries.empty() && cancelledCatalog.defaults.empty());
    std::istringstream oldInput("#EXTM3U\n#EXTINF:-1 tvg-id=\"a\",News\nhttps://example.test/a?token=old\n"
        "#EXTINF:-1 tvg-id=\"b\",News\nhttps://example.test/b\n"
        "#EXTINF:-1 tvg-id=\"b\",News HD\nhttps://example.test/hd\n"
        "#EXTINF:-1,Missing ID\nhttps://example.test/missing\n");
    std::istringstream newInput("#EXTM3U\n#EXTINF:-1 tvg-id=\"b\",News\nhttps://example.test/b?token=new\n"
        "#EXTINF:-1 tvg-id=\"a\",Renamed\nhttps://example.test/a?token=new\n"
        "#EXTINF:-1,Missing ID\nhttps://example.test/missing\n"
        "#EXTINF:-1 tvg-id=\"c\",New\nhttps://example.test/c\n"
        "#EXTINF:-1 tvg-id=\"c\",New HD\nhttps://example.test/chd\n");
    const auto old = parseM3u(oldInput);
    const auto next = parseM3u(newInput);
    using vdrsuite::iptv::M3uMatchState;
    using vdrsuite::iptv::matchM3uIdentityHints;
    const auto matches = matchM3uIdentityHints("source-a", old, "source-a", next);
    assert(matches.size() == 5);
    assert(matches[0].state == M3uMatchState::ambiguous && !matches[0].previousIndex);
    assert(matches[1].state == M3uMatchState::candidate && matches[1].previousIndex == 0);
    assert(matches[2].state == M3uMatchState::noHint && !matches[2].previousIndex);
    assert(matches[3].state == M3uMatchState::ambiguous && matches[4].state == M3uMatchState::ambiguous);
    const auto different = matchM3uIdentityHints("source-a", old, "source-b", next);
    assert(different[1].state == M3uMatchState::unmatched && !different[1].previousIndex);
    std::cout << "IPTV M3U catalog parser: PASS\n";
}
