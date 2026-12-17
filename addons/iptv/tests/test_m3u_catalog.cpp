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
    std::istringstream hls("#EXTM3U\n#EXT-X-TARGETDURATION:5\n#EXTINF:5,Segment\npart.ts\n");
    const auto h = parseM3u(hls);
    assert(h.hls && h.entries.empty());
    std::istringstream html("<html>error</html>");
    const auto invalid = parseM3u(html);
    assert(!invalid.header && invalid.entries.empty());
    std::istringstream bad; bad.setstate(std::ios::badbit);
    assert(parseM3u(bad).readError);
    std::cout << "IPTV M3U catalog parser: PASS\n";
}
