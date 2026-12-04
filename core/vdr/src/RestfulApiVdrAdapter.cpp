#include "RestfulApiVdrAdapter.h"

#include "HttpRequest.h"
#include "HttpResponse.h"
#include "RestfulApiChannelMapper.h"
#include "RestfulApiEventMapper.h"
#include "RestfulApiRecordingMapper.h"
#include "RestfulApiRecordingMetadataEnricher.h"
#include "RestfulApiStatusMapper.h"
#include "RestfulApiTimerConflictMapper.h"
#include "RestfulApiTimerMapper.h"

#include <cctype>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

long long parseIntegerField(const std::string& json, const std::string& fieldName)
{
    const std::string quotedField = "\"" + fieldName + "\"";
    const std::size_t fieldPosition = json.find(quotedField);

    if (fieldPosition == std::string::npos) {
        return 0;
    }

    const std::size_t colonPosition = json.find(':', fieldPosition + quotedField.size());

    if (colonPosition == std::string::npos) {
        return 0;
    }

    std::size_t valueStart = colonPosition + 1;

    while (valueStart < json.size() && std::isspace(static_cast<unsigned char>(json[valueStart]))) {
        ++valueStart;
    }

    std::size_t valueEnd = valueStart;

    while (valueEnd < json.size() && std::isdigit(static_cast<unsigned char>(json[valueEnd]))) {
        ++valueEnd;
    }

    if (valueEnd == valueStart) {
        return 0;
    }

    try {
        return std::stoll(json.substr(valueStart, valueEnd - valueStart));
    } catch (...) {
        return 0;
    }
}

std::string parseStringField(const std::string& json, const std::string& fieldName)
{
    const std::string quotedField = "\"" + fieldName + "\"";
    const std::size_t fieldPosition = json.find(quotedField);

    if (fieldPosition == std::string::npos) {
        return "";
    }

    const std::size_t colonPosition = json.find(':', fieldPosition + quotedField.size());

    if (colonPosition == std::string::npos) {
        return "";
    }

    std::size_t valueStart = colonPosition + 1;

    while (valueStart < json.size() && std::isspace(static_cast<unsigned char>(json[valueStart]))) {
        ++valueStart;
    }

    if (valueStart >= json.size() || json[valueStart] != '"') {
        return "";
    }

    ++valueStart;

    const std::size_t valueEnd = json.find('"', valueStart);

    if (valueEnd == std::string::npos) {
        return "";
    }

    return json.substr(valueStart, valueEnd - valueStart);
}

std::string appendQueryOption(const std::string& url, bool& hasQuery, const std::string& name, const std::string& value)
{
    std::string result = url;
    result += hasQuery ? "&" : "?";
    result += name;
    result += "=";
    result += value;
    hasQuery = true;
    return result;
}

} // namespace

RestfulApiVdrAdapter::RestfulApiVdrAdapter(VdrConfig config, IHttpClient& httpClient)
    : config_(config),
      httpClient_(httpClient)
{
}

VdrStatus RestfulApiVdrAdapter::getStatus() const
{
    HttpRequest request;
    request.method = "GET";
    request.url = "/info.json";
    request.headers["Accept"] = "application/json";

    HttpResponse response = httpClient_.execute(request);

    return RestfulApiStatusMapper::parseStatus(response.body, config_, response.statusCode);
}

std::vector<VdrChannel> RestfulApiVdrAdapter::getChannels() const
{
    HttpRequest request;
    request.method = "GET";
    request.url = "/channels.json";
    request.headers["Accept"] = "application/json";

    HttpResponse response = httpClient_.execute(request);

    if (response.statusCode != 200) {
        return {};
    }

    return RestfulApiChannelMapper::parseChannels(response.body);
}

std::vector<VdrEvent> RestfulApiVdrAdapter::getEvents() const
{
    VdrEventQuery query;
    return getEvents(query);
}

std::vector<VdrEvent> RestfulApiVdrAdapter::getEvents(const VdrEventQuery& query) const
{
    return readEvents(query, false);
}

std::vector<VdrEvent> RestfulApiVdrAdapter::getEventsForRefresh(const VdrEventQuery& query) const
{
    return readEvents(query, true);
}

