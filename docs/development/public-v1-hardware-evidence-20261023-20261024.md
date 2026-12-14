# Public API v1 — historical acceptance evidence (23.–24.10. and 17.11.2026)

Original records from the [central F8 acceptance matrix](public-v1-final-hardware-acceptance.md). The central matrix remains the sole active acceptance plan. Earlier release checkpoints are preserved as evidence, not renewed test orders.

## ST.V1.7 – früherer Source-Checkpoint (17.11.2026, historisch)

Code-Kandidat `ac3d304671cd27ae304674d6611e5790cfcd5b64`: vorhandene Browser-Administrator-Session,
Public-v1-LIST/DETAIL/VERSION, gespeicherte PREVIEW, alle vier native
CAS-Mutationsaktionen und Operations-SSE im Webfrontend integriert.
Mock-DOM-Regression bestätigt diese JS-Flows, C++- und Hardware-Nachweis
offen. Der explizite SearchTimer-EPG-Refresh wechselt auf den bestehenden
60-Sekunden-EPG-Transport; echter 503-Fix noch nicht abgenommen.
Bereits bestätigter inaktiver Browser-CREATE mit Operation
`op_b7855877623c100f3402381d245ab4d2` (`succeeded`) und die zwei
vorhandenen inaktiven Testregeln bleiben Ausgangspunkt der noch fehlenden
kontrollierten UPDATE/ACTIVATE/DEACTIVATE/DELETE- und Preview-Prüfung.
Kein erneuter CREATE der beiden Regeln und keine Wiederholung bestätigter
Provider-/Geräte-Tests. Aktiver CREATE und Device-Endabnahme bleiben offen.



## Integration-Checkpoint auf `main` (23.10.2026; keine Endabnahme)

