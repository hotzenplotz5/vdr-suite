// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "OsdJsonCursor.h"
#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace vdrsuite::iptv {
struct RefreshRequest {
    std::string backendId, sourceId;
    std::int64_t expectedRevision = 0;
};
inline bool parseRefreshRequest(const std::string& body, RefreshRequest& out) {
    if(body.size()>512) return false;
    agent::osd_json::Cursor c(body);
    RefreshRequest q;
    if(!c.consume('{')||!c.key("backendId")||!c.string(q.backendId,128)||
        !c.consume(',')||!c.key("sourceId")||!c.string(q.sourceId,32)||
        !c.consume(',')||!c.key("expectedRevision")||!c.signedInteger(q.expectedRevision)||
        !c.consume('}')||!c.finished()||q.expectedRevision<=0) return false;
    if(q.backendId.empty()||q.backendId=="."||q.backendId==".."||
        !std::all_of(q.backendId.begin(),q.backendId.end(),[](unsigned char ch){
            return (ch>='a'&&ch<='z')||(ch>='A'&&ch<='Z')||(ch>='0'&&ch<='9')||ch=='-'||ch=='_'||ch=='.';
        })||q.sourceId.size()!=32||
        !std::all_of(q.sourceId.begin(),q.sourceId.end(),[](char ch){return (ch>='0'&&ch<='9')||(ch>='a'&&ch<='f');}))
        return false;
    out=std::move(q);return true;
}
struct NativeImportRequest : RefreshRequest {
    std::string generation,entryId;
    std::int64_t selectionVersion=0;
};
inline bool parseNativeImport(const std::string& body,NativeImportRequest& out) {
    if(body.size()>768)return false;
    agent::osd_json::Cursor c(body);
    NativeImportRequest q;
    if(!c.consume('{')||!c.key("backendId")||!c.string(q.backendId,128)||
        !c.consume(',')||!c.key("sourceId")||!c.string(q.sourceId,32)||
        !c.consume(',')||!c.key("expectedRevision")||!c.signedInteger(q.expectedRevision)||
        !c.consume(',')||!c.key("generation")||!c.string(q.generation,32)||
        !c.consume(',')||!c.key("entryId")||!c.string(q.entryId,37)||
        !c.consume(',')||!c.key("selectionVersion")||!c.signedInteger(q.selectionVersion)||
        !c.consume('}')||!c.finished()||q.expectedRevision<=0||q.selectionVersion<0)return false;
    auto hex=[](const std::string& s){return s.size()==32&&s.find_first_not_of("0123456789abcdef")==s.npos;};
    if(q.backendId.empty()||q.backendId=="."||q.backendId==".."||
       q.backendId.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-")!=q.backendId.npos||
       !hex(q.sourceId)||!hex(q.generation)||q.entryId.rfind("iptv_",0)||!hex(q.entryId.substr(5)))return false;
    out=std::move(q);return true;
}
struct SourceMutationRequest {
    std::string backendId, sourceId, name, kind, input, generation;
    std::int64_t version=0;
    std::vector<std::pair<std::string,std::string>> corrections;
    std::int64_t expectedRevision = 0;
    std::string entryId, providerVersion;
};
// Only configuration; no provider network request on the HTTP thread.
// First public slice accepts URL definitions. File upload needs the existing
// bounded upload/worker ownership, not a 64 MiB JSON body on this route.
inline bool validGuideProviderVersion(const std::string& value) {
    return value=="none" || (value.rfind("configured:",0)==0 && value.size()>11 &&
        value.size()<=128 && value.find_first_not_of("0123456789:-",11)==value.npos);
}
struct GuidePublicationRequest : RefreshRequest {
    std::string generation,providerVersion,digest;
    std::int64_t guideVersion=0;
    bool switchBackend=false;
};
inline bool parseGuidePublication(const std::string& body,GuidePublicationRequest& out) {
    if(body.size()>1024)return false;
    agent::osd_json::Cursor c(body);
    GuidePublicationRequest q;
    if(!c.consume('{')||!c.key("backendId")||!c.string(q.backendId,128)||
        !c.consume(',')||!c.key("sourceId")||!c.string(q.sourceId,32)||
        !c.consume(',')||!c.key("expectedRevision")||!c.signedInteger(q.expectedRevision)||
        !c.consume(',')||!c.key("generation")||!c.string(q.generation,32)||
        !c.consume(',')||!c.key("guideVersion")||!c.signedInteger(q.guideVersion)||
        !c.consume(',')||!c.key("providerVersion")||!c.string(q.providerVersion,128)||
        !c.consume(',')||!c.key("digest")||!c.string(q.digest,64)||
        !c.consume(',')||!c.key("switchBackend")||!c.boolean(q.switchBackend)||
        !c.consume('}')||!c.finished()||q.expectedRevision<=0||q.guideVersion<0)return false;
    auto hex=[](const std::string& s,std::size_t n){return s.size()==n&&s.find_first_not_of("0123456789abcdef")==s.npos;};
    if(q.backendId.empty()||q.backendId=="."||q.backendId==".."||
       q.backendId.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-")!=q.backendId.npos||
       !hex(q.sourceId,32)||!hex(q.generation,32)||!hex(q.digest,64)||
       q.providerVersion=="none"||!validGuideProviderVersion(q.providerVersion))return false;
    out=std::move(q);return true;
}
inline bool parseSourceMutation(const std::string& body, SourceMutationRequest& out) {
    if (body.size() > 128*1024) return false;
    agent::osd_json::Cursor c(body);
    SourceMutationRequest q;
    if (!c.consume('{') || !c.key("backendId") || !c.string(q.backendId,128) ||
        !c.consume(',') || !c.key("sourceId") || !c.string(q.sourceId,32) ||
        !c.consume(',') || !c.key("expectedRevision") || !c.signedInteger(q.expectedRevision) ||
        !c.consume(',') || !c.key("name") || !c.string(q.name,256) ||
        !c.consume(',') || !c.key("kind") || !c.string(q.kind,16) ||
        !c.consume(',') || !c.key("input") || !c.string(q.input,64*1024)) return false;
    if(q.kind=="guide-provider") {
        if(q.sourceId.empty()||q.input.size()>8192||
            !c.consume(',')||!c.key("generation")||!c.string(q.generation,32)||
            q.generation.size()!=32||q.generation.find_first_not_of("0123456789abcdef")!=q.generation.npos||
            !c.consume(',')||!c.key("providerVersion")||!c.string(q.providerVersion,128)||
            !validGuideProviderVersion(q.providerVersion))return false;
    }
    if(q.kind=="guide"||q.kind=="schedule") {
        if(q.sourceId.empty()||!c.consume(',')||!c.key("generation")||!c.string(q.generation,32)||q.generation.size()!=32||
            !c.consume(',')||!c.key("version")||!c.signedInteger(q.version)||q.version<0)return false;
    }
    if(q.kind=="mapping") {
        if(q.sourceId.empty()||!c.consume(',')||!c.key("generation")||!c.string(q.generation,32)||q.generation.size()!=32||
            !c.consume(',')||!c.key("entryId")||!c.string(q.entryId,37)||q.entryId.size()!=37||q.entryId.rfind("iptv_",0)!=0||
            q.entryId.find_first_not_of("0123456789abcdef",5)!=std::string::npos||q.input.size()>256||
            q.input.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._@-")!=std::string::npos)return false;
    }
    if(q.kind=="catalog") {
        // input: "off", "on[+logos]" or "on[+logos]:DE,AT"
        if(!q.sourceId.empty()||!c.consume(',')||!c.key("version")||!c.signedInteger(q.version)||q.version<0)return false;
        const auto colon=q.input.find(':');
        const auto mode=q.input.substr(0,colon);
        if(!(mode=="on"||mode=="on+logos"||q.input=="off")||(colon!=std::string::npos&&(q.input.size()>265||
            q.input.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ,",colon+1)!=std::string::npos)))return false;
    }
    if(q.kind=="selection") {
        if(q.sourceId.empty()||!c.consume(',')||!c.key("generation")||!c.string(q.generation,32)||q.generation.size()!=32||
            !c.consume(',')||!c.key("version")||!c.signedInteger(q.version)||q.version<0||
            !c.consume(',')||!c.key("corrections")||!c.consume('['))return false;
        if(!c.consumeIf(']')) {
            do {
                std::string group,language;
                if(q.corrections.size()>=256||!c.consume('[')||!c.string(group,4096)||!c.consume(',')||
                    !c.string(language,2)||!c.consume(']'))return false;
                q.corrections.emplace_back(group,language);
            } while(c.consumeIf(','));
            if(!c.consume(']'))return false;
        }
    }
    if(!c.consume('}') || !c.finished()) return false;
    if (q.backendId.empty() || q.backendId=="." || q.backendId==".." ||
        !std::all_of(q.backendId.begin(),q.backendId.end(),[](unsigned char ch){
            return (ch>='a'&&ch<='z')||(ch>='A'&&ch<='Z')||(ch>='0'&&ch<='9')||ch=='-'||ch=='_'||ch=='.';
        })) return false;
    if (q.sourceId.empty()) {
        if(q.expectedRevision!=0) return false;
    } else if (q.expectedRevision<=0 || q.sourceId.size()!=32 ||
        !std::all_of(q.sourceId.begin(),q.sourceId.end(),[](char ch){return (ch>='0'&&ch<='9')||(ch>='a'&&ch<='f');})) return false;
    if ((q.kind!="m3u-url" && q.kind!="xtream" && q.kind!="xtream-live" && q.kind!="selection" && q.kind!="guide" && q.kind!="guide-provider" && q.kind!="schedule" && q.kind!="mapping" && q.kind!="catalog") || q.name.empty() || q.input.empty() ||
        std::any_of(q.name.begin(),q.name.end(),[](unsigned char ch){return ch<0x20||ch==0x7f;}) ||
        std::any_of(q.input.begin(),q.input.end(),[](unsigned char ch){return ch<=0x20||ch==0x7f;})) return false;
    if(q.kind=="schedule"&&q.input!="0"&&q.input!="6"&&q.input!="12"&&q.input!="24")return false;
    out=std::move(q);
    return true;
}
}
