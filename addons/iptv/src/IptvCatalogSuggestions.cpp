// SPDX-License-Identifier: GPL-3.0-or-later
#include "IptvCatalogSuggestions.h"
#include "CurlExternalArtworkHttpTransport.h"
#include "OsdJsonCursor.h"

#include <algorithm>
#include <cerrno>
#include <ctime>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <tuple>
#include <unistd.h>

namespace vdrsuite::iptv {
namespace {
std::string quote(const std::string& value) {
    constexpr char hex[] = "0123456789abcdef";
    if (!agent::osd_json::validUtf8(value)) return "\"\"";
    std::string out = "\"";
    for (const unsigned char c : value) {
        if (c == '"' || c == '\\') { out += '\\'; out += static_cast<char>(c); }
        else if (c < 32) { out += "\\u00"; out += hex[c >> 4]; out += hex[c & 15]; }
        else out += static_cast<char>(c);
    }
    return out + '"';
}
// Public catalog data only: never the playlist hint or the manual key.
std::string json(const CatalogCandidate& c) {
    return "{\"channelId\":" + quote(c.channel->id) + ",\"name\":" + quote(c.channel->name) +
        ",\"country\":" + quote(c.channel->country) +
        ",\"feedId\":" + quote(c.feed ? c.feed->id : std::string{}) +
        ",\"feedName\":" + quote(c.feed ? c.feed->name : std::string{}) +
        ",\"byXmltvId\":" + (c.byXmltvId ? "true" : "false") +
        ",\"byName\":" + (c.byName ? "true" : "false") + '}';
}
std::string json(const CatalogMatch& match) {
    static const char* states[] = {"manual", "strong", "suggested", "weak", "ambiguous", "none"};
    std::string out = std::string("{\"match\":\"") + states[static_cast<int>(match.state)] +
        "\",\"total\":" + std::to_string(match.total) + ",\"candidates\":[";
    bool first = true;
    for (const auto& c : match.candidates) {
        if (!first) out += ',';
        first = false;
        out += json(c);
    }
    return out + "]}";
}

// One atomic, versioned pair of the two public metadata documents. The
// private root is the existing IPTV state owner. No URLs from playlist
// locators, logo document, guide document, or stream document are stored here.
constexpr const char* cacheName = "catalog-metadata-v1";
constexpr const char* cacheTemp = "catalog-metadata-v1.tmp";
constexpr std::uint64_t cacheMagic = 0x3154414356545049ULL;
constexpr std::uint64_t cacheMagicV2 = 0x3254414356545049ULL;
constexpr std::size_t cacheLimit = 32 * 1024 * 1024;
constexpr auto refreshInterval = std::chrono::hours(24);
using CacheHeader = std::array<unsigned char,40>;
struct CachedDocuments {
    std::array<std::string,2> bodies;
    std::array<OrgValidators,2> validators;
    std::chrono::seconds freshFor{};
};
struct CacheFd {
    int value;
    explicit CacheFd(int fd) : value(fd) {}
    ~CacheFd() { if(value>=0)::close(value); }
    CacheFd(const CacheFd&)=delete;
    CacheFd& operator=(const CacheFd&)=delete;
};
bool cachePrivate(int fd,bool directory,struct stat& st) {
    return fd>=0&&::fstat(fd,&st)==0&&st.st_uid==::geteuid()&&
        (directory?S_ISDIR(st.st_mode)&&(st.st_mode&07777)==0700:
                    S_ISREG(st.st_mode)&&(st.st_mode&07777)==0600);
}
bool cacheRead(int fd,void* data,std::size_t size) {
    auto* p=static_cast<unsigned char*>(data);
    while(size) {
        const auto n=::read(fd,p,size);
        if(n<0&&errno==EINTR)continue;
        if(n<=0)return false;
        p+=n;size-=static_cast<std::size_t>(n);
    }
    return true;
}
bool cacheWrite(int fd,const void* data,std::size_t size) {
    auto* p=static_cast<const unsigned char*>(data);
    while(size) {
        const auto n=::write(fd,p,size);
        if(n<0&&errno==EINTR)continue;
        if(n<=0)return false;
        p+=n;size-=static_cast<std::size_t>(n);
    }
    return true;
}
void cacheEncode(CacheHeader& h,std::size_t off,std::uint64_t n) {
    for(std::size_t i=0;i<8;++i)h[off+i]=static_cast<unsigned char>(n>>(i*8));
}
std::uint64_t cacheDecode(const CacheHeader& h,std::size_t off) {
    std::uint64_t n=0;
    for(std::size_t i=0;i<8;++i)n|=static_cast<std::uint64_t>(h[off+i])<<(i*8);
    return n;
}
// Detect accidental corruption; the private-state owner and the full JSON
// parser supply trust and schema validation, not this non-cryptographic sum.
std::uint64_t cacheChecksum(const std::string& body) {
    std::uint64_t n=14695981039346656037ULL;
    for(const unsigned char c:body){n^=c;n*=1099511628211ULL;}
    return n;
}
std::optional<CachedDocuments> readCache(const std::string& root) {
    if(root.empty())return {};
    CacheFd dir(::open(root.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));
    struct stat st{};
    if(!cachePrivate(dir.value,true,st))return {};
    CacheFd file(::openat(dir.value,cacheName,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC));
    if(!cachePrivate(file.value,false,st)||st.st_size<0)return {};
    CacheHeader h{};
    if(!cacheRead(file.value,h.data(),h.size()))return {};
    const auto version=cacheDecode(h,0);
    if(version!=cacheMagic&&version!=cacheMagicV2)return {};
    const auto a=cacheDecode(h,8),b=cacheDecode(h,16);
    if(!a||!b||a>cacheLimit||b>cacheLimit)return {};
    const auto bodySize=h.size()+a+b;
    const auto total=static_cast<std::uint64_t>(st.st_size);
    if(total<bodySize||total-bodySize>8+4*1025||
       (version==cacheMagic&&total!=bodySize))return {};
    CachedDocuments result;
    result.bodies[0].resize(static_cast<std::size_t>(a));
    result.bodies[1].resize(static_cast<std::size_t>(b));
    for(std::size_t i=0;i<2;++i)
        if(!cacheRead(file.value,result.bodies[i].data(),result.bodies[i].size())||
           cacheChecksum(result.bodies[i])!=cacheDecode(h,24+i*8))return {};
    if(version==cacheMagicV2) {
        if(total-bodySize<12)return {};
        CacheHeader checksum{};
        if(!cacheRead(file.value,checksum.data(),8))return {};
        std::string metadata(static_cast<std::size_t>(total-bodySize-8),'\0');
        if(!cacheRead(file.value,metadata.data(),metadata.size())||
           cacheChecksum(metadata)!=cacheDecode(checksum,0))return {};
        std::size_t pos=0;
        for(auto& v:result.validators)for(auto* value:{&v.etag,&v.lastModified}) {
            const auto end=metadata.find('\n',pos);
            if(end==std::string::npos)return {};
            *value=metadata.substr(pos,end-pos);
            if(!safeHttpValidator(*value))return {};
            pos=end+1;
        }
        if(pos!=metadata.size())return {};
        for(const auto& v:result.validators)if(!safeHttpETag(v.etag))return {};
    }
    char extra;
    if(::read(file.value,&extra,1)!=0)return {};
    const auto now=std::time(nullptr);
    // A future/invalid timestamp is stale, never an indefinite freshness grant.
    if(now>=0&&st.st_mtime>=0&&st.st_mtime<=now) {
        const auto age=std::chrono::seconds(now-st.st_mtime);
        if(age<refreshInterval)result.freshFor=std::chrono::duration_cast<std::chrono::seconds>(refreshInterval-age);
    }
    return result;
}
void writeCache(const std::string& root,const CachedDocuments& docs,const OrgCancellation& stopped) {
    if(root.empty()||(stopped&&stopped()))return;
    CacheHeader h{};
    cacheEncode(h,0,cacheMagicV2);
    for(std::size_t i=0;i<2;++i) {
        if(docs.bodies[i].empty()||docs.bodies[i].size()>cacheLimit)return;
        cacheEncode(h,8+i*8,docs.bodies[i].size());
        cacheEncode(h,24+i*8,cacheChecksum(docs.bodies[i]));
    }
    std::string metadata;
    for(const auto& v:docs.validators)if(!safeHttpETag(v.etag))return;
    for(const auto& v:docs.validators)for(const auto* value:{&v.etag,&v.lastModified}) {
        if(!safeHttpValidator(*value))return;
        metadata+=*value+'\n';
    }
    CacheHeader checksum{};
    cacheEncode(checksum,0,cacheChecksum(metadata));
    CacheFd dir(::open(root.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));
    struct stat st{};
    if(!cachePrivate(dir.value,true,st))return;
    // The existing schedule thread is the sole writer; clear a crash orphan.
    if(::unlinkat(dir.value,cacheTemp,0)!=0&&errno!=ENOENT)return;
    CacheFd file(::openat(dir.value,cacheTemp,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));
    if(file.value<0)return;
    bool ok=::fchmod(file.value,0600)==0&&cacheWrite(file.value,h.data(),h.size());
    for(const auto& body:docs.bodies)ok=ok&&cacheWrite(file.value,body.data(),body.size());
    ok=ok&&cacheWrite(file.value,checksum.data(),8)&&cacheWrite(file.value,metadata.data(),metadata.size());
    if(ok&&::fsync(file.value)==0&&!(stopped&&stopped())&&
       ::renameat(dir.value,cacheTemp,dir.value,cacheName)==0)
        (void)::fsync(dir.value);
    else (void)::unlinkat(dir.value,cacheTemp,0);
}
OrgRefreshResult parseCache(const CachedDocuments& docs,OrgCatalog& catalog,const OrgOptions& options,
                            const OrgCancellation& stopped) {
    return catalog.refresh([&](OrgDocument document,std::string& body){
        const auto i=static_cast<std::size_t>(document);
        if(i>=docs.bodies.size())return OrgRefreshResult::readError;
        body=docs.bodies[i];return OrgRefreshResult::published;
    },options,stopped);
}
// This owner loads only channels and feeds. Compare every field it publishes
// before rebuilding the name index or notifying unchanged metadata.
bool sameMetadata(const OrgSnapshot& old,const OrgSnapshot& next) {
    const auto& a=old.channels();const auto& b=next.channels();
    if(a.size()!=b.size())return false;
    for(std::size_t i=0;i<a.size();++i) {
        const auto& x=a[i];const auto& y=b[i];
        if(std::tie(x.id,x.name,x.country,x.replacedBy,x.altNames,x.categories,x.closed,x.nsfw,x.ambiguousFeeds)!=
           std::tie(y.id,y.name,y.country,y.replacedBy,y.altNames,y.categories,y.closed,y.nsfw,y.ambiguousFeeds)||
           x.feeds.size()!=y.feeds.size())return false;
        for(std::size_t j=0;j<x.feeds.size();++j) {
            const auto& f=x.feeds[j];const auto& g=y.feeds[j];
            if(std::tie(f.id,f.name,f.altNames,f.languages,f.broadcastArea,f.main)!=
               std::tie(g.id,g.name,g.altNames,g.languages,g.broadcastArea,g.main))return false;
        }
    }
    return true;
}

class HttpsReader {
public:
    HttpsReader(const std::string& host, const std::string& base)
        : transport_(std::make_shared<CurlExternalArtworkHttpTransport>(
              CurlExternalArtworkHttpTransportConfig{{host}, "vdr-suite/iptv-catalog"})),
          reader_(iptvOrgConditionalHttpReader(*transport_, base)) {}
    OrgRefreshResult operator()(OrgDocument document, std::string& body) const {
        OrgValidators received; return reader_(document, {}, body, received);
    }
    OrgRefreshResult operator()(OrgDocument doc, const OrgValidators& known, std::string& body, OrgValidators& received) const {
        return reader_(doc, known, body, received);
    }
private:
    std::shared_ptr<CurlExternalArtworkHttpTransport> transport_;
    OrgConditionalReader reader_;
};
}  // namespace

CatalogSuggestions::CatalogSuggestions(OrgReader reader, Clock clock, std::string cacheRoot, OrgConditionalReader conditional)
    : reader_(std::move(reader)), conditional_(std::move(conditional)),
      clock_(clock ? std::move(clock) : Clock([] { return std::chrono::steady_clock::now(); })),
      cacheRoot_(std::move(cacheRoot)) {}

void CatalogSuggestions::configure(bool enabled, const std::string& countries, bool logos) {
    std::lock_guard<std::mutex> lock(mutex_);
    const bool same = enabled == enabled_ && countries == countries_;
    if (!same || logos != logos_) {
        logos_ = logos;
        ++logoConfig_;
        logoIndex_.clear();
        logoNext_ = {};
    }
    if (same) return;
    enabled_ = enabled;
    countries_ = countries;
    ++config_;
    failed_ = false;
    cacheAttempted_ = false;
    matcher_.reset();
    next_ = {};
}

void CatalogSuggestions::refreshIfStale(const OrgCancellation& cancellation) {
    // Logos come second and separately; the catalog is usable before them.
    struct After {
        CatalogSuggestions& self;
        const OrgCancellation& cancellation;
        bool defer = false;
        ~After() { if(!defer)try { self.loadLogos(cancellation); } catch (...) {} }
    } after{*this, cancellation};
    OrgOptions options;
    options.logos = options.streams = false;
    std::uint64_t config = 0;
    bool tryCache=false;
    std::shared_ptr<const CatalogMatcher> previous;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto now = clock_();
        if (!enabled_ || now < next_) return;
        next_ = now + std::chrono::hours(1);
        config = config_;
        previous=matcher_;
        tryCache=!previous&&!cacheAttempted_&&!cacheRoot_.empty();
        cacheAttempted_=true;
        std::string code;
        for (const char c : countries_ + ',') {
            if (c != ',') code += c;
            else {
                if (!code.empty()) options.countries.insert(code == "GB" ? "UK" : code);
                code.clear();
            }
        }
    }
    const auto stopped = [&] {
        if(cancellation&&cancellation())return true;
        std::lock_guard<std::mutex> lock(mutex_);
        return config != config_;
    };
    if(tryCache&&!stopped()) {
        // Cache I/O is only here on the existing background owner. Restore a
        // stale but valid snapshot first; an authorized reader can request
        // its due network update after the normal SSE notification.
        try {
            if(const auto cached=readCache(cacheRoot_)) {
                OrgCatalog disk;
                if(parseCache(*cached,disk,options,stopped)==OrgRefreshResult::published&&!stopped()) {
                    auto restored=std::make_shared<const CatalogMatcher>(disk.snapshot());
                    std::lock_guard<std::mutex> lock(mutex_);
                    if(config!=config_)return;
                    matcher_=std::move(restored);
                    ++contentRevision_;
                    failed_=false;
                    next_=clock_()+cached->freshFor;
                    after.defer=true; // do not hold the restored state notification behind logo I/O
                    return;
                }
            }
        } catch (...) { /* Invalid/unreadable cache never disables live acquisition. */ }
    }
    if(stopped())return;
    OrgCatalog catalog;
    CachedDocuments downloaded;
    // Validators and their exact bodies are inseparable. Never send a validator
    // on a cold/corrupt cache, or use a 304 without its matching stored body.
    std::optional<CachedDocuments> cached;
    if(conditional_&&previous&&!cacheRoot_.empty())
        try {cached=readCache(cacheRoot_);} catch (...) {}
    const auto result=catalog.refresh([&](OrgDocument doc,std::string& body){
        const auto i=static_cast<std::size_t>(doc);
        OrgRefreshResult outcome;
        if(conditional_&&i<downloaded.bodies.size()) {
            const OrgValidators known=cached?cached->validators[i]:OrgValidators{};
            outcome=conditional_(doc,known,body,downloaded.validators[i]);
            if(outcome==OrgRefreshResult::notModified) {
                if(!cached||known.empty())return OrgRefreshResult::readError;
                body=std::move(cached->bodies[i]);
                downloaded.validators[i]=known;
                outcome=OrgRefreshResult::published;
            }
        } else {
            if(!reader_)return OrgRefreshResult::readError;
            outcome=reader_(doc,body);
        }
        if(outcome==OrgRefreshResult::published&&!cacheRoot_.empty()&&i<downloaded.bodies.size()&&body.size()<=cacheLimit)
            downloaded.bodies[i]=body;
        return outcome;
    },options,stopped);
    if(stopped())return;
    const auto snapshot=catalog.snapshot();
    std::shared_ptr<const CatalogMatcher> next;
    if(result==OrgRefreshResult::published&&snapshot&&(!previous||!sameMetadata(previous->snapshot(),*snapshot)))
        next=std::make_shared<const CatalogMatcher>(snapshot);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if(config!=config_)return;
        failed_=result!=OrgRefreshResult::published;
        if(!failed_) {
            if(next){matcher_=std::move(next);++contentRevision_;}
            next_=clock_()+refreshInterval;
        }
    }
    // A complete, fully parsed pair is the only thing that may replace the
    // last-good file. Persistence failure never rolls back the live snapshot.
    if(result==OrgRefreshResult::published)
        try {writeCache(cacheRoot_,downloaded,stopped);} catch (...) {}
}
bool CatalogSuggestions::refreshDue() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return enabled_&&(clock_()>=next_||logosDueLocked());
}
std::uint64_t CatalogSuggestions::contentRevision() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return contentRevision_;
}

