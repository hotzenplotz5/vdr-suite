#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "suitebridge_control_plane.h"

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <sstream>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace
{
using namespace vdrsuite::agent::control;

bool configure(int fd)
{
  const int descriptorFlags = fcntl(fd, F_GETFD, 0);
  const int statusFlags = fcntl(fd, F_GETFL, 0);
  return descriptorFlags >= 0 &&
      statusFlags >= 0 &&
      fcntl(fd, F_SETFD, descriptorFlags | FD_CLOEXEC) == 0 &&
      fcntl(fd, F_SETFL, statusFlags | O_NONBLOCK) == 0;
}

bool safePath(const std::string &path)
{
  return !path.empty() && path.size() < sizeof(sockaddr_un::sun_path);
}

bool safeHbbtvSessionId(const std::string &value)
{
  if (value.empty() || value.size() >= 128)
    return false;
  return std::all_of(value.begin(), value.end(), [](unsigned char character) {
    return (character >= 'A' && character <= 'Z') ||
        (character >= 'a' && character <= 'z') ||
        (character >= '0' && character <= '9') ||
        character == '_' || character == '-' || character == '.';
  });
}

} // namespace

SuiteBridgeControlPlane::SuiteBridgeControlPlane(
    std::string socketPath,
    std::size_t criticalQueueCapacity,
    std::size_t interactiveQueueCapacity,
    std::size_t externalPluginQueueCapacity,
    std::size_t backgroundProviderQueueCapacity)
    : socketPath_(std::move(socketPath)),
      queueCapacity_{
          std::max<std::size_t>(1, criticalQueueCapacity),
          std::max<std::size_t>(1, interactiveQueueCapacity),
          std::max<std::size_t>(1, externalPluginQueueCapacity),
          std::max<std::size_t>(1, backgroundProviderQueueCapacity)}
{
}

SuiteBridgeControlPlane::~SuiteBridgeControlPlane()
{
  Stop();
}

std::size_t SuiteBridgeControlPlane::operationIndex(Operation operation)
{
  const auto value = static_cast<std::uint16_t>(operation);
  return value >= 1 && value <= OperationCount
      ? static_cast<std::size_t>(value - 1)
      : 0;
}

std::size_t SuiteBridgeControlPlane::classIndex(ServiceClass serviceClass)
{
  switch (serviceClass) {
    case ServiceClass::CriticalControl:
      return 0;
    case ServiceClass::InteractiveControlRead:
      return 1;
    case ServiceClass::ExternalPluginInteractive:
      return 2;
    case ServiceClass::BackgroundProvider:
      return 3;
  }
  return 0;
}

bool SuiteBridgeControlPlane::Start(Handler handler, Logger logger, SuiteBridgeMusicCatalog::Caller directMusicCatalog)
{
  if (running_.load() || !handler || !safePath(socketPath_))
    return false;

  handler_ = std::move(handler);
  directMusicCatalogCaller_ = std::move(directMusicCatalog);
  logger_ = std::move(logger);
  stopRequested_.store(false);
  {
    std::lock_guard<std::mutex> guard(presentationEventMutex_);
    presentationEventSubscribers_.clear();
    latestPresentationSessionId_.clear();
    latestPresentationFrameRevision_ = 0;
    presentationEventDirty_ = false;
    statusEventDirty_ = false;
    musicEventDirty_ = false;
    musicEventCatalogDirty_ = false;
  }

  listenFd_ = socket(
      AF_UNIX,
      SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK,
      0);
  if (listenFd_ < 0)
    return false;

  sockaddr_un address{};
  address.sun_family = AF_UNIX;
  std::copy(socketPath_.begin(), socketPath_.end(), address.sun_path);
  address.sun_path[socketPath_.size()] = '\0';
  unlink(socketPath_.c_str());

  if (bind(
          listenFd_,
          reinterpret_cast<const sockaddr *>(&address),
          sizeof(address)) != 0 ||
      chmod(socketPath_.c_str(), 0660) != 0 ||
      listen(listenFd_, 32) != 0) {
    close(listenFd_);
    listenFd_ = -1;
    unlink(socketPath_.c_str());
    return false;
  }

  running_.store(true);
  workerThreads_[0] = std::thread(
      &SuiteBridgeControlPlane::workerLoop,
      this,
      ServiceClass::CriticalControl);
  workerThreads_[1] = std::thread(
      &SuiteBridgeControlPlane::workerLoop,
      this,
      ServiceClass::InteractiveControlRead);
  workerThreads_[2] = std::thread(
      &SuiteBridgeControlPlane::workerLoop,
      this,
      ServiceClass::ExternalPluginInteractive);
  workerThreads_[3] = std::thread(
      &SuiteBridgeControlPlane::workerLoop,
      this,
      ServiceClass::BackgroundProvider);
  presentationEventThread_ = std::thread(
      &SuiteBridgeControlPlane::presentationEventLoop,
      this);
  acceptThread_ = std::thread(
      &SuiteBridgeControlPlane::acceptLoop,
      this);
  return true;
}

