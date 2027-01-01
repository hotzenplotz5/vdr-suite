#include "IptvLiveHttpInput.h"
#include "M3uHttpTransfer.h"

#include <curl/curl.h>
#include <algorithm>
#include <atomic>
#include <array>
#include <cstring>
#include <openssl/evp.h>
#include <openssl/crypto.h>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace vdrsuite::iptv {
namespace {

enum class Result { pending, streaming, complete, tlsFailed, httpFailed, hlsEmpty, hlsUnsupported, hlsNotFinite, hlsSeekUnavailable, cancelled };
enum class Transfer { detect, playlist, key, init, segment, direct };
constexpr std::size_t MaxPlaylistBytes = 2 * 1024 * 1024;
constexpr std::size_t TsPacketBytes = 188;

bool matchesPrefix(std::string_view value, std::string_view expected) {
    return expected.substr(0, std::min(value.size(), expected.size())) ==
        value.substr(0, std::min(value.size(), expected.size()));
}

bool starts(std::string_view value, std::string_view prefix) {
    return value.substr(0, prefix.size()) == prefix;
}

bool number(std::string_view value, std::uint64_t& result) {
    if (value.empty()) return false;
    const auto parsed = std::from_chars(value.data(), value.data()+value.size(), result);
    return parsed.ec == std::errc{} && parsed.ptr == value.data()+value.size();
}

// EXTINF's decimal seconds are source declarations. Retain exact
// microseconds when representable, never substitute TARGETDURATION.
std::optional<std::uint64_t> extinfMicroseconds(std::string_view value) {
    value = value.substr(0, value.find(','));
    const auto dot = value.find('.');
    std::uint64_t seconds = 0, fraction = 0;
    if (!number(value.substr(0, dot), seconds)) return {};
    if (dot != value.npos) {
        const auto digits = value.substr(dot+1);
        if (digits.empty() || digits.size() > 6 || !number(digits, fraction)) return {};
        for (auto n = digits.size(); n < 6; ++n) fraction *= 10;
    }
    if (seconds > (std::numeric_limits<std::uint64_t>::max()-fraction)/1000000) return {};
    const auto total = seconds*1000000+fraction;
    return total ? std::optional<std::uint64_t>(total) : std::nullopt;
}

using Block = std::array<unsigned char, 16>;

struct KeySpec {
    std::string uri;
    std::optional<Block> iv;
};

// RFC 8216 identity keys. Quoted URI values may themselves contain commas.
std::optional<KeySpec> parseKey(std::string_view attrs) {
    KeySpec key;
    bool method = false, format = false, versions = false;
    while (!attrs.empty()) {
        const auto eq = attrs.find('=');
        if (!eq || eq == attrs.npos) return {};
        const auto name = attrs.substr(0, eq);
        attrs.remove_prefix(eq + 1);
        const bool quoted = starts(attrs, "\"");
        if (quoted) attrs.remove_prefix(1);
        const auto end = attrs.find(quoted ? '"' : ',');
        if (quoted && end == attrs.npos) return {};
        const auto value = attrs.substr(0, end);
        if (value.empty() || value.find('\0') != value.npos) return {};
        attrs.remove_prefix(value.size() + (quoted ? 1 : 0));
        if (!attrs.empty()) {
            if (attrs.front() != ',' || attrs.size() == 1) return {};
            attrs.remove_prefix(1);
        }
        if (name == "METHOD" && !method && !quoted && value == "AES-128") method = true;
        else if (name == "URI" && quoted && key.uri.empty()) key.uri = std::string(value);
        else if (name == "KEYFORMAT" && quoted && !format && value == "identity") format = true;
        else if (name == "KEYFORMATVERSIONS" && quoted && !versions && value == "1") versions = true;
        else if (name == "IV" && !quoted && !key.iv && value.size() > 2 && value.size() <= 34 &&
                 (starts(value, "0x") || starts(value, "0X"))) {
            Block iv{};
            for (std::size_t i = 2; i < value.size(); ++i) {
                unsigned int digit = 0;
                if (std::from_chars(value.data()+i, value.data()+i+1, digit, 16).ec != std::errc{}) return {};
                const auto shift = value.size()-1-i;
                iv[15-shift/2] |= static_cast<unsigned char>(digit << (4*(shift%2)));
            }
            key.iv = iv;
        } else return {};
    }
    if (!method || key.uri.empty()) return {};
    return key;
}

struct Segment {
    std::string uri;
    std::shared_ptr<const KeySpec> key;
    std::optional<std::uint64_t> durationMicroseconds;
};

struct Variant {
    std::string uri;
    std::uint64_t width = 0, height = 0, bandwidth = 0;
    bool audioOnly = false;
};

// Read only top-level attributes. A quoted CODECS list can itself contain commas.
Variant variantInfo(std::string_view attrs) {
    Variant v;
    while (!attrs.empty()) {
        const auto eq = attrs.find('=');
        if (eq == attrs.npos) break;
        const auto name = attrs.substr(0, eq);
        attrs.remove_prefix(eq+1);
        const bool quoted = starts(attrs, "\"");
        if (quoted) attrs.remove_prefix(1);
        const auto end = attrs.find(quoted ? '"' : ',');
        if (quoted && end == attrs.npos) break;
        const auto value = attrs.substr(0, end);
        attrs.remove_prefix(value.size() + (quoted ? 1 : 0));
        if (name == "RESOLUTION") {
            const auto x = value.find('x');
            std::uint64_t w = 0, h = 0;
            if (x != value.npos && number(value.substr(0,x), w) && number(value.substr(x+1), h) && w && h) {
                v.width = w;
                v.height = h;
            }
        } else if (name == "BANDWIDTH") {
            std::uint64_t rate = 0;
            if (number(value, rate)) v.bandwidth = rate;
        } else if (name == "CODECS" && value.find(',') == value.npos) {
            v.audioOnly = starts(value,"mp4a") || starts(value,"ac-3") ||
                starts(value,"ec-3") || starts(value,"opus");
        }
        if (attrs.empty() || attrs.front() != ',') break;
        attrs.remove_prefix(1);
    }
    return v;
}

struct Quality {
    int width = 0, height = 0, preferred = 0;

