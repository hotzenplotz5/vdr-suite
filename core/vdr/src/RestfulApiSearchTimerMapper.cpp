#include "RestfulApiSearchTimerMapper.h"

#include "JsonStringDecoder.h"

#include <cctype>
#include <string>
#include <vector>

namespace {

std::size_t skipWhitespace(const std::string& text, std::size_t pos)
{
    while (pos < text.size() && std::isspace(static_cast<unsigned char>(text[pos]))) {
        ++pos;
    }
    return pos;
}

std::size_t findMatching(const std::string& text, std::size_t start, char openChar, char closeChar)
{
    bool inString = false;
    bool escaped = false;
    int depth = 0;

    for (std::size_t i = start; i < text.size(); ++i) {
        char c = text[i];

        if (inString) {
            if (escaped) {
                escaped = false;
            } else if (c == '\\') {
                escaped = true;
            } else if (c == '"') {
                inString = false;
            }
            continue;
        }

        if (c == '"') {
            inString = true;
            continue;
        }

        if (c == openChar) {
            ++depth;
        } else if (c == closeChar) {
            --depth;
            if (depth == 0) {
                return i;
            }
        }
    }

    return std::string::npos;
}

std::string getArrayField(
    const std::string& objectText,
    const std::string& fieldName)
{
    const std::string key = "\"" + fieldName + "\"";
    std::size_t keyPos = objectText.find(key);
    if (keyPos == std::string::npos) {
        return "";
    }

    std::size_t colon = objectText.find(':', keyPos + key.size());
    if (colon == std::string::npos) {
        return "";
    }

    std::size_t arrayStart = objectText.find('[', colon + 1);
    if (arrayStart == std::string::npos) {
        return "";
    }

    std::size_t arrayEnd = findMatching(objectText, arrayStart, '[', ']');
    if (arrayEnd == std::string::npos) {
        return "";
    }

    return objectText.substr(arrayStart, arrayEnd - arrayStart + 1);
}

std::vector<std::string> splitTopLevelObjects(const std::string& arrayText)
{
    std::vector<std::string> objects;
    std::size_t pos = 0;

    while (pos < arrayText.size()) {
        std::size_t start = arrayText.find('{', pos);
        if (start == std::string::npos) {
            break;
        }

        std::size_t end = findMatching(arrayText, start, '{', '}');
        if (end == std::string::npos) {
            break;
        }

        objects.push_back(arrayText.substr(start, end - start + 1));
        pos = end + 1;
    }

    return objects;
}

std::string unescapeJsonString(const std::string& value)
{
    return vdrsuite::decodeJsonStringEscapes(value);
}

std::string getStringField(const std::string& objectText, const std::string& fieldName)
{
    const std::string key = "\"" + fieldName + "\"";
    std::size_t keyPos = objectText.find(key);
    if (keyPos == std::string::npos) {
        return "";
    }

    std::size_t colon = objectText.find(':', keyPos + key.size());
    if (colon == std::string::npos) {
        return "";
    }

    std::size_t quoteStart = skipWhitespace(objectText, colon + 1);
    if (quoteStart >= objectText.size() || objectText[quoteStart] != '"') {
        return "";
    }

    bool escaped = false;
    for (std::size_t i = quoteStart + 1; i < objectText.size(); ++i) {
        char c = objectText[i];

        if (escaped) {
            escaped = false;
            continue;
        }

        if (c == '\\') {
            escaped = true;
            continue;
        }

        if (c == '"') {
            return unescapeJsonString(objectText.substr(quoteStart + 1, i - quoteStart - 1));
        }
    }

    return "";
}

// Native RESTfulAPI emits time_t as a JSON number; legacy providers can
// supply a string. Preserve the digits without an int32 narrowing and keep
// zero (no bound) equivalent to an absent value.
std::string getValidityField(const std::string& objectText, const std::string& name)
{
    const std::string key = "\"" + name + "\"";
    const auto keyPos = objectText.find(key);
    if (keyPos == std::string::npos) return "";
    const auto colon = objectText.find(':', keyPos + key.size());
    if (colon == std::string::npos) return "";
    const auto start = skipWhitespace(objectText, colon + 1);
    if (start == objectText.size()) return "";
    if (objectText[start] == '"') {
        const auto value = getStringField(objectText, name);
        return value == "0" ? "" : value;
    }
    auto end = start;
    while (end < objectText.size() && std::isdigit(static_cast<unsigned char>(objectText[end]))) ++end;
    if (end == start) return "";
    const auto tail = skipWhitespace(objectText, end);
    if (tail < objectText.size() && objectText[tail] != ',' && objectText[tail] != '}') return "";
    const auto value = objectText.substr(start, end - start);
    return value == "0" ? "" : value;
}

// RESTfulAPI transports blacklist_ids and ext_epg_info as JSON arrays.
// Older provider snapshots may still use delimited strings.
std::string getListField(
    const std::string& objectText, const std::string& fieldName)
{
    const std::string key = "\"" + fieldName + "\"";
    const std::size_t field = objectText.find(key);
    if (field == std::string::npos) return {};
    const std::size_t colon = objectText.find(':', field + key.size());
    if (colon == std::string::npos) return {};
    const std::size_t start = skipWhitespace(objectText, colon + 1U);
    if (start >= objectText.size() || objectText[start] != '[')
        return getStringField(objectText, fieldName);
    const std::size_t close = findMatching(objectText, start, '[', ']');
    if (close == std::string::npos) return {};
    const std::string list = objectText.substr(start, close - start + 1U);
    std::size_t offset = 1U;
    std::vector<std::string> values;
    while (offset < list.size())
    {
        offset = skipWhitespace(list, offset);
        if (offset < list.size() && list[offset] == ']')
            return values.empty() ? "" : [&values]() {
                std::string result;
                for (const auto& item : values)
                {
                    if (!result.empty()) result += ',';
                    result += item;
                }
                return result;
            }();
        if (offset >= list.size() || list[offset++] != '"')
            return {};
        std::string encoded;
        bool escaped = false;
        bool complete = false;
        while (offset < list.size())
        {
            const char c = list[offset++];
            if (!escaped && c == '"')
            {
                complete = true;
                break;
            }
            encoded.push_back(c);
            if (escaped) escaped = false;
            else if (c == '\\') escaped = true;
        }
        if (!complete) return {};
        values.push_back(unescapeJsonString(encoded));
        offset = skipWhitespace(list, offset);
        if (offset < list.size() && list[offset] == ',')
        {
            ++offset;
            continue;
        }
        if (offset >= list.size() || list[offset] != ']')
            return {};
    }
    return {};
}

int getIntField(const std::string& objectText, const std::string& fieldName, int fallback = 0)
{
    const std::string key = "\"" + fieldName + "\"";
    std::size_t keyPos = objectText.find(key);
    if (keyPos == std::string::npos) {
        return fallback;
    }

    std::size_t colon = objectText.find(':', keyPos + key.size());
    if (colon == std::string::npos) {
        return fallback;
    }

    std::size_t pos = skipWhitespace(objectText, colon + 1);
    if (pos >= objectText.size()) {
        return fallback;
    }

    bool negative = false;
    if (objectText[pos] == '-') {
        negative = true;
        ++pos;
    }

    if (pos >= objectText.size() || !std::isdigit(static_cast<unsigned char>(objectText[pos]))) {
        return fallback;
    }

    int value = 0;
    while (pos < objectText.size() && std::isdigit(static_cast<unsigned char>(objectText[pos]))) {
        value = value * 10 + (objectText[pos] - '0');
        ++pos;
    }

    return negative ? -value : value;
}

bool getBoolField(
    const std::string& objectText,
    const std::string& fieldName,
    bool fallback = false)
{
    const std::string key = "\"" + fieldName + "\"";
    std::size_t keyPos = objectText.find(key);

    if (keyPos == std::string::npos) {
        return fallback;
    }

    std::size_t colon = objectText.find(':', keyPos + key.size());

    if (colon == std::string::npos) {
        return fallback;
    }

    std::size_t pos = skipWhitespace(objectText, colon + 1);

    if (pos >= objectText.size()) {
        return fallback;
    }

    if (objectText.compare(pos, 4, "true") == 0) {
        return true;
    }

    if (objectText.compare(pos, 5, "false") == 0) {
        return false;
    }

    if (objectText[pos] == '"') {
        const std::string value = getStringField(objectText, fieldName);
        return value == "true" ||
            value == "1" ||
            value == "yes";
    }

    if (objectText[pos] == '-' ||
        std::isdigit(static_cast<unsigned char>(objectText[pos]))) {
        return getIntField(objectText, fieldName, fallback ? 1 : 0) != 0;
    }

    return fallback;
}

SearchTimerState mapState(const std::string& objectText)
{
    if (objectText.find("\"use_as_searchtimer\"") == std::string::npos)
        return SearchTimerState::Unknown;
    const int useAsSearchTimer = getIntField(objectText, "use_as_searchtimer", 1);
    return useAsSearchTimer == 0
        ? SearchTimerState::Inactive
        : SearchTimerState::Active;
}

} // namespace

