// SPDX-License-Identifier: GPL-3.0-or-later
#include "IptvOrgCatalog.h"
#include "OsdJsonCursor.h"
#include "IExternalArtworkHttpTransport.h"

#include <algorithm>

namespace vdrsuite::iptv {
namespace {
using agent::osd_json::Cursor;
constexpr std::size_t maxText = 4096;

bool skip(Cursor& c, int depth = 0) {
    if (depth > 16) return false;
    if (c.consumeNullIf()) return true;
    const bool array = c.consumeIf('[');
    if (array || c.consumeIf('{')) {
        const char end = array ? ']' : '}';
        if (c.consumeIf(end)) return true;
        std::string key;
        do {
            if (!array && (!c.string(key, maxText) || !c.consume(':'))) return false;
            if (!skip(c, depth + 1)) return false;
        } while (c.consumeIf(','));
        return c.consume(end);
    }
    bool flag;
    double number;
    std::string text;
    return c.boolean(flag) || c.number(number) || c.string(text, 64 * 1024);
}

// One flat record of an iptv-org array. Unknown and nested fields are ignored.
struct Record {
    std::map<std::string, std::string> texts;
    std::map<std::string, std::vector<std::string>> lists;
    std::set<std::string> flags;  // boolean fields that are true
    std::string take(const char* name) {
        const auto it = texts.find(name);
        return it == texts.end() ? std::string{} : std::move(it->second);
    }
    std::vector<std::string> takeList(const char* name) {
        const auto it = lists.find(name);
        return it == lists.end() ? std::vector<std::string>{} : std::move(it->second);
    }
};

bool value(Cursor& c, const std::string& key, Record& record) {
    static const std::set<std::string> texts{
        "id", "name", "channel", "feed", "country", "replaced_by", "closed", "url",
        "format", "title", "referrer", "user_agent", "quality", "site", "site_id", "lang"};
    static const std::set<std::string> lists{
        "alt_names", "categories", "languages", "broadcast_area"};
    static const std::set<std::string> flags{"is_nsfw", "is_main", "in_use"};
    if (c.consumeNullIf()) return true;
    if (texts.count(key)) return c.string(record.texts[key], maxText);
    if (flags.count(key)) {
        bool flag = false;
        if (!c.boolean(flag)) return false;
        if (flag) record.flags.insert(key);
        return true;
    }
    if (!lists.count(key)) return skip(c);
    if (!c.consume('[')) return false;
    if (c.consumeIf(']')) return true;
    auto& list = record.lists[key];
    do {
        std::string item;
        if (list.size() >= 256 || !c.string(item, maxText)) return false;
        list.push_back(std::move(item));
    } while (c.consumeIf(','));
    return c.consume(']');
}

OrgRefreshResult records(const std::string& body, std::size_t maximum,
                         const OrgCancellation& cancelled,
                         const std::function<void(Record&)>& accept) {
    Cursor c(body);
    if (!c.consume('[')) return OrgRefreshResult::invalidDocument;
    if (!c.consumeIf(']')) {
        std::size_t count = 0;
        std::string key;
        do {
            if (count % 1024 == 0 && cancelled()) return OrgRefreshResult::cancelled;
            if (++count > maximum) return OrgRefreshResult::limitExceeded;
            if (!c.consume('{')) return OrgRefreshResult::invalidDocument;
            Record record;
            if (!c.consumeIf('}')) {
                do {
                    if (!c.string(key, 64) || !c.consume(':') || !value(c, key, record))
                        return OrgRefreshResult::invalidDocument;
                } while (c.consumeIf(','));
                if (!c.consume('}')) return OrgRefreshResult::invalidDocument;
            }
            accept(record);
        } while (c.consumeIf(','));
        if (!c.consume(']')) return OrgRefreshResult::invalidDocument;
    }
    return c.finished() ? OrgRefreshResult::published : OrgRefreshResult::invalidDocument;
}

std::string fold(std::string_view name) {
    std::string out;
    bool blank = false;
    for (char ch : name) {
        if (ch == ' ' || ch == '\t') {
            blank = !out.empty();
            continue;
        }
        if (blank) out += ' ';
        blank = false;
        out += ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch + 32) : ch;
    }
    return out;
}

bool webUrl(const std::string& url) {
    return (url.rfind("http://", 0) == 0 || url.rfind("https://", 0) == 0) &&
        std::none_of(url.begin(), url.end(),
                     [](unsigned char c) { return c <= 32 || c == 127; });
}
bool headerSafe(const std::string& text) {
    return std::none_of(text.begin(), text.end(),
                        [](unsigned char c) { return c < 32 || c == 127; });
}

// Whether a record carries its required fields. Independent of any filter, so
// that a broken source stays distinguishable from an empty selection.
bool usable(OrgDocument document, const Record& r) {
    const auto has = [&](const char* name) {
        const auto it = r.texts.find(name);
        return it != r.texts.end() && !it->second.empty();
    };
    switch (document) {
    case OrgDocument::channels: return has("id") && has("name");
    case OrgDocument::feeds: return has("channel") && has("id");
    case OrgDocument::logos: return has("channel") && has("url");
    case OrgDocument::streams: return has("url");
    case OrgDocument::guides: return has("site") && has("site_id");
    }
    return false;
}
}  // namespace

