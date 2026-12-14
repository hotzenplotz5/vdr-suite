# MLD.8 – Independent Live-TV (distribution-independent)

Status 13.12.2026: **MLD.8.0 source evaluation complete for the inspected
path; implementation and real-device acceptance open.** Baseline
`6d21aba7a95be4fe2da457b2d1b13a00dc7e8126`. This is a follow-up to the existing Phase 65 media vertical,
not a new streaming architecture, a reopening of accepted historical
Phase 65.B, or a new general Phase 70. [MLD workstream](mld-6.6-integration.md).

## Product goal and invariants

Local VDR/SuiteOSD stays on ARD while Web, Samsung or VIDAA can watch ZDF
or another authorized channel, provided native DVB resources permit it.
An explicit local Remote/OSD control action remains a local action.
A streaming start/stop or zap must not perform an implicit local channel
switch, interrupt local replay, scale the TV output, or stop another
client. Running recordings have priority. Same-multiplex sharing is
permitted only as VDR and the actual hardware/CAM permit. No fixed
one-tuner-per-session model or second tuner scheduler.

Use the existing MediaSession / MediaRoute / ProviderStreamLease /
MediaAccessGrant / Gateway / Agent and media-adaptation boundary from
[ADR-0046](../adr/ADR-0046-streaming-gateway-media-session-boundary.md),
[ADR-0053](../adr/ADR-0053-client-playback-engine-media-adaptation-strategy.md)
and [Phase 65.B](../development/phase-65-live-tv-closeout.md).
No extra service, database, HTTP media API, public Streamdev URL,
authorization model, polling loop, permissions or VDR patch.

## MLD.8.0 — verified current source

| Owner | Current behavior and consequence |
| --- | --- |
| [Web Live-TV](../../web/frontend/live-tv-view.js) | `startChannel` -> `createPlayback` -> existing `createLivePanel`; replacement uses the previous browser session ID. `synchronizePlaybackState` reads the browser playback shell snapshot, not the physical VDR current channel. No local RemoteAction is needed for normal streaming. |
| [LiveMediaSessionController](../../api/rest/src/LiveMediaSessionController.cpp) | Authoritative provider preparation, explicit replacement with matching backend/resource/actor, existing issuance and provisioning. Device create refuses browser-style replacement. |
| [Public Device Live-TV](../../api/device-live-tv-playback.md) | Existing authorized /api/v1 live-playback-sessions create/get/stop and per-device ownership; same controller/runtime. Do not send legacy RemoteAction on behalf of playback. Actual Samsung/VIDAA client behavior and transport acceptance remain independent. |
| [LiveMediaSessionRuntime](../../core/daemon/src/LiveMediaSessionRuntime.cpp) | Per-session workspace, provider open, existing worker/probe/adaptation, active map keyed by session ID, stop/reap/cleanup. Does not itself tune a physical TV. Independent native source can reuse it without a second player. |
| [Agent authority](../../core/agent/src/BackendAgentLiveProviderAuthority.cpp) / [header](../../core/agent/include/BackendAgentLiveProviderAuthority.h) | Currently requires suitebridge provider for vdr.live / vdr.live.stream. `currentChannel` means an enabled channel exists in the fresh channel inventory, not that it is displayed locally. Generation/provider/channel-observation fencing must stay intact. Check status handling under unrelated channel-observation revisions; do not weaken actual stale identity protection. |
| [Agent transport](../../core/agent/src/BackendAgentLiveProviderRuntime.cpp) / [request](../../core/agent/include/SuiteBridgeLiveSourceTransport.h) | Open carries lease ID, channel ID, plugin-instance epoch, checks reply channel/socket/epoch/receiver. No independent-vs-local mode. |
| [SuiteBridge NLCAP](../../vdr-plugin-suite-bridge/suitebridge_live_capability.h) | Schema 1 advertises suitebridge:local, vdr.live.stream, providerGeneration=1, capabilityRevision=1; not evidence of independent tuning. |
| [SuiteBridge NLIVE](../../vdr-plugin-suite-bridge/suitebridge_live_source.h) | **Root cause:** Session::Attach calls Channels->SwitchTo(channel->Number()) and attaches to cDevice::ActualDevice(). This intentionally invokes the same native local LiveView=true path as SVDRP CHAN. LiveReceiver uses LIVEPRIORITY. Multiple sockets and a maximum of four sessions already exist but different channel requests can disturb the local view or each other. Four session slots are not four tuners. |
| [Status monitor](../../vdr-plugin-suite-bridge/suitebridge_status_monitor.cpp) | ChannelSwitch currently counts both LiveView=true and false. Verify that native background tuning does not get interpreted downstream as a physical channel change or cause redundant cache refreshes; no blanket removal of existing status notifications. |
| [HbbTV session service](../../core/daemon/src/HbbtvApplicationSessionService.cpp) / [SuiteBridge adapter](../../vdr-plugin-suite-bridge/suitebridge_hbbtv_adapter.cpp) | Existing application context, actor/clientContext ownership and runtime lookup by backend; actual broadcast application/presentation service via web plugin. Ownership does not itself prove independent browser/runtime/output planes. Browser playback shell initiates availability and ends its own HbbTV session on replacement. Exact web-plugin runtime and local output coupling still need separate source and hardware checks. |

