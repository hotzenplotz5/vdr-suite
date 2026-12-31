#include "ContinueWatchingApiRuntime.h"

#include "ContinueWatching.h"
#include "GenreBrowserApiRuntime.h"
#include "ManualRecordingMetadataApiRuntime.h"
#include "Database.h"
#include "RecentlyWatched.h"
#include "VdrRecording.h"
#include "VdrRecordingArtworkIdentity.h"
#include "VdrRecordingCacheRepository.h"
#include "VdrRecordingMetadataJsonSerializer.h"

#include <algorithm>
#include <cctype>
#include <climits>
#include <map>
#include <set>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace
{
constexpr const char* ContinueWatchingRoute = "/api/media/continue-watching";
constexpr const char* RecentlyWatchedRoute = "/api/media/recently-watched";
constexpr const char* BrowserProgressRoute = "/api/v1/browser/recording-playback-sessions/progress";
constexpr const char* BrowserActivityRoute = "/api/v1/browser/recording-playback-sessions/activity";
// A progress checkpoint is saved every few seconds. Surface the first
// checkpoint, periodic advances and terminal/explicit updates, without
// turning the finite SSE replay history into a second progress log.
constexpr std::int64_t ContinueWatchingLiveRevisionInterval = 6;

std::string jsonEscape(const std::string& value)
{
    std::string escaped;
    for (const char c : value) {
        switch (c) {
        case '"': escaped += "\\\""; break;
        case '\\': escaped += "\\\\"; break;
        case '\n': escaped += "\\n"; break;
        case '\r': escaped += "\\r"; break;
        case '\t': escaped += "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) >= 0x20U) escaped.push_back(c);
            break;
        }
    }
    return escaped;
}

ApiResponse errorResponse(int status, const std::string& code)
{
    ApiResponse response;
    response.statusCode = status;
    response.contentType = "application/json";
    response.headers["Cache-Control"] = "no-store";
    response.body = "{\"error\":{\"code\":\"" + jsonEscape(code) + "\"}}";
    return response;
}

class Parser
{
public:
    explicit Parser(const std::string& text) : text_(text) {}

    bool parse()
    {
        skip();
        if (!take('{')) return false;
        skip();
        if (take('}')) return position_ == text_.size();
        while (position_ < text_.size()) {
            std::string key;
            if (!string(key)) return false;
            skip(); if (!take(':')) return false; skip();
            if (position_ < text_.size() && text_[position_] == '"') {
                std::string value;
                if (!string(value) || !strings_.emplace(key, value).second) return false;
            } else if (literal("true")) {
                if (!bools_.emplace(key, true).second) return false;
            } else if (literal("false")) {
                if (!bools_.emplace(key, false).second) return false;
            } else {
                bool negative = false;
                if (position_ < text_.size() && text_[position_] == '-') {
                    negative = true; ++position_;
                }
                if (position_ >= text_.size() || !std::isdigit(static_cast<unsigned char>(text_[position_]))) return false;
                long long value = 0;
                while (position_ < text_.size() && std::isdigit(static_cast<unsigned char>(text_[position_]))) {
                    const int digit = text_[position_] - '0';
                    if (value > (LLONG_MAX - digit) / 10) return false;
                    value = value * 10 + digit; ++position_;
                }
                if (!numbers_.emplace(key, negative ? -value : value).second) return false;
            }
            skip();
            if (take('}')) { skip(); return position_ == text_.size(); }
            if (!take(',')) return false;
            skip();
        }
        return false;
    }

    bool exactNativeProgressFields() const
    {
        return strings_.size() == 3U && numbers_.size() == 4U && bools_.empty() &&
            strings_.count("backendId") && strings_.count("recordingId") &&
            strings_.count("operationId") && numbers_.count("positionSeconds") &&
            numbers_.count("expectedRevision") && numbers_.count("nativeDurationSeconds") &&
            numbers_.count("playbackAccountRevision");
    }

    bool exactPublicProgressFields() const
    {
        return (strings_.size() == 3U || strings_.size() == 4U) &&
            numbers_.size() == 2U && bools_.empty() &&
            strings_.count("backendId") == 1U &&
            strings_.count("recordingId") == 1U &&
            strings_.count("operationId") == 1U &&
            (strings_.size() == 3U || strings_.count("sessionId") == 1U) &&
            numbers_.count("positionSeconds") == 1U &&
            numbers_.count("expectedRevision") == 1U;
    }

    std::string stringValue(const std::string& key) const
    {
        const auto it = strings_.find(key);
        return it == strings_.end() ? std::string() : it->second;
    }
    bool boolValue(const std::string& key, bool fallback = false) const
    {
        const auto it = bools_.find(key);
        return it == bools_.end() ? fallback : it->second;
    }
    bool hasNumber(const std::string& key) const
    {
        return numbers_.count(key) != 0U;
    }
    long long numberValue(const std::string& key, long long fallback = 0) const
    {
        const auto it = numbers_.find(key);
        return it == numbers_.end() ? fallback : it->second;
    }

private:
    void skip() { while (position_ < text_.size() && std::isspace(static_cast<unsigned char>(text_[position_]))) ++position_; }
    bool take(char c) { if (position_ >= text_.size() || text_[position_] != c) return false; ++position_; return true; }
    bool literal(const char* value) { const std::string s(value); if (text_.compare(position_, s.size(), s) != 0) return false; position_ += s.size(); return true; }
    bool string(std::string& value)
    {
        if (!take('"')) return false;
        while (position_ < text_.size()) {
            char c = text_[position_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (position_ >= text_.size()) return false;
                c = text_[position_++];
                switch (c) {
                case '"': value.push_back('"'); break;
                case '\\': value.push_back('\\'); break;
                case '/': value.push_back('/'); break;
                case 'n': value.push_back('\n'); break;
                case 'r': value.push_back('\r'); break;
                case 't': value.push_back('\t'); break;
                default: return false;
                }
            } else if (static_cast<unsigned char>(c) < 0x20U) return false;
            else value.push_back(c);
        }
        return false;
    }

    const std::string& text_;
    std::size_t position_ = 0;
    std::map<std::string, std::string> strings_;
    std::map<std::string, bool> bools_;
    std::map<std::string, long long> numbers_;
};

template <typename Item>
std::vector<VdrRecording> historyProjectionRecordings(
    const VdrRecordingCacheRepository& repository,
    const std::string& backendId,
    const std::vector<Item>& items)
{
    std::set<std::string> recordingIds;
    for (const auto& item : items)
        recordingIds.insert(item.recording.recordingId);
    return repository.findForBackendRecordingIds(backendId, recordingIds);
}

const VdrRecording* findRecording(
    const std::vector<VdrRecording>& recordings,
    const std::string& backendId,
    const std::string& recordingId)
{
    for (const auto& recording : recordings) {
        if (recording.backendId == backendId && recording.id == recordingId) return &recording;
    }
    return nullptr;
}

using ManualAssignmentMap =
    std::map<std::string, ManualRecordingMetadataAssignment>;

const ManualRecordingMetadataAssignment*
manualMetadataProjectionForRecording(
    const VdrRecording& recording,
    const ManualAssignmentMap& assignments)
{
    auto find = [&assignments](
        const std::string& key)
        -> const ManualRecordingMetadataAssignment*
    {
        if (key.empty()) return nullptr;
        const auto it = assignments.find(key);
        return it == assignments.end()
            ? nullptr
            : &it->second;
    };

    if (const auto* assignment = find(recording.backendNativeId))
        return assignment;

    if (const auto* assignment = find(recording.path))
        return assignment;

    return find(recording.id);
}

std::string manualMetadataUrlEncode(
    const std::string& value)
{
    static const char hex[] = "0123456789ABCDEF";
    std::string encoded;

    for (const unsigned char c : value)
    {
        if (std::isalnum(c) ||
            c == '-' ||
            c == '_' ||
            c == '.' ||
            c == '~')
        {
            encoded.push_back(static_cast<char>(c));
            continue;
        }

        encoded.push_back('%');
        encoded.push_back(hex[(c >> 4U) & 0x0FU]);
        encoded.push_back(hex[c & 0x0FU]);
    }

    return encoded;
}

std::string manualMetadataPosterUrl(
    const VdrRecording& recording,
    const ManualRecordingMetadataAssignment& assignment)
{
    if (!assignment.found ||
        !assignment.relationshipLocked ||
        assignment.posterReference.empty() ||
        assignment.revision <= 0 ||
        recording.backendNativeId.empty())
    {
        return {};
    }

    const std::string backendId =
        recording.backendId.empty()
            ? "default"
            : recording.backendId;

    return
        "/api/vdr/recordings/metadata/image?backend=" +
        manualMetadataUrlEncode(backendId) +
        "&backendNativeId=" +
        manualMetadataUrlEncode(recording.backendNativeId) +
        "&kind=preferred&index=0&assignmentRevision=" +
        std::to_string(assignment.revision);
}

std::string serializeRecording(const VdrRecording& recording,
    const ContinueWatchingApiRuntime::PublicRecordingIdLookup& publicRecordingIdLookup)
{
    std::ostringstream out;
    out << "{";
    if (publicRecordingIdLookup && !recording.backendNativeId.empty()) {
        const auto publicId = publicRecordingIdLookup(recording.backendId, recording.backendNativeId);
        if (!publicId.empty())
            out << "\"publicRecordingId\":\"" << jsonEscape(publicId) << "\",";
    }
    out << "\"id\":\"" << jsonEscape(recording.id)
        << "\",\"recordingId\":\"" << jsonEscape(recording.id)
        << "\",\"backendId\":\"" << jsonEscape(recording.backendId)
        << "\",\"title\":\"" << jsonEscape(recording.title)
        << "\",\"path\":\"" << jsonEscape(recording.path)
        << "\",\"recordingPath\":\"" << jsonEscape(recording.path)
        << "\",\"backendNativeId\":\"" << jsonEscape(recording.backendNativeId)
        << "\",\"startTime\":\"" << jsonEscape(recording.startTime)
        << "\",\"durationSeconds\":" << recording.durationSeconds
        << ",\"sizeMb\":" << recording.sizeMb
        << ",\"metadata\":" << VdrRecordingMetadataJsonSerializer::serialize(recording)
        << "}";
    return out.str();
}

// The same compact persisted metadata projection used by the Home and Genre
// collections. Resolve only the admitted history page, never one detail read
// per card or a second catalog/metadata scan.
template<typename Item>
struct AdmittedHistoryCard {
    const Item* item;
    std::string publicId;
    std::string title;
};
template<typename Item>
std::vector<AdmittedHistoryCard<Item>> admittedHistoryCards(
    const std::vector<Item>& items,const std::string& backendId,
    const std::function<std::optional<std::string>(const std::string&)>& admittedPublicId,
    std::size_t limit)
{
    std::vector<AdmittedHistoryCard<Item>> result;
    std::vector<std::string> nativeIds;
    for(const auto& item:items)
    {
        if(result.size()>=limit)break;
        if(item.recording.backendId!=backendId)continue;
        const auto id=admittedPublicId(item.recording.backendNativeId);
        if(!id)continue;
        result.push_back({&item,*id,item.recording.title});
        nativeIds.push_back(item.recording.backendNativeId);
    }
    GenreRecordingPage page;
    if(!nativeIds.empty()&&GenreBrowserApiRuntime::instance().recordingCards(backendId,nativeIds,page))
    {
        std::map<std::string,std::string> titles;
        for(const auto& row:page.recordings)
            if(!row.seriesTitle.empty()&&(row.nativeCardMetadataAvailable||row.seriesProvider=="manual"))
                titles.emplace(row.backendNativeId,row.seriesTitle);
        for(auto& card:result)
        {
            const auto title=titles.find(card.item->recording.backendNativeId);
            if(title!=titles.end())card.title=title->second;
        }
    }
    return result;
}

bool canonicalHistoryId(const std::string& value, std::size_t prefixLength)
{
    if (value.size() != prefixLength + 32U ||
        (prefixLength != 0U && value.compare(0, prefixLength, "rec_") != 0))
        return false;
    return std::all_of(value.begin() + prefixLength, value.end(), [](unsigned char ch) {
        return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
    });
}

// The list retains the same title/subtitle/history selection as the legacy
// Home rail, but its nested Recording contains only public display facts.
std::string serializePublicHistoryRecording(
    const VdrRecording& recording, const std::string& publicId,
    const std::string& title, const std::string& subtitle,
    const std::string& artworkId, const ManualRecordingMetadataAssignment* manual)
{
    const auto& native = recording.metadata.native;
    const auto& provider = recording.metadata.provider;
    const std::string description = manual && manual->relationshipLocked && !manual->overview.empty()
        ? manual->overview : (!provider.overview.empty() ? provider.overview :
            (!native.description.empty() ? native.description : native.shortText));
    std::ostringstream out;
    out << "{\"recordingId\":\"" << jsonEscape(publicId)
        << "\",\"backendId\":\"" << jsonEscape(recording.backendId)
        << "\",\"title\":\"" << jsonEscape(title)
        << "\",\"subtitle\":\"" << jsonEscape(subtitle)
        << "\",\"recordedAt\":\"" << jsonEscape(recording.startTime)
        << "\",\"description\":\"" << jsonEscape(description)
        << "\",\"durationSeconds\":" << std::max(0, recording.durationSeconds)
        << ",\"durationKnown\":" << (recording.recordingDurationKnown ? "true" : "false")
        << ",\"sizeMb\":" << std::max(0LL, recording.sizeMb);
    if (!artworkId.empty())
        out << ",\"preferredArtworkId\":\"" << jsonEscape(artworkId) << "\"";
    out << "}";
    return out.str();
}

std::string serializeContinueWatching(
    const std::vector<ContinueWatchingItem>& items,
    const std::vector<VdrRecording>& recordings,
    const ContinueWatchingApiRuntime::PublicRecordingIdLookup& publicRecordingIdLookup,
    bool publicBrowser,
    const ContinueWatchingApiRuntime::PublicHistoryArtworkLookup& artworkLookup)
{
    if (items.empty()) return "{\"items\":[]}";
    const std::string backendId =
        !recordings.empty()
            ? recordings.front().backendId
            : (!items.empty()
                ? items.front().recording.backendId
                : "default");

    const ManualAssignmentMap manualAssignments =
        ManualRecordingMetadataApiRuntime::instance()
            .findSelectedForBackend(backendId);
    std::ostringstream out;
    out << "{\"items\":[";
    bool first = true;
    for (const auto& item : items) {
        const VdrRecording* currentRecording = findRecording(
            recordings, item.recording.backendId, item.recording.recordingId);
        if (currentRecording == nullptr) continue;

        const ManualRecordingMetadataAssignment* manual =
            manualMetadataProjectionForRecording(
                *currentRecording,
                manualAssignments);

        const std::string currentTitle =
            VdrRecordingMetadataJsonSerializer::presentationTitle(
                *currentRecording);
        const std::string currentSubtitle =
            VdrRecordingMetadataJsonSerializer::presentationSubtitle(
                *currentRecording);
        const std::string currentPoster =
            VdrRecordingMetadataJsonSerializer::preferredArtworkUrl(
                *currentRecording);

        const std::string projectedTitle =
            manual != nullptr &&
            manual->relationshipLocked &&
            !manual->title.empty()
                ? manual->title
                : (!currentTitle.empty()
                    ? currentTitle
                    : item.recording.title);

        const std::string manualPoster =
            manual != nullptr
                ? manualMetadataPosterUrl(
                    *currentRecording,
                    *manual)
                : std::string{};

        std::string projectedPoster =
            !manualPoster.empty()
                ? manualPoster
                : (!currentPoster.empty()
                    ? currentPoster
                    : item.recording.posterUrl);

        const std::string projectedSubtitle =
            !currentSubtitle.empty()
                ? currentSubtitle
                : item.recording.subtitle;

        std::string publicId;
        std::string artworkId;
        if (publicBrowser) {
            if (!publicRecordingIdLookup) return {};
            publicId = publicRecordingIdLookup(currentRecording->backendId, currentRecording->backendNativeId);
            if (!canonicalHistoryId(publicId, 4U)) return {};
            if (artworkLookup)
                artworkId = artworkLookup(*currentRecording,
                    manual ? *manual : ManualRecordingMetadataAssignment{});
            if (!canonicalHistoryId(artworkId, 0U)) artworkId.clear();
            projectedPoster = artworkId.empty() ? std::string{} :
                "/api/v1/recordings/" + publicId + "/artwork/" + artworkId +
                "?backendId=" + manualMetadataUrlEncode(currentRecording->backendId);
        }

        if (!first) out << ',';
        first = false;
        out << "{\"backendId\":\"" << jsonEscape(item.recording.backendId)
            << "\",\"recordingId\":\"" << jsonEscape(publicBrowser ? publicId : item.recording.recordingId);
        if (!publicBrowser)
            out << "\",\"backendNativeId\":\"" << jsonEscape(item.recording.backendNativeId);
        out << "\",\"title\":\"" << jsonEscape(projectedTitle)
            << "\",\"subtitle\":\"" << jsonEscape(projectedSubtitle)
            << "\",\"posterUrl\":\"" << jsonEscape(projectedPoster)
            << "\",\"resumePositionSeconds\":" << item.resumePositionSeconds
            << ",\"progressRevision\":" << item.revision
            << ",\"durationKnown\":" << (item.recording.durationKnown ? "true" : "false")
            << ",\"durationSeconds\":" << (item.recording.durationKnown ? item.recording.durationSeconds : 0)
            << ",\"lastActivityAt\":\"" << jsonEscape(item.lastActivityAt);
        if (publicBrowser)
            out << "\",\"recording\":" << serializePublicHistoryRecording(
                *currentRecording, publicId, projectedTitle, projectedSubtitle, artworkId, manual);
        else
            out << "\",\"recording\":" << serializeRecording(*currentRecording, publicRecordingIdLookup);
        out << "}";
    }
    out << "]}";
    return out.str();
}

std::string serializeRecentlyWatched(
    const std::vector<RecentlyWatchedItem>& items,
    const std::vector<VdrRecording>& recordings,
    const ContinueWatchingApiRuntime::PublicRecordingIdLookup& publicRecordingIdLookup,
    bool publicBrowser,
    const ContinueWatchingApiRuntime::PublicHistoryArtworkLookup& artworkLookup)
{
    if (items.empty()) return "{\"items\":[]}";
    const std::string backendId =
        !recordings.empty()
            ? recordings.front().backendId
            : (!items.empty()
                ? items.front().recording.backendId
                : "default");

    const ManualAssignmentMap manualAssignments =
        ManualRecordingMetadataApiRuntime::instance()
            .findSelectedForBackend(backendId);
    std::ostringstream out;
    out << "{\"items\":[";
    bool first = true;
    for (const auto& item : items) {
        const VdrRecording* currentRecording = findRecording(
            recordings, item.recording.backendId, item.recording.recordingId);
        if (currentRecording == nullptr) continue;

        const ManualRecordingMetadataAssignment* manual =
            manualMetadataProjectionForRecording(
                *currentRecording,
                manualAssignments);

        const std::string currentTitle =
            VdrRecordingMetadataJsonSerializer::presentationTitle(
                *currentRecording);
        const std::string currentSubtitle =
            VdrRecordingMetadataJsonSerializer::presentationSubtitle(
                *currentRecording);
        const std::string currentPoster =
            VdrRecordingMetadataJsonSerializer::preferredArtworkUrl(
                *currentRecording);

        const std::string projectedTitle =
            manual != nullptr &&
            manual->relationshipLocked &&
            !manual->title.empty()
                ? manual->title
                : (!currentTitle.empty()
                    ? currentTitle
                    : item.recording.title);

        const std::string manualPoster =
            manual != nullptr
                ? manualMetadataPosterUrl(
                    *currentRecording,
                    *manual)
                : std::string{};

        std::string projectedPoster =
            !manualPoster.empty()
                ? manualPoster
                : (!currentPoster.empty()
                    ? currentPoster
                    : item.recording.posterUrl);

        const std::string projectedSubtitle =
            !currentSubtitle.empty()
                ? currentSubtitle
                : item.recording.subtitle;

        std::string publicId;
        std::string artworkId;
        if (publicBrowser) {
            if (!publicRecordingIdLookup) return {};
            publicId = publicRecordingIdLookup(currentRecording->backendId, currentRecording->backendNativeId);
            if (!canonicalHistoryId(publicId, 4U)) return {};
            if (artworkLookup)
                artworkId = artworkLookup(*currentRecording,
                    manual ? *manual : ManualRecordingMetadataAssignment{});
            if (!canonicalHistoryId(artworkId, 0U)) artworkId.clear();
            projectedPoster = artworkId.empty() ? std::string{} :
                "/api/v1/recordings/" + publicId + "/artwork/" + artworkId +
                "?backendId=" + manualMetadataUrlEncode(currentRecording->backendId);
        }

        if (!first) out << ',';
        first = false;
        out << "{\"backendId\":\"" << jsonEscape(item.recording.backendId)
            << "\",\"recordingId\":\"" << jsonEscape(publicBrowser ? publicId : item.recording.recordingId);
        if (!publicBrowser)
            out << "\",\"backendNativeId\":\"" << jsonEscape(item.recording.backendNativeId);
        out << "\",\"title\":\"" << jsonEscape(projectedTitle)
            << "\",\"subtitle\":\"" << jsonEscape(projectedSubtitle)
            << "\",\"posterUrl\":\"" << jsonEscape(projectedPoster)
            << "\",\"positionKnown\":" << (item.positionKnown ? "true" : "false")
            << ",\"positionSeconds\":" << item.positionSeconds
            << ",\"completionKnown\":" << (item.completionKnown ? "true" : "false")
            << ",\"completed\":" << (item.completed ? "true" : "false")
            << ",\"resumeRelevanceKnown\":" << (item.resumeRelevanceKnown ? "true" : "false")
            << ",\"resumeRelevant\":" << (item.resumeRelevant ? "true" : "false")
            << ",\"sourceEvidence\":\"" << jsonEscape(item.sourceEvidence)
            << "\",\"lastActivityAt\":\"" << jsonEscape(item.lastActivityAt);
        if (publicBrowser)
            out << "\",\"recording\":" << serializePublicHistoryRecording(
                *currentRecording, publicId, projectedTitle, projectedSubtitle, artworkId, manual);
        else
            out << "\",\"recording\":" << serializeRecording(*currentRecording, publicRecordingIdLookup);
        out << "}";
    }
    out << "]}";
    return out.str();
}
}

