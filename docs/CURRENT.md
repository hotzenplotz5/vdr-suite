# VDR-Suite Current State

## Aktueller Arbeitsstand – 13.12.2026

| Bereich | Stand / nächster tatsächlicher Schritt |
| --- | --- |
| Core-Performance | PERF-FINAL.1 Fix 6 quellseitig: nicht blockierende Provider-Generation-Abfrage. Reale Messung und verbliebene Timer-/Agent-/Change-Feed-Wartezeiten offen. |
| MLD / Medienrechte | **Priorität: MLD-Import vollständig abschließen.** Tester meldet erfolgreiche Transcodierung, Veröffentlichung, native Wiedergabe und Sprungmarken; `outcome_unknown` und Abschlussabnahme offen. [Media Tools](../addons/media-tools/ROADMAP.md), [PERM.7–12](planning/media-path-permissions.md), [MLD-Integration](../packaging/mld66/README-first-run.md). |
| Recording / Home | Bestandserhalt nach VDR-Neustart REAL-YAVDR PASS (09.12., 1.125 Aufnahmen); keine vollständige Performance-/Remote-Abnahme. [Nachweis](development/recording-inventory-metadata-recovery-20261209.md). |
| Music | Initiale Quellintegration abgeschlossen (#569); weitere UI-/Playback-/Performance-Arbeiten und Paketierung in der [Music-Roadmap](../addons/music/ROADMAP.md). |
| Image Gallery | Lokale Implementierung integriert (#567); Restabnahme statt erneuter Grundentwicklung. [Roadmap](../addons/image-gallery/ROADMAP.md). |
| Paketierung | Fünf Binärpakete im Quellmanifest; vier historisch im PPA nachgewiesen. Aktueller Veröffentlichungsstand separat zu prüfen. [PPA](planning/packaging-launchpad-ppa.md). |
| IPTV | Eigenständige IPTV.0-Evaluation, [Draft PR #568](https://github.com/hotzenplotz5/vdr-suite/pull/568); native VDR-Abnahme und IPTV-only Integration offen. |
| Externe Clients / lokales OSD / OS | [Samsung](https://github.com/hotzenplotz5/vdr-suite-samsung), [VIDAA](https://github.com/hotzenplotz5/vdr-suite-vidaa), [SuiteOSD](https://github.com/hotzenplotz5/vdr-plugin-suiteosd), [Suite OS](https://github.com/hotzenplotz5/vdr-suite-os): jeweilige eigene Roadmap und Abnahme maßgeblich. |
| BAS | BAS.1–10 source-integriert (#564); Agent-Kernabnahme PASS, Live-OSD-Readback und getrennte Restbefunde offen. [Nachweis](development/bas-backend-agent-simplification.md). |
| PWA | Performance-Experimente pausiert (21.11.); funktionale Fehlerkorrektur möglich. [Plan und Freeze](development/pwa-local-first-frontend-plan.md). |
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

## PERF-FINAL.1 – Provider-Generation Fix 6 (13.12.2026)

Fix 5: real bis 4322 ms Provider-Generation und 5514 ms Core-Tick. Fix 6 verwendet den bestehenden nicht wartenden SQLite-Maintenance-Lease, behält Completion und Generation-Fences und unterscheidet nicht verfügbare Beobachtung von bestätigter Agent-Abwesenheit. Build/CI und reale Messung für Fix 6 nicht bestätigt. Keine neuen Worker oder Polling-Schleifen.

## PERM – gemeinsame Medienpfade (11.12.2026)

Paket-Slice [8ee4d0077f48](https://github.com/hotzenplotz5/vdr-suite/commit/8ee4d0077f48dcb0d49df23432fe1f65274da742): expliziter nativer VDR-Aufnahmepfad ohne redundante Konfiguration, ACL opt-in, isolierter Test bestanden. Default-ACL-Vererbung, dynamische Pfade, Laufzeit-Reconciliation, Web/SSE, MLD-/OS-Pakete und reale MLD-Wiedergabe offen. Die MLD-Rechte-/Rename-Ursachen und der begrenzte POSIX-Fallback stehen in der [Media-Tools-Roadmap](../addons/media-tools/ROADMAP.md). Kein Root-Agent, keine pauschalen Rechteänderungen.

## API v1 – integrierter Abschlussstand (04.12.2026)

**Entwicklung F1–F7 abgeschlossen**, seit 04.12.2026 auf `main` ([PR #563](https://github.com/hotzenplotz5/vdr-suite/pull/563)). Kein aktiver Entwicklungsworkstream. F8 ist ausschließlich die verbleibende Abnahme; eine endgültige Releasefreigabe ist noch nicht dokumentiert. [API-Entwicklerhandbuch](../api/README.md) · [Einzige Abnahmematrix F8](development/public-v1-final-hardware-acceptance.md).

## Multiuser

MU.0–9 und MU.10A/B in ihren dokumentierten Grenzen abgeschlossen; MU.8A (PR #415) real noch offen. MU.10C1–E3 source-merged, tatsächliche Device-Akzeptanz getrennt. MU.11 Profile/Personalisierung später. [Einzige Fachroadmap](development/post-phase69-multiuser-workstream.md).

## Navigation

[New Chat Handoff](NEW-CHAT-HANDOFF.md) · [Phase Map](planning/phase-map.md) · [Golden User Journeys](planning/golden-user-journeys.md) · [ADR index](adr/index.md) · [Current Project Status](development/current-status.md) · [Dokumentationsindex](index.md).

**Pflege:** Nur aktuelle Zustände, offene Aufgaben und direkte Belege hier aktualisieren. Source, CI, installierte Version und reale Abnahme unterscheiden. Keine neuen historischen Tagesprotokolle hier anhängen. Der [vollständige vorherige Stand](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md) bleibt im Git-Verlauf unveränderlich erreichbar; frühere Originalnachweise sind außerdem über [History](history/index.md) auffindbar.

<details>
<summary>Abgeschlossene Phasen und Multiuser-Nachweise (historische Referenzen)</summary>

- MU.5 - Administration architecture contract - ADR-0067 [COMPLETED]
- MU.10B Administrator Pairing Approval [ACCEPTED - PR #437 / REAL YAVDR PASS / HOSTED CI #9801 GREEN]
- Post-MU.9 Administration Usability [MERGED - PR #433 / REAL YAVDR PASS / HOSTED CI GREEN]
- MU.9E - Backend Grant Mutation UI [IMPLEMENTATION MERGED - PR #429 / FOCUSED YAVDR PASS / POST-MERGE CI #9763 GREEN]
- MU.9F - Account CREATE UI [IMPLEMENTATION MERGED - PR #430 / FOCUSED YAVDR PASS / HOSTED CI GREEN]
- MU.7 - Grant-set read + desired-state grant mutation [COMPLETED - REAL YAVDR PASS / PR #413 MERGED]
- 69.C=COMPLETED

MU.10A Device Pairing Bootstrap passed real yaVDR runtime and real VIDAA first-consumer acceptance (PR #436, post-merge main CI #9779). Die früheren Nachweise sind keine neuen Aufgaben.

Completed MU.6C evidence: [MU.6C Public Account Lifecycle Mutation](development/post-phase69-mu6c-public-account-lifecycle-mutation.md). Completed MU.6D evidence: [MU.6D Atomic Account CREATE + Durable Idempotency](development/post-phase69-mu6d-account-create-idempotency.md). Completed MU.7 evidence: [MU.7 Backend Access / Permission Grant Administration](development/post-phase69-mu7-account-grant-administration.md). MU.8A implementation evidence: [MU.8A Safe Credential / Session Metadata](development/post-phase69-mu8a-credential-session-metadata.md). MU.8B merged evidence: [MU.8B Session Revoke](development/post-phase69-mu8b-session-revoke.md). MU.8C merged evidence: [MU.8C Human-password Credential Revoke](development/post-phase69-mu8c-credential-revoke.md). MU.9A merged evidence: [MU.9A Account Administration Read UI](development/post-phase69-mu9a-account-admin-read-ui.md). MU.9B merged evidence: [MU.9B Account Lifecycle Mutation UI](development/post-phase69-mu9b-account-lifecycle-ui.md). MU.9C merged evidence: [MU.9C Session Revoke UI](development/post-phase69-mu9c-session-revoke-ui.md). MU.9D selected evidence: [MU.9D Human-password Credential Revoke UI](development/post-phase69-mu9d-credential-revoke-ui.md).

- [Multiuser](development/post-phase69-multiuser-workstream.md)
- [Phase 69 Kickoff](development/phase-69-public-api-kickoff.md)
- [Phase 69 Closeout](development/phase-69-closeout.md)
- [Post-Phase-69 Multiuser Productization Workstream](development/post-phase69-multiuser-workstream.md)
- [MU.5 Administration Architecture Acceptance](development/post-phase69-mu5-administration-architecture-acceptance.md)
- [MU.6A Human Account Lifecycle Authority Foundation](development/post-phase69-mu6-account-lifecycle-foundation.md)
- [MU.6B Public Account Item + Revision/ETag](development/post-phase69-mu6b-public-account-item.md)
- [MU.6C Public Account Lifecycle Mutation](development/post-phase69-mu6c-public-account-lifecycle-mutation.md)
- [MU.8A Safe Credential / Session Metadata](development/post-phase69-mu8a-credential-session-metadata.md)
- [MU.8B Session Revoke](development/post-phase69-mu8b-session-revoke.md)
- [MU.8C Human-password Credential Revoke](development/post-phase69-mu8c-credential-revoke.md)
- [MU.9A Account Administration Read UI](development/post-phase69-mu9a-account-admin-read-ui.md)
- [MU.9B Account Lifecycle Mutation UI](development/post-phase69-mu9b-account-lifecycle-ui.md)
- [MU.9C Session Revoke UI](development/post-phase69-mu9c-session-revoke-ui.md)
- [MU.9D Human-password Credential Revoke UI](development/post-phase69-mu9d-credential-revoke-ui.md)
- [MU.9E Backend Grant Mutation UI](development/post-phase69-mu9e-grant-mutation-ui.md)
- [MU.9F Account CREATE UI](development/post-phase69-mu9f-account-create-ui.md)
- [MU.9 Closeout](development/post-phase69-mu9-closeout.md)
- [Post-MU.9 Administration Usability](development/post-phase69-multiuser-administration-usability.md)
- [MU.10B Administrator Pairing Approval](development/post-phase69-mu10b-admin-pairing-approval.md)
- [MU.10C1 Device Credential Issuance](development/post-phase69-mu10c-device-credential-issuance.md)
- [MU.10D1 Device Authentication](development/post-phase69-mu10d-device-authentication.md)
- [MU.10E1 Device Grants](development/post-phase69-mu10e1-device-grant-administration.md)
- [MU.10E2 Device/Credential Revocation](development/post-phase69-mu10e2-device-revocation.md)
- [MU.10E3 Credential Rotation](development/post-phase69-mu10e3-device-credential-rotation.md)
- [Post-Phase-69 P2 Legacy Basic Retirement Closeout](development/post-phase69-p2-legacy-basic-retirement-closeout.md)
- [Phase 69.B Closeout](development/phase-69b-closeout.md)
- [Phase 69.C Closeout](development/phase-69c-closeout.md)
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
- [Public Timer CREATE Admission](development/phase-69c-public-timer-create-admission.md)
- [Native Timer CREATE Reconciliation Runtime Composition](development/phase-69c-native-timer-create-reconciliation-runtime.md)
- [Native Timer CREATE Outcome Evidence](development/phase-69c-native-timer-create-outcome-evidence.md)
- [Native Timer CREATE Outcome Application](development/phase-69c-native-timer-create-outcome-application.md)
- [Native Timer CREATE Readback Reconciliation](development/phase-69c-native-timer-create-readback-reconciliation.md)
- [Native Timer CREATE Productive Runtime](development/phase-69c-native-timer-create-productive-runtime.md)
- [MU.6D Atomic Account CREATE + Durable Idempotency](development/post-phase69-mu6d-account-create-idempotency.md)
- [MU.7 Backend Access / Permission Grant Administration](development/post-phase69-mu7-account-grant-administration.md)
- [Phase 69.D federated Channel collection](development/phase-69d-public-channel-federation.md)
- [MU.10 Device/App Pairing Architecture and Gap Audit](development/post-phase69-mu10-device-app-pairing-audit.md)
- [MU.10A Device Pairing Bootstrap](development/post-phase69-mu10a-device-pairing-bootstrap.md)

</details>

<details>
<summary>Historical section references (82)</summary>

<a name="einstieg--aktueller-arbeitsstand"></a>[Einstieg – aktueller Arbeitsstand](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#einstieg--aktueller-arbeitsstand) ·
<a name="recording--home-series--lokaler-bestandserhalt-09122026"></a>[Recording / Home Series – lokaler Bestandserhalt (09.12.2026)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#recording--home-series--lokaler-bestandserhalt-09122026) ·
<a name="bas--backend-agent-simplification-merged--abgeschlossen-im-belegten-umfang"></a>[BAS – Backend-Agent Simplification (MERGED / abgeschlossen im belegten Umfang)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#bas--backend-agent-simplification-merged--abgeschlossen-im-belegten-umfang) ·
<a name="historische-f1f7-quellnachweise-2124112026"></a>[Historische F1–F7-Quellnachweise (21.–24.11.2026)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#historische-f1f7-quellnachweise-2124112026) ·
<a name="apiv1f5--restabgleich-24112026-source"></a>[API.V1.F5 – Restabgleich (24.11.2026; SOURCE)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#apiv1f5--restabgleich-24112026-source) ·
<a name="apiv1f566--native-timereditor-parität-source-abnahme-offen"></a>[API.V1.F5.6.6 – Native Timereditor-Parität (SOURCE, Abnahme offen)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#apiv1f566--native-timereditor-parität-source-abnahme-offen) ·
<a name="apiv1f565--aux-beim-manuellenweekly-create-source-abnahme-offen"></a>[API.V1.F5.6.5 – AUX beim manuellen/Weekly-CREATE (Source, Abnahme offen)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#apiv1f565--aux-beim-manuellenweekly-create-source-abnahme-offen) ·
<a name="apiv1f564--laufende-native-timer-aufnahme-stoppen-24112026-source"></a>[API.V1.F5.6.4 – Laufende native Timer-Aufnahme stoppen (24.11.2026; SOURCE)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#apiv1f564--laufende-native-timer-aufnahme-stoppen-24112026-source) ·
<a name="apiv1f563--externe-und-ungebundene-vdr-timer-23112026-source"></a>[API.V1.F5.6.3 – Externe und ungebundene VDR-Timer (23.11.2026; SOURCE)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#apiv1f563--externe-und-ungebundene-vdr-timer-23112026-source) ·
<a name="apiv1f562--gezielte-vdr-aux-mutation-23112026-source"></a>[API.V1.F5.6.2 – Gezielte VDR-AUX-Mutation (23.11.2026; SOURCE)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#apiv1f562--gezielte-vdr-aux-mutation-23112026-source) ·
<a name="apiv1f56--vdr-native-wiederkehrende-timer-23112026-source"></a>[API.V1.F5.6 – VDR-native wiederkehrende Timer (23.11.2026; SOURCE)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#apiv1f56--vdr-native-wiederkehrende-timer-23112026-source) ·
<a name="apiv1f56--rechteparität-und-natives-aux-read-23112026-source"></a>[API.V1.F5.6 – Rechteparität und natives Aux-Read (23.11.2026; SOURCE)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#apiv1f56--rechteparität-und-natives-aux-read-23112026-source) ·
<a name="apiv1f54--native-timer-feldparität-22112026"></a>[API.V1.F5.4 – Native-Timer-Feldparität (22.11.2026)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#apiv1f54--native-timer-feldparität-22112026) ·
<a name="apiv1f53--browser-client-native-timer-lesepfade-22112026"></a>[API.V1.F5.3 – Browser-Client Native-Timer-Lesepfade (22.11.2026)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#apiv1f53--browser-client-native-timer-lesepfade-22112026) ·
<a name="apiv1f52--native-timer-mutationen-im-referenzclient-22112026"></a>[API.V1.F5.2 – Native-Timer-Mutationen im Referenzclient (22.11.2026)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#apiv1f52--native-timer-mutationen-im-referenzclient-22112026) ·
<a name="apiv1f51--public-v1-native-timer-reads-22112026"></a>[API.V1.F5.1 – Public-v1 Native-Timer-Reads (22.11.2026)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#apiv1f51--public-v1-native-timer-reads-22112026) ·
<a name="apiv1f73--kombinierter-device-resume-vertrag-22112026"></a>[API.V1.F7.3 – Kombinierter Device-Resume-Vertrag (22.11.2026)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#apiv1f73--kombinierter-device-resume-vertrag-22112026) ·
<a name="apiv1f72--device-player-profilstatus-22112026"></a>[API.V1.F7.2 – Device-Player-Profilstatus (22.11.2026)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#apiv1f72--device-player-profilstatus-22112026) ·
<a name="apiv1f71--device-recording-session-nativer-player-und-tonspuren-22112026"></a>[API.V1.F7.1 – Device Recording Session: nativer Player und Tonspuren (22.11.2026)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#apiv1f71--device-recording-session-nativer-player-und-tonspuren-22112026) ·
<a name="apiv1f6--öffentliche-markscut-anbindung-als-quellkandidat-22112026"></a>[API.V1.F6 – öffentliche Marks/Cut-Anbindung als Quellkandidat (22.11.2026)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#apiv1f6--öffentliche-markscut-anbindung-als-quellkandidat-22112026) ·
<a name="apiv1f5--timer-suchtimer-interop-verschoben-21112026"></a>[API.V1.F5 – Timer-/Suchtimer-Interop verschoben (21.11.2026)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#apiv1f5--timer-suchtimer-interop-verschoben-21112026) ·
<a name="apiv1f4--recording-metadata-artwork-client-parität-21112026"></a>[API.V1.F4 – Recording-/Metadata-/Artwork-Client-Parität (21.11.2026)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#apiv1f4--recording-metadata-artwork-client-parität-21112026) ·
<a name="apiv1f3--public-v1-reads-für-discovery-sender-epg-und-suche-21112026"></a>[API.V1.F3 – Public-v1-Reads für Discovery, Sender, EPG und Suche (21.11.2026)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#apiv1f3--public-v1-reads-für-discovery-sender-epg-und-suche-21112026) ·
<a name="apiv1f2--dokumentierte-authentifizierungsparität-21112026"></a>[API.V1.F2 – dokumentierte Authentifizierungsparität (21.11.2026)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#apiv1f2--dokumentierte-authentifizierungsparität-21112026) ·
<a name="apiv1f1--quellinventur-und-paritätsklassifikation-21112026"></a>[API.V1.F1 – Quellinventur und Paritätsklassifikation (21.11.2026)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#apiv1f1--quellinventur-und-paritätsklassifikation-21112026) ·
<a name="pwa--home-performance--pausiert-maintainerentscheidung-2026-11-21"></a>[PWA / Home performance — PAUSIERT (Maintainerentscheidung 2026-11-21)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#pwa--home-performance--pausiert-maintainerentscheidung-2026-11-21) ·
<a name="public-api-v1--searchtimer-yavdr-web-praxisabnahme-17112026"></a>[Public API v1 – SearchTimer yaVDR-Web-Praxisabnahme (17.11.2026)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#public-api-v1--searchtimer-yavdr-web-praxisabnahme-17112026) ·
<a name="public-api-v1--dokumentations-closeout-und-tatsächliche-freigabegrenzen-24102026"></a>[Public API v1 – Dokumentations-Closeout und tatsächliche Freigabegrenzen (24.10.2026)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#public-api-v1--dokumentations-closeout-und-tatsächliche-freigabegrenzen-24102026) ·
<a name="historical-public-api-v1-integration-checkpoint-23102026-superseded-by-2410-closeout"></a>[Historical Public API v1 integration checkpoint (23.10.2026; superseded by 24.10. closeout)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#historical-public-api-v1-integration-checkpoint-23102026-superseded-by-2410-closeout) ·
<a name="public-v1-recording-r2r3--real-yavdr-acceptance-closed-2026-10-21"></a>[Public-v1 Recording R2/R3 — REAL yaVDR acceptance CLOSED (2026-10-21)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#public-v1-recording-r2r3--real-yavdr-acceptance-closed-2026-10-21) ·
<a name="post-r3-public-v1-execution-checkpoint--adr-0068-router-modularization-closed-2026-10-22"></a>[Post-R3 Public-v1 execution checkpoint — ADR-0068 router modularization CLOSED (2026-10-22)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#post-r3-public-v1-execution-checkpoint--adr-0068-router-modularization-closed-2026-10-22) ·
<a name="adr-0068-closeout--merged-and-source-ci-accepted-2026-10-22"></a>[ADR-0068 closeout — merged and source-CI accepted (2026-10-22)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#adr-0068-closeout--merged-and-source-ci-accepted-2026-10-22) ·
<a name="public-api-v1-e1--source-merged-post-merge-ci-passed-2026-10-22"></a>[Public API v1 E1 — source merged, post-merge CI passed (2026-10-22)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#public-api-v1-e1--source-merged-post-merge-ci-passed-2026-10-22) ·
<a name="public-api-v1-e2--source-closeout-bounded-native-create-hardware-pass-2026-10-22"></a>[Public API v1 E2 — source closeout, bounded native CREATE hardware PASS (2026-10-22)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#public-api-v1-e2--source-closeout-bounded-native-create-hardware-pass-2026-10-22) ·
<a name="consolidated-api-v1--vidaa-timer-work-2026-10-19-hardware-create-accepted-for-one-bounded-case"></a>[Consolidated API v1 / VIDAA Timer work (2026-10-19, hardware CREATE accepted for one bounded case)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#consolidated-api-v1--vidaa-timer-work-2026-10-19-hardware-create-accepted-for-one-bounded-case) ·
<a name="publicnative-timer-specification-boundary-preserved-2026-10-19"></a>[Public/native Timer specification boundary preserved (2026-10-19)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#publicnative-timer-specification-boundary-preserved-2026-10-19) ·
<a name="native-timer-modify-contract-openapi-and-focused-test-2026-10-19"></a>[Native Timer MODIFY contract, OpenAPI and focused test (2026-10-19)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#native-timer-modify-contract-openapi-and-focused-test-2026-10-19) ·
<a name="public-native-timer-modification-http-request-contract-2026-10-19"></a>[Public native Timer modification HTTP request contract (2026-10-19)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#public-native-timer-modification-http-request-contract-2026-10-19) ·
<a name="explicit-device-grants-for-timer-modifydelete-2026-10-19"></a>[Explicit Device grants for timer MODIFY/DELETE (2026-10-19)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#explicit-device-grants-for-timer-modifydelete-2026-10-19) ·
<a name="native-modify-joined-the-productive-daemon-polling-loop-2026-10-19"></a>[Native MODIFY joined the productive Daemon polling loop (2026-10-19)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#native-modify-joined-the-productive-daemon-polling-loop-2026-10-19) ·
<a name="native-updatetoggle-productive-runner-2026-10-19-source"></a>[Native UPDATE/TOGGLE productive runner (2026-10-19, source)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#native-updatetoggle-productive-runner-2026-10-19-source) ·
<a name="direct-native-modify-readback-reader-2026-10-19"></a>[Direct native MODIFY readback reader (2026-10-19)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#direct-native-modify-readback-reader-2026-10-19) ·
<a name="modify-durable-control-plane-operation-outcomes-2026-10-19"></a>[MODIFY durable Control-Plane operation outcomes (2026-10-19)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#modify-durable-control-plane-operation-outcomes-2026-10-19) ·
<a name="modify-agent-typed-result-wired-to-durable-statestore-2026-10-19"></a>[MODIFY Agent typed result wired to durable StateStore (2026-10-19)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#modify-agent-typed-result-wired-to-durable-statestore-2026-10-19) ·
<a name="timer-modify-native-result-evidence-2026-10-19"></a>[Timer MODIFY native result evidence (2026-10-19)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#timer-modify-native-result-evidence-2026-10-19) ·
<a name="public-timer-modify--agent-capability-lifecycle-2026-10-19"></a>[Public Timer MODIFY – Agent capability lifecycle (2026-10-19)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#public-timer-modify--agent-capability-lifecycle-2026-10-19) ·
<a name="native-timer-delete-expiry-regression-2026-10-19"></a>[Native Timer DELETE expiry regression (2026-10-19)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#native-timer-delete-expiry-regression-2026-10-19) ·
<a name="agent-delete-result-replay-persistence-corrected-2026-10-19"></a>[Agent DELETE result replay persistence corrected (2026-10-19)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#agent-delete-result-replay-persistence-corrected-2026-10-19) ·
<a name="phase-64-agent-delete-contract-check-recognizes-bounded-daemon-consumer-2026-10-19"></a>[Phase-64 Agent DELETE contract check recognizes bounded daemon consumer (2026-10-19)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#phase-64-agent-delete-contract-check-recognizes-bounded-daemon-consumer-2026-10-19) ·
<a name="delete-successor-architecture-check-fix-2026-10-19"></a>[DELETE successor architecture-check fix (2026-10-19)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#delete-successor-architecture-check-fix-2026-10-19) ·
<a name="real-public-v1-one-shot-timer-create-acceptance-2026-10-19-current-evidence"></a>[Real public-v1 one-shot Timer CREATE acceptance (2026-10-19; current evidence)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#real-public-v1-one-shot-timer-create-acceptance-2026-10-19-current-evidence) ·
<a name="native-delete-absence-verification-now-covered-by-successor-guards-2026-10-19"></a>[Native DELETE absence verification now covered by successor guards (2026-10-19)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#native-delete-absence-verification-now-covered-by-successor-guards-2026-10-19) ·
<a name="typed-delete-executor-guard-follows-its-extracted-helper-2026-10-19"></a>[Typed DELETE executor guard follows its extracted helper (2026-10-19)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#typed-delete-executor-guard-follows-its-extracted-helper-2026-10-19) ·
<a name="native-delete-capability-lifecycle-fixed-2026-10-19"></a>[Native DELETE capability lifecycle fixed (2026-10-19)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#native-delete-capability-lifecycle-fixed-2026-10-19) ·
<a name="native-delete-repository-successor-boundary-2026-10-19"></a>[Native DELETE repository successor boundary (2026-10-19)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#native-delete-repository-successor-boundary-2026-10-19) ·
<a name="http-delete-fallback-compatibility-correction-2026-10-19"></a>[HTTP DELETE fallback compatibility correction (2026-10-19)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#http-delete-fallback-compatibility-correction-2026-10-19) ·
<a name="native-delete-successor-architecture-guards-updated-2026-10-19"></a>[Native DELETE successor architecture guards updated (2026-10-19)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#native-delete-successor-architecture-guards-updated-2026-10-19) ·
<a name="native-timer-delete-api-v1-admission-integrated-2026-10-19-source"></a>[Native Timer DELETE API-v1 admission integrated (2026-10-19; source)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#native-timer-delete-api-v1-admission-integrated-2026-10-19-source) ·
<a name="native-delete-productive-daemon-pipeline-linked-2026-10-19-source"></a>[Native DELETE productive daemon pipeline linked (2026-10-19; source)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#native-delete-productive-daemon-pipeline-linked-2026-10-19-source) ·
<a name="native-delete-durable-control-plane-outcome-application-2026-10-19"></a>[Native DELETE durable Control-Plane outcome application (2026-10-19)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#native-delete-durable-control-plane-outcome-application-2026-10-19) ·
<a name="native-delete-agent-typed-outcome-persistence-2026-10-19-source"></a>[Native DELETE Agent typed outcome persistence (2026-10-19; source)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#native-delete-agent-typed-outcome-persistence-2026-10-19-source) ·
<a name="integration-ci-guard-correction-2026-10-19"></a>[Integration CI guard correction (2026-10-19)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#integration-ci-guard-correction-2026-10-19) ·
<a name="public-v1-native-timer-detail-get-wired-2026-10-19-ci-pending"></a>[Public-v1 native Timer detail GET wired (2026-10-19, CI pending)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#public-v1-native-timer-detail-get-wired-2026-10-19-ci-pending) ·
<a name="native-timer-single-resource-revision-evidence-2026-10-19-source-only"></a>[Native Timer single-resource revision evidence (2026-10-19; source-only)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#native-timer-single-resource-revision-evidence-2026-10-19-source-only) ·
<a name="public-v1-native-timer-delete-source-preflight-2026-10-19"></a>[Public-v1 native Timer DELETE source preflight (2026-10-19)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#public-v1-native-timer-delete-source-preflight-2026-10-19) ·
<a name="agent-autostart-packaging-handoff-and-next-timer-v1-gates-2026-10-19"></a>[Agent autostart packaging handoff and next Timer v1 gates (2026-10-19)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#agent-autostart-packaging-handoff-and-next-timer-v1-gates-2026-10-19) ·
<a name="historical-2026-10-18-standalone-slice-2-timeline-superseded-as-current-branch-status"></a>[Historical 2026-10-18 standalone Slice-2 timeline (superseded as current branch status)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#historical-2026-10-18-standalone-slice-2-timeline-superseded-as-current-branch-status) ·
<a name="native-capability-and-vdr-local-clock-findings-2026-10-18"></a>[Native capability and VDR-local clock findings (2026-10-18)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#native-capability-and-vdr-local-clock-findings-2026-10-18) ·
<a name="slice-2-backend-clock-assembly-and-conflict-interface-audit-2026-10-18"></a>[Slice-2 backend CLOCK assembly and conflict-interface audit (2026-10-18)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#slice-2-backend-clock-assembly-and-conflict-interface-audit-2026-10-18) ·
<a name="local-installed-clock-rejection-and-source-hardening-2026-10-18"></a>[Local installed CLOCK rejection and source hardening (2026-10-18)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#local-installed-clock-rejection-and-source-hardening-2026-10-18) ·
<a name="slice-2-native-prospective-conflict-decision-kernel-2026-10-18"></a>[Slice-2 native prospective conflict decision kernel (2026-10-18)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#slice-2-native-prospective-conflict-decision-kernel-2026-10-18) ·
<a name="slice-2-native-read-only-prospective-candidate-producer-2026-10-18"></a>[Slice-2 native read-only prospective candidate producer (2026-10-18)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#slice-2-native-read-only-prospective-candidate-producer-2026-10-18) ·
<a name="current-verified-position"></a>[Current verified position](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#current-verified-position) ·
<a name="post-phase-69-recording-r2-and-vidaa-device-status--main-as-of-2026-10-11"></a>[Post-Phase-69 Recording R2 and VIDAA Device status — `main` as of 2026-10-11](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#post-phase-69-recording-r2-and-vidaa-device-status--main-as-of-2026-10-11) ·
<a name="phase-66-and-post-phase-completion-state"></a>[Phase 66 and post-phase completion state](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#phase-66-and-post-phase-completion-state) ·
<a name="current-accepted-home-boundary"></a>[Current accepted Home boundary](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#current-accepted-home-boundary) ·
<a name="current-accepted-recording-detail-boundary"></a>[Current accepted Recording detail boundary](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#current-accepted-recording-detail-boundary) ·
<a name="live-tv-lifecycle-stabilization"></a>[Live-TV lifecycle stabilization](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#live-tv-lifecycle-stabilization) ·
<a name="performance-boundary-retained"></a>[Performance boundary retained](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#performance-boundary-retained) ·
<a name="completed-platform-foundations-retained"></a>[Completed platform foundations retained](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#completed-platform-foundations-retained) ·
<a name="completed-phase-67-boundary"></a>[Completed Phase-67 boundary](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#completed-phase-67-boundary) ·
<a name="historical-evidence-rule"></a>[Historical evidence rule](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/CURRENT.md#historical-evidence-rule)

</details>
