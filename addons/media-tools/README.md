# VDR-Suite Media Tools

**Medien für VDR importieren, prüfen und bei Bedarf umkodieren – direkt in VDR-Suite.** Media Tools ergänzt die bestehende VDR-Suite um einen quellbewussten Dateiimport, technische Vorprüfungen, automatische Metadatenzuordnung und optionale Aufnahmeverkleinerung. **VDR bleibt Eigentümer seiner nativen Aufnahmen**, und ein Import gilt erst nach unabhängigem Aufnahme-Readback als erfolgreich.

[Zur VDR-Suite](../../README.md) · [Installation nach Distribution](README.install.md) · [Roadmap und Abnahmestand](ROADMAP.md)

## Einstieg

| Ich möchte … | Hier anfangen |
| --- | --- |
| Media Tools kennenlernen | [Funktionen und Oberfläche](#was-media-tools-bietet) |
| Media Tools auf **yaVDR/Ubuntu** installieren oder aktualisieren | [Installationsübersicht](README.install.md) und [yaVDR-Anleitung](../../docs/media-tools-installation.md) |
| Die Möglichkeiten unter **Debian, MLD 6.6 oder openSUSE** prüfen | [Distributionen und Portabilitätsstatus](README.install.md) |
| Eine **bestehende** Installation kontrolliert übernehmen oder aktualisieren | [Installer-/Updater-Handoff](INSTALLER-RESUME.md) |
| Den aktuellen Entwicklungs- und Teststand erfahren | [Konsolidierte Media-Tools-Roadmap](ROADMAP.md) |
| Quellcode, Tests und frühere technische Entscheidungen nachvollziehen | [Implementierungsnotizen](IMPLEMENTATION-NOTES.md) und [Installationsinventar](INSTALLATION-BASELINE.md) |

## Was Media Tools bietet

- **Media Import:** Zugelassene Importquellen einschließlich Unterordnern durchsuchen. Film oder Folge anklicken und „Film importieren“ bestätigen; mehrere Filme mit Haken auswählen und gemeinsam vorbereiten. Nach bestätigter Aufnahme kann die Originaldatei automatisch entfernt werden; der tatsächlich bestätigte Status wird getrennt angezeigt.
- **Technische Vorschau:** Importfähigkeit und Filminformationen direkt anzeigen; unter „Datei- und Importdetails“ stehen die technischen Dateidaten, unter „Technische Details“ die genauen Auftragsdiagnosen.
- **VDR-gerechter Import:** Geeignete Quellen möglichst ohne Video-Umkodierung übernehmen; native Aufnahme, Index und VDR-/Core-Readback vor einer Erfolgsmeldung verifizieren.
- **Serien, Episoden und Artwork:** Vorhandene lokale Metadaten und eine eindeutige automatische TMDb-Zuordnung nutzen; das Original muss für die Zuordnung nicht erneut importiert werden. Uneindeutige Treffer bleiben kenntlich.
- **Stapelimport:** Eine bestätigte Auswahl dauerhaft im Core reservieren und serverseitig fortsetzen. Der Browser ist Beobachter, nicht Auftragstreiber. Aufträge lassen sich nach erneuter Anmeldung wiederfinden.
- **Status statt Status-Polling:** Der laufende Import nutzt Core-Operationen und Ereignisse über SSE. Ein Reconnect liest den bestehenden Auftrag erneut, ohne ihn neu zu starten. Bei ungewissem Ergebnis nicht erneut importieren, sondern „Status prüfen“ wählen.
- **Rectools-kompatible Markierungen:** `.skipped`, `.pc_encode` und `.duplicate` bleiben als bestehende Dateistatus verständlich sichtbar. Eine nachweislich bereits vorhandene VDR-Aufnahme kann als Dublette erkannt werden; keine neue Aufnahme allein durch einen Scan.
- **Media Check und HEVC-Shrink:** Aufnahmen getrennt prüfen oder eine freigegebene Aufnahme optional verkleinern. Der vorhandene Shrink-Flow gehört zu den Aufnahmeaktionen, nicht zu einer zweiten Importengine.

**Nicht enthalten:** eine allgemeine VDR-Reparaturfunktion, ein beliebiger Dateisystem-Explorer, freie FFmpeg-Kommandozeilen aus dem Browser oder eine universelle automatisierte Installation auf jeder Distribution.

## Oberfläche

![Media Import – Referenzmockup vom 27. Oktober 2026](media-import-reference-2026-10-27.png)

*Gestalterische Referenz, **kein Screenshot der aktuell installierten Oberfläche**. Die tatsächliche Desktop-/Handy-Parität wird in der [Roadmap](ROADMAP.md) separat abgenommen.*

Die Media-Import-Ansicht orientiert sich an drei Arbeitsbereichen: links **Quellen und Ordner**, mittig **Filme und Episoden**, rechts **Vorschau und Aktionen**. Auf kleinen Bildschirmen werden dieselben Inhalte als nacheinander zugängliche Ansichten dargestellt. Stapelauswahl und Status gehören zum jeweiligen Film beziehungsweise bestätigten Auftrag, nicht in ein separates technisches Formular.

### Typischer Ablauf

1. **Quelle öffnen:** Media Import zeigt die vom Backend angebotenen Ordner, Dateien und zuletzt bestätigten Zustände.
2. **Film oder Folge auswählen:** Die technische Vorschau prüft die konkrete Quelldatei lesend. Bereits vorhandene Aufnahmen und Rectools-Marker bleiben unterscheidbar.
3. **Metadaten verwenden:** Lokale NFO-Informationen und – wenn eindeutig vorhanden – die bereits gefundene TMDb-Identität werden vor dem Import gebunden. Eine manuelle TMDb-Wahl ist nicht der normale Pflichtschritt.
4. **Import bestätigen:** Direktimport ist der Standard, soweit technisch möglich. Eine nötige H.264-Umkodierung wird ausdrücklich ausgewählt; `.pc_encode` kann eine externe Bearbeitung kennzeichnen.
5. **Ergebnis sehen:** VDR-Aufnahme, native `info`, Index, Core-Status und danach die Aufnahmeübersicht werden über die bestehenden Produktwege nachgeführt. Ein ungewisser Auftrag ist keine Aufforderung zum blind wiederholten Import.

## Architektur

```text
VDR-Suite Webfrontend / spätere TV-Clients
           |
           v
Authenticated Public API v1 + Operation-SSE
           |
           v
Suite Core: Berechtigungen, dauerhafte Aufträge,
           Metadatenbindung, VDR-Aufnahme-Readback
           |
           v
Bestehender Backend-Agent: Quellinventar, Vorschau,
           genehmigte Worker-Ausführung
           |
           v
Media-Tools-Worker: Import / Check / HEVC-Shrink
           |
           v
VDR-native .rec-Aufnahme / info / index / Recording-Cache
```

Media Tools arbeitet **innerhalb** der VDR-Suite-Architektur. Der Core besitzt die dauerhafte Auftragsidentität und bestätigt den tatsächlichen Aufnahmezustand. Die Worker werden über die vorhandenen Agent-/Freigabewege ausgeführt; reine Lesefunktionen dürfen keine Mutation oder einen Import auslösen. Das Add-on hat keine eigene zweite Auftragsdatenbank.

## Installation und Distributionen

Die [distributionsbezogene Installations-README](README.install.md) führt zu bestehenden Anleitungen für **yaVDR/Ubuntu**, **Debian/Ubuntu-Pakete**, **MLD 6.6** und **openSUSE**. Die [portable Staging-Anleitung](../../docs/media-tools-portable-install.md) beschreibt den gemeinsamen geprüften Add-on-Payload.

**Wichtig:** Erfolgreicher Import auf yaVDR bedeutet nicht automatisch, dass ein neues MLD-/openSUSE-Paket oder eine Migration einer vorhandenen Installation bereits abgenommen wurde. Installationsart, Dienstnutzer, VDR-ABI, Werkzeuge und reale Verzeichnisse werden pro Host geprüft. Installation erteilt keine zusätzlichen Benutzerrechte und startet keine Medienaufträge.

## Entwicklungsstand – 11. November 2026

Die folgenden Abnahmen dokumentieren den damaligen Stand. Für die aktuelle Weiterentwicklung gilt die [Roadmap](ROADMAP.md), insbesondere PERM und die MLD-Importbefunde vom 11./12. Dezember 2026. Der reguläre Debian-Paketbau enthält mittlerweile Media Tools; die isolierte Noble-/Resolute-APT-Abnahme ist dokumentiert. Ein erfolgreicher MP4-/MKV-Import auf dem betroffenen MLD-System ist weiterhin nicht nachgewiesen. Frühere yaVDR-Abnahmen behalten ihren konkreten Geltungsbereich.

Die [Media-Tools-Roadmap](ROADMAP.md) hält die Einzelheiten und Nachweisgrenzen fest. Die wichtigsten Punkte:

| Bereich | Stand |
| --- | --- |
| **H.264-Import und HEVC-Direktimport über Core/Agent** | Reale, abgegrenzte yaVDR-Readbacks **PASS** |
| **HEVC-Aufnahme im Android-Webplayer** | Bild/Ton und durchgängige Wiedergabe **PASS**; aktueller Seek-Fix nach wiederhergestelltem Produktionsbundle vom Maintainer **PASS** gemeldet |
| **Browserunabhängiger Sammelimport (MT.EVENT5)** | Implementiert und durch Maintainer als **erfolgreich getestet** bestätigt |
| **Operation-SSE und Langläufer (MT.EVENT2–4)** | Integriert und durch Maintainer als **erfolgreich getestet** bestätigt |
| **Metadaten (MT.META6)** | **REAL-yaVDR PASS: 50/50 native `info`-Readbacks** mit `T`/`S`/`D` sowie nichtleeren TS-/Index-Dateien (26 Foundation, 24 Andor). Die beiden alten Andor-Titel S01E01 und S01E02 wurden am 11.11. gezielt korrigiert, beide mit `READBACK=PASS`; `VDR_REFRESH=NOTIFIED`. **Zusätzlicher Film-Readback „Caligola“:** `T`/`D` korrekt, technischer `S`-Importmarker gezielt entfernt; realer Host-Test `MEDIA_IMPORT_CPP_TEST=PASS checks=48`, `CALIGOLA_FIX=PASS`, Provenienz erhalten. Der Quellcodefix für künftige Filmimporte wurde anschließend über die kanonische Stage-/Deploy-/Verify-Kette auf yaVDR installiert (`RUNTIME_DEPLOYMENT_MATCH=YES`) und die laufenden Backend-Agent-/Daemon-Binaries mit `ACTIVE_BINARY=PASS` bestätigt (`MEDIA_IMPORT_FUTURE_FIX=ACTIVE`, `VDR_RESTARTED=NO`). Ein neuer realer Filmimport nach diesem Deployment ist damit noch nicht separat getestet. Eine aktualisierte Web-/TV-Ansicht ist damit noch nicht separat nachgewiesen |
| **Scan, responsive UI, Marker, Import-/Batch-Ansichten** | Implementiert; die abschließende Gesamt-/Mockup-Abnahme ist separat zu bewerten |
| **MT.UX6 – HEVC-Aufnahmeaktion in Karten** | `⋯` je Aufnahmekarte mit lesender Backend-Capability-Prüfung und Übergang in den bestehenden Hero-Shrink-Owner **SOURCE/ISOLATED PASS** (11.11.). Die vollständige Node-/CI- und reale yaVDR-/Touch-Abnahme dieser neuen Aktion ist noch offen; kein neues Encoding ohne Bestätigung |
| **Encoding-Konfiguration** | Typisierte Backend-Werte vorhanden; komfortable Web-Einstellungsseite noch nicht implementiert |
| **MLD/openSUSE und Release-Paketmigration** | Portabilitäts-/Staging-Arbeit vorhanden; reale distributionsspezifische Media-Tools-Abnahme offen |

**Bei den beiden vom Maintainer bestätigten Tests werden keine neuen Nachweistests allein wegen alter Roadmap-Texte angesetzt.** Eine genaue Runtime-Version, Testdauer oder ein bestimmtes Unter-Szenario ist durch die bloße Statusbestätigung nicht zusätzlich belegt.

## Für Entwickler

- **Quellen:** `addons/media-tools/{include,src,tests}`; Suite-eigene Integration unter `core/addons/media-tools/`, `core/agent/`, `api/rest/` und `web/frontend/`.
- **API:** [VDR-Suite Public API](../../api/README.md).
- **Bestehende gezielte Tests:** `make test-addon-media-import`, `make test-addon-media-shrink` sowie `node web/frontend/tests/test_media_import_composition.js`. Welche davon für eine Codeänderung erforderlich sind, hängt vom geänderten Teil ab.
- **Technische Referenz:** Die bisherige ausführliche README ist ohne inhaltliche Kürzung unter [IMPLEMENTATION-NOTES.md](IMPLEMENTATION-NOTES.md) archiviert.
- **Projektregeln:** [Repository-AGENTS.md](../../AGENTS.md) und [Add-on-AGENTS.md](AGENTS.md). Die Regeln sind keine Voraussetzung, um die Dokumentation zu lesen.

## Projektstatus und Lizenz

Die [Media-Tools-Roadmap](ROADMAP.md) führt die aktuelle lokale Statusübersicht mit historischen Implementierungsprotokollen. Der übergreifende operative VDR-Suite-Status steht in [CURRENT.md](../../docs/CURRENT.md); für reale Installationen gilt weiterhin der separat geprüfte Runtime-Stand. [Backend-Agent Simplification (BAS)](../../docs/development/bas-backend-agent-simplification.md) ist seit 23.11.2026 über PR #564 in `main` integriert; die vereinbarte Quellarbeit und belegte Agent-Kernabnahme sind abgeschlossen. Separate Restbefunde und noch offene Media-Tools-Abnahmen bleiben im jeweiligen Nachweis dokumentiert.

Für Lizenz und Rechteklärung des VDR-Suite-Codes gelten [LICENSE](../../LICENSE) und die [Provenienz-/GPL-Dokumentation](../../docs/gplv3-compatibility-audit.md).

## Wenn die Löschung einer Dublette ungeklärt bleibt

Ein bestätigter Import und das anschließende Löschen der Quelldatei sind getrennte
Aufträge. Für die Diagnose die Kennung des Löschauftrags verwenden. Im Journal
des Backend-Agenten zeigt `MEDIA_IMPORT_DELETE_DIAG` ab MLD.3.2.1 den Schritt
(`step`), den Fehlernamen und die Fehlernummer (`error`, `errno`) sowie
`unlinked`. Die neuen Felder gelten für neue Ausführungen mit aktualisiertem
Agenten. Alte Journalzeilen bleiben unverändert.

- Bei `step=unlinkat` und `error=EACCES` die Rechte des Agenten am
  Quellverzeichnis einschließlich ACL und Zugriffsrechten der Eltern prüfen.
  Bei `EROFS` den Mount und die Schreibpfade im systemd-Dienst prüfen.
  Ein beschreibbares Aufnahmeziel allein reicht zum Löschen der Quelle nicht aus.
- Bei `step=directory_fsync` und `unlinked=yes` war das Entfernen des
  Verzeichniseintrags erfolgreich, seine dauerhafte Speicherung ist ungeklärt.
  `unlinked=no` bedeutet nur, dass dieser Versuch kein erfolgreiches
  `unlinkat` gemeldet hat. Daraus folgt keine Aussage zum aktuellen Dateibestand.

Keinen ungeklärten Löschauftrag erneut ausführen. Die Diagnose ändert weder
Rechte noch Auftragsstatus. Für MLD beschreibt der
[Installationsleitfaden](../../packaging/mld66/README-first-run.md)
die getrennte Konfiguration von Schreibpfaden und lokalen Medienrechten.
