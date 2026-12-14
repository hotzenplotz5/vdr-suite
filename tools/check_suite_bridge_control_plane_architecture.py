#!/usr/bin/env python3
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
def read(p): return (ROOT/p).read_text(encoding="utf-8")
protocol=read("core/agent/include/SuiteBridgeControlPlaneProtocol.h")
client_h=read("core/agent/include/SuiteBridgeLocalControlTransport.h")
client_cpp=read("core/agent/src/SuiteBridgeLocalControlTransport.cpp")
server=read("vdr-plugin-suite-bridge/suitebridge_control_plane.cpp")
plugin=read("vdr-plugin-suite-bridge/suitebridge.cpp")
provider_contract=read("vdr-plugin-suite-bridge/suitebridge_hbbtv_provider_contract.h")
daemon_runtime=read("core/daemon/src/DaemonRuntime.cpp")
daemon_hbbtv_events=read("core/daemon/src/DaemonRuntimeHbbtvEvents.cpp")
daemon_init=read("core/daemon/src/DaemonRuntimeInitialization.cpp")
daemon_shutdown=read("core/daemon/src/DaemonRuntimeShutdown.cpp")
change_feed=read("core/vdr/src/SnapshotChangeFeedService.cpp")
runtime=read("core/daemon/src/RecordingMediaHttpRuntime.cpp")
agent_main=read("apps/agent/main.cpp")
daemon_context=read("core/daemon/include/BackendRuntimeContext.h")
daemon_backend=read("core/daemon/src/DaemonRuntimeBackendContext.cpp")
epg_worker=read("core/daemon/src/DaemonRuntimeEpgCache.cpp")
server_h=read("vdr-plugin-suite-bridge/suitebridge_control_plane.h")
recording_context=read("core/daemon/include/BackendRuntimeContext.h")
timer_create=read("core/agent/src/SuiteBridgeSvdrpNativeTimerCreateTransport.cpp")
timer_delete=read("core/agent/src/SuiteBridgeSvdrpNativeTimerDeleteTransport.cpp")
timer_modify=read("core/agent/src/SuiteBridgeSvdrpNativeTimerModifyTransport.cpp")
marks_read=read("core/agent/src/SuiteBridgeSvdrpRecordingMarksTransport.cpp")
marks_modify=read("core/agent/src/SuiteBridgeSvdrpRecordingMarksModifyTransport.cpp")
cut_read=read("core/agent/src/SuiteBridgeSvdrpRecordingCutStateTransport.cpp")
cut_mutation=read("core/agent/src/SuiteBridgeSvdrpRecordingCutTransport.cpp")
tmpfiles=read("packaging/systemd/vdr-suite-live.conf")
for marker in ("ProtocolMajor = 1","MaximumRequestPayloadBytes","MaximumResponsePayloadBytes","LiveCapability = 1","LiveOpen = 2","LiveStatus = 3","LiveClose = 4","NativeProbeCapability = 5","NativeProbeExecute = 6","NativeProbeReadback = 7","CapabilityDiscovery = 8","OsdSnapshot = 9","OsdInput = 10","HbbtvDiscovery = 11","HbbtvRuntime = 12","HbbtvPresentation = 13","HbbtvMedia = 14","TeletextCapability = 15","TeletextPage = 16","EpgMetadata = 17","EpgArtwork = 18","RecordingMetadata = 19","EpgTypeSnapshot = 20","SearchTimerCasCapability = 21","SearchTimerCasObserve = 22","SearchTimerCasExecute = 23","HbbtvPresentationSubscribe = 24","StatusSubscribe = 25","MusicSnapshot = 26","MusicSubscribe = 27","MusicCatalogQuery = 28","MusicPlaybackControl = 29","MusicCatalogPlay = 30","MusicCatalogArtwork = 31","MusicCatalogEdit = 32","MusicCatalogScan = 33","NativeReplayEvidence = 34","WeatherSnapshot = 35","WeatherConfigUpdate = 36","CriticalControl = 1","InteractiveControlRead = 2","ExternalPluginInteractive = 3","BackgroundProvider = 4","DeadlineExpired","Overloaded"):
    if marker not in protocol: raise SystemExit(f"control-plane protocol missing {marker}")
