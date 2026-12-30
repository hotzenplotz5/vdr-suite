#include "suitebridge.h"

#include "suitebridge_capabilities.h"
#include "suitebridge_capability_discovery.h"
#include "suitebridge_epg_command_handler.h"
#include "suitebridge_recording_metadata_command.h"
#include "suitebridge_osd_snapshot_contract.h"
#include "suitebridge_plugin_identity.h"
#include "suitebridge_music_snapshot.h"
#include "suitebridge_weather_snapshot.h"
#include "SuiteBridgeControlSocketPath.h"

#include <vdr/tools.h>

#include <cstring>
#include <sstream>
#include <vector>

cPluginSuiteBridge::cPluginSuiteBridge()
    : controlPlane_(vdrsuite::agent::suiteBridgeControlSocketPathFromEnvironment()),
      nativeProbe_(GenerateSuiteBridgePluginInstanceEpoch()),
      liveCapability_(nativeProbe_.PluginInstanceEpoch()),
      liveSource_(nativeProbe_.PluginInstanceEpoch()),
      hbbtvAdapter_(),
      hbbtvCommand_(&hbbtvAdapter_),
      teletextAdapter_(),
      teletextCommand_(&teletextAdapter_),
      nativeTimerCreate_(
          nativeProbe_.PluginInstanceEpoch(),
          &nativeTimerCreateVdrMutation_),
      nativeTimerPreview_(nativeProbe_.PluginInstanceEpoch(),
          [](const SuiteBridgeNativeTimerPreviewVdrRequest& request) {
            return SuiteBridgeCaptureNativeTimerPreviewVdr(request);
          }),
      nativeTimerDelete_(
          nativeProbe_.PluginInstanceEpoch(),
          &nativeTimerDeleteVdrMutation_),
      nativeTimerModify_(
          nativeProbe_.PluginInstanceEpoch(),
          &nativeTimerModifyVdrMutation_),
      recordingMarksModify_(
          nativeProbe_.PluginInstanceEpoch(),
          &recordingMarksModifyVdrMutation_),
      recordingCut_(
          nativeProbe_.PluginInstanceEpoch(),
          &recordingCutVdrMutation_)
{
}

cPluginSuiteBridge::~cPluginSuiteBridge()
{
  // Control-plane handlers capture this and access members declared after
  // controlPlane_. Join them before member destruction, even if Stop was missed.
  controlPlane_.Stop();
}

const char *cPluginSuiteBridge::Version(void)
{
  return SuiteBridgePluginIdentity::Version;
}

const char *cPluginSuiteBridge::Description(void)
{
  return SuiteBridgePluginIdentity::Description;
}

bool cPluginSuiteBridge::Service(const char *Id, void *Data)
{
  if (Id && std::strcmp(Id, vdrsuite::agent::native_replay::ServiceId)==0) {
    if (!Data) return true;
    return nativeReplayEvidence_.publish(
        *static_cast<const vdrsuite::agent::native_replay::ServiceData*>(Data));
  }
  if (Id != nullptr && std::strcmp(Id, "MP3-CatalogEditResult-v1") == 0) {
    if (Data == nullptr) return true;
    return controlPlane_.AcceptMusicEditResult(*static_cast<const MP3CatalogEditResultV1 *>(Data));
  }
  if (Id != nullptr && std::strcmp(Id, "MP3-CatalogArtworkResult-v1") == 0) {
    if (Data == nullptr) return true;
    return controlPlane_.AcceptMusicArtworkResult(*static_cast<const MP3CatalogArtworkResultV1 *>(Data));
  }
  if (Id != nullptr && std::strcmp(Id, "MP3-CatalogPlayResult-v1") == 0) {
    if (Data == nullptr) return true;
    return controlPlane_.AcceptMusicPlayResult(*static_cast<const MP3CatalogPlayResultV1 *>(Data));
  }
  if (Id != nullptr && std::strcmp(Id, "MP3-CatalogResult-v1") == 0) {
    if (Data == nullptr) return true;
    return controlPlane_.AcceptMusicCatalogResult(*static_cast<const MP3CatalogResultV1 *>(Data));
  }
  if (Id != nullptr && std::strcmp(Id, "MP3-Event-v1") == 0) {
    if (Data == nullptr) return true;
    const auto &event=*static_cast<const MP3EventV1 *>(Data);
    if (!IsSuiteBridgeMusicEvent(event)) return false;
    // Native MainThreadHook owns event order. Retain only classification,
    // never the provider's borrowed snapshot, and perform no I/O.
    musicEventPending_.fetch_or(musicChangeClassifier_.CatalogMayHaveChanged(event)?3U:1U);
    return true;
  }
  if (Id == nullptr ||
      std::strcmp(Id, VDRWEB_SERVICE_HBBTV_PRESENTATION_CHANGED_V1) != 0 ||
      Data == nullptr)
    return false;

  const auto *event =
      static_cast<const VdrWebHbbtvPresentationChangedV1 *>(Data);
  if (event->structSize != sizeof(*event) ||
      event->schemaVersion != VDRWEB_HBBTV_PRESENTATION_CHANGED_SCHEMA_V1 ||
      event->frameRevision == 0)
    return false;

  std::size_t sessionIdLength = 0;
  while (sessionIdLength < sizeof(event->sessionId) &&
         event->sessionId[sessionIdLength] != '\0')
    ++sessionIdLength;
  if (sessionIdLength == 0 ||
      sessionIdLength >= sizeof(event->sessionId))
    return false;

  return controlPlane_.PublishHbbtvPresentationChanged(
      std::string(event->sessionId, sessionIdLength),
      event->frameRevision);
}

