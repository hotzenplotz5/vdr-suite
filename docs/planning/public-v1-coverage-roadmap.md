# Public API v1 coverage and client migration roadmap

## Verbindlicher Abschlussumfang – Feature-Freeze (30.11.2026)

Betreiberentscheidung: Die flächendeckende Legacy-/Webfrontend-Migration endet hier. API v1 wird als stabile externe Schnittstelle mit dem bereits vereinbarten F1–F7-Funktionsumfang fertiggestellt, nicht als Neuentwicklung des Webfrontends. Bestehende öffentliche Verträge, Funktionen, Autorisierung, Performance und SSE bleiben erhalten.

- Keine neuen Endpunkte, Architekturumbauten oder Umbenennungen allein für eine einheitliche URL-Struktur. Interne Browser-/PWA-, Cache-, Artwork-, native Identitäts- und Kompatibilitätswege dürfen bestehen bleiben, sofern der öffentliche Vertrag funktioniert. Die historischen Restmigrationseinträge unten sind damit keine eigenständigen Release-Aufträge mehr.
- **ERLEDIGT 04.12.2026:** [PR #563](https://github.com/hotzenplotz5/vdr-suite/pull/563) wurde mit den neun zusätzlichen main-Commits (ADDON-SIM, Media Tools, MLD) nach `main` integriert: `e298a7059cc60dd53af0a04e78db0460ec9a8a28`. Der ehemalige Finalisierungsbranch ist gelöscht. Kein Rebase/Force-Push und keine Produktivinstallation im Rahmen der Integration.
- Danach die bestehende erforderliche CI auf dem integrierten Kandidaten stabilisieren. Nur konkret nachgewiesene Defekte oder fehlende zugesagte Public-v1-Funktionalität beheben. Keine zusätzlichen Gates, keine neuen Berechtigungen und kein Polling.
- F8 als einmalige gemeinsame Abnahme gemäß [zentraler Hardware-Abnahmematrix](../development/public-v1-final-hardware-acceptance.md): vorhandene Nachweise wiederverwenden, nur geänderte oder bislang unbelegte Fälle prüfen, insbesondere F6 Marks/Cut und F7 Device-Playback/Resume. Bestehende reale Timer-/SearchTimer-/Recording-Abnahmen nicht pauschal wiederholen.
- Nach Betreiberfreigabe bereits nach `main` integriert; verbleibende Korrekturen und die endgültige F8-Abnahme direkt auf `main` abschließen. Danach API v1 freigeben. Weitere Client-Features, IPTV, Music, HbbTV und Add-on-Erweiterungen sind keine neuen Voraussetzungen für diesen Release.

Status 04.12.2026: Feature-Freeze vereinbart, Source-Integration abgeschlossen; finale CI, dokumentarischer Vertragsabgleich und F8 bleiben offen. Keine vorweggenommene Releasefreigabe. [CURRENT](../CURRENT.md) ist die volatile Statusquelle, die [API-Referenz](../../api/README.md) der Entwickler-Einstieg. Die älteren Einträge sind im [historischen Entwicklungsverlauf](../history/public-v1-development-timeline-20261018-20261130.md) vollständig erhalten; die bisherigen Abschnittsverweise unten führen dorthin.



## Operativer Abschlussumfang

| Bereich | Verbindlicher Einstieg |
| --- | --- |
| F1–F7: vereinbarter Source-Umfang | [API-Entwicklerhandbuch](../../api/README.md) und dort verlinkte Fachverträge |
| F8: gemeinsame reale Delta-Abnahme | [Zentrale Abnahmematrix](../development/public-v1-final-hardware-acceptance.md) |
| Aktueller Integrations-/CI-/Installationsstatus | [CURRENT](../CURRENT.md) |
| Historische Einzel-Slices, CI und frühere Arbeitsaufträge | [Vollständiger Entwicklungsverlauf](../history/public-v1-development-timeline-20261018-20261130.md) |

Die folgenden Abschnittstitel dienen ausschließlich der Kompatibilität bestehender Verweise. Sie sind keine eigenständige aktuelle Aufgabenliste.

<details>
<summary>Historische Abschnittsverweise (54 Nachweise)</summary>

## Browser-Migration – historischer EPG-Client-Owner (30.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#browser-migration--historischer-epg-client-owner-30112026).

## TVScraper-Metadaten – versionierter Browser-Read (30.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#tvscraper-metadaten--versionierter-browser-read-30112026).

## TVScraper-Materialisierung – Browser-SSE (30.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#tvscraper-materialisierung--browser-sse-30112026).

## Browser-Migration – EPG-Fenster (30.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#browser-migration--epg-fenster-30112026).

## Browser-Migration – EPG Now/Next und Artwork-Manifest (30.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#browser-migration--epg-nownext-und-artwork-manifest-30112026).

## Browser-Migration – Legacy-Aufrufer-Inventur (30.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#browser-migration--legacy-aufrufer-inventur-30112026).

## Browser-Migration – SSE (30.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#browser-migration--sse-30112026).

## Browser-Migration – ungenutzte Status-/Overview-Wrapper (30.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#browser-migration--ungenutzte-status-overview-wrapper-30112026).

## Backend selector migration — source candidate

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#backend-selector-migration--source-candidate).

## Browser-Migration – Backend-Snapshot (30.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#browser-migration--backend-snapshot-30112026).

## Browser-Migration – vollständiger Channel-Katalog (30.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#browser-migration--vollständiger-channel-katalog-30112026).

## Browser-Migration – Media Tools und Image-Vertragsinventur (29.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#browser-migration--media-tools-und-image-vertragsinventur-29112026).

## Browser-Migration – exakte historische Aufnahmeidentität (29.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#browser-migration--exakte-historische-aufnahmeidentität-29112026).

## Browser-Migration – abgelöster Aufnahmebrowser (29.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#browser-migration--abgelöster-aufnahmebrowser-29112026).

## Browser-Migration – Serienhierarchie und Suchinventur (29.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#browser-migration--serienhierarchie-und-suchinventur-29112026).

## Browser-Migration – CI und PWA-Cache-Restabgleich (28.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#browser-migration--ci-und-pwa-cache-restabgleich-28112026).

## Browser-Migration – Recording/Home-Restabgleich (28.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#browser-migration--recordinghome-restabgleich-28112026).

## API.V1.F5 – Abschließender Restabgleich (24.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#apiv1f5--abschließender-restabgleich-24112026).

## API.V1.F5.6.6 – Native Timereditor-Parität (Source-Kandidat)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#apiv1f566--native-timereditor-parität-source-kandidat).

## API.V1.F5.6.5 – AUX-CREATE (Source, Abnahme offen)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#apiv1f565--aux-create-source-abnahme-offen).

## API.V1.F5.6.4 – Laufende Aufnahme stoppen (24.11.2026; Source)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#apiv1f564--laufende-aufnahme-stoppen-24112026-source).

## API.V1.F5.6 – Web-Timer-Editor (Quellstand, unvollständig; 23.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#apiv1f56--web-timer-editor-quellstand-unvollständig-23112026).

## API.V1.F5.5 – Timer-Schreibparität (Quellstand, noch nicht abgeschlossen; 23.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#apiv1f55--timer-schreibparität-quellstand-noch-nicht-abgeschlossen-23112026).

## API.V1.F5.4 – Native-Timer-Felder ohne neue Writer (22.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#apiv1f54--native-timer-felder-ohne-neue-writer-22112026).

## API.V1.F5.3 – Browser-Client und Native-Timer-Parität (22.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#apiv1f53--browser-client-und-native-timer-parität-22112026).

## API.V1.F7 – Playback/Resume/Device (22.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#apiv1f7--playbackresumedevice-22112026).

## API.V1.F6 – Marks/Cut in Public v1 integrieren (22.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#apiv1f6--markscut-in-public-v1-integrieren-22112026).

## API.V1.F5.2 – Native Timer UPDATE/TOGGLE/DELETE Client (22.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#apiv1f52--native-timer-updatetoggledelete-client-22112026).

## API.V1.F5.1 – Native Timer Reads im Reference-JS-Client (22.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#apiv1f51--native-timer-reads-im-reference-js-client-22112026).

## API.V1.F5 – Timer/Suchtimer bewusst zurückgestellt (21.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#apiv1f5--timersuchtimer-bewusst-zurückgestellt-21112026).

## API.V1.F4 – Recording, Metadaten, Artwork (21.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#apiv1f4--recording-metadaten-artwork-21112026).

## API.V1.F3 – Discovery, Channel, EPG und Suche (21.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#apiv1f3--discovery-channel-epg-und-suche-21112026).

## API.V1.F2 – OpenAPI/Reference-JS-Authentifizierung (21.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#apiv1f2--openapireference-js-authentifizierung-21112026).

## API.V1.F1 – Source-Inventur und Parität (21.11.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#apiv1f1--source-inventur-und-parität-21112026).

## Samsung S3.3 / TV-übergreifender Public-v1-Nachweis (25.10.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#samsung-s33--tv-übergreifender-public-v1-nachweis-25102026).

## Coverage-Closeout nach PR #536/#537 (24.10.2026; noch keine API-v1-Releasefreigabe)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#coverage-closeout-nach-pr-536537-24102026-noch-keine-api-v1-releasefreigabe).

## Source sequence completed; integration closeout next (23.10.2026)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#source-sequence-completed-integration-closeout-next-23102026).

## Decision: Recording R1–R3 first, router modularization checkpoint next (2026-10-21)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#decision-recording-r1r3-first-router-modularization-checkpoint-next-2026-10-21).

## Consolidated Public-v1 + VIDAA Timer status (updated E2 2026-10-22)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#consolidated-public-v1--vidaa-timer-status-updated-e2-2026-10-22).

## Historical Slice-2 runtime integration boundary – 2026-10-18 (superseded)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#historical-slice-2-runtime-integration-boundary--2026-10-18-superseded).

### Native capability and VDR-local clock findings (2026-10-18)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#native-capability-and-vdr-local-clock-findings-2026-10-18).

## Reading the states

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#reading-the-states).

## Historical 2026-10-18 coverage and migration matrix (superseded as current status)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#historical-2026-10-18-coverage-and-migration-matrix-superseded-as-current-status).

## Current native Timer programme (strict boundaries)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#current-native-timer-programme-strict-boundaries).

### Slice-2 real installed CLOCK compatibility / negative regression (2026-10-18)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#slice-2-real-installed-clock-compatibility--negative-regression-2026-10-18).

### Device grant admission (2026-10-18)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#device-grant-admission-2026-10-18).

## Acceptance template — maintain after each slice

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#acceptance-template--maintain-after-each-slice).

## Immediate ordered work

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#immediate-ordered-work).

## 2026-10-18 verification checkpoint

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#2026-10-18-verification-checkpoint).

## Slice-2 atomic-domain checkpoint – 2026-10-18

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#slice-2-atomic-domain-checkpoint--2026-10-18).

### Slice 2 – typed native preview producer and outstanding acceptance (2026-10-18)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#slice-2--typed-native-preview-producer-and-outstanding-acceptance-2026-10-18).

### Slice 2 – native prospective decision kernel (2026-10-18)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#slice-2--native-prospective-decision-kernel-2026-10-18).

### Slice 2 – backend CLOCK attestation / prospective preview blocker (2026-10-18)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#slice-2--backend-clock-attestation--prospective-preview-blocker-2026-10-18).

### Slice 2 – backend-native one-shot projection safety (2026-10-18)

[Historischer Nachweis](../history/public-v1-development-timeline-20261018-20261130.md#slice-2--backend-native-one-shot-projection-safety-2026-10-18).

</details>
