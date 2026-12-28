// SPDX-License-Identifier: GPL-3.0-or-later
#include "IptvCatalogSuggestions.h"
#include "CurlExternalArtworkHttpTransport.h"
#include "OsdJsonCursor.h"

#include <algorithm>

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

class HttpsReader {
public:
    HttpsReader(const std::string& host, const std::string& base)
        : transport_(std::make_shared<CurlExternalArtworkHttpTransport>(
              CurlExternalArtworkHttpTransportConfig{{host}, "vdr-suite/iptv-catalog"})),
          reader_(iptvOrgHttpReader(*transport_, base)) {}
    OrgRefreshResult operator()(OrgDocument document, std::string& body) const {
        return reader_(document, body);
    }
private:
    std::shared_ptr<CurlExternalArtworkHttpTransport> transport_;
    OrgReader reader_;
};
}  // namespace

CatalogSuggestions::CatalogSuggestions(OrgReader reader, Clock clock)
    : reader_(std::move(reader)),
      clock_(clock ? std::move(clock) : Clock([] { return std::chrono::steady_clock::now(); })) {}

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
    matcher_.reset();
    next_ = {};
}

void CatalogSuggestions::refreshIfStale(const OrgCancellation& cancellation) {
    // Logos come second and separately; the catalog is usable before them.
    struct After {
        CatalogSuggestions& self;
        const OrgCancellation& cancellation;
        ~After() { try { self.loadLogos(cancellation); } catch (...) {} }
    } after{*this, cancellation};
    OrgOptions options;
    // Never part of the catalog: a logo failure must not affect matching.
    options.logos = options.streams = false;
    std::uint64_t config = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto now = clock_();
        if (!enabled_ || now < next_) return;
        next_ = now + std::chrono::hours(1);
        config = config_;
        std::string code;
        for (const char c : countries_ + ',') {
            if (c != ',') code += c;
            else {
                if (!code.empty()) options.countries.insert(code == "GB" ? "UK" : code);
                code.clear();
            }
        }
    }
    const auto changed = [&] {
        std::lock_guard<std::mutex> lock(mutex_);
        return config != config_;
    };
    // The matcher is the last good copy; a failed load leaves it in place.
    OrgCatalog catalog;
    const auto result = catalog.refresh(reader_, options, [&] {
        return changed() || (cancellation && cancellation());
    });
    std::shared_ptr<const CatalogMatcher> next;
    if (result == OrgRefreshResult::published)
        next = std::make_shared<const CatalogMatcher>(catalog.snapshot());
    std::lock_guard<std::mutex> lock(mutex_);
    if (config != config_) return;
    failed_ = !next;
    if (next) {
        matcher_ = std::move(next);
        next_ = clock_() + std::chrono::hours(24);
    }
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

std::shared_ptr<ICatalogSuggestions> makeIptvCatalogSuggestions() {
    return std::make_shared<CatalogSuggestions>(HttpsReader("iptv-org.github.io", iptvOrgApiUrl));
}

}  // namespace vdrsuite::iptv