bool cPluginSuiteBridge::Initialize(void)
{
  if (!lifecycle_.Initialize()) {
    esyslog(
        "suitebridge: lifecycle event=initialize result=rejected state=%s",
        lifecycle_.StateName());
    return false;
  }

  isyslog(
      "suitebridge: lifecycle event=initialize result=accepted state=%s version=%s",
      lifecycle_.StateName(),
      SuiteBridgePluginIdentity::Version);

  for (const auto &capability : SuiteBridgeCapabilities::All()) {
    isyslog(
        "suitebridge: capability schema=%u id=%s state=%s",
        SuiteBridgeCapabilities::SchemaVersion(),
        capability.id,
        SuiteBridgeCapabilities::StateName(capability.state));
  }

  isyslog(
      "suitebridge: native-operation=vdr.native.probe schema=1 side-effect=none mutations=disabled provider=suitebridge");
  isyslog(
      "suitebridge: native-operation=vdr.live.stream schema=1 transport=private-unix-stream receiver=bounded provider=suitebridge public-endpoint=none");
  isyslog(
      "suitebridge: native-read=legacy-osd.frame schema=1 provider=suitebridge transport=private-svdrp representation=semantic public-endpoint=none input=allowlisted");
  isyslog(
      "suitebridge: native-read=broadcast.teletext.page schema=1 provider=osdteletext transport=in-process-service public-endpoint=none");
  isyslog(
      "suitebridge: native-read=broadcast.hbbtv.discovery schema=1 provider=vdr-plugin-web transport=in-process-service public-endpoint=none");
  isyslog(
      "suitebridge: native-operation=broadcast.hbbtv.runtime schema=1 provider=vdr-plugin-web transport=in-process-service public-endpoint=none input=allowlisted");
  isyslog(
      "suitebridge: native-operation=vdr.timer.create schema=1 side-effect=timer-create mutations=enabled execution=enabled provider=suitebridge acceptance=required");
  isyslog(
      "suitebridge: native-operation=vdr.timer.delete schema=1 side-effect=timer-delete mutations=enabled execution=enabled provider=suitebridge acceptance=required");
  isyslog(
      "suitebridge: native-operation=vdr.timer.update schema=1 side-effect=timer-update mutations=enabled execution=enabled provider=suitebridge acceptance=required");
  isyslog(
      "suitebridge: native-operation=vdr.timer.toggle schema=1 side-effect=timer-toggle mutations=enabled execution=enabled provider=suitebridge acceptance=required");
  isyslog(
      "suitebridge: native-operation=vdr.recording.marks.modify schema=1 side-effect=recording-marks-modify mutations=enabled execution=enabled provider=suitebridge acceptance=required");
  isyslog(
      "suitebridge: native-operation=vdr.recording.cut schema=1 side-effect=recording-cut mutations=enabled execution=enabled provider=suitebridge acceptance=required");
  return true;
}