for marker in ("AF_UNIX","SOCK_SEQPACKET","SO_PEERCRED","queues_[lane].size() < queueCapacity_[lane]","ServiceClass::CriticalControl","ServiceClass::InteractiveControlRead","ServiceClass::ExternalPluginInteractive","ServiceClass::BackgroundProvider","deadline_expired_at_admission","deadline_expired_before_execution","queue_full","presentationEventLoop","PublishHbbtvPresentationChanged","MSG_DONTWAIT"):
    if marker not in server: raise SystemExit(f"control-plane server missing {marker}")
for forbidden in ("AF_INET","SOCK_STREAM","runSvdrp","callPlugin","executeNative"):
    if forbidden in server: raise SystemExit(f"control-plane server contains forbidden marker {forbidden}")
for marker in ("Operation::SearchTimerCasCapability",
               "Operation::SearchTimerCasObserve",
               "Operation::SearchTimerCasExecute",
               "searchCasControl_.Handle"):
    if marker not in plugin:
        raise SystemExit(f"native SearchTimer CAS private control-plane missing {marker}")
for marker in ("discoverSearchTimerCas", "observeSearchTimerCas",
               "executeSearchTimerCas"):
    if marker not in client_cpp:
        raise SystemExit(f"native SearchTimer CAS Agent transport missing {marker}")
if "SuiteBridgeTransportStatus::Unavailable" not in client_h: raise SystemExit("compatibility fallback must be pre-dispatch Unavailable-only")
if "SuiteBridgeLocalControlTransport" not in runtime or "SuiteBridgePrioritizedLiveTransport" not in runtime: raise SystemExit("Live runtime not wired to dedicated transport")
if "SuiteBridgeSvdrpTransport" not in runtime: raise SystemExit("SVDRP compatibility transport unexpectedly removed")
if "controlPlane_.Start" not in plugin or "controlPlane_.Stop" not in plugin: raise SystemExit("plugin lifecycle wiring missing")
for marker in ("Operation::NativeProbeCapability","Operation::NativeProbeExecute","Operation::NativeProbeReadback","nativeProbe_.Handle"):
    if marker not in plugin: raise SystemExit(f"native probe plugin control-plane wiring missing {marker}")
for marker in ("SuiteBridgePrioritizedNativeProbeTransport","SuiteBridgeLocalControlTransport","setBackendAgentNativeProbeTransport(nativeTransport.get())"):
    if marker not in agent_main: raise SystemExit(f"native probe Agent control-plane wiring missing {marker}")
for marker in ("SuiteBridgePrioritizedLocalTransport","SuiteBridgePrioritizedLegacyOsdInputTransport","osdReadTransport","osdInputTransport"):
    if marker not in agent_main: raise SystemExit(f"Legacy OSD local-control wiring missing {marker}")
for marker in ("Operation::CapabilityDiscovery","Operation::OsdSnapshot","Operation::OsdInput","SuiteBridgeOsdSnapshotPayload","osdInput_.Handle"):
    if marker not in plugin: raise SystemExit(f"Legacy OSD plugin local-control wiring missing {marker}")
for marker in ("Operation::HbbtvDiscovery","Operation::HbbtvRuntime","Operation::HbbtvPresentation","Operation::HbbtvMedia","hbbtvCommand_.Handle","VDRWEB_SERVICE_HBBTV_PRESENTATION_CHANGED_V1","PublishHbbtvPresentationChanged"):
    if marker not in plugin: raise SystemExit(f"HbbTV plugin local-control wiring missing {marker}")
for marker in ("request.operation == Operation::HbbtvPresentationSubscribe", "presentationEventSubscribers_.push_back", "hbbtv_presentation_subscribed"):
    if marker not in server: raise SystemExit(f"HbbTV presentation SSE subscription missing {marker}")
for marker in (
    "r.operation==SuiteBridgeHbbtvRuntimeOperation::Input",
    "return compatibility_.controlHbbtv(r);",
):
    if marker not in client_cpp:
        raise SystemExit(f"HbbTV INPUT exact SVDRP selection missing {marker}")
for marker in ("SuiteBridgePrioritizedHbbtvTransport","SuiteBridgeHbbtvTransportStatus::Unavailable"):
    if marker not in client_h: raise SystemExit(f"HbbTV prioritized local-control transport missing {marker}")
for marker in ("hbbtvLocalControlTransport","hbbtvTransport","effectiveHbbtvTransport"):
    if marker not in daemon_context: raise SystemExit(f"HbbTV daemon context wiring missing {marker}")
for marker in ("SuiteBridgeLocalControlTransportConfig","SuiteBridgePrioritizedHbbtvTransport","hbbtvLocalControlTransport"):
    if marker not in daemon_backend: raise SystemExit(f"HbbTV daemon local-control construction missing {marker}")
