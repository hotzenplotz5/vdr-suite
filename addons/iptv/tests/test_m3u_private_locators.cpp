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
    std::filesystem::remove_all(path);
    std::cout<<"IPTV private locators: PASS\n";
}
