# Completed roadmap implementation verticals — preserved contracts

Companion to the [strict roadmap](roadmap.md). This document retains the detailed accepted implementation boundaries and dated intermediate evidence; it does not change phase order, accepted architecture, gates or product scope. Current status belongs in [CURRENT](../CURRENT.md).

### Coherent implementation verticals

#### 65.A — Recording playback vertical — CLOSED

Accepted first product proof:

```text
Recordings 2 detail
  -> authorized MediaSession
  -> explicit MediaRoute / ProviderStreamLease
  -> Gateway
  -> selected least-transformation profile
  -> browser playback adapter
  -> real picture + sound
  -> stop
  -> deterministic cleanup
```

Accepted proof includes provider privacy, least-transformation selection, real picture/sound, deterministic stop/disconnect/revocation cleanup and real yaVDR acceptance. Durable evidence lives in [Phase 65 Recording Playback Closeout](../development/phase-65-recording-playback-closeout-readiness.md).

#### 65.B — Live-TV playback vertical — CLOSED

Accepted product flow:

```text
channel / EPG selection
  -> authorized MediaSession
  -> live provider lease
  -> Gateway
  -> first-party browser playback
  -> picture + sound
  -> channel change
  -> old route / receiver / lease released
```

The accepted hot path uses one continuous FFmpeg consumer on the conditioned SuiteBridge replay, with explicit channel replacement, bounded receiver ownership and real repeated-zap/stability acceptance. Durable evidence lives in [Phase 65 Live-TV Playback Closeout](../development/phase-65-live-tv-closeout.md).

#### 65.C — Recording delivery performance and media output/transcode settings — CLOSED

Phase 65.C was delivered in two successive coherent blocks under the same bounded authorization.

**Recording startup / progressive delivery — PR #206**

- narrow descriptor reuse only while exact completed-source fingerprints remain valid;
- `progressive-direct` for completed native MPEG-TS sources when typed client capabilities include compatible container/codecs and truthful byte ranges;
- `progressive-fmp4` as the low-latency completed-Recording browser path when fMP4 adaptation is needed;
- HLS retained as compatibility fallback rather than a mandatory startup pipeline;
- no `-re` pacing on the completed-Recording continuous fMP4 path;
- no fake `Accept-Ranges`, `Content-Range`, immutable `Content-Length` or browser time-seek semantics on continuous fMP4;
- growing/changed sources fail closed out of completed-only immutable fast paths;
- MediaSession/Gateway authorization, provider privacy and deterministic cleanup remain unchanged.

Durable startup scope is recorded in [Phase 65.C Recording Startup / Progressive Direct](../development/phase-65-recording-startup-progressive-direct.md).

**Media-transcode backend policy and output settings — PR #208**

- backend-scoped output modes `auto`, `software` and `vaapi`;
- authenticated Web/REST settings with backend scope, CSRF, permissions and accountability;
- session-stable policy resolution for new MediaSessions;
- calibrated Auto selection with a minimum 1.25x real-time threshold;
- measured quality-first x264 preset selection;
- hard execution-host VAAPI capability and exact-transform checks;
- forced VAAPI fail-closed behavior with no silent x264 fallback;
- QSV/NVENC modeled but unavailable/fail-closed and no VDPAU introduction;
- sanitized diagnostics rather than arbitrary FFmpeg arguments or browser-editable DRM paths;
- progressive-fMP4 slow-reader/backpressure hardening;
- deterministic terminal persistence for post-issuance Live policy rejection.

Real yaVDR acceptance covered Auto/forced Software/forced VAAPI Recording and Live paths, settings persistence/restart, active-session stability and fail-closed unsupported Live VAAPI transformation.

Durable output-policy scope is recorded in [Phase 65 Media Transcode Performance / Output Policy](../development/phase-65-media-transcode-performance-policy.md).

The old separate `65.D - Compatibility escalation` planning block is superseded because its demonstrated remux/transcode/hardware-policy work was completed inside 65.C rather than started as a distinct 65.D vertical.