ContinueWatchingApiRuntime& ContinueWatchingApiRuntime::instance()
{
    static ContinueWatchingApiRuntime runtime;
    return runtime;
}

bool ContinueWatchingApiRuntime::configure(
    Database& database,
    VdrRecordingCacheRepository& recordings,
    PublicRecordingIdLookup publicRecordingIdLookup,
    PublicHistoryArtworkLookup publicHistoryArtworkLookup)
{
    std::lock_guard<std::mutex> lock(mutex_);
    pendingProgressBackends_.clear();
    database_ = nullptr;
    publicRecordingIdLookup_ = {};
    publicHistoryArtworkLookup_ = {};
    repository_ = std::make_unique<ContinueWatchingRepository>(database);
    recentlyWatchedRepository_ = std::make_unique<RecentlyWatchedRepository>(database);
    if (!repository_->ensureSchema() || !recentlyWatchedRepository_->ensureSchema()) {
        repository_.reset();
        service_.reset();
        recentlyWatchedRepository_.reset();
        recentlyWatchedService_.reset();
        recordings_ = nullptr;
        return false;
    }
    auto continueTruth = [](const VdrRecording& recording) {
        ContinueWatchingRecordingTruth truth;
        truth.backendId = recording.backendId;
        truth.recordingId = recording.id;
        truth.backendNativeId = recording.backendNativeId;
        truth.title =
            VdrRecordingMetadataJsonSerializer::presentationTitle(recording);
        truth.subtitle =
            VdrRecordingMetadataJsonSerializer::presentationSubtitle(recording);
        truth.posterUrl =
            VdrRecordingMetadataJsonSerializer::preferredArtworkUrl(recording);
        truth.durationSeconds = recording.durationSeconds;
        truth.durationKnown =
            recording.recordingDurationKnown && recording.durationSeconds > 0;
        return truth;
    };
    auto recentTruth = [](const VdrRecording& recording) {
        RecentlyWatchedRecordingTruth truth;
        truth.backendId = recording.backendId;
        truth.recordingId = recording.id;
        truth.backendNativeId = recording.backendNativeId;
        truth.title =
            VdrRecordingMetadataJsonSerializer::presentationTitle(recording);
        truth.subtitle =
            VdrRecordingMetadataJsonSerializer::presentationSubtitle(recording);
        truth.posterUrl =
            VdrRecordingMetadataJsonSerializer::preferredArtworkUrl(recording);
        truth.durationSeconds = recording.durationSeconds;
        truth.durationKnown =
            recording.recordingDurationKnown && recording.durationSeconds > 0;
        return truth;
    };

    service_ = std::make_unique<ContinueWatchingService>(
        *repository_,
        [&recordings, continueTruth](const std::string& backendId, const std::string& recordingId)
            -> std::optional<ContinueWatchingRecordingTruth> {
            VdrRecording recording;
            if (recordings.findByRecordingId(backendId, recordingId, recording))
                return continueTruth(recording);
            return std::nullopt;
        },
        [&recordings, continueTruth](const std::string& backendId, const std::string& backendNativeId)
            -> std::optional<ContinueWatchingRecordingTruth> {
            VdrRecording recording;
            if (recordings.findByBackendNativeId(backendId, backendNativeId, recording))
                return continueTruth(recording);
            return std::nullopt;
        });

    recentlyWatchedService_ = std::make_unique<RecentlyWatchedService>(
        *recentlyWatchedRepository_,
        [&recordings, recentTruth](const std::string& backendId, const std::string& recordingId)
            -> std::optional<RecentlyWatchedRecordingTruth> {
            VdrRecording recording;
            if (recordings.findByRecordingId(backendId, recordingId, recording))
                return recentTruth(recording);
            return std::nullopt;
        },
        [&recordings, recentTruth](const std::string& backendId, const std::string& backendNativeId)
            -> std::optional<RecentlyWatchedRecordingTruth> {
            VdrRecording recording;
            if (recordings.findByBackendNativeId(backendId, backendNativeId, recording))
                return recentTruth(recording);
            return std::nullopt;
        });
    database_ = &database;
    recordings_ = &recordings;
    publicRecordingIdLookup_ = std::move(publicRecordingIdLookup);
    publicHistoryArtworkLookup_ = std::move(publicHistoryArtworkLookup);
    return true;
}

