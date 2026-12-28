# ST.V1 – Einheitlicher epgsearch-Suchtimer-CREATE über Public API v1

**Architekturentscheidung 17.11.2026 (Betreiber):** Reguläres epgsearch ist die produktive Basis. Keine epgsearch-Patches oder gepatchte ABI als Installations- oder Freigabevoraussetzung. CREATE/LIST über RESTfulAPI; VERSION/UPDATE/ACTIVATE/DEACTIVATE/DELETE verwenden die vorhandenen Standard-SVDRP-Befehle intern. SQLite-Operationsreservierung, Idempotenz, ETag, Autorisierung und Readback bleiben; native epgsearch-lock-atomare CAS oder persistierte native Generationen werden nicht versprochen. Externe konkurrierende Änderungen zwischen Lesen und Schreiben sowie identische Löschung/Neuanlage zwischen Beobachtungen sind nicht vollständig erkennbar. Historische native-CAS-Abnahmeforderungen sind damit aufgehoben. Ursprünglicher Source-Kandidat `eaa8ab6e122fbb8723456df091b6a57a12311653`; damals installierter und im yaVDR-Webfrontend getesteter Code-Kandidat `b5ae3cc27cb25f6950e641781060a1b5a68f510d` (17.11.2026).

Arbeitsbranch seit PR #558: `main`. Merge-Commit: `ccbd27de197e6e515d8cd7e322b6a9084f92350c` (16.11.2026). Historischer Start-HEAD auf `MLD-Suchtimer`: `037e0545a89e5c86670563b6ce046f24947704e1`.
Dieses Dokument enthält die SearchTimer-/MLD-Fachentscheidung und historische Implementierungsnachweise. F1–F7 sind integriert; Restabnahme ausschließlich in der [F8-Matrix](../development/public-v1-final-hardware-acceptance.md). Der [aktuelle SearchTimer-Vertrag](../../api/search-timers.md) ist maßgeblich; ältere Feldinventuren und Zwischenziele sind keine erneute Entwicklungsanweisung.