void SuiteBridgeControlPlane::Stop()
{
  if (!running_.exchange(false))
    return;

  {
    // Pair the stop predicate with both condition-variable wait mutexes.
    std::scoped_lock lock(queueMutex_, presentationEventMutex_);
    stopRequested_.store(true);
  }
  // Wake the accept thread without closing/reusing its descriptor while
  // it may still be polling or accepting on it.
  if (listenFd_ >= 0)
    shutdown(listenFd_, SHUT_RDWR);

  for (auto &changed : queueChanged_)
    changed.notify_all();

  if (acceptThread_.joinable())
    acceptThread_.join();
  if (listenFd_ >= 0) {
    close(listenFd_);
    listenFd_ = -1;
  }

  presentationEventChanged_.notify_all();
  if (presentationEventThread_.joinable())
    presentationEventThread_.join();

  closeQueued(Result::ProviderUnavailable, "shutdown");

  for (auto &changed : queueChanged_)
    changed.notify_all();
  for (auto &worker : workerThreads_) {
    if (worker.joinable())
      worker.join();
  }

  unlink(socketPath_.c_str());
}

bool SuiteBridgeControlPlane::Running() const
{
  return running_.load();
}

bool SuiteBridgeControlPlane::PublishHbbtvPresentationChanged(
    const std::string &sessionId,
    std::uint64_t frameRevision)
{
  if (!running_.load() ||
      !safeHbbtvSessionId(sessionId) ||
      frameRevision == 0)
    return false;

  {
    std::lock_guard<std::mutex> guard(presentationEventMutex_);
    if (sessionId == latestPresentationSessionId_ &&
        frameRevision <= latestPresentationFrameRevision_)
      return false;

    latestPresentationSessionId_ = sessionId;
    latestPresentationFrameRevision_ = frameRevision;
    presentationEventDirty_ = true;
  }

  presentationEventChanged_.notify_one();
  return true;
}

bool SuiteBridgeControlPlane::TryPublishStatusChanged()
{
  if (!running_.load())
    return false;
  {
    std::unique_lock<std::mutex> guard(presentationEventMutex_, std::try_to_lock);
    if (!guard.owns_lock())
      return false;
    statusEventDirty_ = true;
  }
  presentationEventChanged_.notify_one();
  return true;
}

bool SuiteBridgeControlPlane::TryPublishMusicChanged(bool catalogMayHaveChanged)
{
  if (!running_.load())
    return false;
  {
    std::unique_lock<std::mutex> guard(presentationEventMutex_, std::try_to_lock);
    if (!guard.owns_lock())
      return false;
    musicEventDirty_ = true;
    musicEventCatalogDirty_ = musicEventCatalogDirty_ || catalogMayHaveChanged;
  }
  presentationEventChanged_.notify_one();
  return true;
}

SuiteBridgeControlPlane::Metrics
SuiteBridgeControlPlane::SnapshotMetrics() const
{
  Metrics metrics;
  for (std::size_t i = 0; i < OperationCount; ++i) {
    metrics.admittedByOperation[i] = admittedByOperation_[i].load();
    metrics.executedByOperation[i] = executedByOperation_[i].load();
  }
  for (std::size_t i = 0; i < ServiceClassCount; ++i) {
    metrics.queueHighWaterByClass[i] =
        queueHighWaterByClass_[i].load();
    metrics.queueWaitNanosecondsByClass[i] =
        queueWaitNanosecondsByClass_[i].load();
    metrics.executionNanosecondsByClass[i] =
        executionNanosecondsByClass_[i].load();
    metrics.activeWorkersByClass[i] =
        activeWorkersByClass_[i].load();
  }
  metrics.rejected = rejected_.load();
  metrics.overloaded = overloaded_.load();
  metrics.deadlineExpiredBeforeExecution =
      deadlineExpiredBeforeExecution_.load();
  metrics.protocolMismatch = protocolMismatch_.load();
  metrics.peerRejected = peerRejected_.load();
  {
    std::lock_guard<std::mutex> guard(queueMutex_);
    for (std::size_t i = 0; i < ServiceClassCount; ++i)
      metrics.queueDepthByClass[i] = queues_[i].size();
  }
  metrics.running = running_.load();
  return metrics;
}

bool SuiteBridgeControlPlane::validatePeer(int fd)
{
#ifdef SO_PEERCRED
  ucred credentials{};
  socklen_t size = sizeof(credentials);
  if (getsockopt(
          fd,
          SOL_SOCKET,
          SO_PEERCRED,
          &credentials,
          &size) != 0)
    return false;
  return credentials.uid == geteuid() || credentials.uid == 0;
#else
  (void)fd;
  return false;
#endif
}

bool SuiteBridgeControlPlane::receiveRequest(
    int fd,
    Request &request,
    std::string &reason)
{
  pollfd descriptor{};
  descriptor.fd = fd;
  descriptor.events = POLLIN;
  int ready = 0;
  do {
    ready = poll(&descriptor, 1, 100);
  } while (ready < 0 && errno == EINTR);

  if (ready <= 0 || (descriptor.revents & POLLIN) == 0) {
    reason = "request_read_timeout";
    return false;
  }

  std::vector<std::uint8_t> frame(MaximumRequestFrameBytes + 1);
  const ssize_t received = recv(
      fd,
      frame.data(),
      frame.size(),
      MSG_TRUNC);
  if (received <= 0 ||
      static_cast<std::size_t>(received) > MaximumRequestFrameBytes) {
    reason = "request_frame_size";
    return false;
  }

  frame.resize(static_cast<std::size_t>(received));
  return decodeRequest(frame, request, reason);
}