#### Retained seek/growing-recording truthfulness boundary

The earlier `65.C - Recording seek and growing-recording semantics` heading is obsolete, but its safety intent remains mandatory across Phase 65:

- advertise range/seek only when truly supported by the selected source/profile;
- model completed versus growing source state explicitly wherever it changes capability;
- expose current readable extent truthfully when implemented;
- never treat a still-growing source as immutable merely to enable a fast path;
- normalize public media/track identity independently of provider-native paths/PIDs where required.

Phase 65.D.2 and accepted follow-ups provide arbitrary time-seek and stop/resume semantics for supported completed-Recording progressive-fMP4 and HLS restart-seek paths. Compatibility timeline interactions commit canonical absolute Recording positions rather than transport-local guesses. Exact non-zero HLS video resume provides a synchronized random-access start through the implemented adaptation path or fails closed. User-visible growing-Recording seek and broader VDR-index mapping beyond what those accepted paths require remain deferred until a demonstrated product gap justifies a coherent implementation block. Truthful non-support satisfies the safety contract; fabricated support does not.

#### 65.D — Client playback abstraction — CLOSED

Provide a small semantic first-party abstraction around platform playback engines:

```text
open session
play / pause / stop
seek where supported
select audio/subtitle track
read canonical position/state
observe continuity/discontinuity
report classified failure
close
```

Browser is the initial product-validation client. Android/Android TV, Kodi, desktop and television adapters reuse Suite MediaSession semantics but keep their mature platform-native player engines.

The abstraction must consume typed Suite media capabilities and normalized MediaSession playback semantics. It must not introduce browser-brand/user-agent routing, bypass ADR-0055 output policy, expose provider-native URLs or vendor one universal Suite decoder core.

**65.D.1 — Persistent Browser Playback Shell — CLOSED**

- one persistent browser playback owner across first-party internal navigation;
- the same HTML media element moves between the active presentation owner and the persistent shell;
- native browser/Android Picture-in-Picture remains tied to the same element/session;
- no second MediaSession or universal player core is introduced.

Durable evidence: [Phase 65.D.1 Persistent Browser Playback Shell Closeout](../development/phase-65d1-persistent-browser-playback-shell-closeout.md).

**65.D.2 — Recording Playback Controls and Seek — CLOSED**

- Play/Pause/Stop and truthful completed-Recording position/duration;
- relative, timeline and direct absolute seek;
- progressive-fMP4 MediaSession worker repositioning without fake HTTP byte ranges;
- HLS/transcoding restart-seek through a fresh authorized MediaSession with `startPositionSeconds`;
- stop/resume versus start-from-beginning choice;
- Android-friendly direct-time entry;
- real yaVDR/browser acceptance for the supported progressive-fMP4 and HLS fallback paths.

Durable evidence: [Phase 65.D.2 Recording Playback Controls and Seek Closeout](../development/phase-65d2-recording-playback-controls-seek-closeout.md).

**Normalized Recording audio/subtitle selection — CLOSED**

- normalized public audio/subtitle track identities without provider/PID leakage;
- explicit Recording audio-track selection integrated with the existing progressive/HLS owner lifecycle;
- browser-selectable Recording SRT sidecars delivered as WebVTT with normalized `subtitle-N` / `off` semantics;
- unsupported DVB bitmap/Teletext subtitle formats remain truthfully unavailable to the browser selector;
- real yaVDR/browser acceptance completed for the supported audio and SRT paths.

Operational exact PR/CI/acceptance evidence is maintained in [Current State](../CURRENT.md).

**Browser-local Volume/Mute — CLOSED**

- one Suite-owned 0–100 Volume/Mute control layer shared by Recording and Live playback owners;
- active `HTMLMediaElement.volume` / `.muted` remain the source of truth;
- state survives replaceable Recording transport ownership changes and persistent presentation reparenting without creating another media element;
- no Suite MediaSession mutation, server volume API, VDR system-volume command, browser-brand routing or provider/PID exposure;
- platform write limitations fail safely by reading back the actual media-element state;
- real browser/yaVDR acceptance passed for the bounded slice.

