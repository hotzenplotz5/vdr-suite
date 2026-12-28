#include "IptvSourceMutation.h"
#include <cassert>
#include <iostream>
using namespace vdrsuite::iptv;
int main() {
    const auto body=[](const std::string& backend,const std::string& id,const std::string& rev,
                       const std::string& kind,const std::string& input) {
        return "{\"backendId\":\""+backend+"\",\"sourceId\":\""+id+"\",\"expectedRevision\":"+rev+
            ",\"name\":\"My IPTV\",\"kind\":\""+kind+"\",\"input\":\""+input+"\"}";
    };
    const std::string id(32,'a');
    GuidePublicationRequest publication;
    const auto request=std::string(R"({"backendId":"local","sourceId":")")+id+
        R"(","expectedRevision":1,"generation":")"+id+
        R"(","guideVersion":3,"providerVersion":"configured:1:2:3","digest":")"+std::string(64,'b')+
        R"(","switchBackend":true})";
    assert(parseGuidePublication(request,publication)&&publication.switchBackend&&publication.guideVersion==3);
    assert(!parseGuidePublication(request.substr(0,request.size()-1)+R"(,"path":"/etc/epgd"})",publication));
    auto invalidPublication=request;
    invalidPublication.replace(invalidPublication.find("configured:1:2:3"),16,"none");
    assert(!parseGuidePublication(invalidPublication,publication));
    const std::string url="https://example.test/playlist?token=fixture";
    SourceMutationRequest q;
    for(const std::string interval:{"0","6","12","24","1","junk"}) {
        auto request=body("backend-a",id,"2","schedule",interval);
        request.pop_back();
        request+=",\"generation\":\""+id+"\",\"version\":0}";
        assert(parseSourceMutation(request,q)==(interval!="1"&&interval!="junk"));
    }
    auto guide=body("backend-a",id,"2","guide","12|0|");
    assert(!parseSourceMutation(guide,q));
    guide.pop_back();
    guide+=",\"generation\":\""+id+"\",\"version\":3}";
    assert(parseSourceMutation(guide,q)&&q.kind=="guide"&&q.version==3);
    const auto guideProvider=[&](const std::string& version,const std::string& input,const std::string& generation,
            const std::string& source){
        auto request=body("backend-a",source,"2","guide-provider",input);
        request.pop_back();
        request+=",\"generation\":\""+generation+"\",\"providerVersion\":\""+version+"\"}";
        return parseSourceMutation(request,q);
    };
    assert(!parseSourceMutation(body("backend-a",id,"2","guide-provider",url),q));
    assert(guideProvider("none",url,id,id)&&q.kind=="guide-provider"&&q.providerVersion=="none");
    assert(guideProvider("configured:1:2:3","off",id,id));
    assert(!guideProvider("","off",id,id)&&!guideProvider("https://private","off",id,id));
    assert(!guideProvider("none","off",id,"")&&!guideProvider("none","off","wrong",id));
    assert(!guideProvider("none",std::string(8193,'a'),id,id));
    auto selection=body("backend-a",id,"2","selection","de,en|DE,AT|sp");
    assert(!parseSourceMutation(selection,q));
    selection.pop_back();
    selection+=",\"generation\":\""+id+"\",\"version\":0,\"corrections\":[[\"Sport\",\"de\"]]}";
    assert(parseSourceMutation(selection,q)&&q.generation==id&&q.corrections.size()==1);
    assert(parseSourceMutation(body("backend-a","","0","xtream",url),q)&&q.kind=="xtream");
    assert(parseSourceMutation(body("backend-a","","0","m3u-url",url),q));
    assert(q.sourceId.empty()&&q.expectedRevision==0&&q.input==url);
    assert(parseSourceMutation(body("backend-a",id,"2","m3u-url",url),q));
    assert(q.sourceId==id&&q.expectedRevision==2);
    assert(!parseSourceMutation(body("*",id,"2","m3u-url",url),q));
    assert(!parseSourceMutation(body("backend-a",id,"0","m3u-url",url),q));
    assert(!parseSourceMutation(body("backend-a","","1","m3u-url",url),q));
    assert(!parseSourceMutation(body("backend-a",id,"-1","m3u-url",url),q));
    assert(!parseSourceMutation(body("backend-a",id,"9223372036854775808","m3u-url",url),q));
    assert(!parseSourceMutation(body("backend-a",id,"2","m3u-file",url),q));
    assert(!parseSourceMutation(body("backend-a",id,"2","m3u-url","https://x/\\u0000bad"),q));
    assert(!parseSourceMutation(body("backend-a",id,"2","m3u-url",std::string(65537,'x')),q));
    auto duplicate=body("backend-a",id,"2","m3u-url",url); duplicate.insert(1,"\"backendId\":\"other\",");
    assert(!parseSourceMutation(duplicate,q));
    assert(!parseSourceMutation(body("backend-a",id,"2","m3u-url",url)+" trailing",q));
    assert(q.sourceId==id&&q.expectedRevision==2&&q.input==url);
    std::cout<<"IPTV source mutation parser: PASS\n";
}