void SuiteBridgeControlPlane::sendResult(
    int fd,
    const Request &request,
    Result result,
    int replyCode,
    const std::string &payload,
    const char *reason)
{
  Response response;
  response.result = result;
  response.requestId =
      request.requestId == 0 ? 1 : request.requestId;
  response.replyCode = replyCode;
  response.payload = payload.size() <= MaximumResponsePayloadBytes
      ? payload
      : "response_payload_too_large";

  std::vector<std::uint8_t> frame;
  if (encodeResponse(response, frame)) {
    pollfd descriptor{};
    descriptor.fd = fd;
    descriptor.events = POLLOUT;
    int ready = 0;
    do {
      ready = poll(&descriptor, 1, 100);
    } while (ready < 0 && errno == EINTR);

    if (ready > 0 &&
        (descriptor.revents & POLLOUT) != 0) {
      (void)send(
          fd,
          frame.data(),
          frame.size(),
          MSG_NOSIGNAL);
    }
  }

  log(request.operation, request.requestId, reason);
}

void SuiteBridgeControlPlane::log(
    Operation operation,
    std::uint64_t requestId,
    const char *reason) const
{
  if (!logger_)
    return;

  std::ostringstream message;
  message << "suitebridge: control-plane operation="
          << operationName(operation)
          << " class="
          << static_cast<unsigned>(
              serviceClass(operation))
          << " request-id=" << requestId
          << " reason="
          << (reason ? reason : "unknown");
  logger_(message.str());
}

void SuiteBridgeControlPlane::DispatchMusicEdit(const SuiteBridgeMusicEdit::Caller &call)
{
  if (!Running()) return;
  musicEdit_.Dispatch([&](const char *id, void *data) {
    ++executedByOperation_[operationIndex(Operation::MusicCatalogEdit)];
    return call(id, data);
  });
}

void SuiteBridgeControlPlane::finishMusicEdit(bool stopping)
{
  auto job=musicEdit_.Take(stopping);
  if (!job) return;
  const auto result=job->result;
  if (result!=Result::Success) ++rejected_;
  if (result==Result::DeadlineExpired && job->phase==SuiteBridgeMusicEdit::Job::Queued)
    ++deadlineExpiredBeforeExecution_;
  const bool native=result==Result::Success || result==Result::NativeRejected;
  sendResult(job->fd,job->request,result,
      result==Result::Success?900:result==Result::NativeRejected?451:0,
      native?std::to_string(job->native.status):std::string(),"music_edit_completion");
  close(job->fd);
}

void SuiteBridgeControlPlane::DispatchMusicScan(const SuiteBridgeMusicScan::Caller &call)
{
  if (!Running()) return;
  musicScan_.Dispatch([&](const char *id, void *data) {
    ++executedByOperation_[operationIndex(Operation::MusicCatalogScan)];
    return call(id, data);
  });
}

void SuiteBridgeControlPlane::finishMusicScan(bool stopping)
{
  auto job=musicScan_.Take(stopping);
  if (!job) return;
  const auto result=job->result;
  if (result!=Result::Success) ++rejected_;
  if (result==Result::DeadlineExpired && job->phase==SuiteBridgeMusicScan::Job::Queued)
    ++deadlineExpiredBeforeExecution_;
  const bool native=result==Result::Success || result==Result::NativeRejected;
  sendResult(job->fd,job->request,result,
      result==Result::Success?900:result==Result::NativeRejected?451:0,
      native?std::to_string(job->native.status):std::string(),"music_scan_completion");
  close(job->fd);
}

bool SuiteBridgeControlPlane::AcceptMusicEditResult(const MP3CatalogEditResultV1 &result)
{
  return musicEdit_.OnResult(result);
}

void SuiteBridgeControlPlane::DispatchMusicArtwork(const SuiteBridgeMusicArtwork::Caller &call)
{
  if (!Running()) return;
  musicArtwork_.Dispatch([&](const char *id, void *data) {
    ++executedByOperation_[operationIndex(Operation::MusicCatalogArtwork)];
    return call(id, data);
  });
}

bool SuiteBridgeControlPlane::AcceptMusicArtworkResult(const MP3CatalogArtworkResultV1 &result)
{
  return musicArtwork_.OnResult(result);
}