for marker in ("Operation::TeletextCapability","Operation::TeletextPage","teletextCommand_.Handle"):
    if marker not in plugin: raise SystemExit(f"Teletext plugin local-control wiring missing {marker}")
for marker in ("SuiteBridgePrioritizedTeletextTransport","SuiteBridgeTeletextTransportStatus::Unavailable"):
    if marker not in client_h: raise SystemExit(f"Teletext prioritized local-control transport missing {marker}")
for marker in ("teletextTransport","SuiteBridgePrioritizedTeletextTransport"):
    if marker not in daemon_context: raise SystemExit(f"Teletext daemon context wiring missing {marker}")
for marker in ("SuiteBridgePrioritizedTeletextTransport","teletextTransport"):
    if marker not in daemon_backend: raise SystemExit(f"Teletext daemon local-control construction missing {marker}")
for marker in ("Operation::EpgMetadata","Operation::EpgArtwork","Operation::RecordingMetadata","Operation::EpgTypeSnapshot","SuiteBridgeEpgCommandHandler::HandleMetadata","SuiteBridgeEpgCommandHandler::HandleArtwork","SuiteBridgeEpgCommandHandler::HandleTypeSnapshot","SuiteBridgeRecordingMetadataCommand::Handle"):
    if marker not in plugin: raise SystemExit(f"background provider plugin wiring missing {marker}")
for marker in ("SuiteBridgePrioritizedArtworkTransport","SuiteBridgePrioritizedMetadataTransport","SuiteBridgePrioritizedRecordingMetadataTransport","SuiteBridgePrioritizedEpgTypeSnapshotTransport"):
    if marker not in client_h: raise SystemExit(f"background provider local transport missing {marker}")
if "SuiteBridgeReadTransportStatus::Unavailable" not in client_cpp:
    raise SystemExit("background provider fallback must be pre-dispatch Unavailable-only")
if "VdrRecordingNativeIdentity::isValidKey(recordingKey)" not in client_cpp:
    raise SystemExit("RMETA local transport must validate the canonical 32-byte Recording identity contract")
if "recordingKey.size()!=64" in client_cpp:
    raise SystemExit("RMETA local transport contains stale 64-byte Recording identity validation")
for marker in ("providerLocalControlTransport","epgArtworkTransport","epgMetadataTransport","recordingMetadataTransport","epgTypeSnapshotTransport"):
    if marker not in daemon_context: raise SystemExit(f"background provider daemon context wiring missing {marker}")
for marker in ("SuiteBridgePrioritizedArtworkTransport","SuiteBridgePrioritizedMetadataTransport","SuiteBridgePrioritizedRecordingMetadataTransport","SuiteBridgePrioritizedEpgTypeSnapshotTransport","providerLocalControlTransport"):
    if marker not in daemon_backend: raise SystemExit(f"background provider daemon construction missing {marker}")
if "OperationCount = 36" not in server_h:
    raise SystemExit("control-plane metrics must cover the 36 registered operations")
for content, marker in ((plugin, "ReadSuiteBridgeMusicSnapshot"), (client_cpp, "Operation::MusicSnapshot"),
                        (plugin, "MP3-Event-v1"), (plugin, "TryPublishMusicChanged"),
                        (server, "Operation::MusicSubscribe"), (client_cpp, "Operation::MusicSubscribe"),
                        (plugin, "MP3-CatalogResult-v1"), (plugin, "DispatchMusicCatalog"),
                        (server, "Operation::MusicCatalogQuery"), (client_cpp, "Operation::MusicCatalogQuery"),
                        (plugin, "DispatchMusicControl"), (server, "Operation::MusicPlaybackControl"),
                        (client_cpp, "Operation::MusicPlaybackControl"), (plugin, "DispatchMusicPlay"),
                        (plugin, "MP3-CatalogPlayResult-v1"), (server, "Operation::MusicCatalogPlay"),
                        (client_cpp, "Operation::MusicCatalogPlay"), (plugin, "DispatchMusicArtwork"),
                        (plugin, "MP3-CatalogArtworkResult-v1"), (server, "Operation::MusicCatalogArtwork"),
                        (client_cpp, "Operation::MusicCatalogArtwork"), (plugin, "DispatchMusicEdit"),
                        (plugin, "MP3-CatalogEditResult-v1"), (server, "Operation::MusicCatalogEdit"),
                        (client_cpp, "Operation::MusicCatalogEdit"), (plugin, "DispatchMusicScan"),
                        (server, "Operation::MusicCatalogScan"), (client_cpp, "Operation::MusicCatalogScan")):
    if marker not in content:
        raise SystemExit(f"Music snapshot control-plane wiring missing {marker}")