bool CatalogSuggestions::logosDueLocked() const {
    return enabled_ && logos_ && matcher_ && clock_() >= logoNext_;
}

bool CatalogSuggestions::logosDue() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return logosDueLocked();
}

void CatalogSuggestions::loadLogos(const OrgCancellation& cancellation) {
    std::shared_ptr<const CatalogMatcher> current;
    std::uint64_t config = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!logosDueLocked()) return;
        logoNext_ = clock_() + std::chrono::hours(1);
        config = logoConfig_;
        current = matcher_;
    }
    const auto stopped = [&] {
        std::lock_guard<std::mutex> lock(mutex_);
        return config != logoConfig_ || (cancellation && cancellation());
    };
    if (stopped()) return;
    std::string body;
    std::map<std::string, std::string> index;
    if (reader_(OrgDocument::logos, body) != OrgRefreshResult::published ||
        orgLogoIndex(body, current->snapshot(), stopped, index) != OrgRefreshResult::published)
        return;  // the previous logo data stays
    std::lock_guard<std::mutex> lock(mutex_);
    if (config != logoConfig_) return;
    logoIndex_ = std::move(index);
    logoNext_ = clock_() + std::chrono::hours(24);
}

std::string CatalogSuggestions::state() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!enabled_) return "disabled";
    if (matcher_) return "ready";
    return failed_ ? "unavailable" : "loading";
}