void SuiteBridgeControlPlane::finishMusicArtwork(bool stopping)
{
  // At most one transfer and one pending native request; no retained cache.
  if (musicArtworkTransfer_ &&
      (stopping || monotonicNowNanoseconds()>=musicArtworkTransfer_->request.deadlineNanoseconds)) {
    close(musicArtworkTransfer_->fd);
    ++rejected_;
    musicArtworkTransfer_.reset();
  }
  if (musicArtworkTransfer_) return;
  auto job=musicArtwork_.Take(stopping);
  if (!job) return;
  SuiteBridgeMusicArtwork::CancelReadOnly(*job,directMusicCatalogCaller_);
  if (job->result==Result::Success || job->result==Result::NativeRejected) {
    musicArtworkTransfer_=std::move(job);
    return;
  }
  ++rejected_;
  if (job->result==Result::DeadlineExpired &&
      job->phase==SuiteBridgeMusicArtwork::Job::Queued)
    ++deadlineExpiredBeforeExecution_;
  sendResult(job->fd,job->request,job->result,0,{},"music_artwork_unavailable");
  close(job->fd);
}

void SuiteBridgeControlPlane::sendMusicArtworkChunk(short events)
{
  if (!musicArtworkTransfer_) return;
  auto &job=*musicArtworkTransfer_;
  auto finish=[&](bool ok) {
    if (!ok || job.result!=Result::Success) ++rejected_;
    const auto now=monotonicNowNanoseconds();
    auto ms=[](uint64_t a,uint64_t b){return a&&b>=a?(b-a)/1000000ULL:0ULL;};
    std::ostringstream timing;
    timing<<(ok?"music_artwork_complete":"music_artwork_transfer_failed")
          <<" total-ms="<<ms(job.admittedNs,now)
          <<" submit-ms="<<ms(job.admittedNs,job.submittedNs)
          <<" native-ms="<<ms(job.submittedNs,job.readyNs)
          <<" transfer-ms="<<ms(job.readyNs,now)
          <<" bytes="<<job.outcome.png.size();
    log(job.request.operation,job.request.requestId,timing.str().c_str());
    close(job.fd); musicArtworkTransfer_.reset();
  };
  if ((events & (POLLERR|POLLHUP|POLLNVAL)) ||
      monotonicNowNanoseconds()>=job.request.deadlineNanoseconds) {
    finish(false); return;
  }
  if (!(events & POLLOUT)) return;
  Response response;
  response.result=job.result; response.requestId=job.request.requestId;
  response.replyCode=job.result==Result::Success?900:451;
  std::vector<std::uint8_t> frame;
  if (!vdrsuite::agent::music::encodeArtworkChunk(job.outcome,job.offset,response.payload) ||
      !encodeResponse(response,frame)) { finish(false); return; }
  const auto sent=send(job.fd,frame.data(),frame.size(),MSG_NOSIGNAL|MSG_DONTWAIT);
  if (sent<0 && (errno==EAGAIN || errno==EWOULDBLOCK || errno==EINTR)) return;
  if (sent!=static_cast<ssize_t>(frame.size())) { finish(false); return; }
  job.offset+=response.payload.size()-vdrsuite::agent::music::ArtworkHeaderBytes;
  if (job.offset==job.outcome.png.size()) finish(true);
}

void SuiteBridgeControlPlane::DispatchMusicPlay(const SuiteBridgeMusicPlay::Caller &call)
{
  if (!Running()) return;
  musicPlay_.Dispatch([&](const char *id, void *data) {
    ++executedByOperation_[operationIndex(Operation::MusicCatalogPlay)];
    return call(id, data);
  });
}

bool SuiteBridgeControlPlane::AcceptMusicPlayResult(const MP3CatalogPlayResultV1 &result)
{
  return musicPlay_.OnResult(result);
}

void SuiteBridgeControlPlane::finishMusicPlay(bool stopping)
{
  auto job = musicPlay_.Take(stopping);
  if (!job) return;
  auto result = job->result;
  std::string payload;
  if ((result == Result::Success || result == Result::NativeRejected) &&
      !vdrsuite::agent::music::encodePlayResult(job->outcome,payload)) {
    result = Result::InternalFailure;
    payload.clear();
  }
  if (result != Result::Success) ++rejected_;
  if (result == Result::DeadlineExpired &&
      job->phase == SuiteBridgeMusicPlay::Job::Queued)
    ++deadlineExpiredBeforeExecution_;
  sendResult(job->fd, job->request, result,
      result == Result::Success ? 900 : result == Result::NativeRejected ? 451 : 0,
      payload,"music_play_completion");
  close(job->fd);
}

void SuiteBridgeControlPlane::DispatchWeatherConfig(const SuiteBridgeWeatherConfig::Caller &call)
{
  if (!Running()) return;
  weatherConfig_.Dispatch([&](const char *id, void *data) {
    ++executedByOperation_[operationIndex(Operation::WeatherConfigUpdate)];
    return call(id, data);
  });
}

void SuiteBridgeControlPlane::finishWeatherConfig(bool stopping)
{
  auto job = weatherConfig_.Take(stopping);
  if (!job) return;
  const auto result = job->result;
  if (result != Result::Success) ++rejected_;
  if (result == Result::DeadlineExpired && job->phase == SuiteBridgeWeatherConfig::Job::Queued)
    ++deadlineExpiredBeforeExecution_;
  const bool native = result == Result::Success || result == Result::NativeRejected;
  sendResult(job->fd, job->request, result,
      result == Result::Success ? 900 : result == Result::NativeRejected ? 451 : 0,
      native ? SuiteBridgeWeatherConfig::Reply(*job) : std::string(),
      "weather_config_completion");
  close(job->fd);
}