std::vector<VdrEvent> RestfulApiVdrAdapter::readEvents(const VdrEventQuery& query, bool refresh) const
{
    HttpRequest request;
    request.method = "GET";
    request.url = buildEventsUrl(query);
    request.headers["Accept"] = "application/json";

    HttpResponse response = httpClient_.execute(request);

    if (response.statusCode != 200) {
        if (refresh)
            throw std::runtime_error("EPG provider HTTP status " + std::to_string(response.statusCode));
        return {};
    }

    return RestfulApiEventMapper::parseEvents(response.body);
}

std::string RestfulApiVdrAdapter::buildEventsUrl(const VdrEventQuery& query)
{
    std::string url = "/events";

    if (!query.channelId.empty()) {
        url += "/";
        url += query.channelId;
    }

    if (!query.eventId.empty()) {
        url += "/";
        url += query.eventId;
    }

    url += ".json";

    const bool hasEventQueryOptions =
        query.from >= 0 ||
        query.timespan > 0 ||
        query.start >= 0 ||
        query.limit > 0 ||
        query.channelEventLimit > 0 ||
        query.onlyCount;

    if (query.channelId.empty() &&
        query.eventId.empty() &&
        !hasEventQueryOptions) {
        return url;
    }

    bool hasQuery = false;

    if (query.from >= 0) {
        url = appendQueryOption(url, hasQuery, "from", std::to_string(query.from));
    }

    if (query.timespan > 0) {
        url = appendQueryOption(url, hasQuery, "timespan", std::to_string(query.timespan));
    }

    if (query.start >= 0) {
        url = appendQueryOption(url, hasQuery, "start", std::to_string(query.start));
    }

    if (query.limit > 0) {
        url = appendQueryOption(url, hasQuery, "limit", std::to_string(query.limit));
    }

    if (query.channelEventLimit > 0) {
        url = appendQueryOption(url, hasQuery, "chevents", std::to_string(query.channelEventLimit));
    }

    if (query.onlyCount) {
        url = appendQueryOption(url, hasQuery, "only_count", "true");
    }

    return url;
}

std::vector<VdrTimer> RestfulApiVdrAdapter::getTimers() const
{
    HttpRequest request;
    request.method = "GET";
    request.url = "/timers.json";
    request.headers["Accept"] = "application/json";

    HttpResponse response = httpClient_.execute(request);

    if (response.statusCode != 200) {
        return {};
    }

    return RestfulApiTimerMapper::parseTimers(response.body);
}

VdrTimerConflictReport RestfulApiVdrAdapter::getTimerConflictReport() const
{
    HttpRequest request;
    request.method = "GET";
    request.url = "/searchtimers/conflicts.json";
    request.headers["Accept"] = "application/json";

    HttpResponse response = httpClient_.execute(request);

    return RestfulApiTimerConflictMapper::parseReport(
        response.body,
        response.statusCode);
}

std::vector<VdrRecording> RestfulApiVdrAdapter::getRecordings() const
{
    return readRecordings(false);
}

std::vector<VdrRecording> RestfulApiVdrAdapter::getRecordingsForRefresh() const
{
    return readRecordings(true);
}

std::vector<VdrRecording> RestfulApiVdrAdapter::readRecordings(bool refresh) const
{
    HttpRequest request;
    request.method = "GET";
    request.url = "/recordings.json";
    request.headers["Accept"] = "application/json";

    HttpResponse response = httpClient_.execute(request);

    if (response.statusCode != 200) {
        if (refresh)
            throw std::runtime_error("Recording provider HTTP status " + std::to_string(response.statusCode));
        return {};
    }

    std::vector<VdrRecording> recordings =
        refresh ? RestfulApiRecordingMapper::parseRecordingsForRefresh(response.body)
                : RestfulApiRecordingMapper::parseRecordings(response.body);

    RestfulApiRecordingMetadataEnricher::enrich(
        response.body,
        recordings);

    return recordings;
}

VdrChangeState RestfulApiVdrAdapter::getChangeState() const
{
    HttpRequest request;
    request.method = "GET";
    request.url = "/change-state.json";
    request.headers["Accept"] = "application/json";

    HttpResponse response = httpClient_.execute(request);

    VdrChangeState state;

    if (response.statusCode != 200) {
        state.readAvailable = false;
        return state;
    }

    state.bootId = parseStringField(response.body, "bootID");
    state.channelsVersion = parseIntegerField(response.body, "channelsUpdate");
    state.recordingsVersion = parseIntegerField(response.body, "recordingsUpdate");
    state.timersVersion = parseIntegerField(response.body, "timersUpdate");
    state.eventsVersion = parseIntegerField(response.body, "eventsUpdate");

    return state;
}
