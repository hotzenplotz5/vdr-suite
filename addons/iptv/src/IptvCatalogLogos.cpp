// SPDX-License-Identifier: GPL-3.0-or-later
#include "IptvCatalogLogos.h"
#include "CurlExternalArtworkHttpTransport.h"
#include "MediaProcessRunner.h"

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <fcntl.h>
#include <unistd.h>
#include <filesystem>
#include <fstream>
#include <sys/stat.h>

namespace vdrsuite::iptv {
namespace {
namespace fs = std::filesystem;
constexpr std::size_t maximumSource = 1024 * 1024, maximumImage = 256 * 1024;
bool validName(const std::string& name) {
    return name.size() > 4 && name.size() <= 24 &&
        name.compare(name.size()-4,4,".png")==0 &&
        std::all_of(name.begin(),name.end()-4,[](char c){return c>='0'&&c<='9';});
}
bool privateDir(const std::string& path, bool create) {
    if (create && ::mkdir(path.c_str(),0700)!=0 && errno!=EEXIST) return false;
    struct stat st{};
    return ::lstat(path.c_str(),&st)==0 && S_ISDIR(st.st_mode) &&
        st.st_uid==::geteuid() && (st.st_mode&07777)==0700;
}
struct TempFile {
    std::string path;
    explicit TempFile(std::string pattern) {
        const int fd=::mkstemp(pattern.data());
        if(fd>=0) {path=std::move(pattern);::close(fd);}
    }
    ~TempFile(){if(!path.empty())::unlink(path.c_str());}
    TempFile(const TempFile&)=delete;
    TempFile& operator=(const TempFile&)=delete;
};
struct ReadFd {
    int fd;
    ~ReadFd(){if(fd>=0)::close(fd);}
};

std::string fileName(const std::string& url) {  // FNV-1a of the source URL
    std::uint64_t value = 1469598103934665603ULL;
    for (const unsigned char c : url) {
        value ^= c;
        value *= 1099511628211ULL;
    }
    return std::to_string(value) + ".png";
}
std::string codec(const std::string& data) {
    if (data.compare(0, 8, "\x89PNG\r\n\x1a\n", 8) == 0) return "png";
    if (data.compare(0, 3, "\xff\xd8\xff") == 0) return "mjpeg";
    if (data.size() > 12 && data.compare(0, 4, "RIFF") == 0 && data.compare(8, 4, "WEBP") == 0)
        return "webp";
    return {};
}
// Same bounded thumbnail as the existing cache_logos.py; keeps transparency.
std::string thumbnail(const std::string& file, const std::string& type) {
    MediaProcessLimits limits;
    limits.cpuSeconds = 5;
    limits.niceAdjustment = 10;
    const auto result = MediaProcessRunner().runAndCapture(
        {"/usr/bin/ffmpeg", "-nostdin", "-v", "error", "-max_alloc", "33554432",
         "-protocol_whitelist", "file,pipe", "-f", "image2pipe", "-c:v", type,
         "-threads", "1", "-max_pixels", "4194304", "-i", file,
         "-vf", "scale=240:144:force_original_aspect_ratio=decrease", "-frames:v", "1",
         "-map_metadata", "-1", "-threads", "1", "-f", "image2pipe", "-c:v", "png", "pipe:1"},
        "/", std::chrono::milliseconds(6000), maximumImage, limits);
    return result.success && !result.outputLimitExceeded ? result.output : std::string{};
}
// Keeps the number of cached files bounded by removing the oldest.
void makeRoom(const std::string& directory) {
    std::error_code error;
    std::multimap<fs::file_time_type, fs::path> files;
    for (const auto& entry : fs::directory_iterator(directory, error))
        if (entry.path().extension() == ".png")
            files.emplace(entry.last_write_time(error), entry.path());
    while (files.size() >= CatalogLogos::maximumFiles) {
        fs::remove(files.begin()->second, error);
        files.erase(files.begin());
    }
}
}  // namespace

CatalogLogos::CatalogLogos(std::string cacheRoot,
                           std::shared_ptr<IExternalArtworkHttpTransport> transport,
                           Convert convert, Clock clock)
    : directory_(cacheRoot + "/catalog-logos"), transport_(std::move(transport)),
      convert_(convert ? std::move(convert) : Convert(thumbnail)),
      clock_(clock ? std::move(clock) : Clock([] { return std::chrono::steady_clock::now(); })) {}

void CatalogLogos::allow(bool allowed) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!allowed && allowed_ != false) {
        allowed_ = false;
        ++permission_;
        cleanupPending_ = true;
        queue_.clear();
        queued_.clear();
        failures_.clear();
    }
    // A restart with persisted consent may keep its cache. A failed
    // revocation cleanup, however, must finish before re-enabling reads.
    if (allowed_ == false && cleanupPending_) {
        std::error_code error;
        if (!privateDir(directory_, false)) {
            cleanupPending_ = fs::exists(directory_, error) || bool(error);
        } else {
            cleanupPending_ = false;
            for (fs::directory_iterator it(directory_, error), end; !error && it!=end; it.increment(error)) {
                const auto name=it->path().filename().string();
                if (!validName(name) && name.rfind("catalog-source-",0)!=0 &&
                    name.rfind("catalog-part-",0)!=0) continue;
                std::error_code removal;
                fs::remove(it->path(),removal);
                if(removal)cleanupPending_=true;
            }
            if(error)cleanupPending_=true;
        }
    }
    if (allowed && allowed_ != true && (allowed_ != false || !cleanupPending_)) {
        allowed_ = true;
        ++permission_;
        cleanupPending_ = false;
    }
}