bool RestfulApiSearchTimerMapper::completeCatalogue(
    const std::string& json, std::size_t parsedCount)
{
    const int count = getIntField(json, "count", -1);
    const int total = getIntField(json, "total", -1);
    if (count < 0 || count != total ||
        static_cast<std::size_t>(count) != parsedCount)
        return false;

    // Do not silently discard array values other than objects, unclosed
    // objects, missing separators or a trailing comma. The mapper is
    // intentionally permissive for general reads; lifecycle retirement
    // requires a much stricter, complete source inventory.
    const std::string array = getArrayField(json, "searchtimers");
    if (array.size() < 2U || array.front() != '[' ||
        array.back() != ']') return false;
    std::size_t pos = 1U, objects = 0U;
    bool afterComma = false;
    for (;;)
    {
        pos = skipWhitespace(array, pos);
        if (pos >= array.size()) return false;
        if (array[pos] == ']')
            return !afterComma && pos + 1U == array.size() &&
                objects == parsedCount;
        if (array[pos] != '{') return false;
        const std::size_t close = findMatching(array, pos, '{', '}');
        if (close == std::string::npos) return false;
        ++objects;
        pos = skipWhitespace(array, close + 1U);
        if (pos >= array.size()) return false;
        if (array[pos] == ']')
            return pos + 1U == array.size() && objects == parsedCount;
        if (array[pos] != ',') return false;
        ++pos;
        afterComma = true;
    }
}

