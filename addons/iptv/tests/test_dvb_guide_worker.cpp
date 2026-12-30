// SPDX-License-Identifier: GPL-3.0-or-later
#include "DvbGuideWorker.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>

using namespace vdrsuite::iptv;
static std::string read(const char* path) {
    std::ifstream file(path,std::ios::binary);
    assert(file);
    return {std::istreambuf_iterator<char>(file),{}};
}
int main(int argc,char** argv) {
    using namespace dvb_guide_detail;
    DvbGuideInputs q{"local",std::string(32,'a'),"epgd","admin",std::string(32,'c'),2,"mapping","guide",{}};
    assert(bounded(q));
    const auto digest=requestDigest(q);
    assert(hex(digest,64));
    auto changed=q;changed.xmltv+="x";
    assert(requestDigest(changed)!=digest);
    changed=q;changed.profile.clear();
    assert(requestDigest(changed)!=digest);
    changed=q;changed.target="extepg";
    assert(!bounded(changed));
    changed.ownerExport="";
    assert(bounded(changed)&&requestDigest(changed)!=digest);
    const auto body="{\"backend\":\"local\",\"source\":\""+q.source+
        "\",\"target\":\"epgd\",\"mapped\":1,\"mapping\":\"owner_pending\",\"digest\":\""+digest+
        "\",\"nativeImport\":\"not_verified\"}";
    assert(parsePreview(q,body)->digest==digest);
    assert(!parsePreview(q,body+" garbage")&&!parsePreview(changed,body));
    assert(!parsePreview(q,body.substr(0,body.size()-1)+",\"path\":\"secret\"}"));
    MediaProcessCaptureResult result;
    assert(publicationResult(result)==Result::notDispatched);
    result.started=true;
    assert(publicationResult(result)==Result::unknown);
    result.success=true;result.output="{\"status\":\"pending\"}";
    assert(publicationResult(result)==Result::pending);
    result.output="{\"status\":\"sent\"}";
    assert(publicationResult(result)==Result::sent);
    result.output="{\"status\":\"sent\",\"private\":\"secret\"}";
    assert(publicationResult(result)==Result::unknown);
    if(argc==1) {
        std::string path;
        {
            Stage stage;
            path=stage.write("guide.xml","secret");
            assert(!path.empty()&&read(path.c_str())=="secret");
            struct stat info{};
            assert(::stat(path.c_str(),&info)==0&&(info.st_mode&0777)==0600);
            assert(::stat(std::filesystem::path(path).parent_path().c_str(),&info)==0&&(info.st_mode&0777)==0700);
            assert(stage.write("guide.xml","other").empty()); // exclusive creation
        }
        assert(!std::filesystem::exists(path));
        std::cout<<"DVB Core worker bridge unit: PASS\n";
        return 0;
    }
    // Test-only driver invoked by the real Python epgd fixture. No paths or
    // arguments from a browser are accepted by the production C++ interface.
    assert(argc==10||argc==11);
    const std::string action=argv[1];
    q.mapping=read(argv[4]);q.xmltv=read(argv[5]);q.source=argv[7];q.target=argv[8];
    if(q.target=="extepg")q.ownerExport=read(argv[9]);
    const DvbGuideWorker worker(argv[2],argv[3]);
    const auto inventory=[&]()->std::optional<std::string>{return read(argv[6]);};
    const auto allowed=[&]{return action!="denied";};
    const std::atomic<bool> stop{false};
    if(action=="preview"||action=="denied") {
        const auto preview=worker.preview(q,inventory,allowed,stop);
        if(!preview){std::cout<<"unavailable\n";return 0;}
        std::cout<<preview->mapping<<' '<<preview->digest.value_or("none")<<'\n';
    } else {
        assert(action=="publish"&&argc==11);
        const auto publication=worker.publish(q,inventory,allowed,stop,argv[10]);
        std::cout<<(publication==Result::sent?"sent":publication==Result::pending?"pending":
            publication==Result::notDispatched?"not_dispatched":"unknown")<<'\n';
    }
}