void ContinueWatchingApiRuntime::reset()
{
    std::lock_guard<std::mutex> lock(mutex_);
    recentlyWatchedService_.reset();
    recentlyWatchedRepository_.reset();
    service_.reset();
    repository_.reset();
    database_ = nullptr;
    recordings_ = nullptr;
    publicRecordingIdLookup_ = {};
    publicHistoryArtworkLookup_ = {};
    pendingProgressBackends_.clear();
}

std::vector<std::string> ContinueWatchingApiRuntime::takePendingProgressBackends()
{
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> result(pendingProgressBackends_.begin(),
                                    pendingProgressBackends_.end());
    pendingProgressBackends_.clear();
    return result;
}

std::optional<VodProgressState> ContinueWatchingApiRuntime::vodProgress(
    const std::string& actor,const std::string& backend,const std::string& resourceId) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return repository_?repository_->readVod(actor,backend,resourceId):std::nullopt;
}

std::optional<std::vector<VodProgressState>> ContinueWatchingApiRuntime::vodHistory(
    const std::string& actor,const std::string& backend,const std::string& sourcePrefix) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return repository_?repository_->listVod(actor,backend,sourcePrefix):std::nullopt;
}

ContinueWatchingMutationResult ContinueWatchingApiRuntime::updateVodProgress(
    const std::string& actor,const std::string& backend,const std::string& resourceId,
    int positionSeconds,bool completed,const std::string& operationId,std::int64_t expectedRevision) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    if(!repository_)return {};
    const auto result=repository_->updateVod(actor,backend,resourceId,positionSeconds,completed,operationId,expectedRevision);
    if(result.status==ContinueWatchingMutationStatus::applied)pendingProgressBackends_.insert(backend);
    return result;
}

