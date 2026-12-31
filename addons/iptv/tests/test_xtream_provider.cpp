// SPDX-License-Identifier: GPL-3.0-or-later
#include "XtreamProvider.h"
#include <cassert>

int main(int argc, char** argv) {
    using namespace vdrsuite::iptv;
    using State = XtreamAccount::State;
    assert(argc==2);
    const std::string base=argv[1];
    const auto exportUrl=base+"/nested/get.php?username=user&password=pass&type=m3u_plus&output=ts";
    VodItem movie;movie.providerId=7;movie.container="mp4";
    assert(xtreamVodLocator(exportUrl,"movie",movie)==base+"/nested/movie/user/pass/7.mp4");
    assert(xtreamVodLocator(exportUrl,"episode",movie)==base+"/nested/series/user/pass/7.mp4");
    assert(!xtreamVodLocator(exportUrl,"series",movie));
    assert(!xtreamVodLocator(base+"/get.php?username=%2e%2e&password=p&type=m3u_plus&output=ts","movie",movie));
    assert(!xtreamVodLocator(base+"/get.php?username=a/b&password=p&type=m3u_plus&output=ts","movie",movie));
    assert(xtreamVodLocator(base+"/get.php?username=a%2Bb&password=x%26y&type=m3u_plus&output=ts","movie",movie)
        ==base+"/movie/a%2Bb/x%26y/7.mp4");
    assert(!xtreamVodLocator(base+"/get.php?username=a%2Fb&password=p&type=m3u_plus&output=ts","movie",movie));
    assert(!xtreamVodLocator(base+"/get.php?username=a%252Fb&password=p&type=m3u_plus&output=ts","movie",movie));
    assert(!xtreamVodLocator(base+"/get.php?username=a%GG&password=p&type=m3u_plus&output=ts","movie",movie));
    for(const auto container: {"", "../mp4", "mp4?token=x", "unknown"}) {
        movie.container=container;
        assert(!xtreamVodLocator(exportUrl,"movie",movie));
    }
    movie.container="mp4";movie.providerId=0;
    assert(!xtreamVodLocator(exportUrl,"movie",movie));

    const auto read=[&](const std::string& path) {
        return inspectXtream(base+"/"+path+"/get.php?username=a%2Bb&password=x%26y&type=m3u_plus&output=ts");
    };
    assert(!inspectXtream(base+"/plain.m3u"));
    const auto ok=read("active");
    assert(ok && ok->state==State::Active && ok->expiresAt==1800000000);
    assert(ok->activeConnections==1 && ok->maxConnections==2 && ok->ts && ok->hls);
    assert(ok->liveCategories && ok->liveCategories->size()==2);
    assert(ok->liveCategories->front().id==7 && ok->liveCategories->back().name=="Küche");
    const auto denied=read("denied");
    assert(denied && denied->state==State::Denied && !denied->liveCategories);
    const auto expired=read("expired");
    assert(expired && expired->state==State::Expired && !expired->expiresAt);
    const auto duplicate=read("duplicate");
    assert(duplicate && duplicate->state==State::Active && !duplicate->liveCategories);
    for (auto path: {"redirect","oversize","invalid","overflow","unauthorized"})
        assert(!read(path));
}