void SuiteBridgeControlPlane::DispatchMusicControl(const SuiteBridgeMusicControl::Caller &call)
{
  if (!Running()) return;
  musicControl_.Dispatch([&](const char *id, void *data) {
    ++executedByOperation_[operationIndex(Operation::MusicPlaybackControl)];
    return call(id, data);
  });
}

void SuiteBridgeControlPlane::finishMusicControl(bool stopping)
{
  auto job = musicControl_.Take(stopping);
  if (!job) return;
  const auto result = job->result;
  if (result != Result::Success) ++rejected_;
  if (result == Result::DeadlineExpired &&
      job->phase == SuiteBridgeMusicControl::Job::Queued)
    ++deadlineExpiredBeforeExecution_;
  const bool native = result == Result::Success || result == Result::NativeRejected;
  sendResult(job->fd, job->request, result,
      result == Result::Success ? 900 : result == Result::NativeRejected ? 451 : 0,
      native ? std::to_string(job->native.result) : std::string(),
      "music_control_completion");
  close(job->fd);
}

void SuiteBridgeControlPlane::DispatchMusicCatalog(const SuiteBridgeMusicCatalog::Caller &call)
{
  if (!Running()) return;
  musicCatalog_.Dispatch([&](const char *id, void *data) {
    ++executedByOperation_[operationIndex(Operation::MusicCatalogQuery)];
    return call(id, data);
  });
}

bool SuiteBridgeControlPlane::AcceptMusicCatalogResult(const MP3CatalogResultV1 &result)
{
  return musicCatalog_.OnResult(result);
}

void SuiteBridgeControlPlane::finishMusicCatalog(bool stopping)
{
  auto job = musicCatalog_.Take(stopping);
  if (!job) return;
  SuiteBridgeMusicCatalog::CancelReadOnly(*job,directMusicCatalogCaller_);
  auto result = job->result;
  std::string payload;
  if ((result == Result::Success || result == Result::NativeRejected) &&
      !SuiteBridgeMusicCatalog::Encode(*job, payload)) {
    result = Result::InternalFailure;
    payload.clear();
  }
  if (result != Result::Success) ++rejected_;
  if (result == Result::DeadlineExpired &&
      (job->phase == SuiteBridgeMusicCatalog::Job::Queued || job->phase == SuiteBridgeMusicCatalog::Job::DirectQueued))
    ++deadlineExpiredBeforeExecution_;
  sendResult(job->fd, job->request, result,
      result == Result::Success ? 900 : result == Result::NativeRejected ? 451 : 0,
      payload, result == Result::Success ? "music_catalog_success" :
          result == Result::DeadlineExpired ? "music_catalog_deadline" :
          result == Result::NativeRejected ? "music_catalog_native_rejected" : "music_catalog_failed");
  close(job->fd);
}