bool cPluginSuiteBridge::Start(void)
{
  if (!lifecycle_.Start()) {
    esyslog(
        "suitebridge: lifecycle event=start result=rejected state=%s",
        lifecycle_.StateName());
    return false;
  }

  statusMonitor_.Activate();

  if (!controlPlane_.Start(
          [this](
              SuiteBridgeControlPlane::Operation operation,
              const std::string &payload) {
            using Operation = vdrsuite::agent::control::Operation;
            auto split = [](const std::string &value) {
              std::vector<std::string> fields;
              std::size_t start = 0;
              while (true) {
                const std::size_t end = value.find('\n', start);
                fields.push_back(value.substr(
                    start,
                    end == std::string::npos
                        ? std::string::npos
                        : end - start));
                if (end == std::string::npos) break;
                start = end + 1;
              }
              return fields;
            };

            if (operation == Operation::NativeReplayEvidence) {
              const bool matched=nativeReplayEvidence_.consume(payload);
              return SuiteBridgeCommandResult{true, matched?900:555,
                  matched?"native_replay_evidence_matched":"native_replay_evidence_unmatched"};
            }
            if (operation == Operation::LiveCapability) {
              if (!payload.empty()) {
                return SuiteBridgeCommandResult{
                    true, 501, "live_capability_payload_invalid"};
              }
              return liveCapability_.Handle("NLCAP", "1");
            }
            if (operation == Operation::NativeProbeCapability) {
              if (!payload.empty()) {
                return SuiteBridgeCommandResult{
                    true, 501, "native_probe_capability_payload_invalid"};
              }
              return nativeProbe_.Handle(
                  "NCAP",
                  "1",
                  [this]() {
                    return statusMonitor_.CaptureSnapshot().MonitorActive();
                  });
            }
            if (operation == Operation::CapabilityDiscovery) {
              if (!payload.empty()) {
                return SuiteBridgeCommandResult{
                    true, 501, "capability_discovery_payload_invalid"};
              }
              const SuiteBridgeCapabilityDiscoveryReply reply(
                  "CAPS",
                  "1",
                  SuiteBridgePluginIdentity::Name,
                  SuiteBridgePluginIdentity::Version);
              return SuiteBridgeCommandResult{
                  true,
                  reply.ReplyCode(),
                  reply.HasPayload()
                      ? std::string(reply.Data())
                      : std::string()};
            }
            if (operation == Operation::OsdSnapshot) {
              if (!payload.empty()) {
                return SuiteBridgeCommandResult{
                    true, 501, "osd_snapshot_payload_invalid"};
              }
              const SuiteBridgeOsdSnapshot snapshot =
                  statusMonitor_.CaptureOsdSnapshot();
              const SuiteBridgeOsdSnapshotPayload response(snapshot);
              if (!response.Complete()) {
                return SuiteBridgeCommandResult{
                    true,
                    451,
                    "Suite bridge OSD snapshot payload unavailable"};
              }
              return SuiteBridgeCommandResult{
                  true, 900, std::string(response.Data())};
            }

            if (operation == Operation::HbbtvDiscovery) {
              return hbbtvCommand_.Handle(
                  "HBBAPPS",
                  payload.c_str());
            }
            if (operation == Operation::HbbtvRuntime) {
              return hbbtvCommand_.Handle(
                  "HBBRUN",
                  payload.c_str());
            }
            if (operation == Operation::HbbtvPresentation) {
              return hbbtvCommand_.Handle(
                  "HBBPRES",
                  payload.c_str());
            }
            if (operation == Operation::HbbtvMedia) {
              return hbbtvCommand_.Handle(
                  "HBBMEDIA",
                  payload.c_str());
            }

            if (operation == Operation::WeatherSnapshot) {
              return ReadSuiteBridgeWeatherSnapshot(
                  payload,
                  [](const char *id, void *data) {
                    auto *provider = cPluginManager::GetPlugin("weatherforecast");
                    return provider && provider->Service(id, data);
                  });
            }
            if (operation == Operation::MusicSnapshot) {
              return ReadSuiteBridgeMusicSnapshot(
                  payload,
                  [](const char *id, void *data) {
                    auto *provider = cPluginManager::GetPlugin("mp3");
                    return provider && provider->Service(id, data);
                  });
            }

            if (operation == Operation::TeletextCapability) {
              return teletextCommand_.Handle(
                  "TTXC",
                  payload.c_str());
            }
            if (operation == Operation::TeletextPage) {
              return teletextCommand_.Handle(
                  "TTXP",
                  payload.c_str());
            }

            if (operation == Operation::EpgMetadata) {
              return SuiteBridgeEpgCommandHandler::HandleMetadata(
                  "META",
                  payload.c_str());
            }
            if (operation == Operation::EpgArtwork) {
              return SuiteBridgeEpgCommandHandler::HandleArtwork(
                  "ARTW",
                  payload.c_str());
            }
            if (operation == Operation::RecordingMetadata) {
              return SuiteBridgeRecordingMetadataCommand::Handle(
                  "RMETA",
                  payload.c_str());
            }
            if (operation == Operation::EpgTypeSnapshot) {
              return SuiteBridgeEpgCommandHandler::HandleTypeSnapshot(
                  "ETYPES",
                  payload.c_str());
            }

            if (operation == Operation::SearchTimerCasCapability ||
                operation == Operation::SearchTimerCasObserve ||
                operation == Operation::SearchTimerCasExecute) {
              // Only the private SO_PEERCRED-checked control plane carries
              // native search identities and one-shot CAS requests.
              return searchCasControl_.Handle(operation, payload);
            }

            const auto fields = split(payload);
            if (operation == Operation::OsdInput) {
              if (fields.size() != 10) {
                return SuiteBridgeCommandResult{
                    true, 501, "osd_input_payload_invalid"};
              }
              std::ostringstream option;
              option << "1 " << fields[0] << ' ' << fields[1] << ' '
                     << fields[2] << ' ' << fields[3] << ' ' << fields[4]
                     << ' ' << fields[5] << ' ' << fields[6] << ' '
                     << fields[7] << ' ' << fields[8] << ' ' << fields[9];
              return osdInput_.Handle(
                  "OSDINPUT",
                  option.str().c_str(),
                  statusMonitor_.CaptureOsdSnapshot());
            }
            if (operation == Operation::NativeProbeExecute) {
              if (fields.size() != 12) {
                return SuiteBridgeCommandResult{
                    true, 501, "native_probe_execute_payload_invalid"};
              }
              std::ostringstream option;
              option << "EXEC vdr-suite-native/1 vdr.native.probe 1 "
                     << fields[0] << ' ' << fields[1] << ' ' << fields[2] << ' '
                     << fields[3] << ' ' << fields[4] << ' ' << fields[5] << ' '
                     << fields[6] << ' ' << fields[7] << ' ' << fields[8] << ' '
                     << fields[9] << ' ' << fields[10] << " 1 " << fields[11];
              return nativeProbe_.Handle(
                  "NPROBE",
                  option.str().c_str(),
                  [this]() {
                    return statusMonitor_.CaptureSnapshot().MonitorActive();
                  });
            }
            if (operation == Operation::NativeProbeReadback) {
              if (fields.size() != 4) {
                return SuiteBridgeCommandResult{
                    true, 501, "native_probe_readback_payload_invalid"};
              }
              std::ostringstream option;
              option << "READ 1 " << fields[0] << ' ' << fields[1] << ' '
                     << fields[2] << ' ' << fields[3];
              return nativeProbe_.Handle(
                  "NPROBE",
                  option.str().c_str(),
                  [this]() {
                    return statusMonitor_.CaptureSnapshot().MonitorActive();
                  });
            }
            std::ostringstream option;
            if (operation == Operation::LiveOpen) {
              const auto liveOptions =
                  vdrsuite::agent::suiteBridgeLiveOpenOptions(fields);
              if (liveOptions.empty()) {
                return SuiteBridgeCommandResult{
                    true, 501, "live_open_payload_invalid"};
              }
              option << liveOptions;
            } else if (
                operation == Operation::LiveStatus ||
                operation == Operation::LiveClose) {
              if (fields.size() != 2) {
                return SuiteBridgeCommandResult{
                    true, 501, "live_lease_payload_invalid"};
              }
              option << (operation == Operation::LiveStatus ? "STATUS" : "CLOSE")
                     << " 1 " << fields[0] << ' ' << fields[1];
            } else {
              return SuiteBridgeCommandResult{};
            }
            return liveSource_.Handle("NLIVE", option.str().c_str());
          },
          [](const std::string &message) {
            isyslog("%s", message.c_str());
          },
          [](const char *id, void *data) {
            auto *provider=cPluginManager::GetPlugin("mp3");
            return provider && provider->Service(id,data);
          })) {
    statusMonitor_.Deactivate();
    (void)lifecycle_.BeginStop();
    (void)lifecycle_.CompleteStop();
    esyslog(
        "suitebridge: control-plane event=start result=rejected path=%s",
        controlPlane_.SocketPath().c_str());
    return false;
  }

  isyslog(
      "suitebridge: control-plane event=start result=accepted transport=af-unix-seqpacket path=%s",
      controlPlane_.SocketPath().c_str());

  isyslog(
      "suitebridge: lifecycle event=start result=accepted state=%s version=%s",
      lifecycle_.StateName(),
      SuiteBridgePluginIdentity::Version);
  return true;
}