std::shared_ptr<const CatalogMatcher> CatalogSuggestions::matcher() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return matcher_;
}

std::optional<std::vector<std::string>> CatalogSuggestions::suggest(
    const std::vector<CatalogMatchInput>& inputs) const {
    const auto current = matcher();
    if (!current) return {};
    std::vector<std::string> out;
    out.reserve(inputs.size());
    for (const auto& input : inputs) out.push_back(json(current->match(input)));
    return out;
}

std::optional<CatalogName> CatalogSuggestions::lookup(const std::string& id) const {
    const auto current = matcher();
    if (!current) return {};
    const auto found = current->snapshot().xmltv(id);
    if (!found.channel || found.unknownFeed || found.ambiguousFeed) return {};
    return CatalogName{found.channel->name, found.feed ? found.feed->name : std::string{}};
}

std::optional<std::string> CatalogSuggestions::logo(const CatalogMatchInput& input) const {
    const auto current = matcher();
    if (!current) return {};
    const auto match = current->match(input);
    if ((match.state != CatalogMatchState::manual && match.state != CatalogMatchState::strong) ||
        match.candidates.size() != 1) return {};
    const auto& candidate = match.candidates.front();
    std::lock_guard<std::mutex> lock(mutex_);
    auto found = candidate.feed
        ? logoIndex_.find(candidate.channel->id + '@' + candidate.feed->id) : logoIndex_.end();
    if (found == logoIndex_.end()) found = logoIndex_.find(candidate.channel->id);
    if (found == logoIndex_.end()) return {};
    return found->second;
}

