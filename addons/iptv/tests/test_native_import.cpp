// SPDX-License-Identifier: GPL-3.0-or-later
#include "IptvNativeImport.h"
#include "Database.h"
#include "IptvNativeRelay.h"
#include "IptvSourceMutation.h"
#include <filesystem>
#include <curl/curl.h>
#include <unistd.h>
#include <cassert>
#include <iostream>

using namespace vdrsuite::iptv;
int main(int argc,char** argv) {
    assert(argc==4);
    NativeImportRequest parsed;
    const auto request=std::string(R"({"backendId":"local","sourceId":")")+std::string(32,'a')+
        R"(","expectedRevision":1,"generation":")"+std::string(32,'b')+
        R"(","entryId":"iptv_)"+std::string(32,'c')+R"(","selectionVersion":0})";
    assert(parseNativeImport(request,parsed));
    assert(!parseNativeImport(request+"x",parsed));
    Database db;
    assert(db.open(":memory:"));
    IptvCatalogRepository catalog(db);
    assert(catalog.ensureSchema());
    const auto source=catalog.create("local","Test","xtream-live");
    assert(source);
    const auto generation=catalog.begin(*source);
    assert(generation);
    std::vector<CatalogRow> rows;
    for(const std::string name:{"News","Local","Lost","Wrong","One\r\nDELC 1","Movie","Denied","Mismatch"}) {
        const auto index=static_cast<int>(rows.size());
        rows.push_back({"iptv_"+std::string(32,'0'+index),name,"DE",index==5?"vod":"live","private",index,"DEne:de:"});
    }
    assert(catalog.append(*source,*generation,rows));
    assert(catalog.publish(*source,*generation,rows.size()));
    const auto active=*catalog.read("local",source->sourceId);
    IptvNativeImport owner(db,catalog,std::stoul(argv[1]));
    auto allow=[] {return true;};
    auto route=[](const auto&,const auto&){return NativeTsRoute{18992,256,27,257,15};};
    auto target=[&](int i){return NativeImportTarget{active,rows[i].entryId,0};};
    auto run=[&](int i){return owner.append(target(i),allow,route);};
    using S=NativeImportState;
    assert(owner.append(target(0),[]{return false;},route).state==S::notAdmitted);
    assert(owner.append(target(0),allow,{}).state==S::notAdmitted);
    assert(run(4).state==S::conflict);
    assert(run(5).state==S::stale);
    auto stale=target(0);++stale.selectionVersion;
    assert(owner.append(stale,allow,route).state==S::stale);
    assert(run(1).state==S::conflict);
    const auto result=run(0);
    assert(result.state==S::verified&&result.channelId=="I-1-10001-1"&&result.number==3);
    assert(run(0).state==S::alreadyVerified);
    assert(run(2).state==S::verified);
    assert(run(3).state==S::outcomeUnknown);
    assert(run(3).state==S::outcomeUnknown);
    assert(run(3).state==S::alreadyVerified);
    int reads=0;
    assert(owner.append(target(6),[&]{return ++reads<2;},route).state==S::stale);
    assert(run(7).state==S::outcomeUnknown);
    assert(catalog.saveSelection(active,0,"fr|*|*",{}));
    stale=target(0);++stale.selectionVersion;
    assert(owner.append(stale,allow,route).state==S::stale);
    auto root=(std::filesystem::temp_directory_path()/"iptv-relay-XXXXXX").string();
    assert(mkdtemp(root.data()));
    M3uSourceRuntime runtime(catalog,root);
    assert(runtime.initialize());
    const auto file=runtime.create("local","Real","m3u-file",
        std::string("#EXTM3U\n#EXTINF:-1 media=\"false\" tvg-id=\"sample\",Real\nhttp://127.0.0.1:")+
        argv[2]+"/private?token=fixture\n");
    assert(file&&runtime.refresh(*file).state==PersistentRefreshState::published);
    const auto local=*catalog.read("local",file->sourceId);
    const auto item=catalog.page(local,{})->at(0);
    const auto port=std::stoul(argv[3]);
    const auto url=std::string("http://127.0.0.1:")+argv[3]+"/iptv/"+local.sourceId+"/"+item.entryId;
    auto read=[&] {
        auto* h=curl_easy_init();
        assert(h);
        std::string data;
        curl_easy_setopt(h,CURLOPT_URL,url.c_str());
        curl_easy_setopt(h,CURLOPT_TIMEOUT,5L);
        curl_easy_setopt(h,CURLOPT_PROXY,"");
        curl_easy_setopt(h,CURLOPT_WRITEFUNCTION,+[](char* p,size_t n,size_t count,void* out)->size_t{
            static_cast<std::string*>(out)->append(p,n*count);return n*count;
        });
        curl_easy_setopt(h,CURLOPT_WRITEDATA,&data);
        curl_easy_perform(h);
        curl_easy_cleanup(h);
        return data;
    };
    {
        IptvNativeRelay relay(db,catalog,runtime,"local",::getuid(),allow,port);
        const auto created=owner.append({local,item.entryId,0},allow,
            [&](const auto& s,const auto& r){return relay.prepare(s,r);});
        assert(created.state==S::verified);
        const auto data=read();
        assert(data.size()==188*20&&data.front()==0x47);
    }
    {
        IptvNativeRelay restarted(db,catalog,runtime,"local",::getuid(),allow,port);
        assert(read().size()==188*20);
    }
    {
        IptvNativeRelay wrongUid(db,catalog,runtime,"local",::getuid()+1,allow,port);
        assert(read().empty());
    }
    std::filesystem::remove_all(root);
    std::cout<<"IPTV native append and readback: PASS\n";
}