Durable evidence: [Phase 65.D Browser-local Volume/Mute Closeout](../development/phase-65d-browser-volume-mute-closeout.md).

**Continuous-fMP4 browser MSE forward-buffer/backpressure — CLOSED**

PR #219 closed the demonstrated progressive-fMP4 browser `SourceBuffer is full` defect. The continuous browser MSE pump now uses a bounded 12-second forward high-water mark, stops pulling while the buffer is full enough, resumes after playback/seeking creates room and releases the pending wait on transport destruction.

This remains one MediaSession, one Gateway stream and one HTML media owner. It is distinct from the earlier Phase-65.C HTTP slow-reader/backpressure boundary.

Durable exact candidate/CI/real-system evidence is maintained in [Current State](../CURRENT.md).

**Compatibility timeline ownership + exact HLS Recording resume — CLOSED**

PR #220/#221 established two separate accepted boundaries:

1. user-owned HLS fallback timeline drag preview is not overwritten by active playback `timeupdate` before commit/cancel;
2. exact non-zero HLS video Recording resume must provide synchronized random-access startup. Ordinary start-at-zero retains least-transformation copy/remux; exact non-zero HLS video resume promotes supported copied H.264/AAC A/V to the implemented transcode path under ADR-0055 policy or fails closed, with a lower worker-plan guard rejecting unsafe copied A/V.

The durable timeline model is:

```text
canonical absolute Recording position
  = presentation base position + transport-local position
```

UI preview position remains separately user-owned during an active seek interaction.

Durable exact candidate/CI/merge evidence is maintained in [Current State](../CURRENT.md).

**ADR-0056 Playback semantic consolidation — CLOSED**

ADR-0056 introduces no new player or MediaSession owner. It normalizes the semantic layer above internal `MediaPresentationProfile` execution detail:

```text
internal MediaPresentationProfile
  -> MediaSession / provider / route ownership
  -> normalized MediaPlaybackContract
  -> persistent client playback owner
  -> replaceable transport adapter
  -> platform playback engine
```

The bounded implementation sequence is:

```text
1. normalized MediaPlaybackContract
2. canonical playback-owner lifecycle snapshot/subscription
3. timeline + continuity/discontinuity semantics
4. classified playback failure semantics
5. read-only media diagnostics after semantic correctness
```

Mandatory Phase-65.D work was 1-4 and is completed. Read-only diagnostics are sequenced afterward and remain observational only. Shared fMP4/MSE helper extraction is separate technical debt and is not a Phase-65.D completion gate.

Binding implementation contract: [Phase 65.D Playback Semantics Consolidation](../development/phase-65d-playback-semantics-consolidation.md).

Binding production-owner/testing rules: [Frontend Playback Integration Contract](../development/frontend-playback-integration-contract.md).



## BAS — historical source checkpoints (22.–23.11.2026)

**Status update 2026-11-22 (explicit maintainer reprioritization):** BAS = **ACTIVE** on the separately authorized `work/bas-simplification` branch, based on `main@c8c971b7cfa01032acc4511be0cc370bfb9f9650`. BAS.1 source call-chain documented; BAS.2/3 source patches and targeted regression fixtures committed; BAS.4 retains independent Agent/operation safety; BAS.5 CI and real yaVDR acceptance remain OPEN. This supersedes only the previous sequencing constraint: deferred or unfinished Media Tools milestones stay OPEN. Parallel API v1 stays isolated on `work/api-v1-finalisierung-f2-f8`. No automatic merge to main and no Phase 70 kickoff. [BAS implementation evidence](../development/bas-backend-agent-simplification.md).

