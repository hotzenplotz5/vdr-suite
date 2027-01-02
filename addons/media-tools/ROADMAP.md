# MT — Media Tools: Installation, Import und Aufnahmeaktionen

**Stand 30.12.2026 – aktuelle Aufgaben, nicht Entwicklungstagebuch.** [Benutzeranleitung](README.md) · [Installation](README.install.md) · [Technische Nachweise](ROADMAP-HISTORY-202610-202611.md).

## P1 – Importstabilität (30.12.2026, Basis f3174243)

| Punkt | Implementierung | Automatische Tests | REAL-MLD / REAL-yaVDR |
| --- | --- | --- | --- |
| P1.1 Import-Lock | Lock-Phasenfehler mit nonce-gebundenem Worker-Beleg enden `failed_verified` | SQLite-Delivery und Importer PASS (69 Prüfpunkte, aktiver Lock, beendeter Halter, Zugriffsfehler; kein POSIX-ACL-Test in dieser Umgebung) | NOT_VERIFIED |
| P1.2 Alte Aufträge | Historie hängt an Akteur und Backend-ID; offene Aufträge tragen `agentOrigin`; keine Löschung | Daemon-Syntax und Public-Operation-Route (beide Herkunftswerte, fehlendes Feld bei Abschluss, fremder Akteur) PASS; reale Zuordnung offen | NOT_VERIFIED |
| P1.3 Abstimmung | Gespeicherte Lock-Ergebnisse automatisch schließen; Ergebnisse desselben Agents nach Neustart nachliefern | Client und SQLite-Delivery mit simuliertem Generationswechsel PASS, kein echter Prozessneustart | NOT_VERIFIED |
| P1.4 Importoberfläche | Einzelimport vor Artwork, Sammelimport mit konkreter Anzahl, verständliche Status-/Fehlertexte, technische Datei- und Auftragsdetails eingeklappt; vorhandene bestätigte Quellenbereinigung sichtbar | `make test-addon-media-import-ui` PASS (6 Node-Tests und 3 Syntaxprüfungen, einschließlich Web-Komposition, SSE/GET, Lost-Response, Löschschutz und Agent-Herkunft) | NOT_VERIFIED |

P1.4 (30.12., Basis `0de2a067`): Vorhandene Import-/Lösch- und Encoding-
Entscheidungen, Core-Statusmaschine, SSE und idempotente Auftragsbestätigung
bleiben unverändert. „Status prüfen“ gleicht auch eine fehlende Antwort ab,
ohne einen zweiten Auftrag zu erzeugen. Keine erfundene Fortschrittsanzeige;
Abschluss nur nach bestätigter Aufnahme, Originaldatei-Status separat aus
vorhandener API-Evidenz. Importbestätigung weist auf mögliche automatische
Quellenentfernung hin; historische Wiederholung bleibt ohne Quellenlöschung.
Technische Details erhalten die exakte Operations-ID und gegebenenfalls
die vom Core gemeldete frühere Agent-/Sitzungsherkunft. Reale Darstellung
und Erstnutzer-Abnahme auf Mobilgerät/Desktop unter MLD und yaVDR offen.
Zusätzlicher CI-Sammeltest `make test-ci-frontend` nicht vollständig grün:
`test_authenticated_frontend_bootstrap.js` bricht mit
`ReferenceError: disposeNativeGuideSettings is not defined` ab. Derselbe
Einzeltest scheitert auf unverändertem `0de2a067`; nicht P1.4 zugeordnet.
Keine Änderung an der Authentifizierungs-/Guide-Implementierung.

Integrationsprüfung 30.12.: Bundle und Patch mit exakter Basis und identischem
Patch-ID bestätigt. Add-on Access Policy, Activation Intent,
Public-Operation-Resource, Phase-63 Client/Delivery, Importer-Build
und Daemon-Syntaxcheck PASS. Keine Installation oder vollständiger
Daemon-Neubau. Abgebrochene, nicht gestartete alte Cleanup-Nachricht wird
als `not_performed` statt dauerhaft `pending` dargestellt; die Quelle
bleibt erhalten. Herkunft der laufenden Aufträge wird auch bei
Generationswechsel derselben Agent-Instanz dargestellt.

Offen:

- Ablehnung nach Ausführungsbeginn (`rejected`/`starting`) bleibt nach Agent-Neustart in Quarantäne; ein bestehender Test verlangt dies.
- Lokale Befehlsreste einer anderen Agent- oder Backend-Identität sowie ohne bestätigte Empfangsquittung halten die Zustellung weiter an.
- Nach nachträglich bestätigtem Import über einen Neustart erreicht die Cleanup-Meldung den neuen Agent nicht; die Quelle bleibt erhalten.
- Eine für den Agent unlesbare Lock-Datei bleibt ein Zugriffsfehler; keine Rechteänderung oder Löschung.
- Ob skippys Aufträge diese Ursachen haben, ist am Host nicht nachgewiesen.

## PERM – distributionsübergreifende Medienrechte (11.12.2026)

**Priorität 1: MP4-/MKV-Import auf MLD 6.6 zum Laufen bringen.**

| Arbeit | Stand / nächster Schritt |
| --- | --- |
| PERM.0–2: Dienstidentität, Rechte, Diagnose | Teilweise umgesetzt; effektive MLD-Dienst-/Pfadrechte überprüfen. |
| PERM.3–5: Pfadkonfiguration und Distribution | Paket-/First-Run-Integration teilweise vorhanden; Mehrquellenänderungen, Dienst-/Mount-Lebenszyklus, externes MLD-Rezept und VDR-Suite-OS offen. |
| PERM.6: Abnahme | Tester skippy meldet am 12.12. erfolgreiche Transcodierung, Veröffentlichung, native Wiedergabe und Sprungmarken; der Core-Auftrag bleibt `outcome_unknown`. Der MP4-Import und das Löschen sind seit 27.12. bestätigt (siehe unten); übrige Fälle separat. |
| PERM.7–12 | [Gemeinsamer Medienpfadvertrag](../../docs/planning/media-path-permissions.md); keine Abhängigkeit von späterer Music-/Image-Integration. |

