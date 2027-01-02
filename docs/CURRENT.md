# VDR-Suite Current State

## P0 – MLD VDR stability (P3f, 29.12.2026)

- Report: missing SuiteBridge / repeated SVDRP 550, EPG warmup (180 channels,
  51-hour window), repeated ETYPES/META, RESTfulAPI HTTP 500 after ~31 s,
  watchdog and shutdown segfault. Reported source `05db5cd506` changes the
  IPTV/MLD channel-map proposal only; temporal association is not a root-cause proof.
- Source findings on `f3174243753543251953390a540e1a75d0274f18`:
  ETYPES retries failed pages at one-second cadence; the existing handshake
  recognizes plugin-missing 550 but background SVDRP provider commands did not
  reuse it. Fix: per-backend monotonic retry 5–120 s for failed pages
  (no cursor advance; success resets); shared legacy provider missing-plugin
  backoff across ETYPES/META/RMETA/ARTW, without suppressing local-control
  preference, discovery or independent operations.
- Shutdown: control-plane listener was closed/reassigned before accept-thread
  join; queued workers could start more plugin calls after stop, and default
  plugin destruction stopped the control plane only after dependent members.
  Fix: join before descriptor close, pair stop with wait mutexes,
  reject queued work and stop control plane in plugin destructor while members
  remain alive. Active commands still finish; no forced thread cancellation.