**BAS-Ausweitung 22.11.2026:** BAS umfasst ausdrücklich **den gesamten Backend-Agenten**, nicht nur den Media-Tools-Importer. BAS.6 hat die zwei redundanten Live-Agent-Context-Konstruktionen für Media Import und HEVC/Shrink in `apps/agent/main.cpp` zusammengefasst (SOURCE, Build-/CI-Abnahme noch offen). Die nächsten begrenzten Schritte BAS.7–BAS.9 prüfen Health-/Channel-/OSD-Observations, native Timer-/Marks-/Cut-Commands und Credential-/Heartbeat-/Recovery-Lifecycle. BAS.10 ist die getrennte Gesamtintegration inklusive echtem yaVDR. Zusätzlich wurde ein aus realen Importen belegter `v1`-ohne-TMDb-Snapshot-Fall durch Erhalt bestätigter automatischer Metadaten bei gleicher Source-ID adressiert; der Fall ist nicht ohne Browser-Endabnahme als vollständig behoben deklariert. [Technische Matrix](../development/bas-backend-agent-simplification.md).

**BAS.7 – Health/Kanal/OSD-Analyse und begrenztes Quell-Refactoring (23.11.2026):** Die drei bestehenden Beobachtungs- und Retry-Eigentümer bleiben getrennt. Nur die fünf identischen Snapshot-Generation-Fortschaltungen in `core/agent/src/BackendAgentClient.cpp` wurden in einen internen Hilfsbaustein vereint; vorhandene Protokolle, Journale, Berechtigungen, OSD-Transientzustände und Sequenz-Resync bleiben unverändert. Ein neuer C++-Test prüft den bisherigen Überlauf-Ablehnungscode für beide Domänen. **SOURCE implementiert; exakte HEAD-CI, echte OSD-/VDR-Abnahme offen.** Weiter: BAS.8 native Timer/Recording-Kommandos, BAS.9 Agent-Lifecycle, BAS.10 Gesamtintegration. Keine automatische Installation oder Merge-Freigabe. [BAS.7-Nachweis](../development/bas-backend-agent-simplification.md#bas7--independent-health--channel--osd-observation-audit-and-refactor-23112026).

**BAS.8 und BAS.9 – gesamte Agent-Commandseite (23.11.2026; SOURCE):** Ein gemeinsamer rein typisierter Agent-Identitätsaufbau ersetzt die fünf redundanten Adapterfelder für native Timer Create/Delete/Modify sowie Recording Marks/Cut. Die eigenständigen Result-/Readback-/Quarantäne-/Grant-Pfade bleiben unangetastet. Heartbeat und schneller Command-Poll nutzen nun dieselbe frisch gebaute Command-Konfiguration/Agent-Identität statt zweier gleicher Mappingblöcke; kein neuer Cache, keine neue Bedingung oder Command-Queue. Neue Tests prüfen Überlaufverweigerung in Health/Kanälen (BAS.7) sowie Agent-/Generation-/Credential-Parität vor und nach Heartbeat (BAS.9). **BAS.10 Gesamtabnahme ist offen**; CI und echte VDR-Tests sind getrennt zu bewerten. [BAS-Quellnachweis](../development/bas-backend-agent-simplification.md).

**BAS.10 – reale yaVDR-Abnahme (23.11.2026):** Die lokale Media-Import-Webkomposition und isolierte Agent-Integration sind `PASS`. Der Agent-Kandidat `da29777ab` ist gebaut, binär identisch installiert und seit 07:51:28 synchronisiert; nur die Agent-Unit wurde neu gestartet. Lease und Backend-Health wurden aus dem laufenden DB-Zustand als `PASS` verifiziert; Channel-Observation liefert `343` gespeicherte Fakten und gültige Generation (`PASS`); native `info` für Rom S01E02 enthält Titel, Episode und Beschreibung. OSD ist aktiviert, aber der lebende OSD-Frame-Readback fehlt noch; keine automatische Timer-/Schnittmutation und kein CI-Gesamtgrün wegen bestehendem MU.9E-Fehler. **BAS.10 Runtime-/Datenabnahme weitgehend PASS, OSD-Abnahme separat OPEN; PR #564 bleibt Draft ohne Merge.** [Exakte Evidenz und Restpunkte](../development/bas-backend-agent-simplification.md#bas10--cross-domain-integration-acceptance-ledger-23112026).

---

---