**MLD-Importabschluss (13.12.):** Die Frontend-Fixes [dfbce289](https://github.com/hotzenplotz5/vdr-suite/commit/dfbce2893e2fa945c45c38b8730559ff59e0677d) und [281ce0e](https://github.com/hotzenplotz5/vdr-suite/commit/281ce0e11bb005e6aa9c2ce1b1ef34865b47bcf1) isolieren ungewisse Quellen und aktualisieren frühere Importaufträge über die vorhandenen Recording-Ereignisse. Frontend-CI für diese damaligen Kandidaten bestätigt; die damalige Gesamt-CI war nicht grün. Nachfolgender main-Stand `47ebb4b` mit [vollständigem VDR-Suite-CI-PASS](https://github.com/hotzenplotz5/vdr-suite/actions/runs/49107506597); tatsächliche MLD-Installation und Auftragsabschluss bleiben separat offen. Der Agent verwirft bislang einen gültigen Recording-Pfadbeleg, wenn der zusätzliche Quellenbeleg nicht gebildet werden kann. Der korrigierte Agent behält in diesem Fall den bereits unterstützten Recording-only-Beleg; Quellenbereinigung bleibt ausgeschlossen, der unabhängige native Readback bleibt zwingend. Regression im vorhandenen pinned-executor-Test ergänzt. Ob dieser Fehler skippys konkreten Auftrag betrifft, ist nicht nachgewiesen; kein neuer Import oder Datenbankeingriff. Gezielte Abfrage der bestehenden Operation und ihres Resultats bleibt bei weiter ungewissem Abschluss notwendig. MLD.3: [gezielte lesende Auftragsdiagnose](../../packaging/mld66/README-first-run.md#mld3-gezielte-diagnose-eines-bestehenden-importauftrags-13122026) und Runtime-Diag V4 unterscheiden fehlende Nachweise und unzugängliche Journale; tatsächlicher MLD-Hosttest offen.

Früherer Testerbericht 12.12.: Exit 82 am abschließenden `renameat2(RENAME_NOREPLACE)`. Ein begrenzter POSIX-Fallback ist quellseitig vorhanden; konkrete native errno-Ursache und erfolgreiches Host-Ergebnis fehlen. Die bekannten Grenzen bei fremden Schreibern und abgebrochenen leeren Reservierungen bleiben im [Originalbefund](ROADMAP-HISTORY-202610-202611.md#perm--distributionsübergreifende-medienrechte-11122026) dokumentiert. Keine blinde Wiederholung, keine rekursive Reparatur.

Rechte und systemd-Schreibpfade getrennt prüfen; vorhandene Dienstidentität, native Mediengruppe oder gezielte optionale ACL verwenden. Keine pauschalen Rechteänderungen, kein Root-Agent, keine zusätzliche Freigabe. [MLD-Integration](../../packaging/mld66/README-first-run.md).

## MLD-Rückmeldung skippy – 27.12.2026

**REAL-MLD, vom Tester bestätigt:** Version `0.14.1+git-14960-341c6d7b7`: MP4-Import und Löschen der Filme aus dem Importordner funktionieren. Damit ist der zuvor offene Import-/Löschfall im getesteten Umfang erledigt. MKV, weitere Formate, vollständige Operation-/Logbelege und andere Hostvarianten sind dadurch nicht pauschal abgenommen. Keine Wiederholung des bestätigten Falls ohne relevante Änderung.

Offene Nacharbeiten, keine neue Phase:

- **PERM – veröffentlichte Aufnahmerechte (Quellursache belegt):** Skippy meldet ausschließlich Eigentümerrechte für `vdr`. Die Agent-Unit läuft als `vdr:vdr` mit `UMask=0077` ([packaging/systemd/vdr-suite-backend-agent.service:8–23](https://github.com/hotzenplotz5/vdr-suite/blob/e4db03013b5825ffd916e2392ddc287b700a6c1d/packaging/systemd/vdr-suite-backend-agent.service#L8-L23)). Der Importer legt privates Staging an und setzt auch die spätere .rec auf 0700 ([addons/media-tools/src/MediaImport.cpp:1712–1727](https://github.com/hotzenplotz5/vdr-suite/blob/e4db03013b5825ffd916e2392ddc287b700a6c1d/addons/media-tools/src/MediaImport.cpp#L1712-L1727)); unter dieser Maske erzeugte normale Dateien/fehlende Titelordner können 0600/0700 erhalten. Der Worker startet externe Prozesse ohne Umask-Wechsel ([addons/media-tools/src/MediaImport.cpp:1969–2004](https://github.com/hotzenplotz5/vdr-suite/blob/e4db03013b5825ffd916e2392ddc287b700a6c1d/addons/media-tools/src/MediaImport.cpp#L1969-L2004)). Die Veröffentlichung verschiebt genau dieses Verzeichnis per rename (auch POSIX-Fallback), ohne Modusanpassung ([addons/media-tools/src/MediaImport.cpp:1902–1921](https://github.com/hotzenplotz5/vdr-suite/blob/e4db03013b5825ffd916e2392ddc287b700a6c1d/addons/media-tools/src/MediaImport.cpp#L1902-L1921), [addons/media-tools/src/MediaImport.cpp:190–223](https://github.com/hotzenplotz5/vdr-suite/blob/e4db03013b5825ffd916e2392ddc287b700a6c1d/addons/media-tools/src/MediaImport.cpp#L190-L223)). Das erklärt fehlende Gruppen-/Sonstige-Rechte im normalen Unit-Pfad; konkrete MLD-Modi, effektive ACL und installierte Unit sind noch nicht gemessen. Keine globale Lockerung der Agent-Umask, keine rekursive Rechteänderung oder Root-Ausführung. Private Zwischenprodukte unverändert schützen; für ausschließlich neu veröffentlichte Aufnahmen automatische Ableitung aus dem vorhandenen nativen VDR-Aufnahme-/Gruppen-/ACL-Vertrag prüfen, einschließlich neuer Elternordner, TS, index, info und optionaler Sidecars. Keine pauschale 0777/0666/0644-Vorgabe. Abnahme: Vergleich nativer und importierter Aufnahme unter gleichen effektiven Rechten auf MLD/yaVDR; keine Veränderung bestehender Aufnahmen/Quellen. Vorhandener Promotion-Regressionstest prüft Dateiexistenz und Originalerhalt, nicht die finalen Modi ([addons/media-tools/tests/test_media_import.cpp:177–214](https://github.com/hotzenplotz5/vdr-suite/blob/e4db03013b5825ffd916e2392ddc287b700a6c1d/addons/media-tools/tests/test_media_import.cpp#L177-L214)); gezielte Mode-/ACL-Regression für native und Fallback-Promotion ergänzen.
  **Source-Fix 27.12.:** Nur neue Titelordner und verifizierte Recording-Daten erhalten die native Zielordner-Policy vor der atomaren Veröffentlichung; die Agent-Umask und die private äußere Stage sowie interne Origin-Marker bleiben geschützt. Explizite Default-ACLs und setgid-Gruppen haben Vorrang; ohne Default-ACL werden vorhandene Zielordner-Sharingbits verwendet, ohne pauschale World-Write-Freigabe. Falls die Policy nicht angewendet werden kann, meldet der Worker einen Hinweis und behält den bisherigen Importpfad. Keine nachträgliche Änderung bestehender Dateien. Fokussierter C++-Importer-Test: 67 Prüffälle PASS, einschließlich tatsächlicher Default-ACL auf ACL-fähigem Testdateisystem und erzwungenem POSIX-Rename-Fallback. REAL-MLD/yaVDR für geänderte Rechte weiterhin NOT_VERIFIED.
- **MT.UX – Aktivierungszustand:** Nach Speichern des Importordners verweist der Hinweis auf „Media Tools → Verzeichnis scannen“, auch wenn das Add-on nicht aktiviert ist. Meldung an den vorhandenen tatsächlichen Aktivierungszustand anpassen, bei deaktiviertem Add-on verständlich zur Aktivierung führen; keine neuen gesperrten Einstellungen oder Buttons. **Source-Fix 27.12.:** `web/frontend/settings-addons.js` verwendet nach dem erfolgreichen Quellen-POST den aktuellen, bereits geladenen Aktivierungsstatus desselben Backends. Deaktiviert: Hinweis auf „Aktivieren“; aktiviert, aber noch nicht betriebsbereit: Hinweis auf Statusprüfung; nur bei bestätigter Betriebsbereitschaft Scan-Hinweis. Kein zusätzlicher Request, keine automatische Aktivierung, Einrichtung weiterhin vor Aktivierung möglich. Regression `node web/frontend/tests/test_media_tools_admin_settings.js` PASS (Ersteinrichtung, deaktiviert, aktiviert/bereit, offline, Provider nicht verifiziert oder Freigabe veraltet). REAL-MLD UI-Abnahme offen.
- **MT.UX – Einzel-/Mehrfachauswahl:** Titelklick öffnet Einzelansicht, Checkbox dient Mehrfachauswahl; explizite Prüfung ist gegenüber automatischer Prüfung beim Betreten unklar. Einzelaktion und Sammelaktion sofort erkennbar gestalten, Auswahlanzahl/Aktionsziel klar anzeigen, vorhandene Scan-/Check-Pipeline wiederverwenden. Keine redundante Prüfung und kein zweiter Workflow; Erstnutzer-Test mit einem und mehreren Filmen. Bestehende automatische Rechteprüfung bleibt erhalten. **Source-Fix 27.12.:** Titel öffnen Details und Einzelaktionen; Haken markieren getrennt Import- bzw. Dubletten-Löschauswahl. Ein ausgewählter Film öffnet dieselbe Vorschau, mehrere Filme werden mit konkreter Anzahl zur Importvorschau vorbereitet; „Alle sichtbaren Importfilme auswählen“ lässt sich ohne Änderung der Löschauswahl oder der geöffneten Details aufheben. Die automatische technische Prüfung bleibt aktiv; normaler autorisierter Core-Preview-GET verwendet die vorhandenen Ergebnisse (BackendAgentMediaImportCatalog::requestPreview), ohne erzwungenen neuen Check. Erfolgreiche Sammelvorschauen übernehmen die Ergebnisse auch in den Frontend-Cache, sodass die Hintergrundprüfung diese nicht erneut abfragt. Die bestehende erneute Verifikation bei Mutation, der unabhängige Dubletten-Nachweis, Encoding-Entscheidungen und separate Bestätigungen bleiben unverändert. `test_media_import_composition.js` PASS einschließlich Einzel-/Sammelauswahl, normalem Preview-GET, sichtbaren Prüfergebnissen und Auswahlaufhebung; Delete-Lock-, Movie-Resolver- und Source-Identity-Regression PASS. Reale Mobil-/Desktop-Erstnutzerabnahme offen.

## MLD-Rückmeldung Emma53 – 28.12.2026

Helmut meldet einen abgebrochenen Stargate-H.264-Import (Vorschau: Remux möglich,
16,7 GiB freier Platz; Anzeige „Worker fehlgeschlagen“, Core `outcome_unknown`).
Das am 28.12. gelieferte Journal enthält nur den aktuellen Start ab 09:37,
einen kurzzeitigen Transportfehler und danach erfolgreiche Synchronisation.
Der eigentliche Fehler, Zeitpunkt und installierte Worker-Vertrag sind damit
nicht bewiesen. Skippys bestätigter MP4-Import bleibt gültig.

| Aufgabe | Quellbefund und Stand | Noch nötige Abnahme |
| --- | --- | --- |
| Konkrete Import-/FFmpeg-Fehler | Worker-Exit-Tabelle wurde im Agent bereits fürs Journal ausgewertet, im Core aber häufig als `worker_failed` gespeichert. NativeProcessRunner verwarf FFmpeg-stderr. Jetzt feste, pfadfreie Ursachen aus begrenztem stderr-Tail und bestehender Worker-Tabelle über dieselbe actor-scoped Operation; kein Rohlog, keine neue API oder Polling. Fehlercode bleibt auch nach `failed_verified` lesbar. | Reale Fehler mit installiertem Agent, Worker und Core; ältere generische Receipts können nicht nachträglich präzisiert werden. |
| Verifiziert fehlgeschlagen vs. ungewiss | Bestehende Nonce-/Archiv-/Quellbelege und frischer Aufnahme-Readback bleiben zwingend; detaillierter Fehler alleine ändert den Zustand nicht. Frontend zeigt Ursache und endgültige Wirkung getrennt. | Kontrollierter Vorveröffentlichungsfehler, späterer SSE-Readback und persistierte Detailanzeige. |
| Sichere Wiederholung | Bestehender normaler neuer Import nach `failed_verified` bzw. ausschließlich explizite historische Wiederholung nach Core-Freigabe und Worker-Prüfung auf Archiv-/Quellenidentität, verbleibende Staging-Verzeichnisse und passende Aufnahmen. Neu erfasste Fehler nutzen dieselben Nachweis-/Retry-Pfade; kein automatischer Replay oder Löschen. | Emma53s alten Auftrag erst lesen, Zielarchiv/Teilimport/Dublette prüfen; keine Wiederholung ohne den vorhandenen Nachweis bzw. angebotenen kontrollierten Weg. |
| FFmpeg auf MLD | H.264-Direktimport kopiert Video, prüft Audio separat und verwendet MPEG-TS, anschließend Dauer-/Codec-Readback und VDR-Index. Die tatsächliche MLD-Build-/Muxer-/Audio- und Worker-Version ist unbekannt. | FFmpeg/FFprobe-Version, MPEG-TS-Muxer, AAC/libx264 nur soweit benötigt, benötigte BSF und konkreten Index-Worker im effektiven Agent-Kontext prüfen. Kein pauschales Reencoding. |
| ACL und VDR-Aktualisierungsmarker | `prepare_native_recording_namespace` verwendet vorhandenes DAC und meldet ACL_UNSUPPORTED/UNTRUSTED_PARENT getrennt. `notifyVdrRecordingsChanged` ist nach Veröffentlichung ein Hinweis, kein Import-Erfolgsbeleg; nativer UPDR und Aufnahme-Readback sind unabhängig. Bestehende ACL-/Umask-Policy unverändert. | Native Aufnahme- und Quellpfade, effektive Agent-/VDR-Identität, Mount/ACL und vorhandenen .update-Marker lesend vergleichen; native Aktualisierung prüfen. Kein chmod/chown oder ACL auf Verdacht. |

Lokale Evidenz (28.12.): C++-Importer 68 Prüffälle PASS (Default-ACL-Test
wegen Testdateisystem übersprungen), Worker und Pinned-Agent-Testbinary gebaut,
Agent-Command-Client PASS, Web-Komposition einschließlich historischer
Wiederholung und Delete-Lock PASS. FFmpeg 7.1.6: echter synthetischer
H.264/AAC-MP4-Remux, Codec-Fallback, Untertitel und Shrink-Smoke PASS
(VDR-Index simuliert); Autostart/ACL-Tests 89 ausgeführt, 10 übersprungen.
Die root-gebundene Pinned-Agent-Ausführung, SQLite/Core-Daemon-Linkage und
echtes VDR-Produktions-Readback bleiben NOT_VERIFIED in dieser Umgebung.

Weitere Rückmeldung Emma53 (28.12., abends): „Direktimport möglich“ grün,
„Diesen Film importieren“ ausgegraut; frühere Importe am 14./15.12. laut Tester
erfolgreich. Zwei Frontend-Quellfehler belegt: Die technische Vorschau zeigte
auch bei gesperrter Aktion Grün; der nach nachgewiesenem Fehlschlag wieder
freigegebene Einzelimport blieb in der Vorschau verborgen. Die Vorschau
unterscheidet jetzt Eignung von tatsächlicher Freigabe und nennt den
Blockierungsgrund; der freigegebene Einzelimport einschließlich
Encoding-Entscheidung wird wieder sichtbar. Am betroffenen Film erscheint
auch der bestehende kontrollierte Wiederholungsweg, ausschließlich mit
Core-Revisionsfreigabe. Statusprüfung liest diese über die vorhandene
Auftragshistorie, ohne automatischen POST oder neue Polling-Schleife.
Quellenisolation, Sicherheitsprüfung und Duplikat-/Staging-Schutz bleiben
unverändert. Der konkrete Stargate-Workerfehler und die installierten
Komponentenversionen sind dadurch weiterhin nicht nachgewiesen; die
eingefügten Shell-Zeilen enthalten Markdown-Begrenzer und liefern kein
verwertbares neues Journal.
**Operator-Diagnose:** Das bestehende [MLD-Laufzeitskript V5](../../tools/addons/diagnose_mld_media_tools_runtime.sh)
erfasst jetzt beide Worker-Journalformate, sichtbare frühere Systemstarts,
Komponentenversionen, FFmpeg-Fähigkeiten und die lesenden Agent-/ACL-/Marker-
Prüfungen. Kein Testimport, keine Rechteänderung oder automatische Freigabe.
**REAL-MLD (Emma53, 28.12., V5 und Paketdiagnose V3):** Paketstand
`d1195cb0b9` (31 Commits nach skippys bestätigtem Stand `341c6d7b7`),
laufender und installierter Agent bytegleich; sieben Media-Tools-Payloads,
Handlerhash und Manifestpaar MATCH, Paket-Lock-Metadaten OK. Das ist
Paketkonsistenz, keine unabhängige Build-Provenienz. Laufender VDR fsuid/fsgid
0:0, Agent 990:987, drei Quell-/Zielpaare mit DAC rwx, Modus 0777 und
fehlender POSIX-ACL-Unterstützung; .update root:root 0644 nicht beschreibbar.
Keine Stages auf der obersten Zielebene, keine sichtbaren Worker-Fehler im
begrenzten Journal. FFmpeg/FFprobe 8.0.1 in der Diagnoseshell, MPEG-TS,
AAC, libx264 und H.264-BSF gelistet. Kein Nachweis der konkreten
Abbruchphase, des Agent-FFmpeg-Aufrufs oder der Abwesenheit aller Dubletten.
Der jüngere UI-Fix `2c8a107` war noch nicht in diesem Paketstand.

**Gezielte Regression (28.12.):** Die echten Worker-Pfade mit 0777-Zielen,
restriktiver Umask, unprivilegiertem Zugriff, simuliertem EOPNOTSUPP für
ACL/renameat2 und tatsächlich verweigertem Schreibzugriff auf .update
veröffentlichen vollständig; Marker und Quelle unverändert, keine Stages.
Der Root-Owner/UID-Wechsel wird zusätzlich von derselben Fixture auf einem
geeigneten Root-Testhost abgedeckt; lokal nur die nicht-root-eigene,
schreibgeschützte Marker-Variante ausgeführt. C++-Importer 69 Prüffälle PASS
(Default-ACL-Test auf lokalem FS übersprungen). Echter FFmpeg 7.1.6:
Remux, Codec-Fallback, Untertitel, Shrink PASS, Index simuliert.
FFmpeg 8.0.1 / echter MLD-VDR-Index bleiben NOT_VERIFIED.
Der Agent nutzt bereits unabhängiges natives UPDR (wenn SVDRP konfiguriert)
und Core verlangt Recording-Readback; keine Änderung an .update nötig.

Konkrete Diagnosefehler korrigiert: Ein nicht zu öffnender per-Aufnahmewurzel-
Lock (.vdr-suite-media-import.lock, nicht der Paket-Lock) wurde fälschlich
als konkurrierender Auftrag gemeldet; jetzt getrennte feste Gründe für
Zugriff, read-only, open und flock, ohne Sperren zu verändern. Test weist
echten verweigerten open vor FFmpeg/Index, tatsächlichen flock-Konflikt
und anschließende Veröffentlichung bei freiem Lock nach. Der normale
historische Retry-Vorbehalt bleibt unverändert. V5 zeigt zusätzlich diesen
Lock lesend im Agent-Kontext, ohne ihn zu öffnen oder zu erwerben.
Optimierter Worker (-O2): exakte Literal-Suche MEDIA_IMPORT_STAGE= NOT_FOUND,
trotz nachgewiesener Ausgabe MEDIA_IMPORT_STAGE=start und Exit 138 beim
Testimport mit absichtlich nicht beschreibbarem Fixture-Lock. Somit ist
Helmuts fehlender Binary-Marker kein Nachweis eines alten Workers.
Web-Komposition und V5-Fixture PASS; tatsächlicher Stargate-Abbruch bleibt
ungeklärt, keine pauschale Neuinstallation oder Rechteänderung.

REAL-MLD/yaVDR für diese Änderungen: **NOT_VERIFIED**. Kodi/Plex bieten
Bibliotheksimport, aber deren spezifische VDR-Import-/Recovery-Fehleranzeige
ist hier nicht verifiziert; kein fremder Workflow wird portiert.

## Aktiver Paketierungs-Track – 14.11.2026 (Entscheidung des Betreibers)

| Arbeit | Stand |
| --- | --- |
| MT.I4.1–3 | Reguläres optionales Debian-Paket und isolierte Noble-/Resolute-APT-Lebenszyklen belegt. PPA-Publikation bzw. konkrete installierte Paketversion separat verifizieren. |
| MT.I4.4 | Produktive Übernahme einer manuellen Installation zurückgestellt; keine automatische Überlagerung. |
| MT.I3 / I5 | Gemeinsamer Installationsvertrag und Distributionen; tatsächliche Hostunterstützung separat belegen. |

[Installationsanleitung](README.install.md) · [Migration](../../docs/planning/packaging-mt-i44-manual-adoption.md) · [PPA-Vertrag](../../docs/planning/packaging-launchpad-ppa.md).

## MT.UPDATE — Konsistente Worker-Updates und Kompatibilitätsdiagnose (22.12.2026)

**Geplant nach Behebung und Abnahme des aktuellen Import-/MLD-Fehlers.** Auf yaVDR blieb beim Suite-Update auf `a2793a2ff` ein Import-Worker vom 10.11. installiert; ein Import endete mit Exit 1. Der Versionsunterschied ist belegt, seine Ursächlichkeit für den Importfehler noch nicht.

- MT.UPDATE.1: Bestehende Paket-/Stage-/Installationsverträge und Worker-Aufruf-/Ergebnisverträge inventarisieren; kompatible Versionen von Agent und Import-, Shrink- und Check-Worker nachvollziehbar kennzeichnen. Unterschiedliche Build-SHAs allein sind kein Inkompatibilitätsnachweis.
- MT.UPDATE.2: Bei Suite-Updates installierte optionale Worker automatisch auf Vertragskompatibilität prüfen und erforderliche Aktualisierungen über den bestehenden distributionsgerechten Installer anbieten bzw. im autorisierten Update konsistent übernehmen. Keine stillschweigende Migration manueller Installationen, keine automatische Aktivierung, keine Umgehung der Prüfsummenbindung; vorhandene Builds wiederverwenden.
- MT.UPDATE.3: Versions-/Vertragsabweichungen verständlich mit betroffener Komponente und konkreter Abhilfe in bestehender Diagnose ausweisen; vorhandene datenschutzgerechte Worker-Fehlerkategorien verbessern. Keine neuen Sperren oder Freigabeverfahren ohne ausdrückliche Maintainer-Genehmigung.
- MT.UPDATE.4: Regressionstests für kompatible ältere Worker, inkompatible Mischstände, vollständige Updates, fehlende optionale Add-ons und laufende Aufträge; bestehende Autorisierung, Originalschutz und Recovery erhalten. Reale Update-/Import-/Shrink-/Check-Abnahme auf yaVDR und MLD, Paketpfad separat prüfen.

## Konsolidierte Statusmatrix – 11.11.2026

| Funktion | Belegter Umfang / Rest |
| --- | --- |
| MT.EVENT1–5 | Dauerhafte, browserunabhängige Aufträge und SSE; Betreiber-PASS für Einzel-/Batchbetrieb. |
| MT.ENC3.1/4 | H.264-/HEVC-Import und Wiedergabe im dokumentierten yaVDR-Umfang bestätigt. |
| MT.ENC3.2 | Software-x265-Shrink mit Originalerhalt, Bild, Ton und Seek real bestätigt (14.11.). Hardwareencoder und andere Geräte separat. |
| MT.META1–6 | Metadaten/Artwork implementiert; 50/50 native Serien-info-Readbacks und gezielte Filmkorrektur belegt. |
| MT.SCAN1–3 / MT.SCAN4 | Vorprüfung und sichtbarer Status vorhanden; Desktop-Teilabnahme; neue Quellen/SSE und unbelegte Fehlerfälle separat. |
| MT.META7.3–7.5 | Serien-/Staffel-/Episodenparität, Offline-/404-/Mobil-Artwork und verbleibende generische Fälle: nur offene oder geänderte Pfade abnehmen. |
| MT.UX6 / MT.REC5 | Karten-/Touch- und Gesamtmockup-Abnahme zurückgestellt; bestehende Implementierung erhalten. |
| BAS.1–10 | Quellintegration abgeschlossen; [separate Restbefunde](../../docs/development/bas-backend-agent-simplification.md). |

Detaillierte frühere CI-/Host-Nachweise sind im [Archiv](ROADMAP-HISTORY-202610-202611.md). Keine Wiederholung akzeptierter Fälle ohne tatsächliche Änderung.

## Verbindliche Produktentscheidung

- Einfacher Import: Quelle → rekursiver Scan → Auswahl (max. 100 geprüfte Filme; Teilscan ehrlich anzeigen) → Vorschau → Bestätigung. Explorer optional, gleiche Source-IDs und Importpipeline.
- Ordnerstruktur der Quelle im VDR-Ziel erhalten; Scan und Vorschau sind rein lesend. Originalschutz, No-Overwrite und autoritativer VDR-Readback bleiben erhalten.
- Native VDR-Aufnahmen bleiben beim VDR; Shrink gehört in die Aufnahmeaktionen. Keine zweite Pipeline oder eigenständiger Hauptreiter.
- Medienjobs bleiben serverseitig, auch wenn der Browser geschlossen wird. SSE statt zusätzlichem Polling.
- Technische Details nachrangig; verständliche Fehler und konkrete Abhilfe zuerst. Neue Sperren ausschließlich nach ausdrücklicher Maintainer-Freigabe.

## Architektur-Leitplanke: kein weiterer Backend-Agenten-Ausbau für UX/Installation

Ein Build, eine versiegelte Stage, vorhandener manueller oder nativer Paketadapter. Suite Core/Agent behalten Autorisierung, Operation und Readback; keine neuen Dienste, Protokolle oder Freigabeverfahren. Kein pauschales chmod/chown, keine unaufgeforderte Installation, kein Neustart.

Die ursprünglichen detaillierten Produktverträge gelten unverändert, soweit sie nicht durch spätere Entscheidungen überholt sind: [Import/Mockup](ROADMAP-HISTORY-202610-202611.md#mtrec--media-import-fehlerkorrektur-und-mockup-gerechtes-redesign-verbindliche-produktentscheidung-27102026), [Ordnervertrag](ROADMAP-HISTORY-202610-202611.md#importquelle-auf-vdr-aufnahmeordner-abbilden-quellseitig-umgesetzt-abnahme-offen), [MT.I/UX](ROADMAP-HISTORY-202610-202611.md#phase-mti--zuerst-eine-einfache-distributionsbewusste-und-paketierbare-installation), [Debug-/Sperrregel](ROADMAP-HISTORY-202610-202611.md#verbindliche-debug--und-sperrfreigabe-regel-29102026).

## Historische Entwicklungs- und Abnahmeprotokolle

[Alle datierten Originalnachweise](ROADMAP-HISTORY-202610-202611.md) · [Implementierungsnotizen](IMPLEMENTATION-NOTES.md) · [CURRENT](../../docs/CURRENT.md).

<details>
<summary>Frühere Abschnittsverweise (Archiv)</summary>

<a name="mtenc32--echter-yavdr-shrink-abnahmebefund-14112026"></a>[MT.ENC3.2 – echter yaVDR-Shrink-Abnahmebefund (14.11.2026)](ROADMAP-HISTORY-202610-202611.md#mtenc32--echter-yavdr-shrink-abnahmebefund-14112026) ·
<a name="mtmeta7--allgemeine-titel-serien-tmdb-integration-nach-shrink-beschluss-14112026-5-slices-meta71-deployed-meta72-in-source-review"></a>[MT.META7 – allgemeine Titel-/Serien-/TMDb-Integration **nach** Shrink (Beschluss 14.11.2026; 5 Slices; META7.1 deployed, META7.2 in source review)](ROADMAP-HISTORY-202610-202611.md#mtmeta7--allgemeine-titel-serien-tmdb-integration-nach-shrink-beschluss-14112026-5-slices-meta71-deployed-meta72-in-source-review) ·
<a name="mtscan4--neue-quelldateien-per-bestehendem-sse-erkennen-14112026-source-kandidat"></a>[MT.SCAN4 – neue Quelldateien per bestehendem SSE erkennen (14.11.2026; SOURCE KANDIDAT)](ROADMAP-HISTORY-202610-202611.md#mtscan4--neue-quelldateien-per-bestehendem-sse-erkennen-14112026-source-kandidat) ·
<a name="mtscan4--mtmeta72--echte-yavdr-zwischenabnahme-14112026"></a>[MT.SCAN4 / MT.META7.2 – echte yaVDR-Zwischenabnahme (14.11.2026)](ROADMAP-HISTORY-202610-202611.md#mtscan4--mtmeta72--echte-yavdr-zwischenabnahme-14112026) ·
<a name="mtmeta74--tmdb-backdrop-über-bestehenden-artwork-owner-14112026"></a>[MT.META7.4 – TMDb-Backdrop über bestehenden Artwork-Owner (14.11.2026)](ROADMAP-HISTORY-202610-202611.md#mtmeta74--tmdb-backdrop-über-bestehenden-artwork-owner-14112026) ·
<a name="mtmeta73--langstaffel-fix-22-folgen-14112026"></a>[MT.META7.3 – Langstaffel-Fix (22 Folgen; 14.11.2026)](ROADMAP-HISTORY-202610-202611.md#mtmeta73--langstaffel-fix-22-folgen-14112026) ·
<a name="mtmeta73--batch-serienidentität-erster-begrenzter-produktcode-slice-14112026"></a>[MT.META7.3 – Batch-Serienidentität: erster begrenzter Produktcode-Slice (14.11.2026)](ROADMAP-HISTORY-202610-202611.md#mtmeta73--batch-serienidentität-erster-begrenzter-produktcode-slice-14112026) ·
<a name="mtmeta71--quellcodecheckpoint-und-legacy-dateiendung-14112026"></a>[MT.META7.1 – Quellcodecheckpoint und Legacy-Dateiendung (14.11.2026)](ROADMAP-HISTORY-202610-202611.md#mtmeta71--quellcodecheckpoint-und-legacy-dateiendung-14112026) ·
<a name="mtmeta72--ein-core-resolver-für-automatische-film--und-serientitel-14112026-source-implementiert"></a>[MT.META7.2 – ein Core-Resolver für automatische Film- und Serientitel (14.11.2026, Source implementiert)](ROADMAP-HISTORY-202610-202611.md#mtmeta72--ein-core-resolver-für-automatische-film--und-serientitel-14112026-source-implementiert) ·
<a name="mtux6--aufnahmeaktionen-direkt-in-der-aufnahmeliste-11112026-sourceisolated-pass"></a>[MT.UX6 – Aufnahmeaktionen direkt in der Aufnahmeliste (11.11.2026, SOURCE/ISOLATED PASS)](ROADMAP-HISTORY-202610-202611.md#mtux6--aufnahmeaktionen-direkt-in-der-aufnahmeliste-11112026-sourceisolated-pass) ·
<a name="mtscan3--mtrec-ux--reale-desktop-screenshots-und-gezielter-frontend-fix-11112026"></a>[MT.SCAN3 / MT.REC-UX – reale Desktop-Screenshots und gezielter Frontend-Fix (11.11.2026)](ROADMAP-HISTORY-202610-202611.md#mtscan3--mtrec-ux--reale-desktop-screenshots-und-gezielter-frontend-fix-11112026) ·
<a name="mtmeta6--zusätzlicher-realer-film-readback-caligola-11112026"></a>[MT.META6 – zusätzlicher realer Film-Readback „Caligola“ (11.11.2026)](ROADMAP-HISTORY-202610-202611.md#mtmeta6--zusätzlicher-realer-film-readback-caligola-11112026) ·
<a name="mtmeta6--realer-nativer-yavdr-readback-11112026-betreiber-log"></a>[MT.META6 – realer nativer yaVDR-Readback (11.11.2026, Betreiber-Log)](ROADMAP-HISTORY-202610-202611.md#mtmeta6--realer-nativer-yavdr-readback-11112026-betreiber-log) ·
<a name="verbindliche-debug--und-sperrfreigabe-regel-29102026"></a>[Verbindliche Debug- und Sperrfreigabe-Regel (29.10.2026)](ROADMAP-HISTORY-202610-202611.md#verbindliche-debug--und-sperrfreigabe-regel-29102026) ·
<a name="mtevent--ereignisgesteuerte-medienaufträge-ohne-status-polling-auftrag-03112026"></a>[MT.EVENT — Ereignisgesteuerte Medienaufträge ohne Status-Polling (Auftrag 03.11.2026)](ROADMAP-HISTORY-202610-202611.md#mtevent--ereignisgesteuerte-medienaufträge-ohne-status-polling-auftrag-03112026) ·
<a name="mtevent5--browserunabhängiger-sammelimport-integriert-betreiberabnahme-pass-11112026"></a>[MT.EVENT5 – Browserunabhängiger Sammelimport (integriert; Betreiberabnahme PASS 11.11.2026)](ROADMAP-HISTORY-202610-202611.md#mtevent5--browserunabhängiger-sammelimport-integriert-betreiberabnahme-pass-11112026) ·
<a name="bas--backend-agent-simplification"></a>[BAS — Backend-Agent Simplification](ROADMAP-HISTORY-202610-202611.md#bas--backend-agent-simplification) ·
<a name="mtrec--media-import-fehlerkorrektur-und-mockup-gerechtes-redesign-verbindliche-produktentscheidung-27102026"></a>[MT.REC — Media Import: Fehlerkorrektur und Mockup-gerechtes Redesign (verbindliche Produktentscheidung 27.10.2026)](ROADMAP-HISTORY-202610-202611.md#mtrec--media-import-fehlerkorrektur-und-mockup-gerechtes-redesign-verbindliche-produktentscheidung-27102026) ·
<a name="verbindlicher-funktionsvertrag"></a>[Verbindlicher Funktionsvertrag](ROADMAP-HISTORY-202610-202611.md#verbindlicher-funktionsvertrag) ·
<a name="verbindliches-visuelles-ziel-mockup-27102026"></a>[Verbindliches visuelles Ziel (Mockup 27.10.2026)](ROADMAP-HISTORY-202610-202611.md#verbindliches-visuelles-ziel-mockup-27102026) ·
<a name="verbindliche-mockup-referenz-und-rectools-rücklauf-nutzerentscheidung-27102026"></a>[Verbindliche Mockup-Referenz und Rectools-Rücklauf (Nutzerentscheidung 27.10.2026)](ROADMAP-HISTORY-202610-202611.md#verbindliche-mockup-referenz-und-rectools-rücklauf-nutzerentscheidung-27102026) ·
<a name="mtmeta--desktop--und-handy-medienoberfläche-vereinbart-27102026"></a>[MT.META — Desktop- und Handy-Medienoberfläche (vereinbart 27.10.2026)](ROADMAP-HISTORY-202610-202611.md#mtmeta--desktop--und-handy-medienoberfläche-vereinbart-27102026) ·
<a name="mtmeta6--verbindlicher-integrationsablauf-28102026"></a>[MT.META6 — verbindlicher Integrationsablauf (28.10.2026)](ROADMAP-HISTORY-202610-202611.md#mtmeta6--verbindlicher-integrationsablauf-28102026) ·
<a name="real-yavdr-rückmeldung-vom-29102026--s01e05-und-neue-ui-befunde"></a>[REAL-yaVDR-Rückmeldung vom 29.10.2026 – S01E05 und neue UI-Befunde](ROADMAP-HISTORY-202610-202611.md#real-yavdr-rückmeldung-vom-29102026--s01e05-und-neue-ui-befunde) ·
<a name="mtrec6--s01e05-dauerhafte-recording-reconciliation-29102026"></a>[MT.REC6 – S01E05: dauerhafte Recording-Reconciliation (29.10.2026)](ROADMAP-HISTORY-202610-202611.md#mtrec6--s01e05-dauerhafte-recording-reconciliation-29102026) ·
<a name="mtrec6--dauerhafte-quellenanzeige-und-dubletten-löschen-29102026-code"></a>[MT.REC6 – dauerhafte Quellenanzeige und Dubletten-Löschen (29.10.2026, Code)](ROADMAP-HISTORY-202610-202611.md#mtrec6--dauerhafte-quellenanzeige-und-dubletten-löschen-29102026-code) ·
<a name="mtscan--start-scan-mit-sichtbarem-prüfstatus-und-manueller-priorität-31102026"></a>[MT.SCAN – Start-Scan mit sichtbarem Prüfstatus und manueller Priorität (31.10.2026)](ROADMAP-HISTORY-202610-202611.md#mtscan--start-scan-mit-sichtbarem-prüfstatus-und-manueller-priorität-31102026) ·
<a name="mtscan1--sofort-benutzbare-liste-und-gestaffelte-prüfung-beim-öffnen-code"></a>[MT.SCAN1 – Sofort benutzbare Liste und gestaffelte Prüfung beim Öffnen (Code)](ROADMAP-HISTORY-202610-202611.md#mtscan1--sofort-benutzbare-liste-und-gestaffelte-prüfung-beim-öffnen-code) ·
<a name="mtscan2--prüfungen-schon-beim-server-agent-start-quellcode-implementiert-real-vdr-abnahme-offen"></a>[MT.SCAN2 – Prüfungen schon beim Server-/Agent-Start (Quellcode implementiert; REAL-VDR-Abnahme offen)](ROADMAP-HISTORY-202610-202611.md#mtscan2--prüfungen-schon-beim-server-agent-start-quellcode-implementiert-real-vdr-abnahme-offen) ·
<a name="mtscan3--yavdr-abnahme"></a>[MT.SCAN3 – yaVDR-Abnahme](ROADMAP-HISTORY-202610-202611.md#mtscan3--yavdr-abnahme) ·
<a name="mti3--mtenc3--distributionsneutraler-ausführungsvertrag-09112026"></a>[MT.I3 / MT.ENC3 – Distributionsneutraler Ausführungsvertrag (09.11.2026)](ROADMAP-HISTORY-202610-202611.md#mti3--mtenc3--distributionsneutraler-ausführungsvertrag-09112026) ·
<a name="mtenc--hintergrund-umkodierung-wiederanmeldung-und-encoder-einstellungen-31102026-geplant"></a>[MT.ENC – Hintergrund-Umkodierung, Wiederanmeldung und Encoder-Einstellungen (31.10.2026, geplant)](ROADMAP-HISTORY-202610-202611.md#mtenc--hintergrund-umkodierung-wiederanmeldung-und-encoder-einstellungen-31102026-geplant) ·
<a name="mtenc1--langer-serverseitiger-encode-und-robuster-abschluss"></a>[MT.ENC1 – Langer serverseitiger Encode und robuster Abschluss](ROADMAP-HISTORY-202610-202611.md#mtenc1--langer-serverseitiger-encode-und-robuster-abschluss) ·
<a name="mtenc2--auftrag-nach-wiederanmeldung-wiederfinden"></a>[MT.ENC2 – Auftrag nach Wiederanmeldung wiederfinden](ROADMAP-HISTORY-202610-202611.md#mtenc2--auftrag-nach-wiederanmeldung-wiederfinden) ·
<a name="mtenc3--encoding-einstellungen-mit-rectools-defaults"></a>[MT.ENC3 – Encoding-Einstellungen mit Rectools-Defaults](ROADMAP-HISTORY-202610-202611.md#mtenc3--encoding-einstellungen-mit-rectools-defaults) ·
<a name="mtenc4--echte-yavdr-abnahme"></a>[MT.ENC4 – Echte yaVDR-Abnahme](ROADMAP-HISTORY-202610-202611.md#mtenc4--echte-yavdr-abnahme) ·
<a name="phasen-und-harte-abnahmekriterien--in-dieser-reihenfolge"></a>[Phasen und harte Abnahmekriterien — in dieser Reihenfolge](ROADMAP-HISTORY-202610-202611.md#phasen-und-harte-abnahmekriterien--in-dieser-reihenfolge) ·
<a name="mti2--mtux-bewusster-installationsstopp"></a>[MT.I2 → MT.UX: bewusster Installationsstopp](ROADMAP-HISTORY-202610-202611.md#mti2--mtux-bewusster-installationsstopp) ·
<a name="mtux-stand-beim-einstieg-quellenänderungen-ci-noch-zu-prüfen"></a>[MT.UX-Stand beim Einstieg (Quellenänderungen, CI noch zu prüfen)](ROADMAP-HISTORY-202610-202611.md#mtux-stand-beim-einstieg-quellenänderungen-ci-noch-zu-prüfen) ·
<a name="importquelle-auf-vdr-aufnahmeordner-abbilden-quellseitig-umgesetzt-abnahme-offen"></a>[Importquelle auf VDR-Aufnahmeordner abbilden (quellseitig umgesetzt, Abnahme offen)](ROADMAP-HISTORY-202610-202611.md#importquelle-auf-vdr-aufnahmeordner-abbilden-quellseitig-umgesetzt-abnahme-offen) ·
<a name="belegter-ist-zustand--nicht-mit-unterstützung-verwechseln"></a>[Belegter Ist-Zustand – nicht mit Unterstützung verwechseln](ROADMAP-HISTORY-202610-202611.md#belegter-ist-zustand--nicht-mit-unterstützung-verwechseln) ·
<a name="phase-mti--zuerst-eine-einfache-distributionsbewusste-und-paketierbare-installation"></a>[Phase MT.I — zuerst eine einfache, distributionsbewusste und paketierbare Installation](ROADMAP-HISTORY-202610-202611.md#phase-mti--zuerst-eine-einfache-distributionsbewusste-und-paketierbare-installation) ·
<a name="phase-mtux--bedienoberfläche-nach-der-installationsbasis"></a>[Phase MT.UX — Bedienoberfläche nach der Installationsbasis](ROADMAP-HISTORY-202610-202611.md#phase-mtux--bedienoberfläche-nach-der-installationsbasis) ·
<a name="umsetzungsvorgaben"></a>[Umsetzungsvorgaben](ROADMAP-HISTORY-202610-202611.md#umsetzungsvorgaben) ·
<a name="mtenc32--encoding-konfiguration-14112026"></a>[MT.ENC3.2 – Encoding-Konfiguration (14.11.2026)](ROADMAP-HISTORY-202610-202611.md#mtenc32--encoding-konfiguration-14112026)

</details>

## MT.REC7 – Fehlgeschlagene Direktimporte sicher abschließen

- Freigabe nur mit zwei Nachweisen: (1) der Agent hat ein Worker-Ende vor der
  Veröffentlichung gemeldet (`ffmpeg_failed`, `ffmpeg_timeout`,
  `vdr_index_failed`, `worker_launch_failed`) und (2) ein Durchlauf unter
  exklusiver Importsperre findet bei unveränderter Quelle keine Spur.
- Signal, Unterbrechung, Zeitlimit, Agent-Absturz und Exitcode 81
  (`publication_uncertain`) bleiben `outcome_unknown`.
- Nachweise (`probeTokens`/`unpublishedTokens`) sind an Operation, Revision,
  Command, Backend-Generation und Quelle gebunden. Kein Replay.
- Jeder Symlink, jede Aufnahme ohne lesbaren Titel, eine fehlende, belegte oder
  ersetzte Sperre verhindert die Freigabe.
- Ein Archivdurchlauf für alle Quellen, höchstens 250000 Einträge; 16 Nachweise
  je Runde rotierend; negative Ergebnisse frühestens nach 5 Minuten erneut.
- Laufzeit: Die Ausnahme für überlange Untertitel verlangt eine Untertitelspur,
  berücksichtigt `start_time` und erlaubt höchstens 4 s Abweichung.
- Während eines Imports nur Quellenliste (alle 30 s), keine Vorschau oder Prüfung.
- Offen: Ursache von Mickey 17 und Rebel Moon nicht belegt; yaVDR- und
  MLD-Abnahme ausstehend.
- V4: unbekannte Worker-Fehler bleiben gesperrt; negative Nachweise werden
  einzeln gedrosselt. Generationswechsel und unvollständige Archive bleiben
  bewusst gesperrt, bis ein sicherer Nachweis verfügbar ist.
  Core und Agent gemeinsam aktualisieren; keine Legacy-Quell-ID-Freigabe.

## MT.REC8 (V5) – Diagnose, reale Importfehler, Altaufträge

V4-Praxis (yaVDR): gebaut und installiert, drei Dublettenlöschungen erfolgreich;
zwei Altaufträge blieben `outcome_unknown`. Hinweis: Der Core-Test
`test-phase63-command-delivery-runtime` schlug auf `41b82029` fehl (offen).

- Mehr als etwa 45 eingebettete Untertitelspuren sprengten die 4096-Byte-Grenze
  der Untertitelabfrage (reproduziert; Abbruch nach dem Remux mit Exitcode 1).
- Matroska mit fremder Endung (`.php`) verlor PGS/DVD-Untertitel; maßgeblich ist
  jetzt der EBML-Kopf (reproduziert).
- Der Agent liest Worker-STDERR begrenzt (8 KiB), protokolliert nur Phase und
  feste Kategorien. STDERR ist ausschließlich Diagnose, kein Freigabenachweis.
- Altaufträge mit worker_failed bleiben gesperrt; V4-Nachweispflicht bleibt.
- Offen: Ursache des Sofortabbruchs bei Mickey 17 nicht reproduziert; Textspuren
  aus dem Container werden weiterhin nicht übernommen; reale Abnahme auf yaVDR
  und MLD ausstehend.

## MT.REC9 (V7-Kandidat) – Aufnahmebestätigung

- yaVDR-Befund: veröffentlichte Aufnahme erschien erst nach `UPDR`. Der Agent
  sendet `UPDR` über seine vorhandene SVDRP-Verbindung nach jeder
  Veröffentlichung; solange eine Bestätigung aussteht, fordert Core dies
  höchstens einmal pro Minute je Backend erneut an. `.update`
  bleibt zusätzlich. Warum `.update` nicht wirkte, ist nicht belegt.
- Jede neue Agent-Instanz erhält eine neue Backend-Generation. Die
  V3-Generationstrennung bleibt bis zum Identitätsnachweis erhalten.
  Build, Regression und reale Abnahme sind noch offen.
- Verstrichene Importzeit läuft lokal weiter, ohne Anfragen.
- Offen: MLD `UNTRUSTED_PARENT` (`/data` 0777, Entscheidung nötig),
  Einrichtungsstatus in der Oberfläche, alte Löschaufträge, Nachweis für
  `worker_failed`, Freigabe der `pre_publication_*`-Fehler (nicht auf main).


**Emma53, MLD 6.6 (27.12.):** Agent und VDR haben direkten Aufnahmezugriff,
der root-eigene Marker (0644) ist für den Agent nicht beschreibbar;
beide Importquellen bestehen direkte Tests, ACL-Prüfungen liefern EOPNOTSUPP.
Der vorhandene native UPDR-Pfad bleibt maßgeblich; kein chmod/chown des
Markers, keine zweite Refresh-Queue. Der Helper unterscheidet erfolgreich
vorhandenes DAC (`DIRECT_DAC_NO_ACL`) von fehlender ACL-Unterstützung ohne
direkten Zugriff. Die Diagnose bewertet optionale ACL-/Markerpfade getrennt.
[Details und reale Abnahme](../../docs/planning/media-path-permissions.md).
Import/Readback auf diesem Host noch NOT_VERIFIED.

## MT.REC10 (V8.2a/b) – Identitätsgebundene automatische Recovery

- Die bestehende `scan_`-Quell-ID bleibt bytegleich. Neu wird ausschließlich
  bei einem vom gepinnten Worker ausdrücklich bestätigten Vorveröffentlichungsfehler
  ein separater SHA-256-Beleg der kanonischen Archivwurzel (Pfad, Dateisystemtyp,
  Dateisystem-ID, Gerät und Inode) zusammen mit dem Quellenbeleg im vorhandenen
  unveränderlichen Agent-Ergebnisjournal gespeichert. Fehlender Dateisystembeleg,
  Pfad-/Quellwechsel, nicht bestätigter Worker-Ausgang oder Legacy-Worker
  ergeben keinen automatischen Freigabenachweis.
- Neue V2-Prüftokens binden Originalauftrag, Revision, Resultatidentität,
  ursprüngliche und aktuelle Agent-Instanz/Generation, Backend und beide
  Belege. Ein vollständiger neuer Archivscan unter exklusivem Import-Lock
  muss denselben Archiv- und Quellenbeleg bestätigen. Der stabile Agent muss
  identisch und aktuell authentifiziert sein; Originalgeneration und
  Originalresultat werden nicht umgeschrieben. Ein altes Token kann keine
  neuere Generation oder Revision freigeben. Getrennte feste Worker-Diagnosen
  bleiben auch bei ungewisser Veröffentlichung im Agent-Journal erhalten.
- V8.2c-Archivprüfung bleibt erhalten. Alte Ergebnisse ohne beide Belege,
  einschließlich `worker_failed`, bleiben ausdrücklich ungeklärt; weder eine
  neue ID noch eine negative Archivsuche allein hebt ihre Sperre auf.
- Abnahme: isolierter Worker-Build, C++-Import-, FFmpeg-, Agent-Client-,
  Command-Client- und Command-Delivery-C++-Tests in der Rekonstruktion
  bestanden. Keine Produktivinstallation. Makefile-Gesamtbuild samt
  Architekturprüfungen und vollständige Regression im gepatchten yaVDR-
  Worktree sind noch erforderlich.
- Nächster eigener Schritt: ausdrücklich autorisierte Wiederholungsfreigabe
  historischer Aufträge mit nachvollziehbarer Historie und aktueller
  Quellen-/Archiv-/Staging-Prüfung; **nicht** Bestandteil der automatischen
  V8.2a/b-Freigabe. Mickey 17 und Rebel Moon bleiben bis dahin gesperrt.

## MT.REC11 (V8.3-Kandidat) – bewusst autorisierte historische Wiederholung

- V8.2a/b: yaVDR-Meldung vom 24.12.2026
  `PINNED_EXECUTOR_BUILD=PASS`, `FRONTEND=PASS`, `DEFAULT_BUILD=PASS`,
  `V82AB_VALIDATION=PASS`; keine Produktivinstallation, kein Neustart.
- Die alte Operation und ihr unveränderliches Agent-Resultat bleiben
  `outcome_unknown`. Bei einem alten Importfehler ohne Archivbeleg (auch
  `worker_failed`) kann ausschließlich der ursprüngliche berechtigte
  Akteur eine **neue** Einzeloperation mit der exakten früheren
  Operations-ID und Revision bestätigen. Die Erklärung, dass auch das
  frühere Zielarchiv geprüft wurde, ist keine technische Aussage über
  das damalige Ergebnis. Die vorhandene Quellen-ID bleibt unverändert.
  Die API nutzt `historicalRetry: "op_…:Revision"`; keine neue Queue,
  Tabelle, Berechtigung oder automatische Wiederholung.
- Die unveränderliche frühere Encoding-Entscheidung und gegebenenfalls
  Metadaten bleiben erhalten; lokales Encodieren erfordert erneute
  Zustimmung. Atomare Reservierung und erneute Prüfung im Core schützen
  vor konkurrierenden Operationen derselben Quelle, falschen IDs,
  veralteter Revision und Wiederholungen nach bestätigtem Erfolg.
- Gepinnter Agent und Worker verwenden die gesonderte Worker-Aktion
  `import-historical-retry`. Aktuelle Quellen-/Archividentität sowie
  vollständiger Scan unter demselben exklusiven Import-Lock vor
  Staging und erneut vor Veröffentlichung; alte Staging-Daten, passende
  Titel/Herkunftsmarker, unverifizierbare Einträge und Identitätswechsel
  verhindern neue Veröffentlichung. Keine automatische Entfernung alter
  Staging-Daten. Ein ausdrücklich nonce-gebunden bestätigter
  Preflight-Abbruch beendet nur die neue Operation als `failed_verified`.
  Ungewisse neue Ergebnisse bleiben wie bisher gesperrt.
- Keine automatische Quellenlöschung, auch nach bestätigter neuer
  Aufnahme. Agent lässt den Löschbeleg weg; Core erzwingt zusätzlich
  Readback ohne Löschbeleg. Erfolgsnachweis ausschließlich über VDR-Readback.
  Der frühere Auftrag bleibt weiterhin als ungeklärt sichtbar.
- Lokale Abnahme in der Rekonstruktion: Worker-Build, FFmpeg-Test mit
  simuliertem VDR-Index, Core-Command-Delivery inklusive neuer
  Wiederholungs-/Löschbelegtests, Public-API-Admission, Frontend-
  Komposition und gepinnter Executor-Build. Reale yaVDR-Regression und
  produktive Abnahme mit Mickey 17/Rebel Moon bleiben offen. Kein
  produktiver Eingriff und keine Änderung am separaten MLD-V9-Stand.

## MT.REC12 – yaVDR-Abnahme und Installationsregression (24.12.2026)

- V8.3: yaVDR meldete PUBLIC_API_ADMISSION, PINNED_EXECUTOR_BUILD,
  HISTORICAL_IMPORT_CONTROLLED_RETRY, FRONTEND, DEFAULT_BUILD und
  V83_VALIDATION jeweils PASS. Anschließend produktiv installiert, ohne
  VDR-Neustart. Historische Wiederholung von Mickey 17 erfolgreich:
  VDR-Aufnahme bestätigt, in der Aufnahmeliste sichtbar. Rebel Moon wurde
  nicht erneut importiert; Wiedergabe und Quellenbestand nicht separat geprüft.
- Konsolidierter getesteter Quellcode V7 bis V8.3 auf
  `work/media-import-recovery-v7`, Commit
  `b09ff7cec5ee902c79b6750e099b67f38ad901f3`; SOURCE_IDENTITY=PASS.
- Installationsbefund: globale und backendbezogene Handler-Freigaben
  divergierten; vorhandener Abgleich stellte Konsistenz wieder her.
  Ein älterer API-Client überschrieb IPTV-Methoden; manuelle
  Quellzusammenführung und PWA-Aktualisierung stellten das Frontend wieder her.
- Neuer expliziter Modus live-update-approved kombiniert geprüfte
  Runtime-Installation und Abgleich vorhandener Freigaben. Der
  Methodenvergleich verweigert Kandidaten mit fehlenden öffentlichen
  Client-Methoden. Keine automatische JavaScript-Zusammenführung.
- yaVDR-Test auf `00172e8b3ae8f38f4f43afda69dd9a3c2e06fe02`:
  INSTALLER_SYNTAX=PASS, FRONTEND_REGRESSION=PASS (11 Tests),
  APPROVAL_REGRESSION=PASS (13 Tests), INSTALLATION_REGRESSION=PASS.
  Keine Installation, kein Build, kein Neustart, keine produktive DB-Änderung.
- Kombinierter Runtime-/Freigabe-Rollback implementiert in `2131a5e7`.
  yaVDR-Test auf `3b3e9dfc126d61c5d21a4a6c491b5f9b54fa7466`:
  APPROVED_UPDATE_ROLLBACK=PASS (ein Test mit sechs simulierten
  Ablaufvarianten). Keine produktiven Schreibzugriffe oder Neustarts.
  Die Ablaufprüfung ersetzt keine reale kombinierte Rollback-Abnahme.
- Offen: produktive Abnahme des neuen Installationsmodus,
  Praxisabnahme MLD V9.1. Kein Merge nach main.


## MT.MLD9.1 – Autorisierte, identitätsgebundene und rücknehmbare MLD-ACLs

- Integriert auf dem yaVDR-validierten V8.3-Entwicklungszweig. Lokales
  root-eigenes Inventar, verifiziertes natives Aufnahmeziel, root-laufender VDR
  und MLD-Paketlayout sind weiterhin Voraussetzung für **neue** ACLs;
  explizite Hostpolicy und bereits beschreibbare Quellen bleiben unabhängig.
  Ursache beim MLD-Tester: gemeinsames Datenverzeichnis mit Modus 0777.
- Nur die bereits gespeicherten Medienquellen unter dem Elternverzeichnis
  des Aufnahmeziels, nicht das Datenverzeichnis, Aufnahmeziel oder
  System-/Konfigurationsbäume. Keine Links, fremden Mounts oder
  Veränderungen an Dateien. Mediennachweis bis Tiefe 2; höchstens 64
  Medien-Unterordner pro Quelle, Scanbudget 4000 Einträge wie im V9.1-Patch.
- Identität aus dem tatsächlich geöffneten Verzeichnis beim Scan und
  beim ACL-Schreiben, zusätzlich persistente Dateisystem-UUID und Inode.
  Der Suite-eigene Grant wird vor dem Setzen dauerhaft protokolliert.
  Entfernen der Quelle nimmt ausschließlich eigene ACLs zurück; mit
  mehreren Quellen bleibt ein gemeinsamer Grant bis zum letzten Besitzer
  gültig. Unveränderte fremde ACL inklusive Maske exakt wiederherstellen.
- Pfade mit Leerzeichen, Umlauten und Prozentzeichen werden im bestehenden
  Runtime-Drop-in passend quotiert; keine neue API, kein Neustart durch
  die Entwicklung. V8.3-Import- und historische Retry-Logik unverändert.
- Importierter V9.1-Patch wurde bei der Integration korrigiert: kein
  Scan-/Grant-Verzeichnistausch, keine Dateiöffnung über einen ersetzbaren
  Namen, dauerhafte Speicherung vor DAC-Mutation, ursprüngliche ACL-Maske
  beim Widerruf, eigenes Grant-Leselimit getrennt vom Unit-Drop-in.
- Isolierte Python-Autostart-Suite: 86 Tests, 76 bestanden, 10 Root-/ACL-
  Fälle in der unprivilegierten Entwicklungsumgebung übersprungen.
  Frontend-Syntax und reale Webkomposition einschließlich
  HISTORICAL_IMPORT_CONTROLLED_RETRY=PASS. Kein C++-Build erforderlich.
- Grenzen: Bindung erst beim ersten Abgleich, nicht beim Speichern der
  Quelle; andere Inode/UUID erhält keinen zusätzlichen DAC-Grant.
  Inode-Wiederverwendung nicht erkennbar. Ohne eindeutig verfügbare UUID
  kein neuer Grant. Verschobene Ordner behalten den Grant und die
  Widerrufsaufzeichnung bis zur eindeutigen Wiederauffindung am alten
  Pfad; bloßes Neuregistrieren am alten Pfad löscht diese Aufzeichnung
  nicht. Deinstallation und früher nicht protokollierte ACLs bleiben
  unverändert. Neue Unterordner werden erst beim nächsten Abgleich
  berücksichtigt. Echte MLD-Import-/Löschabnahme bleibt offen;
  kein produktiver Eingriff, kein main-Merge.
- yaVDR-Abnahme der isolierten Root-/ACL-Regression am 24.12.2026 auf
  `dc74cb8782a77c0a46d94c0e4fe261ffed4bfddc`: 86 Tests in 4,389 s,
  alle bestanden, keine übersprungen; darunter alle neun
  `MldSharedDataDirectoryTest`-Fälle. Das nachgelagerte Shell-Grep meldete
  fälschlich 0/9, weil die Klassennamen samt Methodennamen und teilweise
  mehrzeiligen Diagnoseausgaben nicht zum Muster passten. Maßgeblich ist
  die vollständige unittest-Ausgabe (OK). Kein Build, keine produktive
  Installation, keine Dienst- oder Datenbankänderung. Nicht mit echter
  Abnahme auf MLD gleichsetzen.

## MPERM (2026-12)
- Dateisystem-UUID-Bindung entfernt, Inventar-Readback beschleunigt.
- Privilegierter Dateihelfer (`vdr-suite-media-fileop`) mit `SO_PEERCRED`, `SocketMode=0660` + dynamischer Agent-Gruppe, Debian- & MLD-Paketierung, TOCTOU-Härtung und sicherem `linkat`+`unlinkat`-Rollback integriert.

## MT.MLD – Import-Lock und native TVScraper-Abstürze (02.01.2027)

- Basis: `main` `b502b947108dc08a5211300d82b9fac07dcdeeb7`.
  MLD 6.6 meldet am 01.01. zweimal `exit=138`,
  `import_lock_permission_denied`, `stage=start`, `detail=none`.
  Im Worker bedeutet das EACCES/EPERM beim Öffnen von
  `<konfiguriertes VDR-Aufnahmeziel>/.vdr-suite-media-import.lock`
  mit `O_CREAT|O_RDWR`, Modus 0600, vor Staging, Remux und Index.
  Die Agent-Unit läuft als `vdr:vdr` (UMask 0077); für VDR/Daemon
  enthält der Log keine gesetzten systemd-User. Effektive Prozess-UID,
  Zielpfad, Lock-Inode/Owner/Mode und Mount-Namespace fehlen im Bericht.
  Eine root-eigene 0600-Datei oder verweigerte Neuanlage sind mögliche,
  unterschiedliche Ursachen; keine davon ist auf diesem Host bewiesen.
- Reproduzierter Fehler: Eine bereits existierende, lesbare, nicht
  beschreibbare Lockdatei verhindert den Import, obwohl nur ein exklusiver
  `flock` und kein Schreiben in die Datei benötigt wird. Der Worker
  versucht bei EACCES/EPERM dieselbe reguläre, nicht verlinkte Datei
  lesend zu öffnen und erwirbt unverändert den exklusiven Lock. Kein
  Löschen, Ersetzen, chmod/chown, zweiter Lock oder Retry des Auftrags.
  Vollständig unlesbare Locks bleiben Exit 138; bei einem Dateisystem,
  das exklusive Locks auf lesenden Deskriptoren nicht unterstützt, bleibt
  der Import verweigert. Agent-Log unterscheidet nun bei Exit 138 die
  Beobachtungen `lock_present_denied`, `lock_missing_create_denied`,
  `lock_not_regular`, `lock_lookup_failed` ohne Pfade/Geheimnisse.
  Kein neues binäres Admission-Gate und kein Rechtewechsel.
- Kein Hinweis auf versehentliche Importe direkt unter `/` in dieser
  Datei: Produktionspfad kommt aus dem lokalen Quelleninventar;
  absolute, normalisierte, getrennte Quell-/Zielwurzeln sind bereits
  vorgeschrieben (`checkedRoot`, `inspectImport`). `/` ist mit jeder
  absoluten anderen Wurzel überlappend und wird vor dem Worker-I/O
  abgewiesen. Regression prüft auch relative Zielwurzel. Keine
  distributionsspezifische Pfadvorgabe. Andere Root-Dateien sind ohne
  Pfad-/Inode-/Prozessbelege nicht diesem Import zuzuordnen.
- Regression: isolierter Worker-Build und C++-Test (69 Prüffälle) mit
  tatsächlich verweigertem open, lesbarem Lock, konkurrierendem flock,
  unverändertem Lock-Inode/Mode/Owner, fehlendem Lock bei verweigerter
  Erstellung und erneut freier Lock-Erstellung. Root-Owner/UID-Wechsel
  bleibt CI-Variante; lokal nicht-root DAC-Surrogat, ACL-Test übersprungen.
  Gepinnter Agent-Executor enthält Journal-/Pfadfilter-Regression;
  Root-Fixture-Abnahme erfolgt in bestehender CI, nicht am produktiven VDR.
- TVScraper separat: 10 Kernel-Absturzmeldungen, 8 im tvscraper-Thread,
  davon 7 mit gleicher gemeldeter Bibliotheksposition. Die 503 gemeldeten
  invalid-artwork-file-Ergebnisse sind alle Typ 2 mit leerem Pfad und
  0x0-Dimensionen; upstream `services.c` erlaubt trotzdem EPG-Fallbackbilder
  bei `tNone`. SuiteBridge unterscheidet `no-artwork` von tatsächlich
  ungültiger nichtleerer Bildreferenz; EPG-Fallback und Provider-Aufrufe
  bleiben erhalten. Siehe `vdr-plugin-suite-bridge/BUILDING.md`.
  Kein Nachweis, dass SuiteBridge den nativen Absturz auslöst; für Zuordnung
  sind Backtrace und identischer TVScraper-Build mit Symbolen erforderlich.
- REAL-MLD/yaVDR: NOT_VERIFIED. Keine Installation oder produktive
  Rechteänderung. Bei einem tatsächlich root-eigenen 0600-Lock muss die
  bestehende native Besitz-/Dienstkonfiguration gezielt geklärt werden;
  kein pauschales Entfernen eines möglicherweise gehaltenen Locks.
