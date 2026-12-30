// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "DvbGuideWorker.h"
#include "DvbGuideHttpIngress.h"
#include "PublicApiRuntime.h"
#include "../../../addons/iptv/include/IptvBrowseApi.h"

namespace vdrsuite::iptv {
struct DvbGuideHttpRequest {
    DvbGuideInputs inputs;
    std::string approval;
};

// A small ordered JSON metadata line followed by exactly three raw byte
// slices. This preserves compressed XMLTV and avoids Base64 and JSON copies.
// Actor, generation and native channel inventory are not browser fields.
inline bool parseDvbGuideHttpRequest(const std::string& body,bool publish,DvbGuideHttpRequest& result) {
    using namespace vdrsuite::http::dvb_guide;
    if(body.size()>BodyLimit)return false;
    const auto end=body.find('\n');
    if(end==body.npos||end>MetadataLimit)return false;
    const auto metadata=body.substr(0,end);
    agent::osd_json::Cursor c(metadata);
    DvbGuideHttpRequest q;
    auto& in=q.inputs;
    std::int64_t mapping=0,xmltv=0,owner=0;
    if(!c.consume('{')||!c.key("backendId")||!c.string(in.backend,128)||!browse_detail::token(in.backend,128)||
        !c.consume(',')||!c.key("sourceId")||!c.string(in.source,32)||!dvb_guide_detail::hex(in.source,32)||
        !c.consume(',')||!c.key("target")||!c.string(in.target,8)||(in.target!="epgd"&&in.target!="extepg")||
        !c.consume(',')||!c.key("profileId")||!c.string(in.profile,32)||
            (!in.profile.empty()&&!dvb_guide_detail::hex(in.profile,32))||
        !c.consume(',')||!c.key("approval")||!c.string(q.approval,64)||
            (publish?!dvb_guide_detail::hex(q.approval,64):!q.approval.empty())||
        !c.consume(',')||!c.key("mappingBytes")||!c.signedInteger(mapping)||mapping<=0||mapping>static_cast<std::int64_t>(MappingLimit)||
        !c.consume(',')||!c.key("xmltvBytes")||!c.signedInteger(xmltv)||xmltv<=0||xmltv>static_cast<std::int64_t>(GuideLimit)||
        !c.consume(',')||!c.key("ownerBytes")||!c.signedInteger(owner)||owner<0||owner>static_cast<std::int64_t>(OwnerLimit)||
            (in.target=="epgd"&&owner!=0)||!c.consume('}')||!c.finished())return false;
    const auto offset=end+1;
    if(body.size()-offset!=static_cast<std::size_t>(mapping+xmltv+owner))return false;
    in.mapping=body.substr(offset,mapping);
    in.xmltv=body.substr(offset+mapping,xmltv);
    if(in.target=="extepg")in.ownerExport=body.substr(offset+mapping+xmltv,owner);
    result=std::move(q);
    return true;
}

// The existing full-catalog projection is acquired on its serial Core
// owner. Only immutable channel identity and completeness are passed to
// the worker. No browser inventory and no mutable registry on worker.
inline std::optional<std::string> dvbGuideInventory(const std::string& backend,
    const PublicChannelCollectionResult& page) {
    if(!browse_detail::token(backend,128)||page.status!=PublicChannelCollectionStatus::ok||
        page.hasMore||page.sources.size()!=1||page.sources[0].backendId!=backend||
        page.sources[0].state!="ok"||!page.sources[0].code.empty()||page.channels.size()>50000)return {};
    std::set<std::string> ids;
    for(const auto& item:page.channels)
        if(item.backendId!=backend||!browse_detail::token(item.channelId,256)||!ids.insert(item.channelId).second)return {};
    using browse_detail::quote;
    std::string out="{\"items\":[";
    bool first=true;
    for(const auto& id:ids) {
        if(!first)out+=',';
        first=false;
        out+="{\"backendId\":"+quote(backend)+",\"channelId\":"+quote(id)+"}";
    }
    out+="],\"page\":{\"limit\":"+std::to_string(std::max<std::size_t>(1,ids.size()))+
        ",\"hasMore\":false,\"nextCursor\":null},\"meta\":{\"partial\":false,\"sources\":[{\"backendId\":"+
        quote(backend)+",\"state\":\"ok\"}]},\"links\":{\"self\":"+
        quote("/api/v1/channels?backendId="+backend+"&view=catalog")+",\"next\":null}}";
    return out;
}
inline ApiResponse dvbGuidePreviewResponse(const DvbGuideInputs& q,const DvbGuidePreview& preview) {
    using browse_detail::quote;
    return browse_detail::json(200,"{\"backend\":"+quote(q.backend)+",\"source\":"+quote(q.source)+
        ",\"target\":"+quote(q.target)+",\"mapped\":"+std::to_string(preview.mapped)+
        ",\"mapping\":"+quote(preview.mapping)+",\"digest\":"+
        (preview.digest?quote(*preview.digest):"null")+",\"nativeImport\":\"not_verified\"}");
}
}
