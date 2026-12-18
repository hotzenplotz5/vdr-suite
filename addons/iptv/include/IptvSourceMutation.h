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
struct SourceMutationRequest {
    std::string backendId, sourceId, name, kind, input, generation;
    std::int64_t version=0;
    std::vector<std::pair<std::string,std::string>> corrections;
    std::int64_t expectedRevision = 0;
};
// Only configuration; no provider network request on the HTTP thread.
// First public slice accepts URL definitions. File upload needs the existing
// bounded upload/worker ownership, not a 64 MiB JSON body on this route.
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
    if ((q.kind!="m3u-url" && q.kind!="xtream" && q.kind!="xtream-live" && q.kind!="selection") || q.name.empty() || q.input.empty() ||
        std::any_of(q.name.begin(),q.name.end(),[](unsigned char ch){return ch<0x20||ch==0x7f;}) ||
        std::any_of(q.input.begin(),q.input.end(),[](unsigned char ch){return ch<=0x20||ch==0x7f;})) return false;
    out=std::move(q);
    return true;
}
}
