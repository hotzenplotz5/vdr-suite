#include "M3uHttpSource.h"

#include <cassert>
#include <chrono>
#include <iostream>
#include <sstream>
#include <thread>

using namespace vdrsuite::iptv;

int main(int argc, char** argv) {
    assert(argc == 2);
    const std::string base = argv[1];
    M3uSourceCatalog source;
    std::istringstream file("#EXTM3U\n#EXTINF:-1,Local\nhttp://example.test/local\n");
    assert(refreshM3uStream(source, source.beginRefresh(), file) == M3uRefreshResult::published);
    assert(source.browse().page(0).at(0).name == "Local");
    const auto refresh = [&](const std::string& path, const M3uLimits& limits = {}) {
        return refreshM3uHttp(source, source.beginRefresh(), base + path, limits);
    };
    const auto valid = refresh("/redirect");
    assert(valid.catalog == M3uRefreshResult::published && valid.httpStatus == 200);
    const auto good = source.snapshot();
    assert(good && good->entries.size() == 1);
    const auto view = source.browse("news");
    assert(view.total() == 1 && source.resolve(view, 0)->url == "http://example.test/stream?token=fixture");
    const auto error = refresh("/error");
    assert(error.catalog == M3uRefreshResult::readError && error.httpStatus == 403);
    assert(refresh("/partial").catalog == M3uRefreshResult::readError);
    assert(refresh("/truncated").catalog == M3uRefreshResult::readError);
    assert(refresh("/compressed", M3uLimits{100, 100, 10}).catalog == M3uRefreshResult::limitExceeded);
    assert(refresh("/hls").catalog == M3uRefreshResult::mediaManifest);
    assert(refresh("/empty").catalog == M3uRefreshResult::emptyCatalog);
    assert(refresh("/bad-redirect").catalog == M3uRefreshResult::readError);
    assert(source.snapshot() == good);
    const auto slow = source.beginRefresh();
    std::thread cancel([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        source.cancelRefresh();
    });
    const auto cancelled = refreshM3uHttp(source, slow, base + "/slow");
    cancel.join();
    assert(cancelled.catalog == M3uRefreshResult::stale && source.snapshot() == good);
    std::atomic<bool> stopRequested{false};
    const auto external=source.beginRefresh([&]{return stopRequested.load();});
    std::thread stop([&]{
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        stopRequested.store(true);
    });
    const auto stopped=refreshM3uHttp(source,external,base+"/slow");
    stop.join();
    assert(stopped.catalog==M3uRefreshResult::cancelled&&source.snapshot()==good);
    const auto old = source.beginRefresh();
    const auto next = source.beginRefresh();
    assert(refreshM3uHttp(source, old, base + "/never").catalog == M3uRefreshResult::stale);
    std::istringstream replacement("#EXTM3U\n#EXTINF:-1,Replacement\nhttp://example.test/new\n");
    assert(refreshM3uStream(source, next, replacement) == M3uRefreshResult::published);
    assert(!source.resolve(view, 0));
    std::cout << "IPTV M3U HTTP/file refresh: PASS\n";
}