PublicRecordingProgressRequest ContinueWatchingApiRuntime::parsePublicProgressRequest(
    const std::string& body)
{
    PublicRecordingProgressRequest result;
    if (body.size() > 2048U) return result;
    Parser parser(body);
    if (!parser.parse()) return result;
    const bool native = parser.exactNativeProgressFields();
    if (!native && !parser.exactPublicProgressFields()) return result;
    result.backendId = parser.stringValue("backendId");
    result.recordingId = parser.stringValue("recordingId");
    result.operationId = parser.stringValue("operationId");
    result.sessionId = parser.stringValue("sessionId");
    const long long position = parser.numberValue("positionSeconds", -1);
    const long long revision = parser.numberValue("expectedRevision", -1);
    if (result.backendId.empty() || result.recordingId.empty() ||
        result.operationId.empty() || result.operationId.size() > 128U ||
        position < 0 || position > INT_MAX || revision < 0 ||
        (!native && position > 0 && result.sessionId.empty()) ||
        result.sessionId.size() > 128U)
        return result;
    for (unsigned char ch : result.operationId) {
        if (ch < 0x21U || ch > 0x7eU) return result;
    }
    for (unsigned char ch : result.sessionId) {
        if (ch < 0x21U || ch > 0x7eU) return result;
    }
    if (native) {
        const auto duration = parser.numberValue("nativeDurationSeconds", -1);
        const auto binding = parser.numberValue("playbackAccountRevision", -1);
        // Equality represents a separately attested native terminal frame,
        // never a near-end threshold or an explicit zero reset.
        if (position <= 0 || duration < position || duration > INT_MAX || binding < 0)
            return result;
        result.nativeDurationSeconds = static_cast<int>(duration);
        result.playbackAccountRevision = binding;
    }
    result.positionSeconds = static_cast<int>(position);
    result.expectedRevision = revision;
    result.valid = true;
    return result;
}

