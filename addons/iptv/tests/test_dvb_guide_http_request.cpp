// SPDX-License-Identifier: GPL-3.0-or-later
#include "DvbGuideHttpRequest.h"
#include <cassert>
#include <iostream>

using namespace vdrsuite::iptv;
int main() {
    const std::string source(32,'a'),approval(64,'b');
    const std::string mapping="{}",xmltv("x\0y",3);
    const auto envelope=[&](const std::string& digest,const std::string& target="epgd",const std::string& owner="") {
        return "{\"backendId\":\"local\",\"sourceId\":\""+source+"\",\"target\":\""+target+
            "\",\"profileId\":\"\",\"approval\":\""+digest+"\",\"mappingBytes\":2,\"xmltvBytes\":3,\"ownerBytes\":"+
            std::to_string(owner.size())+"}\n"+mapping+xmltv+owner;
    };
    DvbGuideHttpRequest q;
    assert(parseDvbGuideHttpRequest(envelope(""),false,q));
    assert(q.inputs.source==source&&q.inputs.mapping==mapping&&q.inputs.xmltv==xmltv&&
        q.inputs.actor.empty()&&q.inputs.generation==0&&!q.inputs.ownerExport);
    assert(parseDvbGuideHttpRequest(envelope(approval),true,q)&&q.approval==approval);
    assert(!parseDvbGuideHttpRequest(envelope(""),true,q));
    assert(!parseDvbGuideHttpRequest(envelope(approval),false,q));
    assert(!parseDvbGuideHttpRequest(envelope("", "epgd","owner"),false,q));
    assert(parseDvbGuideHttpRequest(envelope("","extepg","owner"),false,q)&&q.inputs.ownerExport=="owner");
    assert(!parseDvbGuideHttpRequest(envelope("")+"x",false,q));
    auto forged=envelope("");
    forged.insert(forged.find("mappingBytes")-1,"\"generation\":2,");
    assert(!parseDvbGuideHttpRequest(forged,false,q));
    assert(!parseDvbGuideHttpRequest(std::string(2049,'x')+"\n",false,q));
    PublicChannelCollectionResult page;
    page.status=PublicChannelCollectionStatus::ok;
    page.sources.push_back({"local","ok",""});
    PublicChannelCollectionItem channel;
    channel.backendId="local";channel.channelId="C-1-2-3";channel.name="private";
    page.channels.push_back(channel);
    const auto inventory=dvbGuideInventory("local",page);
    assert(inventory&&inventory->find("C-1-2-3")!=inventory->npos&&inventory->find("private")==inventory->npos);
    page.hasMore=true;assert(!dvbGuideInventory("local",page));page.hasMore=false;
    page.channels.push_back(channel);assert(!dvbGuideInventory("local",page));
    page.channels.pop_back();page.channels[0].backendId="other";assert(!dvbGuideInventory("local",page));
    page.channels[0]=channel;page.sources[0].state="unavailable";assert(!dvbGuideInventory("local",page));
    std::cout<<"DVB HTTP request and native inventory: PASS\n";
}
