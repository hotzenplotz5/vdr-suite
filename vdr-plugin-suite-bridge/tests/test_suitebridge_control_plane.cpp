#include "../suitebridge_control_plane.h"
#include "../suitebridge_music_snapshot.h"
#include "../suitebridge_weather_snapshot.h"
#include "SuiteBridgeNativeReplayEvidence.h"
#include <cstring>

#include <algorithm>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <future>
#include <mutex>
#include <poll.h>
#include <string>
#include <thread>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <vector>

using namespace vdrsuite::agent::control;

namespace
{

Response transact(
    const std::string& path,
    Operation operation,
    std::uint64_t requestId,
    std::uint64_t deadline,
    const std::string& payload = {},
    vdrsuite::agent::music::ArtworkResult *artwork=nullptr)
{
  const int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
  assert(fd >= 0);

  sockaddr_un address{};
  address.sun_family = AF_UNIX;
  std::copy(path.begin(), path.end(), address.sun_path);
  address.sun_path[path.size()] = '\0';
  assert(connect(
      fd,
      reinterpret_cast<const sockaddr*>(&address),
      sizeof(address)) == 0);

  Request request;
  request.operation = operation;
  request.requestId = requestId;
  request.deadlineNanoseconds = deadline;
  request.payload = payload;

  std::vector<std::uint8_t> bytes;
  assert(encodeRequest(request, bytes));
  assert(send(fd, bytes.data(), bytes.size(), 0) ==
      static_cast<ssize_t>(bytes.size()));

  bytes.assign(MaximumResponseFrameBytes + 1, 0);
  const ssize_t received =
      recv(fd, bytes.data(), bytes.size(), MSG_TRUNC);
  assert(received > 0);
  bytes.resize(static_cast<std::size_t>(received));
  Response response;
  std::string reason;
  assert(decodeResponse(bytes, response, reason));
  if (artwork) {
    vdrsuite::agent::music::ArtworkAssembly assembly(artwork->trackId);
    while(true) {
      assert(response.requestId==requestId && assembly.Append(response));
      if(assembly.Done()) break;
      bytes.resize(MaximumResponseFrameBytes+1);
      const auto n=recv(fd,bytes.data(),bytes.size(),MSG_TRUNC);
      assert(n>0 && static_cast<std::size_t>(n)<=MaximumResponseFrameBytes);
      bytes.resize(static_cast<std::size_t>(n));
      assert(decodeResponse(bytes,response,reason));
    }
    *artwork=assembly.Take();
  }
  close(fd);
  return response;
}

int openPresentationSubscription(
    const std::string& path,
    std::uint64_t requestId,
    std::uint64_t deadline,
    Response& initialResponse,
    Operation operation = Operation::HbbtvPresentationSubscribe,
    const std::string &payload={})
{
  const int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
  assert(fd >= 0);
  sockaddr_un address{};
  address.sun_family = AF_UNIX;
  std::copy(path.begin(), path.end(), address.sun_path);
  address.sun_path[path.size()] = '\0';
  assert(connect(fd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0);

  Request request;
  request.operation = operation;
  request.requestId = requestId;
  request.deadlineNanoseconds = deadline;
  request.payload=payload;
  std::vector<std::uint8_t> bytes;
  std::string reason;
  assert(encodeRequest(request, bytes));
  assert(send(fd, bytes.data(), bytes.size(), MSG_NOSIGNAL) == static_cast<ssize_t>(bytes.size()));

  pollfd descriptor{};
  descriptor.fd = fd;
  descriptor.events = POLLIN;
  assert(poll(&descriptor, 1, 1000) == 1);
  bytes.resize(MaximumResponseFrameBytes + 1);
  const ssize_t received = recv(fd, bytes.data(), bytes.size(), MSG_TRUNC);
  assert(received > 0);
  assert(static_cast<std::size_t>(received) <= bytes.size());
  bytes.resize(static_cast<std::size_t>(received));
  assert(decodeResponse(bytes, initialResponse, reason));
  assert(initialResponse.requestId == requestId);
  assert(initialResponse.result == Result::Success);
  assert(initialResponse.replyCode == 900);
  return fd;
}

Response receivePresentationEvent(int fd)
{
  pollfd descriptor{};
  descriptor.fd = fd;
  descriptor.events = POLLIN;
  assert(poll(&descriptor, 1, 1000) == 1);
  std::vector<std::uint8_t> bytes(MaximumResponseFrameBytes + 1);
  const ssize_t received = recv(fd, bytes.data(), bytes.size(), MSG_TRUNC);
  assert(received > 0);
  assert(static_cast<std::size_t>(received) <= bytes.size());
  bytes.resize(static_cast<std::size_t>(received));
  Response response;
  std::string reason;
  assert(decodeResponse(bytes, response, reason));
  assert(response.result == Result::Success);
  assert(response.replyCode == 900);
  return response;
}

}

int main()
{
  MP3EventV1 nativeEvent{};
  nativeEvent.size = sizeof(nativeEvent); nativeEvent.kind = 2;
  nativeEvent.state.size = sizeof(nativeEvent.state); nativeEvent.state.sequence = 42;
  assert(IsSuiteBridgeMusicEvent(nativeEvent));
  nativeEvent.state.size--;
  assert(!IsSuiteBridgeMusicEvent(nativeEvent));
  nativeEvent.state.size++;
  nativeEvent.state.sequence = 0;
  assert(!IsSuiteBridgeMusicEvent(nativeEvent));

  SuiteBridgeMusicChangeClassifier classifier;
  nativeEvent.state.sequence=1;nativeEvent.state.libraryRevision=5;
  assert(classifier.CatalogMayHaveChanged(nativeEvent));
  nativeEvent.state.sequence=2;assert(!classifier.CatalogMayHaveChanged(nativeEvent));
  nativeEvent.state.sequence=4;assert(classifier.CatalogMayHaveChanged(nativeEvent));
  nativeEvent.state.sequence=5;nativeEvent.state.libraryRevision=6;
  assert(classifier.CatalogMayHaveChanged(nativeEvent));
  nativeEvent.state.sequence=6;nativeEvent.kind=5;
  assert(classifier.CatalogMayHaveChanged(nativeEvent));
  nativeEvent.state.sequence=7;nativeEvent.kind=7;
  assert(!classifier.CatalogMayHaveChanged(nativeEvent));
  classifier.Reset();assert(classifier.CatalogMayHaveChanged(nativeEvent));

  // Exercise the same provider adapter as production via a service fixture.
  int providerCalls = 0;
  bool present = true, stateSupported = true, badSize = false;
  auto provider = [&](const char *id, void *data) {
    ++providerCalls;
    if (!present) return false;
    if (std::strcmp(id, "MP3-Capabilities-v1") == 0) {
      auto &caps = *static_cast<MP3CapabilitiesV1 *>(data);
      assert(caps.size == sizeof(caps));
      caps.flags = stateSupported ? 7 : 0;
      if (badSize) --caps.size;
      return true;
    }
    assert(std::strcmp(id, "MP3-PlaybackState-v1") == 0);
    auto &state = *static_cast<MP3PlaybackStateV1 *>(data);
    assert(state.size == sizeof(state));
    state.mode = 2; state.sequence = 42; state.trackId = 9;
    state.positionMs = 1234; state.durationMs = 5678;
    state.selected = 1; state.count = 2;
    std::strcpy(state.title, "Grüße \"Test\"\n");
    state.artist[0] = static_cast<char>(0xff);
    std::strcpy(state.filename, "/private/music.flac");
    return true;
  };
  auto snapshot = ReadSuiteBridgeMusicSnapshot("bad", provider);
  assert(snapshot.replyCode == 501 && providerCalls == 0);
  present = false;
  assert(!ReadSuiteBridgeMusicSnapshot("", provider).handled);
  present = true; badSize = true;
  assert(ReadSuiteBridgeMusicSnapshot("", provider).replyCode == 451);
  badSize = false; stateSupported = false;
  assert(ReadSuiteBridgeMusicSnapshot("", provider).payload ==
         "{\"schema\":1,\"flags\":0,\"playback\":null}");
  stateSupported = true;
  snapshot = ReadSuiteBridgeMusicSnapshot("", provider);
  assert(snapshot.replyCode == 900);
  assert(snapshot.payload.find("\"sequence\":42") != std::string::npos);
  assert(snapshot.payload.find("\"title\":\"Grüße \\\"Test\\\"\\u000a\"") != std::string::npos);
  assert(snapshot.payload.find("\\ufffd") != std::string::npos);
  assert(snapshot.payload.find("/private/") == std::string::npos);
  assert(requestPayloadLimit(Operation::MusicSnapshot) == 0);
  assert(serviceClass(Operation::MusicSnapshot) == ServiceClass::ExternalPluginInteractive);
  const std::string path =
      "/tmp/vdr-suite-control-plane-" +
      std::to_string(getpid()) + ".sock";

  // Exercise the real read adapter and private socket with the optional native provider.
  {
    bool present = true, configSupported = true, changeConfig = false;
    int calls = 0, configReads = 0;
    auto weather = [&](const char *id, void *data) {
      ++calls;
      if (!present) return false;
      if (std::strcmp(id, "Weatherforecast-GetConfig-v1.0") == 0) {
        if (!configSupported) return false;
        auto &c = *static_cast<cServiceWeatherConfigV1 *>(data);
        c.city = changeConfig && ++configReads > 1 ? "Berlin" : "Hamburg";
        c.apiKeyConfigured = true;
        return true;
      }
      assert(std::strcmp(id, "Weatherforecast-GetForecast-v1.0") == 0);
      auto &f = *static_cast<cServiceWeatherForecastV1 *>(data);
      f.hasCurrent = true;
      f.current.temperature = 7.5f;
      f.current.summary = "Wolken \"Test\"";
      f.current.visibility = std::numeric_limits<float>::quiet_NaN();
      f.hourly.resize(17);
      f.daily.resize(5);
      return true;
    };
    assert(ReadSuiteBridgeWeatherSnapshot("bad", weather).replyCode == 501 && calls == 0);
    present = false;
    assert(!ReadSuiteBridgeWeatherSnapshot("", weather).handled);
    present = true;
    configSupported = false;
    auto legacy = ReadSuiteBridgeWeatherSnapshot("", weather);
    assert(legacy.replyCode == 900 && legacy.payload.find("\"config\":null") != std::string::npos);
    configSupported = true;
    changeConfig = true;
    assert(ReadSuiteBridgeWeatherSnapshot("", weather).replyCode == 451);
    changeConfig = false;
    SuiteBridgeControlPlane bridge(path);
    assert(bridge.Start([&](Operation op, const std::string &payload) {
      assert(op == Operation::WeatherSnapshot);
      return ReadSuiteBridgeWeatherSnapshot(payload, weather);
    }));
    assert(requestPayloadLimit(Operation::WeatherSnapshot) == 0);
    assert(serviceClass(Operation::WeatherSnapshot) == ServiceClass::BackgroundProvider);
    const auto response = transact(path, Operation::WeatherSnapshot, 1,
        monotonicNowNanoseconds() + 2000000000ULL);
    assert(response.result == Result::Success);
    assert(response.payload.find("\"city\":\"Hamburg\"") != std::string::npos);
    assert(response.payload.find("\"apiKeyConfigured\":true") != std::string::npos);
    assert(response.payload.find("\"temperature\":7.5") != std::string::npos);
    assert(response.payload.find("\"visibility\":null") != std::string::npos);
    assert(response.payload.find("Wolken \\\"Test\\\"") != std::string::npos);
    assert(response.payload.find("\"apiKey\":") == std::string::npos);
    bridge.Stop();
  }

  // A configuration mutation uses main-thread dispatch and never returns its key.
  {
    using namespace vdrsuite::agent::weather;
    ConfigUpdate update;
    update.setLocation=true; update.city="Hamburg";
    update.latitude=53.5694f; update.longitude=10.0372f;
    update.setInterval=true; update.updateInterval=30;
    update.replaceApiKey=true; update.apiKey="testSecret123";
    std::string payload; assert(encodeUpdate(update,payload));
    ConfigUpdate decoded;
    assert(decodeUpdate(payload,decoded) && decoded.apiKey==update.apiKey &&
           decoded.latitude==update.latitude && decoded.city==update.city);
    auto invalid=update; invalid.apiKey="bad&key"; assert(!encodeUpdate(invalid,payload));
    invalid=update; invalid.replaceApiKey=false;
    assert(encodeUpdate(invalid,payload) && payload.find(update.apiKey)==std::string::npos);
    assert(encodeUpdate(update,payload));
    SuiteBridgeControlPlane bridge(path);
    assert(bridge.Start([](Operation,const std::string&) {
      assert(false); return SuiteBridgeCommandResult{};
    }));
    auto pending=std::async(std::launch::async,[&] {
      return transact(path,Operation::WeatherConfigUpdate,10,
          monotonicNowNanoseconds()+2000000000ULL,payload);
    });
    bool applied=false;
    for(int i=0;i<100 && !applied;++i) {
      bridge.DispatchWeatherConfig([&](const char *id,void *data) {
        assert(std::strcmp(id,"Weatherforecast-SetConfig-v1.0")==0);
        auto &u=*static_cast<cServiceWeatherConfigUpdateV1 *>(data);
        assert(u.apiKey==update.apiKey && u.city==update.city && u.setLocation);
        u.config.city=u.city; u.config.apiKeyConfigured=true; u.config.refreshPending=true;
        u.result=eWeatherConfigResultV1::applied; applied=true; return true;
      });
      if(!applied) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    assert(applied);
    auto response=pending.get();
    assert(response.result==Result::Success && response.replyCode==900);
    assert(response.payload.find("\"apiKeyConfigured\":true")!=std::string::npos);
    assert(response.payload.find(update.apiKey)==std::string::npos);
    assert(bridge.SnapshotMetrics().executedByOperation[35]==1);
    bridge.Stop();
  }

  std::mutex mutex;
  std::condition_variable changed;

  bool firstCriticalStarted = false;
  bool releaseFirstCritical = false;
  int criticalExecutions = 0;

  bool interactiveStarted = false;
  bool releaseInteractive = false;

  bool externalPluginStarted = false;
  bool releaseExternalPlugin = false;

  bool backgroundProviderStarted = false;
  bool releaseBackgroundProvider = false;

  vdrsuite::agent::native_replay::EvidenceStore replayEvidence;
  vdrsuite::agent::native_replay::Observation observation{
      "device-test","default","rec_0123456789abcdef0123456789abcdef",
      "/video/Private Recording/2026.rec","operation-1",123,3600,7,3};
  std::string replayPayload;
  assert(vdrsuite::agent::native_replay::encode(observation,replayPayload));
  vdrsuite::agent::native_replay::ServiceData evidence;
  evidence.payload=replayPayload.data();evidence.payloadBytes=replayPayload.size();
  assert(!replayEvidence.consume(replayPayload));
  assert(replayEvidence.publish(evidence));
  SuiteBridgeControlPlane server(path, 1, 1, 1, 1);
  assert(server.Start(
      [&](Operation operation, const std::string& payload) {
        if (operation == Operation::NativeReplayEvidence) {
          const bool matched=replayEvidence.consume(payload);
          return SuiteBridgeCommandResult{true,matched?900:555,
              matched?"native_replay_evidence_matched":"native_replay_evidence_unmatched"};
        }
        if (operation == Operation::MusicSnapshot)
          return ReadSuiteBridgeMusicSnapshot(payload, provider);
        SuiteBridgeCommandResult result{true, 250, "{}"};

        if (operation == Operation::LiveStatus) {
          std::unique_lock<std::mutex> lock(mutex);
          ++criticalExecutions;
          if (criticalExecutions == 1) {
            firstCriticalStarted = true;
            changed.notify_all();
            changed.wait(lock, [&] { return releaseFirstCritical; });
          }
        }

        if (operation == Operation::OsdSnapshot) {
          std::unique_lock<std::mutex> lock(mutex);
          interactiveStarted = true;
          changed.notify_all();
          changed.wait(lock, [&] { return releaseInteractive; });
          result.replyCode = 900;
        }

        if (operation == Operation::HbbtvPresentation) {
          std::unique_lock<std::mutex> lock(mutex);
          externalPluginStarted = true;
          changed.notify_all();
          changed.wait(lock, [&] { return releaseExternalPlugin; });
        }

        if (operation == Operation::RecordingMetadata) {
          std::unique_lock<std::mutex> lock(mutex);
          backgroundProviderStarted = true;
          changed.notify_all();
          changed.wait(lock, [&] { return releaseBackgroundProvider; });
        }

        return result;
      }));

  auto checkReplay = [&](const std::string& value,std::uint64_t id) {
    return transact(path,Operation::NativeReplayEvidence,id,
        monotonicNowNanoseconds()+1000000000ULL,value);
  };
  auto changedObservation=observation;
  changedObservation.playbackAccountRevision++;
  std::string changedPayload;
  assert(vdrsuite::agent::native_replay::encode(changedObservation,changedPayload));
  assert(checkReplay(changedPayload,1001).result==Result::StaleRejected);
  changedObservation=observation;changedObservation.nativeId+=".other";
  assert(vdrsuite::agent::native_replay::encode(changedObservation,changedPayload));
  assert(checkReplay(changedPayload,1002).result==Result::StaleRejected);
  assert(checkReplay(replayPayload,1003).result==Result::Success);
  assert(checkReplay(replayPayload,1004).result==Result::StaleRejected);
  assert(replayEvidence.publish(evidence));
  replayEvidence.clear();
  assert(checkReplay(replayPayload,1005).result==Result::StaleRejected);
  assert(checkReplay("malformed",1006).result==Result::StaleRejected);
  assert(server.SnapshotMetrics().executedByOperation[33]==6);
  // Expiry is deterministic: the one-shot proof cannot outlive its short
  // in-process dispatch window, even if the request was cancelled.
  using EvidenceStore = vdrsuite::agent::native_replay::EvidenceStore;
  const auto issued = EvidenceStore::Clock::now();
  assert(replayEvidence.publish(evidence, issued));
  assert(!replayEvidence.consume(replayPayload, issued+EvidenceStore::Lifetime));
  assert(!replayEvidence.consume(replayPayload, issued));
  assert(replayEvidence.publish(evidence, issued));
  assert(replayEvidence.consume(replayPayload, issued+EvidenceStore::Lifetime-std::chrono::milliseconds(1)));

  // Finishing replay B before the delayed HTTP write of replay A must
  // not erase A's evidence. Either arrival order is valid, and neither
  // sample may be consumed twice. Expiry is independent for each sample.
  auto secondObservation=observation;
  secondObservation.operationId="operation-2";
  secondObservation.positionSeconds=456;
  std::string secondPayload;
  assert(vdrsuite::agent::native_replay::encode(secondObservation,secondPayload));
  vdrsuite::agent::native_replay::ServiceData secondEvidence;
  secondEvidence.payload=secondPayload.data();
  secondEvidence.payloadBytes=secondPayload.size();
  for(bool reverse : {false,true}) {
    assert(replayEvidence.publish(evidence));
    assert(replayEvidence.publish(secondEvidence));
    assert(checkReplay(reverse?secondPayload:replayPayload,1010).result==Result::Success);
    assert(checkReplay(reverse?replayPayload:secondPayload,1011).result==Result::Success);
    assert(checkReplay(replayPayload,1012).result==Result::StaleRejected);
    assert(checkReplay(secondPayload,1013).result==Result::StaleRejected);
  }
  assert(replayEvidence.publish(evidence,issued));
  assert(replayEvidence.publish(secondEvidence,issued+std::chrono::seconds(1)));
  assert(!replayEvidence.consume(replayPayload,issued+EvidenceStore::Lifetime));
  assert(replayEvidence.consume(secondPayload,issued+EvidenceStore::Lifetime));
  assert(replayEvidence.publish(evidence,issued));
  assert(replayEvidence.publish(evidence,issued));
  assert(replayEvidence.consume(replayPayload,issued));
  assert(!replayEvidence.consume(replayPayload,issued));
  assert(replayEvidence.publish(evidence,issued));
  assert(replayEvidence.publish(secondEvidence,issued));
  replayEvidence.clear();
  assert(!replayEvidence.consume(replayPayload,issued));
  assert(!replayEvidence.consume(secondPayload,issued));

  const auto expired = transact(
      path,
      Operation::LiveCapability,
      1,
      monotonicNowNanoseconds() - 1);
  assert(expired.result == Result::DeadlineExpired);

  const auto longDeadline =
      monotonicNowNanoseconds() + 2ULL * 1000ULL * 1000ULL * 1000ULL;

  auto firstCritical = std::async(std::launch::async, [&] {
    return transact(
        path,
        Operation::LiveStatus,
        2,
        longDeadline,
        "lease\nepoch");
  });

  {
    std::unique_lock<std::mutex> lock(mutex);
    assert(changed.wait_for(
        lock,
        std::chrono::seconds(1),
        [&] { return firstCriticalStarted; }));
  }

  const auto shortDeadline =
      monotonicNowNanoseconds() + 60ULL * 1000ULL * 1000ULL;

  auto queuedCritical = std::async(std::launch::async, [&] {
    return transact(
        path,
        Operation::LiveStatus,
        3,
        shortDeadline,
        "lease\nepoch");
  });

  std::this_thread::sleep_for(std::chrono::milliseconds(20));

  const auto overloaded = transact(
      path,
      Operation::LiveStatus,
      4,
      longDeadline,
      "lease\nepoch");
  assert(overloaded.result == Result::Overloaded);

  std::this_thread::sleep_for(std::chrono::milliseconds(80));
  {
    std::lock_guard<std::mutex> lock(mutex);
    releaseFirstCritical = true;
  }
  changed.notify_all();

  assert(firstCritical.get().result == Result::Success);
  assert(queuedCritical.get().result == Result::DeadlineExpired);
  assert(criticalExecutions == 1);

  auto blockedInteractive = std::async(std::launch::async, [&] {
    return transact(
        path,
        Operation::OsdSnapshot,
        5,
        longDeadline);
  });

  {
    std::unique_lock<std::mutex> lock(mutex);
    assert(changed.wait_for(
        lock,
        std::chrono::seconds(1),
        [&] { return interactiveStarted; }));
  }

  const auto criticalStarted = std::chrono::steady_clock::now();
  const auto criticalWhileInteractiveBlocked = transact(
      path,
      Operation::LiveCapability,
      6,
      longDeadline);
  const auto criticalElapsed =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now() - criticalStarted);

  assert(criticalWhileInteractiveBlocked.result == Result::Success);
  assert(criticalElapsed < std::chrono::milliseconds(150));

  {
    std::lock_guard<std::mutex> lock(mutex);
    releaseInteractive = true;
  }
  changed.notify_all();

  assert(blockedInteractive.get().result == Result::Success);

  auto blockedExternalPlugin = std::async(std::launch::async, [&] {
    return transact(
        path,
        Operation::HbbtvPresentation,
        7,
        longDeadline,
        "META 1 session-a");
  });

  {
    std::unique_lock<std::mutex> lock(mutex);
    assert(changed.wait_for(
        lock,
        std::chrono::seconds(1),
        [&] { return externalPluginStarted; }));
  }

  const auto osdStarted = std::chrono::steady_clock::now();
  const auto osdWhileHbbtvBlocked = transact(
      path,
      Operation::OsdSnapshot,
      8,
      longDeadline);
  const auto osdElapsed =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now() - osdStarted);