std::vector<ContinueWatchingItem> ContinueWatchingApiRuntime::publicCandidates(
    const std::string& actorId, const std::string& backendId) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!service_ || actorId.empty() || backendId.empty())
        return {};
    // Existing Service resolves current Recording truth, prunes missing
    // entries and retains actor/backend isolation. Public projection and
    // per-recording admission remain in the Device HTTP owner.
    return service_->list(actorId, backendId);
}

ApiResponse ContinueWatchingApiRuntime::publicContinueWatching(
    const std::string& actorId, const std::string& backendId,
    const std::function<std::optional<std::string>(const std::string&)>& admittedPublicId,
    bool sharedAccount) const
{
    if (actorId.empty() || backendId.empty() || !admittedPublicId)
        return errorResponse(503, "continue_watching_unavailable");
    const auto items = publicCandidates(actorId, backendId);
    ApiResponse response;
    response.statusCode = 200;
    response.contentType = "application/json";
    response.headers["Cache-Control"] = "no-store";
    response.headers["X-Content-Type-Options"] = "nosniff";
    response.body = "{\"backendId\":\"" + jsonEscape(backendId) +
        "\",\"historyScope\":\"" + (sharedAccount ? "account" : "device") + "\",\"items\":[";
    std::size_t included = 0;
    for (const auto& card : admittedHistoryCards(items,backendId,admittedPublicId,50)) {
        const auto& item=*card.item;
        if (included++ != 0) response.body += ",";
        response.body += "{\"recordingId\":\"" + jsonEscape(card.publicId) +
            "\",\"title\":\"" + jsonEscape(card.title) +
            "\",\"subtitle\":\"" + jsonEscape(item.recording.subtitle) +
            "\",\"positionSeconds\":" + std::to_string(item.resumePositionSeconds) +
            ",\"durationSeconds\":";
        if (item.recording.durationKnown && item.recording.durationSeconds > 0)
            response.body += std::to_string(item.recording.durationSeconds);
        else response.body += "null";
        response.body += ",\"resumeSupport\":\"profile_dependent\"}";
    }
    response.body += "],\"limit\":50}";
    return response;
}