void SuiteBridgeControlPlane::acceptLoop()
{
  while (!stopRequested_.load()) {
    // Reuse existing socket readiness loop; no additional poller or
    // shared service-lane wait for the asynchronous native query.
    finishMusicControl();
    finishWeatherConfig();
    finishMusicEdit();
    finishMusicScan();
    finishMusicPlay();
    musicCatalog_.DispatchReadOnly([this](const char *id, void *data) {
      if(!directMusicCatalogCaller_) return false;
      const bool available=directMusicCatalogCaller_(id,data);
      if(available && (std::strcmp(id,"MP3-CatalogReadSubmit-v1")==0 ||
                       std::strcmp(id,"MP3-CatalogSourceReadSubmit-v1")==0 ||
                       std::strcmp(id,"MP3-CatalogHistoryReadSubmit-v1")==0))
        ++executedByOperation_[operationIndex(Operation::MusicCatalogQuery)];
      return available;
    });
    finishMusicCatalog();
    musicArtwork_.DispatchReadOnly([this](const char *id,void *data) {
      if(!directMusicCatalogCaller_) return false;
      const bool available=directMusicCatalogCaller_(id,data);
      if(available && std::strcmp(id,"MP3-CatalogArtworkReadSubmit-v1")==0)
        ++executedByOperation_[operationIndex(Operation::MusicCatalogArtwork)];
      return available;
    });
    finishMusicArtwork();
    pollfd descriptors[2]={{listenFd_,POLLIN,0},
        {musicArtworkTransfer_?musicArtworkTransfer_->fd:-1,POLLOUT,0}};
    // Use the existing readiness loop, with no idle 100ms delay while
    // a direct native acquisition is outstanding. Idle cadence unchanged.
    const int waitMs=(musicCatalog_.DirectPending()||musicArtwork_.DirectPending())?10:100;
    int ready = 0;
    do {
      ready = poll(descriptors, 2, waitMs);
    } while (ready < 0 && errno == EINTR);

    // Nonblocking one-frame progress; a slow cover receiver cannot monopolize
    // the accept thread or the existing provider/control workers.
    if (ready>0 && descriptors[1].revents)
      sendMusicArtworkChunk(descriptors[1].revents);
    if (ready <= 0 || (descriptors[0].revents & POLLIN) == 0)
      continue;

    const int client = accept(listenFd_, nullptr, nullptr);
    if (client < 0)
      continue;
    if (!configure(client)) {
      close(client);
      continue;
    }

    Request request;
    if (!validatePeer(client)) {
      ++peerRejected_;
      ++rejected_;
      request.requestId = 1;
      sendResult(
          client,
          request,
          Result::PeerRejected,
          0,
          {},
          "peer_rejected");
      close(client);
      continue;
    }

    std::string reason;
    if (!receiveRequest(client, request, reason)) {
      ++protocolMismatch_;
      ++rejected_;
      if (request.requestId == 0)
        request.requestId = 1;
      sendResult(
          client,
          request,
          Result::ProtocolMismatch,
          0,
          {},
          "protocol_mismatch");
      close(client);
      continue;
    }

    const std::uint64_t now = monotonicNowNanoseconds();
    if (now == 0 || now >= request.deadlineNanoseconds) {
      ++deadlineExpiredBeforeExecution_;
      ++rejected_;
      sendResult(
          client,
          request,
          Result::DeadlineExpired,
          0,
          {},
          "deadline_expired_at_admission");
      close(client);
      continue;
    }

    if (request.operation == Operation::MusicCatalogEdit) {
      const auto admitted=musicEdit_.Admit(client,request);
      if (admitted==SuiteBridgeMusicEdit::Admission::Accepted) {
        ++admittedByOperation_[operationIndex(request.operation)];
      } else {
        const bool busy=admitted==SuiteBridgeMusicEdit::Admission::Busy;
        ++rejected_;
        if (busy) ++overloaded_;
        sendResult(client,request,busy?Result::Overloaded:Result::NativeRejected,
            busy?0:501,{},busy?"music_edit_busy":"music_edit_invalid");
        close(client);
      }
      continue;
    }

    if (request.operation == Operation::MusicCatalogScan) {
      const auto admitted=musicScan_.Admit(client,request);
      if (admitted==SuiteBridgeMusicScan::Admission::Accepted) {
        ++admittedByOperation_[operationIndex(request.operation)];
      } else {
        const bool busy=admitted==SuiteBridgeMusicScan::Admission::Busy;
        ++rejected_;
        if (busy) ++overloaded_;
        sendResult(client,request,busy?Result::Overloaded:Result::NativeRejected,
            busy?0:501,{},busy?"music_scan_busy":"music_scan_invalid");
        close(client);
      }
      continue;
    }

    if (request.operation == Operation::MusicCatalogArtwork) {
      const auto admitted=musicArtwork_.Admit(client,request,static_cast<bool>(directMusicCatalogCaller_));
      if (admitted==SuiteBridgeMusicArtwork::Admission::Accepted) {
        ++admittedByOperation_[operationIndex(request.operation)];
      } else {
        const bool busy=admitted==SuiteBridgeMusicArtwork::Admission::Busy;
        ++rejected_;
        if (busy) ++overloaded_;
        sendResult(client,request,busy?Result::Overloaded:Result::NativeRejected,
            busy?0:501,{},busy?"music_artwork_busy":"music_artwork_invalid");
        close(client);
      }
      continue;
    }

    if (request.operation == Operation::MusicCatalogPlay) {
      const auto admitted = musicPlay_.Admit(client,request);
      if (admitted == SuiteBridgeMusicPlay::Admission::Accepted) {
        ++admittedByOperation_[operationIndex(request.operation)];
      } else {
        const bool busy = admitted == SuiteBridgeMusicPlay::Admission::Busy;
        ++rejected_;
        if (busy) ++overloaded_;
        sendResult(client, request, busy ? Result::Overloaded : Result::NativeRejected,
            busy ? 0 : 501, {}, busy ? "music_play_busy" : "music_play_invalid");
        close(client);
      }
      continue;
    }

    if (request.operation == Operation::WeatherConfigUpdate) {
      const auto admitted = weatherConfig_.Admit(client,request);
      if (admitted == SuiteBridgeWeatherConfig::Admission::Accepted) {
        ++admittedByOperation_[operationIndex(request.operation)];
      } else {
        const bool busy = admitted == SuiteBridgeWeatherConfig::Admission::Busy;
        ++rejected_;
        if (busy) ++overloaded_;
        sendResult(client,request,busy?Result::Overloaded:Result::NativeRejected,
            busy?0:501,{},busy?"weather_config_busy":"weather_config_invalid");
        close(client);
      }
      continue;
    }

    if (request.operation == Operation::MusicPlaybackControl) {
      const auto admitted = musicControl_.Admit(client, request);
      if (admitted == SuiteBridgeMusicControl::Admission::Accepted) {
        ++admittedByOperation_[operationIndex(request.operation)];
      } else {
        const bool busy = admitted == SuiteBridgeMusicControl::Admission::Busy;
        ++rejected_;
        if (busy) ++overloaded_;
        sendResult(client, request, busy ? Result::Overloaded : Result::NativeRejected,
            busy ? 0 : 501, {}, busy ? "music_control_busy" : "music_control_invalid");
        close(client);
      }
      continue;
    }

    if (request.operation == Operation::MusicCatalogQuery) {
      const auto admitted = musicCatalog_.Admit(client, request, static_cast<bool>(directMusicCatalogCaller_));
      if (admitted == SuiteBridgeMusicCatalog::Admission::Accepted) {
        ++admittedByOperation_[operationIndex(request.operation)];
      } else {
        const bool busy = admitted == SuiteBridgeMusicCatalog::Admission::Busy;
        ++rejected_;
        if (busy) ++overloaded_;
        sendResult(client, request, busy ? Result::Overloaded : Result::NativeRejected,
            busy ? 0 : 501, {}, busy ? "music_catalog_busy" : "music_catalog_invalid");
        close(client);
      }
      continue;
    }

    if (request.operation == Operation::HbbtvPresentationSubscribe ||
        request.operation == Operation::StatusSubscribe ||
        request.operation == Operation::MusicSubscribe) {
      if(request.operation == Operation::MusicSubscribe && !request.payload.empty() &&
         request.payload != MusicDetailedSubscription) {
        sendResult(client,request,Result::NativeRejected,501,{},"music_subscription_invalid");
        close(client);
        continue;
      }
      ++admittedByOperation_[operationIndex(request.operation)];
      {
        std::lock_guard<std::mutex> guard(presentationEventMutex_);
        presentationEventSubscribers_.push_back(
            PresentationEventSubscriber{client, request.requestId, request.operation,
                request.operation==Operation::MusicSubscribe&&request.payload==MusicDetailedSubscription});
        const std::string payload =
            request.operation == Operation::StatusSubscribe
                ? std::string(StatusChangedHint)
                : request.operation == Operation::MusicSubscribe
                ? std::string(MusicChangedHint)
                : latestPresentationSessionId_.empty() ||
                    latestPresentationFrameRevision_ == 0
                ? std::string()
                : latestPresentationSessionId_ + "\n" +
                    std::to_string(latestPresentationFrameRevision_);
        // The subscription is executed once registered. Publish its metric
        // before acknowledging, just as the ordinary worker does, so a client
        // receiving success cannot observe a missing execution.
        ++executedByOperation_[operationIndex(request.operation)];
        // Register and acknowledge under the same lock so a new frame cannot
        // be published between the initial state and the live subscription.
        sendResult(
            client,
            request,
            Result::Success,
            900,
            payload,
            request.operation == Operation::StatusSubscribe
                ? "status_subscribed"
                : request.operation == Operation::MusicSubscribe
                ? "music_subscribed" : "hbbtv_presentation_subscribed");
      }
      continue;
    }

    const ServiceClass service =
        serviceClass(request.operation);
    const std::size_t lane = classIndex(service);

    bool admitted = false;
    std::size_t depth = 0;
    {
      std::lock_guard<std::mutex> guard(queueMutex_);
      if (!stopRequested_.load() &&
          queues_[lane].size() < queueCapacity_[lane]) {
        queues_[lane].push_back(
            Pending{client, request, now});
        admitted = true;
        depth = queues_[lane].size();
      }
    }

    if (!admitted) {
      ++overloaded_;
      ++rejected_;
      sendResult(
          client,
          request,
          Result::Overloaded,
          0,
          {},
          "queue_full");
      close(client);
      continue;
    }

    ++admittedByOperation_[operationIndex(request.operation)];

    auto high = queueHighWaterByClass_[lane].load();
    while (depth > high &&
           !queueHighWaterByClass_[lane].compare_exchange_weak(
               high,
               depth)) {
    }

    queueChanged_[lane].notify_one();
  }
  finishMusicControl(true);
  finishWeatherConfig(true);
  finishMusicEdit(true);
  finishMusicScan(true);
  finishMusicPlay(true);
  finishMusicCatalog(true);
  finishMusicArtwork(true);
}

