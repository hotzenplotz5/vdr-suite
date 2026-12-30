// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <string_view>

namespace vdrsuite::http::dvb_guide {
inline constexpr std::string_view Preview="/api/v1/addons/iptv/dvb-guide-preview";
inline constexpr std::string_view Publish="/api/v1/addons/iptv/dvb-guide-publish";
inline constexpr std::size_t MetadataLimit=2048, MappingLimit=1U<<20, GuideLimit=64U<<20, OwnerLimit=16U<<20;
inline constexpr std::size_t BodyLimit=MetadataLimit+1+MappingLimit+GuideLimit+OwnerLimit;
inline bool route(std::string_view path) {
    path=path.substr(0,path.find('?'));
    return path==Preview||path==Publish;
}
inline bool asciiEqual(std::string_view a,std::string_view b) {
    if(a.size()!=b.size())return false;
    for(std::size_t i=0;i<a.size();++i) {
        const auto lower=[](char c){return c>='A'&&c<='Z'?c-'A'+'a':c;};
        if(lower(a[i])!=lower(b[i]))return false;
    }
    return true;
}
inline std::string_view trim(std::string_view text) {
    while(!text.empty()&&(text.front()==' '||text.front()=='\t'))text.remove_prefix(1);
    while(!text.empty()&&(text.back()==' '||text.back()=='\t'))text.remove_suffix(1);
    return text;
}
// Called before accepting further body bytes; inspect raw header lines so
// duplicate Content-Length cannot disappear into the listener's header map.
inline int contentLength(std::string_view raw,std::size_t& length) {
    length=0;
    auto end=raw.find("\r\n");
    if(end==raw.npos)return 400;
    raw.remove_prefix(end+2);
    bool seen=false;
    while((end=raw.find("\r\n"))!=raw.npos&&end!=0) {
        const auto line=raw.substr(0,end);
        raw.remove_prefix(end+2);
        const auto colon=line.find(':');
        if(colon==line.npos) return 400;
        const auto name=trim(line.substr(0,colon)),value=trim(line.substr(colon+1));
        if(asciiEqual(name,"Transfer-Encoding"))return 400; // listener is fixed-length
        if(!asciiEqual(name,"Content-Length"))continue;
        if(seen||value.empty())return 400;
        seen=true;
        for(char c:value) {
            if(c<'0'||c>'9')return 400;
            if(length>(BodyLimit-static_cast<unsigned>(c-'0'))/10)return 413;
            length=length*10+static_cast<unsigned>(c-'0');
        }
    }
    return seen&&length?0:400;
}
}