ApiResponse ContinueWatchingApiRuntime::publicRecentlyWatched(
    const std::string& actorId, const std::string& backendId,
    const std::function<std::optional<std::string>(const std::string&)>& admittedPublicId,
    bool sharedAccount) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!recentlyWatchedService_ || actorId.empty() || backendId.empty() || !admittedPublicId)
        return errorResponse(503, "recently_watched_unavailable");
    const auto items = recentlyWatchedService_->list(actorId, backendId);
    ApiResponse response;
    response.statusCode = 200;
    response.contentType = "application/json";
    response.headers["Cache-Control"] = "no-store";
    response.headers["X-Content-Type-Options"] = "nosniff";
    response.body = "{\"backendId\":\"" + jsonEscape(backendId) +
        "\",\"historyScope\":\"" + (sharedAccount ? "account" : "device") + "\",\"items\":[";
    std::size_t included = 0;
    for (const auto& card : admittedHistoryCards(items,backendId,admittedPublicId,
             RecentlyWatchedRepository::MaxItemsPerActorBackend))
    {
        const auto& item=*card.item;
        if (included++ != 0) response.body += ",";
        response.body += "{\"recordingId\":\"" + jsonEscape(card.publicId) +
            "\",\"title\":\"" + jsonEscape(card.title) +
            "\",\"subtitle\":\"" + jsonEscape(item.recording.subtitle) +
            "\",\"positionKnown\":" + (item.positionKnown ? "true" : "false") +
            ",\"positionSeconds\":" + (item.positionKnown ? std::to_string(item.positionSeconds) : "null") +
            ",\"completionKnown\":" + (item.completionKnown ? "true" : "false") +
            ",\"completed\":" + (item.completionKnown && item.completed ? "true" : "false") +
            ",\"lastActivityAt\":\"" + jsonEscape(item.lastActivityAt) + "\"}";
    }
    response.body += "],\"limit\":100}";
    return response;
}

ApiResponse ContinueWatchingApiRuntime::publicProgressGet(
    const std::string& actorId,
    const VdrRecording& admittedRecording,
    const std::string& publicRecordingId,
    std::optional<std::int64_t> playbackAccountRevision) const
{
    if (actorId.empty() || admittedRecording.id.empty() ||
        admittedRecording.backendNativeId.empty() ||
        publicRecordingId.rfind("rec_", 0) != 0)
        return errorResponse(400, "recording_progress_invalid_scope");
    const std::string backendId = admittedRecording.backendId.empty()
        ? "default" : admittedRecording.backendId;

    std::lock_guard<std::mutex> lock(mutex_);
    if (!repository_) return errorResponse(503, "recording_progress_unavailable");
    const auto states = repository_->findForActorBackendNative(
        actorId, backendId, admittedRecording.backendNativeId);
    std::int64_t revision = 0;
    int position = 0;
    for (const auto& state : states) {
        if (state.backendNativeId == admittedRecording.backendNativeId) {
            // Recording list/index ID may change while native identity stays.
            // Do not lose the revision fence on a canonical rec_ rebind.
            revision = state.revision;
            position = state.positionSeconds;
            break;
        }
    }
    ApiResponse response;
    response.statusCode = 200;
    response.contentType = "application/json";
    response.headers["Cache-Control"] = "no-store";
    response.headers["X-Content-Type-Options"] = "nosniff";
    response.body = "{\"backendId\":\"" + jsonEscape(backendId) +
        "\",\"recordingId\":\"" + jsonEscape(publicRecordingId) +
        "\",\"hasProgress\":" + (position > 0 ? "true" : "false") +
        ",\"positionSeconds\":" + std::to_string(position) +
        ",\"revision\":" + std::to_string(revision) +
        ",\"durationSeconds\":";
    if (admittedRecording.recordingDurationKnown &&
        admittedRecording.durationSeconds > 0)
        response.body += std::to_string(admittedRecording.durationSeconds);
    else response.body += "null";
    // Revision of the exact authorized Device-to-Account selection. This
    // is not an account identifier or new authorization credential.
    if (playbackAccountRevision && *playbackAccountRevision >= 0)
        response.body += ",\"playbackAccountRevision\":" + std::to_string(*playbackAccountRevision);
    // Actual start-at support belongs to the selected MediaSession profile.
    response.body += ",\"resumeSupport\":\"profile_dependent\"}";
    return response;
}

