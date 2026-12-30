// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "IptvRefreshOperationRuntime.h"
#include "MediaProcessRunner.h"
#include "OsdJsonCursor.h"
#include <openssl/sha.h>
#include <array>
#include <cerrno>
#include <filesystem>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace vdrsuite::iptv {

// Core-owned input, not a wire request. The inventory callback is deliberately
// separate: the existing native snapshot owner must acquire it on the worker.
struct DvbGuideInputs {
    std::string backend, source, target, actor, profile;
    std::uint64_t generation=0;
    std::string mapping, xmltv;
    std::optional<std::string> ownerExport;
};
struct DvbGuidePreview {
    std::string mapping;
    std::optional<std::string> digest;
    std::int64_t mapped=0;
};

namespace dvb_guide_detail {
inline bool hex(const std::string& value,std::size_t count) {
    return value.size()==count&&value.find_first_not_of("0123456789abcdef")==value.npos;
}
inline bool bounded(const DvbGuideInputs& q) {
    return !q.backend.empty()&&q.backend.size()<=128&&
        q.backend.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-")==q.backend.npos&&
        hex(q.source,32)&&(q.profile.empty()||hex(q.profile,32))&&
        !q.actor.empty()&&q.actor.size()<=160&&q.actor.find('\0')==q.actor.npos&&q.generation&&
        (q.target=="epgd"||q.target=="extepg")&&
        !q.mapping.empty()&&q.mapping.size()<=(1U<<20)&&
        !q.xmltv.empty()&&q.xmltv.size()<=(64U<<20)&&
        (q.target=="extepg"?q.ownerExport&&q.ownerExport->size()<=(16U<<20):!q.ownerExport);
}
inline std::string sha(const std::string& content) {
    std::array<unsigned char,SHA256_DIGEST_LENGTH> bytes{};
    if(!SHA256(reinterpret_cast<const unsigned char*>(content.data()),content.size(),bytes.data()))return {};
    constexpr char digits[]="0123456789abcdef";
    std::string out;
    for(auto byte:bytes){out+=digits[byte>>4];out+=digits[byte&15];}
    return out;
}
inline std::string requestDigest(const DvbGuideInputs& q) {
    // Fixed-width field digests avoid separator ambiguity and large copies.
    // The fresh server inventory is bound by the Python approval, not by the
    // idempotency key of an identical browser submission.
    return sha("dvb-guide-request-v1:"+sha(q.backend)+sha(q.source)+sha(q.target)+
        sha(q.actor)+sha(q.profile)+sha(std::to_string(q.generation))+sha(q.mapping)+
        sha(q.xmltv)+(q.ownerExport?"1"+sha(*q.ownerExport):"0"));
}
class Stage {
public:
    Stage() {
        std::error_code ec;
        const auto tmp=std::filesystem::temp_directory_path(ec);
        if(ec||!tmp.is_absolute())return;
        auto name=(tmp/"vdr-suite-dvb-guide.XXXXXX").string();
        if(::mkdtemp(name.data()))dir_=std::move(name);
    }
    Stage(const Stage&)=delete;
    Stage& operator=(const Stage&)=delete;
    ~Stage() {
        // Only our fixed staging names, never a path from uploaded input.
        if(dir_.empty())return;
        for(const auto* name:{"mapping.json","inventory.json","guide.xml","owner.conf"})
            ::unlink((dir_+'/'+name).c_str());
        ::rmdir(dir_.c_str());
    }
    std::string write(const char* name,const std::string& data) const {
        if(dir_.empty())return {};
        const auto path=dir_+'/'+name;
        const int fd=::open(path.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC|O_NOFOLLOW,0600);
        if(fd<0)return {};
        bool ok=::fchmod(fd,0600)==0; // Only the newly created private file.
        for(std::size_t n=0;ok&&n<data.size();) {
            const auto count=::write(fd,data.data()+n,data.size()-n);
            if(count<0&&errno==EINTR)continue;
            if(count<=0){ok=false;break;}
            n+=static_cast<std::size_t>(count);
        }
        if(::close(fd)!=0)ok=false;
        return ok?path:std::string{};
    }
private:
    std::string dir_;
};
inline std::optional<DvbGuidePreview> parsePreview(const DvbGuideInputs& q,const std::string& body) {
    if(body.size()>2048)return {};
    agent::osd_json::Cursor c(body);
    DvbGuidePreview result;
    std::string backend,source,target,digest,native;
    if(!c.consume('{')||!c.key("backend")||!c.string(backend,128)||backend!=q.backend||
        !c.consume(',')||!c.key("source")||!c.string(source,32)||source!=q.source||
        !c.consume(',')||!c.key("target")||!c.string(target,8)||target!=q.target||
        !c.consume(',')||!c.key("mapped")||!c.signedInteger(result.mapped)||result.mapped<1||result.mapped>100||
        !c.consume(',')||!c.key("mapping")||!c.string(result.mapping,32)||
        !c.consume(',')||!c.key("digest"))return {};
    if(!c.consumeNullIf()){
        if(!c.string(digest,64)||!hex(digest,64))return {};
        result.digest=digest;
    }
    const auto& m=result.mapping;
    if(q.target=="epgd"?(m!="owner_pending"&&m!="present_in_owner_file")||!result.digest:
        (m!="conflict"&&m!="complete_in_export"&&m!="partial_in_export"&&m!="unmapped_in_export")||
        (static_cast<bool>(result.digest)==(m=="conflict")))return {};
    if(!c.consume(',')||!c.key("nativeImport")||!c.string(native,16)||native!="not_verified"||
        !c.consume('}')||!c.finished())return {};
    return result;
}
using Result=IptvRefreshOperationRuntime::GuideResult;
inline Result publicationResult(const MediaProcessCaptureResult& r) {
    if(!r.started)return Result::notDispatched;
    if(!r.success||r.output.size()>2048)return Result::unknown;
    agent::osd_json::Cursor c(r.output);
    std::string status;
    if(!c.consume('{')||!c.key("status")||!c.string(status,16)||!c.consume('}')||!c.finished())
        return Result::unknown;
    return status=="sent"?Result::sent:status=="pending"?Result::pending:Result::unknown;
}
}