**Historischer yaVDR-Web-Nachweis (17.11.2026):** Code `b5ae3cc27cb25f6950e641781060a1b5a68f510d` installiert und laufend; C++-Build, Installation, Frontend-Dateivergleich und [VDR-Suite CI #12790](https://github.com/hotzenplotz5/vdr-suite/actions/runs/44098825862) PASS. CREATE (inaktiv), LIST, UPDATE (Suchbegriff), ACTIVATE, DEACTIVATE und DELETE sind im Browser vom Betreiber bestätigt. Der vorhandene Test-Suchtimer wurde aktiviert, deaktiviert und gelöscht; die Liste zeigt anschließend 0 SearchTimer. Der HTTP-503-Blocker der getesteten Verwaltung ist beseitigt. Keine Wiederholung dieser bestätigten Aktionen. Aktiver CREATE, vollständiges Feld-UPDATE, separat erfasste neue Operations-/Provider-Evidenz, Preview-503-Abnahme und MLD-/TV-Device-End-to-End bleiben im jeweils unbelegten Umfang offen.
Details: [zentrale Hardware-Abnahme](../development/public-v1-final-hardware-acceptance.md#stv17--yavdr-web-praxisabnahme-17112026).

Der frühere ST.V1.7-Zwischenstand ist im [Original](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/planning/mld-searchtimer-public-v1-roadmap.md) erhalten; die damalige Beschränkung auf inaktive Suchtext-Updates ist nicht die aktuelle Fachgrenze.

## Ziel und verbindliche Architektur

Ein Benutzer erstellt aktiv oder inaktiv dieselbe vollständige epgsearch-Regel über
`POST /api/v1/search-timers`, unabhängig davon, ob Browser, MLD, yaVDR oder
ein autorisierter Device-Client aufruft. Browser- und Device-Authentifizierung
bleiben verschieden; Berechtigungsprüfung, fachliche Validierung, Operation,
Idempotenz, ein einziger RESTfulAPI-Writer und vollständiger Provider-Readback
bleiben gemeinsame Produktionsautorität. Unsichere/unklare Ergebnisse führen
nie zum automatischen zweiten CREATE. Kein weiterer produktiver Legacy-CREATE.

## Aktueller fachlicher Arbeitsstand

- ST.V1: ein Public-v1-Schreibpfad mit vorhandenen Actor-/Backend-Grants, Operation/Idempotenz, regulärem epgsearch und autoritativem Readback. Keine neue CAS-Patchpflicht oder zweite API. Aktueller [SearchTimer-Vertrag](../../api/search-timers.md).
- MLD.F1–3: Boolean-Readback, getrennte Such-/Wiederholungsfelder und vollständige Feldbearbeitung im bestehenden UPDATE-Pfad.
- MLD.F4–5: gemeinsamer CREATE-/UPDATE-Editor, explizite Feld-Differenzen, getrennte Preview-/Operationsanzeigen, SSE und backendgebundene Kataloge.
- MLD.F6–8: EPG-Seiten/Name/Logo, Remote-Overlay-SSE, einmaliger Übergang nach erfolgreicher First-Admin-Anlage und Anmeldung. Normale Logins bleiben vom First-Admin-Reload getrennt.
- MLD.F9: früherer Integrationskandidat und seine Testergebnisse sind im Original archiviert. Keine Wiederaufnahme des alten Branches als Installationsquelle.

F1–F7 der übergeordneten API-v1-Entwicklung sind abgeschlossen. Noch unbelegte Spezialfälle, MLD-/Device-Realtests und die gemeinsame F8-Abnahme verbleiben in der [zentralen Abnahmematrix](../development/public-v1-final-hardware-acceptance.md). MLD-Rezept und Paketstatus: [First Run](../../packaging/mld66/README-first-run.md). Keine neue Abnahmephase und keine Wiederholung bestätigter Aktionen.

## MLD-Rückmeldung skippy – 27.12.2026 (offene Fehler und Erweiterung)

**Priorität hoch – CREATE-Fehler im bestehenden ST.V1/MLD.F1–5-Pfad:** Skippy meldet wiederholt `outcome_unknown`; die Regel ist teilweise tatsächlich vorhanden, teilweise nicht. Kein zweiter CREATE, kein neuer Schreibpfad, kein Wiederöffnen der abgeschlossenen F1–F7-Phasen. Quellprüfung auf `e4db03013b5825ffd916e2392ddc287b700a6c1d`, RESTfulAPI-Vergleich am Fork-Stand `79b37d60255f74d26500e2136761f446fd383c1c`; installierte MLD-Pluginversion und Originalvorgang sind nicht belegt.

- [core/vdr/src/SearchTimerCommandExecutorMethods.inc:7–46](https://github.com/hotzenplotz5/vdr-suite/blob/e4db03013b5825ffd916e2392ddc287b700a6c1d/core/vdr/src/SearchTimerCommandExecutorMethods.inc#L7-L46) sendet genau einen POST an /searchtimers und akzeptiert HTTP 200; [RESTfulAPI searchtimers.cpp:90–109](https://github.com/hotzenplotz5/vdr-plugin-restfulapi/blob/79b37d60255f74d26500e2136761f446fd383c1c/searchtimers.cpp#L90-L109) meldet bei erfolgreichem Save „OK, Id:…“, bei Fehler einen anderen Status. [RESTfulAPI epgsearch.cpp:731–766](https://github.com/hotzenplotz5/vdr-plugin-restfulapi/blob/79b37d60255f74d26500e2136761f446fd383c1c/epgsearch.cpp#L731-L766) liest über Epgsearch-services-v1.0/SearchTimerList und schreibt neue Regeln über AddSearchTimer. Das ist der reguläre epgsearch-Pfad, nicht native CAS.
- [core/vdr/src/SearchTimerCreateDispatchService.cpp:218–275](https://github.com/hotzenplotz5/vdr-suite/blob/e4db03013b5825ffd916e2392ddc287b700a6c1d/core/vdr/src/SearchTimerCreateDispatchService.cpp#L218-L275) erfasst die vollständige Vorher-Liste und verbraucht die dauerhafte Einmal-Transition. [core/vdr/src/SearchTimerCreateDispatchService.cpp:277–346](https://github.com/hotzenplotz5/vdr-suite/blob/e4db03013b5825ffd916e2392ddc287b700a6c1d/core/vdr/src/SearchTimerCreateDispatchService.cpp#L277-L346) setzt UNKNOWN auch bei HTTP-Fehler/Exception, fehlender oder mehrdeutiger Nachher-Liste, abweichender ID oder Optionsabweichung; [core/vdr/src/SearchTimerCreateDispatchService.cpp:348–369](https://github.com/hotzenplotz5/vdr-suite/blob/e4db03013b5825ffd916e2392ddc287b700a6c1d/core/vdr/src/SearchTimerCreateDispatchService.cpp#L348-L369) zusätzlich bei Generations-/Persistenzproblemen. Die Statusabfrage im Browser meldet genau diesen Zustand und startet keinen neuen Auftrag ([web/frontend/modules/searchtimers.js:1469–1507](https://github.com/hotzenplotz5/vdr-suite/blob/e4db03013b5825ffd916e2392ddc287b700a6c1d/web/frontend/modules/searchtimers.js#L1469-L1507)).
- **Stock-epgsearch-Gegenprüfung:** [services.c:41–69](https://github.com/vdr-projects/vdr-plugin-epgsearch/blob/8e3eabe2da4369a09c53644b6315ec80d9a0a54e/services.c#L41-L69) (Upstream master, nicht als MLD-Paketversion nachgewiesen) bestätigt: SearchTimerList serialisiert die Regeln unter Listenlock; AddSearchTimer parst die Einstellungen, vergibt eine ID, fügt die Regel ein, ruft Save auf und gibt die ID zurück, oder -1 bei Parse-Fehler. Das Save-Ergebnis wird hier nicht ausgewertet; die ID wird vor dem Listenlock ermittelt. Damit belegt eine positive ID allein weder dauerhafte Speicherung noch konkurrenzfreie Anlage; mögliche Randfälle gezielt prüfen, keine Patches als Voraussetzung einführen. Skippys konkreter Fall bleibt ohne Hostevidenz offen.
- **Konkrete Roundtrip-Differenz:** Suite sendet blacklist_ids unabhängig vom blacklist_mode und allowed_repeats unabhängig von avoid_repeats ([core/vdr/src/SearchTimerRestfulApiBodyBuilder.inc:65–84](https://github.com/hotzenplotz5/vdr-suite/blob/e4db03013b5825ffd916e2392ddc287b700a6c1d/core/vdr/src/SearchTimerRestfulApiBodyBuilder.inc#L65-L84)); RESTfulAPI übernimmt IDs nur im Auswahlmodus 1 ([RESTfulAPI epgsearch.cpp:238–255](https://github.com/hotzenplotz5/vdr-plugin-restfulapi/blob/79b37d60255f74d26500e2136761f446fd383c1c/epgsearch.cpp#L238-L255)) und allowed_repeats nur bei aktivem Wiederholungsschutz ([RESTfulAPI epgsearch.cpp:319–326](https://github.com/hotzenplotz5/vdr-plugin-restfulapi/blob/79b37d60255f74d26500e2136761f446fd383c1c/epgsearch.cpp#L319-L326)). Die native Textserialisierung schreibt Blacklist-IDs ebenfalls nur im Auswahlmodus ([RESTfulAPI epgsearch.cpp:609–621](https://github.com/hotzenplotz5/vdr-plugin-restfulapi/blob/79b37d60255f74d26500e2136761f446fd383c1c/epgsearch.cpp#L609-L621)). Suite vergleicht diese Werte dennoch bedingungslos ([core/vdr/src/SearchTimerCreateDispatchService.cpp:107–118](https://github.com/hotzenplotz5/vdr-suite/blob/e4db03013b5825ffd916e2392ddc287b700a6c1d/core/vdr/src/SearchTimerCreateDispatchService.cpp#L107-L118)). Somit kann ein erfolgreicher CREATE mit inaktiven/normalisierten Nebenwerten als UNKNOWN enden. Der vorhandene Browser-Test fordert sogar mode 2 mit IDs 4/5 ([web/frontend/tests/test_searchtimer_workflows_runtime.js:608–667](https://github.com/hotzenplotz5/vdr-suite/blob/e4db03013b5825ffd916e2392ddc287b700a6c1d/web/frontend/tests/test_searchtimer_workflows_runtime.js#L608-L667)), ohne realen Provider-Roundtrip.
- **Weitere nachgewiesene Vertragslücke:** Gültigkeitsgrenzen werden als Strings bei use_as_searchtimer=0/1 geschickt ([core/vdr/src/SearchTimerRestfulApiBodyBuilder.inc:96–111](https://github.com/hotzenplotz5/vdr-suite/blob/e4db03013b5825ffd916e2392ddc287b700a6c1d/core/vdr/src/SearchTimerRestfulApiBodyBuilder.inc#L96-L111)); der Provider verarbeitet Grenzen nur im Modus 2 als Unix-Zeit ([RESTfulAPI epgsearch.cpp:278–294](https://github.com/hotzenplotz5/vdr-plugin-restfulapi/blob/79b37d60255f74d26500e2136761f446fd383c1c/epgsearch.cpp#L278-L294)), serialisiert numerische Zeitwerte ([RESTfulAPI epgsearch.cpp:39–41](https://github.com/hotzenplotz5/vdr-plugin-restfulapi/blob/79b37d60255f74d26500e2136761f446fd383c1c/epgsearch.cpp#L39-L41)); der Suite-Mapper liest sie ausschließlich als Strings ([core/vdr/src/RestfulApiSearchTimerMapper.cpp:113–137](https://github.com/hotzenplotz5/vdr-suite/blob/e4db03013b5825ffd916e2392ddc287b700a6c1d/core/vdr/src/RestfulApiSearchTimerMapper.cpp#L113-L137), [core/vdr/src/RestfulApiSearchTimerMapper.cpp:486–491](https://github.com/hotzenplotz5/vdr-suite/blob/e4db03013b5825ffd916e2392ddc287b700a6c1d/core/vdr/src/RestfulApiSearchTimerMapper.cpp#L486-L491)). Eine nichtleere Zeitangabe kann daher verloren gehen und der exakte Vergleich fehlschlagen. Keine falsche Erfolgsmeldung; wirksame vs. unwirksame Felder und Provider-Normalisierung fachlich korrekt behandeln.
- **Nächster Fix:** Konkrete gespeicherte CREATE-Operation mit zugehöriger Anfrage, HTTP-Resultat, Vor-/Nachher-Katalog und Generation korrelieren; nicht erneut anlegen. Den tatsächlich wirksamen Provider-Vertrag feldweise prüfen, insbesondere die obigen Abweichungen sowie bedingte Felder, native Defaults und FTA-Kanalmodus (Provider verlangt channels auch bei Modus 3, [RESTfulAPI epgsearch.cpp:209–223](https://github.com/hotzenplotz5/vdr-plugin-restfulapi/blob/79b37d60255f74d26500e2136761f446fd383c1c/epgsearch.cpp#L209-L223)). Unterschiede pro Feld datenschutzgerecht im vorhandenen Ergebnis-/Auditpfad diagnostizierbar machen. Tests: bestehende Mapper-/Dispatcher-Regressionen mit realistischen vollständigen Provider-JSONs und negativen Fällen erweitern, aktiven/inaktiven CREATE samt normalisierten ausgeschalteten Optionen sowie eindeutige ID, echte Nichtanlage, konkurrierende Anlage und Erhalt der Einmal-Ausführung abdecken. [core/vdr/tests/test_search_timer_create_dispatch_service.cpp:285–351](https://github.com/hotzenplotz5/vdr-suite/blob/e4db03013b5825ffd916e2392ddc287b700a6c1d/core/vdr/tests/test_search_timer_create_dispatch_service.cpp#L285-L351) testet bereits synthetischen Boolean-Readback und echte Abweichungen; kein Ersatz für reale MLD-Abnahme. Skippys konkreter Fehler bleibt ohne Operationsevidenz NOT_VERIFIED; hier keine Produktcodeänderung.
  **Source-Fix 27.12.:** Der bestehende einmalige CREATE-Dispatcher vergleicht Blacklist-IDs nur im Auswahlmodus 1, allowed_repeats nur bei aktivem Wiederholungsschutz und Extended-EPG-Liste nur bei aktivem Extended-EPG. Echte Abweichungen wirksamer Werte sowie ID-/Generation-/Inventar-Prüfungen bleiben unverändert. Stock-RESTfulAPI-Einzelkanalreadback ohne gültigen Max-Endpunkt wird nur bei identischen angeforderten Grenzen akzeptiert; FTA erhält bei leerem channels den nativen Platzhalter 0. Der LIST-Mapper erhält Unix-Zeitwerte auch bei numerischem JSON, ohne int32-Verengung; 0 bleibt unbegrenzt. **Ergänzung:** Zeitlich begrenzter aktiver CREATE mit positiven, vom RESTfulAPI-Integerformat darstellbaren Unix-Sekunden nutzt jetzt den nativen Modus 2 (bestehender Stock-UPDATE-Vertrag in `core/agent/include/EpgsearchStockRule.h`); ein unbefristetes Ende wird als 0 gesendet. Der Readback akzeptiert nur äquivalente numerische Grenzen einschließlich führender Nullen und 0/leer. HTTP-Writer und direkter Vergleichstest PASS, echte abweichende Grenzen bleiben UNKNOWN. **Noch offen:** Freitext-/Kalenderdatumswerte benötigen einen eindeutig belegten Zeit-/Zeitzonen-Vertrag; außerhalb des vorhandenen numerischen Providerformats keine neue Interpretation, kein falsches Erfolgsversprechen. Keine neue API oder Eingabesperre. Weitere konkrete MLD-Fälle anhand vorhandener Operationsevidenz prüfen. Lokale fokussierte Mapper- und HTTP-Writer-Tests PASS, direkter Test der produktiven Vergleichsfunktion PASS; vollständiger SQLite-Dispatcher-Test lokal mangels sqlite3-Entwicklungsheader nicht ausführbar (CI/yaVDR separat). REAL-MLD/yaVDR NOT_VERIFIED.
  **CI-Nachtrag 27.12.:** [VDR-Suite CI #14328, fast-regression-test](https://github.com/hotzenplotz5/vdr-suite/actions/runs/52116591544/job/161151610995) auf `8f47ecd2fce1c5656a60f73b9c3c5dc3faf2e0d1`: vollständiger SQLite-Dispatcher `SearchTimer CREATE one-shot dispatch: PASS (mock only)`, auch native CAS PASS. Gesamtworkflow rot wegen separatem Frontend-Test `test_phase66_home_shell_composition.js:164` (IPTV/Home-Reihenfolge), nicht wegen SearchTimer. Dispatcher, Mapper, Body-Builder und Dispatcher-Test auf `9ebbba2b222f9cb56b60c70def3d4f4186bee528` blob-identisch; keine erneute C++-Kompilierung. Weitere Änderungen erst bei konkretem abweichenden MLD-Readback oder belegtem Datumsvertrag.
- **Alternative epgd-Serientimerverwaltung (Erweiterung, getrennt vom CREATE-Fix):** Vor Implementierung epgd/ePGd-Web-/Plugin-Schreib-/Leseverträge, vorhandene Regeln und native IDs, Backend-Erkennung, Trigger und Konfliktverhalten prüfen; Anlegen/Lesen/Bearbeiten/Aktivieren/Löschen bestehender epgd-Regeln über die vorhandene SearchTimer-Domäne statt paralleler Pflege. Reguläres epgsearch bleibt unterstützt. Keine doppelte Automatisierung, kein stiller Providerwechsel, keine zweite Public API. Die IPTV.6f-Untersuchung ist ein Anknüpfungspunkt für EPG-Import, kein Beleg für Serientimer-CRUD. **Maintainer-Entscheidung 28.12.2026:** als Roadmap-Aufgabe belassen; spätere Implementierung durch Claude, keine Umsetzung in diesem Slice.
- **MLD.F7 erneut offen (Remote-Overlay):** „Live-TV-Status nicht verfügbar / Jetzt: nicht verfügbar / live channel is not present in the Suite snapshot“. Aktuellen nativen Live-Kanal, Snapshot-/Provider-Zuordnung und SSE bei Start/Kanalwechsel nachvollziehen; keinen falschen Sender anzeigen, Fernbedienung unabhängig von der Statusanzeige nutzbar lassen. Reale MLD- und unveränderte yaVDR-Regression; keine neue Polling-Schleife. Screenshot endet vor vollständiger Beschreibung, weitere Anforderungen nicht unterstellen. **Source-Fix 28.12.2026:** `LiveOverlay.cpp:163–175` am Quellstand `ff84bec838f960893d637f046c1ff79749d740c8` beendet die Projektion bei fehlender exakter ID im Suite-Cache, obwohl `RestfulApiLiveChannelStateProvider` einen nativen Kanal gemeldet hat. Der aktuelle Provider-Fork `79b37d60255f74d26500e2136761f446fd383c1c` serialisiert die native Live-ID ausschließlich bei Live-Wiedergabe ([info.cpp:75–105](https://github.com/hotzenplotz5/vdr-plugin-restfulapi/blob/79b37d60255f74d26500e2136761f446fd383c1c/info.cpp#L75-L105)) und unterstützt den Kanalabruf anhand derselben ID ([channels.cpp:129–156](https://github.com/hotzenplotz5/vdr-plugin-restfulapi/blob/79b37d60255f74d26500e2136761f446fd383c1c/channels.cpp#L129-L156)). Tatsächlicher Grund, warum die ID auf Skippys MLD-Host fehlte, noch nicht nachgewiesen. Der Provider liest nur den top-level Live-Kanal, bei fehlender Snapshot-ID gezielt `/channels/<id>.json`; akzeptiert ausschließlich genau eine Antwort mit identischer ID. `LiveOverlayService` nutzt diese nativen Details nur für die Projektion und bestehendes Now/Next, ändert den Snapshot nicht. Im Deferred-Pfad wird das backendgebundene Inventar im Serial Owner kopiert; beide HTTP-Reads bleiben im Providerworker. Bekannter Kanal weiterhin genau ein Request, kein neues Polling, keine Remote-Aktionssperre. Bestehende Status-/Kanaländerungen publizieren bereits `liveOverlay` (SnapshotChangeFeedService.cpp:78–83). Fokussierte Tests `test-live-overlay`, `test-live-overlay-change-feed`, `test-live-remote-api-runtime` PASS einschließlich fehlendem Kanal, synchron/deferred, Kanalwechsel, fremder ID und Wiedergabe ohne Live-Kanal. Reale MLD-/yaVDR-Abnahme weiterhin offen; kein Daemon-Build.

## Historische Implementierungsnachweise

Die nachfolgenden ursprünglichen Überschriften erhalten bestehende Abschnittslinks. Alle ursprünglichen Feldmatrizen, Testzahlen, SHAs und Entscheidungen bleiben vollständig im [unveränderten Original](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/planning/mld-searchtimer-public-v1-roadmap.md); frühere offene Status sind historische Checkpoints.

## ST.V1.0 – Inventur und Feldmatrix

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/planning/mld-searchtimer-public-v1-roadmap.md#L35-L65).

## Umsetzungsslices mit Abnahme

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/planning/mld-searchtimer-public-v1-roadmap.md#L66-L101).

## Abnahmekriterien

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/planning/mld-searchtimer-public-v1-roadmap.md#L102-L109).

## Verifikationsstand

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/planning/mld-searchtimer-public-v1-roadmap.md#L110-L118).

### ST.V1.0 – Feldmatrix des tatsächlichen Quellpfads (52 wirksame Felder)

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/planning/mld-searchtimer-public-v1-roadmap.md#L119-L179).

### Tatsächlicher Implementierungsstand (source-only, 10.11.2026)

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/planning/mld-searchtimer-public-v1-roadmap.md#L180-L199).

### ST.V1 – Nachprüfung und gezielte Korrekturen (10.11.2026)

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/planning/mld-searchtimer-public-v1-roadmap.md#L200-L267).

## ST.V1 – Konsolidierung und Übergabe nach Chat-Wechsel (11.11.2026)

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/planning/mld-searchtimer-public-v1-roadmap.md#L268-L279).

### Cross-Repository-Inventur (Quellstand, kein Hardware-PASS)

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/planning/mld-searchtimer-public-v1-roadmap.md#L280-L298).

### Priorisierte Restarbeiten (keine neue Phase und keine Parallel-API)

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/planning/mld-searchtimer-public-v1-roadmap.md#L299-L339).

## ST.V1 – Post-Merge-Nachweis auf `main` (16.11.2026)

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/planning/mld-searchtimer-public-v1-roadmap.md#L340-L350).

## MLD.F1 – CREATE-Readback: RESTfulAPI-Boolean-Abbildung (18.11.2026)

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/planning/mld-searchtimer-public-v1-roadmap.md#L351-L372).

## MLD.F2 – Unabhängige Suchfelder und Wiederholungsvergleich (18.11.2026)

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/planning/mld-searchtimer-public-v1-roadmap.md#L373-L396).

## MLD.F3 – vollständige Feldbearbeitung über den bestehenden UPDATE-Pfad

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/planning/mld-searchtimer-public-v1-roadmap.md#L397-L423).

## MLD.F4 – Gemeinsame grafische Web-Maske für CREATE und UPDATE

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/planning/mld-searchtimer-public-v1-roadmap.md#L424-L448).

## MLD.F5 – Verbleibende Bedienkorrekturen im Suchtimer-Webfrontend

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/planning/mld-searchtimer-public-v1-roadmap.md#L449-L478).

## MLD.F6 – EPG-Zeitleiste und Sendernamen

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/planning/mld-searchtimer-public-v1-roadmap.md#L479-L510).

## MLD.F7 – Live-TV-Status der Web-Fernbedienung

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/planning/mld-searchtimer-public-v1-roadmap.md#L511-L516).

## MLD.F8 – Automatischer Übergang nach First-Admin-Ersteinrichtung

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/planning/mld-searchtimer-public-v1-roadmap.md#L517-L522).

## MLD.F9 – Gemeinsamer Integrationskandidat MLD / yaVDR

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/planning/mld-searchtimer-public-v1-roadmap.md#L523-L528).