    bool fits(const Variant& v) const {
        return (width <= 0 || v.width <= static_cast<std::uint64_t>(width)) &&
            (height <= 0 || v.height <= static_cast<std::uint64_t>(height)) &&
            (preferred <= 0 || v.height <= static_cast<std::uint64_t>(preferred));
    }

    bool prefer(const Variant& a, const Variant& b) const {
        if (b.uri.empty()) return true;
        const bool aAudio = a.audioOnly && !a.height, bAudio = b.audioOnly && !b.height;
        if (aAudio != bAudio) return !aAudio;
        if (!a.height || !b.height) return a.height > b.height;
        if (fits(a) != fits(b)) return fits(a);
        // Prefer the largest fitting rendition. If all exceed the preference,
        // select the smallest available video for the existing adaptation path.
        if (a.height != b.height) return fits(a) ? a.height > b.height : a.height < b.height;
        if (a.width != b.width) return fits(a) ? a.width > b.width : a.width < b.width;
        return a.bandwidth > b.bandwidth;
    }
};

struct Playlist {
    std::string variant;
    std::string initUri;
    std::vector<Segment> segments;
    std::uint64_t sequence = 0;
    std::uint64_t duration = 0;
    bool ended = false;
    bool independent = false;
};

// Classic clear or AES-128 full-segment MPEG-TS HLS. Other profiles are still
// unsupported, rather than passing their private URLs to an external demuxer.
std::optional<Playlist> parsePlaylist(std::string_view text, const Quality& quality, bool finiteVod = false) {
    Variant candidate, selected;
    if (starts(text, "\xef\xbb\xbf")) text.remove_prefix(3);
    Playlist out;
    std::shared_ptr<const KeySpec> key;
    std::optional<std::uint64_t> segmentDuration;
    bool first = true, segmentPending = false, variantPending = false;
    bool master = false, media = false;
    while (!text.empty()) {
        const auto newline = text.find('\n');
        auto line = text.substr(0, newline);
        text = newline == std::string_view::npos ? std::string_view{} : text.substr(newline+1);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (first) {
            first = false;
            if (line != "#EXTM3U") return {};
            continue;
        }
        if (line.empty()) continue;
        // A finite linear presentation must not silently begin at a delta
        // window or concatenate discontinuous timelines. Other modes keep
        // their existing parsing exactly as before. Separate audio renditions
        // require their own synchronized owner and are outside this slice.
        if (finiteVod &&
            (line == "#EXT-X-DISCONTINUITY" || starts(line, "#EXT-X-DISCONTINUITY-SEQUENCE:") ||
             starts(line, "#EXT-X-SKIP:") ||
             (starts(line, "#EXT-X-MEDIA:") && line.find("TYPE=AUDIO") != line.npos &&
              line.find("URI=") != line.npos) ||
             (out.ended && (line.front() != '#' || starts(line, "#EXTINF:"))))) return {};
        if (line == "#EXT-X-INDEPENDENT-SEGMENTS") {
            out.independent = true;
        } else if (starts(line, "#EXT-X-STREAM-INF:")) {
            if (media || variantPending) return {};
            master = true;
            candidate = variantInfo(line.substr(std::string_view("#EXT-X-STREAM-INF:").size()));
            variantPending = true;
        } else if (starts(line, "#EXT-X-TARGETDURATION:")) {
            if (master || !number(line.substr(22), out.duration) ||
                out.duration > static_cast<std::uint64_t>(std::chrono::milliseconds::max().count()/1000))
                return {};
            media = true;
        } else if (starts(line, "#EXT-X-MEDIA-SEQUENCE:")) {
            if (master || !out.segments.empty() || !number(line.substr(22), out.sequence)) return {};
            media = true;
        } else if (starts(line, "#EXTINF:")) {
            if (master || segmentPending) return {};
            media = true;
            segmentPending = true;
            if (finiteVod) segmentDuration = extinfMicroseconds(line.substr(8));
        } else if (line == "#EXT-X-ENDLIST") {
            if (master || (finiteVod && (segmentPending || out.ended))) return {};
            out.ended = true;
        } else if (starts(line, "#EXT-X-KEY:")) {
            if (master) return {};
            media = true;
            if (line == "#EXT-X-KEY:METHOD=NONE") key.reset();
            else {
                auto spec = parseKey(line.substr(11));
                if (!spec) return {};
                key = std::make_shared<KeySpec>(std::move(*spec));
            }
        } else if (starts(line, "#EXT-X-MAP:")) {
            // One whole initialization section for a multiplexed rendition.
            constexpr std::string_view tag = "#EXT-X-MAP:URI=\"";
            if (master || key || !starts(line, tag) || line.back() != '"' ||
                line.size() <= tag.size()+1) return {};
            const auto uri = line.substr(tag.size(), line.size()-tag.size()-1);
            if (uri.find('"') != uri.npos || uri.find('\0') != uri.npos ||
                (out.initUri.empty() && !out.segments.empty()) ||
                (!out.initUri.empty() && uri != out.initUri)) return {};
            out.initUri = std::string(uri);
            media = true;
        } else if (starts(line, "#EXT-X-BYTERANGE:") ||
                   starts(line, "#EXT-X-PART:") || line == "#EXT-X-I-FRAMES-ONLY" ||
                   line == "#EXT-X-GAP" || starts(line, "#EXT-X-SESSION-KEY:")) {
            return {};
        } else if (line.front() != '#') {
            if (line.find('\0') != std::string_view::npos) return {};
            if (variantPending) {
                candidate.uri = std::string(line);
                if (quality.prefer(candidate, selected)) selected = std::move(candidate);
                variantPending = false;
            } else if (segmentPending) {
                out.segments.push_back({std::string(line), key, segmentDuration});
                segmentPending = false;
            } else return {};
        }
    }
    if (first || segmentPending || variantPending) return {};
    if (master) out.variant = std::move(selected.uri);
    if (master) return !out.variant.empty() && !media ? std::optional<Playlist>(std::move(out)) : std::nullopt;
    if (!media || (!out.duration && !out.segments.empty()) || out.sequence > std::numeric_limits<std::uint64_t>::max() - out.segments.size())
        return {};
    return out;
}

std::string urlPart(CURLU* url, CURLUPart part) {
    char* value = nullptr;
    if (curl_url_get(url, part, &value, 0) != CURLUE_OK) return {};
    std::unique_ptr<char, decltype(&curl_free)> owned(value, curl_free);
    return value;
}

// Resolve against the effective (possibly redirected) playlist URI. Never
// inherit userinfo into an absolute/network-path reference to another origin.
std::string resolveUrl(const std::string& base, const std::string& reference) {
    std::unique_ptr<CURLU, decltype(&curl_url_cleanup)> url(curl_url(), curl_url_cleanup);
    if (!url || curl_url_set(url.get(), CURLUPART_URL, base.c_str(), 0) != CURLUE_OK) return {};
    const auto scheme = urlPart(url.get(), CURLUPART_SCHEME);
    const auto host = urlPart(url.get(), CURLUPART_HOST);
    const auto port = urlPart(url.get(), CURLUPART_PORT);
    const auto user = urlPart(url.get(), CURLUPART_USER);
    const auto password = urlPart(url.get(), CURLUPART_PASSWORD);
    if (curl_url_set(url.get(), CURLUPART_USER, nullptr, 0) != CURLUE_OK ||
        curl_url_set(url.get(), CURLUPART_PASSWORD, nullptr, 0) != CURLUE_OK ||
        curl_url_set(url.get(), CURLUPART_URL, reference.c_str(), 0) != CURLUE_OK) return {};
    const auto nextScheme = urlPart(url.get(), CURLUPART_SCHEME);
    if (nextScheme != "http" && nextScheme != "https") return {};
    // Owned relative paths inherit URL userinfo on the same origin only.
    // Explicit absolute URI userinfo belongs to that URI, not to the base.
    const auto colon = reference.find(':');
    const auto delimiter = reference.find_first_of("/?#");
    const bool relative = !starts(reference, "//") &&
        (colon == std::string::npos || (delimiter != std::string::npos && colon > delimiter));
    if (relative && scheme == nextScheme && host == urlPart(url.get(), CURLUPART_HOST) &&
        port == urlPart(url.get(), CURLUPART_PORT)) {
        if (!user.empty() && curl_url_set(url.get(), CURLUPART_USER, user.c_str(), 0) != CURLUE_OK) return {};
        if (!password.empty() && curl_url_set(url.get(), CURLUPART_PASSWORD, password.c_str(), 0) != CURLUE_OK) return {};
    }
    return urlPart(url.get(), CURLUPART_URL);
}

} // namespace

