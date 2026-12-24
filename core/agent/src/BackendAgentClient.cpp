#include "BackendAgentClient.h"
#include "BackendAgentCurlProxyCompatibility.h"
#include "BackendAgentBasicAuthorization.h"
#include "MediaToolsAgentExecutor.h"
#include "MediaImport.h"
#include "MediaImportRecordingEvidence.h"
#include "SuiteBridgeControlSocketPath.h"
#include "BackendAgentChannelObservation.h"
#include "BackendAgentChannelObservationJson.h"
#include "BackendAgentCommandClient.h"
#include "BackendAgentCommandHintParser.h"
#include "BackendAgentCommandJson.h"
#include "BackendAgentPhaseTiming.h"
#include "BackendAgentLifecycle.h"
#include "BackendAgentNativeTimerCreate.h"
#include "BackendAgentNativeTimerDelete.h"
#include "BackendAgentNativeTimerModify.h"

#include <curl/curl.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cctype>
#include <climits>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <utility>

namespace
{
constexpr std::size_t MaximumResponseBytes = 16U * 1024U;
constexpr std::size_t MaximumObservationRequestBytes = 1024U * 1024U;
constexpr std::size_t MaximumLocalFileBytes = 16U * 1024U;
std::once_flag CurlInitialization;
bool CurlInitialized = false;

void initializeCurl()
{
    CurlInitialized = curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
}

std::int64_t unixNow()
{
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

// Health and channel observations have independent persistent lineages.
// Only the pure 0 -> 1 / n -> n + 1 progression is common: preserve each
// caller's own cursor reset, pending journal and exhausted reason code.
bool advanceObservationSnapshotGeneration(std::uint64_t& generation)
{
    if (generation >= static_cast<std::uint64_t>(
            std::numeric_limits<std::int64_t>::max()))
        return false;
    generation = generation == 0 ? 1 : generation + 1;
    return true;
}

// Fast command polls and ordinary heartbeats must pass the same executor
// and native transport selection. Construct a fresh value on each call:
// neither credentials nor local capabilities are cached across generations.
BackendAgentCommandClientContext currentCommandContext(
    const BackendAgentClientState& state, const std::string& instanceId)
{
    return {state.agentId, state.credentialSecret, state.backendId,
            instanceId, state.backendGeneration};
}

std::string generateOpaqueId(const std::string& prefix, std::size_t bytes)
{
    if (prefix.empty() || bytes < 8 || bytes > 32) return {};
    std::ifstream random("/dev/urandom", std::ios::binary);
    if (!random) return {};
    static const char Hex[] = "0123456789abcdef";
    std::string value = prefix;
    value.reserve(prefix.size() + bytes * 2);
    for (std::size_t index = 0; index < bytes; ++index)
    {
        unsigned char byte = 0;
        random.read(reinterpret_cast<char*>(&byte), 1);
        if (!random) return {};
        value.push_back(Hex[(byte >> 4U) & 0x0fU]);
        value.push_back(Hex[byte & 0x0fU]);
    }
    return value;
}

bool safeIdentifier(const std::string& value)
{
    if (value.empty() || value.size() > 128) return false;
    return std::all_of(value.begin(), value.end(), [](unsigned char character) {
        return std::isalnum(character) || character == '-' || character == '_' ||
            character == '.' || character == ':';
    });
}

bool safeSoftwareVersion(const std::string& value)
{
    return !value.empty() && value.size() <= 128 &&
        std::none_of(value.begin(), value.end(), [](unsigned char character) {
            return character < 0x20U || character == 0x7fU;
        });
}

bool loopbackHost(const std::string& host)
{
    return host == "127.0.0.1" || host == "::1" || host == "localhost";
}

bool validCapabilities(
    const std::vector<std::string>& adapters,
    const std::vector<std::string>& domains)
{
    static const std::vector<std::string> AllowedAdapters = {
        "suitebridge", "restfulapi", "svdrp", "channels-conf"};
    static const std::vector<std::string> AllowedDomains = {
        "backend-health", "channels", "epg", "recordings", "timers",
        "searchtimers", "metadata", "osd"};
    if (adapters.size() + domains.size() > 32) return false;
    const auto allAllowed = [](const std::vector<std::string>& values,
                               const std::vector<std::string>& allowed) {
        std::vector<std::string> unique = values;
        std::sort(unique.begin(), unique.end());
        if (std::adjacent_find(unique.begin(), unique.end()) != unique.end()) return false;
        return std::all_of(values.begin(), values.end(), [&](const std::string& value) {
            return std::find(allowed.begin(), allowed.end(), value) != allowed.end();
        });
    };
    return allAllowed(adapters, AllowedAdapters) && allAllowed(domains, AllowedDomains);
}

bool onlyAllowedKeys(
    const std::map<std::string, std::string>& values,
    const std::vector<std::string>& allowed)
{
    return std::all_of(values.begin(), values.end(), [&](const auto& value) {
        return std::find(allowed.begin(), allowed.end(), value.first) != allowed.end();
    });
}

bool containsControl(const std::string& value)
{
    return std::any_of(value.begin(), value.end(), [](unsigned char character) {
        return character < 0x20U || character == 0x7fU;
    });
}

std::string trim(std::string value)
{
    while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front())))
        value.erase(value.begin());
    while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back())))
        value.pop_back();
    return value;
}

bool strictUnsigned(const std::string& value, std::uint64_t& parsed)
{
    if (value.empty() || value.size() > 20 ||
        !std::all_of(value.begin(), value.end(), [](unsigned char character) {
            return std::isdigit(character) != 0;
        }))
    {
        return false;
    }
    errno = 0;
    char* end = nullptr;
    const unsigned long long candidate = std::strtoull(value.c_str(), &end, 10);
    if (errno != 0 || end == nullptr || *end != '\0') return false;
    parsed = static_cast<std::uint64_t>(candidate);
    return true;
}

bool strictInt(const std::string& value, int minimum, int maximum, int& parsed)
{
    std::uint64_t candidate = 0;
    if (!strictUnsigned(value, candidate) || candidate > static_cast<std::uint64_t>(INT_MAX) ||
        candidate < static_cast<std::uint64_t>(minimum) ||
        candidate > static_cast<std::uint64_t>(maximum))
    {
        return false;
    }
    parsed = static_cast<int>(candidate);
    return true;
}

std::vector<std::string> splitCsv(const std::string& value)
{
    std::vector<std::string> result;
    std::size_t start = 0;
    while (start <= value.size())
    {
        const std::size_t comma = value.find(',', start);
        const std::string part = trim(value.substr(
            start, comma == std::string::npos ? std::string::npos : comma - start));
        if (!part.empty()) result.push_back(part);
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    return result;
}

bool readProtectedKeyValueFile(
    const std::string& path,
    std::map<std::string, std::string>& values,
    std::string& reasonCode,
    bool protectedMode)
{
    values.clear();
    struct stat status{};
    if (lstat(path.c_str(), &status) != 0)
    {
        reasonCode = errno == ENOENT ? "local_file_not_found" : "local_file_stat_failed";
        return false;
    }
    if (!S_ISREG(status.st_mode))
    {
        reasonCode = "local_file_not_regular";
        return false;
    }
    if (protectedMode && (status.st_mode & (S_IRWXG | S_IRWXO)) != 0)
    {
        reasonCode = "local_file_permissions_too_open";
        return false;
    }
    if (status.st_size < 0 || static_cast<std::size_t>(status.st_size) > MaximumLocalFileBytes)
    {
        reasonCode = "local_file_too_large";
        return false;
    }
    std::ifstream input(path);
    if (!input)
    {
        reasonCode = "local_file_open_failed";
        return false;
    }
    std::string line;
    while (std::getline(input, line))
    {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line.front() == '#') continue;
        const std::size_t separator = line.find('=');
        if (separator == std::string::npos)
        {
            reasonCode = "local_file_invalid_line";
            return false;
        }
        const std::string key = trim(line.substr(0, separator));
        const std::string value = line.substr(separator + 1);
        if (key.empty() || key.size() > 128 || value.size() > 4096 ||
            containsControl(key) || containsControl(value) || values.count(key) != 0)
        {
            reasonCode = "local_file_invalid_value";
            return false;
        }
        values[key] = value;
    }
    return true;
}

