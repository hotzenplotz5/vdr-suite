// SPDX-License-Identifier: GPL-3.0-or-later
#include "XtreamProvider.h"
#include <cassert>

int main(int argc, char** argv) {
    using namespace vdrsuite::iptv;
    using State = XtreamAccount::State;
    assert(argc==2);
    const std::string base=argv[1];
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