struct IptvLiveHttpInput::State {
    Quality quality;
    bool finiteVod = false;
    std::optional<Seek> seek;
    std::mutex metadataMutex;
    std::optional<IptvFiniteVodInfo> vodInfo;
    int readFd = -1;
    int writeFd = -1;
    std::atomic<bool> cancelled{false};
    std::atomic<bool> fragmented{false};
    std::atomic<std::chrono::steady_clock::duration::rep> lastSent{0};
    std::atomic<Result> result{Result::pending};
    std::thread transfer;
    CURL* handle = nullptr; // used only in transfer thread
    std::string prefix;
    std::string playlistBytes;
    Transfer mode = Transfer::detect;
    std::size_t segmentBytes = 0;
    struct Secret {
        Block bytes{};
        std::size_t used = 0;
        ~Secret() { clear(); }
        void clear() { OPENSSL_cleanse(bytes.data(), bytes.size()); used = 0; }
    } secret;
    std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)> cipher{nullptr, EVP_CIPHER_CTX_free};
    std::mutex waitMutex;
    std::condition_variable wake;

    ~State() {
        { std::lock_guard<std::mutex> lock(waitMutex); cancelled = true; }
        wake.notify_all();
        if (writeFd >= 0) ::shutdown(writeFd, SHUT_RDWR);
        if (transfer.joinable()) transfer.join();
        if (readFd >= 0) ::close(readFd);
        if (writeFd >= 0) ::close(writeFd);
    }

    bool sendBytes(const char* data, std::size_t count) {
        while (count && !cancelled.load()) {
            const auto sent = ::send(writeFd, data, count, MSG_NOSIGNAL | MSG_DONTWAIT);
            if (sent > 0) {
                lastSent.store(std::chrono::steady_clock::now().time_since_epoch().count());
                data += sent;
                count -= static_cast<std::size_t>(sent);
            } else if (sent < 0 && errno == EINTR) {
                continue;
            } else if (sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
                pollfd fd{writeFd, POLLOUT, 0};
                const auto ready = ::poll(&fd, 1, 100);
                if (ready > 0 && (fd.revents & (POLLERR | POLLHUP | POLLNVAL))) return false;
                if (ready < 0 && errno != EINTR) return false;
            } else {
                return false;
            }
        }
        return count == 0;
    }

    bool appendPlaylist(const char* data, std::size_t bytes) {
        if (bytes > MaxPlaylistBytes - playlistBytes.size()) return false;
        playlistBytes.append(data, bytes);
        return true;
    }

    bool receivePayload(const char* data, std::size_t bytes) {
        if (mode == Transfer::detect) {
            constexpr std::string_view hls = "#EXTM3U";
            constexpr std::string_view withBom = "\xef\xbb\xbf#EXTM3U";
            while (bytes && mode == Transfer::detect) {
                prefix += *data++; --bytes;
                if (prefix == hls || prefix == withBom) {
                    mode = Transfer::playlist;
                    playlistBytes = std::move(prefix);
                    prefix.clear();
                } else if (!matchesPrefix(prefix, hls) && !matchesPrefix(prefix, withBom)) {
                    if (finiteVod) {
                        result = Result::hlsUnsupported;
                        return false;
                    }
                    mode = Transfer::direct;
                    result = Result::streaming;
                    if (!sendBytes(prefix.data(), prefix.size())) return false;
                    prefix.clear();
                }
            }
        }
        if (mode == Transfer::playlist) return appendPlaylist(data, bytes);
        if (mode == Transfer::direct) return sendBytes(data, bytes);
        if (mode == Transfer::key) {
            if (bytes > secret.bytes.size()-secret.used) return false;
            std::memcpy(secret.bytes.data()+secret.used, data, bytes);
            secret.used += bytes;
            return true;
        }
        if (mode == Transfer::init) return appendPlaylist(data, bytes);
        if (mode == Transfer::segment) {
            if (!cipher) return emitMedia(data, bytes);
            std::array<unsigned char, CURL_MAX_WRITE_SIZE + EVP_MAX_BLOCK_LENGTH> plain;
            int n = 0;
            if (bytes > CURL_MAX_WRITE_SIZE || EVP_DecryptUpdate(cipher.get(), plain.data(), &n,
                    reinterpret_cast<const unsigned char*>(data), static_cast<int>(bytes)) != 1) return false;
            return emitMedia(reinterpret_cast<const char*>(plain.data()), static_cast<std::size_t>(n));
        }
        return true; // incomplete detection prefix
    }

    bool emitMedia(const char* data, std::size_t bytes) {
        if (fragmented.load()) {
            segmentBytes += bytes;
            if (bytes) result = Result::streaming;
            return sendBytes(data, bytes);
        }
        // Validate TS packet sync at every packet boundary, including
        // split curl callbacks, before sending those bytes to the worker.
        for (std::size_t pos = (TsPacketBytes-segmentBytes%TsPacketBytes)%TsPacketBytes;
             pos < bytes; pos += TsPacketBytes) {
            if (static_cast<unsigned char>(data[pos]) != 0x47) {
                result = Result::hlsUnsupported;
                return false;
            }
        }
        segmentBytes += bytes;
        if (bytes) result = Result::streaming;
        return sendBytes(data, bytes);
    }

    static std::size_t receive(char* data, std::size_t size, std::size_t count,
                               void* opaque) noexcept {
        auto& self = *static_cast<State*>(opaque);
        if (self.cancelled.load() || (size && count > std::numeric_limits<std::size_t>::max() / size))
            return 0;
        const auto bytes = size * count;
        long status = 0;
        curl_easy_getinfo(self.handle, CURLINFO_RESPONSE_CODE, &status);
        // Ignore intermediate redirect bodies; never feed an HTTP error page.
        if (status >= 300 && status < 400) return bytes;
        if (status < 200 || status >= 300) return 0;
        // A finite owner requests whole objects, never byte ranges. An
        // unsolicited partial response cannot establish full delivery.
        if (self.finiteVod && status != 200) return 0;
        try { return self.receivePayload(data, bytes) ? bytes : 0; }
        catch (...) { return 0; }
    }

    static int progress(void* opaque, curl_off_t, curl_off_t, curl_off_t, curl_off_t) noexcept {
        return static_cast<State*>(opaque)->cancelled.load() ? 1 : 0;
    }

    bool fetch(const std::string& locator, Transfer transferMode, std::string& effectiveUrl) {
        if (cancelled.load() || locator.empty()) return false;
        mode = transferMode;
        prefix.clear();
        playlistBytes.clear();
        segmentBytes = 0;
        curl_easy_reset(handle); // preserve curl's connection cache, reset request-specific options
        const auto set = [&](CURLoption option, auto value) {
            return curl_easy_setopt(handle, option, value) == CURLE_OK;
        };
        // One and the same private HTTP policy for initial stream, master,
        // media playlist, and every segment, including redirects.
        if (!http_detail::configure(handle, locator) ||
            !set(CURLOPT_HTTPAUTH, static_cast<long>(CURLAUTH_BASIC)) ||
            !set(CURLOPT_LOW_SPEED_LIMIT, 1L) || !set(CURLOPT_LOW_SPEED_TIME, 5L) ||
            !set(CURLOPT_FAILONERROR, 1L) ||
            !set(CURLOPT_WRITEFUNCTION, receive) || !set(CURLOPT_WRITEDATA, this) ||
            !set(CURLOPT_NOPROGRESS, 0L) ||
            !set(CURLOPT_XFERINFOFUNCTION, progress) || !set(CURLOPT_XFERINFODATA, this)) return false;
        // Bind userinfo to this transfer explicitly. Reset above prevents
        // credentials from persisting into a different segment origin.
        if (locator.find('@') != std::string::npos) {
            std::unique_ptr<CURLU, decltype(&curl_url_cleanup)> url(curl_url(), curl_url_cleanup);
            if (!url || curl_url_set(url.get(), CURLUPART_URL, locator.c_str(), 0) != CURLUE_OK) return false;
            for (const auto part : {CURLUPART_USER, CURLUPART_PASSWORD}) {
                char* decoded = nullptr;
                const auto code = curl_url_get(url.get(), part, &decoded, CURLU_URLDECODE);
                if (code == CURLUE_NO_USER || code == CURLUE_NO_PASSWORD) continue;
                if (code != CURLUE_OK) return false;
                std::unique_ptr<char, decltype(&curl_free)> owned(decoded, curl_free);
                if (!set(part == CURLUPART_USER ? CURLOPT_USERNAME : CURLOPT_PASSWORD, decoded)) return false;
            }
        }
        const auto transferResult = curl_easy_perform(handle);
        if (transferResult == CURLE_PEER_FAILED_VERIFICATION) result = Result::tlsFailed;
        if (transferResult != CURLE_OK) return false;
        long status = 0;
        char* effective = nullptr;
        if (curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &status) != CURLE_OK ||
            status < 200 || status >= 300 || (finiteVod && status != 200) ||
            curl_easy_getinfo(handle, CURLINFO_EFFECTIVE_URL, &effective) != CURLE_OK || !effective) return false;
        // Some curl versions redact userinfo from EFFECTIVE_URL. Preserve
        // the supplied base for relative paths only when no redirect occurred.
        long redirects = 0;
        if (curl_easy_getinfo(handle, CURLINFO_REDIRECT_COUNT, &redirects) != CURLE_OK) return false;
        effectiveUrl = redirects == 0 ? locator : effective;
        if (mode == Transfer::key) return secret.used == secret.bytes.size();
        if (mode == Transfer::segment && cipher) {
            Block tail{};
            int n = 0;
            if (EVP_DecryptFinal_ex(cipher.get(), tail.data(), &n) != 1 ||
                !emitMedia(reinterpret_cast<const char*>(tail.data()), static_cast<std::size_t>(n))) return false;
            cipher.reset();
        }
        if (mode == Transfer::segment && (!segmentBytes || (!fragmented.load() && segmentBytes % TsPacketBytes))) {
            result = Result::hlsUnsupported;
            return false;
        }
        return true;
    }

    bool unsupported() {
        result = Result::hlsUnsupported;
        return false;
    }

    bool followHls(std::string requestUrl, std::string playlistUrl) {
        using Clock = std::chrono::steady_clock;
        auto requested = Clock::now();
        auto parsed = parsePlaylist(playlistBytes, quality, finiteVod);
        if (!parsed) return unsupported();
        const bool masterIndependent=parsed->independent;
        if (!parsed->variant.empty()) {
            requestUrl = resolveUrl(playlistUrl, parsed->variant);
            requested = Clock::now();
            if (!fetch(requestUrl, Transfer::playlist, playlistUrl)) return false;
            parsed = parsePlaylist(playlistBytes, quality, finiteVod);
            if (!parsed || !parsed->variant.empty()) return unsupported();
        }

        std::uint64_t selected=parsed->sequence;
        if (finiteVod) {
            if (!parsed->ended) {
                result = Result::hlsNotFinite;
                return false;
            }
            if (parsed->segments.empty()) {
                result = Result::hlsEmpty;
                return false;
            }
            IptvFiniteVodInfo info;
            info.firstMediaSequence = parsed->sequence;
            info.segmentCount = parsed->segments.size();
            info.fragmentedMp4 = !parsed->initUri.empty();
            info.independentSegments=masterIndependent||parsed->independent;
            info.selectedMediaSequence=parsed->sequence;
            // Bind the resolved rendition location and exact media manifest.
            // Neither the location nor its fingerprint leaves the input API.
            const auto identity=playlistUrl+'\0'+playlistBytes;
            unsigned digestSize=0;
            IptvVodManifestFingerprint fingerprint{};
            if(EVP_Digest(identity.data(),identity.size(),fingerprint.data(),
                &digestSize,EVP_sha256(),nullptr)==1&&digestSize==fingerprint.size())
                info.manifestFingerprint=fingerprint;
            info.declaredDurationMicroseconds = 0;
            for (const auto& segment : parsed->segments) {
                if (!segment.durationMicroseconds ||
                    *segment.durationMicroseconds > std::numeric_limits<std::uint64_t>::max()-*info.declaredDurationMicroseconds) {
                    info.declaredDurationMicroseconds.reset();
                    break;
                }
                *info.declaredDurationMicroseconds += *segment.durationMicroseconds;
            }
            if(seek){
                if(!info.independentSegments||!info.manifestFingerprint||*info.manifestFingerprint!=seek->manifest||
                    !info.declaredDurationMicroseconds||seek->target>=*info.declaredDurationMicroseconds){
                    result=Result::hlsSeekUnavailable;return false;
                }
                std::uint64_t start=0;
                for(const auto& item:parsed->segments){
                    const auto end=start+*item.durationMicroseconds;
                    if(seek->target<end)break;
                    start=end;++selected;
                }
                info.selectedMediaSequence=selected;
                info.selectedStartMicroseconds=start;
            }
            // Publish format evidence before a potentially slow segment or
            // init fetch, but never claim completion until every transfer ends.
            fragmented = info.fragmentedMp4;
            std::lock_guard<std::mutex> lock(metadataMutex);
            vodInfo = std::move(info);
        }

        // Some live origins publish an empty window before their first segment.
        // Wait for media before choosing a demuxer or fixing the first sequence.
        for (unsigned attempt = 0; parsed->segments.empty(); ++attempt) {
            if (parsed->ended || !parsed->duration || attempt == 3) {
                result = Result::hlsEmpty;
                return false;
            }
            {
                std::unique_lock<std::mutex> lock(waitMutex);
                const auto delay = std::chrono::milliseconds(std::min<std::uint64_t>(parsed->duration,4)*500);
                if (wake.wait_until(lock, requested+delay, [this] { return cancelled.load(); })) return false;
            }
            requested = Clock::now();
            if (!fetch(requestUrl, Transfer::playlist, playlistUrl)) return false;
            parsed = parsePlaylist(playlistBytes, quality, finiteVod);
            if (!parsed || !parsed->variant.empty()) return unsupported();
        }
        const auto initUri = parsed->initUri;
        if (!initUri.empty()) {
            // Publish the demuxer before a slow initialization request can
            // outlast the existing bounded codec probe.
            fragmented = true;
            std::string effective;
            if (!fetch(resolveUrl(playlistUrl, initUri), Transfer::init, effective)) return false;
            // Keep the initialization bounded and verify complete top-level
            // boxes before sending the header to the non-seekable pipe.
            bool moov = false;
            std::size_t offset = 0;
            while (offset < playlistBytes.size()) {
                if (playlistBytes.size()-offset < 8) return unsupported();
                const auto* box = reinterpret_cast<const unsigned char*>(playlistBytes.data()+offset);
                std::uint64_t size = 0;
                for (int i=0; i<4; ++i) size = (size << 8) | box[i];
                if (size < 8 || size > playlistBytes.size()-offset) return unsupported();
                if (!offset && std::memcmp(box+4, "ftyp", 4)) return unsupported();
                if (!std::memcmp(box+4, "moov", 4)) moov = true;
                offset += static_cast<std::size_t>(size);
            }
            if (!moov) return unsupported();
            if (!sendBytes(playlistBytes.data(), playlistBytes.size())) return false;
        }

        // Start near the producer's live edge (three full segments back,
        // HLS's conventional initial buffer). Ordinary finite playback
        // starts at its first segment, a private replacement at its candidate
        // boundary. Identity rides the media sequence, not URLs.
        auto next = finiteVod?selected:parsed->sequence;
        if (!parsed->ended && parsed->segments.size() > 3) next += parsed->segments.size() - 3;
        bool sent = false;
        for (;;) {
            if (cancelled.load()) return false;
            if (!parsed->duration) return unsupported();
            if (parsed->initUri != initUri) return unsupported();
            if (next < parsed->sequence) return false; // producer window moved beyond unread data
            const auto end = parsed->sequence + parsed->segments.size();
            bool advanced = false;
            const auto maxDelay = std::chrono::duration_cast<std::chrono::milliseconds>(
                Clock::time_point::max() - requested);
            const auto interval = std::chrono::milliseconds(std::min(parsed->duration*1000,
                static_cast<std::uint64_t>(maxDelay.count())));
            const KeySpec* loaded = nullptr;
            for (; next < end; ++next) {
                const auto& item = parsed->segments[next-parsed->sequence];
                const auto segment = resolveUrl(playlistUrl, item.uri);
                std::string effective;
                if (loaded != item.key.get()) {
                    secret.clear();
                    loaded = item.key.get();
                    if (loaded && !fetch(resolveUrl(playlistUrl, loaded->uri), Transfer::key, effective))
                        return false;
                }
                if (loaded) {
                    Block iv{};
                    if (loaded->iv) iv = *loaded->iv;
                    else for (unsigned i = 0; i < 8; ++i)
                        iv[15-i] = static_cast<unsigned char>(next >> (8*i));
                    cipher.reset(EVP_CIPHER_CTX_new());
                    if (!cipher || EVP_DecryptInit_ex(cipher.get(), EVP_aes_128_cbc(), nullptr,
                            secret.bytes.data(), iv.data()) != 1) return false;
                }
                if (!fetch(segment, Transfer::segment, effective)) return false;
                advanced = sent = true;
            }
            secret.clear();
            if (parsed->ended) return sent;
            // HLS origin playlist reload, not browser status polling. Wait
            // from the last playlist request, half a target when unchanged.
            {
                std::unique_lock<std::mutex> lock(waitMutex);
                if (wake.wait_until(lock, requested + (advanced ? interval : interval/2),
                        [this] { return cancelled.load(); })) return false;
            }
            requested = Clock::now();
            if (!fetch(requestUrl, Transfer::playlist, playlistUrl)) return false;
            parsed = parsePlaylist(playlistBytes, quality, finiteVod);
            if (!parsed || !parsed->variant.empty()) return unsupported();
        }
    }

    void run(const std::string& locator) noexcept {
        try {
            std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> curl(curl_easy_init(), curl_easy_cleanup);
            handle = curl.get();
            if (handle) {
                std::string effective;
                if (fetch(locator, Transfer::detect, effective) &&
                    (mode == Transfer::direct || (mode == Transfer::playlist && followHls(locator, effective))))
                    result = Result::complete;
            }
        } catch (...) {}
        cipher.reset();
        secret.clear();
        handle = nullptr;
        if (cancelled.load()) result = Result::cancelled;
        else if (result.load() != Result::complete && result.load() != Result::tlsFailed &&
                 result.load() != Result::hlsEmpty && result.load() != Result::hlsUnsupported &&
                 result.load() != Result::hlsNotFinite && result.load() != Result::hlsSeekUnavailable)
            result = Result::httpFailed;
        ::shutdown(writeFd, SHUT_WR);
    }
};

