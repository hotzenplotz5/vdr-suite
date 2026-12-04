# Public API v1 coverage and client migration roadmap

## Verbindlicher Abschlussumfang – Feature-Freeze (30.11.2026)

Betreiberentscheidung: Die flächendeckende Legacy-/Webfrontend-Migration endet hier. API v1 wird als stabile externe Schnittstelle mit dem bereits vereinbarten F1–F7-Funktionsumfang fertiggestellt, nicht als Neuentwicklung des Webfrontends. Bestehende öffentliche Verträge, Funktionen, Autorisierung, Performance und SSE bleiben erhalten.

- Keine neuen Endpunkte, Architekturumbauten oder Umbenennungen allein für eine einheitliche URL-Struktur. Interne Browser-/PWA-, Cache-, Artwork-, native Identitäts- und Kompatibilitätswege dürfen bestehen bleiben, sofern der öffentliche Vertrag funktioniert. Die historischen Restmigrationseinträge unten sind damit keine eigenständigen Release-Aufträge mehr.
- **ERLEDIGT 04.12.2026:** [PR #563](https://github.com/hotzenplotz5/vdr-suite/pull/563) wurde mit den neun zusätzlichen main-Commits (ADDON-SIM, Media Tools, MLD) nach `main` integriert: `e298a7059cc60dd53af0a04e78db0460ec9a8a28`. Der ehemalige Finalisierungsbranch ist gelöscht. Kein Rebase/Force-Push und keine Produktivinstallation im Rahmen der Integration.
- Danach die bestehende erforderliche CI auf dem integrierten Kandidaten stabilisieren. Nur konkret nachgewiesene Defekte oder fehlende zugesagte Public-v1-Funktionalität beheben. Keine zusätzlichen Gates, keine neuen Berechtigungen und kein Polling.
- F8 als einmalige gemeinsame Abnahme gemäß [zentraler Hardware-Abnahmematrix](../development/public-v1-final-hardware-acceptance.md): vorhandene Nachweise wiederverwenden, nur geänderte oder bislang unbelegte Fälle prüfen, insbesondere F6 Marks/Cut und F7 Device-Playback/Resume. Bestehende reale Timer-/SearchTimer-/Recording-Abnahmen nicht pauschal wiederholen.
- Nach Betreiberfreigabe bereits nach `main` integriert; verbleibende Korrekturen und die endgültige F8-Abnahme direkt auf `main` abschließen. Danach API v1 freigeben. Weitere Client-Features, IPTV, Music, HbbTV und Add-on-Erweiterungen sind keine neuen Voraussetzungen für diesen Release.

Status 04.12.2026: Feature-Freeze vereinbart, Source-Integration abgeschlossen; finale CI, dokumentarischer Vertragsabgleich und F8 bleiben offen. Keine vorweggenommene Releasefreigabe. [CURRENT](../CURRENT.md) ist die volatile Statusquelle, die [API-Referenz](../../api/README.md) der Entwickler-Einstieg. Die folgenden älteren Einträge sind Entwicklungshistorie; ihre technischen Befunde bleiben erhalten.


## Browser-Migration – historischer EPG-Client-Owner (30.11.2026)

Der serverseitig an `channel-logos.js` angehängte Altbestand nutzt für Kanalliste und Übersicht den vorhandenen backendgebundenen vollständigen Kanalkatalog, für Now/Next den versionierten Client-Owner und für explizite Kanal-Details den vorhandenen geschützten Cache-Refresh mit Browser-CSRF. Ein Refresh, danach ein Read; bei Refresh-Fehler kein Read oder Retry. Kein neuer Route-/Grant-/Polling-Pfad. Cache-Status und Cache-Refresh sind weiterhin separate First-Party-Betriebsverträge. Die binären EPG-Artwork-URLs bleiben zunächst unverändert: `EpgArtworkPublicJsonSerializer`, `EpgScraperMetadataPublicJsonSerializer`, `HomeCacheScope` und Service Worker verwenden diese Identitäts-/Proof-Pfade. Keine Umdeutung von Cache-IDs zu nativen Event-IDs. Fokussierter Bundle-Test erweitert; vollständige CI und Real-VDR-Abnahme ausstehend.

## TVScraper-Metadaten – versionierter Browser-Read (30.11.2026)

`GET /api/v1/browser/epg/metadata` nutzt denselben SQLite-/Demand-Queue-Controller und dieselben Backend-/Channel-/Event-IDs. OpenAPI, Authentifizierungsparität, PWA-Proof und Router-Inventar sind angepasst. Fehlgeschlagene SQLite-Materialisierungen melden keine falsche Fertigstellung. Die binären Artwork-URLs bleiben bewusst kompatibel; ihre Migration ist ein separates Slice. Vollständige C++-/CI-/Real-VDR-Abnahme ausstehend.

## TVScraper-Materialisierung – Browser-SSE (30.11.2026)

Die bestehende Demand-Queue meldet abgeschlossene Materialisierungen pro Backend an den vorhandenen HTTP-Lifecycle-Owner; dieser publiziert `epgMetadata` über denselben Snapshot-Change-Feed/SSE. Keine EPG-/Live-TV-Gesamtinvalidierung, keine neue physische Browser-Verbindung und keine zeitgesteuerten Metadaten-GETs. Pending, NotFound und TransportFailure nutzen die bisherigen Queue-/Backoff-Zustände; offene Detailkarten reagieren auf passende Backend-Events und Resync. Device-Domains unverändert. C++-/CI-/Real-VDR-Abnahme ausstehend.

## Browser-Migration – EPG-Fenster (30.11.2026)

Public-v1-Einzelkanal-Fenster bleiben unverändert. Die bisherigen Browser-Sammel- und Kompatibilitätswege verwenden jetzt `/api/v1/browser/epg/window` und `/api/v1/browser/epg/channel-window`. Derselbe Controller, dieselben Parameter, keine Requests pro Kanal zusätzlich, kein neuer Polling-Pfad. Die bestehende Artwork-Identität und PWA-Cache-Proof-Regeln werden erhalten. Bild- und Metadaten-Endpunkte bleiben separat zu prüfen; vollständige C++-/CI-/Real-VDR-Abnahme ausstehend.

## Browser-Migration – EPG Now/Next und Artwork-Manifest (30.11.2026)

Zwei versionierte **first-party-private** GET-Verträge (`/api/v1/browser/epg/now-next`,
`/api/v1/browser/epg/now-next-artwork`) delegieren an dieselben EPG-Cache-Controller wie bisher.
Home lädt weiterhin einen kompakten Request für eine Senderseite, danach
optional genau ein Manifest für dieselbe Seite und denselben `fromTime`.
Der historische Voll-Read behält seinen bisherigen Query-/Response-Vertrag.
Keine Einzelanfragen je Sender, kein Provider-Refresh, kein Polling.
Browser-/Managed-Basic-Authentifizierung und bestehende Cache-Scope-Nachweise
bleiben erhalten; Device-Verträge/Grants und Legacy-Serverrouten unverändert.
Die Bild-URLs behalten absichtlich ihre bisherige Identität und Autorisierung;
eine Umstellung auf die striktere öffentliche Artwork-Route ist nicht Bestandteil
dieses Slices. Verglichen mit bestehender Home-Ansicht bleibt die Darstellung
identisch; eine externe Kodi/Plex-Latenzmessung ist nicht verifiziert.
Router-/Security-/PWA-/Browser-Regressionen und OpenAPI angepasst; vollständige
C++-/CI- und Real-VDR-Abnahme ausstehend.


## Browser-Migration – Legacy-Aufrufer-Inventur (30.11.2026)

Statische Exact-HEAD-Inventur aller 95 produktiven JS-/HTML-Dateien auf
`92546239b6bad4d692d6dda23f221388636287d3`, einschließlich Shell-/Worker-Code,
Client-API und Module. Keine Aussage über tatsächliche Aufrufhäufigkeiten
oder externe Clients. Unbenutzter allgemeiner Persons-Wrapper entfernt;
Public-v1-Aufnahme-Personensuche bleibt erhalten. 62 klassifizierte
Browser-Operationen (53 Base, fünf Genre, vier Live Remote).

| Restgruppe | Beobachtete Aufrufer / Entscheidung |
| --- | --- |
| Channel-Katalog | App, Live-TV, Channel-Day-Program, Timer/Suchtimer; Public-v1-Katalog vorhanden, generische und explizite Browser-Kompatibilitätsaufrufe noch prüfen |
| EPG | Home-Now-Next, App, Live-TV, Channel-Day-Program; Cache-Betrieb/Refresh separat vom öffentlichen EPG-Lesevertrag; Channel-Window und Artwork-Parität offen |
| Recording/Genre | Home-Rails, Recording2-Identität, Move/Timer/Suchtimer/Import-Verzeichnisse; native Identitäts- und Ordneradapter, historische Artwork- und ältere-Daemon-Kompatibilität separat prüfen |
| Broadcast Companion / Remote | HbbTV, Teletext, Fernbedienung/Live-Overlay: bestehende separate Session-/Control-Verträge; kein blindes öffentliches Mapping |
| Browser-Authentifizierung und Medien | Login/Restore/Logout/First-Admin, Live-/Recording-Session-Kompatibilität und ereignisbezogene Reachability-Probes separat prüfen |
| Addon-/Einstellungen | Backend-bezogene Artwork-, Encoding-, Import- und Settings-Helfer fachlich prüfen; keine neuen Berechtigungen |
| PWA / Diagnose | Cache-Proof- und Artwork-Routen-Classifier sind keine eigenständigen Netzwerkaufrufer; alte Routen erst nach Kompatibilitätsinventur entfernen |

Die historische `epg-cache.js` enthält noch einen 5-s-Change-Feed-Timer,
ist nicht direkt in der aktuellen `index.html` eingebunden; ihre tatsächliche
Asset-/Loader-Erreichbarkeit muss vor Entfernung separat nachgewiesen werden.
Kein Polling hinzugefügt. Keine Legacy-Serverroute entfernt. Diese Inventur
ist kein F8-Abschluss und keine vollständige Laufzeitabnahme.

## Browser-Migration – SSE (30.11.2026)

Quellkandidat: `GET /api/v1/browser/events` versioniert den vorhandenen
Browser-EventSource mit demselben LiveTransportController, Replay, Last-Event-ID,
Subscriber und Writer. Alle Browser-Module teilen weiterhin eine Verbindung.
Device-Eventvertrag `GET /api/v1/events` bleibt getrennt und unverändert.
Die Browser-Authentifizierung bleibt wie bei den Legacy-Reads; Device-
Credentials dürfen weder den neuen Browser-Stream noch die versionierte
Browser-Selector-Projektion öffnen (Paritätskorrektur).
Kein Polling, keine neue Eventquelle, kein neuer Grant und kein zusätzlicher
Provider-Read. HTTP-Replay-/Device-Authentifizierungs- und Browser-
Lifecycle-Regressionen angepasst; vollständige CI und Real-VDR-Abnahme offen.

## Browser-Migration – ungenutzte Status-/Overview-Wrapper (30.11.2026)

Exact-head-Inventur aller 95 produktiven JS-/HTML-Dateien auf
`f6712b3b81190ba06c13471afa5f33b59585874d`: kein produktiver Aufrufer der beiden
alten Runtime-Wrapper außerhalb ihrer eigenen Definitionen/Exporte. Deshalb
entfallen die Wrapper und ihre aktiven Inventareinträge. Die Legacy-Server-
Routen bleiben für Diagnosen und Kompatibilität unverändert. Keine neuen
Public-v1-Routen für Host/Port/native Aufnahmeinformationen; Home bleibt beim
versionierten Backend-Selector und Snapshot. Bestehende Regressionen prüfen
die Entfernung. Vollständige CI und Real-VDR-Abnahme noch offen.

## Backend selector migration — source candidate

The browser now uses `GET /api/v1/browser/backends`, a versioned first-party-private
read of the existing registry. Order, initial selection, access and capability
presentation remain unchanged. No extra provider read, grant, polling or fallback.
Generic grant-scoped discovery remains unchanged. Router/security parity and
browser single-request/error tests are included; full CI and real VDR acceptance
remain pending.

## Browser-Migration – Backend-Snapshot (30.11.2026)

Source-Kandidat: `GET /api/v1/backends/{backendId}/snapshot` nutzt denselben Snapshot-Owner wie Legacy. Ein einziger Cache-Zugriff statt Kopie der vier Inventarvektoren, keine Provider-I/O. Die bestehende positive Backend-Discovery-Scope wird auf genau ein Backend gebunden; keine neue Berechtigung. Antwort ohne Host, Port, native Pfade oder Credentials; Cold-State und fehlender diskFreeMb bleiben unterscheidbar. Browser und Referenzclient nutzen den versionierten Read. Bestehende per-domain Home-Cache-Proofs bleiben erhalten. Die autoritative Recording-Zahl stammt weiterhin aus dem begrenzten Recording-Folder-Read, nicht aus der provisorischen Snapshot-Zahl. Backend-Selector und Status/Overview sind im nachfolgenden Quellstand abgeglichen; vollständige Abnahme bleibt offen. OpenAPI und bestehende Inventarprüfung ergänzt.

## Browser-Migration – vollständiger Channel-Katalog (30.11.2026)

Source-Kandidat: additive Ein-Backend-Projektion `GET /api/v1/channels?backendId=…&view=catalog` im vorhandenen Public-v1- und Snapshot-Owner. Die vollständige Senderansicht benötigt damit einen Request, keine wiederholten paginierten Bestandsprojektionen und keine zusätzlichen Provider-Reads. Native Kanalnummer, ID, Gruppe und bisherige Anzeigefelder bleiben erhalten. Bestehende paginierte TV-/Device-Verträge und Grants bleiben unverändert; der unabhängig authentifizierte Legacy-Browser-Read bleibt bei älterem Daemon oder fehlendem Public-Read-Grant als Kompatibilität bestehen. Referenzclient, OpenAPI sowie Runtime-, Security- und Browser-Regressionen ergänzt. CI und Real-VDR-Abnahme offen. Die EPG-Zeitleiste verwendet denselben vollständigen Katalog mit expliziter Backend-ID; Channel Sort und Timer-/SearchTimer-Editoren nutzen die gleiche Einzelabfrage mit ihrer bisherigen öffentlichen DTO-Projektion. Paginierung im Browser bleibt nur als Kompatibilität für ältere Daemons bestehen. Gezielte Sendernamensauflösung bei EPG-Details ist noch offen. Channel Move: source candidate `POST /api/v1/channels/actions/move?backendId=…`, strikte JSON-Eingabe und bestehender `channels.move`-Grant, gemeinsame typisierte Ausführung mit Legacy, unveränderter Refresh-Callback. Browser und Referenzclient migriert, keine automatische Schreibwiederholung. OpenAPI, Drift-Inventar und Regressionen ergänzt. Nummern sind backend-lokale Positionen; keine neue Revisions- oder Idempotenzpflicht. Exact-Commit-CI und Real-VDR-Test offen.

## Browser-Migration – Media Tools und Image-Vertragsinventur (29.11.2026)

- `ad9ceadb42c4bbebf4077dc2fe9deecda6d3d27a`: TMDb-Kandidatensuche, Staffeln und Episoden einschließlich gruppiertem Batch über vorhandene Public-v1-Routen; unveränderte Grants und CSRF, keine weiteren Provider-Requests.
- `752145188799f90b4ab8bac03ed9fe12ae5646b2`: explizite TMDb-Zuordnung vorhandener Importaufnahmen über Public-v1 `manual`/`assign` mit `rec_`-ID und aktuellem Revisionsread. Exakter Folder-Read liefert aktuelle IDs direkt, native Alt-Karten benötigen höchstens einen gezielten Identitätsread; kein Inventarscan. Durable v2-Importzuordnung bleibt alleiniger serverseitiger Writer. Isolierte JS-Prüfungen PASS; volle CI/Real-VDR offen. Interner Importzielread und Kandidatenbilder bleiben zu bewerten.
- Image Gallery: sechs vorhandene versionierte Pfade (acht Methoden) in zentralem OpenAPI und bestehendem Drift-Check ergänzt; keine Runtime-, Grant- oder Aktivierungsänderung. Referenzclient enthält Gallery-Reads bereits. Vollständiger OpenAPI-Guard und reale Abnahme bleiben getrennt nachzuweisen.

## Browser-Migration – exakte historische Aufnahmeidentität (29.11.2026)

Der alte interaktive native-ID-Resolver paginierte den Recording-Query-Bestand. Der private bestehende Folder-Owner erhält eine `view=identity`-Projektion: exakter backend-/native-gebundener Cache-Read über den ergänzten SQLite-Index, bestehender PublicRecordingIdentityRepository-Owner, ausschließlich `backendId` und `recordingId` als Antwort. Keine neue Public-v1-Route, kein neuer Grant und kein Bestandsread für aktuelle kanonische Karten. Nur ein tatsächlicher Ordner-Response eines älteren Daemons ermöglicht die bisherige interaktive Kompatibilitätsauflösung. Fehler und inkonsistente Identitäten werden nicht durch eine Bestandsabfrage umgangen. Der Home-native Metadatenread bleibt bis zum Nachweis der bestehenden Browser-Grant-Parität offen; keine Inventurscans je Metadatenaufgabe. Router-, Cache-Queryplan-, Client- und Resolver-Regressionen ergänzt. Kandidaten-CI und Real-VDR-Abnahme offen.

## Browser-Migration – abgelöster Aufnahmebrowser (29.11.2026)

Auf Basis `05166e0847d62c92c05bd296eccf06c53f03e897` (alle sieben PR-Workflows PASS) wurden alle 95 produktiven JS-/HTML-Dateien unter `web/frontend` auf die alten Recording-Browser-Aufrufer geprüft. Nur `app.js` enthielt die alte Action-/Folder-Ladeverkabelung; `epg-cache.js` enthielt zusätzlich den alten Refresh-Aufruf. Beide Pfade und die zwei privaten Browser-Action-Wrapper entfallen. Recordings 2 bleibt produktiver Owner für Public-v1-Aktionen, Ordnernavigation und SSE-Reconciliation. Serverkompatibilität, native-only Folder-Fallback und Berechtigungen bleiben unverändert. Die verbleibende Aufrufermigration, Kandidaten-CI und F8 sind offen.

## Browser-Migration – Serienhierarchie und Suchinventur (29.11.2026)

Draft PR #563, bestehender Branch `work/api-v1-finalisierung-f2-f8`.

- `5b8757569dbcbee21e4c9a02ad47c4b235353a42`: fehlende RecentlyWatched-Link-Abhängigkeiten im SearchTimer-Refresh-Integrationstest ergänzt; beide Fast-CI-Läufe erreichten danach den späteren Browser-Timer-Test ([CI](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46236305577), [R2](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46236305537)).
- `aabcf686c605586472c94c473dd9b0e21eabda5f`: veraltete Erwartung privater Timer-Writer an den bereits migrierten produktiven Vertrag angepasst; Public-v1-Direct-Actions, CSRF, AUX und fehlende Capability ohne doppelten Writer werden geprüft.
- `be8ea45fb5691533e14bbfef6e6ef8942347a0e1`: Home-Serienhierarchie schreibt ausschließlich Public-v1. Alte Karten verwenden den vorhandenen backendgenauen Identitätsresolver, aktuelle Karten benötigen keinen zusätzlichen Read. Set/Clear, Revision, Specials und Doppelfolgen bleiben erhalten. Fokussierte Regression in isolierter V8-Ausführung PASS; vollständige Node-/CI- und Real-VDR-Abnahme offen.
- Die vollständige Aufruferinventur der 95 produktiven JS/HTML-Dateien unter `web/frontend` auf `be8ea45f` fand keinen Aufrufer von `fetchClientEpgSearch` außerhalb seiner Definition und seines Exports. Browser-Wrapper, Export und lebende Vertragsinventur bereinigt; Serverroute bleibt erhalten. Zwei produktive Cast-Suchaufrufer nutzen bereits den Public-v1-`match=person`-Pfad.
- Globale Suche: produktiver Dialog nutzt 24 Treffer pro Domäne, Offset 0, ausgewähltes Backend und den bestehenden AbortController. Der Public-v1-Standardpfad ist vorhanden. Der alte Browser-Fallback bleibt noch erforderlich, da das bestehende Public-v1-GET beide Backend-Read-Grants verlangt und der historische Browser-Read anders autorisiert ist; zusätzlich unterscheiden sich alte Query-Grenzen/Zeitraumparameter. Weder neue Berechtigung/Sperre noch Aufweichung des bestehenden Device-Vertrags wird eigenmächtig eingeführt. Die Paritätslücke bleibt offen. Private Serien-Metadaten-Reads für native Alt-Karten sowie Settings-Artwork sind separat zu bewerten.

- Der bisher private Genre-Mitgliedschafts-Wrapper delegiert jetzt ausschließlich an den vorhandenen Public-v1-Owner. Auch ein Aufruf über den alten Methodennamen sendet keinen privaten Request; Serverkompatibilität bleibt unverändert. Regression für den alten Namen und 403 ohne Zweitrequest ergänzt.

Kein neuer Branch, kein Merge, keine Installation. Die Gesamtmigration ist offen.

## Browser-Migration – CI und PWA-Cache-Restabgleich (28.11.2026)

Draft PR #563, bestehender Branch `work/api-v1-finalisierung-f2-f8`.
Kein Merge, keine Installation, keine Hardwarefreigabe.

| Source-Commit | Änderung / Nachweis |
| --- | --- |
| `51dc6098e5e6413553d80b9d377abc5cf40a7afd` | Public-v1 SearchTimer-Preview-Refresh: standardisierte Problem Details und exakte interne Security-Audit-Assertions. Der folgende Fast-CI-Lauf erreichte den API-Router-Linkschritt; kein vollständiger Fast-CI-PASS. |
| `a808c332a91133180db671071dca34c1df41a33c` | Service Worker erkennt bestehende serverseitige Home-Cache-Scope-Header auf öffentlichen Movie/New/Folder- und Genre-Reads. Haupt-CI [46167349143](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46167349143): Frontend, Packaging, Architektur, Docs und Make-Audit PASS; Fast-CI FAIL. Fünf von sieben Workflows erfolgreich. |
| `a4eab3a34b125a40376bea97e2c77ae5f1365354` | Nachgewiesener Linkerfehler von `test-api-router`: bestehende RecentlyWatched-Implementierungen im Ziel ergänzen, analog zum HTTP-Server-Test. Keine Produktcodeänderung, kein abgeschwächter Test. |
| `6f7ef01b101d3fa1c62bb1db9a2ee98bfe2001f2` | Public-v1 Recording-, EPG- und Preferred-Artwork-Home-Previews verwenden bestehenden Browser-Session-/Backend-Scope und Final-byte-Validator. Worker, HTTP-Scope- und Preview-Regressionen ergänzt. Keine zweite Cache-Implementierung, kein Polling, keine neue Berechtigung. |

**P1 Timer-Writer:** `3e75226d742e7649cdb4c0cb3284cf67a1103d35` migriert den letzten im Audit von 95 produktiven Browser-JS/HTML-Dateien gefundenen privaten Timer-Schreibaufrufer (Remote REC-Stopp) zum bestehenden Public-v1 Timer-Owner. [Frontend-CI](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46170348397/job/141057186898) PASS einschließlich Cache- und Remote-Regressionen. Nachfolgender Cleanup entfernt zwölf nicht mehr verwendete private Browser-Wrapper; öffentliche Preview-, Operations- und Mutationstests sowie serverseitige Legacy-Verträge bleiben bestehen. CI des Cleanup steht aus.

**P1 Genre-Empfehlungen im Recording-Hero:** Der produktive Aufrufer „Mehr aus …“ verwendet direkt die vorhandene öffentliche Genre-Übersicht und Mitgliedsseite. Die Karten behalten die kanonischen Aufnahme-IDs und vorhandenen Artwork-IDs, ohne zusätzliche Detailabfrage pro Karte. Regression für Backend-Scope, Selbst-Ausschluss, Artwork und Navigation ergänzt; CI ausstehend. Der anschließende Aufrufer-Audit über 95 produktive Browser-JS-/HTML-Dateien bestätigte, dass fetchClientRecordingForPublicId nicht mehr verwendet wird. Der Wrapper und sein Export sind entfernt, die Vertragsmatrix ist abgeglichen. Andere private Genre-/Serien-Kompatibilitätspfade bleiben offen.

Finaler C++-/CI- und Real-VDR-Nachweis für die letzten beiden Kandidaten
steht aus. Public-v1-Bild-Caching betrifft nur explizite `variant=home`
und erfolgreiche, autorisierte Bild-Reads. Original-/Genre-Bilder und
bestehende Device-Zugriffe bleiben unverändert; die bisherige getrennte
Recording-/EPG-Cache-Isolation gilt weiter. Keine gemessene
Hardware-Performance behauptet.

**P1 Kanal-Editoren:** Die produktiven Timer- und Suchtimer-Editoren
verwenden bereits den kompakten Public-Channel-Katalog mit nativem
Kanalnummern-Sortiervertrag. Der private Kompatibilitätspfad ist noch
nicht entfernt: der bisherige Legacy-Read verlangt Authentifizierung,
während Public Channel `channels.view` bzw. `media.live.play` im
Backend-Scope verlangt und nicht alle bisherigen Editor-Berechtigungen
abbildet. Eine ersatzlose Entfernung wäre keine nachgewiesene Parität.
Die vollständige Migration der produktiven Aufrufer bleibt offen.


## Browser-Migration – Recording/Home-Restabgleich (28.11.2026)

Repository `hotzenplotz5/vdr-suite`, Branch
`work/api-v1-finalisierung-f2-f8`, Draft PR #563. Source-Kandidaten,
keine Release-/Hardwarefreigabe. Diese Ergänzung aktualisiert den historischen
F3-/F4-Paritätsbefund, ohne die darunter dokumentierten früheren Stände zu ändern.

| Source-Commit | Web-Pfad und Regression |
| --- | --- |
| `bc4f24f217a0fd113902f955e5fc5a50d074b371` | Home-Serien-Metadatenkorrektur: Public-v1 manual/assign mit `rec_` und exaktem Backend, vorhandene Identitätsauflösung für alte Karten. `test_media_tools_metadata_backfill.js`, isolierte V8-Ausführung PASS |
| `b577bffbf0a09a79c001b311c05d03aa294d1362` / `7bb63a96b527b641c70b647641e7041534a2c833` | Genre-Detailaufruf: Public-v1 Recording-Detail statt nativer Folder-Brücke; bestehender Detail-Owner. `test_genres_runtime.js`, isolierte V8-Ausführung PASS; Architekturvertrag aktualisiert |
| `d4216d99ca58e751fbe808a9804aaf52a44eab32` | Home-Inline-Genre: öffentliche Membership und Detailmetadaten, unveränderte Artwork-/Paging-Owner; `test_phase66_home_inline_discovery.js`, isolierte V8-Ausführung PASS |
| `32555af33ca2990f259680bd4e300d013c1d67a4` | Globale Suche: Public-v1 Recording-Detail ohne native Brücke für öffentliche Karten; Legacy-Suchtreffer vorläufig unverändert. Fokussierter V8-Navigationstest PASS |
| `a19dbc1c032cb663e1ed6680496e2d02ce6a530f` | Home-Initialisierung und SSE-Reconciliation funktionieren auch ohne private Client-Methoden; `test_phase66_recording_discovery_progressive.js`, isolierte V8-Ausführung PASS |
| `11f6cb8f14e4ab04a4742528fd574fc6374beb04` | Home-Bestandszahl: vorhandener Public-v1 Folder-Browse mit `limit=1` und globalem `catalogTotalCount` statt separatem privaten Cache-Status-Read. Kalter/unverfügbarer Bestand ist nicht null. `test_phase69f_client_error_mutation_fallback.js` (vier fokussierte Transportfälle in isoliertem V8 PASS) und `test_phase66_home_shell_composition.js` erweitert |

**CI:** Auf `a19dbc1c032cb663e1ed6680496e2d02ce6a530f` alle sieben
Workflows bestätigt erfolgreich: [Haupt-CI #13469](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46154382044),
[Acceptance #375](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46154381978),
[Recording/Genre #3033](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46154381979),
[R2 #2992](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46154382012),
[VIDAA #3014](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46154381994),
[Native Timer #722](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46154381969),
[SuiteBridge #1610](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46154382026).
Für `11f6cb8f14e4ab04a4742528fd574fc6374beb04` ist die
[Haupt-CI #13470](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46157148508)
noch separat abzunehmen. Keine installierte Daemon-Version oder neue
VIDAA-Buildnummer verifiziert; reale yaVDR-/Hisense-Abnahme: **PENDING**.
Der neue Bestandsread hat im normalen Public-Pfad dieselbe Anzahl HTTP-Aufrufe,
aber seine Laufzeit wurde nicht auf realer Hardware verglichen. Die
bereits vorhandene ältere Folder-Kompatibilität bleibt vorläufig erhalten.

**Serien-Hierarchie:** Public-v1 POST für kanonische Karten nutzt die
bestehende Hierarchie-Repository- und Identitätsauflösung sowie
`metadata.recording.assign` und vorhandenes CSRF. Keine zweite Mutation,
kein Polling; native-only Karten behalten vorerst ihren bisherigen
Kompatibilitätspfad. OpenAPI, Referenzclient und fokussierte Regressionen
ergänzt; finaler CI-/Hardware-Nachweis offen.

**Timer-Editor-Schreibpfad (28.11.2026):** Die Browser-Session nutzt
für CREATE, UPDATE/TOGGLE und DELETE ausschließlich die bereits vorhandenen
Public-v1-Writer (durable für gebundene, direkt für externe/ungebundene Timer).
Die vorhandene AuthorizationService-Grantauswertung ist auch für Human-
Wildcard-Grants maßgeblich; Device-Exact-Grant und Browser-CSRF bleiben
unverändert. Fehlende Public-v1-Capability oder Read-/Write-Ablehnung werden
sichtbar gemeldet, nicht über private Writer umgangen. Die früheren
unversionierten Wrapper bleiben bis zur vollständigen Aufrufer-Inventur
bestehen; alte Daemons ohne Direct-Action-Contract sind keine
Public-v1-Paritätskandidaten. CI und echte VDR-Abnahme sind separat offen.

**Timer-Lesewege:** Auch bisher ungescopte Timerlisten-/Konfliktaufrufe
verwenden ausschließlich Public v1 mit explizitem bisherigen Default-Backend.
Die produktiven Home-/EPG-/Timer-Aufrufer liefern bereits die ausgewählte
Backend-ID. Keine Legacy-Ausweichabfrage bei Transportfehlern.

**Suchtimer-Preview-Cache (28.11.2026):** Aktiver Browser-Refresh
über Public v1, derselbe Controller/Cache und vorhandene Scope-/CSRF-
Autorisierung. 14-Tage-/96-pro-Kanal-Parameter bleiben erhalten.
Keine zusätzlichen Provider-Abfragen, kein Polling, keine zweite
Cache-Implementierung. OpenAPI, Referenzclient, Security- und Router-
Regressionen ergänzt; finaler CI-/Hardware-Nachweis offen.

**Nachweisbare Restlücken:**

- Backend-Selector und Snapshot sind als Quellkandidaten umgesetzt; exakte
  CI-/Real-VDR-Parität bleibt nachzuweisen. Generische Discovery bleibt getrennt.
- Device-SSE bleibt Device-only. Browser-SSE ist separat versionierter
  Quellkandidat; CI und reale Transportparität bleiben nachzuweisen.
- Private Serien-Metadaten-/Artwork-Kompatibilität, native ID-Adapter und
  Legacy-Fallbacks sind nicht vollständig entfernt. Produktive Aufrufer
  einschließlich Live-TV, EPG, Kanalbearbeitung, HbbTV, Teletext und Addons
  vollständig auditieren; interne Browser-/Betriebsrouten fachlich trennen.

Keine Änderung an bestehender Security-Policy, kein neuer Branch, keine
Installation und kein Merge. F8 bleibt offen.

## API.V1.F5 – Abschließender Restabgleich (24.11.2026)

Ausgangsstand `2688e36fb026`: alle 35 CI-Jobs / sieben Workflows PASS.
Der Abgleich der produktiven Browser-Aufrufer ergibt zwei konkrete
Restlücken: Human-Suchtimer-Session und native Live-Timerliste des
ausgewählten Backends. Beide werden im vorhandenen Servicepfad geschlossen.

| Funktion | Ergebnis des Restabgleichs |
| --- | --- |
| Normale Timer / EPG-Timer / Assignment / Operation | Bestehende Public-v1-Verträge und F5.6.1–6; kein neuer Schreibpfad |
| Timerliste / Konfliktindizes / AUX / Untertitel | `GET /api/v1/native-timers/live/list?backendId=...` verwendet vorhandenen Live-Service und vollständigen Serializer; native Reihenfolge und Felder bleiben erhalten, bestehender paginierter Snapshot-Vertrag bleibt unverändert |
| Suchtimer LIST / DETAIL / VERSION / CREATE / UPDATE / ACTIVATE / DEACTIVATE / DELETE | Bestehende Routen; Human-Session mit vorhandenen konkreten Grants statt Administratorpflicht, CSRF und Scope unverändert |
| Gespeicherte Suchtimer-Vorschau | Public v1 mit vorhandenen EPG-/Live- und Suchtimer-Grants |
| Entwurfs-/Bearbeitungs-Vorschau | Public-v1-Draft-Preview übernimmt die bestehenden Kanal-, Dauer-, Uhrzeit- und Wochentagsfilter über denselben SearchTimerPreviewService; Matcher-Warnungen bleiben sichtbar im API-Ergebnis. Browser-Neuanlage und Bearbeitung verwenden denselben Public-v1-GET ohne Legacy-Fallback. Regex, 40 sichtbare Treffer, Gesamtzahl/Kanalzahl und Matcher-Warnungen bleiben erhalten. HTTP-/Referenzclient-/Browser-Regressionen ergänzt; CI und reale Abnahme offen. Keine Prognose für Blacklists oder native Aufnahmeentscheidungen. |
| MLD / reale Hardware | Vereinbarte externe Interop- und gemeinsame F8-Abnahme; keine Wiederholung bestätigter CRUD-Fälle |

**Ergänzung 24.11.2026 – F5/F8-Quellabgleich:** Die technische
Entwurfsvorschau erhält die bisherigen beschreibenden EPG-Metadaten
(Beschreibung, Dauer, Content-Deskriptoren, Altersfreigabe, Trefferfelder,
erste/letzte Startzeit) aus denselben Matches. Native interne IDs
bleiben privat; die maximal 40 gelieferten Treffer sind von der
Gesamtzahl getrennt. Der öffentliche Vertrag der gespeicherten
Vorschau bleibt unverändert. OpenAPI und der vorhandene Read-only-
Acceptance-Runner berücksichtigen die bestehende Browser-/Device-
Authentifizierung und den exakten Draft-Pfad vor dem ID-Template.
Keine neuen Grants, keine VDR-Mutation. Final-HEAD-CI und Real-VDR
noch separat nachweisen.

Der bisherige Live-Adapter liefert bei Providerfehler auch eine leere
Liste; dieses bestehende Verhalten bleibt zunächst identisch, wird nicht
als neue Fehler-/Vollständigkeitsgarantie ausgegeben. Keine neue
Persistenz, kein neuer Grant, keine Änderung an Timer- oder SearchTimer-Writer.
Vergleich: VDR/epgsearch-Editor ist die fachliche Baseline; native AUX-/
VPS- und Suchtimer-Rechteparität von Kodi/Plex nicht verifiziert.
CI auf dem neuen Kandidaten sowie F8 bleiben offen.

## API.V1.F5.6.6 – Native Timereditor-Parität (Source-Kandidat)

| Bestehender Webeditor | Public-v1-Pfad |
| --- | --- |
| Aktiver, eindeutig projizierbarer Timer, optionale Wochenmaske und AUX | Bestehender dauerhafter Manual-Intent mit NTPREVIEW, Agent, SuiteBridge und Readback |
| Wochenmaske ohne Ersttermin, inaktiver Timer, VPS/PDC | `POST /api/v1/native-timers/actions/create` über exakt den bestehenden VDR-Aktionscontroller und RESTfulAPI-Executor; native Datum-/Masken-/Flag-/AUX-Felder unverändert |
| Konflikt oder nicht attestierbare Preview | Nur explizites `409 native_editor_required` vor Admission erlaubt einmaligen direkten nativen CREATE; generische 409/503, verlorene Antworten und ungewisse Operationen niemals erneut dispatchen |
| Konfliktliste | `GET /api/v1/native-timers/conflicts/live?backendId=...` über den vorhandenen epgsearch-Konfliktreport des ausgewählten Backends; unveränderte Konfliktzahlen/Einträge und Verfügbarkeitsstatus |
| Rechte | Bestehendes `timers.create` / `timers.view`, Device-/Browser-Scope, CSRF, native Backend-Schreibpolicy |

Keine neue DB, kein zusätzlicher nativer Executor, keine neue Konfliktsimulation.
Die direkte Aktion liefert das vorhandene synchrone Resultat nach nativer
CREATE-Preflight/Readback; sie ist keine verwaltete durable Operation.
Die bestehende konservative EPG-/Manual-Admission bleibt unverändert.
Konkurrenzvergleich: Der native VDR-/epgsearch-Editor bleibt fachliche
Referenz für Wochenmasken, VPS und Konfliktberichte; Kodi/Plex-Verhalten
für VPS und opaque VDR-AUX ist nicht verifiziert.
CI und gezielte reale VDR-Abnahme sind offen.

## API.V1.F5.6.5 – AUX-CREATE (Source, Abnahme offen)

| Web-Editor-Feld / Vorgang | Public-v1 CREATE |
| --- | --- |
| One-shot / native Wochenmaske, Titel, Verzeichnis, Zeit | Bestehender Manual-Intent- und Preview-Pfad |
| Optionales Plugin-AUX (z. B. epgsearch) | Durable CREATE-Payload, Agent, NTCREATE, native Korrelation und bytegenauer Readback ohne Suite-Marker |
| Wiederholung desselben Keys | Gleiche Bytes: bestehende Operation; andere Bytes: Konflikt |
| Normale Grants, CSRF, SSE | Unverändert; kein zweiter Writer |

Konkurrenzvergleich: VDR-eigener Timereditor ist die verbindliche
Baseline; Kodi/Plex-Kompatibilität für opaque VDR-Plugin-AUX ist nicht
verifiziert. Kein fremdes AUX-Schema und keine zusätzliche Berechtigung.
Die bereits bestehenden Preview-Grenzen bleiben unverändert. Der Browser
behält für deaktivierte/VPS-Timer den bestehenden VDR-Editorpfad bei, bevor
irgendein Public-v1-POST erfolgt; kein Fallback nach ungewissem Ausgang.
Allgemeine Konflikt-/Wiederholungsparität bleibt offen. CI/Real-VDR
und vollständige F5/F8-Abnahme bleiben offen.

## API.V1.F5.6.4 – Laufende Aufnahme stoppen (24.11.2026; Source)

Die bestehende Public-v1-Native-DELETE-Operation wird für verifiziert
verwaltete/übernommene aufnehmende Timer verwendet: Die native
SuiteBridge-DELETE-Ausführung stoppt unter VDR-Write-Lock zuerst den
Recorder und entfernt anschließend den Timer. Die unveränderte dauerhafte
Operation bestätigt den Abschluss erst durch tatsächlichen Native-Readback.
Die passive Binding-Aktualisierung akzeptiert nur die explizit
verifizierbaren VDR-eigenen `tfRecording`-/EPG-Statuswechsel;
andere Timeränderungen bleiben Konflikte. Der Browser ruft auch beim
Button „Aufnahme stoppen“ zuerst diesen Public-v1-Pfad auf.
Externe/ungebundene Timer behalten den in Slice 3 eingebundenen
direkten VDR-Writer. Plugin-ABI, vollständige Final-Head-CI und
ein echter VDR-Stopp mit Testtimer sind noch nicht abgenommen.


## API.V1.F5.6 – Web-Timer-Editor (Quellstand, unvollständig; 23.11.2026)

**F5.6.1 – Native Wochenwiederholung (Source, finaler VDR-Test offen):**
Die vorhandene manuelle Public-v1-CREATE-Route akzeptiert nun optional
ein kanonisches natives `weekdays`-Muster. Die erste Ausführung wird
gegen die VDR-eigene Lokalzeit und einen **separaten initial-only**
NTPREVIEW-Befund geprüft; spätere Wiederholungen verwaltet ausschließlich
VDR. Der vorhandene atomare Intent/Assignment/Operation-Writer und
idempotente Offline-Replay erhalten `recurringSchedule` und die
native Wochentagsmaske. C++-, HTTP-, Referenzclient- und
Browser-Regressionen wurden als Quelle ergänzt; realer VDR und
vollständige CI sind noch nicht als PASS bestätigt. Repeating-Formulare
mit explizitem erstem Datum und kompatibler Preview verwenden Public v1
(mit AUX seit F5.6.5), sonst bleibt die bestehende native Timeraktion. Die konservative
Preview verweigert derzeit weiterhin bestehende aktive recurring
Timer, VPS-/deaktivierte Kandidaten und unsichere Konkurrenz.
**Keine allgemeine Wiederholungs-/Konflikt-Parität behaupten.**

**F5.6 – Rechteparität (früherer Source-Stand; Hardware offen):**
Der Public-v1-SecurityHttpGate erkennt für Human-Browser-Sessions nun
vorhandene backendbezogene `timers.create`, `timers.modify` und
`timers.delete` neben `role.admin` an. Bestehende CSRF-, Device-Grant-,
Backend-Scope- und Audit-Prüfungen bleiben. Regressionen für nichtadministrative
Human-Accounts und CSRF sind ergänzt (Commit `33e708238`).

**F5.6.2 – Native AUX-Read und gezieltes MODIFY (Source; CI/HW offen):**
`GET /api/v1/native-timers/{timerId}/aux?backendId=...` liefert den
rohen VDR-AUX-Wert unabhängig von den nativen Binding-ETags, ohne
veraltete 304-Antworten. Bei bereits verifiziert verwalteten/übernommenen
Timern unterstützt `POST /api/v1/native-timers/{timerId}/modifications`
für UPDATE optional **beide** `expectedAux` und `aux`; normale Updates
ohne das Paar erhalten AUX unverändert. Die vorhandene Autorisierung
`timers.modify`, If-Match, Idempotenz, Agent-/Provider-Fencing,
Operation/SSE sowie Native-Readback bleiben bestehen.
Die NTMOD-v2-Ausführung prüft den ursprünglichen AUX-Fingerprint
direkt unter VDR-Write-Lock, bevor sie native Felder/AUX ändert;
alte NTMOD-v1-Aufträge werden unverändert verarbeitet.
Durable Payload und Agent-Recovery tragen die opt-in-AUX-Änderung;
Readback bestätigt neben den Timerfeldern den tatsächlichen AUX-Wert.
Die Browser-Form sendet hierfür eine Public-v1-Mutation, keinen zweiten
Legacy-Writer. **Kein neuer Table, kein zweiter Timer-Schreiber.**
Zum damaligen F5.6.2-Stand waren AUX beim CREATE und externe/ungebundene
Timer noch offen; siehe F5.6.3 und F5.6.5 für die späteren Source-Schritte.
Real-VDR-Acceptance bleibt offen.


Auf PR #563 wurde die Browser-Komposition im bestehenden Timer-Modul
schrittweise auf Public API v1 umgestellt. Manuelles einmaliges CREATE
mit kompatibler Preview und optionalem plugin-spezifischem `aux` nutzt die vorhandene durable
`/api/v1/manual/timer-intents`-Route und bestätigt den VDR-Zustand
erst über Operation/SSE. UPDATE, TOGGLE und DELETE verwenden die
Public-v1-Native-Timer-Routen für `verified` Managed/Adopted Bindings,
mit serverseitigem ETag, Browser-Session/CSRF, stabilem
Idempotency-Key und Operation/SSE. Auch Wiederholungstimer können
als bereits gebundener Timer über Public-v1-UPDATE bearbeitet werden.
Unverändertes natives VDR-`Aux()` bleibt beim NTMOD-UPDATE erhalten;
`priority/lifetime=0` bleibt korrekt. Die bestehende
Public-v1-SecurityHttpGate-Regel erlaubt Browser-Mutationen mit den
vorhandenen backendbezogenen Timer-Grants oder Administratorrolle,
jeweils unter CSRF (belegt durch `test_public_native_timer_admin_security.cpp`).
Auf eine definitive HTTP-403-Ablehnung fällt der Web-Editor deshalb nur
auf die **separat autorisierte bestehende** Timer-Aktion zurück; unbekannte
Mutationsergebnisse lösen dagegen keinen zweiten Writer aus.

**Keine Installationsfreigabe:** Unbeschränktes wiederkehrendes CREATE sowie
konkurrierende/VPS-/inaktive Kandidaten bleiben außerhalb des konservativen
Preview-Vertrags, werden aber im bestehenden nativen Editorpfad seit F5.6.6
über Public v1 bedient. F5.6.3, F5.6.4 und F5.6.5 ergänzen die historischen
Lücken für externe Timer, Aufnahme-Stopp und AUX beim CREATE im jeweils
beschriebenen Source-Umfang. Der native Binding-Fingerprint bleibt frei
von plugin-spezifischem `aux`; die CREATE-spezifische Operation verifiziert
AUX separat. Die reale VDR-Abnahme steht aus.

Regressionsnachweise im Branch: der Browser-Formular-/Karten-Test
`test_timer_public_v1_browser_native_actions.js`, die reale
Browser-Adapter/Referenzclient-Komposition im
`test_timer_public_v1_browser_create.js` und die bestehende
Public-v1-Acceptance-CI. Die Isolations- und Frontend-Tests sind keine
Hardwareabnahme. PR #563 bleibt Draft; **F5.6 und F8 bleiben offen**.


## API.V1.F5.5 – Timer-Schreibparität (Quellstand, noch nicht abgeschlossen; 23.11.2026)

**F5.5.5.3 – Reference-JS-Client (keine Browser-Migration):**
`submitManualTimerIntent` verwendet den unveränderten HTTP-POST
ohne EPG-If-Match, mit vollständiger One-shot-Spezifikation,
Client-CSRF, Idempotency-Key, Operation-Location und keinem Retry.
Der bestehende `test-public-v1-native-timer-read-client`-Target
enthält den fokussierten Regressionstest. F5.6-Webfrontend-Umstellung
bleibt unabhängig.

Der Reference-JS-Client prüft für Titel/Verzeichnis jetzt dieselben
1024 UTF-8-Bytes wie die bestehende C++-Admission und behandelt
`If-Match` unabhängig von der Header-Schreibweise. Der fokussierte
JavaScript-Regressionstest ist in einer isolierten Laufzeit ausgeführt;
GitHub-Actions- und Real-VDR-Abnahme bleiben davon unberührt.

**F5.5.5.4 – Operation-Readback-Vertragsprüfung (Source-Stand):**
Der Manual-CREATE-HTTP-Test prüft die tatsächliche flache Public-v1-
`DurableOperation`-Antwort (`operationId`, `state`, `backendId`,
`links.self`) ohne fiktives `operation`-Wrapperobjekt. Der
Reference-JS-Test nutzt dieselbe Response-Form und prüft zusätzlich
das explizite Wiederholen einer dauerhaft gespeicherten Operation mit
`state=outcome_unknown`; HTTP 202 bestätigt weiterhin keine native
Timer-Erstellung. Die drei bestehenden F5-Referenzclient-Tests wurden
auf dem HEAD `438525b7` in einer isolierten JavaScript-Laufzeit mit
`TextEncoder`-/`URLSearchParams`-Kompatibilität ausgeführt: alle PASS.
Dies ist ausdrücklich **kein regulärer Node-Testlauf, kein C++-Build,
keine GitHub-Actions-CI und keine Real-VDR-Abnahme**.

**F5.5.5.2 – Public-v1 Manuell-CREATE (Source-Stand; CI/Hardware offen):**
Die Route POST /api/v1/manual/timer-intents nimmt absolute Unix-Zeiten,
Kanal, Titel/Verzeichnis, Priorität, Lebensdauer, Enabled und VPS an.
Der Daemon löst Backend-Kanal, native VDR CLOCK und den verifizierten
NTPREVIEW auf; der bestehende NativeTimerCreateAdmissionService nimmt
Intent, ausgewählte Assignment und Operation in EINER Transaktion an.
Browser-Administrator+CSRF oder Device mit exaktem timers.create-Grant
nutzen die bisherige Sicherheitsprüfung. Read-only Replay der dauerhaften
Operation funktioniert ohne Backendkontakt; kein zweiter Writer/DB-Schema.
Regressionsfälle für HTTP, Auth, Idempotenz, Backend-Drift und native
Konfliktnachweise ergänzt, aber **CI/real VDR noch nicht bestätigt**.
Die native Preview belegt noch keine universelle VPS-, Recurrence- oder
Kollisionsparität; provider-spezifisches Aux bleibt bewusst gesondert.



**F5.5.5.1 – Manuelle TimerIntent-Abbildung (ohne öffentlichen Writer):**
Der bestehende ADR-0044-`manualWindow`-Intent und die unveränderte
`NativeTimerSpecification` erhalten eine gemeinsame, reine Draft-Projektion
`ManualTimerIntentDraft`. Sie übernimmt eine serverseitig qualifizierte
Backend-/Kanalquelle sowie bereits vom Backend ermittelte lokale Zeitbezüge;
die Daemon-Zeitzone wird **nicht** für VDR-HHMM umgedeutet. Titel, Verzeichnis,
Tag, HHMM, Priorität, Lebensdauer, Active und VPS bleiben vollständig in
der gewünschten nativen Assignment-Spezifikation erhalten. Der bestehende
TimerIntent-Domain-Test sichert diese Abbildung und abweichende
Kanal-/Zeitevidenz ab. Keine neuen Tabellen, Dienste, Berechtigungen,
Protokolle oder Timer-Writer.

Der bereits bestehende Test `test-phase64-timer-assignment-planner`
verwendet die manuelle Draft-Projektion mit derselben produktiven
`planTimerAssignment`-Funktion und verifiziert die vollständigen
gewünschten Native-Felder, die Ablehnung einer falschen
Kanalquelle und einer veralteten Backend-Generation.

Auch der vorhandene `test_timer_intent_application_service` führt
den manuellen Draft über die existierende `submitAndSelectPrimary`-
Anwendung in die persistierte, **noch nicht provisionierte** Assignment.
Er prüft vollständige Titel-/Ordner-/Optionsfelder und den
revisionsstabilen Readback/Replay. Keine künstliche Native-CREATE-Ausführung.

Der vorhandene atomare CREATE-Regressionstest
`test-phase69-atomic-timer-create-admission` führt den manuellen
Draft mit einer aktuellen Backend-/Kanal-Planning-Candidate nun
durch `submitAndSelectPrimaryInCurrentTransaction` und
`NativeTimerCreateAdmissionService::admitInCurrentTransaction`.
Er prüft die **eine** SQLite-Transaktion für Intent, Assignment und
Operation inklusive vollständiger Rollback-Freiheit, exakter
Wunsch-Spezifikation und idempotentem Operation-Replay.
Der zunächst reine Domain-Teststand wurde inzwischen um die produktive Public-v1-HTTP-/Daemon-Komposition erweitert; CI und Hardwareabnahme stehen aus.

**Weiter offen:** Final-HEAD-C++-Build/HTTP-Integrationstest, Real-VDR-Mutation und Operation-Readback, vollständig bewiesene Web-Parität. Kein Merge, keine Installation aus diesem Source-Stand.



**F5.5.4 – Legacy JSON → Provider-Form-Transport:** Die bereits
vorhandenen `VdrTimerActionRequestParser` und
`RestfulApiVdrTimerActionRequestBuilder` werden in einem gemeinsamen
Regressionstest für manuelles CREATE/UPDATE ausgeführt. Der Test sichert
XML-artige `aux`-Metadaten, Sonderzeichen im Dateititel, korrekte
Prozentkodierung und `priority/lifetime=0`. Er verändert keine
Produktivroute und ersetzt keine fehlende Public-v1-Manuell-CREATE-Admission.


**F5.5.3 – Nicht bearbeitete Native-Flags erhalten.** Der bestehende
SuiteBridge-`NTMOD`-UPDATE überträgt die native Flag-Bitmaske aus dem
CAS-verifizierten Timer und verändert darin ausschließlich `tfActive`
und `tfVps`. Vorher wurde die Bitmaske vollständig aus diesen beiden
Werten neu aufgebaut und konnte andere Flags (Instant/Spawned/Avoid)
unbeabsichtigt löschen. Der bestehende Test `test-native-timer-modify`
prüft mehrere Kombinationen; kein zweiter Writer, keine Berechtigungsänderung.


**F5.5.2 (bestehender Web-Timer-Writer):** Der vorhandene
`VdrTimerActionRequestParser` scannt JSON-Strings nun einschließlich
escaped Quotes, Kommas, geschweifter Klammern und Unicode-Escapes korrekt.
Vorher zerlegte er den `aux`-/Titelfeldwert bereits an einem internen
Komma oder `}`; der produktive Timer-Controller bleibt unverändert.
Fokussierte Tests verwenden pluginartige `aux`-Metadaten und
`priority/lifetime=0`; die produktive Router-/Controller-/Executor-
Komposition prüft nun zusätzlich die unveränderte Übergabe an den
bestehenden Writer. Dies behebt **keine** noch fehlende
Public-v1-Writer-/GET-Parität für Aux.

**F5.5.1 (read-projection parity):** Native `eventId` und `flags` werden
aus dem bestehenden `VdrTimer`-Snapshot in Liste und Detail projiziert.
Beide Felder gehören bereits zum versionierten Binding-Fingerprint;
Public API v1 führt weder neue Berechtigungen noch einen zweiten Timer-Writer
ein. C++-Liste/Detail sowie Browser-Client-Regressionen prüfen die Felder.
Die provider-spezifische `aux`-Bearbeitung ist damit **nicht** gelöst.


Der bestehende Browser-Client stellt die bereits produktiv registrierten
Public-v1-Native-Timer-Mutationen nun **explizit und getrennt** bereit:
`fetchPublicNativeTimerModify` (UPDATE/TOGGLE) und
`fetchPublicNativeTimerDelete`. Beide verwenden den unveränderten
Referenzclient, das aktuelle Browser-CSRF, das vom Aufrufer gelieferte
starke Binding-ETag und einen eindeutigen Idempotency-Key. HTTP 202 wird
als asynchrone Operation zurückgegeben, niemals als synchrones `success`.
`fetchPublicNativeTimerOperation` liest den bestehenden dauerhaften
Operation-Status einmalig, inklusive ETag/304; kein neues Polling.
OpenAPI beschreibt den bereits bestehenden Browser-Administrator-Zugang
mit CSRF neben Device-Credentials korrekt. Keine neue Autorisierung,
kein weiterer Writer und kein neuer Timer/Recording-Dispatch.

Die Web-Formularwerte `priority=0` und `lifetime=0` bleiben beim
Öffnen des Editors erhalten; zuvor ersetzte `||` diese gültigen Werte
unbemerkt durch Defaults. Lese-/Schreib-Regressionen sichern dies ab.

**Nicht gleichwertig / weiterhin offen für F5.5/F5.6:** manueller
CREATE-Editor, extern/ungebunden verwaltete Timer, laufende Aufnahme
stoppen/löschen, `aux` (plugin-spezifische Daten außerhalb des
fingerprint-geschützten Binding-Modells), vollständiges
Browser-SSE-/Operation-Ergebnisintegration und Rechteparität für Nicht-Administratoren.
Der existierende synchron arbeitende Web-Timer-Editor bleibt deshalb
auf `/api/vdr/timers/actions/*`; keine stille Migration. Real-VDR-
und Installationsabnahme bleibt F8.

| Fähigkeit des vorhandenen Web-Editors | Public-v1-Quellstand | F5.5/F5.6-Gate |
| --- | --- | --- |
| Liste/Detail, Sortierung, Status | GET /native-timers, Snapshot; F5.4-Grundfelder sowie eventId/native flags | Aux/Untertitel-/Sortierparität noch nicht vollständig |
| Manuelles CREATE mit Kanal, Titel, Zeit, `aux` | Öffentlicher manueller One-shot-POST (source), native CLOCK/Preview/Operation, ohne `aux` | CI/Real-VDR und übrige Feld-/Aux-Parität noch offen |
| UPDATE + aktiv/inaktiv für bestehende Timer | Nur verified managed/adopted Binding, ETag, Operation | Externe/ungeprüfte Timer bleiben nicht editierbar |
| Timer löschen, bei Aufnahme ggf. Aufnahme stoppen | Native DELETE nur für gültige gebundene Timer, mit asynchronem Readback | Aufnahme-/externes-Timer-Verhalten fehlt |
| Aux anzeigen/bearbeiten, EPGSearch-/TVScraper-Metadaten | Absichtlich nicht im Public DTO/Fingerprint; native MODIFY übernimmt bestehenden VDR-`Aux()`-Wert | Sichere Anzeige und Änderung nicht gleichwertig |
| Synchrone Erfolgsmeldung und Refresh | HTTP 202 + einmaliges Operation GET vorhanden | UI-Ergebnisbestätigung über bestehende SSE-/Lifecycle-Anbindung fehlt |
| Editorrechte von Human Accounts | Native Public-Write: Browser-Administrator + CSRF oder Device mit Backend-Grant | Nicht-Admin-Parität ungeprüft |

Diese Tabelle ist ein **Quellcode-Abgleich**, kein Real-VDR-Abnahmebeleg.

## API.V1.F5.4 – Native-Timer-Felder ohne neue Writer (22.11.2026)

Die bestehenden öffentlichen GET-DTOs für Liste und Detail
erhalten `directory`, `priority`, `lifetime` und `vps`
direkt aus dem aktuellen `VdrTimer`. Diese vier Felder sind
Teil der schon verifizierten `NativeTimerObservedState`-Fakten
und damit vom Binding-Revision-/ETag-Modell abgedeckt.
OpenAPI-Detailvertrag, HTTP-Serialisierung, Daemon-Projektion
und JS-/Browser-Lese-Regressionen sind angepasst.

Die alte Roadmap-Aussage unter F5.3 beschreibt den **damaligen**
Feldstand. `aux` bleibt weiterhin bewusst aus Public v1
ausgenommen: Es ist provider-/plugin-spezifisch und nicht Teil
des autoritativen nativen Binding-Fingerprints. Der vollständige
Browser-Editor bleibt unverändert. Offene Folgearbeit:
explizit kontrollierte Abbildung von `aux` und semantische
Parität des CREATE sowie der Revision-/Operation-basierten
MODIFY/DELETE-Workflows; erst dann UI-Migration.
Die gemeinsame Live-/Hardware-Abnahme bleibt F8.


## API.V1.F5.3 – Browser-Client und Native-Timer-Parität (22.11.2026)

Der Browser-Client kann die bereits implementierten Public-v1-
Native-Timer-Liste und das ETag-gebundene Detail explizit über
`fetchPublicNativeTimerPage` und `fetchPublicNativeTimerDetail`
lesen. Die vorhandene `fetchClientTimers`-Liste und die drei
Legacy-CRUD-Methoden werden nicht unbemerkt ersetzt.
Der öffentliche `PublicNativeTimerItem` liefert ID, Kanal,
Titel, Tag/Wochentage, Start/Ende und Status, aber nicht
Verzeichnis, Aux, VPS, Priorität und Lebensdauer des
Browser-Editors. Ein Public-v1-CREATE für denselben manuellen
Editor und ein direkt äquivalentes synchrones UPDATE/DELETE
sind nicht belegt; vorhandene Mutationen arbeiten stattdessen
mit Binding, ETag, Idempotenz und asynchronem Operationsreadback.
Der bestehende Timer-Live-Test prüft die separaten API-v1-Reads
mit Browser-Cookie, ETag/304 und ohne Legacy-503-Fallback.
**Noch offen:** Vollständiger äquivalenter API-v1-Bearbeitungsvertrag,
anschließende Web-Timer-Migration und gemeinsame F8-Abnahme.
Keine neue Schreibaktion, Berechtigung oder Timer-Änderung.


## API.V1.F7 – Playback/Resume/Device (22.11.2026)

**F7.1 Public-v1-Referenzclient (Quellkandidat):** Optionale
`nativeMediaAccess`-/`audioTrackId`-Felder bei Device
Recording Session CREATE und eine vorhandene geschützte
`/tracks`-GET-Projektion im Reference-JS-Client abgebildet.
Der Server besitzt diese Funktionen bereits; das ist keine neue
MediaSession-Implementierung und keine neue Berechtigung.
Die Default-Session bleibt ohne native Bearer-Projektion.
Quelle/automatische Tests getrennt von realem TV-Playback bewerten.

**F7.2 Public-v1-Referenzclient (Quellkandidat):**
`getRecordingPlaybackCapabilities` exponiert den existierenden
Device-authentifizierten Profilstatus-GET, ohne die Device-ID
aus Clientdaten zu übernehmen. Keine Playback- oder Probe-Aktion;
CI/Source bleibt getrennt von echter Decoder-Kompatibilität.

**F7.3 kombinierter Contract-Test (Quellkandidat):** Ein einzelner
Device-HTTP-Mock führt Profil-GET, Progress-Read, explizites
Resume-Session-CREATE, Tracks-GET, gemessenen Progress-CAS,
409-Konflikt ohne Redispatch, Continue-Watching-GET und STOP
über die existierenden Public-v1-Referenzmethoden aus.
Der Test wird in das bereits vorhandene
`test-public-v1-recording-progress-client`-Ziel eingebunden;
keine neue Runtime-Sperre und keine reale Wiedergabe.

**F7 offen:** tatsächlicher Device-Playback-Fortschritt, Resume,
Continue Watching und Browser-/Account-Abgleich, TV-Client-Verhalten
sowie echte Medienwiedergabe werden erst bei F8 gemeinsam auf
dem yaVDR und den verfügbaren Geräten abgenommen. Keine bereits
akzeptierten Recording-/Timer-Schreibtests wiederholen.

## API.V1.F6 – Marks/Cut in Public v1 integrieren (22.11.2026)

**Korrektur:** Der vorherige pauschale Ausschluss von Marks/Cut
aus Public API v1 war nicht vom Betreiber genehmigt und ist
hiermit aufgehoben. [F6-Vertrag](../development/api-v1-f6-recording-marks-cut-scope.md).

**F6.1 Berechtigungsmodell (Quellcode committed):**
Ein backend-gebundenes `recordings.edit` gewährt
`recordings.view`, `recordings.rename`, `recordings.move`,
`recordings.delete`, `recordings.marks.modify` und
`recordings.cut`; alte Einzelrechte bleiben gültig.
Das Web-Kontoadmin-Picker zeigt nur noch die
zusammengefasste Bearbeitungsoption, lässt bestehende
Einzelrechte aber sichtbar und widerrufbar.
Keine neue Rechteprüfung pro Schnitt; die bestehende
Native-Operation-/CSRF-/Revision-/Provider-Sicherheit
bleibt bestehen. Kein implizites Playback-/Timer-/Add-on-Recht.
Bisher nur isolierter UI-Test PASS; C++-Build/CI und
reale Installation ausstehend.

**F6.2 Quellcode committed:** Vier öffentliche
`/api/v1/recordings/{recordingId}/{marks|cut}` GET-/POST-
Operationen nutzen unverändert den nativen SuiteBridge-Pfad.
Strict `rec_`-Identity (über denselben persistierten Resolver
wie bestehende Public Recording-Aktionen), `backendId`-Scope,
POST-Body-Gleichheit, CSRF und existierende native Schutzprüfungen
liegen in Code, OpenAPI und Referenzclient vor.
JS-HTTP-Mock und Public-v1-Vertragsrunner PASS,
isolierter C++-Header-Check PASS; expliziter
Device-`recordings.edit`-Grant ohne Auto-Privilege;
C++-Build, Native-/Security-Integrationstests und
Web-vs-v1-/yaVDR-Endabnahme bleiben offen.
F6 ist bis zu dieser Abnahme **nicht abgeschlossen**.
F5 Timer/Suchtimer bleibt für MLD-Testfeedback zurückgestellt;
F7 und F8 bleiben eigenständige Folgeslices.

## API.V1.F5.2 – Native Timer UPDATE/TOGGLE/DELETE Client (22.11.2026)

Quellseitig sind die **bereits vorhandenen** Public-v1-Routen
`POST /api/v1/native-timers/{timerId}/modifications` und
`DELETE /api/v1/native-timers/{timerId}` im Reference-JS-Client
als explizite, einmalige Aktionen abgebildet. Der Aufrufer
muss ETag und Idempotenzschlüssel selbst liefern; Browser-CSRF
bleibt caller-owned. Der Quell-Mock testet HTTP 202 und 409,
Operation-Rückgabe sowie ausbleibende Auto-Wiederholung.
Kein realer Timer wurde erstellt, geändert oder gelöscht.
Die Web-Timer-Oberfläche ist wegen anderer Semantik weiterhin
nicht blind auf TimerAssignment/Intent umgestellt.

## API.V1.F5.1 – Native Timer Reads im Reference-JS-Client (22.11.2026)

Nach den F6-/F7-Quellkandidaten ist als enger, lesender
F5-Abgleich `GET /api/v1/native-timers` und
`GET /api/v1/native-timers/{timerId}` mit Offset/Limit,
backendgebundener Identität und optionalem
`If-None-Match` ergänzt. Ein Mock deckt GET/304 ab.
Das **ändert weder den Timer im VDR noch die bestehenden
Web-Timeraktionen**. Native Timer, TimerAssignments und
TimerIntents werden ausdrücklich nicht gleichgesetzt.
F5-Mutations- und MLD-Interop-Abgleich bleibt zurückgestellt;
realer gemeinsamer Test erfolgt erst F8.

## API.V1.F5 – Timer/Suchtimer bewusst zurückgestellt (21.11.2026)

**Betreiberentscheidung:** F5 wird nicht als weiterer sofortiger Timer-/Suchtimer-
Implementierungsslice gestartet. Stattdessen zuerst F6 (Marks/Cut,
Scopeentscheidung) und F7 (Playback/Device/Resume) bearbeiten.
Die bereits weitgehend entwickelte Timer-/SearchTimer-Domäne bleibt stabil;
F5 später als gezielter Delta-/Interop-Abgleich aufgreifen, besonders mit
Rückmeldungen der MLD-Entwickler. Die Entwickler haben hier noch keine
neue Testzusage oder Ergebnisse abgegeben. F8 bleibt die **eine**
gemeinsame API-v1-Release- und Hardware-Endabnahme; F5 ist
**zurückgestellt, nicht gestrichen**.

**Quell-/Real-VDR-Nachweise:** Die Suchtimer-Browser-Verwaltung verwendet
bereits `POST /api/v1/search-timers`, GET-Liste/Detail/Version und
`/api/v1/search-timers/{id}/mutations`; am 17.11.2026 waren
inaktives CREATE, LIST, Suchbegriff-UPDATE, ACTIVATE, DEACTIVATE, DELETE
auf dem echten yaVDR bestätigt. Der Browser-EPG-TimerIntent nutzt
`POST /api/v1/epg/timer-intents` und hatte einen realen
CREATE-Readback. Die allgemeinen Browser-Timerlisten/-Aktionen
verwenden dagegen weiterhin `/api/vdr/timers/live` und
`/api/vdr/timers/actions/{create,update,delete}`;
es darf daher **keine vollständige Umstellung** der normalen
Timer-Verwaltung auf Public v1 behauptet werden. Bestehende
`/api/vdr/searchtimers`-Hilfswrapper belegen ebenfalls nicht,
dass die aktiv genutzte Suchtimer-Verwaltung Legacy verwendet.

**Spätere MLD-/Interop-Prüfung:** Die MLD-Nutzer sollten mit ihrer
wirklichen Installation vorrangig Browser-äquivalente
SearchTimer-LIST/DETAIL/VERSION, inaktives CREATE,
UPDATE/ACTIVATE/DEACTIVATE/DELETE, Operation-Readback,
Fehlersemantik, IDs, Backend-Scopes und Client-Credentials testen.
Unbelegte Fälle (z. B. aktives CREATE, vollständiges
Feld-UPDATE oder device-spezifische Grants) separat kennzeichnen;
keine bereits bestätigten realen yaVDR-Schreibtests wiederholen.
MLD-Tests sind wertvoll für Interoperabilität, ersetzen jedoch nicht
die am Schluss vorgesehene gemeinsame Release-Abnahme.
Einzelheiten und historische Testergebnisse bleiben in der
[einzigen Hardware-Abnahmematrix](../development/public-v1-final-hardware-acceptance.md).


## API.V1.F4 – Recording, Metadaten, Artwork (21.11.2026)

**Reference-JS-Leseumfang umgesetzt** auf
`work/api-v1-finalisierung-f2-f8`:
`getRecordingDetail`, `getRecordingFolders`,
`getRecordingGenres`, `getGenreRecordings`, ergänzend
zum bestehenden Browse, Search, Artwork und Metadata-Resolve.
[F4-Paritätsmatrix](../development/api-v1-f4-recording-metadata-artwork-parity.md)
und [gezielter Test](../../clients/reference-js/tests/test_public_v1_f4_recording_read_client.js).
Ordner-`fld1_`/Offset, flache Recording-`rec_`/Cursor und
Genre-Offset sind getrennte Verträge; browserprivates Home,
Metadatentitel, Zeitbereichs-Genre, Trailer und Cache
bleiben mangels nachgewiesener Gleichwertigkeit unangetastet.
Nur isolierte Source-/HTTP-Mockprüfung bestanden; reale
Web-vs-Public-v1-Parität und Artwork-404-Ursachenabnahme
**nicht** beansprucht. Kein Backend-Writer, keine
Produktionsaufnahme, keine Änderung auf `main`.
F5–F8 bleiben offen.


## API.V1.F3 – Discovery, Channel, EPG und Suche (21.11.2026)

**Referenzclient-Quellpfad umgesetzt:** öffentliche
[Paritätsmatrix](../development/api-v1-f3-discovery-epg-search-parity.md)
mit Web-gegen-v1-Grenzen sowie
[Node-Transporttest](../../clients/reference-js/tests/test_public_v1_f3_epg_search_client.js).
Neue `getAdjacentChannel`, `getEpgWindow`, `getEpgNowNext`,
`searchEpg`, `searchRecordings` auf dem freigegebenen
Finalisierungsbranch; vorhandene `getBackends`/`getChannels` bleiben.
Die Web-Routen `/api/backends/default`, Backend-Snapshot, Channel-Move,
Cache-EPG und globale Suche sind **fachlich nicht 1:1 identisch** und
werden ohne nachgewiesene Parität **nicht** umgestellt.
**F3-Browser-Migration offen**, keine F3-Live- oder Hardware-Abnahme.
F4–F8 und API-v1-Release separat offen.


## API.V1.F2 – OpenAPI/Reference-JS-Authentifizierung (21.11.2026)

**F2-Quellvertrag auf `work/api-v1-finalisierung-f2-f8`:**
[Security-Paritätsbericht](../development/api-v1-f2-security-parity.md),
[lesender Reporter](../../tools/report_public_v1_f2_security.js),
[Reference-JS-Test](../../clients/reference-js/tests/test_public_v1_f2_auth_transport.js).
Die partielle OpenAPI hat 75 Methoden mit expliziten Auth-Transportprofilen;
Client-Credentials bleiben caller-owned. Keine Änderung an Runtime,
Grants, API-Routen oder akzeptierten Hardware-Tests.
F3–F8 und ein gemeinsamer API-v1-Release bleiben offen.


## API.V1.F1 – Source-Inventur und Parität (21.11.2026)

**F1 abgeschlossen (Quellinventur, keine API-v1-Releasefreigabe):**
[maschinelle F1-Paritätsklassifikation](../development/api-v1-f1-parity-matrix.json),
[Bericht und Evidenzgrenzen](../development/api-v1-f1-parity-report.md),
[lesender Report](../../tools/report_public_v1_f1_parity.js).
Ausgangsstand `d306c38b88b0d997add7ee03120239304e9396aa`: 60 OpenAPI-Pfadvorlagen/75 Methoden-Paare;
72 Browser-Client-Operationen aus dem historischen Phase-69.F-Quellumfang.
Unterschiede zwischen Public-v1-Domänen, browserprivaten Hilfen und
nicht äquivalenten Legacy-Routen sind explizit klassifiziert. Das ist
**kein** vollständiger Runtime-/Security-/Schema- oder TV-Client-Audit.

**Folge:** F2 = OpenAPI/JS/Security-Vertragsparität; F3 = Backends/Channels/EPG;
F4 = Recordings/Metadaten/Artwork; F5 = Timer/Suchtimer; F6 =
Marks/Cut-Scopeentscheidung; F7 = Playback/Resume-Device-End-to-End;
F8 = gemeinsamer Release-/Installationsabschluss. Diese Slices sind
**noch nicht begonnen**. Keine neuen Runtime-Gates, keine
Legacy-Alias-Entfernung und keine erneuten anerkannten VDR-Schreibtests.


## Samsung S3.3 / TV-übergreifender Public-v1-Nachweis (25.10.2026)

Am echten Samsung Tizen 5.5 sind Public-v1-Discovery (31 Capabilities), Pairing/Device-Authentifizierung, die leere Backendliste **ohne** `channels.view`, der neu und ausdrücklich erteilte `channels.view@default`-Grant sowie **20 echte Sender** aus dem anschließend autorisierten `GET /api/v1/channels` nachgewiesen. Der technische Teststand ist der S3.3-Client; Live-Playback, EPG und Recording-Wiedergabe wurden dadurch **nicht** abgenommen. Das erneute VS-Code-Testinstallieren verlor das Credential auf dem TV, nicht die alte Server-Device-Identität; zwei Samsung-Devices mit gleichem Namen standen im Admin-Inventar. PR #539 hat einen 10-Sekunden-Read-Polling-Mechanismus, dessen reale Zeitgarantie nicht separat gemessen wurde.

Die Senderliste sortiert derzeit laut stabilem Vertrag `backendId,channelId`; benötigt wird die echte VDR-`channels.conf`-Reihenfolge nach `channelNumber` **vor** der seitenweisen Begrenzung. Das ist eine noch **nicht** implementierte, kompatibel zu entwerfende Public-v1-Erweiterung einschließlich neuer Cursor-/Security-/Referenzclient-/OpenAPI-/Samsung-Tests; 20er-Seiten nachträglich sortieren genügt nicht.

Gemeinsame Route-/Grant-/Contract-Evidenz zwischen Samsung und VIDAA **nicht doppelt prüfen**; AVPlay/Tizen-KeyManager/Update und MSE/VIDAA-Secure-Storage/Decoder getrennt hardwarevalidieren. Historische reale Timer-/Recording-/SearchTimer-Provider-Abnahmen bleiben bestehen. Offene Hardware- und Release-Gates gehören ausschließlich in die [zentrale kumulative API-v1-Matrix](../development/public-v1-final-hardware-acceptance.md#eine-zentrale-ergebnis-matrix--kumulativer-stand-24102026-keine-endfreigabe); dieser Roadmap-Hinweis ist **keine zweite Abnahmeliste**. Hisense-Zugriff war zuvor gesperrt, das blockiert den jetzt bestätigten Samsung-S3.3-Lesetest nicht. Finaler API-v1-Release weiterhin **nicht freigegeben**.

## Coverage-Closeout nach PR #536/#537 (24.10.2026; noch keine API-v1-Releasefreigabe)

**Source-Abschluss:** R1/R2/R3/ADR-0068/E1/E2/M1/M2/S1/P1 und Unified Acceptance Runner sind integriert; Operation-ID-Legacy-Acceptance-Runner [#537](https://github.com/hotzenplotz5/vdr-suite/pull/537) sowie die bereits bestandene Hardware-Evidenz berücksichtigende zentrale Matrix [#536](https://github.com/hotzenplotz5/vdr-suite/pull/536) sind gemergt. Stand der Basis-`main`: `56c5eb021a37ee8ddaab2dc00306a2545e1d56e2`. Das ist ein Source-/Dokumentationscheckpoint, **kein** durchgängig installiertes oder hardwarefreigegebenes API-v1-Release.

**Coverage bereits durch REAL-VDR nachgewiesen:** Native Timer CREATE/UPDATE/TOGGLE OFF/ON/DELETE vollständig am 21.10. (VDR 2.8.3); EPG-TimerIntent/native CREATE am 19.10.; Phase-69.C ein native-Timer-CREATE mit Konflikt/Revisions-/Restart-/Replay-Prüfung auf VDR 2.7.9; Recording RENAME/MOVE/DELETE samt Readback am 21.10.; direkte SearchTimer-RESTfulAPI-Provider-CRUD-Probe inklusive Readback; alte Discovery-/Backend-/EPG-/Recording-/Artwork-/Search-/Genre-/Security-/ETag-/Operation-GETs, Human-/Device-Lifecycle 12 PASS, Playback-Account 11 PASS. **Nicht erneut abnehmen**, solange der betreffende Produktpfad unverändert ist. Direkter SearchTimer-Provider-PASS ist nicht gleich Public-v1-S1-CAS-PASS.

**Coverage offen (nur tatsächlich andere Pfade):** gemeinsame Source-/Build-/SuiteBridge-/patched-epgsearch-/Agent-/Frontend-/JS-/Package-Provenienz, ABI/Release-Installation und `RUNTIME_DEPLOYMENT_MATCH=YES`; Public-v1 SearchTimer S1-UPDATE/ACTIVATE/DEACTIVATE/DELETE native CAS-Ende-zu-Ende und Entscheidung über die nicht native-atomare SearchTimer-CREATE-Garantie; bisher nicht belegter eigenständiger Public-v1-Marks/Cut-Vertrag (gegebenenfalls ausdrücklich vom Scope ausnehmen); partielles OpenAPI-/SDK-Inventar statt vollständiger Parität; nur wirklich neue Crash-/Recovery-/Rollback-/Boot-Pfade sowie P1 Browser↔Device-/Resume-/Media-E2E. Vier historische `outcome_unknown` bleiben isoliert, insbesondere TOGGLE ohne typisierte No-Effect-Evidenz; kein Redispatch/DB-Fix. **Hisense-TV-Zugriff fehlt: `BLOCKED: TV_ACCESS_UNAVAILABLE`**, bis der Betreiber ihn ausdrücklich wieder freigibt.

Die **einzige verbindliche route-/fähigkeitsspezifische Test-Gegenüberstellung** befindet sich in [Public-v1 Real-Hardware Acceptance](../development/public-v1-final-hardware-acceptance.md#eine-zentrale-ergebnis-matrix--kumulativer-stand-24102026-keine-endfreigabe); [Dokumentations-Closeout](../development/public-api-v1-documentation-closeout-20261024.md) fasst CI, Release-Gates und die jeweiligen Originalquellen zusammen. **Kein neuer Slice, keine Neuauflage bereits bestandener Hardware-Prüfungen, Phase 70 NOT STARTED.**


> **P1 merged-source checkpoint (23.10.2026):** [PR #524](https://github.com/hotzenplotz5/vdr-suite/pull/524) was merged at `052350714f5b5904a969158925cb05d8f39aed78`. Device-actor Recording progress GET/POST, bounded per-entry Continue Watching GET, revision CAS/reset, administrator Browser+CSRF+CAS Device↔Human Account assignment, current Device/Human grant intersection, frontend CAS opt-in, recording MOVE migration and JS/OpenAPI contracts are integrated **in source**. Real Browser→Device/VIDAA playback and final installed yaVDR acceptance remain open; unversioned legacy clients are not covered by race-free semantics. Phase 70 is NOT STARTED. See `api/device-recording-playback.md`.

> Source audit: 2026-10-18, backend working branch `work/public-v1-epg-timer-intent-admission-20261017`, baseline `987820cf1229a728279a09c9d20a823c442fe386`. **Planning inventory, not a hardware or release acceptance.** For changing runtime, packaging and merge status, [CURRENT](../CURRENT.md) is authoritative; this roadmap records API coverage and work to be done.

## Source sequence completed; integration closeout next (23.10.2026)

R1 → R2 → R3 → ADR-0068 router (#517) → E1 (#519) → E2 → M1 → M2 → S1 → P1 (#524) has reached merged source. The single Public-v1 Unified Acceptance Runner [PR #526](https://github.com/hotzenplotz5/vdr-suite/pull/526) merged as `096a04ad0e6a4eb2555292929d1373df549780bc`. Next work is **Public API v1 Integrationsabschluss**, verifying one productive route/security/domain/Agent/SuiteBridge/JS/OpenAPI chain and the single [real-VDR acceptance matrix](../development/public-v1-final-hardware-acceptance.md). Historical estimates and early slice-only negative findings below are audit history, not the current source status. Inactive SearchTimer CREATE remains a RESTfulAPI one-shot without native epgsearch-atomic CREATE CAS; provider-generation and readback checks reduce risk but cannot make it atomic. Full real-hardware acceptance, Browser↔Device/VIDAA and unresolved historical unknown operations remain open. No new numbered phase: **Phase 70 NOT STARTED**.

## Decision: Recording R1–R3 first, router modularization checkpoint next (2026-10-21)

This post-69 Public-v1 workstream is subject to [ADR-0068](../adr/ADR-0068-public-api-router-modularization-checkpoint.md) and the [Strict Roadmap](roadmap.md). The **non-negotiable sequence** is:

```text
R1 rec_ identity/Validate/Dry-run
 → R2 RENAME + DELETE: strong revisions, verified readback and lifecycle
 → R3 MOVE: logical public folder destination, readback and identity rebind
 → Refactor checkpoint: ApiRouter + PublicApiRuntime only (behavior-preserving)
 → E1 EPG window / E2 TimerIntent / M1 metadata / M2 artwork
 → S1 SearchTimer MODIFY/DELETE / P1 Resume/device playback
```

Until R3 is closed, **do not start a general router refactor**. The checkpoint is not a feature phase and must preserve *every* URL, HTTP method, JSON/status/header contract, security/CSRF/grant rule and domain authority. Desired extraction ownership: `PublicDiscoveryRoutes`, `PublicBackendRoutes`, `PublicChannelRoutes`, `PublicRecordingRoutes`, `PublicEpgRoutes`, `PublicTimerRoutes`, `PublicSearchTimerRoutes`, `PublicAccountRoutes`, `PublicDeviceRoutes` and `PublicMediaRoutes`; these are logical destinations, not an order to create duplicate runtime modules. Golden route and security contract tests are mandatory for each extraction. R1–R3 runtime work remains on current `main`; `docs/CURRENT.md` owns volatile progress.


**ADR-0068 completion (2026-10-22):** [PR #517](https://github.com/hotzenplotz5/vdr-suite/pull/517) merged at [`6c05493ad`](https://github.com/hotzenplotz5/vdr-suite/commit/6c05493ad53c82e19fef4a2bc70e09bc1603e0c8); four source CI workflows passed at both the final PR head and merge head. The earlier “Until R3” rule above describes historical sequencing, not an open block. The next E1 slice is full *available* cache-horizon retrieval through deterministic, bounded pagination of the **existing** EPG cache, preserving 12-hour consumers, provenance and backend-scoped authorization. OpenAPI remains a partial audited inventory. Source CI is not new productive/hardware acceptance; Phase 70 is not started. See [ADR closeout](../CURRENT.md#adr-0068-closeout--merged-and-source-ci-accepted-2026-10-22).

## Consolidated Public-v1 + VIDAA Timer status (updated E2 2026-10-22)

- **Backend source:** [PR #500](https://github.com/hotzenplotz5/vdr-suite/pull/500) merged into `main` on 2026-10-21 at `ba083044ad661cbd8d979b5dc66b9eb3c3857f98`. **Client source branch:** `work/vidaa-epg-timer-operation-readback-20261017` remains separately gated; do not infer Hisense acceptance from the backend merge.
- **Source implementation:** `registerEpgTimerIntentSubmit` is now present in `core/daemon/src/DaemonRuntimeInitialization.cpp`. The guarded Public-v1 route obtains server-owned EPG data and a strong revision, verified Agent/provider and backend-generation fences, VDR-local native CLOCK and a conservative `NTPREVIEW CHECK 1` attestation before transactional admission. Replay uses the committed durable Operation. There is no private-route, guessed timer allocation or client-side alternative scheduler.
- **Hosted evidence:** On backend product commit `73647ee9` the [normal source CI](https://github.com/hotzenplotz5/vdr-suite/actions/runs/39163423516), [R2 Public-v1 tests](https://github.com/hotzenplotz5/vdr-suite/actions/runs/39163420874) and [experimental package/migration suite](https://github.com/hotzenplotz5/vdr-suite/actions/runs/39163423635) passed. A subsequent docs-only update does not claim new native hardware evidence.
- **VIDAA source:** the existing EPG day/programme detail now supports explicit remote-controlled recording confirmation, exactly one `POST /api/v1/epg/timer-intents` and user-triggered Operation GET. The VIDAA code/test candidate passed [focused app CI](https://github.com/hotzenplotz5/vdr-suite-vidaa/actions/runs/39164101481). No app installation or hardware acceptance is inferred.
- **Real yaVDR EPG TimerIntent CREATE accepted (2026-10-19, exact one-shot case):** The installed daemon reported `git-f7e341ad6b97`; real VDR 2.8.3 and SuiteBridge 0.14.1 created **one** native timer from an authenticated, explicitly authorized paired Device through `POST /api/v1/epg/timer-intents`. EPG `Tagesschau` / `C-1-1051-10301` / event `13520`, 2026-10-20 20:00–20:15 local: HTTP `202`, durable Operation `op_d9589fb8b43b7d91ac4309423a2fc372` `succeeded`, VDR timer count 0 → 1 and `VDR_READBACK=PASS`. A fresh Backend Agent lease/facts/epoch, native local CLOCK and `NTPREVIEW CHECK 1` `isolated_clear` were necessary. Initial 503 was due to a stopped Agent with stale evidence, not missing productive submit wiring. The temporary test Device was revoked; the timer was retained. The Agent remains **disabled for autostart**. Recording outcome, restart recovery, ambiguous outcomes, conflicts, recurrence, encryption, multi-backend and Hisense TV remain unaccepted. This real-daemon acceptance must not be generalized to the later merged `main` source or an untested Hisense installation. See [hardware acceptance contract](../../api/epg-timer-intents.md) and [Current State](../CURRENT.md).
- **E2 source closeout (2026-10-22):** Source implementation and existing regressions cover the bounded native one-shot path; E2 needs no new scheduler or repeat live Timer CREATE. HTTP SecurityHttpGate also permits a backend-scoped administrator Browser Session with CSRF, covered by a focused source regression; the API contract/OpenAPI previously documented only Device access and is corrected in the E2 documentation-only branch. Browser-admin hardware, Agent boot reliability, actual recorded programme and ambiguous-outcome recovery remain unaccepted; see [E2 source contract](../../api/epg-timer-intents.md).
- **VIDAA source candidate:** The existing client branch preserves a last accepted Operation for explicit read-only recovery across EPG selection changes without repeating POST. [Exact-head CI #1412](https://github.com/hotzenplotz5/vdr-suite-vidaa/actions/runs/39277372021) passed at `b6720d3ab67f86ffc055898c7ca24f568bfb1bc9`. No real Hisense installation or functional TV acceptance has occurred.
- **Next delivery order:** Review the already-enrolled Agent unit/config/identity and enable boot startup only after host checks; later verify unchanged identity plus fresh lease/provider evidence after a controlled reboot. Independently verify the retained timer's actual recording result after its scheduled airing. Finish independent VIDAA TV focus/permission/Operation acceptance and perform release/install checks before an authorized client deployment. Historical Slice-1/2 rows and source-only negative statements below are retained as *earlier checkpoints*, not the current hardware result.

## Historical Slice-2 runtime integration boundary – 2026-10-18 (superseded)

The source-level HTTP retry gap is closed by `4ea60784c31172a720add05c95f5397770cb33bf` and the read-only daemon repository wiring in `72057e6ee179c3e2c33704748eefd257651a790a`. After `SecurityHttpGate` has verified the Device's exact backend-scoped `timers.create` grant, a previously committed actor/backend/key/EPG-revision match can return the **original durable Operation** without requiring that the broadcast still exist. A changed logical event with the same idempotency key is a 409 conflict. `outcome_unknown` remains unresolved. Focused HTTP regression and hosted daemon build run in [GitHub Actions 39114714817](https://github.com/hotzenplotz5/vdr-suite/actions/runs/39114714817); do not infer the final result without checking the run.

**The runtime STILL has no `registerEpgTimerIntentSubmit` call.** A new EPG CREATE remains `503`, and only existing durable replay data (if any) can be served once the productive route is enabled. The missing authority is concrete: current `BackendAgentRepository`/provider ownership does not by itself certify timer readback, proposed-timer collision freedom or server-owned future local offsets. `VdrService::getTimerConflictReport()` accesses `/searchtimers/conflicts.json` and describes **existing timers**, not a hypothetical proposed Timer. Do not derive `TimerAssignmentPlanningConflictState::confirmedClear` from an empty report. Local read-only yaVDR capability/protocol inspection is the next necessary gate before choosing and implementing a real candidate-conflict proof. No host or TV installed change has been made.

### Native capability and VDR-local clock findings (2026-10-18)

Real yaVDR read-only observations: VDR **2.8.3**, epgsearch **2.4.6**, RESTfulAPI HTTP conflict endpoint **200**, `PLUG epgsearch LSCC` returns **901 no conflicts found**, native SuiteBridge **0.14.1** responds to `PLUG suitebridge NTCREATE CAP 1` with `vdr-suite-ntcreate-cap/1 ... timer-create enabled suitebridge ... 1 1 enabled`. The general `CAPS 1` discovery's `mutations: disabled` is a distinct general module capability and does not negate this operation-specific native timer CREATE capability. **Neither result proves conflict freedom for a proposed Timer.** The local checkout HEAD `c9f9a1160` differs from this working branch; no live daemon/plugin was installed by these changes.

Source work in `5ddc9d53ffb61fc9daac393254ba87e26f837cf9` adds a **read-only** `PLUG suitebridge NTCREATE CLOCK 1 <unix-start> <unix-stop>` command to the native plugin handler without changing `EXEC`. It returns exact VDR-process-local calendar/HHMM and UTC offsets for both requested times, plus SuiteBridge provider epoch/revisions. Backend Agent commit `ad4d2cd4f2e29c228244cceb6d5c0bc4c25b28af` accepts only a typed response for the exact request, local zone projection and selected provider fence. This new CLOCK command is **not present in the already installed 0.14.1 plugin** until an explicitly approved new plugin build/install. The command is not advertised in public SVDRP HELP because existing architecture security policy forbids advertising native CREATE there. The derived domain provider fence is bounded by SHA-256 in `7b38f93338db8df4c9d1333c17b3b70201114d94`, retaining the 160-byte planner limit.

The source and Agent parsing still require **a real server/Agent runtime wiring and a native proposed-timer conflict preview**, neither of which is supplied by epgsearch `LSCC`. Do not call `confirmedClear`, register the productive submit, activate VIDAA recording actions, or create a native Timer based solely on successful `CAP`/`CLOCK`. The new native plugin code has standalone host CI but not a completed yaVDR/VDR-header/plugin install acceptance. No new CREATE is available on the running daemon.

## Reading the states

- **Public-v1 implemented** means a route exists in source; it does **not** mean the operation is installed, granted or verified against a real VDR.
- **CI** is reported for an exact commit only; **installed** means a separately checked yaVDR daemon; **Hisense** means actual TV functional acceptance. Never conflate them.
- Device clients authenticate using paired Device credentials and explicit backend grants. Browser/administrator APIs have different CSRF and ownership rules.
- Public-v1 is an independent, versioned and secured contract, **not** an alias for `/api/vdr/...`. Native Timer, TimerIntent, TimerAssignment, NativeTimerBinding, SearchTimer and durable Operation are different resources.
- Routes listed below are verified from `api/rest/src/PublicApiRuntime.cpp`, `api/rest/src/ApiRouter.cpp` and the [OpenAPI subset](../../api/openapi.json). Paths described as **proposed** are *not* implemented.
- The machine-readable OpenAPI snapshot has **55 method operations on 43 templates** at the audit baseline. The historical **41/30** in `api/README.md` was stale; **41 audited contracts** may still be a narrower gate in `tools/check_public_v1_openapi.py`, not the file's actual operation count.

## Historical 2026-10-18 coverage and migration matrix (superseded as current status)

**Historical planning inventory only:** the following old P0/P1/P2 gap and slice estimates are retained for traceability; statements such as “Native MODIFY open”, “Recording R2/R3 mutations open” or “SearchTimer UPDATE/DELETE still legacy” have been superseded by merged source and accepted evidence above. Do **not** use these estimates as outstanding tasks or override the single central acceptance matrix.

| Domain | Existing Public-v1 contracts (source) | Private/legacy parity and reusable domain owners | Real gap / security boundary | Remaining slices (estimate) |
| --- | --- | --- | --- | --- |
| Native Timer | `GET /api/v1/native-timers`; `GET/POST /api/v1/timer-assignments/{timerAssignmentId}` (POST CREATE **existing** Suite assignment); `GET /api/v1/timer-assignments`; `GET /api/v1/operations/{operationId}`; `GET /api/v1/epg/event` source handler (outside baseline OpenAPI). | `/api/vdr/timers/actions/create`, `/update`, `/delete` go via `ApiRouter`, `VdrTimerActionController`, `VdrTimerActionExecutionService`, adapter registry. `EpgTimerSelectionGuard`, `EpgTimerIntentDraft`, `NativeTimerCreateOperationPreparationService`, Agent/SuiteBridge, durable Operation/readback/reconciliation already exist. | EPG → managed intent/assignment/operation CREATE; fenced DELETE of bound **and unbound** existing VDR timers (no list-index deletion); MODIFY/toggle; freshness, strong ETag, exact `timers.create/delete/modify`, Device grant, backend write policy, Idempotency-Key, generation, readback, outcome_unknown. `202` is not success. | **5–6** (current timer slices 1–5, optional MODIFY/toggle Slice 6; unbound DELETE may require separate design) |
| Recording management | `GET /api/v1/recordings`, genre/read, playback session and its stop/track/subtitle operations. | Private `/api/recordings/actions/...` and `/api/vdr/recordings/actions/...`; Recording action execution/preview, native marks and cut domain (ADR-0059). | Public DELETE, rename, move, marks edit, cut jobs with exact recording ownership/identity, modification grants, ETags, idempotent durable operations, readback and separate cancellation policy; no private credential fallback. | **4–5** |
| Recording detail | Public recordings, recording searches `GET /api/v1/search/recordings`, recording genres, `GET /api/v1/recording-playback-sessions/{sessionId}`, trickplay/tracks; no complete public editing/resume model. | Existing Recording detail, artwork, metadata, series hierarchy, playback owner and Continue Watching/Resume domain. | Stable metadata/artwork/series projections, progress and durable resume state, authorization, conditional revisions; distinguish read projections from actor-owned writes; client presentation still separate. | **2–3** |
| SearchTimer | `GET/POST /api/v1/search-timers`, `GET /api/v1/search-timers/{searchTimerId}/preview`, `GET /api/v1/search-timers/draft-preview` (some source routes outside baseline OpenAPI). | Legacy `/api/vdr/searchtimers/...`/older `/api/searchtimers/...` and SearchTimer domain/epgsearch bridge. | Public MODIFY, DELETE, full list/detail/manage with backend-qualified IDs, `searchtimers.modify/delete`, versioned revisions, idempotency, duplicate/blacklist semantics. **Not a native one-shot Timer.** | **2–3** |
| Home and EPG | `GET /api/v1/epg/now-next`, `/epg/window`, `/epg/event`, `/search/epg`, EPG genres and Channel collection; recording collection for newer recordings. | Existing Web Home/EPG detail and event cache, current frontend timeline/selection projection. | Stable cross-client Home/new-recordings projection and event-to-Timer intent write; Server-owned descriptions/order/pagination/parity; `epg.view` or explicitly documented live permission, strong event ETag. VIDAA right-hand detail and remote focus are **client**, not backend, gaps. | **2–3** (count EPG write only in Native Timer row) |
| Teletext / HbbTV / OSD | No independently verified generic Public-v1 control contract in audited OpenAPI subset. | Current legacy HbbTV session/media, Teletext and OSD owner/controllers (ADRs 0054, 0062); these are established product owners, not public protocols. | Device-safe versioned sessions/rights, lifecycle, bounded input/control, leases/ownership, media transport and failure semantics; `osd.view/control`, HbbTV-specific permissions; separate feature feasibility for TV/desktop/Kodi. | **3–5** |
| Channels and Backends | `GET /api/v1/backends`, `GET /api/v1/channels`, `GET /api/v1/capabilities`; current source also has versioned Device live-playback sessions and native timers. | Private `/api/vdr/channels/move` and `/api/vdr/channels/actions/move`, BackendRegistry/AccessPolicy, channel/source mapping. | Capability shapes per backend, controlled channel order/move and selected settings with `channels.move` and backend settings grants, revisions and audit. Avoid treating provider channel numbers as globally stable. | **2–3** |
| API docs, SDK, security | `api/openapi.json` is partial: 55 operations/43 paths audited here; `clients/reference-js/public-v1-client.js` exists. | SecurityHttpGate, actor/device pairing/grants, PublicResourcePreconditions, Operation registry, C++ tests. | Register only genuinely accepted source contracts in OpenAPI + docs, add negative authorization/idempotency/revision tests, JavaScript reference client for new flows and Kodi/Android/Desktop examples. Credential ownership and SSE resync must be documented; no independent polling or API downgrade. | **2–3** (rolling, partly overlaps other rows) |

**Forecast after source audit:** about **22–31 non-overlapping implementation/test slices** for broad Webfrontend parity. The table's raw row estimates add to 22–31 only if shared EPG writes, OpenAPI/security/docs and client integrations are **not double-counted**. Previous 18–28 was optimistic for fenced unbound Timer DELETE, recording editing and the protected TV companion surfaces. This is an estimate, not a promise; revise at each finished slice.

## Current native Timer programme (strict boundaries)

| Slice | Deliverable | Backend | CI exact commit | yaVDR daemon | VIDAA build / Hisense |
| --- | --- | --- | --- | --- | --- |
| 1 | Secure independent EPG one-shot TimerIntent admission HTTP contract; no implicit VDR execution | **Source implemented** through `41acbd29a588eac9703d7a0c8142bae32dc267fe`: strict Device admission, read-only fresh event observation registered, no durable submit registered; fail-closed `503` and no VDR mutation. | **PASS** at `41acbd29a588eac9703d7a0c8142bae32dc267fe`, [VDR-Suite CI run 39093892387](https://github.com/hotzenplotz5/vdr-suite/actions/runs/39093892387) | Baseline code from `987820cf...` user-reported installed, running daemon SHA-256 `6adb7b1f8266f00f1c1abbc44318dc2f59aed5a8c9f2b609c6dde0347e94f52e` | Not integrated |
| 2 | Durable atomic TimerIntent + TimerAssignment + Operation, Agent dispatch/readback/outcome_unknown, generation and replay | **Domain composition implemented / runtime integration OPEN:** source commits `ed5b786f`, `d1d8d58a`, `f22bad51`, `53a33ad`, `4e38131`, `a75e766`, `f8a5ab84`. Caller-owned SQLite transaction now spans Intent activation, Assignment selection, native CREATE-Operation/payload preparation and idempotency mapping. Explicit duplicate/replay/generation/conflict/forced-rollback regressions; source owned EPG observer remains registered, but **NO production `EpgTimerIntentSubmit` callback**, no native dispatch via new route. A server-owned freshness/capability/health/conflict/native-HHMM attestation and correct backend-native timer specification are still required. | **Full CI PASS 6/6** on exact product SHA `f8a5ab84fecd06e9de3f968b4c8deaa0181123bf`, [run 39096159408](https://github.com/hotzenplotz5/vdr-suite/actions/runs/39096159408); includes architecture, fast C++ regression and hosted daemon build. **Not** productive HTTP/real-VDR acceptance. | **Not installed; no local daemon build/apply authorized.** | Not integrated; no Hisense native-CREATE acceptance |
| 3 | Native DELETE including policy on unbound timers and target-fingerprint concurrency fences | Open | — | Not installed | Not integrated |
| 4 | VIDAA EPG/day/timer remote UI, explicit confirmation and SSE-driven GET/Operation reconciliation | Open | — | — | `b20261017.17` user-reported installed and partial HW acceptance; `.18` CI 593/593, *not* installed/tested |
| 5 | End-to-end security, conflict, replay, uncertain outcome, docs, device acceptance | Open | — | Not installed | Pending |
| 6 (decision) | MODIFY/enable/disable native Timer with same discipline | Optional | — | — | — |

### Slice-2 real installed CLOCK compatibility / negative regression (2026-10-18)

On the running yaVDR with installed SuiteBridge 0.14.1, the operation-specific `NTCREATE CAP 1` returned 900 enabled, `CAPS 1` reported only the separate general `mutations: disabled`, and the read-only `NTCREATE CLOCK 1 1792222800 1792226400` returned `501 ... unsupported`. This shows the installed plugin has not yet gained the source CLOCK interface. User's checkout is on `work/mu10e3-device-credential-rotation` at `c9f9a116...`; no checkout switch, package build, install, VDR restart or mutation occurred.

Source work `6f736d78` plus corrected test placement `24111adb` now explicitly tests that a 501 or stale provider/lease cannot create clock evidence. Exact-code CI: [39121803291](https://github.com/hotzenplotz5/vdr-suite/actions/runs/39121803291). This does not complete Slice 2: a VDR-native non-mutating proposed-timer/device conflict simulation is still an unresolved **design and implementation** dependency, followed by validated runtime evidence, productive submit wiring and real VDR/VIDAA acceptance.

### Device grant admission (2026-10-18)

The source audit found that `SecurityHttpGate` requires `timers.create@backend`, but the normal Device administration allowlist originally exposed only `timers.view`. This prevents a paired VIDAA client from obtaining CREATE permission through normal administration. The Slice-1 permission correction makes **only `timers.create` on a concrete backend** assignable, updates Device `supportedPermissions`, and tests real grant/revocation with Device authentication. It does not enable an unconfigured EPG TimerIntent submit or authorize native writes by itself.

## Acceptance template — maintain after each slice

For every completed slice append the exact **repository/branch/full commit SHA**, changed endpoint/owner, C++/JS regression target with result, exact CI workflow/run URL and result, read-only daemon provenance if known, VIDAA candidate, and explicit **Hisense PASS/PENDING/FAIL**. Update [CURRENT](../CURRENT.md) only with separately verified mutable state. Never mark a route productive merely because a callback compiles or a CI mock passed.

## Immediate ordered work

1. Preserve green Slice-1 security gate and Slice-2 atomic domain code; finish evidence-backed server-side EPG/native TimerSpecification conversion, fresh Backend-Agent/Channel/capability/health/conflict attestation and productive `EpgTimerIntentSubmit` wiring in Slice 2. The Client CREATE button must remain disabled until an actual native readback path has been separately accepted.
2. Keep native READ distinct from Suite-assignment READ; design fresh fingerprint/revision DELETE for external/unbound VDR timers, with a fail-closed policy until the server can verify identity.
3. Use the established SSE change feed and authorized `GET /api/v1/native-timers`/`GET /api/v1/operations/{id}`; no Device credentials in private URLs and no retry on uncertain write.
4. Expand OpenAPI **after** accepting each new route; keep this coverage list and the [API developer entry point](../../api/README.md) synchronized.

## 2026-10-18 verification checkpoint

- **Backend branch source:** Slice 1 has a confirmed green exact-commit CI run [39093892387](https://github.com/hotzenplotz5/vdr-suite/actions/runs/39093892387) on `41acbd29a588eac9703d7a0c8142bae32dc267fe`. This establishes automated source regression evidence, **not** native timer creation or installation.
- **Machine contract inventory:** `api/openapi.json` has **55 operations / 43 path templates**, including the guarded `POST /api/v1/epg/timer-intents` contract. Runtime-only routes may still be absent; OpenAPI remains explicitly partial. Prior **41/30** and intermediate **54/42** inventories must not be presented as current counts.
- **Deployment boundary:** the baseline installed daemon is user-reported at source `987820cf1229a728279a09c9d20a823c442fe386`; code added since this baseline is **not installed**. VIDAA `b20261017.17` has partial user-reported hardware validation; `.18` was CI-only. End-to-end Timer CREATE/DELETE hardware acceptance remains **PENDING**.
- **Next real backend task:** atomic, idempotent TimerIntent + TimerAssignment + Operation persistence with tested Agent execution, readback/reconciliation and outcome-unknown semantics (Slice 2). The read-only resolver alone is not sufficient to mark a recording programmed.

## Slice-2 atomic-domain checkpoint – 2026-10-18

- **Source and compile/tests:** exact backend SHA `f8a5ab84fecd06e9de3f968b4c8deaa0181123bf`, [VDR-Suite CI run #10269 / 39096159408](https://github.com/hotzenplotz5/vdr-suite/actions/runs/39096159408), **all six jobs PASS**, including focused `test-phase69-atomic-timer-create-admission` within `test-ci-fast` and hosted daemon build. No local/production daemon was rebuilt or deployed.
- **Domain re-use (not a parallel scheduler):** `TimerIntentApplicationService::submitAndSelectPrimaryInCurrentTransaction` and `NativeTimerCreateAdmissionService::admitInCurrentTransaction` share the existing SQLite transaction and preparer. `EpgTimerIntentAtomicAdmissionService` owns transaction boundaries, backend-scoped actor/key/request replay, semantic duplicate-intent rejection, and a required fail-closed `revalidateSourceAndNativeSpecification` callback. SQL is isolated to `EpgTimerIntentAdmissionRepository`.
- **Verified cases:** a single COMMIT makes Intent + Assignment + immutable Operation/payload + replay mapping durable; injected operation-insert failure rolls them all back. Tests also prove exact replay, altered event under reused key, equivalent active intent, stale generation, and absent/failed fresh revalidation. These tests use an in-memory SQLite fixture and must **not** be advertised as a live VDR or TV test.
- **Remaining productive gap:** runtime currently registers *only* the read-only `EpgTimerIntentObservationLookup`; the public POST still fail-closes to **503** without `EpgTimerIntentSubmit`. Do not synthesize planner `confirmedClear` conflicts from an ordinary snapshot or backend-local VDR timestamps from a Device request; establish actual backend-local timezone, source event, timer capability/readback and Agent execution authority before activating the path. No automatic mutation retry on `outcome_unknown`.
- **Separate client documentation:** [VIDAA integration playbook](https://github.com/hotzenplotz5/vdr-suite-vidaa/blob/work/vidaa-web-epg-timer-groups-20261017/docs/client-integration-playbook.md), docs commit `3ab35e61098661c6ee43e1245780e08e8a53c7d5`. VIDAA app/build unchanged by this checkpoint.

### Slice 2 – typed native preview producer and outstanding acceptance (2026-10-18)

Source series `54199108` through `97245f5e` now includes a bounded C++ native VDR snapshot producer, a separate `NTPREVIEW CHECK 1` SuiteBridge SVDRP handler, a typed Backend-Agent transport verifier, and a conversion helper that binds the already verified prospective result to the full native Timer specification, Agent lease/generation and selected Provider epoch/fence. The source snapshot code uses `GetTimersRead`, `GetChannelsRead`, indexed `cDevice::GetDevice(index)`, `ProvidesTransponder`, `MaySwitchTransponder` and a repeated Timer state check; it does **not** write Timers, tune devices, update CAM assignments or invoke Native CREATE. Its conflict checks cover the complete VDR-minute-rounded candidate interval, including subminute edges. The native proof age is counted from the VDR observation time rather than restarted by the receiving Agent. The preview engine only returns `isolated_clear` for a complete read-only native inventory with no active overlapping Timer and at least one unoccupied, compatible device for an exactly projected free-to-air one-shot. Recurrences, overlaps, encrypted channels, races, unavailable device evidence and incomplete snapshots return **unknown**, not `confirmedClear`. A bounded rolling SHA-256 record covers all inspected facts up to 4096 Timers.

**2026-10-18 native audit hardening:** Upstream VDR 2.8.3 `cDevice::GetDevice(channel, ..., Query=true)` can release an inactive CAM slot despite `Query=true`; `cDvbDevice::ProvidesChannel` also modifies its bonded-receiver flag while `const`. Neither method is called in the revised native preview. Source commit [`cd39c4e5`](https://github.com/hotzenplotz5/vdr-suite/commit/cd39c4e5752fd8dad205148ad021bee929476292) passed pinned VDR 2.8.3 header CI [39127037496](https://github.com/hotzenplotz5/vdr-suite/actions/runs/39127037496). Minute-window and boundary regression source commit [`e500da40`](https://github.com/hotzenplotz5/vdr-suite/commit/e500da40a3ae57b3b8f4e2fd2b8d3d0898f6c4b7) also passed [pinned native header CI 39127157793](https://github.com/hotzenplotz5/vdr-suite/actions/runs/39127157793); [full source CI 39127157979](https://github.com/hotzenplotz5/vdr-suite/actions/runs/39127157979) must be checked independently. This is **not** an installed-plugin, production read-only, scheduler or hardware acceptance. Public CREATE remains disabled and VIDAA not accepted.

**Limitations / release gate:** This is a strictly conservative prospective subset, not epgsearch's full tuner-allocation scheduler. A source mock may validate the parser, but its success must NEVER be treated as live VDR evidence. The new native VDR object and SuiteBridge entrypoint/service files now **pass syntax compilation against the exact official VDR 2.8.3 release headers**, pinned to upstream commit `339b9969b0cfaf27d3941f135e17a09b984cd094`, in [native CI 39126057133](https://github.com/hotzenplotz5/vdr-suite/actions/runs/39126057133) on source commit `afb50c4b`. This proves source compatibility only: the plugin is **not built as a deployed binary**, installed, or accepted on real hardware. The existing SuiteBridge on yaVDR still returns `501 unsupported` for `NTCREATE CLOCK`. The Daemon has **not** registered the productive `EpgTimerIntentSubmit` callback, and no public EPG Timer CREATE is enabled. A final full-head CI acceptance plus native build/read-only preview acceptance, exact backend-scoped Daemon composition, Native CREATE/readback/outcome-unknown tests and public HTTP acceptance remain mandatory. Relevant source CI [39125145695](https://github.com/hotzenplotz5/vdr-suite/actions/runs/39125145695) must be checked at the exact head.

### Slice 2 – native prospective decision kernel (2026-10-18)

- Source [`54199108`](https://github.com/hotzenplotz5/vdr-suite/commit/541991083992bf71974b4bcf331a47686297b3cc) adds a standalone read-only, strictly conservative decision kernel in SuiteBridge sources, with `test-fast` coverage. It checks complete existing-Timer and device inventories and returns a candidate-local classification only for isolated, verified free-to-air, one-shot windows with a non-preempting eligible device. Unknowns, competing active timers (including repeating), missing inventories and encrypted channels are not positively cleared.
- This is **not an actual prospective VDR proof yet**: it is not wired to VDR read locks, channel/CI/device queries, a provider-fenced SVDRP preview protocol, or the native clock/Agent/daemon `EpgTimerIntentSubmit`. No runtime capability is advertised and no native action is authorized. Kernel C++ CI: [39123447566](https://github.com/hotzenplotz5/vdr-suite/actions/runs/39123447566); final source head must be checked separately. Real VDR + native readback remains a separate acceptance gate.
- Next implementation: read-only VDR-owned Timer + device observation; reject incomplete/racing inventory; return a narrowly scoped revision/fingerprint bound to exact new specification and Provider epoch. Only then bind to atomic admission; never infer this from `LSCC`.

### Slice 2 – backend CLOCK attestation / prospective preview blocker (2026-10-18)

- Latest source product commit: [`e17786ff6f6557a2cc7e5e06e82bca0fbb3351c3`](https://github.com/hotzenplotz5/vdr-suite/commit/e17786ff6f6557a2cc7e5e06e82bca0fbb3351c3). Prior complete CI: [39118345979](https://github.com/hotzenplotz5/vdr-suite/actions/runs/39118345979) on `911beb67`, six jobs PASS. New exact-product CI [39119610820](https://github.com/hotzenplotz5/vdr-suite/actions/runs/39119610820) requires independent final recheck.
- New `EpgNativeTimerClockAttestation.h` binds the previously verified native `CLOCK` projection to the current Agent, generation, provider epoch/fence and exact Unix window; additional negative regressions cover mismatched HHMM, epoch/generation and request window. This is source-only, **not registered in the Daemon** and **not installed**.
- Verified epgsearch [SVDRP `LSCC`](https://manpages.debian.org/testing/vdr-plugin-epgsearch/epgsearch.4.en.html) and published [`TimerConflictList` service](https://github.com/vdr-projects/vdr-plugin-epgsearch/blob/master/services.h) are inventory-only. Internal cloned-timer simulation does not expose a candidate-injection service. Any proof marked `proposedTimerIncluded`, `allExistingTimersConsidered` and `devicesConsidered` needs a real, non-mutating VDR-native candidate simulator or another verified source, not a fabricated positive mock.
- Until genuine server-owned planner/capability/health/clock/conflict evidence, productive submit composition, native readback and real acceptance exist, Slice 2 remains **OPEN**, `POST /api/v1/epg/timer-intents` remains unavailable for new CREATE, and the VIDAA recording UI stays disabled. A code-green or docs-green CI is not physical acceptance.

### Slice 2 – backend-native one-shot projection safety (2026-10-18)

- Source commit `bbea3ce0abc9ea9f0121c9d40adbb94e91bb951c` adds `EpgNativeTimerTimeGuard.h` and atomic admission time binding. The current successor closes the DST-fold ambiguity; **no public POST/Daemon submit is enabled**.
- A native CREATE candidate must match the authoritative EPG occurrence's backend-local timer day/HHMM, margins, channel, one-shot-only weekday policy, priority/lifetime/VPS and backend-attested UTC offset. Cross-offset/DST-transition events fail closed until VDR-native disambiguation is proven. A backend timezone must never be guessed from a Device request or the Suite host.
- Real runtime capability, execution authority and planned-recording conflict proof are **still unavailable as a trustworthy Daemon composition**. No fictitious `confirmedClear` planning or independent provider fallback. The Source test / GitHub CI / installed daemon / real Hisense acceptance columns remain distinct.

**Further browser read cleanup (29.11.2026):** The 95 production JS/HTML file audit at `7baf06a0` found no caller or internal dependency for ten private read wrappers: `fetchClientCapabilities`, `fetchClientVdrHealth`, `fetchClientVdrSnapshotSummary`, `fetchClientVdrSnapshots`, `fetchClientDefaultBackend`, `fetchClientEpgWindow`, `fetchClientEpgNowNext`, `fetchClientEpgTimeWindow`, `fetchClientMetadata`, `fetchClientRecordingCacheStatus`. Their definitions, exports and live inventory requirements were removed, without removing server routes. The exact browser matrix now contains 66 operations (57 base, five Genre, four Live Remote). Historical alias-contract regressions for VDR overview/status/persons remain separate. Syntax and exact matrix set reconciliation verified; hosted regression and hardware acceptance remain pending.