void SuiteBridgeControlPlane::presentationEventLoop()
{
  while (true) {
    std::vector<PresentationEventSubscriber> subscribers;
    std::string payload;
    bool musicCatalogDirty=false;
    {
      std::unique_lock<std::mutex> lock(presentationEventMutex_);
      presentationEventChanged_.wait(lock, [this] {
        return stopRequested_.load() || presentationEventDirty_ || statusEventDirty_ || musicEventDirty_;
      });

      if (stopRequested_.load())
        break;

      if (presentationEventDirty_ && !latestPresentationSessionId_.empty() &&
          latestPresentationFrameRevision_ != 0)
        payload = latestPresentationSessionId_ + "\n" +
            std::to_string(latestPresentationFrameRevision_);
      for (const auto &subscriber : presentationEventSubscribers_) {
        if (subscriber.operation == Operation::StatusSubscribe
                ? statusEventDirty_
                : subscriber.operation == Operation::MusicSubscribe
                ? musicEventDirty_ : !payload.empty())
          subscribers.push_back(subscriber);
      }
      presentationEventDirty_ = false;
      statusEventDirty_ = false;
      musicCatalogDirty=musicEventCatalogDirty_;
      musicEventDirty_ = false;
      musicEventCatalogDirty_ = false;
    }

    if (subscribers.empty())
      continue;

    std::vector<int> failedDescriptors;
    for (const auto &subscriber : subscribers) {
      Response response;
      response.result = Result::Success;
      response.requestId = subscriber.requestId;
      response.replyCode = 900;
      response.payload = subscriber.operation == Operation::StatusSubscribe
          ? StatusChangedHint
          : subscriber.operation == Operation::MusicSubscribe
          ? (subscriber.musicDetailed&&!musicCatalogDirty?MusicPlaybackChangedHint:MusicChangedHint) : payload;

      std::vector<std::uint8_t> frame;
      if (!encodeResponse(response, frame)) {
        failedDescriptors.push_back(subscriber.fd);
        continue;
      }

      const ssize_t sent = send(
          subscriber.fd,
          frame.data(),
          frame.size(),
          MSG_NOSIGNAL | MSG_DONTWAIT);
      if (sent != static_cast<ssize_t>(frame.size()))
        failedDescriptors.push_back(subscriber.fd);
    }

    if (!failedDescriptors.empty()) {
      std::lock_guard<std::mutex> guard(presentationEventMutex_);
      for (const int fd : failedDescriptors) {
        const auto subscriber = std::find_if(
            presentationEventSubscribers_.begin(),
            presentationEventSubscribers_.end(),
            [fd](const PresentationEventSubscriber &entry) {
              return entry.fd == fd;
            });
        if (subscriber != presentationEventSubscribers_.end()) {
          close(subscriber->fd);
          presentationEventSubscribers_.erase(subscriber);
        }
      }
    }
  }

  std::lock_guard<std::mutex> guard(presentationEventMutex_);
  for (const auto &subscriber : presentationEventSubscribers_)
    close(subscriber.fd);
  presentationEventSubscribers_.clear();
}