// Uses the same process runner, worker and journal as IPTV. No browser path,
// command or catalog is accepted by the HTTP layer through this interface.
class DvbGuideWorker {
public:
    using Admission=IptvRefreshOperationRuntime::Admission;
    using Inventory=std::function<std::optional<std::string>()>;
    using Result=IptvRefreshOperationRuntime::GuideResult;
    DvbGuideWorker(std::filesystem::path helper,std::filesystem::path database)
        :helper_(std::move(helper)),database_(std::move(database)) {}
    std::optional<DvbGuidePreview> preview(const DvbGuideInputs& q,const Inventory& inventory,
        const Admission& allowed,const std::atomic<bool>& stop) const {
        const auto r=run(q,inventory,allowed,stop,{});
        return r.success&&allowed()&&!stop.load()?dvb_guide_detail::parsePreview(q,r.output):std::nullopt;
    }
    Result publish(const DvbGuideInputs& q,const Inventory& inventory,const Admission& allowed,
        const std::atomic<bool>& stop,const std::string& approval) const {
        if(!dvb_guide_detail::hex(approval,64))return Result::notDispatched;
        return dvb_guide_detail::publicationResult(run(q,inventory,allowed,stop,approval));
    }
    RefreshSubmission submit(IptvRefreshOperationRuntime& worker,DvbGuideInputs q,Inventory inventory,
        Admission allowed,const std::string& key,const std::string& approval) const {
        if(!dvb_guide_detail::bounded(q)||!dvb_guide_detail::hex(approval,64)||!inventory||!allowed)
            return {422,"invalid_dvb_guide_request",{}};
        const auto digest=dvb_guide_detail::requestDigest(q);
        const auto backend=q.backend,actor=q.actor,source=q.source;
        const auto generation=q.generation;
        return worker.startDvbGuide(backend,actor,source,generation,key,approval,digest,std::move(allowed),
            [bridge=*this,q=std::move(q),inventory=std::move(inventory),approval,&worker](const Admission& admission) {
                return bridge.publish(q,inventory,admission,worker.stopRequested(),approval);
            });
    }
private:
    MediaProcessCaptureResult run(const DvbGuideInputs& q,const Inventory& inventory,const Admission& allowed,
        const std::atomic<bool>& stop,const std::string& approval) const {
        if(!dvb_guide_detail::bounded(q)||!inventory||!allowed||stop.load()||!allowed()||
            !helper_.is_absolute()||!database_.is_absolute())return {};
        const auto snapshot=inventory();
        if(!snapshot||snapshot->empty()||snapshot->size()>(64U<<20)||stop.load()||!allowed())return {};
        dvb_guide_detail::Stage stage;
        const auto mapping=stage.write("mapping.json",q.mapping);
        const auto catalog=stage.write("inventory.json",*snapshot);
        const auto xmltv=stage.write("guide.xml",q.xmltv);
        if(mapping.empty()||catalog.empty()||xmltv.empty())return {};
        std::vector<std::string> argv{"/usr/bin/python3","-I","-B",helper_.string(),
            approval.empty()?"--dvb-web-preview":"--dvb-web-publish","--database",database_.string(),
            "--backend="+q.backend,"--web-actor="+q.actor,"--web-generation",std::to_string(q.generation),
            "--expected-source",q.source,"--expected-target",q.target,
            "--mapping-file",mapping,"--inventory",catalog,"--xmltv",xmltv};
        if(!q.profile.empty()){argv.emplace_back("--profile");argv.push_back(q.profile);}
        if(q.ownerExport) {
            const auto owner=stage.write("owner.conf",*q.ownerExport);
            if(owner.empty())return {};
            argv.emplace_back("--extepg-map");argv.push_back(owner);
        }
        if(!approval.empty()){argv.emplace_back("--approval");argv.push_back(approval);}
        if(stop.load()||!allowed())return {};
        return MediaProcessRunner().runAndCapture(argv,database_.parent_path().string(),
            approval.empty()?std::chrono::seconds(90):std::chrono::seconds(180),2048,{},&stop);
    }
    std::filesystem::path helper_,database_;
};
}
