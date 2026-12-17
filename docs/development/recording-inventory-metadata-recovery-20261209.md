# Recording-Inventar, Native-Metadaten und Seriencover – Abnahme 09.12.2026

**Status: SOURCE auf main / UNIT und CONTRACT PASS / CI PASS / REAL-YAVDR Bestandserhalt PASS / Browser-Serienübersicht teilweise visuell bestätigt.**

Nicht nummerierte Fehlerkorrektur nach Phase 66. Keine neue Roadmap-Phase
und keine Änderung der API-v1- oder anderer Hardware-Freigaben.

Navigation: [Development Index](index.md) · [Current State](../CURRENT.md) ·
[Home Rebuild Closeout](post-phase66-home-rebuild-closeout.md) ·
[Recording-list dirty hint](suitebridge-recording-list-dirty-hint.md).

## Fehlerbild und Ursache

Der Maintainer meldete fehlende Seriencover, unvollständige Staffelzuordnungen
und kodierte VDR-Ordnernamen (u. a. Firefly, The Knick, Stargate#3A_Universe).
Die Korrektur gilt für alle Serien, nicht für fest hinterlegte Titel.

Am 09.12.2026 meldete das Daemon-Journal bei einem bekannten Bestand von
1.125 Aufnahmen erfolgreiche Cache-Ersetzungen mit 161, 344, 662 und
wieder 1.125 Aufnahmen (08:40–08:41 Uhr), dazwischen ein HTTP-Timeout.
Auch am 06.–07.12. wurden Teilinventare beobachtet. VDR baut seine
Recording-Liste beim Start inkrementell auf; eine formal gültige
HTTP-Antwort beweist noch keine vollständige Liste.

Der alte Enrichment-Pfad entfernte Native-Metadaten samt zugehöriger
Artworks/Personen für im aktuellen Inventar fehlende Recording-Keys.
Teilbestands-Ersetzung und dieses Pruning erklären den wiederkehrenden
Verlust und langsamen Wiederaufbau. Die exakte Zahl historisch gelöschter
Zeilen wurde nicht separat geloggt. Recording-Cache und Native-Metadaten
haben unterschiedliche interne Keys; die Bestandszuordnung erfolgt über
backend_id und backend_native_id.

## Implementierter Umfang

| Commit auf main | Änderung |
| --- | --- |
| [b9c9e2c4463a](https://github.com/hotzenplotz5/vdr-suite/commit/b9c9e2c4463a5d4a7864de188ecb3181b4856c00) | Kein automatisches Pruning der Native-Metadaten allein aufgrund fehlender Inventarmitgliedschaft; persistente Personensuche berücksichtigt die aktuelle Inventarmitgliedschaft. |
| [5f99ee5a36ca](https://github.com/hotzenplotz5/vdr-suite/commit/5f99ee5a36ca32505be8ff4e446a1c6056f9b660) | Vollständige Initialisierung der Personensuchabfragen im Regressionstest; keine Warnungsunterdrückung. |
| [464b775fa9c5](https://github.com/hotzenplotz5/vdr-suite/commit/464b775fa9c50d9117e2e872d66e11556c793d11) | Fehlende Metadaten bevorzugen; 8er-Batches bei bearbeitbarem Rückstand im 10-Sekunden- statt 60-Sekunden-Takt, sonst unveränderte 60 Sekunden. |
| [9ab53b9fe20d](https://github.com/hotzenplotz5/vdr-suite/commit/9ab53b9fe20d8c5a79983ba1dee3d81f1368b13b) | Bei lokalem Loopback-VDR fehlende, weiterhin existierende .rec-Verzeichnisse als Indiz für ein Teilinventar erkennen; den letzten bestätigten Cache lesbar halten und über die bestehende Retry-Queue erneut abfragen. |
| [a19c0e86369f](https://github.com/hotzenplotz5/vdr-suite/commit/a19c0e86369f152d250f7abbd6bec32846cae72f) | Gemeinsame Cache-Execution-Lease während nativer Metadaten-Provider-Reads freigeben, vor Persistenz wieder übernehmen. |
| [85602969e28f](https://github.com/hotzenplotz5/vdr-suite/commit/85602969e28fe6eabbdca9a1b4dc9aa13fd4015a) | Bei ergänzendem Public-v1 Series-Detailread bereits angereicherte Mitglieder derselben Gruppe bevorzugen; vorhandene Gruppenposter ohne zusätzliche Detailabfrage nutzen. |

Vorangegangene Titel-/Cover-Korrekturen auf main sind im abgenommenen
Stand enthalten. Keine titelbezogenen Sonderfälle, neuen Datenbanktabellen,
zusätzlichen Daemon-Worker oder Browser-Polling-Schleifen. Der bestehende
Recording-Cache bleibt Inventarautorität; ein verworfener Teilbestand wird
nicht als bestätigter Cache-Commit oder SSE-Abschluss veröffentlicht.
Ein tatsächlich umbenanntes oder gelöschtes .rec-Verzeichnis löst nicht
dieselbe positive Existenzprüfung aus (automatisierter Test).

## Exakter Installationsnachweis

09.12.2026, yaVDR, lokale Zeit (CET), Backend default.

```text
INSTALLED_SOURCE_SHA=85602969e28fe6eabbdca9a1b4dc9aa13fd4015a
RUNNING_VERSION=git-85602969e28f
RUNNING_SHA256=c47dc2181072b6905f65ce13e764725a0d834ddff3be90690102c14bd9c05dbf
DAEMON_INSTALL=PASS
DB_BACKUP_DECISION=NOT_REQUIRED
PWA_STATIC_SHELL_RELEASE=PASS
```

Der Operator führte den inkrementellen Build aus, übernahm den
versiegelten Kandidaten (BUILD=REUSABLE) und aktualisierte die statische
home-recording-discovery.js samt PWA-Shell-Manifest. Kein Clean-Build
und keine Datenbanklöschung; keine Schemaänderung erforderlich.

Vor dem abschließenden Neustarttest meldete die Datenbank 1.125 Cache-
Aufnahmen und 1.077 Native-Metadatensätze mit content_state=found sowie
48 mit content_state=not_found (Summe 1.125; 95,7 % found).
Frühere Diagnose-Snapshots hatten 470, später 773 Native-Metadatensätze
gezeigt. Die Gleichheit der Gesamtzahlen allein beweist keine vollständige
1:1-Zuordnung und kein vollständiges Artwork. Die 48 negativen Treffer
sind nicht 48 fehlende Cache-Aufnahmen.

## REAL-YAVDR – Neustart bei laufendem Core

Der Operator startete vdr.service neu, während der installierte
vdr-suite-daemon (PID 32904) weiterlief. Ein lesender SQLite-Test verglich
die vor dem Neustart gespeicherten backend/native-ID-Mengen in
vdr_recording_cache und vdr_recording_native_metadata für 180 Sekunden
im Zwei-Sekunden-Takt. Tatsächliche Provider-Readback-Werte aus dem Journal:

| Uhrzeit | VDR-Inventar | Cache-Aktion | Erhaltener Bestand |
| --- | ---: | --- | ---: |
| 10:41:12 | — | Ausgangsmessung | 1.125 |
| 10:41:25 | 272 | deferred: incomplete-local-inventory | 1.125 |
| 10:41:32 | 552 | deferred: incomplete-local-inventory | 1.125 |
| 10:41:47 | 1.125 | stored=true, genreIndexed=true | 1.125 |

```text
VDR Restart RC: 0
Minimaler Aufnahmebestand: 1125
Maximal fehlende Aufnahmen: 0
Maximal fehlende Metadatensaetze: 0
BESTANDSERHALT=PASS
vdr.service: active
vdr-suite-daemon.service: active
```

Die zuvor reproduzierte Teilinventar-Fehlerkette ist auf dem realen
lokalen yaVDR nachweislich behoben: zwei unvollständige Antworten wurden
nicht übernommen, der vollständige Bestand anschließend persistiert
und der Genre-Index aktualisiert. Kein Verlust der vor dem Test
vorhandenen Native-Metadaten-Identitäten in den gemessenen Snapshots.

## Browser – visuelle Teilabnahme

Der nach dem Fix gelieferte Screenshot zeigt zehn Serienkarten, sämtlich
mit Cover, lesbarem Titel und Folgenzahl:

| Serie | Angezeigte Staffeln | Folgen |
| --- | ---: | ---: |
| Band of Brothers | 1 | 10 |
| Battlestar Galactica | 6 | 78 |
| Firefly | 1 | 15 |
| Foundation | 3 | 26 |
| Game of Thrones | 8 | 73 |
| Obi-Wan Kenobi | 1 | 6 |
| Rom | 1 | 2 |
| Star Wars-Andor | 2 | 24 |
| Stargate Universe | 2 | 40 |
| The Knick | 1 | 10 |

Die zuvor gemeldeten Problemfälle zeigen wieder Cover und lesbare Titel;
die Folgenzahlen entsprechen der vorherigen Bestandsdiagnose.
Der Screenshot ist Operator-Evidenz, nicht als Bilddatei in Git abgelegt.
Er belegt weder die exakte Zuordnung jeder Folge zur Staffel noch die
übrigen fünf Serien oder die messbare Cover-Ladezeit.

## Automatisierte Nachweise

Exakter Produktcode-SHA: 85602969e28fe6eabbdca9a1b4dc9aa13fd4015a.

| Ebene | Prüfung | Ergebnis |
| --- | --- | --- |
| UNIT/CONTRACT | test-recording-cache-refresh-queue | PASS |
| UNIT/CONTRACT | test-vdr-recording-cache-repository | PASS |
| UNIT/CONTRACT | test-vdr-recording-native-metadata-enrichment-service | PASS |
| PRODUCTION-WIRING | tools/check_recording_cache_failure_recovery.py | PASS |
| PRODUCTION-WIRING | tools/check_recording_native_metadata_runtime_wiring.py | PASS |
| FRONTEND | test-phase66-recording-discovery-frontend | PASS |
| DEPLOYMENT | PWA shell generate/check, daemon-only build/apply | PASS |
| CI | [VDR-Suite CI #14055 / 48268183758](https://github.com/hotzenplotz5/vdr-suite/actions/runs/48268183758) | PASS |
| CI | [Recording R2 #3575 / 48268184108](https://github.com/hotzenplotz5/vdr-suite/actions/runs/48268184108) | PASS |
| CI | [Public-v1 Recording + Genre #3616 / 48268183662](https://github.com/hotzenplotz5/vdr-suite/actions/runs/48268183662) | PASS |
| CI | [VIDAA #3597 / 48268183837](https://github.com/hotzenplotz5/vdr-suite/actions/runs/48268183837) | PASS |
| REAL-YAVDR | Neustart mit reproduziertem Teilinventar | PASS |

Die lokalen Ziele wurden als zusammenhängende Erfolgskette ausgeführt.
Im gezeigten erneuten Enrichment-/Repository-Compileroutput sind keine
Warnungen vorhanden; ein global warnungsfreier Clean-Build wird nicht behauptet.

## Grenzen und Abschluss

- Die lokale Existenzprüfung ist für Loopback-Provider implementiert;
  entfernte VDR-Backends ohne lokalen Dateisystembezug besitzen damit
  noch keine entsprechende Vollständigkeitserkennung.
- Die Lebensdauer verwaister Native-Metadaten nach endgültiger Löschung
  ist nicht durch ein neues automatisches Pruning geregelt. Das Fehlen im
  Inventar allein ist bewusst kein Löschbeweis.
- Tatsächliche Recording-Löschung/Umbenennung wurde im realen
  Neustarttest nicht mutierend geprüft; die Existenzprüfung ist
  automatisiert abgedeckt.
- Die schnellere Batch-Cadence ist im Code und Test belegt. Ein
  zusätzlicher Last-/Latenzbenchmark wurde nicht gemessen; die
  Wiederherstellung des Metadatensatzbestands war schon vor der finalen
  Installation sichtbar. Kein gemessener 6-facher Durchsatz.
- Die vollständige visuelle Staffel-/Episodenabnahme aller 15 Serien
  und die Auflösung der 48 negativen Scraper-Treffer sind nicht nachgewiesen.

Der ursprüngliche lokale Bestandsverlust ist real abgenommen. Die
Dokumentation ändert weder den installierten Code noch den Abnahmestand
anderer Workstreams und erfordert keinen neuen Build oder Neustart.