bool syncParentDirectory(const std::string& path)
{
    const std::size_t separator = path.find_last_of('/');
    const std::string parent = separator == std::string::npos
        ? "."
        : separator == 0
            ? "/"
            : path.substr(0, separator);
    const int descriptor = open(
        parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (descriptor < 0) return false;
    const bool synced = fsync(descriptor) == 0;
    const bool closed = close(descriptor) == 0;
    return synced && closed;
}

bool writeAll(int descriptor, const std::string& content)
{
    std::size_t written = 0;
    while (written < content.size())
    {
        const ssize_t result = ::write(
            descriptor, content.data() + written, content.size() - written);
        if (result < 0)
        {
            if (errno == EINTR) continue;
            return false;
        }
        if (result == 0) return false;
        written += static_cast<std::size_t>(result);
    }
    return true;
}

bool writeProtectedFileAtomically(
    const std::string& path,
    const std::string& content,
    std::string& reasonCode,
    std::size_t maximumBytes = MaximumLocalFileBytes)
{
    if (path.empty() || content.empty() || content.size() > maximumBytes)
    {
        reasonCode = "local_file_invalid_content";
        return false;
    }
    const std::string temporary = path + ".tmp." + std::to_string(getpid());
    const int descriptor = open(
        temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (descriptor < 0)
    {
        reasonCode = "local_file_create_failed";
        return false;
    }
    const bool complete = writeAll(descriptor, content) && fsync(descriptor) == 0;
    const int closeResult = close(descriptor);
    if (!complete || closeResult != 0 || rename(temporary.c_str(), path.c_str()) != 0)
    {
        unlink(temporary.c_str());
        reasonCode = "local_file_atomic_write_failed";
        return false;
    }
    if (chmod(path.c_str(), 0600) != 0 || !syncParentDirectory(path))
    {
        reasonCode = "local_file_permission_failed";
        return false;
    }
    return true;
}

bool readProtectedFile(
    const std::string& path,
    std::string& content,
    std::string& reasonCode,
    std::size_t maximumBytes)
{
    content.clear();
    struct stat status{};
    if (lstat(path.c_str(), &status) != 0)
    {
        reasonCode = errno == ENOENT ? "local_file_not_found" : "local_file_stat_failed";
        return false;
    }
    if (!S_ISREG(status.st_mode))
    {
        reasonCode = "local_file_not_regular";
        return false;
    }
    if ((status.st_mode & (S_IRWXG | S_IRWXO)) != 0)
    {
        reasonCode = "local_file_permissions_too_open";
        return false;
    }
    if (status.st_size <= 0 || static_cast<std::size_t>(status.st_size) > maximumBytes)
    {
        reasonCode = "local_file_too_large";
        return false;
    }
    std::ifstream input(path, std::ios::binary);
    if (!input)
    {
        reasonCode = "local_file_open_failed";
        return false;
    }
    content.assign(
        std::istreambuf_iterator<char>(input),
        std::istreambuf_iterator<char>());
    if (input.bad() || content.empty() || content.size() > maximumBytes)
    {
        content.clear();
        reasonCode = "local_file_read_failed";
        return false;
    }
    reasonCode = "local_file_loaded";
    return true;
}

bool removeProtectedFile(const std::string& path, std::string& reasonCode)
{
    if (unlink(path.c_str()) != 0 && errno != ENOENT)
    {
        reasonCode = "local_file_remove_failed";
        return false;
    }
    if (!syncParentDirectory(path))
    {
        reasonCode = "local_file_parent_sync_failed";
        return false;
    }
    reasonCode = "local_file_removed";
    return true;
}

std::string jsonEscape(const std::string& value)
{
    std::ostringstream output;
    for (unsigned char character : value)
    {
        switch (character)
        {
            case '"': output << "\\\""; break;
            case '\\': output << "\\\\"; break;
            case '\n': output << "\\n"; break;
            case '\r': output << "\\r"; break;
            case '\t': output << "\\t"; break;
            default:
                if (character >= 0x20U) output << static_cast<char>(character);
        }
    }
    return output.str();
}

std::size_t skipSpace(const std::string& body, std::size_t position)
{
    while (position < body.size() &&
           std::isspace(static_cast<unsigned char>(body[position]))) ++position;
    return position;
}

bool jsonString(const std::string& body, const std::string& key, std::string& value,
                std::size_t maximumBytes = 4096)
{
    value.clear();
    const std::string needle = "\"" + key + "\"";
    std::size_t position = body.find(needle);
    if (position == std::string::npos) return false;
    position = body.find(':', position + needle.size());
    if (position == std::string::npos) return false;
    position = skipSpace(body, position + 1);
    if (position >= body.size() || body[position] != '"') return false;
    ++position;
    while (position < body.size())
    {
        const char character = body[position++];
        if (character == '"') return true;
        if (character == '\\' || static_cast<unsigned char>(character) < 0x20U) return false;
        value.push_back(character);
        if (value.size() > maximumBytes) return false;
    }
    return false;
}

bool jsonUnsigned(const std::string& body, const std::string& key, std::uint64_t& value)
{
    const std::string needle = "\"" + key + "\"";
    std::size_t position = body.find(needle);
    if (position == std::string::npos) return false;
    position = body.find(':', position + needle.size());
    if (position == std::string::npos) return false;
    position = skipSpace(body, position + 1);
    const std::size_t start = position;
    while (position < body.size() &&
           std::isdigit(static_cast<unsigned char>(body[position]))) ++position;
    if (start == position) return false;
    const std::size_t delimiter = skipSpace(body, position);
    if (delimiter >= body.size() ||
        (body[delimiter] != ',' && body[delimiter] != '}')) return false;
    if (!strictUnsigned(body.substr(start, position - start), value)) return false;
    return value <= static_cast<std::uint64_t>(
        std::numeric_limits<std::int64_t>::max());
}

std::string jsonArray(const std::vector<std::string>& values)
{
    std::ostringstream output;
    output << '[';
    for (std::size_t index = 0; index < values.size(); ++index)
    {
        if (index != 0) output << ',';
        output << '"' << jsonEscape(values[index]) << '"';
    }
    output << ']';
    return output.str();
}

struct CurlWriteState
{
    std::string* body = nullptr;
};

std::size_t curlWrite(char* data, std::size_t size, std::size_t count, void* userData)
{
    if (size != 0 && count > SIZE_MAX / size) return 0;
    const std::size_t bytes = size * count;
    auto* state = static_cast<CurlWriteState*>(userData);
    if (state == nullptr || state->body == nullptr ||
        state->body->size() > MaximumResponseBytes ||
        bytes > MaximumResponseBytes - state->body->size())
    {
        return 0;
    }
    state->body->append(data, bytes);
    return bytes;
}

struct CurlCommandHintState
{
    const std::function<void()>* onHint;
    const std::function<bool()>* cancelled;
    vdrsuite::agent::BackendAgentCommandHintParser parser;
    bool statusOk = false;
    bool eventStream = false;
    bool accepted = false;
};

std::size_t curlHintHeader(char* data, std::size_t size, std::size_t count, void* opaque)
{
    if (size != 0 && count > SIZE_MAX / size) return 0;
    const auto bytes = size * count;
    auto& state = *static_cast<CurlCommandHintState*>(opaque);
    try {
        std::string line(data, bytes);
        if (line.rfind("HTTP/", 0) == 0) {
            const auto space = line.find(' ');
            state.statusOk = space != std::string::npos &&
                line.compare(space + 1, 3, "200") == 0;
            state.eventStream = state.accepted = false;
        } else if (line == "\r\n" || line == "\n") {
            state.accepted = state.statusOk && state.eventStream;
        } else {
            std::transform(line.begin(), line.end(), line.begin(),
                [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (line.rfind("content-type:", 0) == 0) {
                const auto value = line.substr(13);
                state.eventStream = trim(value.substr(0, value.find(';'))) == "text/event-stream";
            }
        }
    } catch (...) { return 0; }
    return bytes;
}

std::size_t curlHintWrite(char* data, std::size_t size, std::size_t count, void* opaque)
{
    if (size != 0 && count > SIZE_MAX / size) return 0;
    const auto bytes = size * count;
    auto& state = *static_cast<CurlCommandHintState*>(opaque);
    try {
        if (state.accepted && !state.parser.feed(data, bytes, *state.onHint))
            return 0;
    } catch (...) { return 0; }
    return bytes;
}

int curlHintProgress(void* opaque, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
    try {
        return (*static_cast<CurlCommandHintState*>(opaque)->cancelled)() ? 1 : 0;
    } catch (...) { return 1; }
}

// One outbound reader per synchronized Agent. It never reads or writes the
// durable local inbox or runtime state after taking its context copy.
class CommandHintReceiver
{
public:
    ~CommandHintReceiver() { stop(); }
    bool started() const { return thread_.joinable(); }

    bool start(IBackendAgentControlPlaneTransport& transport,
        BackendAgentCommandClientContext context, int initialSeconds, int maximumSeconds)
    {
        if (started()) return true;
        stopping_.store(false);
        try {
            thread_ = std::thread([this, &transport, context = std::move(context),
                initialSeconds, maximumSeconds] {
                int delay = initialSeconds;
                while (!stopping_.load()) {
                    int status = 0;
                    try {
                        status = transport.readCommandHints(context, [this] {
                            std::lock_guard<std::mutex> lock(mutex_);
                            connected_ = pending_ = true;
                            changed_.notify_all();
                        }, [this] { return stopping_.load(); });
                    } catch (...) { /* Existing command path remains available. */ }
                    std::unique_lock<std::mutex> lock(mutex_);
                    const bool wasConnected = connected_;
                    connected_ = false;
                    changed_.notify_all();
                    if (status == 404 || status == 405) return; // older Core
                    if (wasConnected) delay = initialSeconds;
                    changed_.wait_for(lock, std::chrono::seconds(delay),
                        [this] { return stopping_.load(); });
                    if (!wasConnected)
                        delay = std::min(maximumSeconds,
                            delay > maximumSeconds / 2 ? maximumSeconds : delay * 2);
                }
            });
        } catch (...) { return false; }
        return true;
    }

    void stop()
    {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stopping_.store(true);
        }
        changed_.notify_all();
        if (thread_.joinable()) thread_.join();
        std::lock_guard<std::mutex> lock(mutex_);
        connected_ = pending_ = false;
    }

    void request()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        pending_ = true;
        changed_.notify_all();
    }

    bool wait(int milliseconds, bool legacyFastPoll)
    {
        std::unique_lock<std::mutex> lock(mutex_);
        changed_.wait_for(lock, std::chrono::milliseconds(milliseconds),
            [this] { return pending_ || stopping_.load(); });
        if (pending_) { pending_ = false; return true; }
        // Timed network reads are only the already-existing fallback when
        // the optional event stream has not supplied its initial hint.
        return legacyFastPoll && !connected_ && !stopping_.load();
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    std::atomic<bool> stopping_{false};
    bool connected_ = false;
    bool pending_ = false;
    std::thread thread_;
};

bool safeProtocolPath(const std::string& path)
{
    return path.rfind("/api/agent/v1/", 0) == 0 && path.size() <= 128 &&
        path.find('?') == std::string::npos && path.find('#') == std::string::npos &&
        !containsControl(path);
}

std::string responseErrorCode(const BackendAgentTransportResponse& response)
{
    std::string code;
    return jsonString(response.body, "code", code) ? code : "agent_protocol_rejected";
}

bool commandPollFailureRequiresResynchronization(
    const std::string& reasonCode)
{
    // A transport-only miss on the high-frequency command poll does not
    // invalidate the authenticated Agent lease. The next bounded poll retries
    // against the same fenced context. Protocol/auth/generation/lease failures
    // remain fail-closed and force the existing synchronization path.
    return reasonCode != "protected_transport_failed";
}
}

CurlBackendAgentControlPlaneTransport::CurlBackendAgentControlPlaneTransport(
    BackendAgentClientConfig config)
    : config_(std::move(config))
{
}

bool CurlBackendAgentControlPlaneTransport::validProtectedControlPlaneUrl(
    const std::string& url)
{
    // Packaged local first-run connects only to the same-host daemon.
    if (url == "http://127.0.0.1:18080") return true;
    static const std::string Prefix = "https://";
    if (url.rfind(Prefix, 0) != 0 || url.size() <= Prefix.size() ||
        url.size() > 4096 || containsControl(url) ||
        std::any_of(url.begin(), url.end(), [](unsigned char character) {
            return std::isspace(character) != 0;
        }) ||
        url.find('@') != std::string::npos ||
        url.find('?') != std::string::npos || url.find('#') != std::string::npos ||
        url.find('\\') != std::string::npos)
    {
        return false;
    }
    const std::size_t path = url.find('/', Prefix.size());
    const std::string authority = url.substr(
        Prefix.size(), path == std::string::npos ? std::string::npos : path - Prefix.size());
    return !authority.empty() && authority != "." && authority != ".." &&
        url.back() != '/';
}

BackendAgentTransportResponse CurlBackendAgentControlPlaneTransport::postEnrollment(
    const std::string& enrollmentId,
    const std::string& enrollmentToken,
    const std::string& path,
    const std::string& body)
{
    return perform(
        path, body, "VDR-Suite-Enrollment " + enrollmentId + ":" + enrollmentToken,
        {}, {});
}

BackendAgentTransportResponse CurlBackendAgentControlPlaneTransport::postAuthenticated(
    const std::string& agentId,
    const std::string& credentialSecret,
    const std::string& path,
    const std::string& body)
{
    return perform(path, body, {}, agentId, credentialSecret);
}

int CurlBackendAgentControlPlaneTransport::readCommandHints(
    const BackendAgentCommandClientContext& context,
    const std::function<void()>& onHint,
    const std::function<bool()>& cancelled)
{
    BackendAgentCommandPollRequest scope;
    scope.backendId = context.backendId;
    scope.agentInstanceId = context.agentInstanceId;
    scope.backendGeneration = context.backendGeneration;
    scope.refreshCapabilities = false;
    return perform("/api/agent/v1/commands/events",
        serializeBackendAgentCommandPollRequestJson(scope), {},
        context.agentId, context.credentialSecret, &onHint, &cancelled).statusCode;
}

BackendAgentTransportResponse CurlBackendAgentControlPlaneTransport::perform(
    const std::string& path,
    const std::string& body,
    const std::string& enrollmentAuthorization,
    const std::string& basicLogin,
    const std::string& basicSecret,
    const std::function<void()>* onHint,
    const std::function<bool()>* cancelled)
{
    const bool streaming = onHint && cancelled;
    BackendAgentTransportResponse response;
    const std::size_t maximumRequestBytes =
        path == "/api/agent/v1/observations/channels"
            ? MaximumObservationRequestBytes
            : MaximumResponseBytes;
    if (!validProtectedControlPlaneUrl(config_.controlPlaneUrl) ||
        !safeProtocolPath(path) || body.size() > maximumRequestBytes ||
        containsControl(enrollmentAuthorization) || containsControl(basicLogin) ||
        containsControl(basicSecret) ||
        config_.connectTimeoutMilliseconds < 100 ||
        config_.connectTimeoutMilliseconds > 30000 ||
        config_.requestTimeoutMilliseconds < config_.connectTimeoutMilliseconds ||
        config_.requestTimeoutMilliseconds > 60000)
    {
        response.errorCode = "invalid_transport_configuration";
        return response;
    }

    std::call_once(CurlInitialization, initializeCurl);
    if (!CurlInitialized)
    {
        response.errorCode = "transport_initialization_failed";
        return response;
    }
    CURL* handle = curl_easy_init();
    if (handle == nullptr)
    {
        response.errorCode = "transport_initialization_failed";
        return response;
    }

    const std::string url = config_.controlPlaneUrl + path;
    curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Content-Type: application/json");
    headers = curl_slist_append(headers, streaming
        ? "Accept: text/event-stream" : "Accept: application/json");
    if (!enrollmentAuthorization.empty())
    {
        const std::string authorization = "Authorization: " + enrollmentAuthorization;
        headers = curl_slist_append(headers, authorization.c_str());
    }
    else if (!basicLogin.empty())
    {
        // MLD's libcurl can send HTTP headers but lacks its Basic auth feature.
        // The credential remains confined to the protected request header.
        const std::string authorization = "Authorization: " +
            vdrsuite::agent::backendAgentBasicAuthorizationValue(
                basicLogin, basicSecret);
        headers = curl_slist_append(headers, authorization.c_str());
    }

    CurlWriteState writeState{&response.body};
    CurlCommandHintState hintState{onHint, cancelled, {}, false, false, false};
    bool configured = headers != nullptr;
    const char* failedOption = configured ? "none" : "headers";
    CURLcode setupError = configured ? CURLE_OK : CURLE_OUT_OF_MEMORY;
    // Preserve the existing curl settings and fail-closed policy. Record only
    // the name and numeric error of the first failing setting; never the URL,
    // request body, auth header or any enrollment/identity secret.
    auto setOption = [&](const char* label, CURLoption option, auto value) {
        if (!configured) return;
        const CURLcode code = curl_easy_setopt(handle, option, value);
        if (code != CURLE_OK)
        {
            configured = false;
            failedOption = label;
            setupError = code;
        }
    };
    setOption("url", CURLOPT_URL, url.c_str());
    setOption("headers", CURLOPT_HTTPHEADER, headers);
    setOption("post", CURLOPT_POST, 1L);
    setOption("postfields", CURLOPT_POSTFIELDS, body.data());
    setOption("postfieldsize", CURLOPT_POSTFIELDSIZE_LARGE,
              static_cast<curl_off_t>(body.size()));
    setOption("useragent", CURLOPT_USERAGENT, "vdr-suite-backend-agent/1");
    setOption("nosignal", CURLOPT_NOSIGNAL, 1L);
    setOption("followlocation", CURLOPT_FOLLOWLOCATION, 0L);
    setOption("maxredirs", CURLOPT_MAXREDIRS, 0L);
    setOption("ssl_verifypeer", CURLOPT_SSL_VERIFYPEER, 1L);
    setOption("ssl_verifyhost", CURLOPT_SSL_VERIFYHOST, 2L);
    setOption("netrc", CURLOPT_NETRC, CURL_NETRC_IGNORED);
    // MLD builds libcurl without proxy support. Disabling an absent proxy
    // feature can return CURLE_UNKNOWN_OPTION (48) or CURLE_NOT_BUILT_IN;
    // either means there is no proxy support to disable. On normal builds
    // the explicit empty proxy still prevents environment proxy injection.
    // Every other option and error remains fail-closed.
    if (configured)
    {
        const CURLcode proxyResult = curl_easy_setopt(handle, CURLOPT_PROXY, "");
        if (!vdrsuite::agent::proxyDisableOptionAccepted(proxyResult))
        {
            configured = false;
            failedOption = "proxy";
            setupError = proxyResult;
        }
    }
    const bool localLoopback = config_.controlPlaneUrl == "http://127.0.0.1:18080";
    setOption("protocols", CURLOPT_PROTOCOLS_STR, localLoopback ? "http" : "https");
    setOption("redir_protocols", CURLOPT_REDIR_PROTOCOLS_STR,
              localLoopback ? "http" : "https");
    // Preserve main's fast command poll while using the MLD-compatible transport.
    const bool fastCommandPoll = path == "/api/agent/v1/commands/poll";
    // Match the existing two-minute SSE admission lifetime; a bounded
    // transport timeout also repairs broken intermediaries.
    const long requestTimeout = streaming ? 125000L : fastCommandPoll
        ? std::min(config_.requestTimeoutMilliseconds, 2000L)
        : config_.requestTimeoutMilliseconds;
    const long connectTimeout =
        std::min(config_.connectTimeoutMilliseconds, requestTimeout);
    setOption("connecttimeout", CURLOPT_CONNECTTIMEOUT_MS, connectTimeout);
    setOption("timeout", CURLOPT_TIMEOUT_MS, requestTimeout);
    if (streaming) {
        setOption("writefunction", CURLOPT_WRITEFUNCTION, curlHintWrite);
        setOption("writedata", CURLOPT_WRITEDATA, &hintState);
        setOption("headerfunction", CURLOPT_HEADERFUNCTION, curlHintHeader);
        setOption("headerdata", CURLOPT_HEADERDATA, &hintState);
        setOption("noprogress", CURLOPT_NOPROGRESS, 0L);
        setOption("xferinfofunction", CURLOPT_XFERINFOFUNCTION, curlHintProgress);
        setOption("xferinfodata", CURLOPT_XFERINFODATA, &hintState);
        setOption("low_speed_limit", CURLOPT_LOW_SPEED_LIMIT, 1L);
        setOption("low_speed_time", CURLOPT_LOW_SPEED_TIME, 30L);
    } else {
        setOption("writefunction", CURLOPT_WRITEFUNCTION, curlWrite);
        setOption("writedata", CURLOPT_WRITEDATA, &writeState);
    }
    if (!config_.caCertificatePath.empty())
        setOption("cainfo", CURLOPT_CAINFO, config_.caCertificatePath.c_str());
    const CURLcode result = configured ? curl_easy_perform(handle) : CURLE_FAILED_INIT;
    long status = 0;
    if (result != CURLE_OK && !(streaming &&
            (result == CURLE_ABORTED_BY_CALLBACK || result == CURLE_OPERATION_TIMEDOUT)))
    {
        const curl_version_info_data* runtime = curl_version_info(CURLVERSION_NOW);
        const char* curlVersion =
            runtime != nullptr && runtime->version != nullptr
                ? runtime->version : "unknown";
        if (!configured)
        {
            std::fprintf(stderr,
                "BACKEND_AGENT_CURL_DIAG=SETUP_FAILED option=%s code=%d runtime=%s\n",
                failedOption, static_cast<int>(setupError), curlVersion);
        }
        else
        {
            std::fprintf(stderr,
                "BACKEND_AGENT_CURL_DIAG=PERFORM_FAILED code=%d runtime=%s\n",
                static_cast<int>(result), curlVersion);
        }
    }
    if (result == CURLE_OK || streaming)
        curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &status);
    curl_slist_free_all(headers);
    curl_easy_cleanup(handle);

    response.statusCode = static_cast<int>(status);
    response.transportSucceeded = result == CURLE_OK;
    if (!response.transportSucceeded)
    {
        response.body.clear();
        response.errorCode = "protected_transport_failed";
    }
    else if (response.statusCode < 200 || response.statusCode >= 300)
    {
        response.errorCode = responseErrorCode(response);
    }
    return response;
}

BackendAgentClientRuntime::BackendAgentClientRuntime(
    BackendAgentClientConfig config,
    IBackendAgentControlPlaneTransport& transport,
    Sleep sleep,
    Log log,
    SleepMilliseconds sleepMilliseconds)
    : config_(std::move(config)),
      transport_(transport),
      sleep_(sleep ? std::move(sleep) : Sleep([](int seconds) {
          std::this_thread::sleep_for(std::chrono::seconds(seconds));
      })),
      sleepMilliseconds_(
          sleepMilliseconds
              ? std::move(sleepMilliseconds)
              : SleepMilliseconds([](int milliseconds) {
                    std::this_thread::sleep_for(
                        std::chrono::milliseconds(milliseconds));
                })),
      log_(std::move(log)),
      agentInstanceId_(generateOpaqueId("agi_", 16))
{
}

const BackendAgentClientState& BackendAgentClientRuntime::state() const
{
    return state_;
}

const std::string& BackendAgentClientRuntime::agentInstanceId() const
{
    return agentInstanceId_;
}

void BackendAgentClientRuntime::log(const std::string& message) const
{
    if (log_) log_(message);
}

bool BackendAgentClientRuntime::loadConfig(
    const std::string& path,
    BackendAgentClientConfig& config,
    std::string& reasonCode)
{
    std::map<std::string, std::string> values;
    if (!readProtectedKeyValueFile(path, values, reasonCode, false)) return false;
    static const std::vector<std::string> Allowed = {
        "CONTROL_PLANE_URL", "BACKEND_ID", "IDENTITY_PATH", "ENROLLMENT_PATH",
        "CA_CERTIFICATE_PATH", "CHANNELS_CONF_PATH", "COMMAND_STATE_PATH", "SOFTWARE_VERSION", "ADAPTERS",
        "OBSERVATION_DOMAINS", "COMMAND_TYPES",
        "SUITEBRIDGE_HOST", "SUITEBRIDGE_PORT", "SUITEBRIDGE_CONTROL_SOCKET_PATH",
        "HEARTBEAT_INTERVAL_SECONDS", "RECONNECT_INITIAL_SECONDS",
        "RECONNECT_MAXIMUM_SECONDS", "CONNECT_TIMEOUT_MILLISECONDS",
        "REQUEST_TIMEOUT_MILLISECONDS",
        "MEDIA_FFMPEG_PATH", "MEDIA_FFPROBE_PATH", "MEDIA_VDR_PATH",
        "MEDIA_IMPORT_H264_CRF", "MEDIA_IMPORT_H264_PRESET",
        "MEDIA_SHRINK_H265_CRF", "MEDIA_SHRINK_H265_PRESET",
        "MEDIA_VAAPI_RENDER_DEVICE"};
    for (const auto& value : values)
    {
        if (std::find(Allowed.begin(), Allowed.end(), value.first) == Allowed.end())
        {
            reasonCode = "unknown_configuration_key";
            return false;
        }
    }
    config.controlPlaneUrl = values["CONTROL_PLANE_URL"];
    config.backendId = values["BACKEND_ID"];
    config.identityPath = values["IDENTITY_PATH"];
    config.enrollmentPath = values["ENROLLMENT_PATH"];
    config.caCertificatePath = values["CA_CERTIFICATE_PATH"];
    if (!values["CHANNELS_CONF_PATH"].empty())
        config.channelsConfPath = values["CHANNELS_CONF_PATH"];
    if (!values["COMMAND_STATE_PATH"].empty())
        config.commandStatePath = values["COMMAND_STATE_PATH"];
    if (!values["SOFTWARE_VERSION"].empty()) config.softwareVersion = values["SOFTWARE_VERSION"];
    config.adapters = splitCsv(values["ADAPTERS"]);
    if (!values["OBSERVATION_DOMAINS"].empty())
        config.observationDomains = splitCsv(values["OBSERVATION_DOMAINS"]);
    config.commandTypes = splitCsv(values["COMMAND_TYPES"]);
    config.suiteBridgeHost = values["SUITEBRIDGE_HOST"];
    config.suiteBridgePort = 0;
    config.suiteBridgeControlSocketPath =
        values["SUITEBRIDGE_CONTROL_SOCKET_PATH"];
    if (!config.suiteBridgeControlSocketPath.empty() &&
        !vdrsuite::agent::validSuiteBridgeControlSocketPath(
            config.suiteBridgeControlSocketPath))
    {
        reasonCode = "invalid_suitebridge_control_socket_path";
        return false;
    }
    // Exact paths from the existing root-owned, backend-scoped Agent file.
    // No new HTTP fields, plugin registry or owner-assignable command.
    const vdrsuite::mediatools::MediaToolExecutables defaults;
    config.mediaFfmpegPath = values.count("MEDIA_FFMPEG_PATH")
        ? values["MEDIA_FFMPEG_PATH"] : defaults.ffmpeg;
    config.mediaFfprobePath = values.count("MEDIA_FFPROBE_PATH")
        ? values["MEDIA_FFPROBE_PATH"] : defaults.ffprobe;
    config.mediaVdrPath = values.count("MEDIA_VDR_PATH")
        ? values["MEDIA_VDR_PATH"] : defaults.vdr;
    const vdrsuite::mediatools::MediaToolExecutables tools{
        config.mediaFfmpegPath, config.mediaFfprobePath, config.mediaVdrPath};
    if (!tools.valid()) {
        reasonCode = "invalid_media_tool_executable_path";
        return false;
    }
    config.mediaEncoding = {}; // Missing keys always restore 0-config defaults.
    auto& enc = config.mediaEncoding;
    if (values.count("MEDIA_IMPORT_H264_CRF") &&
        !strictInt(values["MEDIA_IMPORT_H264_CRF"], 0, 51, enc.importH264Crf)) {
        reasonCode = "invalid_media_import_h264_crf";
        return false;
    }
    if (values.count("MEDIA_SHRINK_H265_CRF") &&
        !strictInt(values["MEDIA_SHRINK_H265_CRF"], 0, 51, enc.shrinkH265Crf)) {
        reasonCode = "invalid_media_shrink_h265_crf";
        return false;
    }
    if (values.count("MEDIA_IMPORT_H264_PRESET"))
        enc.importH264Preset = values["MEDIA_IMPORT_H264_PRESET"];
    if (values.count("MEDIA_SHRINK_H265_PRESET"))
        enc.shrinkH265Preset = values["MEDIA_SHRINK_H265_PRESET"];
    if (values.count("MEDIA_VAAPI_RENDER_DEVICE"))
        enc.vaapiRenderDevice = values["MEDIA_VAAPI_RENDER_DEVICE"];
    if (!vdrsuite::mediatools::MediaEncodingSettings::validPreset(
            enc.importH264Preset)) {
        reasonCode = "invalid_media_import_h264_preset";
        return false;
    }
    if (!vdrsuite::mediatools::MediaEncodingSettings::validPreset(
            enc.shrinkH265Preset)) {
        reasonCode = "invalid_media_shrink_h265_preset";
        return false;
    }
    if (!enc.valid()) {
        reasonCode = "invalid_media_vaapi_render_device";
        return false;
    }
    config.nativeTimerCreateTransport = nullptr;
    config.nativeTimerDeleteTransport = nullptr;
    config.nativeTimerModifyTransport = nullptr;
    if (!values["SUITEBRIDGE_PORT"].empty() &&
        !strictInt(values["SUITEBRIDGE_PORT"], 1, 65535,
                   config.suiteBridgePort))
    {
        reasonCode = "invalid_suitebridge_configuration";
        return false;
    }
    if ((!config.suiteBridgeHost.empty() || config.suiteBridgePort != 0) &&
        (!loopbackHost(config.suiteBridgeHost) ||
         config.suiteBridgePort == 0))
    {
        reasonCode = "invalid_suitebridge_configuration";
        return false;
    }
    if ((!values["HEARTBEAT_INTERVAL_SECONDS"].empty() &&
         !strictInt(values["HEARTBEAT_INTERVAL_SECONDS"], 10, 60,
                    config.heartbeatIntervalSeconds)) ||
        (!values["RECONNECT_INITIAL_SECONDS"].empty() &&
         !strictInt(values["RECONNECT_INITIAL_SECONDS"], 1, 60,
                    config.reconnectInitialSeconds)) ||
        (!values["RECONNECT_MAXIMUM_SECONDS"].empty() &&
         !strictInt(values["RECONNECT_MAXIMUM_SECONDS"], 1, 300,
                    config.reconnectMaximumSeconds)))
    {
        reasonCode = "invalid_configuration_value";
        return false;
    }
    int timeout = 0;
    if (!values["CONNECT_TIMEOUT_MILLISECONDS"].empty())
    {
        if (!strictInt(values["CONNECT_TIMEOUT_MILLISECONDS"], 100, 30000, timeout))
        {
            reasonCode = "invalid_configuration_value";
            return false;
        }
        config.connectTimeoutMilliseconds = timeout;
    }
    if (!values["REQUEST_TIMEOUT_MILLISECONDS"].empty())
    {
        if (!strictInt(values["REQUEST_TIMEOUT_MILLISECONDS"], 100, 60000, timeout))
        {
            reasonCode = "invalid_configuration_value";
            return false;
        }
        config.requestTimeoutMilliseconds = timeout;
    }
    if (!CurlBackendAgentControlPlaneTransport::validProtectedControlPlaneUrl(
            config.controlPlaneUrl) ||
        !safeIdentifier(config.backendId) ||
        config.identityPath.empty() || config.enrollmentPath.empty() ||
        config.channelsConfPath.empty() || config.channelsConfPath.front() != '/' ||
        config.channelsConfPath.size() > 4096 ||
        containsControl(config.channelsConfPath) ||
        config.commandStatePath.empty() || config.commandStatePath.front() != '/' ||
        config.commandStatePath.size() > 4096 || containsControl(config.commandStatePath) ||
        !safeSoftwareVersion(config.softwareVersion) ||
        config.reconnectInitialSeconds > config.reconnectMaximumSeconds ||
        config.requestTimeoutMilliseconds < config.connectTimeoutMilliseconds)
    {
        reasonCode = "invalid_configuration";
        return false;
    }
    if (!validCapabilities(config.adapters, config.observationDomains))
    {
        reasonCode = "invalid_capability_configuration";
        return false;
    }
    const std::vector<std::string> allowedCommandTypes = {
        "probe.noop",
        vdrsuite::agent::kBackendAgentNativeTimerCreateCommandType,
        vdrsuite::agent::kBackendAgentNativeTimerUpdateCommandType,
        vdrsuite::agent::kBackendAgentNativeTimerToggleCommandType,
        vdrsuite::agent::kBackendAgentNativeTimerDeleteCommandType,
    };
    std::vector<std::string> uniqueCommandTypes;
    for (const std::string& type : config.commandTypes)
    {
        if (std::find(
                allowedCommandTypes.begin(),
                allowedCommandTypes.end(),
                type) == allowedCommandTypes.end() ||
            std::find(
                uniqueCommandTypes.begin(),
                uniqueCommandTypes.end(),
                type) != uniqueCommandTypes.end())
        {
            reasonCode = "invalid_command_type_configuration";
            return false;
        }
        uniqueCommandTypes.push_back(type);
    }
    const bool probeNoopConfigured = std::find(
        config.commandTypes.begin(),
        config.commandTypes.end(),
        "probe.noop") != config.commandTypes.end();
    const bool timerCommandsConfigured = std::any_of(
        config.commandTypes.begin(),
        config.commandTypes.end(),
        [](const std::string& type) {
            return type.rfind("vdr.timer.", 0) == 0;
        });
    if ((probeNoopConfigured && config.commandTypes.size() != 1) ||
        (timerCommandsConfigured && config.suiteBridgeHost.empty()))
    {
        reasonCode = "invalid_command_type_configuration";
        return false;
    }
    const bool osdDomain = std::find(config.observationDomains.begin(),
        config.observationDomains.end(), "osd") != config.observationDomains.end();
    if (osdDomain && (config.suiteBridgeHost.empty() || config.heartbeatIntervalSeconds > 30))
    {
        reasonCode = "invalid_osd_source_configuration";
        return false;
    }
    const bool channelsAdapter = std::find(
        config.adapters.begin(), config.adapters.end(), "channels-conf") !=
        config.adapters.end();
    const bool channelsDomain = std::find(
        config.observationDomains.begin(), config.observationDomains.end(), "channels") !=
        config.observationDomains.end();
    if (channelsAdapter != channelsDomain)
    {
        reasonCode = "invalid_channel_source_configuration";
        return false;
    }
    reasonCode = "configuration_loaded";
    return true;
}

bool BackendAgentClientRuntime::loadIdentity(
    const std::string& path,
    BackendAgentClientState& state,
    std::string& reasonCode)
{
    state = BackendAgentClientState{};
    std::map<std::string, std::string> values;
    if (!readProtectedKeyValueFile(path, values, reasonCode, true)) return false;
    static const std::vector<std::string> Allowed = {
        "version", "agent_id", "backend_id", "credential_id",
        "credential_generation", "credential_secret", "backend_generation",
        "heartbeat_sequence", "capability_revision", "pending_rotation_id",
        "pending_credential_generation", "pending_credential_secret",
        "observation_backend_generation", "observation_snapshot_generation",
        "observation_producer_sequence", "pending_observation_kind",
        "pending_observation_snapshot_generation",
        "pending_observation_producer_sequence", "pending_observation_captured_at",
        "pending_observation_resource_revision",
        "pending_observation_heartbeat_sequence",
        "channel_observation_backend_generation",
        "channel_observation_snapshot_generation",
        "channel_observation_producer_sequence",
        "channel_observation_resource_revision"};
    if (!onlyAllowedKeys(values, Allowed))
    {
        reasonCode = "unknown_identity_key";
        return false;
    }
    std::uint64_t credentialGeneration = 0;
    std::uint64_t backendGeneration = 0;
    std::uint64_t heartbeatSequence = 0;
    std::uint64_t capabilityRevision = 0;
    std::uint64_t pendingCredentialGeneration = 0;
    std::uint64_t observationBackendGeneration = 0;
    std::uint64_t observationSnapshotGeneration = 0;
    std::uint64_t observationProducerSequence = 0;
    std::uint64_t pendingObservationSnapshotGeneration = 0;
    std::uint64_t pendingObservationProducerSequence = 0;
    std::uint64_t pendingObservationCapturedAt = 0;
    std::uint64_t pendingObservationHeartbeatSequence = 0;
    std::uint64_t channelObservationBackendGeneration = 0;
    std::uint64_t channelObservationSnapshotGeneration = 0;
    std::uint64_t channelObservationProducerSequence = 0;
    const bool legacyVersion = values["version"] == "1";
    const bool versionTwo = values["version"] == "2";
    const bool currentVersion = values["version"] == "3";
    if ((!legacyVersion && !versionTwo && !currentVersion) ||
        !safeIdentifier(values["agent_id"]) ||
        !safeIdentifier(values["backend_id"]) ||
        !safeIdentifier(values["credential_id"]) ||
        values["credential_secret"].size() < 32 || values["credential_secret"].size() > 1024 ||
        !strictUnsigned(values["credential_generation"], credentialGeneration) ||
        !strictUnsigned(values["backend_generation"], backendGeneration) ||
        !strictUnsigned(values["heartbeat_sequence"], heartbeatSequence) ||
        !strictUnsigned(values["capability_revision"], capabilityRevision) ||
        credentialGeneration > static_cast<std::uint64_t>(
            std::numeric_limits<std::int64_t>::max()) ||
        backendGeneration > static_cast<std::uint64_t>(
            std::numeric_limits<std::int64_t>::max()) ||
        heartbeatSequence > static_cast<std::uint64_t>(
            std::numeric_limits<std::int64_t>::max()) ||
        capabilityRevision > static_cast<std::uint64_t>(
            std::numeric_limits<std::int64_t>::max()))
    {
        reasonCode = "invalid_identity_file";
        return false;
    }
    if (!legacyVersion)
    {
        if (!strictUnsigned(
                values["observation_backend_generation"],
                observationBackendGeneration) ||
            !strictUnsigned(
                values["observation_snapshot_generation"],
                observationSnapshotGeneration) ||
            !strictUnsigned(
                values["observation_producer_sequence"],
                observationProducerSequence) ||
            observationBackendGeneration > static_cast<std::uint64_t>(
                std::numeric_limits<std::int64_t>::max()) ||
            observationSnapshotGeneration > static_cast<std::uint64_t>(
                std::numeric_limits<std::int64_t>::max()) ||
            observationProducerSequence > static_cast<std::uint64_t>(
                std::numeric_limits<std::int64_t>::max()) ||
            (observationProducerSequence != 0 &&
             (observationBackendGeneration == 0 ||
              observationSnapshotGeneration == 0)))
        {
            reasonCode = "invalid_observation_identity_state";
            return false;
        }
    }
    if (currentVersion)
    {
        if (!strictUnsigned(
                values["channel_observation_backend_generation"],
                channelObservationBackendGeneration) ||
            !strictUnsigned(
                values["channel_observation_snapshot_generation"],
                channelObservationSnapshotGeneration) ||
            !strictUnsigned(
                values["channel_observation_producer_sequence"],
                channelObservationProducerSequence) ||
            channelObservationBackendGeneration > static_cast<std::uint64_t>(
                std::numeric_limits<std::int64_t>::max()) ||
            channelObservationSnapshotGeneration > static_cast<std::uint64_t>(
                std::numeric_limits<std::int64_t>::max()) ||
            channelObservationProducerSequence > static_cast<std::uint64_t>(
                std::numeric_limits<std::int64_t>::max()) ||
            (channelObservationProducerSequence != 0 &&
             (channelObservationBackendGeneration == 0 ||
              channelObservationSnapshotGeneration == 0 ||
              !safeIdentifier(values["channel_observation_resource_revision"]))) ||
            (channelObservationProducerSequence == 0 &&
             !values["channel_observation_resource_revision"].empty()))
        {
            reasonCode = "invalid_channel_observation_identity_state";
            return false;
        }
    }

    const bool hasPendingObservation = !values["pending_observation_kind"].empty();
    if (hasPendingObservation &&
        ((values["pending_observation_kind"] != "completeSnapshot" &&
          values["pending_observation_kind"] != "changeBatch") ||
         !strictUnsigned(
             values["pending_observation_snapshot_generation"],
             pendingObservationSnapshotGeneration) ||
         !strictUnsigned(
             values["pending_observation_producer_sequence"],
             pendingObservationProducerSequence) ||
         !strictUnsigned(
             values["pending_observation_captured_at"],
             pendingObservationCapturedAt) ||
         !strictUnsigned(
             values["pending_observation_heartbeat_sequence"],
             pendingObservationHeartbeatSequence) ||
         pendingObservationSnapshotGeneration == 0 ||
         pendingObservationProducerSequence == 0 ||
         pendingObservationCapturedAt > static_cast<std::uint64_t>(
             std::numeric_limits<std::int64_t>::max()) ||
         pendingObservationHeartbeatSequence > static_cast<std::uint64_t>(
             std::numeric_limits<std::int64_t>::max()) ||
         !safeIdentifier(values["pending_observation_resource_revision"])))
    {
        reasonCode = "invalid_pending_observation";
        return false;
    }
    if (!hasPendingObservation &&
        (!values["pending_observation_snapshot_generation"].empty() ||
         !values["pending_observation_producer_sequence"].empty() ||
         !values["pending_observation_captured_at"].empty() ||
         !values["pending_observation_resource_revision"].empty() ||
         !values["pending_observation_heartbeat_sequence"].empty()))
    {
        reasonCode = "invalid_pending_observation";
        return false;
    }

    const bool hasPendingRotation = !values["pending_rotation_id"].empty();
    if (hasPendingRotation &&
        (!safeIdentifier(values["pending_rotation_id"]) ||
         values["pending_credential_secret"].size() < 32 ||
         values["pending_credential_secret"].size() > 1024 ||
         credentialGeneration >= static_cast<std::uint64_t>(
             std::numeric_limits<std::int64_t>::max()) ||
         !strictUnsigned(
             values["pending_credential_generation"],
             pendingCredentialGeneration) ||
         pendingCredentialGeneration != credentialGeneration + 1))
    {
        reasonCode = "invalid_pending_credential_rotation";
        return false;
    }
    if (!hasPendingRotation &&
        (!values["pending_credential_secret"].empty() ||
         !values["pending_credential_generation"].empty()))
    {
        reasonCode = "invalid_pending_credential_rotation";
        return false;
    }
    state.agentId = values["agent_id"];
    state.backendId = values["backend_id"];
    state.credentialId = values["credential_id"];
    state.credentialSecret = values["credential_secret"];
    state.credentialGeneration = credentialGeneration;
    state.backendGeneration = backendGeneration;
    state.heartbeatSequence = heartbeatSequence;
    state.capabilityRevision = capabilityRevision;
    state.observationBackendGeneration = observationBackendGeneration;
    state.observationSnapshotGeneration = observationSnapshotGeneration;
    state.observationProducerSequence = observationProducerSequence;
    state.channelObservationBackendGeneration =
        channelObservationBackendGeneration;
    state.channelObservationSnapshotGeneration =
        channelObservationSnapshotGeneration;
    state.channelObservationProducerSequence =
        channelObservationProducerSequence;
    state.channelObservationResourceRevision =
        values["channel_observation_resource_revision"];
    if (hasPendingObservation)
    {
        state.pendingObservationKind = values["pending_observation_kind"];
        state.pendingObservationSnapshotGeneration =
            pendingObservationSnapshotGeneration;
        state.pendingObservationProducerSequence =
            pendingObservationProducerSequence;
        state.pendingObservationCapturedAt = static_cast<std::int64_t>(
            pendingObservationCapturedAt);
        state.pendingObservationResourceRevision =
            values["pending_observation_resource_revision"];
        state.pendingObservationHeartbeatSequence =
            pendingObservationHeartbeatSequence;
    }
    if (hasPendingRotation)
    {
        state.pendingRotationId = values["pending_rotation_id"];
        state.pendingCredentialSecret = values["pending_credential_secret"];
        state.pendingCredentialGeneration = pendingCredentialGeneration;
    }
    reasonCode = "identity_loaded";
    return true;
}

bool BackendAgentClientRuntime::loadEnrollmentPackage(
    const std::string& path,
    BackendAgentEnrollmentPackage& package,
    std::string& reasonCode)
{
    package = BackendAgentEnrollmentPackage{};
    std::map<std::string, std::string> values;
    if (!readProtectedKeyValueFile(path, values, reasonCode, true)) return false;
    static const std::vector<std::string> Allowed = {
        "version", "enrollment_id", "backend_id", "enrollment_token"};
    if (!onlyAllowedKeys(values, Allowed))
    {
        reasonCode = "unknown_enrollment_key";
        return false;
    }
    if (values["version"] != "1" ||
        !safeIdentifier(values["enrollment_id"]) ||
        !safeIdentifier(values["backend_id"]) ||
        values["enrollment_token"].size() < 32 || values["enrollment_token"].size() > 1024)
    {
        reasonCode = "invalid_enrollment_file";
        return false;
    }
    package.enrollmentId = values["enrollment_id"];
    package.backendId = values["backend_id"];
    package.enrollmentToken = values["enrollment_token"];
    reasonCode = "enrollment_loaded";
    return true;
}

bool BackendAgentClientRuntime::writeIdentityAtomically(
    const std::string& path,
    const BackendAgentClientState& state,
    std::string& reasonCode)
{
    const bool hasPendingRotation = !state.pendingRotationId.empty();
    const bool hasPendingObservation = !state.pendingObservationKind.empty();
    const bool validPendingObservation = !hasPendingObservation ||
        ((state.pendingObservationKind == "completeSnapshot" ||
          state.pendingObservationKind == "changeBatch") &&
         state.pendingObservationSnapshotGeneration > 0 &&
         state.pendingObservationProducerSequence > 0 &&
         state.pendingObservationCapturedAt >= 0 &&
         safeIdentifier(state.pendingObservationResourceRevision));
    const bool validPendingRotation = !hasPendingRotation ||
        (safeIdentifier(state.pendingRotationId) &&
         state.pendingCredentialSecret.size() >= 32 &&
         state.pendingCredentialSecret.size() <= 1024 &&
         state.credentialGeneration != UINT64_MAX &&
         state.pendingCredentialGeneration == state.credentialGeneration + 1);
    if (!safeIdentifier(state.agentId) ||
        !safeIdentifier(state.backendId) ||
        !safeIdentifier(state.credentialId) ||
        state.credentialSecret.size() < 32 || state.credentialSecret.size() > 1024 ||
        state.credentialGeneration == 0 ||
        !validPendingRotation || !validPendingObservation ||
        state.observationBackendGeneration > static_cast<std::uint64_t>(
            std::numeric_limits<std::int64_t>::max()) ||
        state.observationSnapshotGeneration > static_cast<std::uint64_t>(
            std::numeric_limits<std::int64_t>::max()) ||
        state.observationProducerSequence > static_cast<std::uint64_t>(
            std::numeric_limits<std::int64_t>::max()) ||
        state.channelObservationBackendGeneration > static_cast<std::uint64_t>(
            std::numeric_limits<std::int64_t>::max()) ||
        state.channelObservationSnapshotGeneration > static_cast<std::uint64_t>(
            std::numeric_limits<std::int64_t>::max()) ||
        state.channelObservationProducerSequence > static_cast<std::uint64_t>(
            std::numeric_limits<std::int64_t>::max()) ||
        (state.channelObservationProducerSequence != 0 &&
         (state.channelObservationBackendGeneration == 0 ||
          state.channelObservationSnapshotGeneration == 0 ||
          !safeIdentifier(state.channelObservationResourceRevision))) ||
        (state.channelObservationProducerSequence == 0 &&
         !state.channelObservationResourceRevision.empty()) ||
        (state.observationProducerSequence != 0 &&
         (state.observationBackendGeneration == 0 ||
          state.observationSnapshotGeneration == 0)) ||
        (!hasPendingRotation &&
         (!state.pendingCredentialSecret.empty() ||
          state.pendingCredentialGeneration != 0)) ||
        (!hasPendingObservation &&
         (state.pendingObservationSnapshotGeneration != 0 ||
          state.pendingObservationProducerSequence != 0 ||
          state.pendingObservationCapturedAt != 0 ||
          !state.pendingObservationResourceRevision.empty() ||
          state.pendingObservationHeartbeatSequence != 0)))
    {
        reasonCode = "invalid_identity_state";
        return false;
    }
    std::ostringstream content;
    content << "version=3\n"
            << "agent_id=" << state.agentId << "\n"
            << "backend_id=" << state.backendId << "\n"
            << "credential_id=" << state.credentialId << "\n"
            << "credential_generation=" << state.credentialGeneration << "\n"
            << "credential_secret=" << state.credentialSecret << "\n"
            << "backend_generation=" << state.backendGeneration << "\n"
            << "heartbeat_sequence=" << state.heartbeatSequence << "\n"
            << "capability_revision=" << state.capabilityRevision << "\n"
            << "observation_backend_generation="
            << state.observationBackendGeneration << "\n"
            << "observation_snapshot_generation="
            << state.observationSnapshotGeneration << "\n"
            << "observation_producer_sequence="
            << state.observationProducerSequence << "\n"
            << "channel_observation_backend_generation="
            << state.channelObservationBackendGeneration << "\n"
            << "channel_observation_snapshot_generation="
            << state.channelObservationSnapshotGeneration << "\n"
            << "channel_observation_producer_sequence="
            << state.channelObservationProducerSequence << "\n"
            << "channel_observation_resource_revision="
            << state.channelObservationResourceRevision << "\n";
    if (hasPendingRotation)
    {
        content << "pending_rotation_id=" << state.pendingRotationId << "\n"
                << "pending_credential_generation="
                << state.pendingCredentialGeneration << "\n"
                << "pending_credential_secret="
                << state.pendingCredentialSecret << "\n";
    }
    if (hasPendingObservation)
    {
        content << "pending_observation_kind=" << state.pendingObservationKind << "\n"
                << "pending_observation_snapshot_generation="
                << state.pendingObservationSnapshotGeneration << "\n"
                << "pending_observation_producer_sequence="
                << state.pendingObservationProducerSequence << "\n"
                << "pending_observation_captured_at="
                << state.pendingObservationCapturedAt << "\n"
                << "pending_observation_resource_revision="
                << state.pendingObservationResourceRevision << "\n"
                << "pending_observation_heartbeat_sequence="
                << state.pendingObservationHeartbeatSequence << "\n";
    }
    if (!writeProtectedFileAtomically(path, content.str(), reasonCode)) return false;
    reasonCode = "identity_persisted";
    return true;
}

bool writeBackendAgentEnrollmentPackageAtomically(
    const std::string& path,
    const BackendAgentEnrollmentPackage& package,
    std::string& reasonCode)
{
    if (!safeIdentifier(package.enrollmentId) ||
        !safeIdentifier(package.backendId) ||
        package.enrollmentToken.size() < 32 || package.enrollmentToken.size() > 1024)
    {
        reasonCode = "invalid_enrollment_package";
        return false;
    }
    std::ostringstream content;
    content << "version=1\n"
            << "enrollment_id=" << package.enrollmentId << "\n"
            << "backend_id=" << package.backendId << "\n"
            << "enrollment_token=" << package.enrollmentToken << "\n";
    if (!writeProtectedFileAtomically(path, content.str(), reasonCode)) return false;
    reasonCode = "enrollment_package_persisted";
    return true;
}

bool BackendAgentClientRuntime::persist(std::string& reasonCode)
{
    return writeIdentityAtomically(config_.identityPath, state_, reasonCode);
}

bool BackendAgentClientRuntime::enroll(std::string& reasonCode)
{
    BackendAgentEnrollmentPackage package;
    if (!loadEnrollmentPackage(config_.enrollmentPath, package, reasonCode)) return false;
    if (package.backendId != config_.backendId)
    {
        reasonCode = "enrollment_backend_mismatch";
        return false;
    }
    BackendAgentClientState pending;
    pending.backendId = package.backendId;
    pending.credentialSecret = generateOpaqueId("ags_", 24);
    if (pending.credentialSecret.size() < 32)
    {
        reasonCode = "credential_generation_failed";
        return false;
    }
    const std::string body = "{\"credentialSecret\":\"" +
        jsonEscape(pending.credentialSecret) + "\"}";
    BackendAgentTransportResponse response = transport_.postEnrollment(
        package.enrollmentId, package.enrollmentToken, "/api/agent/v1/enroll", body);
    std::fill(package.enrollmentToken.begin(), package.enrollmentToken.end(), '\0');
    if (!response.transportSucceeded || response.statusCode != 200)
    {
        reasonCode = response.errorCode.empty() ? "enrollment_transport_failed" : response.errorCode;
        return false;
    }
    if (!jsonString(response.body, "agentId", pending.agentId) ||
        !jsonString(response.body, "backendId", pending.backendId) ||
        !jsonString(response.body, "credentialId", pending.credentialId) ||
        !jsonUnsigned(response.body, "credentialGeneration", pending.credentialGeneration) ||
        pending.backendId != config_.backendId)
    {
        reasonCode = "invalid_enrollment_response";
        return false;
    }
    state_ = std::move(pending);
    if (!persist(reasonCode)) return false;
    if (unlink(config_.enrollmentPath.c_str()) != 0 && errno != ENOENT)
    {
        reasonCode = "enrollment_cleanup_failed";
        return false;
    }
    reasonCode = "enrollment_succeeded";
    return true;
}

bool BackendAgentClientRuntime::connect(std::string& reasonCode)
{
    if (!connectWithCredential(
            state_.credentialSecret, state_.credentialGeneration, reasonCode))
    {
        return false;
    }
    return persist(reasonCode);
}

bool BackendAgentClientRuntime::connectWithCredential(
    const std::string& credentialSecret,
    std::uint64_t expectedCredentialGeneration,
    std::string& reasonCode)
{
    if (credentialSecret.size() < 32 || credentialSecret.size() > 1024 ||
        expectedCredentialGeneration == 0)
    {
        reasonCode = "invalid_agent_credential_state";
        return false;
    }
    std::ostringstream body;
    body << "{\"backendId\":\"" << jsonEscape(state_.backendId)
         << "\",\"agentInstanceId\":\"" << jsonEscape(agentInstanceId_)
         << "\",\"protocolVersion\":\"vdr-suite-agent/1\""
         << ",\"softwareVersion\":\"" << jsonEscape(config_.softwareVersion)
         << "\",\"backendGeneration\":" << state_.backendGeneration
         << ",\"heartbeatSequence\":" << state_.heartbeatSequence
         << ",\"capabilityRevision\":" << state_.capabilityRevision << '}';
    const BackendAgentTransportResponse response = transport_.postAuthenticated(
        state_.agentId, credentialSecret, "/api/agent/v1/connect", body.str());
    if (!response.transportSucceeded || response.statusCode != 200)
    {
        reasonCode = response.errorCode.empty() ? "connect_transport_failed" : response.errorCode;
        return false;
    }
    std::string backendId;
    std::string disposition;
    std::uint64_t backendGeneration = 0;
    std::uint64_t credentialGeneration = 0;
    std::uint64_t heartbeatSequence = 0;
    std::uint64_t capabilityRevision = 0;
    if (!jsonString(response.body, "backendId", backendId) ||
        !jsonString(response.body, "disposition", disposition) ||
        !jsonUnsigned(response.body, "backendGeneration", backendGeneration) ||
        !jsonUnsigned(response.body, "credentialGeneration", credentialGeneration) ||
        !jsonUnsigned(response.body, "heartbeatSequence", heartbeatSequence) ||
        !jsonUnsigned(response.body, "capabilityRevision", capabilityRevision) ||
        backendId != state_.backendId || backendGeneration == 0 ||
        credentialGeneration != expectedCredentialGeneration ||
        (disposition != "resume" && disposition != "replace" &&
         disposition != "resync-required"))
    {
        reasonCode = "invalid_connect_response";
        return false;
    }
    state_.backendGeneration = backendGeneration;
    state_.heartbeatSequence = heartbeatSequence;
    state_.capabilityRevision = capabilityRevision;
    if (state_.observationBackendGeneration != backendGeneration ||
        disposition == "resync-required")
    {
        if (!advanceObservationSnapshotGeneration(
                state_.observationSnapshotGeneration))
        {
            reasonCode = "observation_snapshot_generation_exhausted";
            return false;
        }
        state_.observationBackendGeneration = backendGeneration;
        state_.observationProducerSequence = 0;
        state_.pendingObservationKind.clear();
        state_.pendingObservationSnapshotGeneration = 0;
        state_.pendingObservationProducerSequence = 0;
        state_.pendingObservationCapturedAt = 0;
        state_.pendingObservationResourceRevision.clear();
        state_.pendingObservationHeartbeatSequence = 0;
    }
    if (state_.channelObservationBackendGeneration != backendGeneration ||
        disposition == "resync-required")
    {
        if (!advanceObservationSnapshotGeneration(
                state_.channelObservationSnapshotGeneration))
        {
            reasonCode = "channel_observation_snapshot_generation_exhausted";
            return false;
        }
        state_.channelObservationBackendGeneration = backendGeneration;
        state_.channelObservationProducerSequence = 0;
        state_.channelObservationResourceRevision.clear();
        if (!removeProtectedFile(pendingChannelObservationPath(), reasonCode)) return false;
    }
    reasonCode = disposition;
    return true;
}

bool BackendAgentClientRuntime::promotePendingCredential(std::string& reasonCode)
{
    if (state_.pendingRotationId.empty() ||
        state_.pendingCredentialSecret.size() < 32 ||
        state_.credentialGeneration >= static_cast<std::uint64_t>(
            std::numeric_limits<std::int64_t>::max()) ||
        state_.pendingCredentialGeneration != state_.credentialGeneration + 1)
    {
        reasonCode = "invalid_pending_credential_rotation";
        return false;
    }
    std::fill(state_.credentialSecret.begin(), state_.credentialSecret.end(), '\0');
    state_.credentialSecret = std::move(state_.pendingCredentialSecret);
    state_.credentialGeneration = state_.pendingCredentialGeneration;
    state_.pendingRotationId.clear();
    state_.pendingCredentialSecret.clear();
    state_.pendingCredentialGeneration = 0;
    if (!persist(reasonCode)) return false;
    reasonCode = "credential_rotation_promoted";
    return true;
}

bool BackendAgentClientRuntime::submitPendingCredentialRotation(
    const std::string& authenticationSecret,
    std::string& reasonCode)
{
    if (state_.pendingRotationId.empty() ||
        state_.pendingCredentialSecret.size() < 32 ||
        state_.credentialGeneration >= static_cast<std::uint64_t>(
            std::numeric_limits<std::int64_t>::max()) ||
        state_.pendingCredentialGeneration != state_.credentialGeneration + 1)
    {
        reasonCode = "invalid_pending_credential_rotation";
        return false;
    }
    std::ostringstream body;
    body << "{\"backendId\":\"" << jsonEscape(state_.backendId)
         << "\",\"agentInstanceId\":\"" << jsonEscape(agentInstanceId_)
         << "\",\"backendGeneration\":" << state_.backendGeneration
         << ",\"rotationId\":\"" << jsonEscape(state_.pendingRotationId)
         << "\",\"expectedCredentialGeneration\":" << state_.credentialGeneration
         << ",\"credentialSecret\":\""
         << jsonEscape(state_.pendingCredentialSecret) << "\"}";
    const BackendAgentTransportResponse response = transport_.postAuthenticated(
        state_.agentId, authenticationSecret,
        "/api/agent/v1/credentials/rotate", body.str());
    std::uint64_t acceptedGeneration = 0;
    if (!response.transportSucceeded || response.statusCode != 200 ||
        !jsonUnsigned(response.body, "credentialGeneration", acceptedGeneration) ||
        acceptedGeneration != state_.pendingCredentialGeneration)
    {
        reasonCode = response.errorCode.empty()
            ? "credential_rotation_failed"
            : response.errorCode;
        return false;
    }
    reasonCode = "credential_rotation_accepted";
    return true;
}

bool BackendAgentClientRuntime::reconcilePendingCredentialRotation(
    std::string& reasonCode)
{
    if (state_.pendingRotationId.empty())
    {
        reasonCode = "no_pending_credential_rotation";
        return true;
    }

    std::string pendingConnectReason;
    if (connectWithCredential(
            state_.pendingCredentialSecret,
            state_.pendingCredentialGeneration,
            pendingConnectReason))
    {
        if (!promotePendingCredential(reasonCode)) return false;
        reasonCode = "credential_rotation_recovered";
        return true;
    }
    if (pendingConnectReason != "agent_authentication_failed")
    {
        reasonCode = pendingConnectReason;
        return false;
    }

    std::string currentConnectReason;
    if (!connectWithCredential(
            state_.credentialSecret,
            state_.credentialGeneration,
            currentConnectReason))
    {
        reasonCode = currentConnectReason == "agent_authentication_failed"
            ? "credential_rotation_reconciliation_conflict"
            : currentConnectReason;
        return false;
    }
    if (!submitPendingCredentialRotation(state_.credentialSecret, reasonCode))
    {
        synchronized_ = false;
        return false;
    }
    if (!promotePendingCredential(reasonCode)) return false;
    reasonCode = "credential_rotation_resubmitted";
    return true;
}

bool BackendAgentClientRuntime::rotateCredential(std::string& reasonCode)
{
    if (!synchronized_ || state_.backendGeneration == 0 ||
        state_.credentialGeneration == 0 ||
        state_.credentialGeneration == UINT64_MAX)
    {
        reasonCode = "agent_not_synchronized";
        return false;
    }
    if (state_.pendingRotationId.empty())
    {
        state_.pendingRotationId = generateOpaqueId("agr_", 16);
        state_.pendingCredentialSecret = generateOpaqueId("ags_", 24);
        state_.pendingCredentialGeneration = state_.credentialGeneration + 1;
        if (state_.pendingRotationId.empty() ||
            state_.pendingCredentialSecret.size() < 32 ||
            !persist(reasonCode))
        {
            reasonCode = "credential_rotation_preparation_failed";
            return false;
        }
    }

    if (!submitPendingCredentialRotation(state_.credentialSecret, reasonCode))
    {
        synchronized_ = false;
        return false;
    }
    if (!promotePendingCredential(reasonCode))
    {
        synchronized_ = false;
        return false;
    }
    synchronized_ = false;
    if (!synchronize(reasonCode)) return false;
    reasonCode = "credential_rotated";
    return true;
}

bool BackendAgentClientRuntime::publishCapabilities(std::string& reasonCode)
{
    if (state_.capabilityRevision >= static_cast<std::uint64_t>(
            std::numeric_limits<std::int64_t>::max()))
    {
        reasonCode = "capability_revision_exhausted";
        return false;
    }
    const std::uint64_t revision = state_.capabilityRevision + 1;
    std::ostringstream body;
    body << "{\"backendId\":\"" << jsonEscape(state_.backendId)
         << "\",\"agentInstanceId\":\"" << jsonEscape(agentInstanceId_)
         << "\",\"backendGeneration\":" << state_.backendGeneration
         << ",\"capabilityRevision\":" << revision
         << ",\"readOnly\":true,\"adapters\":" << jsonArray(config_.adapters)
         << ",\"observationDomains\":" << jsonArray(config_.observationDomains) << '}';
    const BackendAgentTransportResponse response = transport_.postAuthenticated(
        state_.agentId, state_.credentialSecret, "/api/agent/v1/capabilities", body.str());
    std::uint64_t acceptedRevision = 0;
    if (!response.transportSucceeded || response.statusCode != 200 ||
        !jsonUnsigned(response.body, "capabilityRevision", acceptedRevision) ||
        acceptedRevision != revision)
    {
        reasonCode = response.errorCode.empty() ? "capability_publication_failed" : response.errorCode;
        return false;
    }
    state_.capabilityRevision = acceptedRevision;
    if (!persist(reasonCode)) return false;
    reasonCode = "capabilities_published";
    return true;
}


bool BackendAgentClientRuntime::resetObservationLineage(std::string& reasonCode)
{
    if (!advanceObservationSnapshotGeneration(
            state_.observationSnapshotGeneration))
    {
        reasonCode = "observation_snapshot_generation_exhausted";
        return false;
    }
    state_.observationBackendGeneration = state_.backendGeneration;
    state_.observationProducerSequence = 0;
    state_.pendingObservationKind.clear();
    state_.pendingObservationSnapshotGeneration = 0;
    state_.pendingObservationProducerSequence = 0;
    state_.pendingObservationCapturedAt = 0;
    state_.pendingObservationResourceRevision.clear();
    state_.pendingObservationHeartbeatSequence = 0;
    return persist(reasonCode);
}

bool BackendAgentClientRuntime::preparePendingBackendHealthObservation(
    std::string& reasonCode)
{
    if (!state_.pendingObservationKind.empty())
    {
        reasonCode = "backend_health_observation_already_pending";
        return true;
    }
    if (state_.backendGeneration == 0 || state_.heartbeatSequence == 0)
    {
        reasonCode = "agent_not_synchronized";
        return false;
    }
    if (state_.observationBackendGeneration != state_.backendGeneration ||
        state_.observationSnapshotGeneration == 0)
    {
        if (!resetObservationLineage(reasonCode)) return false;
    }
    if (state_.observationProducerSequence >= static_cast<std::uint64_t>(
            std::numeric_limits<std::int64_t>::max()))
    {
        reasonCode = "observation_producer_sequence_exhausted";
        return false;
    }
    state_.pendingObservationKind = state_.observationProducerSequence == 0
        ? "completeSnapshot"
        : "changeBatch";
    state_.pendingObservationSnapshotGeneration =
        state_.observationSnapshotGeneration;
    state_.pendingObservationProducerSequence =
        state_.observationProducerSequence + 1;
    state_.pendingObservationCapturedAt = unixNow();
    state_.pendingObservationResourceRevision =
        "heartbeat-" + std::to_string(state_.heartbeatSequence);
    state_.pendingObservationHeartbeatSequence = state_.heartbeatSequence;
    if (!persist(reasonCode)) return false;
    reasonCode = "backend_health_observation_prepared";
    return true;
}

bool BackendAgentClientRuntime::promotePendingBackendHealthObservation(
    std::string& reasonCode)
{
    if (state_.pendingObservationKind.empty() ||
        state_.pendingObservationSnapshotGeneration == 0 ||
        state_.pendingObservationProducerSequence == 0)
    {
        reasonCode = "invalid_pending_observation";
        return false;
    }
    state_.observationBackendGeneration = state_.backendGeneration;
    state_.observationSnapshotGeneration =
        state_.pendingObservationSnapshotGeneration;
    state_.observationProducerSequence =
        state_.pendingObservationProducerSequence;
    state_.pendingObservationKind.clear();
    state_.pendingObservationSnapshotGeneration = 0;
    state_.pendingObservationProducerSequence = 0;
    state_.pendingObservationCapturedAt = 0;
    state_.pendingObservationResourceRevision.clear();
    state_.pendingObservationHeartbeatSequence = 0;
    if (!persist(reasonCode)) return false;
    reasonCode = "backend_health_observation_promoted";
    return true;
}

bool BackendAgentClientRuntime::submitPendingBackendHealthObservation(
    std::string& reasonCode)
{
    if (state_.pendingObservationKind.empty())
    {
        reasonCode = "backend_health_observation_not_pending";
        return false;
    }
    std::ostringstream body;
    body << "{\"protocolVersion\":\"vdr-suite-agent/1\""
         << ",\"backendId\":\"" << jsonEscape(state_.backendId)
         << "\",\"agentInstanceId\":\"" << jsonEscape(agentInstanceId_)
         << "\",\"backendGeneration\":" << state_.backendGeneration
         << ",\"observationDomain\":\"backend-health\""
         << ",\"snapshotGeneration\":"
         << state_.pendingObservationSnapshotGeneration
         << ",\"producerSequence\":"
         << state_.pendingObservationProducerSequence
         << ",\"kind\":\"" << state_.pendingObservationKind
         << "\",\"capturedAt\":" << state_.pendingObservationCapturedAt
         << ",\"resourceRevision\":\""
         << jsonEscape(state_.pendingObservationResourceRevision)
         << "\",\"agentState\":\"online\""
         << ",\"observedHeartbeatSequence\":"
         << state_.pendingObservationHeartbeatSequence << '}';
    const BackendAgentTransportResponse response = transport_.postAuthenticated(
        state_.agentId, state_.credentialSecret,
        "/api/agent/v1/observations/backend-health", body.str());
    if (!response.transportSucceeded)
    {
        reasonCode = response.errorCode.empty()
            ? "backend_health_observation_transport_failed"
            : response.errorCode;
        return false;
    }
    if (response.statusCode == 409)
    {
        const std::string code = responseErrorCode(response);
        if (code == "observation_resync_required" ||
            code == "observation_baseline_required")
        {
            if (!resetObservationLineage(reasonCode)) return false;
            reasonCode = "observation_resync_required";
            return false;
        }
        reasonCode = code;
        return false;
    }
    std::string outcome;
    std::uint64_t snapshotGeneration = 0;
    std::uint64_t producerSequence = 0;
    if (response.statusCode != 200 ||
        !jsonString(response.body, "outcome", outcome) ||
        !jsonUnsigned(response.body, "snapshotGeneration", snapshotGeneration) ||
        !jsonUnsigned(response.body, "producerSequence", producerSequence) ||
        (outcome != "accepted" && outcome != "replayed") ||
        snapshotGeneration != state_.pendingObservationSnapshotGeneration ||
        producerSequence != state_.pendingObservationProducerSequence)
    {
        reasonCode = response.statusCode >= 400
            ? responseErrorCode(response)
            : "invalid_backend_health_observation_response";
        return false;
    }
    return promotePendingBackendHealthObservation(reasonCode);
}

bool BackendAgentClientRuntime::publishBackendHealthObservation(
    std::string& reasonCode)
{
    if (std::find(
            config_.observationDomains.begin(),
            config_.observationDomains.end(),
            "backend-health") == config_.observationDomains.end())
    {
        reasonCode = "backend_health_observation_disabled";
        return true;
    }
    if (state_.pendingObservationKind.empty() &&
        !preparePendingBackendHealthObservation(reasonCode))
    {
        return false;
    }
    if (submitPendingBackendHealthObservation(reasonCode)) return true;
    if (reasonCode != "observation_resync_required") return false;
    if (!preparePendingBackendHealthObservation(reasonCode)) return false;
    return submitPendingBackendHealthObservation(reasonCode);
}

std::string BackendAgentClientRuntime::pendingChannelObservationPath() const
{
    return config_.identityPath + ".channels.pending.json";
}

bool BackendAgentClientRuntime::resetChannelObservationLineage(
    std::string& reasonCode)
{
    if (state_.backendGeneration == 0)
    {
        reasonCode = "agent_not_synchronized";
        return false;
    }
    if (!advanceObservationSnapshotGeneration(
            state_.channelObservationSnapshotGeneration))
    {
        reasonCode = "channel_observation_snapshot_generation_exhausted";
        return false;
    }
    state_.channelObservationBackendGeneration = state_.backendGeneration;
    state_.channelObservationProducerSequence = 0;
    state_.channelObservationResourceRevision.clear();
    if (!removeProtectedFile(pendingChannelObservationPath(), reasonCode)) return false;
    return persist(reasonCode);
}

bool BackendAgentClientRuntime::preparePendingChannelObservation(
    std::string& reasonCode)
{
    struct stat pendingStatus{};
    if (lstat(pendingChannelObservationPath().c_str(), &pendingStatus) == 0)
    {
        reasonCode = "channel_observation_already_pending";
        return true;
    }
    if (errno != ENOENT)
    {
        reasonCode = "channel_observation_pending_stat_failed";
        return false;
    }
    if (state_.backendGeneration == 0 || state_.heartbeatSequence == 0)
    {
        reasonCode = "agent_not_synchronized";
        return false;
    }
    if (state_.channelObservationBackendGeneration != state_.backendGeneration ||
        state_.channelObservationSnapshotGeneration == 0)
    {
        if (!resetChannelObservationLineage(reasonCode)) return false;
    }

    BackendAgentChannelSnapshot snapshot;
    if (!readBackendAgentChannelsConfSnapshot(
            config_.channelsConfPath, snapshot, reasonCode))
    {
        return false;
    }
    if (state_.channelObservationProducerSequence != 0 &&
        snapshot.resourceRevision == state_.channelObservationResourceRevision)
    {
        reasonCode = "channel_observation_unchanged";
        return true;
    }
    if (state_.channelObservationProducerSequence != 0)
    {
        if (!advanceObservationSnapshotGeneration(
                state_.channelObservationSnapshotGeneration))
        {
            reasonCode = "channel_observation_snapshot_generation_exhausted";
            return false;
        }
        state_.channelObservationProducerSequence = 0;
        state_.channelObservationResourceRevision.clear();
        if (!persist(reasonCode)) return false;
    }

    BackendAgentObservationRequest request;
    request.protocolVersion = "vdr-suite-agent/1";
    request.backendId = state_.backendId;
    request.agentInstanceId = agentInstanceId_;
    request.backendGeneration = state_.backendGeneration;
    request.observationDomain = "channels";
    request.snapshotGeneration = state_.channelObservationSnapshotGeneration;
    request.producerSequence = 1;
    request.kind = "completeSnapshot";
    request.capturedAt = unixNow();
    request.resourceRevision = snapshot.resourceRevision;
    request.observedHeartbeatSequence = state_.heartbeatSequence;
    request.channels = std::move(snapshot.channels);
    const std::string body = serializeBackendAgentChannelObservationJson(request);
    if (body.empty() || body.size() > MaximumObservationRequestBytes ||
        !writeProtectedFileAtomically(
            pendingChannelObservationPath(), body, reasonCode,
            MaximumObservationRequestBytes))
    {
        if (reasonCode.empty()) reasonCode = "channel_observation_serialization_failed";
        return false;
    }
    reasonCode = "channel_observation_prepared";
    return true;
}

bool BackendAgentClientRuntime::submitPendingChannelObservation(
    std::string& reasonCode)
{
    std::string body;
    if (!readProtectedFile(
            pendingChannelObservationPath(), body, reasonCode,
            MaximumObservationRequestBytes))
    {
        return false;
    }
    BackendAgentObservationRequest request;
    if (!parseBackendAgentChannelObservationJson(body, request, reasonCode) ||
        request.backendId != state_.backendId ||
        request.agentInstanceId != agentInstanceId_ ||
        request.backendGeneration != state_.backendGeneration ||
        request.observedHeartbeatSequence != state_.heartbeatSequence ||
        request.observationDomain != "channels" ||
        request.kind != "completeSnapshot" ||
        request.producerSequence != 1)
    {
        reasonCode = "invalid_pending_channel_observation";
        return false;
    }

    const BackendAgentTransportResponse response = transport_.postAuthenticated(
        state_.agentId, state_.credentialSecret,
        "/api/agent/v1/observations/channels", body);
    if (!response.transportSucceeded)
    {
        reasonCode = response.errorCode.empty()
            ? "channel_observation_transport_failed"
            : response.errorCode;
        return false;
    }
    if (response.statusCode == 409)
    {
        const std::string code = responseErrorCode(response);
        if (code == "observation_resync_required" ||
            code == "observation_baseline_required")
        {
            if (!resetChannelObservationLineage(reasonCode)) return false;
            reasonCode = "channel_observation_resync_required";
            return false;
        }
        reasonCode = code;
        return false;
    }
    std::string outcome;
    std::uint64_t snapshotGeneration = 0;
    std::uint64_t producerSequence = 0;
    if (response.statusCode != 200 ||
        !jsonString(response.body, "outcome", outcome) ||
        !jsonUnsigned(response.body, "snapshotGeneration", snapshotGeneration) ||
        !jsonUnsigned(response.body, "producerSequence", producerSequence) ||
        (outcome != "accepted" && outcome != "replayed") ||
        snapshotGeneration != request.snapshotGeneration ||
        producerSequence != request.producerSequence)
    {
        reasonCode = response.statusCode >= 400
            ? responseErrorCode(response)
            : "invalid_channel_observation_response";
        return false;
    }

    state_.channelObservationBackendGeneration = request.backendGeneration;
    state_.channelObservationSnapshotGeneration = request.snapshotGeneration;
    state_.channelObservationProducerSequence = request.producerSequence;
    state_.channelObservationResourceRevision = request.resourceRevision;
    if (!persist(reasonCode)) return false;
    if (!removeProtectedFile(pendingChannelObservationPath(), reasonCode)) return false;
    reasonCode = outcome == "replayed"
        ? "channel_observation_replayed"
        : "channel_observation_promoted";
    return true;
}

bool BackendAgentClientRuntime::publishChannelObservation(
    std::string& reasonCode)
{
    const bool enabled = std::find(
        config_.observationDomains.begin(), config_.observationDomains.end(),
        "channels") != config_.observationDomains.end();
    if (!enabled)
    {
        reasonCode = "channel_observation_disabled";
        return true;
    }
    if (!preparePendingChannelObservation(reasonCode)) return false;
    struct stat pendingStatus{};
    if (lstat(pendingChannelObservationPath().c_str(), &pendingStatus) != 0)
    {
        if (errno == ENOENT && reasonCode == "channel_observation_unchanged") return true;
        reasonCode = "channel_observation_pending_stat_failed";
        return false;
    }
    if (submitPendingChannelObservation(reasonCode)) return true;
    if (reasonCode != "channel_observation_resync_required") return false;
    if (!preparePendingChannelObservation(reasonCode)) return false;
    return submitPendingChannelObservation(reasonCode);
}

void BackendAgentClientRuntime::publishOsdObservation()
{
    if (std::find(config_.observationDomains.begin(), config_.observationDomains.end(),
                  "osd") == config_.observationDomains.end()) return;
    BackendAgentOsdObservation observation;
    observation.backendId = state_.backendId;
    observation.agentInstanceId = agentInstanceId_;
    observation.backendGeneration = state_.backendGeneration;
    observation.producerSequence = state_.heartbeatSequence;
    if (config_.osdObservationSource)
        observation.snapshot = config_.osdObservationSource(state_.backendId, state_.backendGeneration);
    // Never transport last-good contents as current after a failed local read.
    using State = vdrsuite::agent::SuiteBridgeOsdFrameSourceState;
    if (observation.snapshot.state != State::Current &&
        observation.snapshot.state != State::ResyncRequired)
        observation.snapshot.buffer = {};
    observation.snapshot.diagnostic.clear();
    const auto body = serializeBackendAgentOsdObservation(observation);
    if (body.empty()) { log("osd_observation_invalid"); return; }
    const auto response = transport_.postAuthenticated(state_.agentId,
        state_.credentialSecret, "/api/agent/v1/observations/osd", body);
    std::uint64_t accepted = 0;
    if (!response.transportSucceeded || response.statusCode != 200 ||
        !jsonUnsigned(response.body, "producerSequence", accepted) ||
        accepted != observation.producerSequence)
        log("osd_observation_delivery_failed");
    // OSD is transient and optional. No disk queue, payload logging, blind replay,
    // or loss of unrelated health/command service when OSD is unavailable.
}

BackendAgentCommandClientConfig
BackendAgentClientRuntime::commandClientConfig() const
{
    BackendAgentCommandClientConfig command;
    command.statePath = config_.commandStatePath;
    command.commandTypes = config_.commandTypes;
    command.nativeTimerCreateTransport = config_.nativeTimerCreateTransport;
    command.nativeTimerDeleteTransport = config_.nativeTimerDeleteTransport;
    command.nativeTimerModifyTransport = config_.nativeTimerModifyTransport;
    command.legacyOsdInputTransport = config_.legacyOsdInputTransport;
    command.mediaImportExecutor = config_.mediaImportExecutor;
    command.mediaShrinkExecutor = config_.mediaShrinkExecutor;
    command.performanceLog = log_;
    return command;
}

bool BackendAgentClientRuntime::pollCommands(
    std::string& reasonCode, bool* assignmentRead)
{
    vdrsuite::agent::BackendAgentPhaseTiming timing(log_, "fast_poll_total");
    if (!synchronized_ ||
        state_.backendGeneration == 0 ||
        state_.capabilityRevision == 0)
    {
        reasonCode = "agent_not_synchronized";
        return false;
    }

    const BackendAgentCommandClientConfig commandConfig =
        commandClientConfig();

    const BackendAgentCommandClientContext commandContext =
        currentCommandContext(state_, agentInstanceId_);

    if (!commandAvailabilityReady_)
    {
        reasonCode = "command_availability_not_initialized";
        synchronized_ = false;
        return false;
    }

    if (!pollBackendAgentCommandWithAvailability(
            commandConfig,
            commandContext,
            transport_,
            commandAvailability_,
            false,
            reasonCode, assignmentRead))
    {
        if (commandPollFailureRequiresResynchronization(reasonCode))
            synchronized_ = false;
        return false;
    }

    reasonCode = "commands_polled";
    return true;
}

bool BackendAgentClientRuntime::publishMediaImportSourceObservation(
    std::string& reasonCode)
{
    if (!config_.mediaImportExecutor) return true;
    // The source observation returns the same verified installation evidence
    // that is published to Core. Do not verify the handler a second time
    // before the exact same read-only snapshot.
    vdrsuite::mediatools::MediaToolsInstallationEvidence installed;
    std::vector<std::string> ids;
    std::vector<vdrsuite::mediatools::MediaImportSourceLabel> described;
    vdrsuite::mediatools::MediaImportSourcePreview selectedPreview;
    bool partial = true;
    std::string scanError;
    if (!config_.mediaImportExecutor->listTrustedSourceObservationWithEvidence(
            ids, described, partial, pendingMediaImportPreviewSourceId_,
            pendingMediaImportPreviewCodecHint_,
            pendingMediaImportPreviewDurationHint_, selectedPreview, installed) ||
        installed.sha256.empty()) {
        scanError = installed.sha256.empty()
            ? (installed.diagnostic == "addon_not_installed" ?
               "addon_not_installed" : installed.diagnostic == "import_lock_unavailable"
                ? "import_lock_unavailable" : "handler_unavailable")
            : ((installed.diagnostic == "overlapping_roots" ||
                installed.diagnostic == "source_access_denied" ||
                installed.diagnostic == "source_root_missing" ||
                installed.diagnostic == "target_access_denied" ||
                installed.diagnostic == "target_root_missing")
                ? installed.diagnostic : "source_unavailable");
        ids.clear();
        described.clear();
        partial = true;
    }
    if (ids.size() > 100U) {
        scanError = "invalid_source_snapshot";
        ids.clear();
        described.clear();
        partial = true;
    }
    for (const auto& id : ids)
        if (id.size() < 16U || id.size() > 64U ||
            !std::all_of(id.begin(), id.end(), [](unsigned char ch) {
                return std::isalnum(ch) || ch == '-' || ch == '_';
            }))
        {
            ids.clear();
            described.clear();
            partial = true;
            scanError = "invalid_source_snapshot";
            break;
        }
    // Display labels and relative folder metadata must match the exact
    // opaque source snapshot. Neither grants filesystem authority.
    const auto validFolder = [](const std::string& folder) {
        if (folder.empty()) return true; // source root
        if (folder.size() > 240U || folder.front() == '/' ||
            folder.back() == '/' || folder.find('\\') != std::string::npos)
            return false;
        std::size_t start = 0;
        for (;;) {
            const auto stop = folder.find('/', start);
            const auto part = folder.substr(start,
                stop == std::string::npos ? std::string::npos : stop - start);
            if (part.empty() || part == "." || part == ".." ||
                std::any_of(part.begin(), part.end(), [](unsigned char ch) {
                    return ch < 0x20U || ch == 0x7fU;
                })) return false;
            if (stop == std::string::npos) return true;
            start = stop + 1;
        }
    };
    std::vector<std::string> labels;
    std::vector<std::string> folders;
    std::vector<std::string> sourceStatuses;
    if (!ids.empty() && described.size() == ids.size())
    {
        bool consistent = true;
        for (std::size_t i = 0; i < ids.size(); ++i) {
            const auto& label = described[i].label;
            if (described[i].sourceId != ids[i] ||
                label.empty() || label.size() > 160U ||
                !validFolder(described[i].folder) ||
                std::any_of(label.begin(), label.end(), [](unsigned char ch) {
                    return ch < 0x20 || ch == 0x7f ||
                           ch == '/' || ch == '\\';
                })) {
                consistent = false;
                break;
            }
        }
        if (consistent)
            for (const auto& item : described) {
                labels.push_back(item.label);
                folders.push_back(item.folder);
                sourceStatuses.push_back(item.recordingPresent
                    ? "recording_present" : "unverified");
            }
    }
    // Log the local result, not a Core readiness or authorization decision.
    // Only transitions are logged: unchanged heartbeat observations stay quiet.
    const std::string observationStatus = scanError.empty()
        ? (ids.empty() ? "scan_empty" : "sources_reported") : scanError;
    if (observationStatus != lastMediaImportObservationStatus_) {
        lastMediaImportObservationStatus_ = observationStatus;
        log("Media Import source observation: " + observationStatus);
    }
    std::ostringstream body;
    body << "{\"backendId\":\"" << jsonEscape(state_.backendId)
         << "\",\"agentInstanceId\":\"" << jsonEscape(agentInstanceId_)
         << "\",\"backendGeneration\":" << state_.backendGeneration
         << ",\"sourceIds\":[";
    for (std::size_t index = 0; index < ids.size(); ++index)
    {
        if (index != 0U) body << ',';
        body << '"' << ids[index] << '"';
    }
    body << "],\"sourceLabels\":[";
    for (std::size_t index = 0; index < labels.size(); ++index)
    {
        if (index != 0U) body << ',';
        body << '"' << jsonEscape(labels[index]) << '"';
    }
    body << "],\"sourceFolders\":[";
    for (std::size_t index = 0; index < folders.size(); ++index)
    {
        if (index != 0U) body << ',';
        body << '"' << jsonEscape(folders[index]) << '"';
    }
    body << "],\"sourceStatuses\":[";
    for (std::size_t index = 0; index < sourceStatuses.size(); ++index) {
        if (index != 0U) body << ',';
        body << '\"' << sourceStatuses[index] << '\"';
    }
    body << "],\"partial\":" << (partial ? "true" : "false")
         << ",\"handlerOrigin\":\"" << jsonEscape(installed.origin)
         << "\",\"handlerVersion\":\"" << jsonEscape(installed.version)
         << "\",\"handlerSha256\":\"" << jsonEscape(installed.sha256)
         << "\"";
    // Answer Core's last recovery request with one archive walk, only for IDs
    // of this very snapshot. An unchanged negative answer waits 5 minutes.
    const auto probeNow = std::chrono::steady_clock::now();
    unprovenProbeTokens_.erase(std::remove_if(unprovenProbeTokens_.begin(),
        unprovenProbeTokens_.end(), [&](const auto& entry) {
            return probeNow - entry.second >= std::chrono::minutes(5);
        }), unprovenProbeTokens_.end());
    if (scanError.empty() && !pendingMediaImportProbeTokens_.empty()) {
        std::istringstream probes(pendingMediaImportProbeTokens_);
        std::vector<std::string> tokens;
        for (std::string token; std::getline(probes, token, ',');) {
            if (std::any_of(unprovenProbeTokens_.begin(),
                    unprovenProbeTokens_.end(), [&](const auto& entry) {
                        return entry.first == token;
                    })) continue;
            std::string id, proof;
            if (!vdrsuite::mediatools::parseMediaImportArchiveProbe(token, id, proof) ||
                std::find(ids.begin(), ids.end(), id) == ids.end()) continue;
            tokens.push_back(token);
        }
        const auto proven = tokens.empty() ? std::vector<std::string>{}
            : config_.mediaImportExecutor->unpublishedArchiveTokens(tokens);
        std::string answer;
        for (const auto& token : tokens)
            if (std::find(proven.begin(), proven.end(),
                    token) != proven.end())
                answer += (answer.empty() ? "\"" : ",\"") +
                    jsonEscape(token) + "\"";
            else
                unprovenProbeTokens_.emplace_back(token, probeNow);
        if (!answer.empty())
            body << ",\"unpublishedTokens\":[" << answer << "]";
    }
    if (!scanError.empty())
        body << ",\"scanError\":\"" << scanError << "\"";
    // The Core may request ONE previously authorized opaque source ID in
    // the previous observation response. Never accept a path from the wire.
    if (scanError.empty() && !pendingMediaImportPreviewSourceId_.empty()) {
        // The optional preview comes from the same bounded scan as ids and
        // labels. Do not resolve the selected ID through a second tree walk.
        auto preview = std::move(selectedPreview);
        preview.sourceId = pendingMediaImportPreviewSourceId_;
        if (std::find(ids.begin(), ids.end(), preview.sourceId) == ids.end()) {
            preview = {};
            preview.sourceId = pendingMediaImportPreviewSourceId_;
            preview.failureCode = "inventory_missing";
        } else if (preview.status == "unavailable" && preview.failureCode.empty()) {
            preview.failureCode = "inspection_failed";
        }
        body << ",\"previewSourceId\":\"" << jsonEscape(preview.sourceId)
             << "\",\"previewStatus\":\"" << jsonEscape(preview.status)
             << "\",\"previewTitle\":\"" << jsonEscape(preview.title)
             << "\",\"previewTargetFolder\":\""
             << jsonEscape(preview.targetFolder)
             << "\",\"previewVideoCodec\":\"" << jsonEscape(preview.videoCodec)
             << "\",\"previewFailureCode\":\"" << jsonEscape(preview.failureCode)
             << "\",\"previewNfoOutline\":\"" << jsonEscape(preview.nfoOutline)
             << "\",\"previewNfoPlot\":\"" << jsonEscape(preview.nfoPlot)
             << "\",\"previewNfoYear\":\"" << jsonEscape(preview.nfoYear)
             << "\",\"previewNfoGenre\":\"" << jsonEscape(preview.nfoGenre)
             << "\",\"previewPosterDataUri\":\"" << preview.posterDataUri
             << "\",\"previewFanartDataUri\":\"" << preview.fanartDataUri
             << "\",\"previewDurationSeconds\":" << preview.durationSeconds
             << ",\"previewSourceBytes\":" << preview.sourceBytes
             << ",\"previewAvailableBytes\":" << preview.availableBytes
             << ",\"previewRequiredBytes\":" << preview.requiredBytes
             << ",\"previewReencodeRequired\":"
             << (preview.videoReencodeRequired ? "true" : "false");
    }
    body << "}";
    const auto response = transport_.postAuthenticated(
        state_.agentId, state_.credentialSecret,
        "/api/agent/v1/observations/media-import-sources", body.str());
    if (!response.transportSucceeded || response.statusCode != 200 ||
        response.body.find("\"outcome\":\"accepted\"") == std::string::npos)
    {
        reasonCode = response.errorCode.empty()
            ? "media_import_source_observation_failed"
            : response.errorCode;
        return false;
    }
    pendingMediaImportPreviewSourceId_.clear();
    pendingMediaImportPreviewCodecHint_.clear();
    pendingMediaImportPreviewDurationHint_ = 0;
    pendingMediaImportProbeTokens_.clear();
    std::string probeRequest;
    if (jsonString(response.body, "probeTokens", probeRequest, 17U * 321U) &&
        probeRequest.size() <= 17U * 321U)
    {
        pendingMediaImportProbeTokens_ = probeRequest;
        // Core still waits for a published recording to appear.
        if (("," + probeRequest + ",").find(",refresh-recordings,") !=
            std::string::npos)
            try { config_.mediaImportExecutor->refreshRecordings(); } catch (...) {}
    }
    std::string requestedPreview;
    if (jsonString(response.body, "previewSourceId", requestedPreview) &&
        requestedPreview.size() >= 16U && requestedPreview.size() <= 64U &&
        std::all_of(requestedPreview.begin(), requestedPreview.end(),
            [](unsigned char c) {
                return std::isalnum(c) || c == '-' || c == '_';
            }) &&
        std::find(ids.begin(), ids.end(), requestedPreview) != ids.end())
    {
        pendingMediaImportPreviewSourceId_ = requestedPreview;
        std::string codec;
        std::uint64_t duration = 0;
        if (requestedPreview.rfind("scan_", 0) == 0 &&
            jsonString(response.body, "previewCodecHint", codec) &&
            !codec.empty() && codec.size() <= 64 &&
            std::all_of(codec.begin(), codec.end(), [](unsigned char c) {
                return (c >= 'a' && c <= 'z') ||
                    (c >= '0' && c <= '9') || c == '_';
            }) &&
            jsonUnsigned(response.body, "previewDurationHint", duration) &&
            duration <= 4294967295ULL) {
            pendingMediaImportPreviewCodecHint_ = codec;
            pendingMediaImportPreviewDurationHint_ = duration;
        }
    }
    return true;
}

bool BackendAgentClientRuntime::renewLeaseDuringMediaImport(
    std::string& reasonCode)
{
    if (!synchronized_ || state_.backendGeneration == 0 ||
        state_.capabilityRevision == 0)
    {
        reasonCode = "agent_not_synchronized";
        return false;
    }
    if (state_.heartbeatSequence >= static_cast<std::uint64_t>(
            std::numeric_limits<std::int64_t>::max()))
    {
        synchronized_ = false;
        reasonCode = "heartbeat_sequence_exhausted";
        return false;
    }
    const std::uint64_t sequence = state_.heartbeatSequence + 1;
    std::ostringstream body;
    body << "{\"backendId\":\"" << jsonEscape(state_.backendId)
         << "\",\"agentInstanceId\":\"" << jsonEscape(agentInstanceId_)
         << "\",\"backendGeneration\":" << state_.backendGeneration
         << ",\"heartbeatSequence\":" << sequence << '}';
    const BackendAgentTransportResponse response = transport_.postAuthenticated(
        state_.agentId, state_.credentialSecret, "/api/agent/v1/heartbeat", body.str());
    std::uint64_t acceptedSequence = 0;
    if (!response.transportSucceeded || response.statusCode != 200 ||
        !jsonUnsigned(response.body, "heartbeatSequence", acceptedSequence) ||
        acceptedSequence != sequence)
    {
        // During a long encode, a transient transport miss must not
        // permanently disable subsequent lease renewal attempts.
        // The ordinary heartbeat caller still resets synchronization.
        reasonCode = response.errorCode.empty() ? "heartbeat_failed" : response.errorCode;
        return false;
    }
    state_.heartbeatSequence = acceptedSequence;
    if (!persist(reasonCode))
    {
        synchronized_ = false;
        return false;
    }
    return true;
}

bool BackendAgentClientRuntime::keepMediaImportAlive(std::string& reasonCode)
{
    if (!renewLeaseDuringMediaImport(reasonCode)) return false;
    // Core drops the source catalog after 90 s without an observation. Take a
    // real, fresh read-only scan; never re-send an earlier snapshot.
    if (std::chrono::steady_clock::now() - lastImportObservation_ >=
            std::chrono::seconds(30)) {
        lastImportObservation_ = std::chrono::steady_clock::now();
        // Listing only: no preview ffprobe or archive walk while the worker
        // is being supervised. Pending requests are kept for later.
        const auto preview = pendingMediaImportPreviewSourceId_;
        const auto codec = pendingMediaImportPreviewCodecHint_;
        const auto duration = pendingMediaImportPreviewDurationHint_;
        const auto probes = pendingMediaImportProbeTokens_;
        pendingMediaImportPreviewSourceId_.clear();
        pendingMediaImportProbeTokens_.clear();
        std::string observationReason;
        publishMediaImportSourceObservation(observationReason);
        pendingMediaImportPreviewSourceId_ = preview;
        pendingMediaImportPreviewCodecHint_ = codec;
        pendingMediaImportPreviewDurationHint_ = duration;
        pendingMediaImportProbeTokens_ = probes;
    }
    return true;
}

bool BackendAgentClientRuntime::heartbeat(std::string& reasonCode, bool* assignmentRead)
{
    using vdrsuite::agent::measureBackendAgentPhase;
    vdrsuite::agent::BackendAgentPhaseTiming timing(log_, "heartbeat_total");
    if (!synchronized_ || state_.backendGeneration == 0 || state_.capabilityRevision == 0)
    {
        reasonCode = "agent_not_synchronized";
        return false;
    }
    const BackendAgentCommandClientConfig commandConfig =
        commandClientConfig();
    const BackendAgentCommandClientContext commandContext =
        currentCommandContext(state_, agentInstanceId_);
    if (!measureBackendAgentPhase(log_, "heartbeat_reconcile", [&] {
            return reconcileBackendAgentCommandState(commandConfig, commandContext, transport_, reasonCode);
        }))
    {
        // An unacknowledged assignment from an older Agent generation must
        // remain durable and must never be replayed under this generation.
        // It is a COMMAND problem, not a reason to suppress heartbeat,
        // channels and read-only Media Import source observations forever.
        if (reasonCode != "local_command_generation_fenced") {
            synchronized_ = false;
            return false;
        }
        log("Old-generation local command retained; command delivery paused");
    }
    if (!state_.pendingObservationKind.empty() &&
        !measureBackendAgentPhase(log_, "pending_health_observation", [&] {
            return publishBackendHealthObservation(reasonCode);
        }))
    {
        synchronized_ = false;
        return false;
    }
    struct stat pendingChannelStatus{};
    const int pendingChannelStat =
        lstat(pendingChannelObservationPath().c_str(), &pendingChannelStatus);
    if (pendingChannelStat == 0)
    {
        if (!measureBackendAgentPhase(log_, "pending_channel_observation", [&] {
                return submitPendingChannelObservation(reasonCode);
            }))
        {
            synchronized_ = false;
            return false;
        }
    }
    else if (errno != ENOENT)
    {
        synchronized_ = false;
        reasonCode = "channel_observation_pending_stat_failed";
        return false;
    }
    if (!measureBackendAgentPhase(log_, "lease_renewal", [&] {
            return renewLeaseDuringMediaImport(reasonCode);
        }))
    {
        synchronized_ = false;
        return false;
    }
    if (!measureBackendAgentPhase(log_, "health_observation", [&] {
            return publishBackendHealthObservation(reasonCode);
        }))
    {
        synchronized_ = false;
        return false;
    }
    if (!measureBackendAgentPhase(log_, "channel_observation", [&] {
            return publishChannelObservation(reasonCode);
        }))
    {
        synchronized_ = false;
        return false;
    }
    measureBackendAgentPhase(log_, "osd_observation", [&] { publishOsdObservation(); });
    // Read-only and strictly opt-in: a failure to publish inventory must
    // never bypass the existing command receipt/grant gate, nor prevent
    // unrelated VDR heartbeats and native commands.
    if (config_.mediaImportExecutor)
    {
        std::string ignoredReason;
        if (!measureBackendAgentPhase(log_, "media_inventory", [&] {
                return publishMediaImportSourceObservation(ignoredReason);
            }))
            log("Media Import inventory observation unavailable");
    }

    // Capability discovery remains on the normal heartbeat cadence. Fast
    // interactive polls below reuse this complete snapshot instead of
    // re-probing local providers and replacing advertisements four times/sec.
    commandAvailability_ = measureBackendAgentPhase(log_, "capability_discovery", [&] {
        return discoverBackendAgentCommandAvailability(commandConfig);
    });
    commandAvailabilityReady_ = true;

    if (!pollBackendAgentCommandWithAvailability(
            commandConfig,
            commandContext,
            transport_,
            commandAvailability_,
            true,
            reasonCode, assignmentRead))
    {
        if (commandPollFailureRequiresResynchronization(reasonCode))
            synchronized_ = false;
        return false;
    }
    reasonCode = "lease_observations_and_commands_renewed";
    return true;
}

bool BackendAgentClientRuntime::synchronize(std::string& reasonCode)
{
    commandAvailability_ = {};
    commandAvailabilityReady_ = false;

    if (agentInstanceId_.empty())
    {
        reasonCode = "agent_instance_generation_failed";
        return false;
    }
    BackendAgentClientState loaded;
    if (loadIdentity(config_.identityPath, loaded, reasonCode))
    {
        state_ = std::move(loaded);
    }
    else if (reasonCode == "local_file_not_found")
    {
        if (!enroll(reasonCode)) return false;
    }
    else
    {
        return false;
    }
    if (state_.backendId != config_.backendId)
    {
        reasonCode = "identity_backend_mismatch";
        return false;
    }
    if (!state_.pendingRotationId.empty() &&
        !reconcilePendingCredentialRotation(reasonCode))
    {
        synchronized_ = false;
        return false;
    }
    if (!connect(reasonCode)) return false;
    if (state_.capabilityRevision == 0 && !publishCapabilities(reasonCode)) return false;
    synchronized_ = true;
    if (!heartbeat(reasonCode)) return false;
    synchronized_ = true;
    reasonCode = "agent_online";
    return true;
}

int BackendAgentClientRuntime::run(const std::function<bool()>& stopRequested)
{
    int reconnectDelay = config_.reconnectInitialSeconds;
    const auto sleepUntilStop = [&](int seconds) {
        for (int remaining = seconds; remaining > 0; --remaining)
        {
            if (stopRequested()) return false;
            sleep_(1);
        }
        return !stopRequested();
    };
    const int heartbeatIntervalMilliseconds =
        config_.heartbeatIntervalSeconds * 1000;
    int millisecondsSinceHeartbeat = 0;
    auto nextHeartbeat = std::chrono::steady_clock::now() +
        std::chrono::milliseconds(heartbeatIntervalMilliseconds);
    CommandHintReceiver hints;
    bool useHints = transport_.supportsCommandHints() && !config_.commandTypes.empty();

    while (!stopRequested())
    {
        std::string reason;
        if (!synchronized_)
        {
            hints.stop();
            if (synchronize(reason))
            {
                reconnectDelay = config_.reconnectInitialSeconds;
                millisecondsSinceHeartbeat = 0;
                nextHeartbeat = std::chrono::steady_clock::now() +
                    std::chrono::milliseconds(heartbeatIntervalMilliseconds);
                log("Backend Agent synchronized");
            }
            else
            {
                log("Backend Agent synchronization failed: " + reason);
                if (!sleepUntilStop(reconnectDelay)) break;
                reconnectDelay = std::min(
                    config_.reconnectMaximumSeconds,
                    reconnectDelay > config_.reconnectMaximumSeconds / 2
                        ? config_.reconnectMaximumSeconds
                        : reconnectDelay * 2);
                continue;
            }
        }

        if (useHints && !hints.started())
            useHints = hints.start(transport_, currentCommandContext(state_, agentInstanceId_),
                config_.reconnectInitialSeconds, config_.reconnectMaximumSeconds);

        if (useHints)
        {
            using Clock = std::chrono::steady_clock;
            const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
                nextHeartbeat - Clock::now()).count();
            const bool fastFallback = config_.commandPollIntervalMilliseconds > 0;
            const int waitMs = static_cast<int>(std::max<std::int64_t>(1,
                std::min<std::int64_t>(remaining,
                    fastFallback ? config_.commandPollIntervalMilliseconds : 250)));
            const bool wake = hints.wait(waitMs, fastFallback);
            if (stopRequested()) break;
            bool renew = Clock::now() >= nextHeartbeat;
            if (renew && wake) hints.request(); // heartbeat takes priority, preserve burst
            if (!renew && wake) {
                bool assignmentRead = false;
                const bool ok = pollCommands(reason, &assignmentRead);
                if (!ok) log("Backend Agent command poll failed: " + reason);
                // A coalesced burst can contain more than one durable command.
                // Read again after a successful assignment until the inbox is
                // empty; no second executor and no periodic healthy read.
                if (ok && assignmentRead) hints.request();
                renew = !ok && reason == "protected_transport_failed";
            }
            if (renew) {
                bool assignmentRead = false;
                if (!heartbeat(reason, &assignmentRead))
                    log("Backend Agent heartbeat failed: " + reason);
                else if (assignmentRead) hints.request();
                nextHeartbeat = Clock::now() +
                    std::chrono::milliseconds(heartbeatIntervalMilliseconds);
            }
            continue;
        }

        if (config_.commandPollIntervalMilliseconds > 0)
        {
            // A command poll can block for the full HTTP timeout. Counting
            // only the requested 250 ms sleep starves the lease heartbeat
            // during repeated transport stalls (10 seconds each in practice).
            const auto cycleStarted = std::chrono::steady_clock::now();
            const int elapsedBeforeCycle = millisecondsSinceHeartbeat;
            const int remainingUntilHeartbeat =
                heartbeatIntervalMilliseconds - millisecondsSinceHeartbeat;
            const int waitMilliseconds = std::min(
                config_.commandPollIntervalMilliseconds,
                remainingUntilHeartbeat);
            const auto accountElapsed = [&]() {
                const auto wallMilliseconds =
                    std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - cycleStarted).count();
                const auto elapsed = std::max<std::int64_t>(
                    waitMilliseconds, wallMilliseconds);
                millisecondsSinceHeartbeat = static_cast<int>(
                    std::min<std::int64_t>(
                        heartbeatIntervalMilliseconds,
                        static_cast<std::int64_t>(elapsedBeforeCycle) + elapsed));
            };
            sleepMilliseconds_(waitMilliseconds);
            if (stopRequested()) break;
            accountElapsed();

            if (millisecondsSinceHeartbeat < heartbeatIntervalMilliseconds)
            {
                const bool pollOk = pollCommands(reason);
                if (!pollOk)
                    log("Backend Agent command poll failed: " + reason);
                // If the command transport just failed, give the lease
                // heartbeat priority instead of hammering the same failing
                // connection with more rapid command polls.
                accountElapsed();
                if (!pollOk && reason == "protected_transport_failed")
                    millisecondsSinceHeartbeat = heartbeatIntervalMilliseconds;
            }
            if (millisecondsSinceHeartbeat < heartbeatIntervalMilliseconds)
                continue;

            millisecondsSinceHeartbeat = 0;
        }
        else if (!sleepUntilStop(config_.heartbeatIntervalSeconds))
        {
            break;
        }

        if (!heartbeat(reason))
        {
            log("Backend Agent heartbeat failed: " + reason);
        }
    }
    return 0;
}