  assert(osdWhileHbbtvBlocked.result == Result::Success);
  assert(osdElapsed < std::chrono::milliseconds(150));

  const auto liveStarted = std::chrono::steady_clock::now();
  const auto liveWhileHbbtvBlocked = transact(
      path,
      Operation::LiveCapability,
      9,
      longDeadline);
  const auto liveElapsed =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now() - liveStarted);

  assert(liveWhileHbbtvBlocked.result == Result::Success);
  assert(liveElapsed < std::chrono::milliseconds(150));

  {
    std::lock_guard<std::mutex> lock(mutex);
    releaseExternalPlugin = true;
  }
  changed.notify_all();
  assert(blockedExternalPlugin.get().result == Result::Success);

  auto blockedBackgroundProvider = std::async(std::launch::async, [&] {
    return transact(
        path,
        Operation::RecordingMetadata,
        10,
        longDeadline,
        "recording-key");
  });

  {
    std::unique_lock<std::mutex> lock(mutex);
    assert(changed.wait_for(
        lock,
        std::chrono::seconds(1),
        [&] { return backgroundProviderStarted; }));
  }

  assert(serviceClass(Operation::EpgTypeSnapshot) ==
      ServiceClass::BackgroundProvider);
  auto queuedEpgTypeSnapshot = std::async(std::launch::async, [&] {
    return transact(
        path,
        Operation::EpgTypeSnapshot,
        13,
        longDeadline,
        "100 200 0 64");
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  assert(queuedEpgTypeSnapshot.wait_for(std::chrono::milliseconds(20)) ==
      std::future_status::timeout);

  const auto liveProviderStarted = std::chrono::steady_clock::now();
  const auto liveWhileProviderBlocked = transact(
      path,
      Operation::LiveCapability,
      11,
      longDeadline);
  const auto liveProviderElapsed =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now() - liveProviderStarted);
  assert(liveWhileProviderBlocked.result == Result::Success);
  assert(liveProviderElapsed < std::chrono::milliseconds(150));

  const auto osdProviderStarted = std::chrono::steady_clock::now();
  const auto osdWhileProviderBlocked = transact(
      path,
      Operation::OsdSnapshot,
      12,
      longDeadline);
  const auto osdProviderElapsed =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now() - osdProviderStarted);
  assert(osdWhileProviderBlocked.result == Result::Success);
  assert(osdProviderElapsed < std::chrono::milliseconds(150));

  {
    std::lock_guard<std::mutex> lock(mutex);
    releaseBackgroundProvider = true;
  }
  changed.notify_all();
  assert(blockedBackgroundProvider.get().result == Result::Success);
  assert(queuedEpgTypeSnapshot.get().result == Result::Success);

  assert(serviceClass(Operation::HbbtvPresentationSubscribe) ==
      ServiceClass::ExternalPluginInteractive);
  Response initialPresentationEvent;
  const int presentationEventsFd = openPresentationSubscription(
      path, 14, longDeadline, initialPresentationEvent);
  assert(initialPresentationEvent.payload.empty());
  assert(server.SnapshotMetrics().executedByOperation[23] == 1);

  assert(server.PublishHbbtvPresentationChanged("session-a", 1));
  auto presentationEvent = receivePresentationEvent(presentationEventsFd);
  assert(presentationEvent.payload == "session-a\n1");
  assert(!server.PublishHbbtvPresentationChanged("session-a", 1));
  assert(server.PublishHbbtvPresentationChanged("session-a", 2));
  assert(server.PublishHbbtvPresentationChanged("session-a", 3));

  std::string latestPresentationPayload = presentationEvent.payload;
  for (int attempt = 0;
       attempt < 3 && latestPresentationPayload != "session-a\n3";
       ++attempt) {
    latestPresentationPayload =
        receivePresentationEvent(presentationEventsFd).payload;
  }
  assert(latestPresentationPayload == "session-a\n3");
  close(presentationEventsFd);

  Response reconnectPresentationEvent;
  const int reconnectPresentationEventsFd = openPresentationSubscription(
      path, 15, longDeadline, reconnectPresentationEvent);
  assert(reconnectPresentationEvent.payload == "session-a\n3");
  assert(server.SnapshotMetrics().executedByOperation[23] == 2);
  assert(server.PublishHbbtvPresentationChanged("session-b", 1));
  assert(receivePresentationEvent(reconnectPresentationEventsFd).payload ==
      "session-b\n1");
  close(reconnectPresentationEventsFd);

  Response initialStatus;
  const int statusFd = openPresentationSubscription(
      path, 16, longDeadline, initialStatus, Operation::StatusSubscribe);
  assert(initialStatus.payload == StatusChangedHint);
  assert(server.SnapshotMetrics().executedByOperation[24] == 1);
  // Different subscription contracts must not leak into each other.
  assert(server.PublishHbbtvPresentationChanged("session-b", 2));
  pollfd statusPoll{statusFd, POLLIN, 0};
  assert(poll(&statusPoll, 1, 50) == 0);
  bool published = false;
  const auto hintDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
  while (!published && std::chrono::steady_clock::now() < hintDeadline) {
    published = server.TryPublishStatusChanged();
    if (!published) std::this_thread::yield();
  }
  assert(published);
  assert(receivePresentationEvent(statusFd).payload == StatusChangedHint);
  close(statusFd);
  Response reconnectedStatus;
  const int nextStatusFd = openPresentationSubscription(
      path, 17, longDeadline, reconnectedStatus, Operation::StatusSubscribe);
  assert(reconnectedStatus.payload == StatusChangedHint);
  // Music is a separate invalidation domain; initial/reconnect always
  // request a fresh snapshot and neither status nor HbbTV hints leak.
  assert(requestPayloadLimit(Operation::MusicSubscribe) == 1);
  Response musicInitial;
  const auto musicDeadline = monotonicNowNanoseconds() + 2000000000ULL;
  const int musicFd = openPresentationSubscription(
      path, 19, musicDeadline, musicInitial, Operation::MusicSubscribe);
  assert(musicInitial.payload == MusicChangedHint);
  Response detailedInitial;
  const int detailedFd=openPresentationSubscription(path,21,musicDeadline,detailedInitial,
      Operation::MusicSubscribe,MusicDetailedSubscription);
  assert(detailedInitial.payload==MusicChangedHint);
  bool musicPublished = false;
  const auto musicHintDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
  while (!musicPublished && std::chrono::steady_clock::now() < musicHintDeadline) {
    musicPublished = server.TryPublishMusicChanged();
    if (!musicPublished) std::this_thread::yield();
  }
  assert(musicPublished);
  assert(receivePresentationEvent(musicFd).payload == MusicChangedHint);
  assert(receivePresentationEvent(detailedFd).payload==MusicChangedHint);
  musicPublished=false;
  const auto playbackDeadline=std::chrono::steady_clock::now()+std::chrono::seconds(1);
  while(!musicPublished&&std::chrono::steady_clock::now()<playbackDeadline) {
    musicPublished=server.TryPublishMusicChanged(false);
    if(!musicPublished)std::this_thread::yield();
  }
  assert(musicPublished);
  assert(receivePresentationEvent(musicFd).payload==MusicChangedHint);
  assert(receivePresentationEvent(detailedFd).payload==MusicPlaybackChangedHint);
  close(detailedFd);
  pollfd statusOnly{nextStatusFd, POLLIN, 0};
  assert(poll(&statusOnly, 1, 50) == 0);
  published = false;
  const auto statusHintDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
  while (!published && std::chrono::steady_clock::now() < statusHintDeadline) {
    published = server.TryPublishStatusChanged();
    if (!published) std::this_thread::yield();
  }
  assert(published);
  assert(receivePresentationEvent(nextStatusFd).payload == StatusChangedHint);
  pollfd musicOnly{musicFd, POLLIN, 0};
  assert(poll(&musicOnly, 1, 50) == 0);
  assert(server.PublishHbbtvPresentationChanged("session-b", 3));
  assert(poll(&musicOnly, 1, 50) == 0);
  close(nextStatusFd);
  close(musicFd);
  Response reconnectedMusic;
  const int musicReconnectFd = openPresentationSubscription(
      path, 20, monotonicNowNanoseconds() + 1000000000ULL,
      reconnectedMusic, Operation::MusicSubscribe);
  assert(reconnectedMusic.payload == MusicChangedHint);
  close(musicReconnectFd);
  assert(server.SnapshotMetrics().executedByOperation[26] == 3);

  const auto music = transact(path, Operation::MusicSnapshot, 18,
      monotonicNowNanoseconds() + 1000000000ULL);
  assert(music.result == Result::Success && music.payload == snapshot.payload);
  assert(server.SnapshotMetrics().executedByOperation[25] == 1);

  // Actual socket pending while the native catalog worker runs. Shared
  // external-plugin reads still complete; borrowed rows are copied.
  {
    using namespace vdrsuite::agent::music;
    Query query; query.kind=Albums; query.flags=ArtworkId|AlbumSourceAlias;
    query.artist="Künstler\nName"; query.genre="Jazz"; query.limit=2;
    std::string payload;
    assert(encodeQuery(query,payload));
    Query decoded;
    assert(decodeQuery(payload,decoded) && decoded.artist==query.artist);
    auto pending=std::async(std::launch::async,[&] {
      return transact(path,Operation::MusicCatalogQuery,21,
          monotonicNowNanoseconds()+16000000000ULL,payload);
    });
    const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(1);
    while(server.SnapshotMetrics().admittedByOperation[27]==0 &&
          std::chrono::steady_clock::now()<until) std::this_thread::yield();
    assert(server.SnapshotMetrics().admittedByOperation[27]==1);
    bool submitted=false;
    while(!submitted && std::chrono::steady_clock::now()<until)
      server.DispatchMusicCatalog([&](const char *id,void *data) {
        assert(std::strcmp(id,"MP3-CatalogQuery-v1")==0);
        auto &q=*static_cast<MP3CatalogQueryV1 *>(data);
        assert(q.kind==Albums && q.flags==(ArtworkId|AlbumSourceAlias) && q.limit==2);
        assert(std::string(q.artist)==query.artist && std::string(q.genre)==query.genre);
        q.status=0; q.requestId=91; submitted=true; return true;
      });
    assert(submitted);
    assert(pending.wait_for(std::chrono::milliseconds(0))==std::future_status::timeout);
    // Control must not wait for the pending native catalog result.
    std::string controlPayload;
    assert(encodeControl({Action::SeekRelative,-15},controlPayload));
    auto controlPending=std::async(std::launch::async,[&] {
      return transact(path,Operation::MusicPlaybackControl,26,
          monotonicNowNanoseconds()+2000000000ULL,controlPayload);
    });
    const auto controlUntil=std::chrono::steady_clock::now()+std::chrono::seconds(1);
    bool controlSubmitted=false;
    while(!controlSubmitted && std::chrono::steady_clock::now()<controlUntil)
      server.DispatchMusicControl([&](const char *id,void *data) {
        auto &c=*static_cast<MP3PlaybackControlV1 *>(data);
        assert(std::strcmp(id,"MP3-PlaybackControl-v1")==0);
        assert(c.size==sizeof(c) && c.action==6 && c.seconds==-15);
        c.result=0; controlSubmitted=true; return true;
      });
    assert(controlSubmitted);
    const auto controlled=controlPending.get();
    assert(controlled.result==Result::Success && controlled.replyCode==900 && controlled.payload=="0");
    assert(pending.wait_for(std::chrono::milliseconds(0))==std::future_status::timeout);
    assert(!encodeControl({Action::SeekRelative,0},controlPayload));
    assert(!encodeControl({Action::SetLoop,2},controlPayload));
    assert(!encodeControl({Action::Pause,1},controlPayload));
    assert(encodeControl({Action::Stop,0},controlPayload));
    auto inactive=std::async(std::launch::async,[&] {
      return transact(path,Operation::MusicPlaybackControl,27,
          monotonicNowNanoseconds()+2000000000ULL,controlPayload);
    });
    const auto inactiveUntil=std::chrono::steady_clock::now()+std::chrono::seconds(1);
    bool inactiveSubmitted=false;
    while(!inactiveSubmitted && std::chrono::steady_clock::now()<inactiveUntil)
      server.DispatchMusicControl([&](const char *,void *data) {
        auto &c=*static_cast<MP3PlaybackControlV1 *>(data);
        assert(c.action==3); c.result=1; inactiveSubmitted=true; return true;
      });
    assert(inactiveSubmitted);
    const auto rejected=inactive.get();
    assert(rejected.result==Result::NativeRejected && rejected.replyCode==451 && rejected.payload=="1");
    assert(server.SnapshotMetrics().executedByOperation[28]==2);
    // Native album identity is exact and independent of artwork candidate IDs.
    Play play; play.kind=PlayKind::AlbumAlias; play.enqueue=true;
    play.source="0123456789abcdef0123456789abcdef"; play.album="Album"; play.albumArtist="";
    std::string playPayload;
    assert(encodePlay(play,playPayload));
    Play decodedPlay;
    assert(decodePlay(playPayload,decodedPlay) && decodedPlay.source==play.source &&
           decodedPlay.albumArtist.empty() && decodedPlay.enqueue);
    auto playPending=std::async(std::launch::async,[&] {
      return transact(path,Operation::MusicCatalogPlay,28,
          monotonicNowNanoseconds()+2000000000ULL,playPayload);
    });
    const auto playUntil=std::chrono::steady_clock::now()+std::chrono::seconds(1);
    bool playSubmitted=false;
    while(!playSubmitted && std::chrono::steady_clock::now()<playUntil)
      server.DispatchMusicPlay([&](const char *id,void *data) {
        auto &n=*static_cast<MP3CatalogPlayV1 *>(data);
        assert(std::strcmp(id,"MP3-CatalogPlay-v1")==0);
        assert(n.size==sizeof(n) && n.kind==4 && n.id==0 && n.enqueue==1);
        assert(std::string(n.source)==play.source && std::string(n.album)==play.album);
        n.status=0; n.requestId=91; playSubmitted=true; return true;
      });
    assert(playSubmitted);
    assert(playPending.wait_for(std::chrono::milliseconds(0))==std::future_status::timeout);
    MP3CatalogPlayResultV1 completion{};
    completion.size=sizeof(completion); completion.requestId=90; completion.count=8;
    assert(!server.AcceptMusicPlayResult(completion));
    completion.requestId=91;
    assert(server.AcceptMusicPlayResult(completion));
    auto played=playPending.get();
    PlayResult playResult;
    assert(played.result==Result::Success && played.replyCode==900);
    assert(decodePlayResult(played.payload,playResult) && playResult.count==8);
    assert(server.SnapshotMetrics().executedByOperation[29]==1);
    assert(pending.wait_for(std::chrono::milliseconds(0))==std::future_status::timeout);
    assert(!encodePlay({PlayKind::Track,false,0,{},{},{}},playPayload));
    assert(!encodePlay({PlayKind::Album,false,17,play.source,play.album,{}},playPayload));
    assert(!encodePlay({PlayKind::AlbumAlias,false,0,"/music/source","Album",{}},playPayload));
    assert(encodePlay({PlayKind::Album,false,0,"/music/source","Album",{}},playPayload));
    assert(encodePlay({PlayKind::Track,false,17,{},{},{}},playPayload));
    assert(encodePlay({PlayKind::Playlist,true,23,{},{},{}},playPayload));

    // Synthetic native PNG header plus binary payload larger than one frame.
    // Verifies byte transport, not image decoding (native renderer owns that).
    std::string png("\x89PNG\r\n\x1a\n\0\0\0\x0dIHDR\0\0\2\0\0\0\2\0",24);
    png.resize(3*ArtworkChunkBytes+37,'x');
    png[ArtworkChunkBytes]='\0';
    const auto original=png;
    std::string artworkPayload;
    assert(encodeArtworkRequest(17,artworkPayload));
    ArtworkResult image; image.trackId=17;
    auto artworkPending=std::async(std::launch::async,[&] {
      return transact(path,Operation::MusicCatalogArtwork,29,
          monotonicNowNanoseconds()+3000000000ULL,artworkPayload,&image);
    });
    const auto artworkUntil=std::chrono::steady_clock::now()+std::chrono::seconds(1);
    bool artworkSubmitted=false;
    while(!artworkSubmitted && std::chrono::steady_clock::now()<artworkUntil)
      server.DispatchMusicArtwork([&](const char *id,void *data) {
        auto &n=*static_cast<MP3CatalogArtworkV1 *>(data);
        assert(std::strcmp(id,"MP3-CatalogArtwork-v1")==0 && n.trackId==17);
        n.status=0; n.requestId=91; artworkSubmitted=true; return true;
      });
    assert(artworkSubmitted);
    MP3CatalogArtworkResultV1 cover{};
    cover.size=sizeof(cover); cover.requestId=91; cover.trackId=18;
    cover.bytes=static_cast<uint32_t>(png.size());
    cover.png=reinterpret_cast<const unsigned char *>(png.data());
    assert(!server.AcceptMusicArtworkResult(cover));
    cover.trackId=17; cover.requestId=90;
    assert(!server.AcceptMusicArtworkResult(cover));
    cover.requestId=91;
    assert(server.AcceptMusicArtworkResult(cover));
    png.assign(png.size(),'z');
    assert(artworkPending.get().result==Result::Success);
    assert(image.trackId==17 && image.status==0 && image.png==original);
    assert(server.SnapshotMetrics().executedByOperation[30]==1);
    ArtworkAssembly malformedArtwork(17);
    Response chunk; chunk.result=Result::Success; chunk.replyCode=900;
    assert(encodeArtworkChunk(image,ArtworkChunkBytes,chunk.payload));
    assert(!malformedArtwork.Append(chunk)); // missing first frame
    assert(encodeArtworkChunk(image,0,chunk.payload));
    assert(malformedArtwork.Append(chunk) && !malformedArtwork.Done());
    assert(!malformedArtwork.Append(chunk)); // duplicate offset
    ArtworkAssembly emptyArtwork(17);
    assert(encodeArtworkChunk({17,0,{}},0,chunk.payload));
    assert(emptyArtwork.Append(chunk) && emptyArtwork.Done() && emptyArtwork.Take().png.empty());
    assert(!encodeArtworkRequest(0,artworkPayload));

    std::string editPayload,scanPayload;
    const Edit edit{EditKind::AppendByName,false,17,0,"Mix"};
    assert(encodeEdit(edit,editPayload));
    Edit decodedEdit;
    assert(decodeEdit(editPayload,decodedEdit) && decodedEdit.name=="Mix" &&
           decodedEdit.kind==EditKind::AppendByName && decodedEdit.trackId==17);
    assert(!encodeEdit({EditKind::DeletePlaylist,false,17,23,{}},editPayload));
    assert(!encodeEdit({EditKind::Favorite,true,0,0,{}},editPayload));
    for (const Edit &valid : std::vector<Edit>{
        {EditKind::Favorite,true,17,0,{}},{EditKind::Favorite,false,17,0,{}},
        {EditKind::CreatePlaylist,false,0,0,"Mix"},
        {EditKind::RenamePlaylist,false,0,23,"New"},
        {EditKind::DeletePlaylist,false,0,23,{}},
        {EditKind::RemoveTrack,false,17,23,{}},
        {EditKind::MoveUp,false,17,23,{}},{EditKind::MoveDown,false,17,23,{}}}) {
      std::string wire;
      assert(encodeEdit(valid,wire) && decodeEdit(wire,decodedEdit));
    }
    assert(encodeEdit(edit,editPayload));
    auto editPending=std::async(std::launch::async,[&] {
      return transact(path,Operation::MusicCatalogEdit,30,
          monotonicNowNanoseconds()+3000000000ULL,editPayload);
    });
    const auto editUntil=std::chrono::steady_clock::now()+std::chrono::seconds(1);
    bool editSubmitted=false;
    while(!editSubmitted && std::chrono::steady_clock::now()<editUntil)
      server.DispatchMusicEdit([&](const char *id,void *data) {
        auto &n=*static_cast<MP3CatalogEditV1 *>(data);
        assert(std::strcmp(id,"MP3-CatalogEdit-v1")==0 && n.kind==3 &&
               n.trackId==17 && std::string(n.name)=="Mix");
        n.status=0; n.requestId=91; editSubmitted=true; return true;
      });
    assert(editSubmitted && editPending.wait_for(std::chrono::milliseconds(0))==std::future_status::timeout);
    assert(encodeScan(ScanAction::Cancel,scanPayload));
    auto scanPending=std::async(std::launch::async,[&] {
      return transact(path,Operation::MusicCatalogScan,31,
          monotonicNowNanoseconds()+2000000000ULL,scanPayload);
    });
    const auto scanUntil=std::chrono::steady_clock::now()+std::chrono::seconds(1);
    bool scanSubmitted=false;
    while(!scanSubmitted && std::chrono::steady_clock::now()<scanUntil)
      server.DispatchMusicScan([&](const char *id,void *data) {
        auto &n=*static_cast<MP3CatalogScanV1 *>(data);
        assert(std::strcmp(id,"MP3-CatalogScan-v1")==0 && n.action==3);
        n.status=0; scanSubmitted=true; return true;
      });
    assert(scanSubmitted);
    auto scanned=scanPending.get();
    assert(scanned.result==Result::Success && scanned.payload=="0");
    assert(editPending.wait_for(std::chrono::milliseconds(0))==std::future_status::timeout);
    MP3CatalogEditResultV1 edited{};
    edited.size=sizeof(edited); edited.requestId=90;
    assert(!server.AcceptMusicEditResult(edited));
    edited.requestId=91; edited.status=5;
    std::strcpy(edited.error,"/private/native/database");
    assert(server.AcceptMusicEditResult(edited));
    auto editResponse=editPending.get();
    assert(editResponse.result==Result::NativeRejected && editResponse.replyCode==451 &&
           editResponse.payload=="5");
    assert(server.SnapshotMetrics().executedByOperation[31]==1);
    assert(server.SnapshotMetrics().executedByOperation[32]==1);
    assert(!encodeScan(static_cast<ScanAction>(0),scanPayload));
    assert(pending.wait_for(std::chrono::milliseconds(0))==std::future_status::timeout);
    assert(transact(path,Operation::MusicSnapshot,22,
        monotonicNowNanoseconds()+1000000000ULL).result==Result::Success);
    assert(transact(path,Operation::MusicCatalogQuery,23,
        monotonicNowNanoseconds()+1000000000ULL,payload).result==Result::Overloaded);
    MP3CatalogRowV1 borrowed{};
    borrowed.id=17; borrowed.count=8; borrowed.flags=ArtworkId|AlbumSourceAlias;
    std::strcpy(borrowed.source,"0123456789abcdef0123456789abcdef"); std::strcpy(borrowed.title,"Album");
    std::strcpy(borrowed.path,"/private/native.flac");
    MP3CatalogResultV1 result{};
    result.size=sizeof(result); result.kind=Albums; result.requestId=90;
    result.rows=&borrowed; result.count=1; result.flags=ArtworkId|AlbumSourceAlias|16U;
    assert(!server.AcceptMusicCatalogResult(result));
    result.requestId=91;
    assert(server.AcceptMusicCatalogResult(result));
    std::strcpy(borrowed.title,"overwritten");
    auto catalog=pending.get();
    Page page;
    assert(catalog.result==Result::Success && catalog.replyCode==900);
    assert(decodePage(catalog.payload,query,page) && page.rows.size()==1);
    assert(page.rows[0].id==17 && page.rows[0].count==8 && page.rows[0].title=="Album");
    assert(page.flags==(ArtworkId|AlbumSourceAlias|16U));
    assert(page.rows[0].source=="0123456789abcdef0123456789abcdef" && (page.rows[0].flags&AlbumSourceAlias));
    assert(catalog.payload.find("/private/native.flac")==std::string::npos);
    assert(server.SnapshotMetrics().executedByOperation[27]==1);
    assert(transact(path,Operation::MusicCatalogQuery,24,
        monotonicNowNanoseconds()+150000000ULL,payload).result==Result::DeadlineExpired);
    assert(!server.AcceptMusicCatalogResult(result));
    assert(transact(path,Operation::MusicCatalogQuery,25,
        monotonicNowNanoseconds()+1000000000ULL,"broken").result==Result::NativeRejected);
    Query queue; queue.kind=Queue; queue.offset=1; queue.limit=1;
    assert(encodeQuery(queue,payload));
    auto queuePending=std::async(std::launch::async,[&] {
      return transact(path,Operation::MusicCatalogQuery,41,
          monotonicNowNanoseconds()+2000000000ULL,payload);
    });
    const auto queueUntil=std::chrono::steady_clock::now()+std::chrono::seconds(1);
    bool queueRead=false;
    while(!queueRead && std::chrono::steady_clock::now()<queueUntil)
      server.DispatchMusicCatalog([&](const char *id,void *data) {
        assert(std::strcmp(id,"MP3-QueuePage-v1")==0);
        auto &q=*static_cast<MP3QueuePageV1 *>(data);
        assert(q.offset==1 && q.limit==1 && q.size==sizeof(q));
        q.status=0; q.revision=UINT64_MAX; q.selected=1; q.total=3; q.count=1;
        q.rows[0].position=2; q.rows[0].trackId=17;
        std::strcpy(q.rows[0].title,"Second");
        queueRead=true; return true;
      });
    assert(queueRead);
    auto queueResponse=queuePending.get();
    assert(queueResponse.result==Result::Success && decodePage(queueResponse.payload,queue,page));
    assert(page.queueRevision==UINT64_MAX && page.selected==1 && page.total==3 &&
           page.rows.size()==1 && page.rows[0].number==2 && page.rows[0].id==17 && (page.flags&16));
    Query lyrics; lyrics.kind=Lyrics; lyrics.lyricsTrackId=17; lyrics.limit=1; lyrics.offset=1;
    assert(encodeQuery(lyrics,payload));
    auto lyricsPending=std::async(std::launch::async,[&] {
      return transact(path,Operation::MusicCatalogQuery,42,
          monotonicNowNanoseconds()+2000000000ULL,payload);
    });
    const auto lyricsUntil=std::chrono::steady_clock::now()+std::chrono::seconds(1);
    bool lyricsRead=false;
    while(!lyricsRead && std::chrono::steady_clock::now()<lyricsUntil)
      server.DispatchMusicCatalog([&](const char *id,void *data) {
        assert(std::strcmp(id,"MP3-LyricsPage-v1")==0);
        auto &q=*static_cast<MP3LyricsPageV1 *>(data);
        assert(q.trackId==17 && q.offset==1 && q.limit==1 && q.size==sizeof(q));
        q.status=0; q.revision=UINT64_MAX; q.state=2; q.kind=2; q.origin=1;
        q.total=3; q.count=1; q.lines[0].timeMs=1200;
        std::memset(q.lines[0].text,'x',8192); q.lines[0].text[8192]=0;
        lyricsRead=true; return true;
      });
    assert(lyricsRead);
    auto lyricsResponse=lyricsPending.get();
    assert(lyricsResponse.result==Result::Success && decodePage(lyricsResponse.payload,lyrics,page));
    assert(page.lyricsRevision==UINT64_MAX && page.lyricsTrackId==17 && page.total==3 &&
           page.lyricsState==2 && page.lyricsKind==2 && page.lines.size()==1 &&
           page.lines[0].timeMs==1200 && page.lines[0].text.size()==8192 && (page.flags&16));
    Query exact; exact.kind=TrackSource; exact.trackId=17; exact.limit=1;
    assert(encodeQuery(exact,payload));
    auto sourcePending=std::async(std::launch::async,[&] {
      return transact(path,Operation::MusicCatalogQuery,43,
          monotonicNowNanoseconds()+2000000000ULL,payload);
    });
    const auto sourceUntil=std::chrono::steady_clock::now()+std::chrono::seconds(1);
    bool sourceRead=false;
    while(!sourceRead && std::chrono::steady_clock::now()<sourceUntil)
      server.DispatchMusicCatalog([&](const char *id,void *data) {
        assert(std::strcmp(id,"MP3-CatalogQuery-v1")==0);
        auto &q=*static_cast<MP3CatalogQueryV1 *>(data);
        assert(q.kind==6 && q.trackId==17 && q.limit==1);
        q.status=0; q.requestId=2026; sourceRead=true; return true;
      });
    assert(sourceRead);
    MP3CatalogRowV1 track{}; track.id=17; track.flags=LocalSource;
    std::strcpy(track.source,"/srv/music"); std::strcpy(track.path,"album/track.flac");
    MP3CatalogResultV1 sourceResult{}; sourceResult.size=sizeof(sourceResult);
    sourceResult.kind=6; sourceResult.requestId=2026; sourceResult.status=0;
    sourceResult.count=1; sourceResult.flags=LocalSource; sourceResult.rows=&track;
    assert(server.AcceptMusicCatalogResult(sourceResult));
    auto sourceResponse=sourcePending.get();
    assert(sourceResponse.result==Result::Success && decodePage(sourceResponse.payload,exact,page));
    assert(page.rows.size()==1 && page.rows[0].source=="/srv/music" &&
           page.rows[0].relativePath=="album/track.flac");
    exact.kind=TrackAudio;assert(encodeQuery(exact,payload));
    auto gainPending=std::async(std::launch::async,[&] {
      return transact(path,Operation::MusicCatalogQuery,44,
          monotonicNowNanoseconds()+2000000000ULL,payload);
    });
    const auto gainUntil=std::chrono::steady_clock::now()+std::chrono::seconds(1);
    bool gainRead=false;
    while(!gainRead && std::chrono::steady_clock::now()<gainUntil)
      server.DispatchMusicCatalog([&](const char *id,void *data) {
        assert(std::strcmp(id,"MP3-CatalogQuery-v1")==0);
        auto &q=*static_cast<MP3CatalogQueryV1 *>(data);
        assert(q.kind==7 && q.trackId==17 && q.limit==1);
        q.status=0;q.requestId=2027;gainRead=true;return true;
      });
    assert(gainRead);
    track.flags=LocalSource|TrackGain|TrackPeak|AlbumGain|AlbumPeak;
    track.disc=-6250;track.number=0;track.durationMs=750000;track.count=1250000;
    sourceResult.kind=7;sourceResult.requestId=2027;sourceResult.flags=track.flags;
    assert(server.AcceptMusicCatalogResult(sourceResult));
    auto gainResponse=gainPending.get();
    assert(gainResponse.result==Result::Success && decodePage(gainResponse.payload,exact,page));
    assert(page.rows.size()==1 && page.rows[0].disc==-6250 &&
           page.rows[0].durationMs==750000 && page.rows[0].number==0 &&
           page.rows[0].count==1250000 && (page.rows[0].flags&AlbumGain));
    exact.kind=TrackHistory;assert(encodeQuery(exact,payload));
    auto historyPending=std::async(std::launch::async,[&] {
      return transact(path,Operation::MusicCatalogQuery,45,
          monotonicNowNanoseconds()+2000000000ULL,payload);
    });
    const auto historyUntil=std::chrono::steady_clock::now()+std::chrono::seconds(1);
    bool historyRead=false;
    while(!historyRead && std::chrono::steady_clock::now()<historyUntil)
      server.DispatchMusicCatalog([&](const char *id,void *data) {
        assert(std::strcmp(id,"MP3-CatalogQuery-v1")==0);
        auto &q=*static_cast<MP3CatalogQueryV1 *>(data);
        assert(q.kind==8 && q.trackId==17 && q.limit==1);
        q.status=0;q.requestId=2028;historyRead=true;return true;
      });
    assert(historyRead);
    track={};track.id=17;track.flags=AlbumSourceAlias;
    std::strcpy(track.source,"0123456789abcdef0123456789abcdef");
    std::strcpy(track.album,"Sampler");std::strcpy(track.albumArtist,"Various Artists");
    sourceResult.kind=8;sourceResult.requestId=2028;sourceResult.flags=track.flags;
    assert(server.AcceptMusicCatalogResult(sourceResult));
    auto historyResponse=historyPending.get();
    assert(historyResponse.result==Result::Success && decodePage(historyResponse.payload,exact,page));
    assert(page.rows.size()==1 && page.rows[0].source==track.source && page.rows[0].relativePath.empty());
    nativeEvent.kind=7; nativeEvent.state.sequence=43;
    assert(IsSuiteBridgeMusicEvent(nativeEvent));
    Page largest; largest.kind=Tracks; largest.status=0;
    Row full;
    full.source=std::string(SourceMax,'s');
    full.title=full.artist=full.album=full.albumArtist=full.genre=std::string(TextMax,'x');
    largest.rows.assign(MaxRows,full);
    assert(encodePage(largest,payload));
    Query maxQuery;
    assert(decodePage(payload,maxQuery,page) && page.rows.size()==MaxRows);
    assert(payload.size()<MaximumResponsePayloadBytes);
  }

  const auto metrics = server.SnapshotMetrics();
  assert(metrics.overloaded >= 1);
  assert(metrics.deadlineExpiredBeforeExecution >= 2);
  assert(metrics.queueHighWaterByClass[0] == 1);
  assert(metrics.queueHighWaterByClass[1] == 1);
  assert(metrics.queueHighWaterByClass[2] == 1);
  assert(metrics.queueHighWaterByClass[3] == 1);
  assert(metrics.executedByOperation[2] == 1);
  assert(metrics.executedByOperation[8] == 3);
  assert(metrics.executedByOperation[12] == 1);
  assert(metrics.executedByOperation[18] == 1);
  assert(metrics.executedByOperation[19] == 1);
  assert(metrics.executedByOperation[23] == 2);

  server.Stop();
  assert(!server.Running());
  assert(access(path.c_str(), F_OK) != 0);

  // Shutdown joins the active provider but must not dispatch another
  // queued native call while VDR is tearing its plugins down.
  {
    SuiteBridgeControlPlane stopping(path);
    std::promise<void> entered, release;
    auto released = release.get_future().share();
    std::atomic<int> executions{0};
    assert(stopping.Start([&](Operation, const std::string&) {
      if (++executions == 1) {
        entered.set_value();
        released.wait();
      }
      return SuiteBridgeCommandResult{true, 250, "{}"};
    }));
    auto active = std::async(std::launch::async, [&] {
      return transact(path, Operation::EpgTypeSnapshot, 1,
          monotonicNowNanoseconds() + 5000000000ULL, "100 300 0 64");
    });
    assert(entered.get_future().wait_for(std::chrono::seconds(2)) ==
        std::future_status::ready);
    auto queued = std::async(std::launch::async, [&] {
      return transact(path, Operation::EpgTypeSnapshot, 2,
          monotonicNowNanoseconds() + 5000000000ULL, "100 300 64 64");
    });
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (stopping.SnapshotMetrics().queueHighWaterByClass[3] < 1 ||
           stopping.SnapshotMetrics().admittedByOperation[
               static_cast<unsigned>(Operation::EpgTypeSnapshot)-1] < 2) {
      assert(std::chrono::steady_clock::now() < until);
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    auto shutdown = std::async(std::launch::async, [&] { stopping.Stop(); });
    assert(queued.wait_for(std::chrono::seconds(2)) == std::future_status::ready);
    assert(queued.get().result == Result::ProviderUnavailable);
    release.set_value();
    assert(active.get().result == Result::Success);
    shutdown.get();
    assert(executions == 1 && !stopping.Running());
    assert(access(path.c_str(), F_OK) != 0);
  }

  // Actual socket metadata reads must finish without a VDR main-thread hook.
  // Expiration cancels the exact native request; a new request can follow.
  {
    using namespace vdrsuite::agent::music;
    SuiteBridgeControlPlane direct(path);
    std::atomic<bool> hold{false};
    std::atomic<unsigned> submitted{0}, canceled{0};
    std::atomic<uint64_t> nativeId{1000};
    assert(direct.Start([](Operation,const std::string&) {
      return SuiteBridgeCommandResult{false,0,{}};
    },{},[&](const char *id,void *data) {
      if(std::strcmp(id,"MP3-CatalogReadSubmit-v1")==0) {
        auto &q=*static_cast<MP3CatalogQueryV1*>(data);
        assert(q.kind==Albums && q.limit==2);
        ++submitted; q.status=0; q.requestId=++nativeId; return true;
      }
      if(std::strcmp(id,"MP3-CatalogReadTake-v1")==0) {
        auto &read=*static_cast<MP3CatalogReadTakeV1*>(data);
        assert(read.requestId==nativeId && read.capacity==MaxRows);
        if(hold) { read.ready=0; return true; }
        read.rows[0]={};
        std::strcpy(read.rows[0].title,"Direct album");
        read.rows[0].count=3;
        read.result={};
        read.result.size=sizeof(read.result); read.result.kind=Albums;
        read.result.requestId=read.requestId; read.result.count=1;
        read.result.rows=read.rows; read.ready=1; return true;
      }
      assert(std::strcmp(id,"MP3-CatalogReadCancel-v1")==0);
      auto &cancel=*static_cast<MP3CatalogReadCancelV1*>(data);
      assert(cancel.requestId==nativeId); ++canceled; return true;
    }));
    Query q; q.kind=Albums; q.limit=2;
    std::string payload; assert(encodeQuery(q,payload));
    auto response=transact(path,Operation::MusicCatalogQuery,101,
        monotonicNowNanoseconds()+2000000000ULL,payload);
    Page page;
    assert(response.result==Result::Success && decodePage(response.payload,q,page));
    assert(page.rows.size()==1 && page.rows[0].title=="Direct album");
    assert(submitted==1 && canceled==0);
    hold=true;
    response=transact(path,Operation::MusicCatalogQuery,102,
        monotonicNowNanoseconds()+800000000ULL,payload);
    assert(response.result==Result::DeadlineExpired && submitted==2 && canceled==1);
    hold=false;
    response=transact(path,Operation::MusicCatalogQuery,103,
        monotonicNowNanoseconds()+2000000000ULL,payload);
    assert(response.result==Result::Success && submitted==3);
    direct.Stop();
  }

  // Exact audio-source and gain lookups use the optional direct submit.
  // A real socket transaction completes without any VDR MainThreadHook.
  {
    using namespace vdrsuite::agent::music;
    SuiteBridgeControlPlane direct(path);
    std::atomic<bool> supported{true}, hold{false};
    std::atomic<unsigned> submitted{0}, canceled{0}, nativeKind{0};
    std::atomic<uint64_t> nativeId{2000};
    assert(direct.Start([](Operation,const std::string&) {
      return SuiteBridgeCommandResult{false,0,{}};
    },{},[&](const char *id,void *data) {
      if(std::strcmp(id,"MP3-CatalogSourceReadSubmit-v1")==0) {
        auto &q=*static_cast<MP3CatalogQueryV1*>(data);
        assert((q.kind==6||q.kind==7)&&q.trackId==17&&q.limit==1);
        if(!supported)return false;
        nativeKind=q.kind;++submitted;q.status=0;q.requestId=++nativeId;return true;
      }
      if(std::strcmp(id,"MP3-CatalogReadTake-v1")==0) {
        auto &read=*static_cast<MP3CatalogReadTakeV1*>(data);
        assert(read.requestId==nativeId&&read.capacity==MaxRows);
        if(hold){read.ready=0;return true;}
        read.rows[0]={};read.rows[0].id=17;read.rows[0].flags=LocalSource;
        std::strcpy(read.rows[0].source,"/srv/music");
        std::strcpy(read.rows[0].path,"album/track.flac");
        if(nativeKind==7){read.rows[0].flags|=TrackGain|TrackPeak;read.rows[0].disc=-6250;read.rows[0].durationMs=750000;}
        read.result={};read.result.size=sizeof(read.result);read.result.kind=nativeKind;
        read.result.requestId=read.requestId;read.result.count=1;read.result.flags=read.rows[0].flags;
        read.result.rows=read.rows;read.ready=1;return true;
      }
      assert(std::strcmp(id,"MP3-CatalogReadCancel-v1")==0);
      assert(static_cast<MP3CatalogReadCancelV1*>(data)->requestId==nativeId);
      ++canceled;return true;
    }));
    Query q;q.kind=TrackSource;q.trackId=17;q.limit=1;
    std::string payload;assert(encodeQuery(q,payload));
    auto response=transact(path,Operation::MusicCatalogQuery,201,monotonicNowNanoseconds()+2000000000ULL,payload);
    Page page;assert(response.result==Result::Success&&decodePage(response.payload,q,page));
    assert(page.rows.size()==1&&page.rows[0].relativePath=="album/track.flac"&&page.rows[0].source=="/srv/music"&&submitted==1);
    q.kind=TrackAudio;assert(encodeQuery(q,payload));
    response=transact(path,Operation::MusicCatalogQuery,202,monotonicNowNanoseconds()+2000000000ULL,payload);
    assert(response.result==Result::Success&&decodePage(response.payload,q,page));
    assert(page.rows.size()==1&&page.rows[0].disc==-6250&&page.rows[0].durationMs==750000&&submitted==2);
    hold=true;
    response=transact(path,Operation::MusicCatalogQuery,203,monotonicNowNanoseconds()+800000000ULL,payload);
    assert(response.result==Result::DeadlineExpired&&canceled==1&&submitted==3);
    hold=false;
    response=transact(path,Operation::MusicCatalogQuery,204,monotonicNowNanoseconds()+2000000000ULL,payload);
    assert(response.result==Result::Success&&submitted==4);
    // Old MP3 provider: unsupported direct service retains legacy dispatch.
    supported=false;q.kind=TrackSource;assert(encodeQuery(q,payload));
    auto pending=std::async(std::launch::async,[&]{
      return transact(path,Operation::MusicCatalogQuery,205,monotonicNowNanoseconds()+2000000000ULL,payload);
    });
    bool legacy=false;
    const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(1);
    while(!legacy&&std::chrono::steady_clock::now()<until)
      direct.DispatchMusicCatalog([&](const char *id,void *data){
        assert(std::strcmp(id,"MP3-CatalogQuery-v1")==0);
        auto &query=*static_cast<MP3CatalogQueryV1*>(data);
        assert(query.kind==6&&query.trackId==17);query.status=0;query.requestId=9001;legacy=true;return true;
      });
    assert(legacy);
    MP3CatalogRowV1 row{};row.id=17;row.flags=LocalSource;
    std::strcpy(row.source,"/srv/music");std::strcpy(row.path,"album/track.flac");
    MP3CatalogResultV1 result{};result.size=sizeof(result);result.kind=6;
    result.requestId=9001;result.count=1;result.flags=LocalSource;result.rows=&row;
    assert(direct.AcceptMusicCatalogResult(result));
    response=pending.get();assert(response.result==Result::Success&&decodePage(response.payload,q,page));
    assert(page.rows.size()==1&&page.rows[0].relativePath=="album/track.flac"&&submitted==4);
    direct.Stop();
  }

  // A real socket cover read completes without any VDR MainThreadHook.
  {
    using namespace vdrsuite::agent::music;
    SuiteBridgeControlPlane direct(path);
    std::atomic<bool> hold{false};
    std::atomic<unsigned> submitted{0}, canceled{0};
    std::atomic<uint64_t> nativeId{1000};
    const std::string png("\x89PNG\r\n\x1a\n\0\0\0\x0dIHDR\0\0\1\x40\0\0\1\x40",24);
    assert(direct.Start([](Operation,const std::string&) {
      return SuiteBridgeCommandResult{false,0,{}};
    },{},[&](const char *id,void *data) {
      if(std::strcmp(id,"MP3-CatalogArtworkReadSubmit-v1")==0) {
        auto &q=*static_cast<MP3CatalogArtworkV1*>(data);
        assert(q.trackId==17);
        ++submitted;q.status=0;q.requestId=++nativeId;return true;
      }
      if(std::strcmp(id,"MP3-CatalogArtworkReadTake-v1")==0) {
        auto &read=*static_cast<MP3CatalogArtworkReadTakeV1*>(data);
        assert(read.requestId==nativeId && read.trackId==17 && read.capacity>=png.size());
        if(hold){read.ready=0;return true;}
        std::memcpy(read.png,png.data(),png.size());
        read.bytes=png.size();read.status=0;read.ready=1;return true;
      }
      assert(std::strcmp(id,"MP3-CatalogArtworkReadCancel-v1")==0);
      auto &cancel=*static_cast<MP3CatalogArtworkReadCancelV1*>(data);
      assert(cancel.requestId==nativeId);++canceled;return true;
    }));
    std::string payload;assert(encodeArtworkRequest(17,payload));
    ArtworkResult image;image.trackId=17;
    auto response=transact(path,Operation::MusicCatalogArtwork,104,
        monotonicNowNanoseconds()+2000000000ULL,payload,&image);
    assert(response.result==Result::Success && image.png==png && submitted==1);
    hold=true;
    response=transact(path,Operation::MusicCatalogArtwork,105,
        monotonicNowNanoseconds()+800000000ULL,payload);
    assert(response.result==Result::DeadlineExpired && canceled==1 && submitted==2);
    hold=false;image={};image.trackId=17;
    response=transact(path,Operation::MusicCatalogArtwork,106,
        monotonicNowNanoseconds()+2000000000ULL,payload,&image);
    assert(response.result==Result::Success && image.png==png && submitted==3);
    direct.Stop();
  }

  // A single real socket request returns an ordered metadata-only history
  // subset, including deleted IDs without leaking native source paths.
  {
    using namespace vdrsuite::agent::music;
    SuiteBridgeControlPlane direct(path);
    std::atomic<unsigned> submitted{0};
    assert(direct.Start([](Operation,const std::string&) {
      return SuiteBridgeCommandResult{false,0,{}};
    },{},[&](const char *id,void *data) {
      if(std::strcmp(id,"MP3-CatalogHistoryReadSubmit-v1")==0) {
        auto &q=*static_cast<MP3CatalogHistoryBatchV1*>(data);
        assert(q.count==3&&q.trackIds[0]==42&&q.trackIds[1]==999&&q.trackIds[2]==17);
        ++submitted;q.status=0;q.requestId=1234;return true;
      }
      assert(std::strcmp(id,"MP3-CatalogReadTake-v1")==0);
      auto &read=*static_cast<MP3CatalogReadTakeV1*>(data);
      assert(read.requestId==1234&&read.capacity==MaxRows);
      read.rows[0]={};read.rows[1]={};read.rows[0].id=42;read.rows[1].id=17;
      std::strcpy(read.rows[0].title,"First");std::strcpy(read.rows[1].title,"Last");
      read.result={};read.result.size=sizeof(read.result);read.result.kind=9;
      read.result.requestId=read.requestId;read.result.count=2;read.result.rows=read.rows;read.ready=1;return true;
    }));
    Query q;q.kind=TrackHistoryBatch;q.limit=3;q.trackIds={42,999,17};
    std::string payload;assert(encodeQuery(q,payload));
    Query decoded;assert(decodeQuery(payload,decoded)&&decoded.trackIds==q.trackIds);
    auto response=transact(path,Operation::MusicCatalogQuery,107,
        monotonicNowNanoseconds()+2000000000ULL,payload);
    Page page;assert(response.result==Result::Success&&decodePage(response.payload,q,page));
    assert(submitted==1&&page.rows.size()==2&&page.rows[0].id==42&&page.rows[1].id==17);
    std::swap(page.rows[0],page.rows[1]);
    assert(encodePage(page,payload)&&!decodePage(payload,q,page));
    q.trackIds={42,42,17};assert(!encodeQuery(q,payload));
    direct.Stop();
  }
  std::puts(
      "SuiteBridge critical/interactive/external-plugin/background-provider lane tests passed");
  return 0;
}
