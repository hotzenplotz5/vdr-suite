// SPDX-License-Identifier: GPL-3.0-or-later
#include "IptvCatalogMatch.h"

#include <algorithm>

namespace vdrsuite::iptv {
namespace {
std::string lower(std::string_view text) {
    std::string out(text);
    for (auto& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return out;
}
std::string fold(std::string_view text) {
    auto out = lower(text);
    static const std::pair<const char*, const char*> letters[] = {
        {"\xc3\x84", "ae"}, {"\xc3\xa4", "ae"}, {"\xc3\x96", "oe"}, {"\xc3\xb6", "oe"},
        {"\xc3\x9c", "ue"}, {"\xc3\xbc", "ue"}, {"\xc3\x9f", "ss"}, {"\xc3\xa9", "e"},
        {"\xc3\x89", "e"},  {"\xc3\xa8", "e"},  {"\xc3\xaa", "e"}};
    for (const auto& [from, to] : letters)
        for (auto at = out.find(from); at != std::string::npos; at = out.find(from, at))
            out.replace(at, 2, to);
    return out;
}
bool quality(const std::string& token) {
    static const std::set<std::string> tokens{
        "hd", "fhd", "uhd", "sd", "4k", "hevc", "h264", "h265", "raw",
        "480p", "576p", "720p", "1080p", "1080i", "2160p"};
    return tokens.count(token) != 0;
}
// iptv-org writes "UK" where playlists and ISO use "GB".
std::string countryCode(const std::string& country) {
    if (country == "ZZ") return {};
    return country == "GB" ? "UK" : country;
}
bool inCountry(const OrgChannel& channel, const std::string& country) {
    if (country.empty() || channel.country == country) return true;
    const auto area = "c/" + country;
    for (const auto& feed : channel.feeds)
        if (std::find(feed.broadcastArea.begin(), feed.broadcastArea.end(), area) !=
            feed.broadcastArea.end()) return true;
    return false;
}
}  // namespace

std::string catalogNameKey(std::string_view input, bool ignoreQuality) {
    std::string name = lower(input.substr(0, 256));
    // Leading "DE:", "|DE|", "[DE]" or "DE - " country markers.
    static const std::set<std::string> prefixes{
        "de", "at", "ch", "uk", "gb", "us", "fr", "it", "es", "tr", "pl", "nl", "deu", "ger", "aut"};
    const auto start = name.find_first_not_of(" |[(");
    if (start != std::string::npos) {
        const auto end = name.find_first_of(" |]):", start);
        if (end != std::string::npos && prefixes.count(name.substr(start, end - start))) {
            auto rest = name.find_first_not_of(' ', end);
            if (rest != std::string::npos &&
                (std::string_view("|]):").find(name[rest]) != std::string_view::npos ||
                 name.compare(rest, 2, "- ") == 0)) {
                rest = name.find_first_not_of(" |]):-", rest);
                if (rest != std::string::npos) name.erase(0, rest);
            }
        }
    }
    for (const char* tag : {"[geo-blocked]", "[not 24/7]", "(germany)", "(deutschland)"})
        for (auto at = name.find(tag); at != std::string::npos; at = name.find(tag))
            name.erase(at, std::string_view(tag).size());
    name = fold(name);
    std::string key, token;
    const auto flush = [&] {
        if (!token.empty() && !(ignoreQuality && quality(token))) key += token;
        token.clear();
    };
    for (const char c : name) {
        if (std::string_view(" \t-_.|:/()[]'").find(c) != std::string_view::npos) flush();
        else token += c;
    }
    flush();
    return key;
}

CatalogMatcher::CatalogMatcher(std::shared_ptr<const OrgSnapshot> snapshot)
    : snapshot_(std::move(snapshot)) {
    if (!snapshot_) return;
    for (const auto& channel : snapshot_->channels()) {
        std::set<std::string> base{catalogNameKey(channel.name, true)};
        for (const auto& alias : channel.altNames) base.insert(catalogNameKey(alias, true));
        base.erase("");
        for (const auto& key : base) names_.emplace(key, Ref{&channel, nullptr});
        // Regional variants: "<channel> <feed>" or a feed's own alias.
        for (const auto& feed : channel.feeds) {
            std::set<std::string> regional;
            const auto part = catalogNameKey(feed.name, true);
            if (!part.empty())
                for (const auto& key : base) regional.insert(key + part);
            for (const auto& alias : feed.altNames) regional.insert(catalogNameKey(alias, true));
            regional.erase("");
            for (const auto& key : regional)
                if (!base.count(key)) names_.emplace(key, Ref{&channel, &feed});
        }
        lowerIds_.emplace(lower(channel.id), &channel);
    }
}

std::vector<CatalogCandidate> CatalogMatcher::byName(const std::string& name,
                                                     const std::string& country) const {
    std::map<std::string, CatalogCandidate> found;  // by channel ID, stable order
    const auto range = names_.equal_range(catalogNameKey(name, true));
    for (auto it = range.first; it != range.second; ++it) {
        const auto& ref = it->second;
        if (ref.channel->closed || !inCountry(*ref.channel, country)) continue;
        auto [entry, added] = found.emplace(ref.channel->id,
            CatalogCandidate{ref.channel, ref.feed, false, true});
        // Several feeds under one key: the channel matches, no feed is chosen.
        if (!added && entry->second.feed != ref.feed) entry->second.feed = nullptr;
    }
    // A title naming a quality keeps a separate catalog channel of that name;
    // without one, the channel carrying no quality in its own name is meant.
    const auto named = [](const CatalogCandidate& candidate, const std::string& key) {
        bool same = catalogNameKey(candidate.channel->name, false) == key;
        for (const auto& alias : candidate.channel->altNames)
            same = same || catalogNameKey(alias, false) == key;
        return same;
    };
    std::vector<CatalogCandidate> all;
    for (const auto& [id, candidate] : found) all.push_back(candidate);
    for (const auto& key : {catalogNameKey(name, false), catalogNameKey(name, true)}) {
        std::vector<CatalogCandidate> preferred;
        for (const auto& candidate : all)
            if (named(candidate, key)) preferred.push_back(candidate);
        if (!preferred.empty()) return preferred;
    }
    return all;
}

CatalogMatch CatalogMatcher::match(const CatalogMatchInput& input) const {
    CatalogMatch result;
    if (!snapshot_) return result;
    const auto finish = [&](CatalogMatchState state, std::vector<CatalogCandidate> candidates) {
        result.state = state;
        result.total = candidates.size();
        if (candidates.size() > 5) candidates.resize(5);
        result.candidates = std::move(candidates);
        return result;
    };
    if (!input.explicitKey.empty()) {
        auto found = snapshot_->xmltv(input.explicitKey);
        // Keep the saved key unchanged; only the read-only resolution follows
        // a documented successor. Never infer a different feed.
        if(found.channel&&!found.channel->replacedBy.empty()) {
            found=snapshot_->replacement(input.explicitKey);
        }
        std::vector<CatalogCandidate> own;
        if (found.channel) own.push_back({found.channel, found.feed, true, false});
        return finish(CatalogMatchState::manual, std::move(own));
    }
    const auto country = countryCode(input.country);
    auto named = byName(input.name, country);

    auto found = snapshot_->xmltv(input.hint);
    bool sameCase = found.channel != nullptr;
    if (!found.channel && !input.hint.empty()) {
        const auto at = input.hint.find('@');
        const auto id = lower(input.hint.substr(0, at));
        if (lowerIds_.count(id) == 1) {
            auto canonical = lowerIds_.find(id)->second->id;
            if (at != std::string::npos) canonical += input.hint.substr(at);
            found = snapshot_->xmltv(canonical);
        }
    }
    if (found.channel&&!found.channel->replacedBy.empty()) {
        const auto target=snapshot_->replacement(input.hint);
        if(!target.channel||!inCountry(*target.channel,country))
            return finish(CatalogMatchState::ambiguous,{});
        std::vector<CatalogCandidate> candidates{{target.channel,target.feed,true,false}};
        for(const auto& candidate:named)
            if(candidate.channel!=target.channel||(candidate.feed&&candidate.feed!=target.feed))
                candidates.push_back(candidate);
        const auto state=candidates.size()==1?CatalogMatchState::suggested:CatalogMatchState::ambiguous;
        return finish(state,std::move(candidates));
    }
    if (found.channel) {
        CatalogCandidate byId{found.channel, found.feed, true, false};
        // Name agreement is judged without the country restriction.
        for (const auto& candidate : byName(input.name, {}))
            if (candidate.channel == found.channel) {
                byId.byName = true;
                if (!byId.feed && !found.ambiguousFeed) byId.feed = candidate.feed;
            }
        if (found.ambiguousFeed) return finish(CatalogMatchState::ambiguous, {byId});
        // A matching channel ID confirms no region: when the title designates
        // other feeds than the ID does, both stay unresolved.
        std::map<std::string, const OrgFeed*> titled;  // by feed ID, stable order
        const auto range = names_.equal_range(catalogNameKey(input.name, true));
        for (auto it = range.first; it != range.second; ++it)
            if (it->second.channel == found.channel && it->second.feed)
                titled.emplace(it->second.feed->id, it->second.feed);
        if (found.feed && !titled.empty() && !titled.count(found.feed->id)) {
            std::vector<CatalogCandidate> both{{found.channel, found.feed, true, false}};
            for (const auto& [id, feed] : titled)
                both.push_back({found.channel, feed, false, true});
            return finish(CatalogMatchState::ambiguous, std::move(both));
        }
        if (!byId.byName && !named.empty()) {  // ID and title point elsewhere
            std::vector<CatalogCandidate> both{byId};
            for (const auto& candidate : named)
                if (candidate.channel != found.channel) both.push_back(candidate);
            return finish(CatalogMatchState::ambiguous, std::move(both));
        }
        const bool strong = sameCase && byId.byName && !found.unknownFeed &&
            !found.channel->closed && inCountry(*found.channel, country);
        return finish(strong ? CatalogMatchState::strong : CatalogMatchState::suggested, {byId});
    }
    if (named.empty()) return result;
    if (named.size() > 1) return finish(CatalogMatchState::ambiguous, std::move(named));
    return finish(country.empty() ? CatalogMatchState::weak : CatalogMatchState::suggested,
                  std::move(named));
}

}  // namespace vdrsuite::iptv