std::string CatalogSuggestions::search(const std::string& query) const {
    const auto current = matcher();
    const auto key = catalogNameKey(query, true);
    if (!current || key.size() < 2) return "[]";
    // Exact and regional name matches first, then names containing the text.
    auto found = current->match({query, {}, {}, {}}).candidates;
    for (const auto& channel : current->snapshot().channels()) {
        if (found.size() >= 20) break;
        if (catalogNameKey(channel.name, true).find(key) == std::string::npos) continue;
        if (std::none_of(found.begin(), found.end(), [&](const CatalogCandidate& c) {
                return c.channel == &channel;
            }))
            found.push_back({&channel, nullptr, false, true});
    }
    std::string out = "[";
    for (const auto& candidate : found) {
        if (out.size() > 1) out += ',';
        out += json(candidate);
    }
    return out + ']';
}

namespace {
bool facetCode(const std::string& value, std::size_t min, std::size_t max,
               bool upper, bool slug = false) {
    return value.size() >= min && value.size() <= max &&
        std::all_of(value.begin(), value.end(), [=](char c) {
            return (upper ? c >= 'A' && c <= 'Z' : c >= 'a' && c <= 'z') ||
                (slug && (c == '-' || c == '_' || (c >= '0' && c <= '9')));
        });
}
void collect(std::set<std::string>& values, const std::string& code, std::size_t cap) {
    if (values.size() < cap) values.insert(code);
}
std::string jsonCodes(const std::set<std::string>& values) {
    std::string out = "[";
    for (const auto& value : values) {
        if (out.size() > 1) out += ',';
        out += quote(value);
    }
    return out + ']';
}
}  // namespace