| Prüfebene | Nachweis / Status | Grenze und nächste Prüfung |
| --- | --- | --- |
| Quellcode integriert | R1–R3, ADR-0068 (#517), E1 (#519), E2, M1, M2, S1, P1 [#524](https://github.com/hotzenplotz5/vdr-suite/pull/524) merged at `052350714f5b5904a969158925cb05d8f39aed78`; Unified Acceptance Runner [#526](https://github.com/hotzenplotz5/vdr-suite/pull/526) merged at `096a04ad0e6a4eb2555292929d1373df549780bc` | Keine Behauptung einer durchgehenden produktiven Runtime- oder installierten Release-Kette ohne Code-Inventur |
| Produktivpfad verdrahtet | PR #526 beschreibt die bestehende native SearchTimer UPDATE/ACTIVATE/DEACTIVATE/DELETE-Kette, TimerIntent/Assignment atomare Aufnahme/Agent-/native Readback-Kette sowie P1-Source-Komponenten | Am gemeinsamen HEAD anhand Runtime-Komposition, SecurityHttpGate, Grants, Agent/SuiteBridge, Browser/Device/JS und OpenAPI einzeln nachprüfen; SearchTimer CREATE nutzt weiterhin RESTfulAPI, **keine** native epgsearch-CAS-CREATE-Garantie |
| Tests / CI | PR #526 nennt die erfolgreichen exakten PR-Head-Läufe [VDR-Suite CI #40008988460](https://github.com/hotzenplotz5/vdr-suite/actions/runs/40008988460) und [Unified Runner #40008988457](https://github.com/hotzenplotz5/vdr-suite/actions/runs/40008988457); SearchTimer CREATE Regression explizit **mock only**. | Ergebnisse gelten für den jeweiligen getesteten HEAD, nicht als automatisch erneute Tests am dokumentationsaktualisierten `main` oder reale Gerätetests; exakte Integrations-SHA-Nachweise vor Release ermitteln |
| Reales yaVDR | Bestehende GET-/Security-Nachweise **plus echte Schreibabnahmen**: Public-v1 Native Timer CREATE/UPDATE/TOGGLE OFF/TOGGLE ON/DELETE am 21.10.; Public-v1 EPG-TimerIntent CREATE am 19.10.; Public-v1 Recording RENAME/MOVE/DELETE am 21.10.; direkter RESTfulAPI-SearchTimer CREATE/UPDATE/DELETE-Lifecycle mit Readback | Einzelne ACCEPTED-PASS niemals erneut ausführen. Gemeinsamer neuer Installationskandidat, native SearchTimer-Public-v1-CAS-Kette und Geräte-E2E bleiben gesondert; vier historische `outcome_unknown` nie blind wiederholen |
| Offen/blockiert | Finaler einheitlicher Release-Kandidat, Browser↔Device/VIDAA-Playback, **nur noch nicht abgedeckte** Operations-/Recovery-Randfälle, Public-v1-SearchTimer-CAS und CREATE-Garantie, Agent-Boot/Recovery | Bestehende echten Timer-/Recording-/Provider-Schreib-PASS sind verbindlich zu übernehmen, nicht zu wiederholen; keine neuen produktiven Mutationen, Neustarts oder DB-Reparaturen ohne separate Freigabe |



## Abgleich der bereits akzeptierten yaVDR-Evidenz (24.10.2026; noch keine Gesamtfreigabe)

**Quellprovenienz:** Der geprüfte und auf dem yaVDR installierte Produkt-SHA ist
`463275be53e05db2fd5f09b02d3c98648e82cec0`; GitHub-`main` steht
bei `9cf93fc231fd34be4732caa9d83ae9be843e4e8b` (sechs nachfolgende
Commits; keine Divergenz). Der Versionsstring `0.14.1` identifiziert keinen
Build. Die separate installierte Binäridentität war zuvor nachgewiesen; die
Übertragung dieser Identität auf den neueren `main` ist **nicht** bewiesen.

**Änderungswirkung des sechs-Commit-Deltas:** (a) `mk/install.mk` liefert
`api/session-frontend-sync.js`, `platform/public-url.js` und
`home-recording-discovery.js` künftig mit; die drei Dateien waren auf
dem manuellen yaVDR-Install bereits bytegenau mit dem geprüften SHA verglichen
(3/3 PASS), sodass fehlende `dpkg-query`-Eigentümerschaft **kein Fehler** ist.
(b) `web/frontend/tests/test_live_tv_eof_recovery.js` prüft nun die
Produktiv-Bundle-Reihenfolge und installierte HTML-Script-Abhängigkeiten; das
Session-Modul wird über `channel-day-program.js` eingebunden, nicht zusätzlich
als eigenes HTML-Script. (c) `SuiteBridgeLocalControlTransport` meldet
`VideoDirectory` auf dem lokalen Socket explizit als unverfügbar, weil
`VPATH 1` den SVDRP-Transport voraussetzt, und besitzt eine gezielte
Unit-Regression. Die produktive `DaemonRuntimeInitialization` verwendet
für die VPATH-Abfrage ausdrücklich `SuiteBridgeSvdrpTransport`. Ob der
laufende Host den nativen Video-Root tatsächlich erhält und auswählt,
bleibt ohne neue Live-Evidenz offen. Bei unverfügbarem VPATH ohne
explizite Konfiguration existiert ein Legacy-Root-Fallback: Vor
Recording-Schreibaktionen dessen tatsächliche Übereinstimmung mit dem
VDR-Videoverzeichnis kontrollieren, keine Annahme aus der Source.
(d) unbenutzte Helper für NativeTimerDeleteAssignment wurden entfernt;
die Klammerung einer bestehenden Deadline-Bedingung verändert ihre Semantik
nicht. Die alten API-Read-PASS sind davon nicht pauschal entwertet.
Für dieselbe unveränderte Produkt-Codebasis liegen mittlerweile grüne
Source-CI-Läufe vor: [VDR-Suite CI #11052](https://github.com/hotzenplotz5/vdr-suite/actions/runs/40083986261)
für Matrix-Branch `908dbd7e696064f7c3c227eaac10f23600739774` und
[VDR-Suite CI #11054](https://github.com/hotzenplotz5/vdr-suite/actions/runs/40084664261)
für den gesonderten Operation-ID-Runner-Fix-Branch
`d341ee49e1535de0140f01784f231bc0ae85ed68`, jeweils
**alle sechs Jobs SUCCESS**, inklusive Fast-Regression, Packaging,
Frontend und Architektur. Die produktiven C++-/Frontend-Installations-
Änderungen liegen in beiden Fällen unverändert gegenüber `main`.
Das ist Source-/CI-Evidenz; ein versiegeltes LIVE-Deployment
(`RUNTIME_DEPLOYMENT_MATCH=YES`) oder eine native VDR-ABI-Prüfung
wurde dadurch **nicht** erbracht.

**Getrennte Evidenzebenen, ohne überlappende Fallzahlen zu addieren:**

- `UNIT/CONTRACT`: Frühere API-v1-Vertragsbaseline 19/19 PASS und
  sieben fokussierte Blöcke mit insgesamt 59 PASS wurden akzeptiert;
  diese Zahlen können sich überschneiden. Operation-ID: kompatible
  unbekannte ID `op_invalid` -> HTTP 404; 161 Zeichen -> HTTP 400,
  **2 PASS, 0 FAIL**. Bereits persistierte historische Operations-IDs
  bis 160 Zeichen bleiben gültig; der neue ID-Ausgabeformatvertrag darf
  nicht rückwirkend als Parserzwang gelten.
- `PRODUCTION-INTEGRATION`: Installierte Daemon-Quellidentität zuvor
  separat geprüft; drei benannte manuell installierte Frontend-Dateien
  **3/3 bytegenau PASS**. Dies ersetzt weder einen kanonischen
  `RUNTIME_DEPLOYMENT_MATCH=YES`-Nachweis für den *neuen* Kandidaten
  noch das komplette Browser-/Agent-/Client-Ende-zu-Ende.
- `CI`: Frühere erfolgreiche exakt gepinnte PR-#526-Läufe bleiben
  gültig für ihre damalige Source-Eingabe. Am unveränderten
  `main`-Produktcode `9cf93fc...` sind auf den abgeleiteten Branches
  nun [CI #11052](https://github.com/hotzenplotz5/vdr-suite/actions/runs/40083986261)
  (Matrix-Doku) und
  [CI #11054](https://github.com/hotzenplotz5/vdr-suite/actions/runs/40084664261)
  (separater Runner-/OpenAPI-Fix) mit jeweils **6/6 erfolgreichen Jobs**
  abgeschlossen. [API-v1-Acceptance Runner #64](https://github.com/hotzenplotz5/vdr-suite/actions/runs/40084664255)
  ist für den damaligen Fix-HEAD ebenfalls **SUCCESS**.
  [PR #537](https://github.com/hotzenplotz5/vdr-suite/pull/537) ist
  nach vollständigem final-head CI **gemergt**; `main` enthält die
  Runner-/OpenAPI-Korrektur seit `24ae37888a810b2058ff8181b680e850e9f4c9d1`.
  Die zentrale Matrix bleibt unabhängig von einem PR-Status der
  einzige Abnahmeort. Die GitHub-Commit-Statusabfrage allein
  belegt weiterhin keine weiteren nicht gelisteten CI-Gates. Ein CI-PASS
  ersetzt keine REAL-VDR- oder installierte Build-Evidenz.
- `REAL-VDR`: Ergänzend zu den älteren historischen Proben sind akzeptiert:
  Device-Lifecycle, ETag/304, ohne Auth/401; Human Credential und Session
  Collection/Detail/304; Pending Pairings (0); Admin-Login/Logout:
  **12 PASS / 0 FAIL / 0 SKIP / 0 BLOCKED**. Playback-Account-Zuordnung
  des bereits gepaarten Hisense (Inventar, GET 200, JSON, no-store,
  nosniff, 401/400/404): **11 PASS / 0 FAIL / 0 BLOCKED**.
  **Kein verknüpfter Human Account** ist zulässiger Ist-Zustand,
  kein Fehler und kein Auftrag zur Account-Mutation. Ubuntu-SVDRP
  `LSTT`: **0 reale Timer**; Public-v1 `native-timers` für
  `default`: **0 Timer**, **Abgleich PASS**, Admin-Login/Logout
  PASS. Ein nicht vorhandener Timer kann kein Timer-Detail-/ETag-Fixture
  ersetzen. Frühere Discovery/Capabilities, Channels/EPG,
  EPG-/Recording-Suche, reale Artwork-Bytes, TimerAssignments,
  Grants/ETags und negative Auth-/Backend-GET-Prüfungen bleiben akzeptiert.
  Die ursprüngliche 30-PASS/7-SKIP/17-BLOCKED-Matrixprobe ist
  **nicht** der aktuelle kumulative Abschlussstatus.

**Nachgeholter Abgleich realer Schreibabnahmen (nicht erneut testen):**

- **Public-v1 Native Timer – vollständige reale Hardware-Abnahme 21.10.2026:**
  [Originalprotokoll](native-timer-api-v1-yavdr-hardware-acceptance-20261021.md),
  yaVDR VDR 2.8.3, Backend `default`, Native SuiteBridge SVDRP
  und RESTfulAPI Readback. Zwei eigenständige ausdrücklich testweise
  angelegte künftige Timer-Fixtures. Nach der ersten
  `UPDATE=failed_verified`- und späteren `TOGGLE_OFF=failed_verified`-
  No-Effect-Beobachtung erfolgte **kein Redispatch**. Im zweiten
  Journal war das kontrollierte Endergebnis
  `HARDWARE_ACCEPTANCE=PASS CREATE UPDATE TOGGLE_OFF_RECOVERY TOGGLE_ON DELETE`
  mit nativer Änderung und finaler bestätigter Timer-Abwesenheit.
  Der Unterschied zwischen erfolgreich kontrolliertem Fixture und
  weiterhin ungelösten *anderen* historischen Operations ist strikt.
- **Public-v1 EPG-TimerIntent/native CREATE 19.10.2026:**
  [Originalvertrag mit Live-Nachweis](../../api/epg-timer-intents.md),
  installierter `git-f7e341ad6b97`, echter Device-POST
  `/api/v1/epg/timer-intents` für *Tagesschau* am 20.10.,
  `OPERATION_STATE=succeeded`, `VDR_READBACK=PASS`,
  `TEST_RESULT=PASS`; testweises Device widerrufen.
  [Phase-69.C-Closeout](phase-69c-closeout.md) bestätigt zusätzlich
  an einer echten gebundenen Native-Timer-CREATE-Fixture auf VDR 2.7.9
  Replay mit genau einem Command, 409, 412 und Daemon-Neustart
  ohne erneuten Dispatch. Diese historische 2.7.9-ABI-Besonderheit
  ist **nicht** als neuer VDR-2.8.3-Buildbeweis auszugeben.
- **SearchTimer realer Provider-Lifecycle:**
  [Original yaVDR-Smoke-Protokoll](searchtimer-yavdr-smoke-test-execution-report.md)
  dokumentiert tatsächliches RESTfulAPI `127.0.0.1:8002`
  `PASS CREATE/READBACK/UPDATE/READBACK/DELETE/READBACK`,
  `Result: SUCCESS`, anschließend native Liste wieder leer.
  Die damalige Suite-Real-Test-Route war absichtlich non-mutating
  beziehungsweise nicht über das versehentlich geprüfte Rectools
  `:8080` erreichbar. Daher **Provider-CRUD nachgewiesen**,
  aber **nicht** als modernes Public-v1-Device-/epgsearch-CAS-HTTP-
  Mutation-Ende-zu-Ende auszugeben. Insbesondere
  Public-v1-CREATE-native-CAS wird nicht erfunden.
- **Public-v1 Recording R2/R3 echte Hardware-Abnahme 21.10.2026:**
  [Originalprotokoll](public-v1-recording-r2r3-hardware-acceptance-20261021.md),
  `13e63d277deb5c9e0230f757a8c5733f6e7b0cbb`,
  ausdrücklich freigegebene *Brisant*-Testaufnahme,
  RENAME/MOVE/DELETE je ausgeführt und providerverifiziert,
  `API_V1_RECORDING_HW_ACCEPTANCE=PASS`; Fixture gelöscht.
  Keine neue Löschung zur bloßen Bestätigung dieser Evidenz.

**Historische Operations und Persistenz:** Vier `outcome_unknown`
(2x SearchTimer CREATE, 1x TimerAssignment/native CREATE,
1x NativeTimerBinding TOGGLE), sieben wechselseitig konsistente
bound/managed-Bindings und zwei `expected_transition` mit
`missing_since` bleiben wie zuvor klassifiziert. Das historische
native TOGGLE-Agent-Result enthält **keine typisierte
No-Effect-Evidenz** (Result-Evidence leer/NULL) und darf nicht aus
generischem `not_started / verified / rejected / fenced`
rekonstruiert werden. Kein Redispatch, keine automatische Recovery,
keine künstlich ergänzten Resultate, keine direkte SQLite-Reparatur.
Ein neues identisches SQLite-Aggregat ist **nicht** erforderlich.
Diese Altzustände sind ohne autoritative Evidenz **BLOCKED**, nicht
als frische Source-Fehlerdiagnose oder Erfolg zu werten.

**Entscheidungsabhängigkeiten bis zur Releasefreigabe:**

1. Exakten **gemeinsamen Produktkandidaten** nach Source-/CI-/Kompositions-
   und Installationsprüfung festlegen; geänderte Frontend-/Transportflächen
   fokussiert validieren, akzeptierte unveränderte Read-Tests nicht erneut
   ausführen. Der neue `main` ist *Source-Kandidat*, nicht automatisch
   der laufende Build.
2. **SearchTimer:** Reguläres epgsearch. CREATE per RESTfulAPI, Verwaltung per Standard-SVDRP. SQLite-CAS und Readback sind keine native atomare CAS. Nur neue Public-v1-Verwaltung gezielt real abnehmen; bestandene Provider- und Browser-CREATE-Nachweise bleiben gültig.
3. **Bereits bestandene Schreib-Fixtures nicht wiederholen:** Public-v1
   Native-Timer-Lifecycle, EPG-TimerIntent CREATE, Recording RENAME/MOVE/DELETE
   und RESTfulAPI-SearchTimer-CRUD sind reale historische PASS (Details unten).
   Nur tatsächlich *andere* neue Public-v1-/Provider-/Agent-/Recovery-Teile
   bleiben nach geeigneter Identität/Backup-/Rollback- und gesonderter
   ausdrücklicher Freigabe noch gezielt abzunehmen. Kein Eingriff in
   vorhandene Timer, Aufnahmen oder Regeln.
4. **VIDAA E2E:** Die vorhandenen 1.895 positiven historischen
   Device-SecurityGate-Ereignisse sind gültige Auth-Evidenz, aber
   keine HTTP-Payload-/Live-TV-/Recording-/Track-/Resume-Bestätigung.
   Für frische Device-HTTP-Anfragen ein vom **TV selbst** ausgeführter,
   autorisierter Request; kein Admin-Cookie als Device-Credential,
   keine Secret-Extraktion/Rotation/Neukopplung. Human↔Device-Resume
   nur bei separat erlaubter Account-Zuordnung.
5. Negativ-, Parallelitäts-, Restart-, Recovery- und Rollbackfälle
   pro tatsächlich unterstütztem Schreibvertrag, einschließlich
   Ausfall vor/nach Backend-Write, bleiben mit Source-/Hardwarebelegen
   zu schließen; alte Unknowns sind kein geeignetes Test-Fixture.
   Finales Freigabeprotokoll verlangt exakte Candidate-/CI- und
   REAL-VDR-Belegkette, nicht nur HTTP 200.

**Source-Korrektur an echter Abnahmeabweichung:** 
[PR #537](https://github.com/hotzenplotz5/vdr-suite/pull/537)
wurde aus HEAD `e4d9976840823b39fb7af2bec27de7bf38932f28`
nach erfolgreicher
[Runner-CI #66](https://github.com/hotzenplotz5/vdr-suite/actions/runs/40086067582)
und [Source-CI #11057](https://github.com/hotzenplotz5/vdr-suite/actions/runs/40086067554)
in `main` gemergt (Merge `24ae37888a810b2058ff8181b680e850e9f4c9d1`).
Damit unterstützt der read-only Acceptance-Runner historische persistierte
Operation-IDs bis 160 ASCII-Bytes ohne Änderung des produktiven Daemons
oder des `op_`-Neuausgabeformats. Die negativen Grenzen (161 Zeichen,
Pfad-/Query-Zeichen sowie eigenständiges `.` und `..`) sind durch
Offline-Regressionsfälle geprüft; OpenAPI und README sind abgeglichen.
Diese Korrektur bestätigt **keine** unbekannte historische Operation
und begründet **keine** erneute Hardware-Probe.

**OpenAPI-Deckung (Source-Inventar):** Alle **27/27** im bestehenden
`tools/api-v1-acceptance/cases.py`-Runner erforderlichen Routen
sind als Pfade in `api/openapi.json` vorhanden. Dies ist
**nur UNIT/CONTRACT-Inventar**. Die OpenAPI-Datei kennzeichnet sich
weiterhin als `partial`; ihre vollständige API-v1-Route-/Methoden-
und SDK-Parität wird durch den 27/27-Abgleich **nicht** behauptet.

**Operative TV-Zugangsgrenze am 24.10.2026:** Der Betreiber hat derzeit **keinen Zugriff auf den Hisense-TV**. Alle aktuellen VIDAA-/Device-HTTP-/Live-TV-/Playback-/Resume-Handprüfungen sind deshalb ausdrücklich **BLOCKED: TV_ACCESS_UNAVAILABLE**, nicht FAILED und nicht erneut anzufordern. Die bereits akzeptierten 1.895 historischen Device-Gates bleiben unverändert. Bis der Betreiber von sich aus wieder TV-Zugriff bestätigt, ausschließlich unabhängige Source-, CI-, Kompositions-, Security- und dokumentarische Arbeiten fortsetzen. Kein neuer TV-Testblock und kein Credential-/Pairing-Ersatzversuch.

**Safety Gate:** `RELEASE=BLOCKED` bis diese externen Entscheide
und produktiven Pfadnachweise vorliegen. Keine Installation, kein Build,
kein VDR-Neustart, keine Mutation und keine Account-Verknüpfung durch
diese Dokumentationsfortschreibung.



## Vorläufige reale yaVDR-Teilnachweise – keine Endabnahme (23.10.2026)

Diese Tabelle dokumentiert vorhandene **produktive Lese-Evidenz**; akzeptierte echte Schreib-Evidenz steht nun ausdrücklich in der zentralen kumulativen Matrix und ihrem unmittelbar vorangestellten Quellenabgleich, ohne die offene Gesamt-Release-Abnahme vorzeitig abzuhaken. **Die Phase 0-/Mutation-/TV-Voraussetzungen bleiben offen.** Eine historische Autorisierungsentscheidung und ein gegenwärtiger fachlicher API-Lese-PASS sind unterschiedliche Ebenen.

| Ebene | Exakte Herkunft | Ergebnis | Was dadurch *nicht* nachgewiesen ist |
| --- | --- | --- | --- |
| REAL-VDR / Human-Browser-GET | Installierter Daemon `git-68f6d05f0ed6`, Admin-Session Login `vdr-suite`, Backend `default`, Runner `08a651e63e4ba8672793c673c81f5597a416197a`, 23.10.2026 16:39–16:40 UTC | **30 PASS / 0 FAIL / 7 SKIP / 17 BLOCKED**, INCOMPLETE; Discovery, EPG, Recording-GET und Artwork-Binary real ausgeführt | Sämtliche 17 BLOCKED- und 7 SKIP-Fälle, kontrollierte Mutationen, Device-MediaSession-/TV-Ende-zu-Ende, finale Candidate-Identität |
| REAL-VDR / historisches Device-SecurityGate | **Vollständige UTC-Zeitfensterabfrage** (`AUDIT_WINDOW: FULL_QUERY`, vorbehaltlich noch gespeicherter Events) in der laufenden yaVDR-SQLite, Gerät `Hisense VIDAA TV`, Actor-Typ `service`, Auth-Status `authenticated`, Scope `default`, letzte positive Entscheidung **2026-10-21T22:21:09Z** | **1.895 historisch erfolgreich autorisierte Device-Gate-Ereignisse:** `channels.view=287`, `epg.view=834`, `recordings.view=503`, `timers.view=54`, `searchtimers.view=46`, `media.live.play=114`, `media.recording.play=57`. Echte Host-Ausgabe `DEVICE_AUTHENTICATED_GATE=PASS`, `RESULT=HISTORICAL_DEVICE_GATE_PASS`. Vorherige 500-Ereignis-Stichprobe ist ersetzt. | Kein HTTP-200-/Payload-Beweis, kein nativer Provider-/Operation-Readback, kein TV-Bild/Ton, kein Resume-Endergebnis, keine aktuell erneuerte Device-Anmeldung und kein Nachweis des Daemon-Builds zum historischen Ereigniszeitpunkt |
| REAL-VDR / historisches Timer-Device-SecurityGate | Gleiches Audit, vorhandenes aktives `yaVDR Timer Hardwaretest`, Backend `default`, letztes `allowed` **2026-10-20T13:38:58Z** | `epg.view=16`, `timers.view=35` erlaubte historische Gate-Ereignisse, kein Partial-Hinweis | Timer-/Operation-Abschluss oder schreibende Pfade |
| REAL-VDR / Timer-/Operation-Persistenz | yaVDR SQLite `mode=ro`, Backend `default`, Runner `0ef0f0b3e8a0be081fad38bd0a5a923ec60b0a6d`, tatsächlicher Hostlauf 23.10.2026 | **7 von 7** `bound` TimerAssignments und **7 von 7** `managed` NativeTimerBindings sind gegenseitig identitäts- und generationstreu verknüpft, keine fehlenden Links. **2** gebundene Bindings haben abweichende Drift-/Missing-/Verification-Flags. **1** `provisioning` Assignment älter als 24h. **4** `outcome_unknown` Operations älter als 24h; **1** davon mit überschrittener **Dispatch-Deadline** (keine Reconciliation-Deadline). Alle managed-Binding-Verifizierungsreferenzen verweisen auf bestehende erfolgreiche Operations. | Kein aktueller nativer Timer-Readback, keine HTTP-v1-Detailantwort und keine Ursache/erlaubte Wiederholung der vier unbekannten Operations nachgewiesen; **keine automatische erneute Ausführung** |
| REAL-VDR / Altzustand-Klassifikation | yaVDR SQLite Read-only, Backend `default`, Runner `cd70cbcfcc7fa55d582facf977568b2d6c5eff36`, 23.10.2026 | 7 reziproke bound/managed Links: **5 Drift `none`, 2 Drift `expected_transition` mit gesetztem `missing_since`**, 0 fehlende Verifizierungsreferenzen. Ein `provisioning` Assignment seit >7 Tagen, **ohne** Binding-ID/Managed-Binding. **4 `outcome_unknown`**, alle `readback_required`: 2 SearchTimer, 1 TimerAssignment, 1 NativeTimerBinding; 1 >7 Tage, 3 ohne Dispatch-Deadline, 1 Dispatch-Deadline überschritten. Kein Retry/Reconciliation ausgeführt. | Keine native VDR-Runtime-Wahrheit oder HTTP-Status; erwartete Transition nicht mit externem Delete gleichsetzen, eine Dispatch-Deadline ist kein Reconciliation-Zeitlimit. Ursprünglicher Agent-Command-/Receipt-/Result-Pfad bleibt separat zu korrelieren. |
| REAL-VDR / Agent-Command-Evidenz zu ungeklärten Operations | Echte yaVDR SQLite, `backend=default`, Read-only Runner `46b3c7da72d0d6f7d381c131d7ccf932d8a9ca49`, 23.10.2026 | **4 `outcome_unknown` Operations:** 1 mit Command-Reservierung, 2 mit Backend-Agent-Command, 1 mit `waiting_reconciliation` Command, 2 mit Receipt, 2 mit Command-Result, 1 mit `outcome_unknown` Agent-Result, **0 mit `accepted_by_executor` Agent-Result**. Zähleinheit je Existenzmerkmal: Distinct Operation. | Fehlendes Agent-Result beweist **nicht** ausbleibenden Dispatch; die tatsächliche resultierende native Änderung, HTTP-V1-Ergebnisse und 1:1-Korrelation der möglichen Resultzustände pro Ressourcentyp sind nicht bewiesen. Keine Retries/Reconciliation ausgeführt. |
| REAL-VDR / Ursprüngliche Agent-Ketten nach Ressourcentyp | Backend `default`, yaVDR SQLite read-only, Runner `63b24e8c8fe462b47d721875ba5ce83f86195253`, 23.10.2026 | **1 NativeTimerBinding**: `completed/not_started/verified/rejected`; **1 TimerAssignment**: `waiting_reconciliation/starting/outcome_unknown/outcome_unknown`; **2 SearchTimer**: `no_command/no_result`. SearchTimer-Dispatch kann den direkten SearchTimer-Provider nutzen, weshalb fehlende Agent-Commands nicht per se fehlerhaft sind. | Genaues `action_family`, Agent-Command-Typ und `error_category` noch nicht aus realem Host abgelesen. Keine fachliche abschließende Operation-Finalisierung, kein HTTP- oder natives Readback bewiesen. |
| REAL-VDR / Authentifizierte Agent-Result-Aktion | Echte yaVDR SQLite `mode=ro`, bestehender Runner `8b3c37dfd3b5e82dfbe9068371f6c09b8280f839`, Backend `default`, 23.10.2026 | **1 `NativeTimerBinding/timer.toggle/vdr.timer.toggle`**: Agent `completed`, Dispatch `not_started`, Verification `verified`, Result `rejected`, Error `fenced`; persistente Operation **noch `outcome_unknown`**. **1 `TimerAssignment/timer.create/vdr.timer.create`**: Agent `waiting_reconciliation`, Dispatch `starting`, Verification/Result `outcome_unknown`, Error `executor_unknown`. **2 `SearchTimer/searchtimer.create`**: kein Agent-Command/Result; eigener SearchTimer-Provider-Pfad ist zulässig. Alle vier Readback-Policy `readback_required`. | Agent-Ablehnung reicht ohne Prüfung der originalen Quarantäneprovenienz, Evidenzparsing, korrekten Operation-Revision und aktuellen Binding-Identität nicht zur produktiven State-Finalisierung; `starting` niemals erneut ausführen; SearchTimer-Provider-Resultat nicht aus fehlendem Agent-Command ableiten. |
| SOURCE-ONLY / begrenzte nachträgliche No-Effect-Finalisierung | Draft PR #526, `core/timers/src/NativeTimerModifyDispatchService.cpp`, Commit `b3ed9ae9ee4cf6c0662220a28f0c5ef59c216340` mit C++-Regression für spätere verifizierte Ablehnung nach exakt `native-timer-modify:missing-result-evidence` markierter Quarantäne; weiteres read-only-Evidenz-Gate in `inspect_unknown_operation_delivery.py` | Nur `outcome_unknown` aus der exakten Evidence-free-Quarantäne mit ursprünglichem Claim +1 Revision, unverändertem Binding und ausdrücklich `rejectedWithoutEffect` ohne dispatchStartedAt darf durch CAS zu `failed_verified` werden. Andere Markierungen, unklare Ergebnisse oder Identitätsabweichungen bleiben blockiert. Kein nativer Timer-Write oder Redispatch im Fix. | **Nicht** installiert, **nicht** am Produktiv-VDR ausgeführt, bisher keine bestätigte Eignung der realen `timer.toggle`-Operation, C++-Build/Regression separat prüfen. Keinesfalls produktiven Daemon neu starten oder SQLite direkt umschreiben. |
| CI / Audit-Helfer | PR #526, Commit `eea2cbe7029751b04e669078c9e29d3c48612bfb`, [Runner-CI #39994128018](https://github.com/hotzenplotz5/vdr-suite/actions/runs/39994128018) und Dokumentations-HEAD `7838808fb8dfd52e4ea0cbfed29fbf56de56e034` mit [CI #39994509691](https://github.com/hotzenplotz5/vdr-suite/actions/runs/39994509691) | 41 Python-Tests PASS; SQL-Gesamtaggregation über das erhaltene UTC-Fenster (6-Sekunden-Query-Limit) **anschließend tatsächlich auf yaVDR ausgeführt und bestätigt**, ohne TV. | Produktcode-Installation, ein aktuell erfolgter neuer Device-Request, geschützte Payload-/Readback-Evidenz sowie die vollumfängliche API-v1-Endabnahme |

**Abhängigkeit ohne TV-Zugriff:** Für einen weiteren vollständigen Device-Ende-zu-Ende-Lauf fehlen im yaVDR-Runner ein ausdrücklich ausgewähltes vorhandenes Device-Credential bzw. ein aktuell ausführender Device-Client sowie für Playback/Resume autorisierte Test-Sessions/Medien und deren Readback. Der lokale SQLite-Audit kann ausschließlich Gate-Evidenz belegen und darf diese Blocker **nicht** als PASS markieren. Aktuell sind keine neuen Accounts, Geräte, Grants, Credential-Rotationen, Daemon-Installationen oder Produktiv-Mutationen genehmigt bzw. durchgeführt. Die ursprüngliche historische Hisense-Auswertung ist **inzwischen mit dem korrigierten Collector vollständig nachgelesen**; die unvollständige 500-Ereignis-Zählung ist historisch überholt. **Kein weiterer Hisense-Audit- oder vollständiger Hardware-Runner-Wiederholungslauf ist dafür erforderlich.**