void cPluginSuiteBridge::Stop(void)
{
  if (!lifecycle_.BeginStop()) {
    esyslog(
        "suitebridge: lifecycle event=stop-begin result=rejected state=%s version=%s",
        lifecycle_.StateName(),
        SuiteBridgePluginIdentity::Version);
    return;
  }

  if (lifecycle_.State() == SuiteBridgeLifecycleState::Stopping) {
    isyslog(
        "suitebridge: lifecycle event=stop-begin result=accepted state=%s version=%s",
        lifecycle_.StateName(),
        SuiteBridgePluginIdentity::Version);

    controlPlane_.Stop();
    nativeReplayEvidence_.clear();
    musicEventPending_.store(0);
    musicChangeClassifier_.Reset();
    const auto controlMetrics = controlPlane_.SnapshotMetrics();
    isyslog(
        "suitebridge: control-plane event=stop admitted=%llu executed=%llu rejected=%llu overloaded=%llu deadline-expired=%llu critical-high-water=%llu interactive-high-water=%llu external-plugin-high-water=%llu background-provider-high-water=%llu",
        [&]() -> unsigned long long {
            unsigned long long count = 0;
            for (auto value : controlMetrics.admittedByOperation)
              count += value;
            return count;
        }(),
        [&]() -> unsigned long long {
            unsigned long long count = 0;
            for (auto value : controlMetrics.executedByOperation)
              count += value;
            return count;
        }(),
        static_cast<unsigned long long>(controlMetrics.rejected),
        static_cast<unsigned long long>(controlMetrics.overloaded),
        static_cast<unsigned long long>(
            controlMetrics.deadlineExpiredBeforeExecution),
        static_cast<unsigned long long>(
            controlMetrics.queueHighWaterByClass[0]),
        static_cast<unsigned long long>(
            controlMetrics.queueHighWaterByClass[1]),
        static_cast<unsigned long long>(
            controlMetrics.queueHighWaterByClass[2]),
        static_cast<unsigned long long>(
            controlMetrics.queueHighWaterByClass[3]));
    liveSource_.StopAll();
    statusMonitor_.Deactivate();

    if (!lifecycle_.CompleteStop()) {
      esyslog(
          "suitebridge: lifecycle event=stop-complete result=rejected state=%s version=%s",
          lifecycle_.StateName(),
          SuiteBridgePluginIdentity::Version);
      return;
    }
  }

  isyslog(
      "suitebridge: lifecycle event=stop-complete result=accepted state=%s version=%s",
      lifecycle_.StateName(),
      SuiteBridgePluginIdentity::Version);
}

