// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cctype>
#include <cstdint>
#include <fcntl.h>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

// A finite byte presentation belonging to an existing MediaSession. The
// gateway holds the source while its bounded range reader is in use.
class MediaByteSource {
public:
    using Clock = std::chrono::steady_clock;
    using Reader = std::function<std::string()>;
    static constexpr std::size_t ChunkBytes = 64 * 1024;
    virtual ~MediaByteSource() = default;
    virtual std::uint64_t size() const = 0;
    virtual bool streamOnly() const { return false; }
    virtual const std::string& contentType() const = 0;
    virtual bool available() const = 0;
    virtual void revoke() = 0;
    // Optional evidence for a finite adapted presentation. Source availability
    // and a drained HTTP response alone do not prove a successful worker exit.
    virtual bool presentationCompleted() const { return false; }
    virtual bool recentlyRead(Clock::duration interval) const = 0;
    virtual Reader openReader(std::uint64_t offset,std::uint64_t count) const = 0;
};

// A pinned read-only local file. No public paths, HTTP authorization, worker
// or independent session authority here.
class MediaFileSource final : public MediaByteSource {
public:
    ~MediaFileSource() override { ::close(fd_); }
    MediaFileSource(const MediaFileSource&) = delete;
    MediaFileSource& operator=(const MediaFileSource&) = delete;

    std::uint64_t size() const override { return static_cast<std::uint64_t>(metadata_.st_size); }
    const std::string& contentType() const override { return type_; }
    void revoke() override { revoked_.store(true); }

    bool available() const override {
        if(revoked_.load() || Clock::now() >= deadline_) return false;
        struct stat now{};
        return ::fstat(fd_, &now)==0 && S_ISREG(now.st_mode) &&
            now.st_dev==metadata_.st_dev && now.st_ino==metadata_.st_ino &&
            now.st_size==metadata_.st_size &&
            now.st_mtim.tv_sec==metadata_.st_mtim.tv_sec &&
            now.st_mtim.tv_nsec==metadata_.st_mtim.tv_nsec &&
            now.st_ctim.tv_sec==metadata_.st_ctim.tv_sec &&
            now.st_ctim.tv_nsec==metadata_.st_ctim.tv_nsec;
    }
    std::string read(std::uint64_t offset, std::uint64_t remaining) const {
        if(!remaining || offset>=size() || !available()) return {};
        const auto count=static_cast<std::size_t>(
            std::min<std::uint64_t>({remaining,size()-offset,ChunkBytes}));
        std::string bytes(count,'\0');
        ssize_t n;
        do { n=::pread(fd_,bytes.data(),count,static_cast<off_t>(offset)); }
        while(n<0 && errno==EINTR);
        if(n<=0 || !available()) return {};
        bytes.resize(static_cast<std::size_t>(n));
        lastRead_.store(Clock::now().time_since_epoch().count());
        return bytes;
    }

    Reader openReader(std::uint64_t offset,std::uint64_t count) const override {
        if(!available()||!count||offset>=size()||count>size()-offset)return {};
        return [this,offset,count]() mutable {
            auto bytes=read(offset,count);
            offset+=bytes.size();count-=bytes.size();
            return bytes;
        };
    }

    bool recentlyRead(Clock::duration interval) const override {
        const auto last=lastRead_.load();
        return last!=0 && Clock::now()-Clock::time_point(Clock::duration(last))<interval;
    }

    // Only the trusted native provider's configured root and relative track
    // are accepted by the owning runtime. Walk from / with no symlink
    // traversal, pin the actual file, and never reopen by pathname.
    static std::shared_ptr<MediaFileSource> openAudio(
        const std::string& root, const std::string& relative, Clock::time_point deadline) {
        if(root.empty() || root.front()!='/' || relative.empty() ||
           root.find('\0')!=std::string::npos || relative.find('\0')!=std::string::npos)
            return {};
        auto ext=relative.substr(relative.find_last_of('.')==std::string::npos?
            relative.size():relative.find_last_of('.'));
        for(char& c:ext) c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        std::string type;
        if(ext==".mp3") type="audio/mpeg";
        else if(ext==".flac") type="audio/flac";
        else if(ext==".ogg" || ext==".oga" || ext==".opus") type="audio/ogg";
        else if(ext==".m4a" || ext==".mp4") type="audio/mp4";
        else if(ext==".aac") type="audio/aac";
        else if(ext==".wav") type="audio/wav";
        else return {};
        struct Fd {
            int value;
            ~Fd() { if(value>=0) ::close(value); }
        } fd{::open("/",O_RDONLY|O_DIRECTORY|O_CLOEXEC)};
        if(fd.value<0) return {};
        auto walk=[&](const std::string& path,bool file) {
            if(path.empty()) return !file;
            std::size_t start=0;
            for(;;) {
                auto end=path.find('/',start);
                auto part=path.substr(start,end==std::string::npos?end:end-start);
                if(part.empty() || part=="." || part=="..") return false;
                const bool final=file && end==std::string::npos;
                int next=::openat(fd.value,part.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW|
                    (final?O_NONBLOCK:O_DIRECTORY));
                if(next<0) return false;
                ::close(fd.value); fd.value=next;
                if(end==std::string::npos) return true;
                start=end+1;
            }
        };
        auto base=root.substr(1);
        while(!base.empty() && base.back()=='/') base.pop_back();
        if(!walk(base,false) || !walk(relative,true)) return {};
        struct stat st{};
        if(::fstat(fd.value,&st)!=0 || !S_ISREG(st.st_mode) || st.st_size<=0) return {};
        auto source=std::shared_ptr<MediaFileSource>(
            new MediaFileSource(fd.value,st,std::move(type),deadline));
        fd.value=-1;
        return source;
    }
private:
    MediaFileSource(int fd,const struct stat& st,std::string type,Clock::time_point deadline)
        :fd_(fd),metadata_(st),type_(std::move(type)),deadline_(deadline) {}
    const int fd_;
    const struct stat metadata_;
    const std::string type_;
    const Clock::time_point deadline_;
    std::atomic<bool> revoked_{false};
    mutable std::atomic<Clock::duration::rep> lastRead_{0};
};

// The MediaSession runtime registers once, removes on stop/reap/rollback.
// In-flight responses retain the fd but stop reading on revocation.
class MediaFileSourceRegistry final {
public:
    ~MediaFileSourceRegistry() {
        for(auto& item:entries_) item.second->revoke();
    }
    bool registerSource(const std::string& session,std::shared_ptr<MediaByteSource> source) {
        if(session.empty() || !source || !source->available()) return false;
        std::lock_guard<std::mutex> lock(mutex_);
        return entries_.emplace(session,std::move(source)).second;
    }
    std::shared_ptr<const MediaByteSource> lookup(const std::string& session) const {
        std::lock_guard<std::mutex> lock(mutex_);
        auto found=entries_.find(session);
        return found==entries_.end()?nullptr:found->second;
    }
    void remove(const std::string& session) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto found=entries_.find(session);
        if(found!=entries_.end()) {found->second->revoke();entries_.erase(found);}
    }
private:
    mutable std::mutex mutex_;
    std::map<std::string,std::shared_ptr<MediaByteSource>> entries_;
};