ApiResponse ContinueWatchingApiRuntime::publicProgressUpdate(
    const std::string& actorId,
    const VdrRecording& admittedRecording,
    const std::string& publicRecordingId,
    const PublicRecordingProgressRequest& request,
    bool nativeEvidenceVerified) const
{
    if (!request.valid || actorId.empty() ||
        admittedRecording.id.empty() || admittedRecording.backendNativeId.empty() ||
        publicRecordingId != request.recordingId ||
        publicRecordingId.rfind("rec_", 0) != 0)
        return errorResponse(400, "recording_progress_invalid_request");
    const std::string backendId = admittedRecording.backendId.empty()
        ? "default" : admittedRecording.backendId;
    if (request.backendId != backendId)
        return errorResponse(400, "recording_progress_backend_mismatch");

    const bool native = request.nativeDurationSeconds > 0;
    if (native != nativeEvidenceVerified ||
        (native && (request.positionSeconds <= 0 ||
                    request.positionSeconds > request.nativeDurationSeconds ||
                    request.playbackAccountRevision < 0 || !request.sessionId.empty())))
        return errorResponse(400, "recording_native_progress_invalid_evidence");

    // A client reports the last *observed* playback position. Neither wall
    // time nor an issued MediaSession is playback evidence. Exact completion
    // clears Resume without inventing a near-end threshold.
    const bool nativeCompleted = native && request.positionSeconds == request.nativeDurationSeconds;
    int position = request.positionSeconds;
    if (nativeCompleted) position = 0;
    if (!native && admittedRecording.recordingDurationKnown &&
        admittedRecording.durationSeconds > 0 &&
        position >= admittedRecording.durationSeconds)
        position = 0;

    std::lock_guard<std::mutex> lock(mutex_);
    if (!repository_) return errorResponse(503, "recording_progress_unavailable");
    // Native terminal observation updates both existing history owners as one
    // SQLite transaction. No SSE before the durable commit; normal streaming
    // checkpoints retain their original path and cadence.
    struct NativeTransaction {
        Database* db = nullptr;
        bool active = false;
        ~NativeTransaction() { if (active) db->execute("ROLLBACK;"); }
    } transaction;
    if (native) {
        if (!database_ || !recentlyWatchedService_)
            return errorResponse(503, "recording_progress_unavailable");
        transaction.db = database_;
        transaction.active = database_->execute("BEGIN IMMEDIATE;");
        if (!transaction.active) return errorResponse(503, "recording_progress_unavailable");
    }
    const auto mutation = repository_->updateConditional(
        actorId, backendId, admittedRecording.id,
        admittedRecording.backendNativeId, position,
        request.operationId, request.expectedRevision);
    if (mutation.status == ContinueWatchingMutationStatus::conflict) {
        ApiResponse response = errorResponse(409, "recording_progress_revision_conflict");
        response.body = "{\"error\":{\"code\":\"recording_progress_revision_conflict\"},"
            "\"currentRevision\":" + std::to_string(mutation.revision) + "}";
        return response;
    }
    if (mutation.status == ContinueWatchingMutationStatus::invalid)
        return errorResponse(400, "recording_progress_invalid_request");
    if (mutation.status == ContinueWatchingMutationStatus::unavailable)
        return errorResponse(503, "recording_progress_unavailable");

    if (native) {
        if (!recentlyWatchedService_->recordActivity(actorId, backendId,
                admittedRecording.id, request.positionSeconds, true, true, true, nativeCompleted,
                request.operationId, false) || !database_->execute("COMMIT;"))
            return errorResponse(503, "recording_native_history_write_failed");
        transaction.active = false;
    }
    ApiResponse response;
    if (mutation.status == ContinueWatchingMutationStatus::applied &&
        (native || position == 0 || mutation.revision == 1 ||
         mutation.revision % ContinueWatchingLiveRevisionInterval == 0))
        pendingProgressBackends_.insert(backendId);

    response.statusCode = 200;
    response.contentType = "application/json";
    response.headers["Cache-Control"] = "no-store";
    response.headers["X-Content-Type-Options"] = "nosniff";
    response.body = "{\"backendId\":\"" + jsonEscape(backendId) +
        "\",\"recordingId\":\"" + jsonEscape(publicRecordingId) +
        "\",\"positionSeconds\":" + std::to_string(position) +
        ",\"hasProgress\":" + (position > 0 ? "true" : "false") +
        ",\"revision\":" + std::to_string(mutation.revision) +
        ",\"replayed\":" +
        (mutation.status == ContinueWatchingMutationStatus::replayed
             ? "true" : "false") + "}";
    return response;
}

