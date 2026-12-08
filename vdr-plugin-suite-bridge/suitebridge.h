#ifndef VDR_SUITE_BRIDGE_H
#define VDR_SUITE_BRIDGE_H

#include "suitebridge_lifecycle.h"
#include "suitebridge_control_plane.h"
#include "SuiteBridgeNativeReplayEvidence.h"
#include "suitebridge_music_snapshot.h"
#include "suitebridge_epgsearch_native_cas_control.h"
#include "suitebridge_live_capability.h"
#include "suitebridge_live_source.h"
#include "suitebridge_hbbtv_adapter.h"
#include "suitebridge_hbbtv_command.h"
#include "suitebridge_native_probe.h"
#include "suitebridge_osd_input.h"
#include "suitebridge_native_timer_create.h"
#include "suitebridge_native_timer_preview_service.h"
#include "suitebridge_native_timer_create_vdr.h"
#include "suitebridge_native_timer_delete.h"
#include "suitebridge_native_timer_delete_vdr.h"
#include "suitebridge_native_timer_modify.h"
#include "suitebridge_native_timer_modify_vdr.h"
#include "suitebridge_recording_cut.h"
#include "suitebridge_recording_cut_vdr.h"
#include "suitebridge_recording_marks_modify.h"
#include "suitebridge_recording_marks_modify_vdr.h"
#include "suitebridge_status_monitor.h"
#include "suitebridge_teletext_adapter.h"
#include "suitebridge_teletext_command.h"
#include <atomic>

#define MUTE_DEPRECATED_MAINTHREADHOOK
#include <vdr/plugin.h>
#undef MUTE_DEPRECATED_MAINTHREADHOOK

class cPluginSuiteBridge final : public cPlugin {
public:
  cPluginSuiteBridge();
  ~cPluginSuiteBridge() override;

  const char *Version(void) override;
  const char *Description(void) override;

  bool Initialize(void) override;
  bool Start(void) override;
  void Stop(void) override;
  void MainThreadHook(void) override;
  bool Service(const char *Id, void *Data = nullptr) override;

  const char *MainMenuEntry(void) override;
  const char **SVDRPHelpPages(void) override;
  cString SVDRPCommand(
      const char *Command,
      const char *Option,
      int &ReplyCode) override;

private:
  SuiteBridgeLifecycle lifecycle_;
  SuiteBridgeControlPlane controlPlane_;
  vdrsuite::agent::native_replay::EvidenceStore nativeReplayEvidence_;
  SuiteBridgeMusicChangeClassifier musicChangeClassifier_;
  // Bit 1: a change, bit 2: catalog may have changed.
  std::atomic<unsigned> musicEventPending_{0};
  SuiteBridgeEpgsearchCasControl searchCasControl_;
  SuiteBridgeStatusMonitor statusMonitor_;
  SuiteBridgeNativeProbeService nativeProbe_;
  SuiteBridgeOsdInputService osdInput_;
  SuiteBridgeLiveCapabilityService liveCapability_;
  SuiteBridgeLiveSourceService liveSource_;
  SuiteBridgeHbbtvAdapter hbbtvAdapter_;
  SuiteBridgeHbbtvCommandService hbbtvCommand_;
  SuiteBridgeTeletextAdapter teletextAdapter_;
  SuiteBridgeTeletextCommandService teletextCommand_;
  SuiteBridgeNativeTimerCreateVdrMutationCallback nativeTimerCreateVdrMutation_;
  SuiteBridgeNativeTimerCreateService nativeTimerCreate_;
  SuiteBridgeNativeTimerPreviewService nativeTimerPreview_;
  SuiteBridgeNativeTimerDeleteVdrMutationCallback nativeTimerDeleteVdrMutation_;
  SuiteBridgeNativeTimerDeleteService nativeTimerDelete_;
  SuiteBridgeNativeTimerModifyVdrMutationCallback nativeTimerModifyVdrMutation_;
  SuiteBridgeNativeTimerModifyService nativeTimerModify_;
  SuiteBridgeRecordingMarksModifyVdrMutationCallback recordingMarksModifyVdrMutation_;
  SuiteBridgeRecordingMarksModifyService recordingMarksModify_;
  SuiteBridgeRecordingCutVdrMutationCallback recordingCutVdrMutation_;
  SuiteBridgeRecordingCutService recordingCut_;
};

#endif