std::vector<SearchTimer> RestfulApiSearchTimerMapper::parseSearchTimers(
    const std::string& backendId,
    const std::string& json)
{
    std::vector<SearchTimer> timers;
    const std::string arrayText = getArrayField(json, "searchtimers");

    for (const std::string& objectText : splitTopLevelObjects(arrayText)) {
        const int id = getIntField(objectText, "id", -1);
        const std::string search = getStringField(objectText, "search");

        if (backendId.empty() || id < 0 || search.empty()) {
            continue;
        }

        SearchTimer timer = SearchTimer::create(
            SearchTimerId::fromBackendNativeId(
                backendId,
                std::to_string(id)),
            search,
            search,
            mapState(objectText));

        timer.recordingOptions().setDirectory(
            getStringField(objectText, "directory"));
        timer.recordingOptions().setPriority(
            getIntField(objectText, "priority", 0));
        timer.recordingOptions().setLifetime(
            getIntField(objectText, "lifetime", 0));
        timer.scheduleOptions().setMarginStartMinutes(
            getIntField(objectText, "margin_start", 0));
        timer.scheduleOptions().setMarginStopMinutes(
            getIntField(objectText, "margin_stop", 0));
        timer.scheduleOptions().setUseVps(
            getBoolField(objectText, "use_vps", false));
        const int channelMode = getIntField(objectText, "use_channel", 0);
        timer.filterOptions().setUseChannel(channelMode != 0);
        timer.filterOptions().setChannelMode(channelMode);
        timer.filterOptions().setUseTime(
            getBoolField(objectText, "use_time", false));
        timer.filterOptions().setStartTime(
            getIntField(objectText, "start_time", 0));
        timer.filterOptions().setStopTime(
            getIntField(objectText, "stop_time", 0));
        timer.filterOptions().setDayOfWeek(
            getIntField(objectText, "dayofweek", 0));
        timer.filterOptions().setUseDayOfWeek(
            getBoolField(objectText, "use_dayofweek", false));
        timer.filterOptions().setUseDuration(
            getBoolField(objectText, "use_duration", false));
        timer.filterOptions().setDurationMinMinutes(
            getIntField(objectText, "duration_min", 0));
        timer.filterOptions().setDurationMaxMinutes(
            getIntField(objectText, "duration_max", 0));

        timer.comparisonOptions().setCompareTitle(
            getBoolField(
                objectText,
                "use_title",
                getBoolField(objectText, "compare_title", false)));
        timer.comparisonOptions().setCompareSubtitle(
            getBoolField(
                objectText,
                "use_subtitle",
                getBoolField(objectText, "compare_subtitle", false)));
        timer.comparisonOptions().setCompareSummary(
            getBoolField(
                objectText,
                "use_description",
                getBoolField(objectText, "compare_summary", false)));
        if (objectText.find("\"compare_title\"") != std::string::npos)
            timer.comparisonOptions().setRepeatCompareTitle(
                getBoolField(objectText, "compare_title", false));
        if (objectText.find("\"compare_subtitle\"") != std::string::npos)
            timer.comparisonOptions().setRepeatCompareSubtitle(
                getBoolField(objectText, "compare_subtitle", false));
        if (objectText.find("\"compare_summary\"") != std::string::npos)
            timer.comparisonOptions().setRepeatCompareSummary(
                getBoolField(objectText, "compare_summary", false));
        timer.comparisonOptions().setCompareCategories(
            getBoolField(objectText, "compare_categories", false));
        timer.comparisonOptions().setCompareTime(
            getBoolField(objectText, "compare_time", false));

        timer.repeatOptions().setAvoidRepeats(
            getBoolField(objectText, "avoid_repeats", false));
        timer.repeatOptions().setAllowedRepeats(
            getIntField(objectText, "allowed_repeats", 0));
        timer.repeatOptions().setRepeatsWithinDays(
            getIntField(objectText, "repeats_within_days", 0));

        timer.channelOptions().setChannels(
            getStringField(objectText, "channels"));
        // Native channel boundaries can be VDR channel identifiers rather
        // than integers; preserve the exact identity for Browser readback.
        timer.channelOptions().setChannelMinId(
            getStringField(objectText, "channel_min"));
        timer.channelOptions().setChannelMaxId(
            getStringField(objectText, "channel_max"));
        timer.channelOptions().setChannelMin(
            getIntField(objectText, "channel_min", 0));
        timer.channelOptions().setChannelMax(
            getIntField(objectText, "channel_max", 0));

        timer.seriesOptions().setUseSeriesRecording(
            getBoolField(objectText, "use_series_recording", false));
        timer.seriesOptions().setKeepRecordings(
            getIntField(objectText, "keep_recs", 0));
        timer.seriesOptions().setDeleteMode(
            getIntField(objectText, "del_mode", 0));
        timer.seriesOptions().setSearchTimerAction(
            getIntField(objectText, "search_timer_action", 0));

        timer.blacklistOptions().setBlacklistMode(
            getIntField(objectText, "blacklist_mode", 0));
        timer.blacklistOptions().setBlacklistIds(
            getListField(objectText, "blacklist_ids"));

        timer.matchOptions().setMode(
            getIntField(objectText, "mode", 0));
        timer.matchOptions().setMatchCase(
            getBoolField(objectText, "match_case", false));
        timer.matchOptions().setTolerance(
            getIntField(objectText, "tolerance", 0));
        timer.matchOptions().setSummaryMatch(
            getIntField(objectText, "summary_match", 0));

        timer.extendedEpgOptions().setUseExtendedEpgInfo(
            getBoolField(objectText, "use_ext_epg_info", false));
        timer.extendedEpgOptions().setExtendedEpgInfo(
            getListField(objectText, "ext_epg_info"));
        timer.extendedEpgOptions().setIgnoreMissingEpgCategories(
            getBoolField(objectText, "ignore_missing_epg_cats", false));
        timer.extendedEpgOptions().setContentDescriptors(
            getStringField(objectText, "content_descriptors"));

        timer.validityOptions().setUseInFavorites(
            getBoolField(objectText, "use_in_favorites", false));
        timer.validityOptions().setActiveFrom(
            getValidityField(objectText, "use_as_searchtimer_from"));
        timer.validityOptions().setActiveUntil(
            getValidityField(objectText, "use_as_searchtimer_til"));

        timer.actionOptions().setPauseOnRecordings(
            getBoolField(objectText, "pause_on_recs", false));
        timer.actionOptions().setSwitchMinutesBefore(
            getIntField(objectText, "switch_min_before", 0));
        timer.actionOptions().setUnmuteSoundOnSwitch(
            getBoolField(objectText, "unmute_sound_on_switch", false));
        timer.actionOptions().setDeleteRecordingsAfterDays(
            getIntField(objectText, "del_recs_after_days", 0));
        timer.actionOptions().setDeleteAfterCountRecordings(
            getIntField(objectText, "del_after_count_recs", 0));
        timer.actionOptions().setDeleteAfterDaysOfFirstRecording(
            getIntField(objectText, "del_after_days_of_first_rec", 0));

        timers.push_back(timer);
    }

    return timers;
}