bool CatalogLogos::current(std::uint64_t permission) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return allowed_ == true && permission == permission_;
}

std::string CatalogLogos::served(const std::string& url) {
    if (url.rfind("https://", 0) != 0) return {};
    const auto name = fileName(url);
    std::error_code error;
    std::lock_guard<std::mutex> lock(mutex_);
    if (allowed_ != true) return {};
    if (privateDir(directory_, false) && fs::is_regular_file(fs::symlink_status(directory_ + '/' + name, error))) return name;
    const auto failed = failures_.find(name);
    if (failed != failures_.end() && clock_() < failed->second) return {};
    if (queue_.size() < maximumQueued && queued_.insert(name).second) queue_.emplace_back(url, name);
    return {};
}

std::optional<std::string> CatalogLogos::read(const std::string& name) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (allowed_!=true || !validName(name) || !privateDir(directory_, false)) return {};
    ReadFd file{::open((directory_+'/'+name).c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC)};
    struct stat st{};
    if(file.fd<0 || ::fstat(file.fd,&st)!=0 || !S_ISREG(st.st_mode) ||
        st.st_uid!=::geteuid() || (st.st_mode&07777)!=0600 ||
        st.st_size<=0 || st.st_size>static_cast<off_t>(maximumImage)) return {};
    std::string image(static_cast<std::size_t>(st.st_size), '\0');
    std::size_t offset=0;
    while(offset<image.size()) {
        const auto n=::read(file.fd,image.data()+offset,image.size()-offset);
        if(n<0 && errno==EINTR)continue;
        if(n<=0)return {};
        offset+=static_cast<std::size_t>(n);
    }
    char extra;
    if (::read(file.fd,&extra,1)!=0 || codec(image)!="png") return {};
    return image;
}

bool CatalogLogos::pending() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return !queue_.empty();
}

bool CatalogLogos::store(const std::string& url, const std::string& name, std::uint64_t permission) {
    if (!current(permission)) return false;
    ExternalArtworkHttpRequest request;
    request.url = url;
    request.accept = "image/png, image/jpeg, image/webp";
    request.connectTimeoutMs = 4000;
    request.totalTimeoutMs = 8000;
    request.maximumResponseBytes = maximumSource;
    const auto response = transport_->perform(request);
    if (response.transportError || response.statusCode != 200 ||
        response.body.size() > maximumSource) return false;
    if (!current(permission)) return false;
    const auto type = codec(response.body);
    if (type.empty() || !privateDir(directory_, true)) return false;
    TempFile input(directory_ + "/catalog-source-XXXXXX");
    const auto write = [](const std::string& path, const std::string& data) {
        if(path.empty())return false;
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out.write(data.data(), static_cast<std::streamsize>(data.size()));
        return static_cast<bool>(out.flush());
    };
    if (!write(input.path, response.body) || !current(permission)) return false;
    // RAII removes the private temp file on success, exceptions or revocation.
    const auto image=convert_(input.path,type);
    if (image.size() > maximumImage || codec(image) != "png") return false;
    // Eviction and publication are ordered against permission changes.
    std::lock_guard<std::mutex> lock(mutex_);
    if (allowed_ != true || permission != permission_) return false;
    makeRoom(directory_);
    TempFile output(directory_ + "/catalog-part-XXXXXX");
    if (!write(output.path,image)) return false;
    std::error_code error;
    fs::rename(output.path,directory_+'/'+name,error);
    return !error;
}

bool CatalogLogos::fetch(const OrgCancellation& cancellation) {
    for (std::size_t done = 0; done < batch; ++done) {
        if (cancellation && cancellation()) return false;
        std::pair<std::string, std::string> next;
        std::uint64_t permission = 0;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (allowed_ != true || queue_.empty()) return false;
            permission = permission_;
            next = queue_.front();
            queue_.pop_front();
        }
        bool stored = false;
        try { stored = store(next.first, next.second, permission); }
        catch (...) {}
        std::lock_guard<std::mutex> lock(mutex_);
        if (permission != permission_) return false;
        queued_.erase(next.second);
        if (!stored) {
            if (failures_.size() >= 4 * maximumFiles) failures_.clear();
            failures_[next.second] = clock_() + std::chrono::hours(24);
        }
    }
    return pending();
}

std::shared_ptr<ICatalogLogos> makeIptvCatalogLogos(const std::string& cacheRoot) {
    // The host list already approved for IPTV logos in cache_logos.py.
    CurlExternalArtworkHttpTransportConfig config{
        {"i.imgur.com", "upload.wikimedia.org", "iptv-org.github.io",
         "raw.githubusercontent.com", "i.postimg.cc"},
        "vdr-suite/iptv-logos"};
    return std::make_shared<CatalogLogos>(
        cacheRoot, std::make_shared<CurlExternalArtworkHttpTransport>(config));
}

}  // namespace vdrsuite::iptv