IptvLiveHttpInput::IptvLiveHttpInput(std::unique_ptr<State> state)
    : state_(std::move(state)) {}

IptvLiveHttpInput::~IptvLiveHttpInput() = default;

std::unique_ptr<IptvLiveHttpInput> IptvLiveHttpInput::open(const std::string& locator,
    int maxWidth, int maxHeight, int preferredHeight) {
    return openMode(locator, maxWidth, maxHeight, preferredHeight, false);
}
std::unique_ptr<IptvLiveHttpInput> IptvLiveHttpInput::openFiniteVod(const std::string& locator,
    int maxWidth, int maxHeight, int preferredHeight) {
    return openMode(locator, maxWidth, maxHeight, preferredHeight, true);
}
std::unique_ptr<IptvLiveHttpInput> IptvLiveHttpInput::openFiniteVodAt(const std::string& locator,
    const IptvVodManifestFingerprint& expectedManifest,std::uint64_t targetMicroseconds,
    int maxWidth,int maxHeight,int preferredHeight) {
    return openMode(locator,maxWidth,maxHeight,preferredHeight,true,Seek{expectedManifest,targetMicroseconds});
}
std::unique_ptr<IptvLiveHttpInput> IptvLiveHttpInput::openMode(const std::string& locator,
    int maxWidth, int maxHeight, int preferredHeight, bool finiteVod,std::optional<Seek> seek) {
    if (locator.empty() || locator.find('\0') != std::string::npos || !http_detail::initializeCurl()) return {};
    auto state = std::make_unique<State>();
    state->quality = {maxWidth, maxHeight, preferredHeight};
    state->finiteVod = finiteVod;
    state->seek=std::move(seek);
    int sockets[2];
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets) != 0) return {};
    state->readFd = sockets[0];
    state->writeFd = sockets[1];
    try {
        state->transfer = std::thread([owner=state.get(), locator] { owner->run(locator); });
    } catch (...) { return {}; }
    return std::unique_ptr<IptvLiveHttpInput>(new IptvLiveHttpInput(std::move(state)));
}