for marker in ("startHbbtvPresentationEvents", "stopHbbtvPresentationEvents", "HbbtvPresentationSubscribe"):
    if marker not in client_h and marker not in client_cpp:
        raise SystemExit(f"HbbTV presentation event client missing {marker}")
for marker in ("VdrWebHbbtvPresentationChangedV1", "VDRWEB_SERVICE_HBBTV_PRESENTATION_CHANGED_V1"):
    if marker not in provider_contract:
        raise SystemExit(f"HbbTV provider event contract missing {marker}")
for marker in ("publishPendingHbbtvPresentationChanges", "HbbtvPresentationChanged"):
    if marker not in daemon_hbbtv_events:
        raise SystemExit(f"HbbTV SSE change publication missing {marker}")
if "startHbbtvPresentationEvents" not in daemon_init or "stopHbbtvPresentationEvents" not in daemon_shutdown:
    raise SystemExit("HbbTV presentation event client lifecycle wiring missing")
if '"hbbtvPresentation"' not in change_feed:
    raise SystemExit("HbbTV presentation SSE domain missing")
if "epgTypeSnapshotTransport->requestEpgTypeSnapshot" not in epg_worker:
    raise SystemExit("productive ETYPES worker must use prioritized local control transport")
if "suiteBridgeTransport->requestEpgTypeSnapshot" in epg_worker:
    raise SystemExit("productive ETYPES worker must not call SVDRP transport directly")

# ADR-0064 closeout: native mutations and the coupled Recording editing
# read/mutation family intentionally remain on the common typed SVDRP path.
# Do not split these onto a local worker without a new operation-specific
# concurrency/replay proof and a deliberate guard update.
for retained in (
    "NativeTimerCreate",
    "NativeTimerDelete",
    "NativeTimerModify",
    "RecordingMarksRead",
    "RecordingMarksModify",
    "RecordingCutState",
    "RecordingCut",
):
    if retained in protocol:
        raise SystemExit(
            f"retained SVDRP family leaked into local operation registry: {retained}"
        )
for retained_wire in ("NTCREATE", "NTDEL", "NTMOD", "NMARKS", "NCUT", "RMARKS", "RCUT"):
    if retained_wire in client_cpp or retained_wire in plugin:
        raise SystemExit(
            f"retained SVDRP family leaked into local transport dispatch: {retained_wire}"
        )
for content, wire in (
    (timer_create, "PLUG suitebridge NTCREATE "),
    (timer_delete, "PLUG suitebridge NTDEL "),
    (timer_modify, "PLUG suitebridge NTMOD "),
    (marks_read, "PLUG suitebridge RMARKS "),
    (marks_modify, "PLUG suitebridge NMARKS "),
    (cut_read, "PLUG suitebridge RCUT "),
    (cut_mutation, "PLUG suitebridge NCUT "),
):
    if wire not in content:
        raise SystemExit(f"retained typed SVDRP transport missing: {wire}")
for method in ("ensureRecordingMarksResolver()", "ensureRecordingCutStateResolver()"):
    start=recording_context.find(method)
    if start < 0:
        raise SystemExit(f"Recording editing resolver boundary missing: {method}")
    end=recording_context.find("\n    }", start)
    if end < 0 or "*suiteBridgeTransport" not in recording_context[start:end]:
        raise SystemExit(
            f"Recording editing read must remain on shared SVDRP transport: {method}"
        )
for marker in (
    "SuiteBridgeNativeTimerCreateTransport",
    "SuiteBridgeNativeTimerDeleteTransport",
    "SuiteBridgeNativeTimerModifyTransport",
    "SuiteBridgeRecordingMarksModifyTransport",
    "SuiteBridgeRecordingCutTransport",
):
    if marker not in agent_main:
        raise SystemExit(f"retained Agent SVDRP mutation adapter missing {marker}")

if "MaximumResponsePayloadBytes = 131072" not in protocol:
    raise SystemExit("control-plane response bound must cover bounded OSD snapshot")
if "d /run/vdr/vdr-suite-control 0700 vdr vdr -" not in tmpfiles: raise SystemExit("private runtime directory not packaged")
print("SuiteBridge control-plane architecture checks passed")