- Integration 30.12.2026: maintainer approved P0 / [PR #583](https://github.com/hotzenplotz5/vdr-suite/pull/583) on top of current main `e4c13be6` (P1.1–P1.4 preserved). Product files of P0 match tested PR head `f94e1cb9`. Repeated focused SVDRP ETYPES/META/RMETA/ARTW and general transport tests PASS (400 suppressed provider reads, native UPDR independent, recovery); runtime wiring/architecture, daemon shutdown cancellation and EPG-cache translation-unit syntax PASS. P1 Media Tools frontend regression PASS. Standalone control-plane compiled locally but executor denies AF_UNIX/SOCK_SEQPACKET; the identical control-plane test actually passed in hosted [VDR-Suite CI #14367, fast-regression job](https://github.com/hotzenplotz5/vdr-suite/actions/runs/52624286533/job/162846340605). The [Experimental SuiteBridge package #2041](https://github.com/hotzenplotz5/vdr-suite/actions/runs/52624286478) passed, including VDR 2.8.4 plugin build and daemon/agent/package checks. Previous full CI and R2 CI failed in the pre-existing frontend test `disposeNativeGuideSettings is not defined`; same failure reproduced on unchanged main during P1.4. Final-head hosted CI and real MLD acceptance remain separate; no productive installation/restart or released-package claim.
- **Open P0 / REAL-MLD NOT_VERIFIED:** exact journal and core backtrace, actual
  process/package provenance, timing/locks during EPG warmup versus ETYPES/META
  and RESTfulAPI, watchdog cause, shutdown and real retry rate after patch.
  Do not remove the watchdog or weaken real-event lifetime locks on suspicion.
  Use the main-based package built from the integrated source to perform the
  real acceptance; package publication and exact installed SHA must be checked.

## Aktueller Arbeitsstand – 13.12.2026

| Bereich | Stand / nächster tatsächlicher Schritt |
| --- | --- |
| Playback quality | VAAPI.0 started on `work/playback-quality`; initial pinned inventory, further detailed source audit open. No runtime change. [Roadmap](planning/playback-quality.md). |
| Core-Performance | PERF-FINAL.1 Fix 6 real gemessen (30 min); verbleibender Native-Binding-Stall im Futex-Wartezustand belegt. Fix 7 installiert und 30 min real gemessen (62 Stalls, 42 >1 s, max. 5365 ms); Gesamtperformance nicht akzeptiert. Fix 8 gebaut/installiert, Lifecycle-Konkurrenztest PASS; warme Home-Rails vollständig bei normalem Scrollen, schnelle Navigation und Agent-Handler weiter offen. Fix 9 quellseitig: Connect/Resume verwendet dieselbe vorhandene Heartbeat-Verbindung. |
| MLD / Medienrechte | **Priorität: MLD-Import vollständig abschließen.** Tester meldet erfolgreichen MP4-Import und Löschen; P1.1–P1.3: nachgewiesene Lock-Fehler und historische Agent-Ergebnisse quellseitig korrigiert, fokussierte Importer-/Client-/Delivery-/API-Tests PASS. P1.4 Import-UX umgesetzt, fokussierte Web-/Import-Regression PASS. Reale MLD-/yaVDR-Abnahme (einschließlich Mobil-/Desktop-UX) und weitere ungewisse Ergebnisse offen. [Media Tools](../addons/media-tools/ROADMAP.md), [PERM.7–12](planning/media-path-permissions.md), [MLD-Integration](../packaging/mld66/README-first-run.md). |
| Recording / Home | Bestandserhalt nach VDR-Neustart REAL-YAVDR PASS (09.12., 1.125 Aufnahmen); keine vollständige Performance-/Remote-Abnahme. [Nachweis](development/recording-inventory-metadata-recovery-20261209.md). |
| Music | Initiale Quellintegration abgeschlossen (#569); weitere UI-/Playback-/Performance-Arbeiten und Paketierung in der [Music-Roadmap](../addons/music/ROADMAP.md). |
| Image Gallery | Lokale Implementierung integriert (#567); Restabnahme statt erneuter Grundentwicklung. [Roadmap](../addons/image-gallery/ROADMAP.md). |
| Paketierung | Fünf Binärpakete im Quellmanifest; vier historisch im PPA nachgewiesen. Aktueller Veröffentlichungsstand separat zu prüfen. [PPA](planning/packaging-launchpad-ppa.md). |
| IPTV | IPTV.8e.3b: autorisierte direkte Film-/Folgenwiedergabe (MP4/Range), gemeinsamer MediaSession-Lifecycle, fokussierte Loopback- und Web-Mount-Tests PASS. IPTV.8f.1/.2 nächste Folge, dauerhafter VOD-Fortschritt, Fortsetzen/Gesehen/Weiterschauen im bestehenden ContinueWatching-Owner; Migration, Loopback- und Web-Mount-Tests PASS. IPTV.8g: zusätzlich direkte WebM/Matroska-Dateien über denselben Range-/MediaSession-Owner; Loopback, synthetische FFmpeg-Dekodierung und Web-Mount PASS. IPTV.8h.1: gemeinsamer FFmpeg-Worker kann private Matroska/WebM-Bytes remuxen bzw. gezielt transcodieren; reale synthetische Loopback-/Frame-Tests PASS. IPTV.8h.2: begrenzter privater EBML-FFprobe und automatische Direct-/Remux-/Transcode-Profilplanung mit gemeinsamer MediaTranscodePolicy; echte synthetische Loopback-/Frame-/Range- und Shared-Media-Tests PASS. IPTV.8h.3: tatsächlicher FFmpeg-Quellseek über bestehendes autorisiertes MediaGateway mit anonymem FFconcat-Eingang; 150 Frame-Hashes, Teiltransfer, Credential-/Stop-/Widerrufsprüfung PASS. IPTV.8h.4a: produktive Quellcode-Anbindung des EBML-Kompatibilitätsworkers an bestehenden VOD-MediaSession-/fMP4-Browser-Owner (Start bei null, automatischer Decoder-Fallback bzw. expliziter Neustart bei gespeichertem Fortschritt); 600 vollständige Frame-Hashes, authentifizierter Gateway, Mount-/Lifecycle- und Daemon-TU-Syntaxtest PASS. IPTV.8h.4b: bei bereits gewähltem Software-Videotranscode automatisches Fortsetzen vom dauerhaften Checkpoint mit Quellzeitkorrektur, dekodiertem Preroll-Trim und gemeinsamer Präsentationsbasis; reale Nicht-Keyframe-FFmpeg-/Gateway- und Mount-Tests PASS. IPTV.8h.4c: kopierender MKV-Resume mit authentifiziertem Quellseek, originalen Zeitstempeln, MSE-Preroll und bestätigtem Checkpoint; 270 identische Frame-Hashes und 852 identische Audiopakete, Mount-/Shared-Media-Tests PASS, korrigierter verschachtelter Playback-Contract. IPTV.8h.4d: gezielte adaptive Zeitsprünge über bestehende Ersatzsitzung (±30 s und Zielzeit, bestätigt beendete alte Sitzung, CAS nur für tatsächlich gespielte Position); realer Copy-Seek und Mount-/Shared-Media-Tests PASS. IPTV.8h.4e: adaptierter Gesehen-Status nur nach vollständigem fMP4-Endindex, tatsächlichem Browser-Ende und erfolgreichem FFmpeg-Exit; bestehende CAS-Progressmutation, echte Worker-/Gateway-/Mount- und Direct-VOD-Tests PASS. IPTV.8i.1: privater endlicher HLS-VOD-Eingang im bestehenden HTTP-Owner (ENDLIST, Start am ersten Segment, deklarierte EXTINF-Zeit, Abschluss aller Transfers) und gemeinsamer FFmpeg-TS/fMP4-Worker; echte TS/fMP4/AES-128-Copy-, Software-, AAC- und Live-Regressionsfixtures PASS. IPTV.8i.2: bestehender VOD-MediaSession-/fMP4-Browser-Owner mit privatem endlichem HLS, begrenzter Socket-Probe/Media-Tools-Profilwahl, authentifiziertem FIFO ohne erfundene Byte-Länge, Abschluss-/Widerrufsprüfung und automatischem Browser-Fallback; synthetische TS/fMP4-Frame-/Audio-, Gateway-, Mount-, MKV- und Shared-Media-Tests PASS. IPTV.8i.3a: privater HLS-Segmenteinstieg mit unabhängigen Segmenten, Manifest-Fingerprint und gemessenem Key-Paket-PTS-Abgleich, TS/fMP4/AES-128-Suffixe ohne frühere Segmentabrufe im Ersatzinput; reale synthetische FFmpeg-Frame-/Audio-/Negativtests PASS. IPTV.8i.3b: produktive Quellcode-Anbindung des HLS-Resume/Seek für nachgewiesene unabhängige H264/AAC-Copy-Segmente über bestehenden MediaSession-Ersatz und MSE-Zeitstempelpfad, erneuter Fortschrittsabgleich; reale synthetische TS/fMP4/AES-Frame-/PTS-/AAC-, Mount- und MKV-Regressionsprüfungen PASS. IPTV.8i.3c.1: bestätigtes späteres HLS-Suffix erlaubt bestehenden Gesehen-CAS; gemessener MSE-Endpunkt mit Worker-Bestätigung ermöglicht Seek-Slider nach vollständiger Übertragung. Echte HLS- und MKV-Regressions- sowie Mount-Tests PASS. IPTV.8i.3c.2: initialer Seek-Slider aus bestehendem HLS-Playlist-Zielfenster, ausdrücklich als ungefähr gekennzeichnet; gemessene Endzeit ersetzt die Schätzung erst mit terminaler Evidenz. Keine zusätzlichen Provider-Abrufe. IPTV.8i.4: HLS-Resume/Seek mit progressivem Software-x264-Video und AAC-Copy/ohne Audio über denselben nachgewiesenen Segment-/Zeitstempel-/MediaSession-Owner; echte TS/fMP4/AES-Transcode-Frame-/PTS-/Audio-, Copy- und Mount-Regressionen PASS. IPTV.8i.5: AAC-Audio-Transcode/Downmix mit HLS-Resume/Seek, einheitliche Start-/Ersatz-Zeitleiste gegen AAC-Encoder-Vorlauf; tatsächliche AC3/AAC-/kombinierte Video-Audio-, PTS-/Sample- und Mount-Tests PASS. IPTV.8j: eigener Online-Videothek-Einstieg im Webfrontend, gemeinsamer IPTV-Mount und Discovery, fokussierte Shell-/VOD-Tests PASS; IPTV.9a: private vollständige MP4/MKV/WebM-Übertragung in vorbereiteten Staging-FD mit Abbruch, Teilfehler und Sync; fokussierte Loopback-/Gateway-Tests PASS. IPTV.9b dauerhafte Operation/SSE und Staging-Recovery, danach bestehender Media-Tools-Import; noch kein Import-Button. Exakte frühe Gesamtdauer, Deinterlacing/VAAPI, vollständiger Daemon-Build, finale CI und realer Provider-/Browser-Test offen. [IPTV-Roadmap](../addons/iptv/ROADMAP.md). |
| Externe Clients / lokales OSD / OS | [Samsung](https://github.com/hotzenplotz5/vdr-suite-samsung), [VIDAA](https://github.com/hotzenplotz5/vdr-suite-vidaa), [SuiteOSD](https://github.com/hotzenplotz5/vdr-plugin-suiteosd), [Suite OS](https://github.com/hotzenplotz5/vdr-suite-os): jeweilige eigene Roadmap und Abnahme maßgeblich. |
| BAS | BAS.1–10 source-integriert (#564); Agent-Kernabnahme PASS, Live-OSD-Readback und getrennte Restbefunde offen. [Nachweis](development/bas-backend-agent-simplification.md). |
| PWA | Performance-Experimente pausiert (21.11.); funktionale Fehlerkorrektur möglich. [Plan und Freeze](development/pwa-local-first-frontend-plan.md). |
| Weather | Core/Web 1c76ced and SuiteOSD 0.9.70~dev real install and weather display confirmed; exact product CI PASS. Provider suite2 installed, upstream config PR #2 open. Core draft #575 conflicts with current main; weather-specific runtime/performance and dpkg lifecycle acceptance remain open. [Weather roadmap / evidence](../addons/weather/ROADMAP.md). |
| HbbTV | Bestehende Integration und Upstream/Paketierung; Discovery-/Add-on-Extraktion zurückgestellt. [Plan](planning/hbbtv-addon-extraction-roadmap.md). |

## Operational status authority

```text
Latest completed numbered runtime phase:
Phase 69 - Public API and Client Compatibility Hardening

Current active numbered runtime phase:
none - Phase 70 - Recommendation and Content Knowledge Graph not started

Next strict numbered runtime phase:
Phase 70 - Recommendation and Content Knowledge Graph
```

[Phase 69 Closeout](development/phase-69-closeout.md). Phase 70 benötigt eine eigene akzeptierte Runtime-ADR. Die [Strict Roadmap](planning/roadmap.md) bestimmt die Reihenfolge; unabhängige Workstreams bleiben eigenständig.

## PERF-FINAL.1 – Fix 6 reale Messung / Fix 7 passive Timer-Auswahl (13.12.2026)

Fix 5: real bis 4322 ms Provider-Generation und 5514 ms Core-Tick (66 min). Fix 6 `e235c85d39b97` wurde auf yaVDR gebaut, installiert und nach Warmup 30 min gemessen; VDR-PID blieb gleich. 61 protokollierte Core-Tick-Stalls, 31 über 1000 ms, Maximum 3878 ms. Keine protokollierten Provider-Generation-, Backend-Poll- oder Provider-Completion-Stalls im regulären Fenster; kein Beleg für vollständige Latenzfreiheit. Native-Binding-Refresh bis 2891 ms, Timer-CREATE bis 3849 ms und Agent-Handler bis 4004 ms bleiben offen. Trace war aus; unterschiedliche Messdauer und Last verhindern einen gleichwertigen Benchmark.

Ereignisaufnahme 11:13:19: Native-Binding-Refresh 2482 ms / Core-Tick 2484 ms, 49/49 Hauptthread-Stichproben `futex_do_wait`, keine gemessene CPU-/Runqueue-Zeit. Sperrwartezeit belegt; konkrete Mutex-Identität und Halter nicht bewiesen. Fix 7 verwendet die bestehende nicht wartende SQLite-Maintenance-Lease für die periodische Binding-Selektion und den vorhandenen nicht wartenden Agent-Lookup. Bei Konkurrenz bleibt der Cursor am noch nicht bearbeiteten Binding; vorhandener Tick wiederholt, kein neuer Worker, keine neue Poll-Schleife oder Autorisierung. Synchroner Start und Readback-/CAS-Fences unverändert. Tests für beide vorhandenen Mutex-Arten und erfolgreichen Retry ergänzt; [Source-CI auf `47ebb4b`](https://github.com/hotzenplotz5/vdr-suite/actions/runs/49107506597) (13.12.2026, 6/6 Jobs erfolgreich; drei weitere Workflows ebenfalls erfolgreich). Fix 7 `61961e63e5884cebc80e832c19cbcf8dc768b808` installiert; PID 615675, Invocation aa070af8e26e454b820827a8eadee5f2. 30 min ohne Trace: 62 Core-Stalls, 42 >1000 ms, max. 5365 ms; Change Feed 7 Ereignisse max. 5365 ms; Agent-Lookup prepare 3739 ms, step 0 ms; Recording-Cache-Status SQLite-Lesephase max. 3930.1 ms; HTTP-Handler max. 6144 ms. Keine protokollierten Native-Binding-/CREATE-Stalls; Last nicht kontrolliert. SuiteOSD 0.9.66 parallel: HTTP-Handler 2315 ms, Change Feed 2974 ms, beide Dienste unverändert. Gesamtperformance FAIL.

Fix 8: Die vorhandene Embedded-Lifecycle-Maintenance läuft synchron im Change Feed und nutzte anders als der externe Heartbeat das stark belegte Haupt-Handle. Bestehende Heartbeat-Verbindung wiederverwenden; periodische Maintenance nutzt die vorhandene nicht wartende Transaktions-/SQLite-Connection-Lease und wird beim nächsten vorhandenen Tick erneut versucht. Keine Verlängerung ohne dauerhaften Readback, keine Änderung an 30-s-Lease, Generation, Start-/Stop-Fences, Tabellen oder Worker. Regression prüft unabhängigen Haupt-Handle-Leser, Konkurrenz beider Mutex-Arten und erfolgreichen Folge-Tick, bestehende externe Übernahme bleibt geprüft. Exakte Attribution des gemessenen Change-Feed-Stalls zu diesem Pfad und reale Wirkung sind noch nicht bestätigt. Agent-Handler, HTTP-Handler, Recording-Cache-Status, CREATE und Completion separat weiter untersuchen.

Fix 8 `6d21aba7a95be4fe2da457b2d1b13a00dc7e8126`: realer Lifecycle-Konkurrenztest, inkrementeller Build und Daemon-Installation PASS, VDR unverändert. Warmup Recording 1124, EPG 13523; Agent-Handler 3826/3404 ms nach Warmup. SuiteOSD 0.9.66 warm: normales Scrollen mit vollständigen Bildplätzen, Artwork HTTP max. 165 ms, Aufnahmeliste max. 150 ms; Musik max. 3113 ms, Detail max. 1802 ms, History max. 1241 ms; schnelle Rails beim ersten Besuch teilweise ausstehend. Kein kontrollierter Kalt/Warm-Vergleich, Log am Ende abgeschnitten, keine Gesamt-Abnahme. Fix 9: der gemessene Connect-Lifecycle nutzt noch Haupt-Handle für Agent-Lookup, Connect-Transaktion und Audit. Wie Heartbeat über vorhandene Lifecycle-Verbindung ausführen; gleicher Writer-Lease, unveränderte Generation/Autorisierung/Audit. Vorhandener realer SQLite-Konkurrenztest erweitert um Resume bei belegtem Haupt-Handle. Reale Wirkung und vollständige CI offen.

## PERM – gemeinsame Medienpfade (11.12.2026)

Paket-Slice [8ee4d0077f48](https://github.com/hotzenplotz5/vdr-suite/commit/8ee4d0077f48dcb0d49df23432fe1f65274da742): expliziter nativer VDR-Aufnahmepfad ohne redundante Konfiguration, ACL opt-in, isolierter Test bestanden. Default-ACL-Vererbung, dynamische Pfade, Laufzeit-Reconciliation, Web/SSE, MLD-/OS-Pakete und reale MLD-Wiedergabe offen. Die MLD-Rechte-/Rename-Ursachen und der begrenzte POSIX-Fallback stehen in der [Media-Tools-Roadmap](../addons/media-tools/ROADMAP.md). Kein Root-Agent, keine pauschalen Rechteänderungen.

## API v1 – integrierter Abschlussstand (04.12.2026)

**Entwicklung F1–F7 abgeschlossen**, seit 04.12.2026 auf `main` ([PR #563](https://github.com/hotzenplotz5/vdr-suite/pull/563)). Kein aktiver Entwicklungsworkstream. F8 ist ausschließlich die verbleibende Abnahme; eine endgültige Releasefreigabe ist noch nicht dokumentiert. [API-Entwicklerhandbuch](../api/README.md) · [Einzige Abnahmematrix F8](development/public-v1-final-hardware-acceptance.md).

## Multiuser

MU.0–9 und MU.10A/B in ihren dokumentierten Grenzen abgeschlossen; MU.8A (PR #415) real noch offen. MU.10C1–E3 source-merged, tatsächliche Device-Akzeptanz getrennt. MU.11 Profile/Personalisierung später. [Einzige Fachroadmap](development/post-phase69-multiuser-workstream.md).

## Navigation

[New Chat Handoff](NEW-CHAT-HANDOFF.md) · [Phase Map](planning/phase-map.md) · [Golden User Journeys](planning/golden-user-journeys.md) · [ADR index](adr/index.md) · [Current Project Status](development/current-status.md) · [Dokumentationsindex](index.md).

**Pflege:** Nur aktuelle Zustände, offene Aufgaben und direkte Belege hier aktualisieren. Source, CI, installierte Version und reale Abnahme unterscheiden. Keine neuen historischen Tagesprotokolle hier anhängen. Der [vollständige vorherige Stand](https://github.com/hotzenplotz5/vdr-suite/blob/739f5f5664ab06b3b956091c282f8371ccd7ce36/docs/CURRENT.md) bleibt im Git-Verlauf unveränderlich erreichbar; frühere Originalnachweise sind außerdem über [History](history/index.md) auffindbar.

## Historical accepted boundaries (not current tasks)

- MU.9A merged evidence: [MU.9A Account Administration Read UI](development/post-phase69-mu9a-account-admin-read-ui.md) — PR #418, exact merged-main yaVDR PASS and hosted CI green at that historical checkpoint.

- MU.5 - Administration architecture contract - ADR-0067 [COMPLETED]
- Post-MU.9 Administration Usability [MERGED - PR #433 / REAL YAVDR PASS / HOSTED CI GREEN]
- MU.9E - Backend Grant Mutation UI [IMPLEMENTATION MERGED - PR #429 / FOCUSED YAVDR PASS / POST-MERGE CI #9763 GREEN]
- MU.9F - Account CREATE UI [IMPLEMENTATION MERGED - PR #430 / FOCUSED YAVDR PASS / HOSTED CI GREEN]
- MU.7 - Grant-set read + desired-state grant mutation [COMPLETED - REAL YAVDR PASS / PR #413 MERGED]
- 69.C=COMPLETED
- [MU.6D Atomic Account CREATE + Durable Idempotency](development/post-phase69-mu6d-account-create-idempotency.md) · [MU.6C Public Account Lifecycle Mutation](development/post-phase69-mu6c-public-account-lifecycle-mutation.md) · [MU.6B Public Account Item + Revision/ETag](development/post-phase69-mu6b-public-account-item.md).
- [Phase 69.C Closeout](development/phase-69c-closeout.md) · [Phase 69.D Closeout](development/phase-69d-closeout.md) · [Phase 69.E Closeout](development/phase-69e-closeout.md) · [Post-Phase-69 P2 Legacy Basic Retirement Closeout](development/post-phase69-p2-legacy-basic-retirement-closeout.md).

- MU.10B Administrator Pairing Approval [ACCEPTED - PR #437 / REAL YAVDR PASS / HOSTED CI #9801 GREEN]
MU.10A Device Pairing Bootstrap passed real yaVDR runtime and real VIDAA first-consumer acceptance (PR #436, post-merge main CI #9779). Die früheren Nachweise sind keine neuen Aufgaben.
Completed MU.6C evidence: [MU.6C Public Account Lifecycle Mutation](development/post-phase69-mu6c-public-account-lifecycle-mutation.md). Completed MU.6D evidence: [MU.6D Atomic Account CREATE + Durable Idempotency](development/post-phase69-mu6d-account-create-idempotency.md). Completed MU.7 evidence: [MU.7 Backend Access / Permission Grant Administration](development/post-phase69-mu7-account-grant-administration.md). MU.8A implementation evidence: [MU.8A Safe Credential / Session Metadata](development/post-phase69-mu8a-credential-session-metadata.md). MU.8B merged evidence: [MU.8B Session Revoke](development/post-phase69-mu8b-session-revoke.md). MU.8C merged evidence: [MU.8C Human-password Credential Revoke](development/post-phase69-mu8c-credential-revoke.md). MU.9A merged evidence: [MU.9A Account Administration Read UI](development/post-phase69-mu9a-account-admin-read-ui.md). MU.9B merged evidence: [MU.9B Account Lifecycle Mutation UI](development/post-phase69-mu9b-account-lifecycle-ui.md). MU.9C merged evidence: [MU.9C Session Revoke UI](development/post-phase69-mu9c-session-revoke-ui.md). MU.9D selected evidence: [MU.9D Human-password Credential Revoke UI](development/post-phase69-mu9d-credential-revoke-ui.md).
- [Phase 69.B Closeout](development/phase-69b-closeout.md)
- [Phase 69.D Closeout](development/phase-69d-closeout.md)
- [Phase 69.E Closeout](development/phase-69e-closeout.md)
- [Phase 69.F Client Error and Mutation-Fallback Safety](development/phase-69f-client-error-mutation-fallback.md)
- [Phase 69.F SearchTimer Client Fallback Removal](development/phase-69f-searchtimer-fallback-removal.md)
- [Phase 69.F Same-Handler Read Alias Fallback Removal](development/phase-69f-read-alias-fallback-removal.md)
- [Phase 69.F Client Contract Matrix](development/phase-69f-client-contract-matrix.md)
- [Phase 69.F Public Backend Collection](development/phase-69f-public-backend-collection.md)
- [Phase 69.F Home EPG Single-Route Hardening](development/phase-69f-home-epg-fallback-removal.md)
- [Phase 69.F Timer Live Single-Route Hardening](development/phase-69f-timer-live-fallback-removal.md)
- [Phase 69.F Public-v1 Discovery Reference Client](development/phase-69f-public-v1-discovery-reference-client.md)
- [Phase 69.F Public-v1 Channel Reference Client](development/phase-69f-public-v1-channel-reference-client.md)
- [Phase 69.F Public-v1 TimerAssignment Collection Reference Client](development/phase-69f-public-v1-timer-assignment-collection-reference-client.md)
- [Phase 69.F Public-v1 TimerAssignment Item Reference Client](development/phase-69f-public-v1-timer-assignment-item-reference-client.md)
- [Phase 69.F Public-v1 Timer CREATE Admission Reference Client](development/phase-69f-public-v1-timer-create-reference-client.md)
- [Phase 69.F Public-v1 Operation Reference Client](development/phase-69f-public-v1-operation-reference-client.md)
- [Phase 69.E Compatibility Policy Foundation](development/phase-69e-compatibility-policy-foundation.md)
- [Phase 69.E Retained Legacy Route Classification](development/phase-69e-legacy-route-classification.md)
- [Phase 69.D first public collection](development/phase-69d-timer-assignment-collection.md)
- [Phase 69.D federated Channel collection](development/phase-69d-public-channel-federation.md)

PERF-FINAL.1 Fix 10 (13.12.2026): Fix 9 installed as `571e9aefc806a81d9b8abc3c07973d14e4d2d88e`, short warm Home test without logged stalls, but real TV use still showed HTTP/Agent stalls. SuiteOSD 0.9.67 installed and user reports very fast navigation; physical trace 118 keys, 20.9 ms average D-pad processing, 30/30 completed poster jobs, no logged atomic commit error in that excerpt. Core status reads 1.319–3.852 s with repository mutex wait zero; detail handler up to 5.610 s, replay history timeout 5 s. Status and its count fallback previously used the primary SQLite handle; use a dedicated SELECT-only connection to the same existing file, preserving committed states and all write/authorization paths. No new state file, schema, cache, worker or polling. In-memory/failed setup retains original connection. Exact disposable WAL fixture holds the primary connection mutex and uncommitted write, checks committed status and missing-row count fallback plus warming/stale semantics. This isolates only the status query, not subsequent catalog or audit work. Real host and CI validation pending.

PERF-FINAL.1 Fix 11 (13.12.2026): Fix 10 `808c99b5` installed, VDR unchanged. Four listener stalls match Agent client phases by end time and duration: health 2970/3735/4416 ms, media inventory 3858 ms. Health also failed with accountability_unavailable within 3 ms of SQLite 517. The pending audit precedes the observation transaction. The exact conflicting writer is unknown. A held main handle reproduced the health delay in the WAL fixture. Use the existing heartbeat connection for health ingestion with both audits and for the persistent import preview catalog (complete inventories prune synchronously). Same file, writer lease and generation checks. Fixed server phase labels for both routes. Real 30-minute verification, SQLite 517 recurrence and the separate 1111 ms recording status read remain open.

PERF-FINAL.1 Fix 12 (13.12.2026): Fix 11 `f2c24ae` installed on yaVDR with VDR unchanged. First 30 minutes: zero logged Core tick stalls, two Agent handler stalls. Through 23:10 CET all four handler stalls (5490/2426/2548/2291 ms) ended within 2 ms of OSD observation completion. Eleven delivery failures occurred separately. Holding the primary SQLite handle for 1.5 s reproduced the delay. OSD admission and viewer readback now recheck authority on the existing query-only Agent authentication connection. No new connection or cached grants. Regression includes committed credential revocation. Fixed server timing and rejection labels distinguish slow calls and rejected payloads without logging contents. Real host timings, delivery failures and a separate 1210 ms transaction mutex wait remain open.

PERF-FINAL.1 Fix 13 (14.12.2026): Fix 12 `7a80853` installed with unchanged VDR/Agent, first 30 minutes without logged stalls or OSD delivery failures. Later Home sessions 01:10–01:13 showed 20 HTTP handler stalls (51.498 s cumulative), ten five-second timeouts and a separate 5.146 s tvscraper call. SQLite status read up to 3.901 s before the 01:11:33 refresh, WAL confirmed later. Cause still open. Recording retry returned at 01:11:49, EPG finished at 01:12:48 and recording refresh at 01:12:51. Four history requests returned cache_not_ready. Release the shared refresh gate during external EPG type page acquisition only. Continue and Recent may use committed nonempty warming inventory with scoped per-item admission. Failed refreshes remain unavailable and playback still requires ready. Slow status reads report prepare, step, finalization and count timings. Listener stalls include a fixed route category. Hardware acceptance after playback and attribution of earlier stalls remain open.