struct OrgParser {
    static OrgChannel* find(OrgSnapshot& s, const std::string& id) {
        const auto it = std::lower_bound(s.channels_.begin(), s.channels_.end(), id,
            [](const OrgChannel& c, const std::string& key) { return c.id < key; });
        return it != s.channels_.end() && it->id == id ? &*it : nullptr;
    }

    static void channel(OrgSnapshot& s, Record& r, const OrgOptions& options) {
        OrgChannel c;
        c.id = r.take("id");
        c.name = r.take("name");
        if (c.id.empty() || c.name.empty() || c.id.find('@') != std::string::npos) {
            ++s.rejected_;
            return;
        }
        c.country = r.take("country");
        c.nsfw = r.flags.count("is_nsfw") != 0;
        if ((!options.countries.empty() && !options.countries.count(c.country)) ||
            (c.nsfw && !options.includeNsfw)) return;
        c.replacedBy = r.take("replaced_by");
        c.closed = !r.take("closed").empty();
        c.altNames = r.takeList("alt_names");
        c.categories = r.takeList("categories");
        s.channels_.push_back(std::move(c));
    }

    // Sorting once keeps lookups logarithmic without a second index. A repeated
    // upstream ID is ambiguous, so none of its records is retained.
    static void index(OrgSnapshot& s) {
        auto& all = s.channels_;
        std::sort(all.begin(), all.end(),
                  [](const OrgChannel& a, const OrgChannel& b) { return a.id < b.id; });
        std::size_t kept = 0;
        for (std::size_t i = 0, end = 0; i < all.size(); i = end) {
            for (end = i + 1; end < all.size() && all[end].id == all[i].id;) ++end;
            if (end - i > 1) {
                s.rejected_ += end - i;
                continue;
            }
            if (kept != i) all[kept] = std::move(all[i]);
            ++kept;
        }
        all.resize(kept);
        for (std::size_t i = 0; i < all.size(); ++i) {
            std::set<std::string> keys{fold(all[i].name)};
            for (const auto& alias : all[i].altNames) keys.insert(fold(alias));
            for (const auto& key : keys)
                if (!key.empty()) s.names_.emplace(key, i);
        }
    }

    // As for channels: a repeated feed ID is ambiguous, whatever the order.
    static void indexFeeds(OrgSnapshot& s) {
        for (auto& c : s.channels_) {
            std::set<std::string> seen;
            for (const auto& f : c.feeds)
                if (!seen.insert(f.id).second) c.ambiguousFeeds.insert(f.id);
            if (c.ambiguousFeeds.empty()) continue;
            const auto end = std::remove_if(c.feeds.begin(), c.feeds.end(),
                [&](const OrgFeed& f) { return c.ambiguousFeeds.count(f.id) != 0; });
            s.rejected_ += static_cast<std::size_t>(c.feeds.end() - end);
            c.feeds.erase(end, c.feeds.end());
        }
    }

    static void attach(OrgSnapshot& s, OrgDocument document, Record& r) {
        const auto id = r.take("channel");
        if (id.empty()) return;  // unassigned upstream stream or guide
        auto* c = find(s, id);
        if (!c) return;  // filtered or unknown channel
        if (document != OrgDocument::feeds && c->ambiguousFeeds.count(r.texts["feed"])) {
            ++s.rejected_;
            return;
        }
        if (document == OrgDocument::feeds) {
            OrgFeed f;
            f.id = r.take("id");
            if (f.id.empty()) {
                ++s.rejected_;
                return;
            }
            f.name = r.take("name");
            f.altNames = r.takeList("alt_names");
            f.languages = r.takeList("languages");
            f.broadcastArea = r.takeList("broadcast_area");
            f.main = r.flags.count("is_main") != 0;
            c->feeds.push_back(std::move(f));
        } else if (document == OrgDocument::logos) {
            OrgLogo l{r.take("feed"), r.take("url"), r.take("format"),
                      r.flags.count("in_use") != 0};
            if (webUrl(l.url)) c->logos.push_back(std::move(l));
            else ++s.rejected_;
        } else if (document == OrgDocument::streams) {
            OrgStream t{r.take("feed"), r.take("title"), r.take("url"),
                        r.take("referrer"), r.take("user_agent"), r.take("quality")};
            if (webUrl(t.url) && headerSafe(t.referrer) && headerSafe(t.userAgent))
                c->streams.push_back(std::move(t));
            else ++s.rejected_;
        } else {
            OrgGuide g{r.take("feed"), r.take("site"), r.take("site_id"), r.take("lang")};
            if (!g.site.empty() && !g.siteId.empty()) c->guides.push_back(std::move(g));
            else ++s.rejected_;
        }
    }
};