int IptvLiveHttpInput::takeReadFd() {
    const auto fd = state_->readFd;
    state_->readFd = -1;
    return fd;
}

bool IptvLiveHttpInput::fragmentedMp4() const {
    return state_->fragmented.load();
}

std::optional<IptvFiniteVodInfo> IptvLiveHttpInput::finiteVodInfo() const {
    std::lock_guard<std::mutex> lock(state_->metadataMutex);
    return state_->vodInfo;
}
bool IptvLiveHttpInput::finiteVodSelectionComplete() const {
    return state_->finiteVod && state_->result.load() == Result::complete;
}
bool IptvLiveHttpInput::finiteVodComplete() const {
    if(!finiteVodSelectionComplete())return false;
    const auto info=finiteVodInfo();
    return info&&info->selectedMediaSequence==info->firstMediaSequence;
}
bool IptvLiveHttpInput::recentlyRead(std::chrono::steady_clock::duration interval) const {
    const auto last=state_->lastSent.load();
    return last!=0&&std::chrono::steady_clock::now().time_since_epoch()-
        std::chrono::steady_clock::duration(last)<=interval;
}
std::string IptvLiveHttpInput::failureReason() const {
    switch (state_->result.load()) {
    case Result::hlsEmpty: return "iptv_hls_no_segments";
    case Result::hlsUnsupported: return "iptv_hls_input_not_available";
    case Result::hlsSeekUnavailable: return "iptv_hls_vod_seek_unavailable";
    case Result::hlsNotFinite: return "iptv_hls_vod_not_finite";
    case Result::tlsFailed: return "iptv_stream_tls_verification_failed";
    case Result::httpFailed: return "iptv_stream_http_failed";
    case Result::cancelled: return "iptv_stream_cancelled";
    default: return {};
    }
}

} // namespace vdrsuite::iptv
