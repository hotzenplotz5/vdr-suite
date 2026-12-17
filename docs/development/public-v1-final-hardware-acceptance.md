# Public API v1 – einmalige End-to-End-Abnahme am realen VDR

**Entwicklung F1–F7 abgeschlossen; F8 ist ausschließlich Restabnahme und keine Entwicklungsphase.** Die vereinbarte Source-Integration ist erledigt. Eine endgültige Releasefreigabe wird dadurch nicht vorweggenommen.

**Integration 04.12.2026:** PR [#563](https://github.com/hotzenplotz5/vdr-suite/pull/563) ist nach Betreiberfreigabe auf `main` integriert (`e298a7059cc60dd53af0a04e78db0460ec9a8a28`), einschließlich der neun zusätzlichen ADDON-SIM-/Media-Tools-/MLD-Commits. Der alte Draft-Branch ist gelöscht. Weiterarbeit und F8 nur auf `main`. Alle datierten PASS-Nachweise im verlinkten Original bleiben in ihrem geprüften Umfang erhalten; frühere Draft-/CI-OFFEN-Angaben sind historische Checkpoints, kein neuer Testauftrag. Source-Merge und Dokumentationsaktualisierung sind kein Installations- oder finaler Hardware-PASS. Verbleibend ausschließlich der tatsächliche Delta-Umfang gemäß F8, dokumentarischer Vertragsabgleich und Releaseentscheidung. [CURRENT](../CURRENT.md) führt den aktuellen operativen Status; [API guide](../../api/README.md) den Entwicklervertrag. Keine neuen Gates oder Freigaben durch diesen Eintrag.

**Architekturentscheidung 17.11.2026 (Betreiber):** Reguläres epgsearch ist die produktive Basis. Keine epgsearch-Patches oder gepatchte ABI als Installations- oder Freigabevoraussetzung. CREATE/LIST über RESTfulAPI; VERSION/UPDATE/ACTIVATE/DEACTIVATE/DELETE verwenden die vorhandenen Standard-SVDRP-Befehle intern. SQLite-Operationsreservierung, Idempotenz, ETag, Autorisierung und Readback bleiben; native epgsearch-lock-atomare CAS oder persistierte native Generationen werden nicht versprochen. Externe konkurrierende Änderungen zwischen Lesen und Schreiben sowie identische Löschung/Neuanlage zwischen Beobachtungen sind nicht vollständig erkennbar. Historische native-CAS-Abnahmeforderungen sind damit aufgehoben. Ursprünglicher Source-Kandidat `eaa8ab6e122fbb8723456df091b6a57a12311653`; aktueller installierter und im yaVDR-Webfrontend getesteter Code-Kandidat `b5ae3cc27cb25f6950e641781060a1b5a68f510d` (17.11.2026).

**Status: VORBEREITET – REAL-VDR-Nachweise einschließlich SearchTimer-Browser-Verwaltung auf yaVDR vorhanden; GEMEINSAME RELEASE-ENDABNAHME NICHT AUSGEFÜHRT.**

**Verbindliche Arbeitsregel (22.10.2026):** Erst die gesamte API-v1-Implementierung vollständig integrieren, dann **eine gemeinsame, nachvollziehbare Endabnahme am echten VDR**. Keine separaten, wiederholten Hardware-Slices je API-Funktion. Automatische Source-CI bei Commits ersetzt die Endabnahme nicht. Eine neue Änderung nach Abnahme erfordert nur die betroffenen Regressionen und die zentralen Pflichtprüfungen, nicht einen Neustart der gesamten Entwicklung.

**Praktischer Einstieg:** Zuerst die [kumulative Ergebnis-Matrix](#eine-zentrale-ergebnis-matrix--kumulativer-stand-24102026-keine-endfreigabe) lesen, insbesondere die Spalte „Was fehlt wirklich noch?“. Die bestätigten Browser-, Native-Timer-, SearchTimer- und Recording-Fälle werden bei unverändertem Pfad nicht wiederholt. Die verlinkten Originalabschnitte 0–5 bleiben der bestehende Prüfrahmen für den tatsächlichen Delta-Umfang.

Diese Checkliste ist der **einzige operative Hardware-Abnahmeplan** für API v1. Bestehende fachliche ADRs, OpenAPI und `docs/CURRENT.md` bleiben Vertrags- bzw. Statusquellen; bei Abweichung den offenen Punkt hier notieren, keine zweite parallele Checkliste anlegen.

## Installations- und Praxisnachweise

- 02.12.2026: Installations-PASS für `248e0219145e6cc65be17699f8dfbb9932720518`, VDR 2.8.3, `RUNTIME_DEPLOYMENT_MATCH=YES`, SuiteBridge-PASS, exakte 7/7 Source-CI. [Original-Installationsnachweis](https://github.com/hotzenplotz5/vdr-suite/blob/739f5f5664ab06b3b956091c282f8371ccd7ce36/docs/development/public-v1-final-hardware-acceptance.md#gemeinsamer-api-v1-kandidat--installationsnachweis-02122026).
- 03.12.: Home 11/11 und weitere Funktionen 6/6 PASS auf gemeldetem Kandidaten `59205eedc5eaead5ec551838bc76dccf2d0bd03c`; EPG-Timer CREATE mit sichtbarer Rückmeldung und Kanalsortierer PASS. Kein quantitativer Latenz- oder vollständiger Binärhashnachweis.
- 03.12.: Browser 9/9 PASS: Home-Rückkehr mit erhaltenen Seriencovern (Frontend-Fix `0ad2a866`), Live-TV Bild/Ton, Zapping, Aufnahme, Seek, Tonspur, STOP, gespeicherte Resume-Position, SRT. Kein Cross-Device-/Restart- oder allgemeiner Codec-Nachweis.
- 04.12.: Login → Home nach `95f7369e` ausdrücklich PASS. Suche/Navigation 8/8 PASS: EPG, globale Aufnahme-/Sendungssuche, Filter, Aufnahmeordner- und Genre-Paging, Suchtimer-Details und Vorschau.
- 17.11.: SearchTimer LIST, inaktiver CREATE, UPDATE, ACTIVATE, DEACTIVATE, DELETE im realen Web/VDR akzeptiert. Reguläres epgsearch, keine native CAS-Patchpflicht.
- 25.10.: Samsung S3.3 Pairing/Device-Auth, 31 Capabilities, leeres Backend ohne Grant und 20 echte Sender nach `channels.view@default` PASS; kein vollständiger TV-Playback- oder späterer Numeric-Paging-PASS.
- Source-only Folgekorrekturen `0453aeb2` (ungültige Recording-Inventarantworten), `3e217d56` (Genre-Index/Cache-Read) und freigegebene sitzungsübergreifende Medienmetadata-/Artwork-Aufbewahrung 04.12. sind nicht durch die obigen Hardware-PASS belegt. Auth-/Benutzer-/Backend-/Grant-Isolation und SSE-Revalidierung bleiben; Verlauf, volatile Live-/EPG-Daten, Proofs, Tickets und Cursor invalidieren.

[Original F8-Praxisnachweise, exakte CI und Evidenzgrenzen](https://github.com/hotzenplotz5/vdr-suite/blob/739f5f5664ab06b3b956091c282f8371ccd7ce36/docs/development/public-v1-final-hardware-acceptance.md#f8--betreiber-abnahme-03122026-home-epg-timer-kanalsortierer).

## Eine zentrale Ergebnis-Matrix – kumulativer Stand 24.10.2026 (keine Endfreigabe)

Aktualisiert anhand der Betreiber-Nachweise bis 04.12.2026. Entwicklung F1–F7 source-integriert; bestehende Unit/Contract/CI-PASS gelten nur für ihre exakten Kandidaten. Originale Source-/CI-/Hardware-Provenienz: [vollständige kumulative Matrix](https://github.com/hotzenplotz5/vdr-suite/blob/739f5f5664ab06b3b956091c282f8371ccd7ce36/docs/development/public-v1-final-hardware-acceptance.md#eine-zentrale-ergebnis-matrix--kumulativer-stand-24102026-keine-endfreigabe).

| Bereich | Bereits akzeptiert | Was fehlt wirklich noch? |
| --- | --- | --- |
| Auth, Device/Human, Backend-Grants | Historische REAL-VDR Lifecycle 12/12, Playback-Account GET 11/11, negative Auth/Scope und 1.895 Hisense-Gates; Login 04.12. | Neue tatsächliche Device-Playback/Grant-E2E; kein neues Pairing/Credentials ohne Auftrag. |
| Discovery, Capabilities, Backend-GET, Operation-ID | Historische 19/19 und 59 überlappende fokussierte PASS, 404/400 und 304 | Vollständiger Vertrags-/OpenAPI-/SDK-Abgleich; kein Wiederholen alter GETs. |
| Channels, EPG, Search, Genre, Window | Historische Reads/ETag und Browser-Suche/Filter/Paging 04.12. | Tatsächlich unbelegte E1-Mehrseiten-/Stale-/Scope-Fälle und Providerfehler. |
| Native Timer CRUD und EPG → TimerIntent | REAL-VDR CREATE/UPDATE/TOGGLE OFF/ON/DELETE 21.10., Tagesschau-Device-POST 19.10.; 69.C Replay/409/412/Restart auf VDR 2.7.9 | Kein erneuter CRUD-/Replay-Test; neuer ABI-/Recovery-/Boot-Nachweis und nicht belegte Sonderfälle. |
| F5.6.5/6 Manual/Weekly/AUX/VPS/inaktiv/Konflikte | Source-integriert, Tests vorhanden; REAL-VDR neue Felder NOT_VERIFIED | Nur freigegebener isolierter Timer, repräsentatives AUX, Wochenmaske/VPS, native Konfliktliste; keine laufende Aufnahme beeinträchtigen. |
| F5 Human-Suchtimer/Backend-Live-Timerliste | Source-integriert; Timer-, Assignment-, Operation-GET und Binding-Abgleich historisch PASS | Neue Human-Session-/Rechte-/Scope-Pfade und Live-Liste, MLD separat. |
| SearchTimer LIST/DETAIL/PREVIEW/CREATE/UPDATE/ACTIVATE/DEACTIVATE/DELETE | Inaktiver CREATE und CRUD 17.11., Detail/Preview 04.12. PASS; Standard-epgsearch, RESTfulAPI/SVDRP, [Vertrag](../../api/search-timers.md) | Aktiver CREATE und tatsächlich unbelegte Spezialfälle/Operations-Provider-Evidenz, Device/MLD; keine Patch- oder native CAS-Pflicht. |
| Recording RENAME/MOVE/DELETE, Validate/Dry-run | R2/R3 REAL-VDR *Brisant*-Fixture 21.10. bereits endgültig gelöscht | Keine neue destruktive Fixture; nur andere belegte Crash-/Rollback-/Release-Risiken. |
| Recording Collection/Detail/Metadata/Artwork | Historische 1.037 Aufnahmen, ETags, echte Binärdaten; Browser Paging PASS 04.12. | Nur neue tatsächlich betroffene Provider-/Client-/Metadata-Pfade. |
| F6 Marks/Cut | Public-v1 Source integriert, nativer Owner und Regressionen | REAL-VDR/Device GET und freigegebene Marks/Cut-Testaufnahme mit nativer Ergebnisidentität/Readback; keine unautorisierte Mutation. |
| F7/P1 Progress, Continue Watching, positive HLS-Startposition | Source/Unit/Contract; Browser Resume/Playback PASS 03.12. | Echte Device-Position/Restart/CAS/Race/Reset, HLS-Start/Seek/Bild/Ton, Grant-Filter und negative 409/422. |
| P1 Playback-Account und Cross-Device Resume | Historische 11/11 GET PASS, POST-Verknüpfung nicht real abgenommen | Nur autorisierte Account-Zuordnung, zwei berechtigte Clients, Isolation ohne Link/Widerruf und konkurrierender CAS. [Vertrag](../../api/device-recording-playback.md). |
| Samsung/VIDAA Playback, Client-Lifecycle, S3.4 Numeric Paging | Samsung S3.3 20 echte Sender und Pairing PASS; Browser Playback separat PASS | TV-Playback, S3.4 erste/zweite ch2_-Seite in exakter VDR-Reihenfolge, Cursor-409, Isolation, Neustart/Update und doppelte Device-Identität. VIDAA: TV_ACCESS_UNAVAILABLE bis Zugriff bestätigt. |
| Fehler/Recovery/Rollback | Historische Phase-69.C Restart/Replay/409/412 | Gezielte tatsächlich offene neue Recovery-/Crash-/Rollback-Fälle. Vier historische outcome_unknown bleiben BLOCKED (2 SearchTimer CREATE, 1 TimerAssignment CREATE, 1 NativeTimerBinding TOGGLE); kein Redispatch/SQLite-Fix/erfundener Readback. |
| Build, Packaging, API/SDK | Historische exakte Source-CI und Installation 02.12.; OpenAPI partial, 27/27 Runner-Pfade keine vollständige Parität | Gemeinsamer releasefähiger Paket-/ABI-/Installationsnachweis, relevante CI und Vertragsabgleich, Rollback und Betreiberentscheidung. |

## Prüfrahmen und Originalnachweise

[Abschnitte 0–5: bestehender vollständiger Prüfrahmen](https://github.com/hotzenplotz5/vdr-suite/blob/739f5f5664ab06b3b956091c282f8371ccd7ce36/docs/development/public-v1-final-hardware-acceptance.md#0-vorbedingung-der-implementierungsumfang-ist-geschlossen) · [Acceptance Runner](../../tools/api-v1-acceptance/README.md) · [Dokumentations-Closeout](public-api-v1-documentation-closeout-20261024.md) · [Native Timer 21.10.](native-timer-api-v1-yavdr-hardware-acceptance-20261021.md) · [Recording R2/R3 21.10.](public-v1-recording-r2r3-hardware-acceptance-20261021.md) · [F6-Scope](api-v1-f6-recording-marks-cut-scope.md) · [API v1 Scope](../planning/public-v1-coverage-roadmap.md).

**Releaseentscheidung:** `DOCUMENTATION_CLOSEOUT=SOURCE_RECONCILED`; `API_V1_RELEASE=BLOCKED` bis bestehende F8-Restabnahme und Betreiberentscheidung. Keine neue Entwicklungsphase, kein erneuter Durchlauf bereits bestandener Fälle, kein zusätzlicher PWA-Freigabeblocker, keine Freigabe für neue produktive Writes, Host-Neustarts, Deployment oder TV-Tests.

[Unveränderte vollständige historische Abnahme mit allen datierten PASS, exakten SHAs, CI-Links, Abschnitten 0–5 und Originalmatrix](https://github.com/hotzenplotz5/vdr-suite/blob/739f5f5664ab06b3b956091c282f8371ccd7ce36/docs/development/public-v1-final-hardware-acceptance.md). Diese ist die historische Evidenz, keine zweite operative Abnahmeliste.

## Historische Abschnittsverweise

Die folgenden Anker erhalten ältere interne Links nach der Konsolidierung. Die Originalnachweise sind keine neuen Prüfaufträge.

<a name="stv17--yavdr-web-praxisabnahme-17112026"></a>

- [ST.V1.7 – yaVDR-Web-Praxisabnahme 17.11.2026](https://github.com/hotzenplotz5/vdr-suite/blob/739f5f5664ab06b3b956091c282f8371ccd7ce36/docs/development/public-v1-final-hardware-acceptance.md#stv17--yavdr-web-praxisabnahme-17112026).

<a name="p1--resume-continue-watching-und-geräteübergreifender-wiedereinstieg-konkrete-restabnahme-25102026"></a>

- [P1 – Resume, Continue Watching und geräteübergreifender Wiedereinstieg](https://github.com/hotzenplotz5/vdr-suite/blob/739f5f5664ab06b3b956091c282f8371ccd7ce36/docs/development/public-v1-final-hardware-acceptance.md#p1--resume-continue-watching-und-geräteübergreifender-wiedereinstieg-konkrete-restabnahme-25102026).

<a name="abgleich-der-bereits-akzeptierten-yavdr-evidenz-24102026-noch-keine-gesamtfreigabe"></a>

- [Abgleich der bereits akzeptierten yaVDR-Evidenz 24.10.2026](https://github.com/hotzenplotz5/vdr-suite/blob/739f5f5664ab06b3b956091c282f8371ccd7ce36/docs/development/public-v1-final-hardware-acceptance.md#abgleich-der-bereits-akzeptierten-yavdr-evidenz-24102026-noch-keine-gesamtfreigabe).