## Native receiver versus Streamdev

VDR 2.8.4 upstream [device.h](https://github.com/vdr-projects/vdr/blob/2.8.4/device.h),
[device.c](https://github.com/vdr-projects/vdr/blob/2.8.4/device.c),
[receiver.h](https://github.com/vdr-projects/vdr/blob/2.8.4/receiver.h),
[config.h](https://github.com/vdr-projects/vdr/blob/2.8.4/config.h):

- `cDevice::GetDevice(channel, priority, false, true)` is a query
  (no actual CAM reassignment or receiver detachment according to the
  API); non-query GetDevice can detach receivers or reassign a CAM.
  A query is not a reservation. Do not blindly replace SwitchTo with
  GetDevice followed by SwitchChannel and claim non-preemption.
- `device->SwitchChannel(channel, false)` is a native background
  tuning operation, not a local live switch. `IsTunedToTransponder`,
  `ProvidesChannel`, `ActualDevice`, `PrimaryDevice`, receiving
  priority, occupancy and CAM constraints matter. Keep local replay and
  output untouched, even when the primary device is not ActualDevice.
- Negative receiver priority allows VDR to detach a background receiver
  for local viewing/recording. Existing LIVEPRIORITY=0 is not the
  independent-stream policy. Select and verify a background priority
  below local transfer and recording priority; no forced detachment.
  On preemption report the existing lease terminal state and clean up.
- Reuse already tuned compatible transport when possible; otherwise
  select a free eligible device, reject an unavailable channel without
  retuning an occupied local device. Encrypted/CAM, bonded and unusual
  device cases need native selection and real verification, not an
  assumption that same frequency alone proves availability.

Streamdev source checked at
[`f1e0353267fa519a13a148b895b8612194b0b020`](https://github.com/vdr-projects/vdr-plugin-streamdev/tree/f1e0353267fa519a13a148b895b8612194b0b020):
[server/livestreamer.c](https://github.com/vdr-projects/vdr-plugin-streamdev/blob/f1e0353267fa519a13a148b895b8612194b0b020/server/livestreamer.c)
uses GetDevice and SwitchChannel(false), explicitly considers local
Live-TV use. [README](https://github.com/vdr-projects/vdr-plugin-streamdev/blob/f1e0353267fa519a13a148b895b8612194b0b020/README)
and [server/setup.c](https://github.com/vdr-projects/vdr-plugin-streamdev/blob/f1e0353267fa519a13a148b895b8612194b0b020/server/setup.c)
show configurable HTTP priority (default 0, negative protects local TV)
and suspension behavior. Thus Streamdev is a useful reference and
possible private alternative provider, not an automatic guarantee of
non-interference. Actual installed MLD/yaVDR Streamdev configuration and
version not checked. There is no Streamdev implementation path in the
inspected current live provider; the accepted ADR permits one if needed.
**Recommendation:** extend the existing SuiteBridge native receiver
instead of adding a second productive provider for this first slice.
Reuse the existing conditioned TS/socket/worker/gateway, preserving the
single socket consumer. Do not copy Streamdev code.

## MLD.8.1 – private transport separation (source implementation)

The existing Agent now carries a typed local-view/independent intent.
Both production local control and SVDRP compatibility transport preserve
it: three fields / NLIVE OPEN 1 are historical local-view semantics;
four fields with independent / NLIVE OPEN 2 ... independent cannot
be downgraded to OPEN 1. Old native handlers reject the new shape; the
MLD.8.1 handler returned the bounded unsupported result before any socket
or receiver action. Successful independent OPEN and STATUS require mode
evidence as well as existing channel/epoch/receiver checks. No independent
capability is advertised yet. MLD.8.1 preserved local-view behavior until client activation. No new public
endpoint or permission. Regression tests cover both wire paths, fallback
and bounded rejection; CI and native hardware acceptance are separate.

## MLD.8.3 – browser activation

Browser Live CREATE and replacement now select Independent in
LiveMediaSessionController. The Device entry point retains LocalView.
The mode comes from the existing server entry point, never a request field.
The browser still uses its playback shell and its own previous session ID.
An explicit remote command still controls the physical VDR. HbbTV output
is separate and remains unverified.

Deploy a matching Agent and SuiteBridge with MLD.8.2 support before
enabling the new Core. A legacy rejection or unavailable receiver fails
the browser request without a local tuning retry. As before, a replacement
may already have stopped the requesting browser's previous session when
the new receiver fails. Other leases are not replacement targets.

Run `make test-phase65-live-media-session-runtime` for controller routing,
legacy rejection, device compatibility, independent OPEN/STATUS and cleanup.
On hardware verify local ARD plus browser ZDF, a second browser, an active
recording, receiver exhaustion and explicit Remote commands separately.

## MLD.8.4.1–4 – independent station with one HbbTV browser

1. The web integration already routes remote geometry away from the native
   output (vdrsuite7). CEF a3b896f InsertChannel stops video on a station
   change. Remotetranscode e129daa indexes handlers by callback endpoint
   and retains currentStreamId. Neither implies concurrent applications.
2. SuiteBridge registers the attached device and station with the optional
   web service. The web filter reads PAT/PMT/AIT on that multiplex.
   Discovery revisions and reference counts are per station. The last
   receiver release drops the application list.
3. [Web integration](https://github.com/hotzenplotz5/vdr-plugin-web/tree/work/hbbtv-upstream-sync-20261210)
   vdrsuite8 validates the queued session and application against discovery
   before launching the requested channel. A native application takes
   precedence. A second owner gets busy.
4. During remote ownership a physical zap cannot publish a replacement
   channel into CEF. The existing remote TS and presentation stores keep
   ownership through close. Native launch restores the local station.
   No browser API, CEF protocol or transcoder deployment change.

See [package and hardware checks](../hbbtv-installation.md). Concurrent
HbbTV applications (8.4.5–6) remain out of scope.

## MLD.8.1–8.6 — implementation order

| Slice | Target and acceptance |
| --- | --- |
| MLD.8.1 | Separate independent playback from explicit local remote actions in existing provider request/transport. Preserve old local-control behavior where explicitly intended, no silent fallback to a local channel switch for an independent request against an older plugin. Review version/capability negotiation and status/error mapping within existing contracts. No new public client endpoint. |
| MLD.8.2 | Native selection/attachment in SuiteBridge: prove same-multiplex sharing, safe free-device tuning, negative-priority receiver and no forced displacement of local TV, replay or recordings. Query alone is not a lease; verify native attachment, race/failure cleanup and terminal/preemption behavior. Existing socket/lease/session lifetime remains owner. Compile against VDR 2.8.3/2.8.4. |
| MLD.8.3 | Web streaming path uses independent mode by default once the compatible provider is installed. Preserve explicit Remote/OSD controls, per-session browser channel state, actor/backend grants, replacement, playback profile and errors. A failed request must not disturb another client or physical TV. No new frontend polling. |
| MLD.8.4 | Separate HbbTV application channel/ownership and presentation geometry from physical TV output. Trace actual web plugin/CEF/remote-transcode owners first, keep existing broadcast-companion and presentation contract. No claim independent HbbTV solely because Live-TV receivers are independent. If the provider cannot isolate simultaneous applications, preserve working TV/video and existing explicit provider busy behavior rather than hijacking local output. |
| MLD.8.5 | Verify Samsung and VIDAA clients use the same Public-v1 Device-owned MediaSession start/get/stop flow, not remote channel control; preserve native player/profile contract. Source and hardware tests in their repositories, no second streaming API or switch to HTML5 playback by assumption. |
| MLD.8.6 | CI native contract, media-runtime, frontend replacement/ownership and device tests; real yaVDR then MLD (same mux, different mux, tuner exhaustion, active recording, local replay, two clients, disconnect/revoke, zap, HbbTV open/close, resource release and performance). Confirm actual media bytes and stable local channel/output; CI alone is not hardware evidence. |

## Minimum acceptance matrix

| Scenario | Expected observation |
| --- | --- |
| Local ARD, Web ZDF, free compatible tuner | Both channels correct, local VDR channel and playback unchanged. |
| Two services on compatible already tuned multiplex | Native sharing if supported, no needless retune. |
| All tuners occupied by local view/recordings, new incompatible mux | Clear stream-unavailable result only for requesting session; no recording/local TV interruption. |
| Timer starts on a resource used by background playback | Recording takes priority; preempted stream closes truthfully, other streams unaffected. |
| Web/Device stop or zap | Only owned session's lease/worker released; physical TV and other client unchanged. |
| Local zap/replay and HbbTV | Explicit native control still works; independent stream unaffected except actual native resource preemption; HbbTV does not resize local video unintentionally. |

Status: MLD.8.0 source analysis PASS for the enumerated existing chain.
MLD.8.1 PRIVATE_CONTRACT_IMPLEMENTED. MLD.8.2 implemented for clear
channels without CAM assignment. See [native selection and limitations](../../vdr-plugin-suite-bridge/BUILDING.md#background-receiver-mld82).
Real concurrent tuning, preemption and media acceptance remain open.
MLD.8.3 browser activation and MLD.8.4.1–4 implemented in source.
Installed versions, real RF, media, geometry and MLD acceptance remain
unverified. MLD.8.5–8.6 remain open.