bool ContinueWatchingApiRuntime::tryHandlePost(
    const std::string& requestTarget,
    const std::string& body,
    const std::string& actorRef,
    ApiResponse& response,
    const std::string& authorizedBackendId,
    const PublicRecordingResolver& resolvePublicRecording) const
{
    const std::size_t query = requestTarget.find('?');
    const std::string path = query == std::string::npos ? requestTarget : requestTarget.substr(0, query);
    const bool publicBrowser = path == BrowserProgressRoute || path == BrowserActivityRoute;
    const bool recentlyWatched = path == RecentlyWatchedRoute || path == BrowserActivityRoute;
    if (path != ContinueWatchingRoute && path != BrowserProgressRoute && !recentlyWatched) return false;
    if (actorRef.empty()) {
        response = errorResponse(401, recentlyWatched
            ? "recently_watched_actor_required"
            : "continue_watching_actor_required");
        return true;
    }

    Parser parser(body);
    if (!parser.parse()) {
        response = errorResponse(400, recentlyWatched
            ? "invalid_recently_watched_payload"
            : "invalid_continue_watching_payload");
        return true;
    }
    const std::string operation = parser.stringValue("operation");
    const std::string backendId = parser.stringValue("backendId");
    if (backendId.empty()) {
        response = errorResponse(400, recentlyWatched
            ? "recently_watched_backend_required"
            : "continue_watching_backend_required");
        return true;
    }

    VdrRecording admittedRecording;
    std::string recordingId = parser.stringValue("recordingId");
    if (publicBrowser) {
        if (authorizedBackendId.empty() || backendId != authorizedBackendId) {
            response = errorResponse(403, "backend_scope_denied");
            return true;
        }
        if (operation != "list" && ((recentlyWatched && operation != "activity") ||
            (!recentlyWatched && operation != "revision" &&
                operation != "progress" && operation != "clear"))) {
            response = errorResponse(400, "invalid_browser_history_operation");
            return true;
        }
        if (operation != "list") {
            if (!canonicalHistoryId(recordingId, 4U)) {
                response = errorResponse(400, "invalid_recording_id");
                return true;
            }
            if (!resolvePublicRecording) {
                response = errorResponse(503, "recording_identity_unavailable");
                return true;
            }
            if (!resolvePublicRecording(backendId, recordingId, admittedRecording) ||
                admittedRecording.backendId != backendId || admittedRecording.id.empty() ||
                admittedRecording.backendNativeId.empty()) {
                response = errorResponse(404, "recording_not_found");
                return true;
            }
            // All persistence operations continue to use the existing media ID.
            // No client-provided native identity participates in this resolution.
            recordingId = admittedRecording.id;
        }
    }

    std::lock_guard<std::mutex> lock(mutex_);
    if (!recordings_ || (recentlyWatched ? !recentlyWatchedService_ : !service_)) {
        response = errorResponse(503, recentlyWatched
            ? "recently_watched_unavailable"
            : "continue_watching_unavailable");
        return true;
    }

    if (recentlyWatched) {
        if (operation == "list") {
            const auto items = recentlyWatchedService_->list(actorRef, backendId);
            const auto currentRecordings = historyProjectionRecordings(*recordings_, backendId, items);
            response.statusCode = 200;
            response.contentType = "application/json";
            response.headers["Cache-Control"] = "no-store";
            response.body = serializeRecentlyWatched(items, currentRecordings, publicRecordingIdLookup_,
                publicBrowser, publicHistoryArtworkLookup_);
            if (response.body.empty())
                response = errorResponse(503, "recording_identity_unavailable");
            return true;
        }
        if (operation != "activity") {
            response = errorResponse(400, "recently_watched_operation_invalid");
            return true;
        }
        const std::string operationId = parser.stringValue("operationId");
        const long long position = parser.numberValue("positionSeconds", -1);
        if (recordingId.empty() || operationId.empty() || position < -1 || position > INT_MAX) {
            response = errorResponse(400, "recently_watched_activity_invalid");
            return true;
        }
        const bool success = recentlyWatchedService_->recordActivity(
            actorRef,
            backendId,
            recordingId,
            position < 0 ? 0 : static_cast<int>(position),
            position >= 0,
            parser.boolValue("resumeSupportKnown", false),
            parser.boolValue("resumeSupported", false),
            parser.boolValue("ended", false),
            operationId);
        if (!success) {
            response = errorResponse(503, "recently_watched_write_failed");
            return true;
        }
        pendingProgressBackends_.insert(backendId);
        response.statusCode = 200;
        response.contentType = "application/json";
        response.headers["Cache-Control"] = "no-store";
        response.body = "{\"ok\":true}";
        return true;
    }

    // P1 Browser CAS handshake: reveal only the current actor's revision
    // for the exact existing internal Recording. The native key never leaves
    // Suite. A zero-position tombstone must remain observable so stale
    // checkpoints cannot resurrect it.
    if (operation == "revision") {
        const std::string& requestedId=recordingId;
        if (requestedId.empty() || requestedId.size()>512U) {
            response=errorResponse(400,"continue_watching_recording_required");
            return true;
        }
        VdrRecording recording = admittedRecording;
        if ((!publicBrowser && (!recordings_->findByRecordingId(backendId, requestedId, recording) ||
            recording.backendId != backendId)) || recording.backendNativeId.empty()) {
            response=errorResponse(404,"continue_watching_recording_not_found");
            return true;
        }
        const auto states=repository_->findForActorBackendNative(
            actorRef, backendId, recording.backendNativeId);
        std::int64_t revision=0;
        for (const auto& state:states) {
            if (state.backendNativeId==recording.backendNativeId &&
                state.revision>0) {
                revision=state.revision;
                break;
            }
        }
        response.statusCode=200;
        response.contentType="application/json";
        response.headers["Cache-Control"]="no-store";
        response.body="{\"revision\":"+std::to_string(revision)+"}";
        return true;
    }

    if (operation == "list") {
        const auto items = service_->list(actorRef, backendId);
        const auto currentRecordings = historyProjectionRecordings(*recordings_, backendId, items);
        response.statusCode = 200;
        response.contentType = "application/json";
        response.headers["Cache-Control"] = "no-store";
        response.body = serializeContinueWatching(items, currentRecordings, publicRecordingIdLookup_,
                publicBrowser, publicHistoryArtworkLookup_);
            if (response.body.empty())
                response = errorResponse(503, "recording_identity_unavailable");
        return true;
    }

    const std::string operationId = parser.stringValue("operationId");
    if (recordingId.empty() || operationId.empty()) {
        response = errorResponse(400, "continue_watching_recording_operation_required");
        return true;
    }

    // P1 opt-in CAS. The legacy protocol remains backwards-compatible;
    // the current Browser frontend opts in, so a late Browser pause/stop
    // cannot blindly overwrite a newer linked Device playback checkpoint.
    if (publicBrowser || parser.hasNumber("expectedRevision")) {
        const long long expected=parser.numberValue("expectedRevision",-1);
        if (expected<0) {
            response=errorResponse(400,"continue_watching_revision_invalid");
            return true;
        }
        ContinueWatchingMutationResult updated;
        if (operation=="progress") {
            const long long position=parser.numberValue("positionSeconds",-1);
            if (position<0 || position>INT_MAX) {
                response=errorResponse(400,"continue_watching_position_invalid");
                return true;
            }
            updated=service_->recordProgressConditional(
                actorRef,backendId,recordingId,static_cast<int>(position),
                parser.boolValue("resumeSupported",false),operationId,expected);
        } else if (operation=="clear") {
            updated=service_->clearConditional(
                actorRef,backendId,recordingId,operationId,expected);
        } else {
            response=errorResponse(400,"continue_watching_operation_invalid");
            return true;
        }
        using Status=ContinueWatchingMutationStatus;
        if(updated.status==Status::conflict) {
            response=errorResponse(409,"continue_watching_revision_conflict");
            response.body="{\"error\":{\"code\":\"continue_watching_revision_conflict\"},"
                "\"currentRevision\":"+std::to_string(updated.revision)+"}";
            return true;
        }
        if(updated.status==Status::invalid) {
            response=errorResponse(400,"continue_watching_invalid_request");
            return true;
        }
        if(updated.status==Status::unavailable) {
            response=errorResponse(503,"continue_watching_write_failed");
            return true;
        }
        if (updated.status == Status::applied &&
            (operation == "clear" || parser.boolValue("notifyLive") ||
             updated.revision == 1 ||
             updated.revision % ContinueWatchingLiveRevisionInterval == 0))
            pendingProgressBackends_.insert(backendId);
        response.statusCode=200;
        response.contentType="application/json";
        response.headers["Cache-Control"]="no-store";
        response.body="{\"ok\":true,\"revision\":"+
            std::to_string(updated.revision)+
            ",\"replayed\":"+(updated.status==Status::replayed?"true":"false")+"}";
        return true;
    }

    bool success = false;
    if (operation == "progress") {
        const long long position = parser.numberValue("positionSeconds", -1);
        if (position < 0 || position > INT_MAX) {
            response = errorResponse(400, "continue_watching_position_invalid");
            return true;
        }
        success = service_->recordProgress(
            actorRef,
            backendId,
            recordingId,
            static_cast<int>(position),
            parser.boolValue("resumeSupported", false),
            operationId);
    } else if (operation == "clear") {
        success = service_->clear(actorRef, backendId, recordingId, operationId);
    } else {
        response = errorResponse(400, "continue_watching_operation_invalid");
        return true;
    }

    if (!success) {
        response = errorResponse(503, "continue_watching_write_failed");
        return true;
    }
    pendingProgressBackends_.insert(backendId);
    response.statusCode = 200;
    response.contentType = "application/json";
    response.headers["Cache-Control"] = "no-store";
    response.body = "{\"ok\":true}";
    return true;
}
