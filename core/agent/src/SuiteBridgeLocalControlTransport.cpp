#include "SuiteBridgeLocalControlTransport.h"
#include "SuiteBridgeEpgTypeSnapshotPayloadParser.h"
#include "SuiteBridgeHandshakeService.h"
#include "VdrRecordingNativeIdentity.h"
#include <algorithm>
#include <charconv>
#include <cctype>
#include <cstring>
#include <cerrno>
#include <climits>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <utility>
#include <vector>
namespace vdrsuite::agent {
namespace {
using Clock=std::chrono::steady_clock; using TimePoint=Clock::time_point;
class ScopedFd{int fd_;public:explicit ScopedFd(int fd=-1):fd_(fd){}~ScopedFd(){if(fd_>=0)close(fd_);}int get()const{return fd_;}bool valid()const{return fd_>=0;}};
int timeoutMs(TimePoint d){auto n=Clock::now();if(n>=d)return 0;auto u=std::chrono::duration_cast<std::chrono::microseconds>(d-n).count();return static_cast<int>(std::min<long long>(INT_MAX,std::max<long long>(1,(u+999)/1000)));}
bool waitFor(int fd,short events,TimePoint d){for(;;){pollfd p{};p.fd=fd;p.events=events;int t=timeoutMs(d);if(t<=0)return false;int r=poll(&p,1,t);if(r==0)return false;if(r<0){if(errno==EINTR)continue;return false;}if(p.revents&events)return true;if(p.revents&(POLLERR|POLLHUP|POLLNVAL))return false;}}
SuiteBridgeCommandReply fail(SuiteBridgeTransportStatus s,std::string d){SuiteBridgeCommandReply r;r.transportStatus=s;r.diagnostic=std::move(d);return r;}
std::string diagnostic(control::Result r){switch(r){case control::Result::Overloaded:return "queue_full";case control::Result::DeadlineExpired:return "deadline_expired_before_execution";case control::Result::ProviderUnavailable:return "provider_unavailable";case control::Result::ProtocolMismatch:return "protocol_mismatch";case control::Result::PeerRejected:return "peer_rejected";case control::Result::InternalFailure:return "control_plane_internal_failure";case control::Result::StaleRejected:return "stale_rejected";case control::Result::NativeRejected:return "native_rejected";case control::Result::Success:return {};}return "unknown_control_plane_result";}

const char* hbbtvRuntimeOperationName(SuiteBridgeHbbtvRuntimeOperation operation)
{
 switch(operation){
  case SuiteBridgeHbbtvRuntimeOperation::Launch:return "LAUNCH";
  case SuiteBridgeHbbtvRuntimeOperation::Status:return "STATUS";
  case SuiteBridgeHbbtvRuntimeOperation::Input:return "INPUT";
  case SuiteBridgeHbbtvRuntimeOperation::Close:return "CLOSE";
 }
 return nullptr;
}
const char* hbbtvInputActionName(SuiteBridgeHbbtvInputAction action)
{
 switch(action){
  case SuiteBridgeHbbtvInputAction::None:return nullptr;
  case SuiteBridgeHbbtvInputAction::Up:return "UP";
  case SuiteBridgeHbbtvInputAction::Down:return "DOWN";
  case SuiteBridgeHbbtvInputAction::Left:return "LEFT";
  case SuiteBridgeHbbtvInputAction::Right:return "RIGHT";
  case SuiteBridgeHbbtvInputAction::Ok:return "OK";
  case SuiteBridgeHbbtvInputAction::Back:return "BACK";
  case SuiteBridgeHbbtvInputAction::Red:return "RED";
  case SuiteBridgeHbbtvInputAction::Green:return "GREEN";
  case SuiteBridgeHbbtvInputAction::Yellow:return "YELLOW";
  case SuiteBridgeHbbtvInputAction::Blue:return "BLUE";
  case SuiteBridgeHbbtvInputAction::Digit0:return "0";
  case SuiteBridgeHbbtvInputAction::Digit1:return "1";
  case SuiteBridgeHbbtvInputAction::Digit2:return "2";
  case SuiteBridgeHbbtvInputAction::Digit3:return "3";
  case SuiteBridgeHbbtvInputAction::Digit4:return "4";
  case SuiteBridgeHbbtvInputAction::Digit5:return "5";
  case SuiteBridgeHbbtvInputAction::Digit6:return "6";
  case SuiteBridgeHbbtvInputAction::Digit7:return "7";
  case SuiteBridgeHbbtvInputAction::Digit8:return "8";
  case SuiteBridgeHbbtvInputAction::Digit9:return "9";
  case SuiteBridgeHbbtvInputAction::Play:return "PLAY";
  case SuiteBridgeHbbtvInputAction::Pause:return "PAUSE";
  case SuiteBridgeHbbtvInputAction::Stop:return "STOP";
  case SuiteBridgeHbbtvInputAction::FastForward:return "FAST_FORWARD";
  case SuiteBridgeHbbtvInputAction::Rewind:return "REWIND";
 }
 return nullptr;
}
SuiteBridgeHbbtvCommandReply hbbtvReply(const SuiteBridgeCommandReply& reply)
{
 SuiteBridgeHbbtvCommandReply result;
 result.replyCode=reply.replyCode;
 result.payload=reply.payload;
 switch(reply.transportStatus){
  case SuiteBridgeTransportStatus::Success:
   result.transportStatus=SuiteBridgeHbbtvTransportStatus::Success;break;
  case SuiteBridgeTransportStatus::Unavailable:
   result.transportStatus=SuiteBridgeHbbtvTransportStatus::Unavailable;break;
  case SuiteBridgeTransportStatus::Timeout:
   result.transportStatus=SuiteBridgeHbbtvTransportStatus::Timeout;break;
  case SuiteBridgeTransportStatus::Failed:
   result.transportStatus=SuiteBridgeHbbtvTransportStatus::Failed;break;
 }
 result.transportSucceeded=
     result.transportStatus==SuiteBridgeHbbtvTransportStatus::Success &&
     result.replyCode==250;
 return result;
}

SuiteBridgeTeletextCommandReply teletextReply(const SuiteBridgeCommandReply& reply)
{
 SuiteBridgeTeletextCommandReply result;
 result.replyCode=reply.replyCode;
 result.payload=reply.payload;
 switch(reply.transportStatus){
  case SuiteBridgeTransportStatus::Success:
   result.transportStatus=SuiteBridgeTeletextTransportStatus::Success;break;
  case SuiteBridgeTransportStatus::Unavailable:
   result.transportStatus=SuiteBridgeTeletextTransportStatus::Unavailable;break;
  case SuiteBridgeTransportStatus::Timeout:
   result.transportStatus=SuiteBridgeTeletextTransportStatus::Timeout;break;
  case SuiteBridgeTransportStatus::Failed:
   result.transportStatus=SuiteBridgeTeletextTransportStatus::Failed;break;
 }
 result.transportSucceeded=
     result.transportStatus==SuiteBridgeTeletextTransportStatus::Success &&
     result.replyCode==250;
 return result;
}

template<class Reply>
Reply readReply(const SuiteBridgeCommandReply& reply)
{
 Reply result;
 result.replyCode=reply.replyCode;
 result.payload=reply.payload;
 switch(reply.transportStatus){
  case SuiteBridgeTransportStatus::Success:
   result.transportStatus=SuiteBridgeReadTransportStatus::Success;break;
  case SuiteBridgeTransportStatus::Unavailable:
   result.transportStatus=SuiteBridgeReadTransportStatus::Unavailable;break;
  case SuiteBridgeTransportStatus::Timeout:
   result.transportStatus=SuiteBridgeReadTransportStatus::Timeout;break;
  case SuiteBridgeTransportStatus::Failed:
   result.transportStatus=SuiteBridgeReadTransportStatus::Failed;break;
 }
 result.transportSucceeded=
     result.transportStatus==SuiteBridgeReadTransportStatus::Success &&
     result.replyCode==250;
 return result;
}
}
SuiteBridgeLocalControlTransport::SuiteBridgeLocalControlTransport(SuiteBridgeLocalControlTransportConfig c):config_(std::move(c)){}

SuiteBridgeLocalControlTransport::~SuiteBridgeLocalControlTransport()
{
    stopEventStream();
}

bool SuiteBridgeLocalControlTransport::startHbbtvPresentationEvents(
    HbbtvPresentationEventHandler handler)
{
    if (!handler) return false;
    return startEventStream(control::Operation::HbbtvPresentationSubscribe,
        [handler = std::move(handler), lastSessionId = std::string(),
         lastFrameRevision = std::uint64_t{0}](const std::string& payload) mutable {
        if (payload.empty())
            return true;

        const std::size_t separator = payload.find('\n');
        if (separator == std::string::npos ||
            separator == 0 ||
            separator + 1 >= payload.size() ||
            payload.find('\n', separator + 1) != std::string::npos)
            return false;

        const std::string sessionId = payload.substr(0, separator);
        if (!safeToken(sessionId))
            return false;

        std::uint64_t frameRevision = 0;
        const char* first = payload.data() + separator + 1;
        const char* last = payload.data() + payload.size();
        const auto parsed = std::from_chars(first, last, frameRevision);
        if (parsed.ec != std::errc() ||
            parsed.ptr != last ||
            frameRevision == 0)
            return false;

        if (sessionId == lastSessionId &&
            frameRevision <= lastFrameRevision)
            return true;

        lastSessionId = sessionId;
        lastFrameRevision = frameRevision;
        try { handler(sessionId, frameRevision); }
        catch (...) { /* Best-effort notification; next frame/reconnect recovers. */ }
        return true;
    });
}

bool SuiteBridgeLocalControlTransport::startStatusEvents(std::function<void()> handler)
{
    if (!handler) return false;
    return startEventStream(control::Operation::StatusSubscribe,
        [handler = std::move(handler)](const std::string& payload) {
            if (payload != control::StatusChangedHint) return false;
            try { handler(); }
            catch (...) { /* Existing periodic health/readback recovers. */ }
            return true;
        });
}

bool SuiteBridgeLocalControlTransport::startMusicEvents(std::function<void()> handler)
{
    if (!handler) return false;
    return startEventStream(control::Operation::MusicSubscribe,
        [handler = std::move(handler)](const std::string& payload) {
            if (payload != control::MusicChangedHint) return false;
            try { handler(); }
            catch (...) { return false; } // Reconnect obtains a new initial hint.
            return true;
        });
}

bool SuiteBridgeLocalControlTransport::startDetailedMusicEvents(std::function<void(bool)> handler)
{
    if (!handler) return false;
    return startEventStream(control::Operation::MusicSubscribe,
        [handler = std::move(handler)](const std::string& payload) {
            if (payload!=control::MusicChangedHint&&payload!=control::MusicPlaybackChangedHint)return false;
            try { handler(payload==control::MusicChangedHint); }
            catch (...) { return false; }
            return true;
        },true);
}

void SuiteBridgeLocalControlTransport::stopMusicEvents()
{
    stopEventStream();
}

void SuiteBridgeLocalControlTransport::stopHbbtvPresentationEvents()
{
    stopEventStream();
}

void SuiteBridgeLocalControlTransport::stopStatusEvents()
{
    stopEventStream();
}

bool SuiteBridgeLocalControlTransport::startEventStream(
    control::Operation operation, EventPayloadHandler handler, bool detailedMusic)
{
    if (eventThread_.joinable() || config_.socketPath.empty() ||
        config_.socketPath.size() >= sizeof(sockaddr_un{}.sun_path))
        return false;
    bool expected = false;
    if (!eventsRunning_.compare_exchange_strong(expected, true))
        return false;
    try {
        eventThread_ = std::thread(&SuiteBridgeLocalControlTransport::runEventStream,
            this, operation, std::move(handler), detailedMusic);
    }
    catch (...) {
        eventsRunning_.store(false);
        throw;
    }
    return true;
}

void SuiteBridgeLocalControlTransport::stopEventStream()
{
    eventsRunning_.store(false);
    {
        std::lock_guard<std::mutex> guard(eventSocketMutex_);
        if (eventSocketFd_ >= 0) shutdown(eventSocketFd_, SHUT_RDWR);
    }
    if (eventThread_.joinable()) eventThread_.join();
}

void SuiteBridgeLocalControlTransport::runEventStream(
    control::Operation operation, EventPayloadHandler deliverPayload, bool detailedMusic)
{
    bool useDetailed=detailedMusic;
    const auto clearEventSocket = [this](int fd) {
        std::lock_guard<std::mutex> guard(
            eventSocketMutex_);
        if (eventSocketFd_ == fd)
            eventSocketFd_ = -1;
    };

    while (eventsRunning_.load()) {
        ScopedFd socketFd(::socket(
            AF_UNIX,
            SOCK_SEQPACKET | SOCK_CLOEXEC,
            0));
        if (socketFd.get() < 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
            continue;
        }

        const int flags = fcntl(socketFd.get(), F_GETFL, 0);
        if (flags < 0 ||
            fcntl(socketFd.get(), F_SETFL, flags | O_NONBLOCK) < 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
            continue;
        }

        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        std::memcpy(
            address.sun_path,
            config_.socketPath.c_str(),
            config_.socketPath.size() + 1);

        int connected = ::connect(
            socketFd.get(),
            reinterpret_cast<sockaddr*>(&address),
            sizeof(address));
        if (connected != 0) {
            if (errno != EINPROGRESS &&
                errno != EAGAIN &&
                errno != EWOULDBLOCK) {
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
                continue;
            }
            if (!waitFor(
                    socketFd.get(),
                    POLLOUT,
                    Clock::now() + config_.connectTimeout)) {
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
                continue;
            }
            int socketError = 0;
            socklen_t socketErrorLength = sizeof(socketError);
            if (getsockopt(
                    socketFd.get(),
                    SOL_SOCKET,
                    SO_ERROR,
                    &socketError,
                    &socketErrorLength) != 0 ||
                socketError != 0) {
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
                continue;
            }
        }

        {
            std::lock_guard<std::mutex> guard(
                eventSocketMutex_);
            if (!eventsRunning_.load())
                break;
            eventSocketFd_ = socketFd.get();
        }

        control::Request request;
        request.requestId = nextRequestId_.fetch_add(1);
        if (request.requestId == 0)
            request.requestId = nextRequestId_.fetch_add(1);
        request.operation = operation;
        if(useDetailed)request.payload=control::MusicDetailedSubscription;
        request.deadlineNanoseconds =
            control::monotonicNowNanoseconds() +
            static_cast<std::uint64_t>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(
                    config_.operationTimeout).count());

        std::vector<std::uint8_t> requestFrame;
        if (!control::encodeRequest(request, requestFrame) ||
            !waitFor(
                socketFd.get(),
                POLLOUT,
                Clock::now() + config_.ioTimeout)) {
            clearEventSocket(socketFd.get());
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
            continue;
        }

        const ssize_t sent = ::send(
            socketFd.get(),
            requestFrame.data(),
            requestFrame.size(),
            MSG_NOSIGNAL);
        if (sent != static_cast<ssize_t>(requestFrame.size()) ||
            !waitFor(
                socketFd.get(),
                POLLIN,
                Clock::now() + config_.operationTimeout)) {
            clearEventSocket(socketFd.get());
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
            continue;
        }

        const auto receiveResponse = [this, &request](
            int fd,
            control::Response& response) -> bool {
            std::vector<std::uint8_t> frame(
                control::MaximumResponsePayloadBytes + 128U);
            const ssize_t received = ::recv(
                fd,
                frame.data(),
                frame.size(),
                MSG_TRUNC);
            if (received <= 0 ||
                static_cast<std::size_t>(received) > frame.size())
                return false;
            frame.resize(static_cast<std::size_t>(received));
            std::string decodeError;
            return control::decodeResponse(frame, response, decodeError) &&
                (response.requestId == request.requestId ||
                 response.result == control::Result::ProtocolMismatch);
        };

        control::Response response;
        if (!receiveResponse(socketFd.get(), response)) {
            clearEventSocket(socketFd.get());
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
            continue;
        }

        if (response.result == control::Result::ProtocolMismatch) {
            // Older bridges reject the opt-in byte at the frame boundary.
            // Only explicit handshake rejection permits legacy fallback.
            if(useDetailed) {
                useDetailed=false;
                clearEventSocket(socketFd.get());
                continue;
            }
            eventsRunning_.store(false);
        }
        else if (response.result == control::Result::Success &&
                 response.replyCode == 900 &&
                 deliverPayload(response.payload)) {
            // A later actual reconnect may find an upgraded bridge.
            useDetailed=detailedMusic;
            while (eventsRunning_.load()) {
                pollfd descriptor{};
                descriptor.fd = socketFd.get();
                descriptor.events = POLLIN;
                const int ready = ::poll(&descriptor, 1, -1);
                if (ready < 0 && errno == EINTR)
                    continue;
                if (ready <= 0 || !(descriptor.revents & POLLIN))
                    break;

                control::Response event;
                if (!receiveResponse(socketFd.get(), event))
                    break;
                if (event.result == control::Result::ProtocolMismatch) {
                    eventsRunning_.store(false);
                    break;
                }
                if (event.result != control::Result::Success ||
                    event.replyCode != 900 ||
                    !deliverPayload(event.payload))
                    break;
            }
        }

        clearEventSocket(socketFd.get());
        if (eventsRunning_.load())
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
}
bool SuiteBridgeLocalControlTransport::safeToken(const std::string&v){return !v.empty()&&v.size()<=128&&std::all_of(v.begin(),v.end(),[](unsigned char c){return std::isalnum(c)!=0||c=='-'||c=='_'||c=='.'||c==':';});}
SuiteBridgeCommandReply
SuiteBridgeLocalControlTransport::discoverSearchTimerCas()
{
    return executeOperation(control::Operation::SearchTimerCasCapability, {});
}

SuiteBridgeCommandReply
SuiteBridgeLocalControlTransport::observeSearchTimerCas(int nativeId)
{
    if (nativeId < 0)
        return fail(SuiteBridgeTransportStatus::Failed,
            "negative native search rule ID");
    return executeOperation(control::Operation::SearchTimerCasObserve,
        std::to_string(nativeId));
}

SuiteBridgeCommandReply
SuiteBridgeLocalControlTransport::executeSearchTimerCas(
    const std::string& action, const std::string& operationId,
    const std::string& fingerprint, int nativeId,
    const std::string& generation, const std::string& revision,
    const std::string& settings)
{
    // The daemon must reserve and exclusively claim the immutable mutation
    // before calling. This transport must perform exactly one socket send.
    if ((action != "update" && action != "activate" &&
         action != "deactivate" && action != "delete") ||
        nativeId < 0 || !safeToken(operationId) || !safeToken(fingerprint) ||
        !safeToken(generation) || !safeToken(revision) ||
        settings.size() > 8192U ||
        settings.find(char(0)) != std::string::npos ||
        settings.find(char(10)) != std::string::npos ||
        settings.find(char(13)) != std::string::npos ||
        (action == "update" ? settings.empty() : !settings.empty()))
        return fail(SuiteBridgeTransportStatus::Failed,
            "invalid native search CAS request");
    const std::string payload = std::string("1\n") + action + "\n" +
        operationId + "\n" + fingerprint + "\n" +
        std::to_string(nativeId) + "\n" + generation + "\n" +
        revision + "\n" + (settings.empty() ? "-" : settings);
    return executeOperation(control::Operation::SearchTimerCasExecute, payload);
}

SuiteBridgeCommandReply SuiteBridgeLocalControlTransport::discoverNativeProbe(){return executeOperation(control::Operation::NativeProbeCapability,{});}
SuiteBridgeCommandReply SuiteBridgeLocalControlTransport::executeNativeProbe(const SuiteBridgeNativeProbeRequest&r){
 if(!safeToken(r.commandId)||!safeToken(r.requestFingerprint)||!safeToken(r.operationId)||!safeToken(r.jobId)||!safeToken(r.attemptId)||r.claimEpoch==0||!safeToken(r.backendId)||!safeToken(r.agentId)||!safeToken(r.agentInstanceId)||r.backendGeneration==0||!safeToken(r.pluginInstanceEpoch)||!safeToken(r.probeNonce))return fail(SuiteBridgeTransportStatus::Failed,"invalid typed native probe request");
 return executeOperation(control::Operation::NativeProbeExecute,r.commandId+"\n"+r.requestFingerprint+"\n"+r.operationId+"\n"+r.jobId+"\n"+r.attemptId+"\n"+std::to_string(r.claimEpoch)+"\n"+r.backendId+"\n"+r.agentId+"\n"+r.agentInstanceId+"\n"+std::to_string(r.backendGeneration)+"\n"+r.pluginInstanceEpoch+"\n"+r.probeNonce);
}
SuiteBridgeCommandReply SuiteBridgeLocalControlTransport::readNativeProbe(const SuiteBridgeNativeProbeReadbackRequest&r){
 if(!safeToken(r.commandId)||!safeToken(r.requestFingerprint)||!safeToken(r.pluginInstanceEpoch)||r.nativeExecutionSequence==0)return fail(SuiteBridgeTransportStatus::Failed,"invalid typed native probe readback request");
 return executeOperation(control::Operation::NativeProbeReadback,r.commandId+"\n"+r.requestFingerprint+"\n"+r.pluginInstanceEpoch+"\n"+std::to_string(r.nativeExecutionSequence));
}
SuiteBridgeHbbtvCommandReply SuiteBridgeLocalControlTransport::discoverHbbtv(const std::string& channelId){
 if(!safeToken(channelId)||channelId.size()>=64)return {};
 return hbbtvReply(executeOperation(control::Operation::HbbtvDiscovery,"1 "+channelId));
}
SuiteBridgeHbbtvCommandReply SuiteBridgeLocalControlTransport::controlHbbtv(const SuiteBridgeHbbtvRuntimeRequest&r){
 const char* operation=hbbtvRuntimeOperationName(r.operation);
 if(operation==nullptr||!safeToken(r.sessionId)||r.sessionId.size()>=128||!safeToken(r.channelId)||r.channelId.size()>=64||r.applicationId==0||r.descriptorRevision==0)return {};
 const bool input=r.operation==SuiteBridgeHbbtvRuntimeOperation::Input;
 const char* action=hbbtvInputActionName(r.inputAction);
 if((input&&action==nullptr)||(!input&&r.inputAction!=SuiteBridgeHbbtvInputAction::None))return {};
 std::string payload=std::string(operation)+" 1 "+r.sessionId+" "+r.channelId+" "+std::to_string(r.applicationId)+" "+std::to_string(r.descriptorRevision);
 if(input)payload+=" "+std::string(action);
 return hbbtvReply(executeOperation(control::Operation::HbbtvRuntime,payload));
}
SuiteBridgeHbbtvCommandReply SuiteBridgeLocalControlTransport::readHbbtvPresentation(const SuiteBridgeHbbtvPresentationRequest&r){
 if(!safeToken(r.sessionId)||r.sessionId.size()>=128)return {};
 if(r.operation==SuiteBridgeHbbtvPresentationOperation::Meta){
  if(r.offset!=0)return {};
  return hbbtvReply(executeOperation(control::Operation::HbbtvPresentation,"META 2 "+r.sessionId+" "+std::to_string(r.frameRevision)));
 }
 if(r.operation==SuiteBridgeHbbtvPresentationOperation::Chunk){
  if(r.frameRevision==0)return {};
  return hbbtvReply(executeOperation(control::Operation::HbbtvPresentation,"CHUNK 2 "+r.sessionId+" "+std::to_string(r.frameRevision)+" "+std::to_string(r.offset)));
 }
 return {};
}
SuiteBridgeHbbtvCommandReply SuiteBridgeLocalControlTransport::readHbbtvPresentationBatch(
    const SuiteBridgeHbbtvPresentationRequest& request,
    std::uint32_t maximumBytes)
{
    constexpr std::uint32_t MaximumBatchBytes = 2U * 49152U;
    if (!safeToken(request.sessionId) || request.sessionId.size() >= 128U ||
        request.operation != SuiteBridgeHbbtvPresentationOperation::Chunk ||
        request.frameRevision == 0U || maximumBytes == 0U ||
        maximumBytes > MaximumBatchBytes)
        return {};

    const std::string payload =
        "BATCH 2 " + request.sessionId + " " +
        std::to_string(request.frameRevision) + " " +
        std::to_string(request.offset) + " " +
        std::to_string(maximumBytes);
    SuiteBridgeHbbtvCommandReply reply =
        hbbtvReply(executeOperation(control::Operation::HbbtvPresentation, payload));
    if (reply.transportStatus == SuiteBridgeHbbtvTransportStatus::Success &&
        reply.replyCode == 504)
    {
        reply.transportStatus = SuiteBridgeHbbtvTransportStatus::Unavailable;
        reply.transportSucceeded = false;
    }
    return reply;
}
SuiteBridgeHbbtvCommandReply SuiteBridgeLocalControlTransport::readHbbtvMedia(const SuiteBridgeHbbtvMediaRequest&r){
 if(!safeToken(r.sessionId)||r.sessionId.size()>=128)return {};
 return hbbtvReply(executeOperation(control::Operation::HbbtvMedia,"1 "+r.sessionId));
}
SuiteBridgeCommandReply SuiteBridgeLocalControlTransport::editMusicCatalog(
    const music::Edit &request,music::CatalogStatus &status)
{
    status=music::CatalogStatus::Failed;
    std::string payload;
    if (!music::encodeEdit(request,payload))
        return fail(SuiteBridgeTransportStatus::Failed,"invalid typed music edit request");
    auto reply=executeOperation(control::Operation::MusicCatalogEdit,payload);
    if (!reply.transportSucceeded()) return reply;
    if ((reply.replyCode!=900 && reply.replyCode!=451) ||
        !music::decodeCatalogStatus(reply.payload,status) ||
        ((reply.replyCode==900)!=(status==music::CatalogStatus::Accepted))) {
        status=music::CatalogStatus::Failed;
        return fail(SuiteBridgeTransportStatus::Failed,"invalid music edit result");
    }
    return reply;
}

SuiteBridgeCommandReply SuiteBridgeLocalControlTransport::scanMusicCatalog(
    music::ScanAction action,music::CatalogStatus &status)
{
    status=music::CatalogStatus::Failed;
    std::string payload;
    if (!music::encodeScan(action,payload))
        return fail(SuiteBridgeTransportStatus::Failed,"invalid typed music scan request");
    auto reply=executeOperation(control::Operation::MusicCatalogScan,payload);
    if (!reply.transportSucceeded()) return reply;
    if ((reply.replyCode!=900 && reply.replyCode!=451) ||
        !music::decodeCatalogStatus(reply.payload,status) ||
        ((reply.replyCode==900)!=(status==music::CatalogStatus::Accepted))) {
        status=music::CatalogStatus::Failed;
        return fail(SuiteBridgeTransportStatus::Failed,"invalid music scan result");
    }
    return reply;
}

SuiteBridgeCommandReply SuiteBridgeLocalControlTransport::readMusicArtwork(
    std::int64_t trackId,music::ArtworkResult &result)
{
    result={};
    std::string payload;
    if (!music::encodeArtworkRequest(trackId,payload))
        return fail(SuiteBridgeTransportStatus::Failed,"invalid typed music artwork request");
    music::ArtworkResult received;
    received.trackId=trackId;
    auto reply=executeOperation(control::Operation::MusicCatalogArtwork,payload,&received);
    if (reply.transportSucceeded()) result=std::move(received);
    return reply;
}

SuiteBridgeCommandReply SuiteBridgeLocalControlTransport::playMusicCatalog(
    const music::Play &request,music::PlayResult &result)
{
    result={};
    std::string payload;
    if (!music::encodePlay(request,payload))
        return fail(SuiteBridgeTransportStatus::Failed,"invalid typed music play request");
    auto reply=executeOperation(control::Operation::MusicCatalogPlay,payload);
    if (!reply.transportSucceeded()) return reply;
    if ((reply.replyCode!=900 && reply.replyCode!=451) ||
        !music::decodePlayResult(reply.payload,result) ||
        ((reply.replyCode==900)!=(result.status==0))) {
        result={};
        return fail(SuiteBridgeTransportStatus::Failed,"invalid music play result");
    }
    return reply;
}

SuiteBridgeCommandReply SuiteBridgeLocalControlTransport::controlMusicPlayback(
    const music::Control &request, music::ControlStatus &status)
{
    status=music::ControlStatus::Invalid;
    std::string payload;
    if (!music::encodeControl(request,payload))
        return fail(SuiteBridgeTransportStatus::Failed,"invalid typed music playback control");
    auto reply=executeOperation(control::Operation::MusicPlaybackControl,payload);
    if (!reply.transportSucceeded()) return reply;
    if ((reply.replyCode!=900 && reply.replyCode!=451) ||
        !music::decodeControlStatus(reply.payload,status) ||
        ((reply.replyCode==900)!=(status==music::ControlStatus::Accepted))) {
        status=music::ControlStatus::Invalid;
        return fail(SuiteBridgeTransportStatus::Failed,"invalid music playback control result");
    }
    return reply;
}

SuiteBridgeCommandReply SuiteBridgeLocalControlTransport::queryMusicCatalog(
    const music::Query &query, music::Page &page)
{
    page = {};
    std::string payload;
    if (!music::encodeQuery(query, payload))
        return fail(SuiteBridgeTransportStatus::Failed,"invalid typed music catalog query");
    auto reply=executeOperation(control::Operation::MusicCatalogQuery,payload);
    if (!reply.transportSucceeded()) return reply;
    // Older bridges reject the optional batch kind with 501. Let the
    // API fall back to the existing single-track history contract.
    if(query.kind==music::TrackHistoryBatch&&reply.replyCode==501)return reply;
    if ((reply.replyCode!=900 && reply.replyCode!=451) ||
        !music::decodePage(reply.payload,query,page) ||
        ((reply.replyCode==900)!=(page.status==0))) {
        page={};
        return fail(SuiteBridgeTransportStatus::Failed,"invalid music catalog result");
    }
    return reply;
}

const char* nativeReplayEvidenceFailure(const SuiteBridgeCommandReply& reply)
{
    switch(reply.transportStatus) {
    case SuiteBridgeTransportStatus::Unavailable: return "socket_unavailable";
    case SuiteBridgeTransportStatus::Timeout: return "socket_timeout";
    case SuiteBridgeTransportStatus::Failed: return "socket_or_protocol_failed";
    case SuiteBridgeTransportStatus::Success: break;
    }
    if(reply.replyCode==900 && reply.payload=="native_replay_evidence_matched")
        return nullptr;
    if(reply.replyCode==555 && reply.payload=="native_replay_evidence_unmatched")
        return "sample_unmatched";
    return "unexpected_bridge_reply";
}

SuiteBridgeCommandReply SuiteBridgeLocalControlTransport::consumeNativeReplayEvidence(
    const native_replay::Observation& observation)
{
    std::string payload;
    if (!native_replay::encode(observation,payload))
        return fail(SuiteBridgeTransportStatus::Failed,"invalid native replay evidence");
    return executeOperation(control::Operation::NativeReplayEvidence,payload);
}

SuiteBridgeCommandReply SuiteBridgeLocalControlTransport::readMusicSnapshot(){
 return executeOperation(control::Operation::MusicSnapshot,{});
}
SuiteBridgeCommandReply SuiteBridgeLocalControlTransport::updateWeatherConfig(const weather::ConfigUpdate &request){
 std::string payload;
 if(!weather::encodeUpdate(request,payload))
     return fail(SuiteBridgeTransportStatus::Failed,"invalid typed weather config update");
 return executeOperation(control::Operation::WeatherConfigUpdate,payload);
}
SuiteBridgeCommandReply SuiteBridgeLocalControlTransport::readWeatherSnapshot(){
 return executeOperation(control::Operation::WeatherSnapshot,{});
}
SuiteBridgeTeletextCommandReply SuiteBridgeLocalControlTransport::discoverTeletext(){
 return teletextReply(executeOperation(control::Operation::TeletextCapability,"1"));
}
SuiteBridgeTeletextCommandReply SuiteBridgeLocalControlTransport::requestTeletextPage(const SuiteBridgeTeletextPageRequest&r){
 if(!safeToken(r.channelId)||r.channelId.size()>=64||r.pageNumber<100||r.pageNumber>899||(!r.automaticSubpage&&r.subpageCode==0xffffU))return {};
 std::string payload="1 "+r.channelId+" "+std::to_string(r.pageNumber)+" ";
 payload+=r.automaticSubpage?"auto":std::to_string(r.subpageCode);
 return teletextReply(executeOperation(control::Operation::TeletextPage,payload));
}
SuiteBridgeArtworkCommandReply SuiteBridgeLocalControlTransport::requestArtwork(const std::string& channelId,const std::string& eventId){
 if(!safeToken(channelId)||!safeToken(eventId))return {};
 return readReply<SuiteBridgeArtworkCommandReply>(
     executeOperation(control::Operation::EpgArtwork,channelId+" "+eventId));
}
SuiteBridgeEpgTypeSnapshotTransportPage SuiteBridgeLocalControlTransport::requestEpgTypeSnapshot(std::int64_t fromTime,std::int64_t untilTime,std::uint64_t offset,std::size_t limit){
 SuiteBridgeEpgTypeSnapshotTransportPage page;
 if(fromTime<=0||untilTime<=fromTime||untilTime-fromTime>72*60*60||offset>1000000||limit==0||limit>64)return page;
 const auto reply=executeOperation(control::Operation::EpgTypeSnapshot,std::to_string(fromTime)+" "+std::to_string(untilTime)+" "+std::to_string(offset)+" "+std::to_string(limit));
 page.replyCode=reply.replyCode;
 switch(reply.transportStatus){
  case SuiteBridgeTransportStatus::Success:page.transportStatus=SuiteBridgeReadTransportStatus::Success;break;
  case SuiteBridgeTransportStatus::Unavailable:page.transportStatus=SuiteBridgeReadTransportStatus::Unavailable;break;
  case SuiteBridgeTransportStatus::Timeout:page.transportStatus=SuiteBridgeReadTransportStatus::Timeout;break;
  case SuiteBridgeTransportStatus::Failed:page.transportStatus=SuiteBridgeReadTransportStatus::Failed;break;
 }
 page.transportSucceeded=page.transportStatus==SuiteBridgeReadTransportStatus::Success&&page.replyCode==250;
 if(!page.transportSucceeded)return page;
 page.payloadValid=detail::parseEpgTypeSnapshotPayload(reply.payload,fromTime,untilTime,offset,limit,page);
 if(!page.payloadValid)page.items.clear();
 return page;
}
SuiteBridgeMetadataCommandReply SuiteBridgeLocalControlTransport::requestMetadata(const std::string& channelId,const std::string& eventId){
 if(!safeToken(channelId)||!safeToken(eventId))return {};
 return readReply<SuiteBridgeMetadataCommandReply>(
     executeOperation(control::Operation::EpgMetadata,channelId+" "+eventId));
}
SuiteBridgeRecordingMetadataCommandReply SuiteBridgeLocalControlTransport::requestRecordingMetadata(const std::string& recordingKey){
 if(!VdrRecordingNativeIdentity::isValidKey(recordingKey))return {};
 return readReply<SuiteBridgeRecordingMetadataCommandReply>(
     executeOperation(control::Operation::RecordingMetadata,recordingKey));
}
SuiteBridgeCommandReply SuiteBridgeLocalControlTransport::discoverLiveSource(){return executeOperation(control::Operation::LiveCapability,{});}
SuiteBridgeCommandReply SuiteBridgeLocalControlTransport::openLiveSource(
    const SuiteBridgeLiveSourceOpenRequest& r)
{
 if(!safeToken(r.leaseId)||!safeToken(r.channelId)||!safeToken(r.pluginInstanceEpoch))
     return fail(SuiteBridgeTransportStatus::Failed,"invalid typed live source open request");
 std::string payload=r.leaseId+"\n"+r.channelId+"\n"+r.pluginInstanceEpoch;
 if(r.mode==SuiteBridgeLiveOpenMode::Independent) payload+="\nindependent";
 else if(r.mode!=SuiteBridgeLiveOpenMode::LocalView)
     return fail(SuiteBridgeTransportStatus::Failed,"invalid typed live source mode");
 return executeOperation(control::Operation::LiveOpen,payload);
}
SuiteBridgeCommandReply SuiteBridgeLocalControlTransport::closeLiveSource(const SuiteBridgeLiveSourceLeaseRequest&r){if(!safeToken(r.leaseId)||!safeToken(r.pluginInstanceEpoch))return fail(SuiteBridgeTransportStatus::Failed,"invalid typed live source close request");return executeOperation(control::Operation::LiveClose,r.leaseId+"\n"+r.pluginInstanceEpoch);}
SuiteBridgeCommandReply SuiteBridgeLocalControlTransport::statusLiveSource(const SuiteBridgeLiveSourceLeaseRequest&r){if(!safeToken(r.leaseId)||!safeToken(r.pluginInstanceEpoch))return fail(SuiteBridgeTransportStatus::Failed,"invalid typed live source status request");return executeOperation(control::Operation::LiveStatus,r.leaseId+"\n"+r.pluginInstanceEpoch);}
SuiteBridgeCommandReply SuiteBridgeLocalControlTransport::execute(
    SuiteBridgeLocalCommand command)
{
 switch(command){
  case SuiteBridgeLocalCommand::DiscoverSchema1:
   return executeOperation(control::Operation::CapabilityDiscovery,{});
  case SuiteBridgeLocalCommand::OsdSnapshot:
   return executeOperation(control::Operation::OsdSnapshot,{});
  case SuiteBridgeLocalCommand::Snapshot:
   return fail(
       SuiteBridgeTransportStatus::Unavailable,
       "local control operation not migrated");
  case SuiteBridgeLocalCommand::UpdateRecordings:
   return fail(
       SuiteBridgeTransportStatus::Unavailable,
       "recording refresh requires SVDRP transport");
  case SuiteBridgeLocalCommand::VideoDirectory:
   // VPATH 1 is a read-only SVDRP command, not a local control operation.
   return fail(
       SuiteBridgeTransportStatus::Unavailable,
       "video directory discovery requires SVDRP transport");
 }
 return fail(SuiteBridgeTransportStatus::Failed,"unknown local command");
}
bool SuiteBridgeLocalControlTransport::legacyOsdInputAvailable()
{
 SuiteBridgeHandshakeService handshake(*this);
 const auto result=handshake.discover();
 return result.compatible() &&
     result.discovery.capabilityAvailable("osd.control");
}
SuiteBridgeCommandReply SuiteBridgeLocalControlTransport::executeLegacyOsdInput(
    const LegacyOsdInputCommand& request,
    const std::string& requestFingerprint)
{
 if(!legacyOsdInputCommandValid(request) ||
    !safeToken(requestFingerprint))
  return fail(
      SuiteBridgeTransportStatus::Failed,
      "invalid typed Legacy OSD input request");
 return executeOperation(
     control::Operation::OsdInput,
     request.inputCommandId+"\n"+
     requestFingerprint+"\n"+
     std::to_string(request.backendGeneration)+"\n"+
     request.osdSurfaceId+"\n"+
     request.osdEpoch+"\n"+
     request.controllerLeaseId+"\n"+
     std::to_string(request.controllerLeaseEpoch)+"\n"+
     std::to_string(request.leaseRevision)+"\n"+
     legacyOsdInputActionName(request.action)+"\n"+
     std::to_string(request.deadline));
}
SuiteBridgeCommandReply SuiteBridgeLocalControlTransport::executeOperation(control::Operation op,const std::string&payload,music::ArtworkResult *artwork){
 if(config_.socketPath.empty()||config_.socketPath.size()>=sizeof(sockaddr_un::sun_path))return fail(SuiteBridgeTransportStatus::Failed,"invalid local control socket path");
 const auto operationTimeout=op==control::Operation::MusicCatalogArtwork?config_.musicArtworkTimeout:config_.operationTimeout;
 auto operationDeadline=Clock::now()+operationTimeout; ScopedFd fd(socket(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0)); if(!fd.valid())return fail(SuiteBridgeTransportStatus::Unavailable,"local control socket unavailable");
 int flags=fcntl(fd.get(),F_GETFL,0);if(flags<0||fcntl(fd.get(),F_SETFL,flags|O_NONBLOCK)!=0)return fail(SuiteBridgeTransportStatus::Failed,"local control socket configuration failed");
 sockaddr_un a{};a.sun_family=AF_UNIX;std::copy(config_.socketPath.begin(),config_.socketPath.end(),a.sun_path);a.sun_path[config_.socketPath.size()]='\0';
 if(connect(fd.get(),reinterpret_cast<const sockaddr*>(&a),sizeof(a))!=0){if(errno!=EINPROGRESS&&errno!=EAGAIN){
     const bool unavailable=errno==ENOENT||errno==ECONNREFUSED;
     return fail(unavailable?SuiteBridgeTransportStatus::Unavailable:SuiteBridgeTransportStatus::Failed,
         unavailable?"local control endpoint unavailable":"local control endpoint connect failed");
   }auto d=std::min(operationDeadline,Clock::now()+config_.connectTimeout);if(!waitFor(fd.get(),POLLOUT,d))return fail(SuiteBridgeTransportStatus::Unavailable,"local control endpoint unavailable");int e=0;socklen_t z=sizeof(e);if(getsockopt(fd.get(),SOL_SOCKET,SO_ERROR,&e,&z)!=0||e!=0)return fail(SuiteBridgeTransportStatus::Unavailable,"local control endpoint unavailable");}
 control::Request q;q.operation=op;q.requestId=nextRequestId_.fetch_add(1);if(q.requestId==0)q.requestId=nextRequestId_.fetch_add(1);q.deadlineNanoseconds=control::monotonicNowNanoseconds()+static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(operationTimeout).count());q.payload=payload;
 std::vector<std::uint8_t> frame;if(!control::encodeRequest(q,frame))return fail(SuiteBridgeTransportStatus::Failed,"local control request encoding failed");
 if(!waitFor(fd.get(),POLLOUT,std::min(operationDeadline,Clock::now()+config_.ioTimeout)))return fail(SuiteBridgeTransportStatus::Failed,"local control request send timed out");
 ssize_t sent=send(fd.get(),frame.data(),frame.size(),MSG_NOSIGNAL);if(sent!=static_cast<ssize_t>(frame.size()))return fail(SuiteBridgeTransportStatus::Failed,"local control request send failed");
 if(!waitFor(fd.get(),POLLIN,(op==control::Operation::MusicCatalogQuery||op==control::Operation::MusicPlaybackControl||op==control::Operation::MusicCatalogPlay||op==control::Operation::MusicCatalogArtwork||op==control::Operation::MusicCatalogEdit||op==control::Operation::MusicCatalogScan||op==control::Operation::WeatherConfigUpdate)?operationDeadline:std::min(operationDeadline,Clock::now()+config_.ioTimeout)))return fail(SuiteBridgeTransportStatus::Timeout,"local control response timed out");
 std::vector<std::uint8_t>b(control::MaximumResponseFrameBytes+1);ssize_t n=recv(fd.get(),b.data(),b.size(),MSG_TRUNC);if(n<=0||static_cast<std::size_t>(n)>control::MaximumResponseFrameBytes)return fail(SuiteBridgeTransportStatus::Failed,"local control response framing failed");b.resize(static_cast<std::size_t>(n));control::Response p;std::string why;if(!control::decodeResponse(b,p,why)||p.requestId!=q.requestId)return fail(SuiteBridgeTransportStatus::Failed,"local control response protocol mismatch");
 if(p.result==control::Result::DeadlineExpired && op==control::Operation::WeatherConfigUpdate)
     return fail(SuiteBridgeTransportStatus::Timeout,"weather configuration deadline expired; outcome may be unknown");
 if(p.result==control::Result::DeadlineExpired && (op==control::Operation::MusicPlaybackControl||op==control::Operation::MusicCatalogPlay||op==control::Operation::MusicCatalogEdit||op==control::Operation::MusicCatalogScan))
     return fail(SuiteBridgeTransportStatus::Timeout,"music mutation deadline expired; outcome may be unknown");
 if(p.result!=control::Result::Success&&p.result!=control::Result::NativeRejected&&p.result!=control::Result::StaleRejected)return fail(p.result==control::Result::DeadlineExpired?SuiteBridgeTransportStatus::Timeout:SuiteBridgeTransportStatus::Failed,diagnostic(p.result));
 if(artwork) {
     music::ArtworkAssembly assembly(artwork->trackId);
     while(true) {
         if(!assembly.Append(p)) return fail(SuiteBridgeTransportStatus::Failed,"invalid music artwork frame");
         if(assembly.Done()) break;
         if(!waitFor(fd.get(),POLLIN,operationDeadline))
             return fail(SuiteBridgeTransportStatus::Timeout,"music artwork transfer timed out");
         b.resize(control::MaximumResponseFrameBytes+1);
         n=recv(fd.get(),b.data(),b.size(),MSG_TRUNC);
         if(n<=0||static_cast<std::size_t>(n)>control::MaximumResponseFrameBytes)
             return fail(SuiteBridgeTransportStatus::Failed,"incomplete music artwork transfer");
         b.resize(static_cast<std::size_t>(n));
         if(!control::decodeResponse(b,p,why)||p.requestId!=q.requestId)
             return fail(SuiteBridgeTransportStatus::Failed,"music artwork response protocol mismatch");
     }
     *artwork=assembly.Take();
     p.payload.clear();
 }
 SuiteBridgeCommandReply r;r.transportStatus=SuiteBridgeTransportStatus::Success;r.replyCode=p.replyCode;r.payload=std::move(p.payload);r.diagnostic=diagnostic(p.result);return r;
}
SuiteBridgeCommandReply SuiteBridgePrioritizedLocalTransport::execute(
    SuiteBridgeLocalCommand command)
{
 auto reply=dedicated_.execute(command);
 if(reply.transportStatus!=SuiteBridgeTransportStatus::Unavailable)
  return reply;
 return compatibility_.execute(command);
}
bool SuiteBridgePrioritizedLegacyOsdInputTransport::legacyOsdInputAvailable()
{
 SuiteBridgeHandshakeService handshake(capabilityTransport_);
 const auto result=handshake.discover();
 return result.compatible() &&
     result.discovery.capabilityAvailable("osd.control");
}
SuiteBridgeCommandReply SuiteBridgePrioritizedLegacyOsdInputTransport::executeLegacyOsdInput(
    const LegacyOsdInputCommand& request,
    const std::string& requestFingerprint)
{
 auto reply=dedicated_.executeLegacyOsdInput(
     request,requestFingerprint);
 if(reply.transportStatus!=SuiteBridgeTransportStatus::Unavailable)
  return reply;
 return compatibility_.executeLegacyOsdInput(
     request,requestFingerprint);
}
SuiteBridgeHbbtvCommandReply SuiteBridgePrioritizedHbbtvTransport::discoverHbbtv(const std::string& channelId){return select([&](auto&t){return t.discoverHbbtv(channelId);});}
SuiteBridgeHbbtvCommandReply SuiteBridgePrioritizedHbbtvTransport::controlHbbtv(const SuiteBridgeHbbtvRuntimeRequest&r){
 if(r.operation==SuiteBridgeHbbtvRuntimeOperation::Input)
  return compatibility_.controlHbbtv(r);
 return select([&](auto&t){return t.controlHbbtv(r);});
}
SuiteBridgeHbbtvCommandReply SuiteBridgePrioritizedHbbtvTransport::readHbbtvPresentation(const SuiteBridgeHbbtvPresentationRequest&r){return select([&](auto&t){return t.readHbbtvPresentation(r);});}
SuiteBridgeHbbtvCommandReply SuiteBridgePrioritizedHbbtvTransport::readHbbtvPresentationBatch(
    const SuiteBridgeHbbtvPresentationRequest& request, std::uint32_t maximumBytes)
{
 auto reply=dedicated_.readHbbtvPresentationBatch(request,maximumBytes);
 if(reply.transportStatus!=SuiteBridgeHbbtvTransportStatus::Unavailable) return reply;
 return compatibility_.readHbbtvPresentationBatch(request,maximumBytes);
}
SuiteBridgeHbbtvCommandReply SuiteBridgePrioritizedHbbtvTransport::readHbbtvMedia(const SuiteBridgeHbbtvMediaRequest&r){return select([&](auto&t){return t.readHbbtvMedia(r);});}
SuiteBridgeTeletextCommandReply SuiteBridgePrioritizedTeletextTransport::discoverTeletext(){return select([](auto&t){return t.discoverTeletext();});}
SuiteBridgeTeletextCommandReply SuiteBridgePrioritizedTeletextTransport::requestTeletextPage(const SuiteBridgeTeletextPageRequest&r){return select([&](auto&t){return t.requestTeletextPage(r);});}
SuiteBridgeArtworkCommandReply SuiteBridgePrioritizedArtworkTransport::requestArtwork(const std::string& channelId,const std::string& eventId){
 auto reply=dedicated_.requestArtwork(channelId,eventId);
 if(reply.transportStatus!=SuiteBridgeReadTransportStatus::Unavailable)return reply;
 return compatibility_.requestArtwork(channelId,eventId);
}
SuiteBridgeEpgTypeSnapshotTransportPage SuiteBridgePrioritizedEpgTypeSnapshotTransport::requestEpgTypeSnapshot(std::int64_t fromTime,std::int64_t untilTime,std::uint64_t offset,std::size_t limit){
 auto reply=dedicated_.requestEpgTypeSnapshot(fromTime,untilTime,offset,limit);
 if(reply.transportStatus!=SuiteBridgeReadTransportStatus::Unavailable)return reply;
 return compatibility_.requestEpgTypeSnapshot(fromTime,untilTime,offset,limit);
}
SuiteBridgeMetadataCommandReply SuiteBridgePrioritizedMetadataTransport::requestMetadata(const std::string& channelId,const std::string& eventId){
 auto reply=dedicated_.requestMetadata(channelId,eventId);
 if(reply.transportStatus!=SuiteBridgeReadTransportStatus::Unavailable)return reply;
 return compatibility_.requestMetadata(channelId,eventId);
}
SuiteBridgeRecordingMetadataCommandReply SuiteBridgePrioritizedRecordingMetadataTransport::requestRecordingMetadata(const std::string& recordingKey){
 auto reply=dedicated_.requestRecordingMetadata(recordingKey);
 if(reply.transportStatus!=SuiteBridgeReadTransportStatus::Unavailable)return reply;
 return compatibility_.requestRecordingMetadata(recordingKey);
}
SuiteBridgeCommandReply SuiteBridgePrioritizedLiveTransport::discoverLiveSource(){return select([](auto&t){return t.discoverLiveSource();});}
SuiteBridgeCommandReply SuiteBridgePrioritizedLiveTransport::openLiveSource(const SuiteBridgeLiveSourceOpenRequest&r){return select([&](auto&t){return t.openLiveSource(r);});}
SuiteBridgeCommandReply SuiteBridgePrioritizedLiveTransport::closeLiveSource(const SuiteBridgeLiveSourceLeaseRequest&r){return select([&](auto&t){return t.closeLiveSource(r);});}
SuiteBridgeCommandReply SuiteBridgePrioritizedLiveTransport::statusLiveSource(const SuiteBridgeLiveSourceLeaseRequest&r){return select([&](auto&t){return t.statusLiveSource(r);});}
SuiteBridgeCommandReply SuiteBridgePrioritizedNativeProbeTransport::discoverNativeProbe(){return select([](auto&t){return t.discoverNativeProbe();});}
SuiteBridgeCommandReply SuiteBridgePrioritizedNativeProbeTransport::executeNativeProbe(const SuiteBridgeNativeProbeRequest&r){return select([&](auto&t){return t.executeNativeProbe(r);});}
SuiteBridgeCommandReply SuiteBridgePrioritizedNativeProbeTransport::readNativeProbe(const SuiteBridgeNativeProbeReadbackRequest&r){return select([&](auto&t){return t.readNativeProbe(r);});}
} // namespace vdrsuite::agent