void SuiteBridgeControlPlane::workerLoop(
    ServiceClass serviceClassValue)
{
  const std::size_t lane = classIndex(serviceClassValue);

  while (true) {
    Pending pending;
    {
      std::unique_lock<std::mutex> lock(queueMutex_);
      queueChanged_[lane].wait(lock, [this, lane] {
        return stopRequested_.load() ||
            !queues_[lane].empty();
      });

      // Stop must reject queued (not yet dispatched) work, not start
      // new provider/plugin calls while VDR is shutting down.
      if (stopRequested_.load())
        break;
      if (queues_[lane].empty())
        continue;

      pending = std::move(queues_[lane].front());
      queues_[lane].pop_front();
    }

    const std::uint64_t beforeExecution =
        monotonicNowNanoseconds();
    if (beforeExecution == 0 ||
        beforeExecution >=
            pending.request.deadlineNanoseconds) {
      ++deadlineExpiredBeforeExecution_;
      ++rejected_;
      sendResult(
          pending.fd,
          pending.request,
          Result::DeadlineExpired,
          0,
          {},
          "deadline_expired_before_execution");
      close(pending.fd);
      continue;
    }

    queueWaitNanosecondsByClass_[lane].fetch_add(
        beforeExecution - pending.admittedAtNanoseconds);

    activeWorkersByClass_[lane].fetch_add(1);
    const std::uint64_t started = monotonicNowNanoseconds();
    const SuiteBridgeCommandResult result =
        handler_(
            pending.request.operation,
            pending.request.payload);
    const std::uint64_t finished =
        monotonicNowNanoseconds();
    activeWorkersByClass_[lane].fetch_sub(1);

    if (finished >= started)
      executionNanosecondsByClass_[lane].fetch_add(
          finished - started);

    ++executedByOperation_[
        operationIndex(pending.request.operation)];

    if (!result.handled) {
      ++rejected_;
      sendResult(
          pending.fd,
          pending.request,
          Result::ProviderUnavailable,
          result.replyCode,
          result.payload,
          "provider_unavailable");
    } else {
      const Result disposition =
          (result.replyCode >= 200 &&
           result.replyCode < 300) ||
              result.replyCode == 900
          ? Result::Success
          : result.replyCode == 555
          ? Result::StaleRejected
          : Result::NativeRejected;
      sendResult(
          pending.fd,
          pending.request,
          disposition,
          result.replyCode,
          result.payload,
          disposition == Result::Success
              ? "success"
              : disposition == Result::StaleRejected
              ? "stale_rejected"
              : "native_rejected");
    }

    close(pending.fd);
  }
}

void SuiteBridgeControlPlane::closeQueued(
    Result result,
    const char *reason)
{
  std::array<std::deque<Pending>, ServiceClassCount> pending;
  {
    std::lock_guard<std::mutex> guard(queueMutex_);
    for (std::size_t i = 0; i < ServiceClassCount; ++i)
      pending[i].swap(queues_[i]);
  }

  for (auto &queue : pending) {
    for (auto &entry : queue) {
      ++rejected_;
      sendResult(
          entry.fd,
          entry.request,
          result,
          0,
          {},
          reason);
      close(entry.fd);
    }
  }
}