bool OrgOptions::wants(OrgDocument document) const {
    if (document == OrgDocument::logos) return logos;
    if (document == OrgDocument::streams) return streams;
    if (document == OrgDocument::guides) return guides;
    return true;
}

const OrgChannel* OrgSnapshot::channel(std::string_view id) const {
    const auto it = std::lower_bound(channels_.begin(), channels_.end(), id,
        [](const OrgChannel& c, std::string_view key) { return c.id < key; });
    return it != channels_.end() && it->id == id ? &*it : nullptr;
}

OrgXmltvMatch OrgSnapshot::xmltv(std::string_view id) const {
    const auto at = id.find('@');
    OrgXmltvMatch match;
    match.channel = channel(id.substr(0, at));
    if (!match.channel || at == std::string_view::npos) return match;
    const auto feed = id.substr(at + 1);
    for (const auto& f : match.channel->feeds)
        if (f.id == feed) match.feed = &f;
    match.ambiguousFeed = match.channel->ambiguousFeeds.count(std::string(feed)) != 0;
    match.unknownFeed = !match.feed && !match.ambiguousFeed;
    return match;
}

OrgXmltvMatch OrgSnapshot::replacement(std::string_view id) const {
    const auto at=id.find('@');
    const auto* original=channel(id.substr(0,at));
    if(!original||original->replacedBy.empty()||original->country.empty())return {};
    const auto* current=original;
    std::set<std::string> seen;
    for(unsigned depth=0;depth<16;++depth) {
        if(!seen.insert(current->id).second)return {};
        if(at!=std::string_view::npos&&current->ambiguousFeeds.count(std::string(id.substr(at+1))))return {};
        if(current->replacedBy.empty()) {
            if(current->closed)return {};
            auto key=current->id;
            if(at!=std::string_view::npos)key+=std::string(id.substr(at));
            auto target=xmltv(key);
            return target.unknownFeed||target.ambiguousFeed?OrgXmltvMatch{}:target;
        }
        current=channel(current->replacedBy);
        if(!current||current->country!=original->country)return {};
    }
    return {};
}

std::vector<const OrgChannel*> OrgSnapshot::named(std::string_view name,
                                                  std::string_view country) const {
    std::vector<const OrgChannel*> result;
    const auto range = names_.equal_range(fold(name));
    for (auto it = range.first; it != range.second; ++it)
        if (country.empty() || channels_[it->second].country == country)
            result.push_back(&channels_[it->second]);
    return result;
}

const OrgLogo* OrgSnapshot::logo(const OrgChannel& channel, std::string_view feed) {
    const OrgLogo* general = nullptr;
    for (const auto& l : channel.logos) {
        if (!l.inUse) continue;
        if (l.feed == feed) return &l;
        if (l.feed.empty() && !general) general = &l;
    }
    return general;
}

OrgRefreshResult orgLogoIndex(const std::string& body, const OrgSnapshot& snapshot,
                              const OrgCancellation& cancellation,
                              std::map<std::string, std::string>& index) {
    const OrgOptions limits;
    if (body.size() > limits.maxDocumentBytes) return OrgRefreshResult::limitExceeded;
    std::size_t total = 0, complete = 0;
    const auto result = records(body, limits.maxRecords,
        [&] { return cancellation && cancellation(); }, [&](Record& r) {
            ++total;
            if (!usable(OrgDocument::logos, r)) return;
            ++complete;
            const auto channel = r.take("channel"), feed = r.take("feed"), url = r.take("url");
            if (r.flags.count("in_use") && webUrl(url) && snapshot.channel(channel))
                index.emplace(feed.empty() ? channel : channel + '@' + feed, url);
        });
    if (result != OrgRefreshResult::published) return result;
    if (!total) return OrgRefreshResult::emptyCatalog;
    return complete ? result : OrgRefreshResult::invalidDocument;
}

