#include "M3uPrivateLocators.h"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sys/stat.h>
#include <unistd.h>

using namespace vdrsuite::iptv;
int main() {
    auto path=(std::filesystem::temp_directory_path()/"iptv-locators-XXXXXX").string();
    assert(mkdtemp(path.data()));
    M3uPrivateLocators store(path);
    const std::string src(32,'a'), gen(32,'b'), other(32,'c');
    const auto file=std::filesystem::path(path)/(src+"."+gen+".locators");
    const std::vector<PrivateLocator> rows={{"https://example.test/a?token=fixture","hint"},{"https://example.test/b",""}};
    assert(!store.prepare("../escape",gen,rows));
    assert(!store.prepare(src,gen,{}));
    assert(store.prepare(src,gen,rows));
    struct stat st{}; assert(stat(file.c_str(),&st)==0&&(st.st_mode&0777)==0600);
    assert(!store.prepare(src,gen,{{"replacement",""}}));
    assert(store.read(src,gen,0)->url==rows[0].url);
    assert(store.read(src,gen,1)->hint.empty());
    assert(!store.read(src,gen,2)&&!store.read(src,other,0));
    assert(store.readAll(src,gen)->size()==2);
    assert(chmod(file.c_str(),0644)==0&&!store.read(src,gen,0));
    assert(chmod(file.c_str(),0600)==0);
    const auto link=std::filesystem::path(path)/(src+"."+other+".locators");
    std::filesystem::create_symlink(file,link);
    assert(!store.read(src,other,0)&&!store.prepare(src,other,rows));
    assert(chmod(path.c_str(),0755)==0&&!store.read(src,gen,0));
    assert(chmod(path.c_str(),0700)==0);
    assert(truncate(file.c_str(),20)==0&&!store.read(src,gen,0)&&!store.readAll(src,gen));
    const auto prefix="vod_"+src+"_";
    const auto vodfile=std::filesystem::path(path)/(src+"."+gen+".vod-locators");
    const std::vector<PrivateLocator> vod={{"https://example.test/3?secret=1",prefix+"m_3"},
        {"https://example.test/1",prefix+"e_1"},{"https://example.test/2",prefix+"m_2"}};
    assert(store.prepareVod(src,gen,vod));
    assert(stat(vodfile.c_str(),&st)==0&&(st.st_mode&0777)==0600);
    for(const auto& row:vod)assert(store.readVod(src,gen,row.hint)==row.url);
    assert(!store.readVod(src,gen,prefix+"m_4")&&!store.readVod(src,other,prefix+"m_3"));
    assert(!store.readVod(other,gen,prefix+"m_3"));
    assert(!store.prepareVod(src,other,{vod[0],vod[0]}));
    assert(!store.prepareVod(src,other,{{"https://example.test/4","vod_"+other+"_m_4"}}));
    assert(!store.prepareVod(src,gen,vod));
    assert(chmod(vodfile.c_str(),0644)==0&&!store.readVod(src,gen,vod[0].hint));
    assert(chmod(vodfile.c_str(),0600)==0);
    const auto vodlink=std::filesystem::path(path)/(src+"."+other+".vod-locators");
    std::filesystem::create_symlink(vodfile,vodlink);
    assert(!store.readVod(src,other,vod[0].hint)&&!store.prepareVod(src,other,vod));
    store.retireVod(src,other);
    assert(store.prepareVod(src,other,{}));
    assert(!std::filesystem::exists(vodlink));
    assert(truncate(vodfile.c_str(),20)==0&&!store.readVod(src,gen,vod[0].hint));
    store.retireVod(src,gen);
    assert(!std::filesystem::exists(vodfile)&&std::filesystem::exists(file));
    std::filesystem::remove_all(path);
    std::cout<<"IPTV private locators: PASS\n";
}