CatalogBrowseView CatalogSuggestions::browse(const CatalogBrowseQuery& q) const {
    CatalogBrowseView view;
    std::shared_ptr<const CatalogMatcher> current;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!enabled_) return view;
        current = matcher_;
        view.state = current ? "ready" : failed_ ? "unavailable" : "loading";
    }
    if (!current) return view;
    const auto key = catalogNameKey(q.text, true);
    std::set<std::string> countries, languages, categories;
    std::string items = "[";
    std::size_t matches = 0, emitted = 0;
    for (const auto& channel : current->snapshot().channels()) {
        if (channel.closed) continue;
        std::set<std::string> langs, cats;
        if (facetCode(channel.country, 2, 2, true))
            collect(countries, channel.country, 676);
        for (const auto& category : channel.categories)
            if (facetCode(category, 1, 32, false, true)) {
                collect(categories, category, 256);
                collect(cats, category, 256);
            }
        for (const auto& feed : channel.feeds)
            for (const auto& language : feed.languages)
                if (facetCode(language, 2, 3, false)) {
                    collect(languages, language, 1024);
                    collect(langs, language, 1024);
                }
        if ((!q.country.empty() && channel.country != q.country) ||
            (!q.language.empty() && !langs.count(q.language)) ||
            (!q.category.empty() && !cats.count(q.category))) continue;
        if (!q.text.empty()) {
            if (key.empty()) continue;
            const auto contains = [&](const std::string& name) {
                return catalogNameKey(name, true).find(key) != std::string::npos;
            };
            if (!contains(channel.name) &&
                !std::any_of(channel.altNames.begin(), channel.altNames.end(), contains)) continue;
        }
        if (matches++ < q.offset) continue;
        if (emitted == 20) { view.nextOffset = q.offset + emitted; continue; }
        if (emitted++) items += ',';
        items += "{\"channelId\":" + quote(channel.id) + ",\"name\":" + quote(channel.name) +
            ",\"country\":" + quote(channel.country) + ",\"languages\":" + jsonCodes(langs) +
            ",\"categories\":" + jsonCodes(cats) + '}';
    }
    view.results = items + ']';
    view.facets = "{\"countries\":" + jsonCodes(countries) + ",\"languages\":" +
        jsonCodes(languages) + ",\"categories\":" + jsonCodes(categories) + '}';
    return view;
}

std::shared_ptr<ICatalogSuggestions> makeIptvCatalogSuggestions(const std::string& cacheRoot) {
    const HttpsReader reader("iptv-org.github.io", iptvOrgApiUrl);
    return std::make_shared<CatalogSuggestions>(reader,CatalogSuggestions::Clock{},cacheRoot,reader);
}

}  // namespace vdrsuite::iptv