OrgRefreshResult OrgCatalog::refresh(const OrgReader& reader, const OrgOptions& options,
                                     const OrgCancellation& cancellation) {
    std::uint64_t ticket = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        ticket = ++sequence_;
    }
    const auto stale = [&] {
        std::lock_guard<std::mutex> lock(mutex_);
        return ticket != sequence_;
    };
    const OrgCancellation stopped = [&] {
        try { return stale() || (cancellation && cancellation()); }
        catch (...) { return true; }
    };
    const auto failure = [&](OrgRefreshResult result) {
        return stale() ? OrgRefreshResult::stale : result;
    };
    if (!reader) return OrgRefreshResult::readError;
    try {
        auto next = std::make_shared<OrgSnapshot>();
        for (std::size_t i = 0; i < orgDocumentCount; ++i) {
            const auto document = static_cast<OrgDocument>(i);
            if (!options.wants(document)) continue;
            if (stopped()) return failure(OrgRefreshResult::cancelled);
            std::string body;  // released before the next document is read
            auto result = reader(document, body);
            if (result != OrgRefreshResult::published) return failure(result);
            if (body.size() > options.maxDocumentBytes)
                return failure(OrgRefreshResult::limitExceeded);
            std::size_t total = 0, complete = 0;
            result = records(body, options.maxRecords, stopped, [&](Record& r) {
                ++total;
                if (usable(document, r)) ++complete;
                if (document == OrgDocument::channels) OrgParser::channel(*next, r, options);
                else OrgParser::attach(*next, document, r);
            });
            if (result != OrgRefreshResult::published) return failure(result);
            // Judged on the unfiltered source, never on the retained records.
            if (!total) return failure(OrgRefreshResult::emptyCatalog);
            if (!complete) return failure(OrgRefreshResult::invalidDocument);
            if (document == OrgDocument::channels) OrgParser::index(*next);
            if (document == OrgDocument::feeds) OrgParser::indexFeeds(*next);
        }
        if (stopped()) return failure(OrgRefreshResult::cancelled);
        std::lock_guard<std::mutex> lock(mutex_);
        if (ticket != sequence_) return OrgRefreshResult::stale;
        snapshot_ = std::move(next);
        return OrgRefreshResult::published;
    } catch (...) {
        return failure(OrgRefreshResult::readError);
    }
}

void OrgCatalog::cancel() {
    std::lock_guard<std::mutex> lock(mutex_);
    ++sequence_;
}

std::shared_ptr<const OrgSnapshot> OrgCatalog::snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return snapshot_;
}

OrgConditionalReader iptvOrgConditionalHttpReader(IExternalArtworkHttpTransport& transport, std::string baseUrl) {
    while (!baseUrl.empty() && baseUrl.back() == '/') baseUrl.pop_back();
    return [&transport, baseUrl](OrgDocument document, const OrgValidators& known, std::string& body, OrgValidators& received) {
        received = {};
        ExternalArtworkHttpRequest request;
        request.url = baseUrl + '/' + orgDocumentNames[static_cast<std::size_t>(document)];
        request.accept = "application/json";
        request.connectTimeoutMs = 10000;
        request.totalTimeoutMs = 30000;
        request.maximumResponseBytes = 32U * 1024U * 1024U;
        if (safeHttpETag(known.etag)) request.ifNoneMatch = known.etag;
        if (safeHttpValidator(known.lastModified)) request.ifModifiedSince = known.lastModified;
        auto response = transport.perform(request);
        if (!response.transportError && response.statusCode == 304 &&
            (!request.ifNoneMatch.empty() || !request.ifModifiedSince.empty()))
            return OrgRefreshResult::notModified;
        if (response.transportError || response.statusCode != 200) return OrgRefreshResult::readError;
        if (safeHttpETag(response.etag)) received.etag = std::move(response.etag);
        if (safeHttpValidator(response.lastModified)) received.lastModified = std::move(response.lastModified);
        body = std::move(response.body);
        return OrgRefreshResult::published;
    };
}

OrgReader iptvOrgHttpReader(IExternalArtworkHttpTransport& transport, std::string baseUrl) {
    return [reader = iptvOrgConditionalHttpReader(transport, std::move(baseUrl))](OrgDocument document, std::string& body) {
        OrgValidators received;
        return reader(document, {}, body, received);
    };
}
}  // namespace vdrsuite::iptv
