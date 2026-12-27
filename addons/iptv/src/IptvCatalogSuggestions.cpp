// SPDX-License-Identifier: GPL-3.0-or-later
#include "IptvCatalogSuggestions.h"
#include "CurlExternalArtworkHttpTransport.h"
#include "OsdJsonCursor.h"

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
std::string json(const CatalogMatch& match) {
    static const char* states[] = {"manual", "strong", "suggested", "weak", "ambiguous", "none"};
    std::string out = std::string("{\"match\":\"") + states[static_cast<int>(match.state)] +
        "\",\"total\":" + std::to_string(match.total) + ",\"candidates\":[";
    bool first = true;
    for (const auto& c : match.candidates) {
        if (!first) out += ',';
        first = false;
        out += "{\"channelId\":" + quote(c.channel->id) + ",\"name\":" + quote(c.channel->name) +
            ",\"country\":" + quote(c.channel->country) +
            ",\"feedId\":" + quote(c.feed ? c.feed->id : std::string{}) +
            ",\"feedName\":" + quote(c.feed ? c.feed->name : std::string{}) +
            ",\"byXmltvId\":" + (c.byXmltvId ? "true" : "false") +
            ",\"byName\":" + (c.byName ? "true" : "false") + '}';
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

CatalogSuggestions::CatalogSuggestions(OrgReader reader, std::set<std::string> countries,
                                       Clock clock)
    : reader_(std::move(reader)),
      clock_(clock ? std::move(clock) : Clock([] { return std::chrono::steady_clock::now(); })) {
    options_.countries = std::move(countries);
    options_.logos = options_.streams = false;  // matching needs neither
}

void CatalogSuggestions::refreshIfStale(const OrgCancellation& cancellation) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto now = clock_();
        if (now < next_) return;
        next_ = now + std::chrono::hours(1);
    }
    if (catalog_.refresh(reader_, options_, cancellation) != OrgRefreshResult::published) return;
    auto matcher = std::make_shared<const CatalogMatcher>(catalog_.snapshot());
    std::lock_guard<std::mutex> lock(mutex_);
    matcher_ = std::move(matcher);
    next_ = clock_() + std::chrono::hours(24);
}

std::optional<std::vector<std::string>> CatalogSuggestions::suggest(
    const std::vector<CatalogMatchInput>& inputs) const {
    std::shared_ptr<const CatalogMatcher> matcher;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        matcher = matcher_;
    }
    if (!matcher) return {};
    std::vector<std::string> out;
    out.reserve(inputs.size());
    for (const auto& input : inputs) out.push_back(json(matcher->match(input)));
    return out;
}

std::shared_ptr<ICatalogSuggestions> makeIptvCatalogSuggestions(
    const std::string& baseUrl, const std::string& countries) {
    constexpr std::string_view scheme = "https://";
    if (baseUrl.rfind(scheme, 0) != 0) return {};
    auto host = baseUrl.substr(scheme.size(), baseUrl.find('/', scheme.size()) - scheme.size());
    for (auto& c : host)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    if (host.empty()) return {};
    std::set<std::string> codes;
    std::string code;
    for (const char c : countries + ',') {
        if (c >= 'a' && c <= 'z') code += static_cast<char>(c - 32);
        else if (c >= 'A' && c <= 'Z') code += c;
        else if (c == ',') {
            if (code.size() == 2) codes.insert(code == "GB" ? "UK" : code);
            code.clear();
        }
    }
    return std::make_shared<CatalogSuggestions>(HttpsReader(host, baseUrl), std::move(codes));
}

}  // namespace vdrsuite::iptv