void cPluginSuiteBridge::MainThreadHook(void)
{
  controlPlane_.DispatchWeatherConfig([](const char *id, void *data) {
    auto *provider = cPluginManager::GetPlugin("weatherforecast");
    return provider && provider->Service(id, data);
  });
  controlPlane_.DispatchMusicControl([](const char *id, void *data) {
    auto *provider = cPluginManager::GetPlugin("mp3");
    return provider && provider->Service(id, data);
  });
  controlPlane_.DispatchMusicPlay([](const char *id, void *data) {
    auto *provider = cPluginManager::GetPlugin("mp3");
    return provider && provider->Service(id, data);
  });
  controlPlane_.DispatchMusicEdit([](const char *id, void *data) {
    auto *provider = cPluginManager::GetPlugin("mp3");
    return provider && provider->Service(id, data);
  });
  controlPlane_.DispatchMusicScan([](const char *id, void *data) {
    auto *provider = cPluginManager::GetPlugin("mp3");
    return provider && provider->Service(id, data);
  });
  controlPlane_.DispatchMusicArtwork([](const char *id, void *data) {
    auto *provider = cPluginManager::GetPlugin("mp3");
    return provider && provider->Service(id, data);
  });
  controlPlane_.DispatchMusicCatalog([](const char *id, void *data) {
    auto *provider = cPluginManager::GetPlugin("mp3");
    return provider && provider->Service(id, data);
  });
  statusMonitor_.ObserveRecordingListState();
  if (statusMonitor_.TakeStatusHint() && !controlPlane_.TryPublishStatusChanged())
    statusMonitor_.RetainStatusHint();
  const auto musicPending=musicEventPending_.exchange(0);
  if (musicPending && !controlPlane_.TryPublishMusicChanged((musicPending&2U)!=0))
    musicEventPending_.fetch_or(musicPending);
}

const char *cPluginSuiteBridge::MainMenuEntry(void)
{
  return nullptr;
}

VDRPLUGINCREATOR(cPluginSuiteBridge);
