# Public API v1 – einmalige End-to-End-Abnahme am realen VDR

**Integration 04.12.2026:** PR [#563](https://github.com/hotzenplotz5/vdr-suite/pull/563) ist nach Betreiberfreigabe auf `main` integriert (`e298a7059cc60dd53af0a04e78db0460ec9a8a28`), einschließlich der neun zusätzlichen ADDON-SIM-/Media-Tools-/MLD-Commits. Der alte Draft-Branch ist gelöscht. Weiterarbeit und F8 nur auf `main`. Alle datierten PASS-Nachweise unten bleiben in ihrem geprüften Umfang erhalten; frühere Draft-/CI-OFFEN-Angaben sind historische Checkpoints, kein neuer Testauftrag. Source-Merge und Dokumentationsaktualisierung sind kein Installations- oder finaler Hardware-PASS. Verbleibend ausschließlich der tatsächliche Delta-Umfang gemäß F8, dokumentarischer Vertragsabgleich und Releaseentscheidung. [CURRENT](../CURRENT.md) führt den aktuellen operativen Status; [API guide](../../api/README.md) den Entwicklervertrag. Keine neuen Gates oder Freigaben durch diesen Eintrag.

**Architekturentscheidung 17.11.2026 (Betreiber):** Reguläres epgsearch ist die produktive Basis. Keine epgsearch-Patches oder gepatchte ABI als Installations- oder Freigabevoraussetzung. CREATE/LIST über RESTfulAPI; VERSION/UPDATE/ACTIVATE/DEACTIVATE/DELETE verwenden die vorhandenen Standard-SVDRP-Befehle intern. SQLite-Operationsreservierung, Idempotenz, ETag, Autorisierung und Readback bleiben; native epgsearch-lock-atomare CAS oder persistierte native Generationen werden nicht versprochen. Externe konkurrierende Änderungen zwischen Lesen und Schreiben sowie identische Löschung/Neuanlage zwischen Beobachtungen sind nicht vollständig erkennbar. Historische native-CAS-Abnahmeforderungen sind damit aufgehoben. Ursprünglicher Source-Kandidat `eaa8ab6e122fbb8723456df091b6a57a12311653`; aktueller installierter und im yaVDR-Webfrontend getesteter Code-Kandidat `b5ae3cc27cb25f6950e641781060a1b5a68f510d` (17.11.2026).

**Status: VORBEREITET – REAL-VDR-Nachweise einschließlich SearchTimer-Browser-Verwaltung auf yaVDR vorhanden; GEMEINSAME RELEASE-ENDABNAHME NICHT AUSGEFÜHRT.**

**Verbindliche Arbeitsregel (22.10.2026):** Erst die gesamte API-v1-Implementierung vollständig integrieren, dann **eine gemeinsame, nachvollziehbare Endabnahme am echten VDR**. Keine separaten, wiederholten Hardware-Slices je API-Funktion. Automatische Source-CI bei Commits ersetzt die Endabnahme nicht. Eine neue Änderung nach Abnahme erfordert nur die betroffenen Regressionen und die zentralen Pflichtprüfungen, nicht einen Neustart der gesamten Entwicklung.

Diese Checkliste ist der **einzige operative Hardware-Abnahmeplan** für API v1. Bestehende fachliche ADRs, OpenAPI und `docs/CURRENT.md` bleiben Vertrags- bzw. Statusquellen; bei Abweichung den offenen Punkt hier notieren, keine zweite parallele Checkliste anlegen.

## Gemeinsamer API-v1-Kandidat – Installationsnachweis 02.12.2026

**INSTALLATION: PASS (14:08:43 MEZ, Betreiber-Terminal); REAL-VDR-Funktionsabnahme läuft an, keine Releasefreigabe.**

Installierter Produkt-SHA `248e0219145e6cc65be17699f8dfbb9932720518` (Draft PR [#563](https://github.com/hotzenplotz5/vdr-suite/pull/563)), vorheriger installierter main-SHA `c9f0de6e4cb9a75c666b24a627de0e6f87421c95`. VDR 2.8.3-0yavdr0~resolute. Der Betreiber meldet `API_V1_INSTALLATION=PASS`, `RUNTIME_DEPLOYMENT_MATCH=YES`, `SUITEBRIDGE_INSTALLATION=PASS` und `DB_BACKUP=NOT_REQUIRED_AFTER_REVIEW`. Der Installationsblock prüfte den laufenden Daemon gegen die installierte Binärdatei, die SuiteBridge-Datei gegen den Stage sowie das geladene Plugin gegen den vom Host ermittelten ABI-Pfad.

**DB-Review:** Der Installer meldete ausschließlich `core/timers/src/NativeTimerCreateAdmissionService.cpp` wegen drei zusätzlicher ensureSchema-Aufrufe im manuellen Timer-CREATE-Pfad. Die Implementierungen in TimerIntentRepository, TimerAssignmentRepository und MutationOperationRepository sind zwischen den beiden SHAs byteidentisch und werden bereits beim Start des vorherigen Daemons ausgeführt. Keine neue Schemaänderung durch diesen Befund; kein Backup für diesen Übergang erforderlich. Keine allgemeine Freigabe für spätere Schemaänderungen.

**Exakte Source-CI: 7/7 erfolgreich:** [VDR-Suite CI #13759 / 46874933295](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46874933295), [Recording R2 Candidate #3279 / 46874933322](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46874933322), [R2 Public-v1 Recording + Genre #3320 / 46874933276](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46874933276), [VIDAA Device #3301 / 46874933381](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46874933381), [Public API v1 Acceptance Runner #449 / 46874933329](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46874933329), [Experimental SuiteBridge Package #1754 / 46874933286](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46874933286), [Native Timer Preview #853 / 46874933389](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46874933389).

**Beobachteter Start:** 344 Sender, nativer Aufnahmeroot `/srv/vdr/video` aus SuiteBridge VPATH, Recording-Browse-Warmup `warmed=true, elapsedMs=212`, HTTP-Listener-Runtime initialisiert, eingebetteter SuiteBridge-Agent gestartet. Die 212 ms sind ein interner Warmup-Wert, keine Browser-Ladezeit. Legacy SearchTimer CREATE/UPDATE/DELETE ist laut Startlog deaktiviert zugunsten Public API v1. Meldungen `embedded backend lifecycle unavailable: backend=default` und `NATIVE_MODIFY_RECONCILE stage=outcome_application status=4` bleiben Beobachtungen zur gezielten Funktionsprüfung; kein neuer bestätigter Fehler oder Reconciliation-Erfolg daraus ableitbar.

**Offene Nacharbeiten:** Im Betreiber-Build GCC 15 zwei Warnungen: fehlender expliziter `HbbtvPresentationChanged`-Fall in SnapshotRefreshPlanner.cpp sowie deprecated `std::wstring_convert` in GenreBrowserApiRuntime.cpp. Keine Warnungsunterdrückung; erst nach dem laufenden Hardware-Test die Korrekturen und betroffenen Regressionen prüfen.

**Home-Abnahme, 02.12.2026, 14:27–14:28 MEZ — TEILPASS / Performance offen:** Betreiber-Screenshots am installierten Produkt-SHA `248e0219145e6cc65be17699f8dfbb9932720518`: Live-Hero, Jetzt/Danach, EPG-Cover, Bilder und Bestandszahlen (1123 Aufnahmen / 344 Kanäle / 0 Timer) zuerst sichtbar. Nach Betreiberangabe ca. 20 Sekunden später sind Weiterschauen (5 Karten mit Fortschritt und Postern), Serien (sichtbare Cover und Staffel-/Folgenanzahlen) und Neu aufgenommen (sichtbare Cover) nachgeladen. Filme, Genre-/Ordner-Reihen sind auch auf dem zweiten Screenshot nicht sichtbar; Ursache und tatsächlicher vollständiger Endzustand noch offen. Fanart/Personendetails und Wiedergabe nicht durch diese Screenshots bestätigt. Frühe Shell-Reaktion darf nicht als vollständiger Home-Performance-PASS gewertet werden. Keine exakten Request-Laufzeiten aus Screenshots ableitbar. Browser-Netzwerk-Timing der vorhandenen Public-v1-Home-/Genre-/Folder-/Resume-Pfade gegen den installierten Kandidaten erheben, vor einer Änderung die blockierende Schicht lokalisieren. Kein neuer Produktbuild und keine Änderung der Lade- oder Berechtigungsregeln durch diese Dokumentation.

**Home-Performance-Korrektur – Installationsnachweis 02.12.2026, 20:10 MEZ:** Betreiber meldet `API_V1_PERFORMANCE_UPDATE=PASS` und `SOURCE_SHA=73731707d0e2041ae857853adf8876737ae655fa`. Daemon-only-Update auf den CI-geprüften Kandidaten mit gebündelter Genre-Inventarauflösung ([c69100b](https://github.com/hotzenplotz5/vdr-suite/commit/c69100b152bb15d99e1b39bfdc5d70e28bf8c052)) und seitenweiser öffentlicher Aufnahme-ID-Auflösung ([7373170](https://github.com/hotzenplotz5/vdr-suite/commit/73731707d0e2041ae857853adf8876737ae655fa)). Kein erneuter SuiteBridge-/Frontend-Build erforderlich. Die bestehende ID-Zuordnung bleibt erhalten. Die exakten sieben CI-Läufe für diesen Produkt-SHA waren erfolgreich: [VDR-Suite CI #13765 / 46901086400](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46901086400), [Recording + Genre #3326 / 46901086408](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46901086408), [Recording R2 #3285 / 46901086396](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46901086396), [SuiteBridge #1760 / 46901092243](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46901092243), [API-v1 Acceptance #453 / 46901086549](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46901086549), [VIDAA #3307 / 46901086372](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46901086372), [Native Timer #859 / 46901086487](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46901086487). Startlog: Daemon PID 3186, HTTP-Listener 0.0.0.0:18080, Recording-Warmup ab 20:10:30, RESTfulAPI GET /recordings.json HTTP 200 nach 1750 ms mit 4259317 Bytes. Dies ist Provider-Transportzeit beim Warmup, nicht Browser-Home-Latenz oder Abschluss des Warmups. Drei HEVC-Stage-Recovery-Meldungen mit `private_review_not_found_for_operation` beobachtet; keine Aussage über deren Einfluss auf Home und keine Wiederholung oder Änderung dieser Operationen. Die ursprüngliche ca. 20-s-Verzögerung ist noch nicht nachweislich behoben. Nächster Nachweis: vorhandene Browser-Performance-Diagnose, normaler Home-Reload ohne Artwork-Cache-Löschung, JSON-Export; vollständige sichtbare Reihen und tatsächliche Laufzeiten prüfen. Die beiden Compilerwarnungen bleiben offen. Installations-PASS ist keine vollständige Funktions-/Performance-Abnahme.

**Home mobil, 02.12.2026, 20:18 MEZ:** Auf installiertem Produkt-SHA `73731707d0e2041ae857853adf8876737ae655fa` sind Serien, Aufnahmeordner, Genre (Historie), Filme der letzten 5 Jahre, Zuletzt angesehen, Weiterschauen und Bilder sichtbar. Screenshots zeigen zunächst fehlende Cover bzw. Platzhalter in Weiterschauen, Neu aufgenommen, Historie, Filme und Zuletzt angesehen, während Serien und die aufgeklappte Western-Ordnerreihe Poster anzeigen. Betreiber präzisiert, dass die Cover sehr langsam nachkommen. Keine bestätigte dauerhafte Artwork-Abwesenheit; keine exakte Latenz oder HTTP-Fehlerquote aus Screenshots ableitbar. Kein Löschen der Bildbestände oder Caches. Codebefund: Film-Homepfad überspringt die vorhandene native Card-Summary-Abfrage; Public-v1 Cache-Artwork-GET führt nach bereits autorisierter und erneut gebundener Aufnahmeauflösung eine zweite allgemeine Artwork-Index-Auflösung aus. Korrekturen nutzen den vorhandenen seitenweisen Summary-Read auch für Filme und denselben validierten lokalen Bildleser direkt mit der bereits aufgelösten Recording-Artwork-Membership. Tatsächlicher Effekt muss am Host gemessen werden.

**Artwork-Read-Pfad, Codeanalyse:** Public-v1 Artwork-GET läuft bis zur Bilddateiauflösung synchron im bestehenden HTTP-Listener; erst Preview-Umwandlung und Antwortausgabe werden an den vorhandenen Bildworker übergeben. Vollständige native Metadatenabfrage lädt zusätzlich Beschreibung, Genres, Länder, Netzwerke und sämtliche Personen. Für Bildabruf nur persistierte bevorzugte Grafik, Galerie und erforderliche Personenbild-Ordinale lesen (3 statt 7 native SQL-SELECTs); für History-Poster ohne Personenbilder 2 SELECTs. Vorhandene read-only Profile-Abfrage bisher korreliertes EXISTS über gesamten Profilbestand; nun indizierter Join ausgehend von der konkreten Assignment-ID, unveränderte Profile und bestehende Zugriffskontrolle. Native History-Poster können bei fehlendem Preferred-Bild die vorhandene Portrait-Galerie nutzen. Kein neuer Cache, keine Polling-Änderung, keine neuen Berechtigungen. Der Codebefund erklärt zusätzliche Arbeit, beweist aber nicht die gesamte gemessene Home-Latenz. Host-Messung mit vorhandener Browser-Diagnose bleibt erforderlich.

**Artwork-Update – Installationsnachweis 02.12.2026, 21:21 MEZ:** Betreiber meldet `API_V1_ARTWORK_UPDATE=PASS`, `SOURCE_SHA=ed8fd78e31cc1b31bb5e8f8d7aadb684fbf83c15`. Daemon-only-Installation erfolgreich, PID 10105, HTTP-Listener 0.0.0.0:18080, Recording-Warmup ab 21:21:38, RESTfulAPI GET /recordings.json HTTP 200 nach 1598 ms mit 4259317 Bytes. Drei bereits bekannte HEVC-Stage-Recovery-Meldungen unverändert beobachtet. Vollständige Home-/Artwork-Performance noch offen. CI für den installierten SHA: sechs Workflows erfolgreich, [VDR-Suite CI #13769 / 46960288717](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46960288717) rot ausschließlich durch SQLite-Architekturgrenze im neu ergänzten Repository-Test ([architecture-check / 143746061916](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46960288717/job/143746061916)). SQL-Zähltest in bereits registrierten SQLite-Vertragstest verschoben, Funktionsassertionen erhalten. Keine Änderung der Architekturregeln oder des installierten Produktcodes; kein erneuter Daemon-Build wegen dieser Test-/Dokumentationskorrektur. CI des Nachfolgers separat nachweisen.

**Home-Rückmeldung 02.12.2026, 21:44 MEZ:** Auf dem installierten Produkt-SHA `ed8fd78e31cc1b31bb5e8f8d7aadb684fbf83c15` zeigt der Betreiber erneut "No Artwork" bei Frida (Cover auf dem früheren Desktop-Screenshot vorhanden), London Town und The Doors; Rom-Episode zeigt Poster. Noch kein Performance-/Artwork-PASS. Vergleich des tatsächlich benutzten Public-v1-Snapshot-Pfades (client-api.js) mit dem bestehenden PWA-Cache-Owner: Server liefert bereits den bestehenden Home-Recording-/EPG-Scope für GET /api/v1/backends/{backend}/snapshot, aber der Service Worker erkannte nur /api/backends/{backend}/snapshot für Proof-Admission, Proof-Kinds und Snapshot-Timing. Wiederherstellung derselben vorhandenen Proof-Verarbeitung für den Public-v1-Snapshot, ohne neues Cache-Format, neue Berechtigungen, verlängerte Gültigkeit oder zusätzliche HTTP-Abfragen. Bestehender Regressionstest prüft beide Installationspräfixe, warmen Recording-/EPG-Bildabruf ohne weiteren Bild-HTTP-Request und Entzug des Recording-Scope. Cache-Kaltstart durch geänderte Bild-URLs und verbleibende HTTP-Fehler/Latenzen sind separat zu messen; keine Behauptung, dass alle fehlenden Cover dadurch behoben sind. Dieser Frontend-Fix erfordert die vorhandene verwaltete Frontend-Installation, nicht erneut einen unveränderten Daemon-Build.

**Nächster Test:** Home (Artwork/Fanart, Personen, Continue Watching, Browser-Reaktion), danach geänderte Lese-/Playback-/Bearbeitungs- und Timer-Pfade gemäß Abschnitten 2–5. Historisch akzeptierte Mutationstests nicht blind wiederholen. Keine neuen Schreib-Fixtures ohne konkrete Freigabe. Dieses Protokoll dokumentiert den installierten Code-SHA; reine Dokumentationsfortschreibung ist kein neuer installierter Produktbuild.

## F8 – Betreiber-Abnahme 03.12.2026 (Home, EPG-Timer, Kanalsortierer)

**REAL-VDR / Browser: Home 11/11 und weitere Funktionsprüfungen 6/6 PASS**, vom Betreiber ausdrücklich für Produktkandidat `59205eedc5eaead5ec551838bc76dccf2d0bd03c` gemeldet. Dies ist ein funktionaler und subjektiver Bedienbarkeitsnachweis, keine quantitative Latenzmessung. Die früheren Home-/Artwork-Teilbefunde vom 02.12. sind im bestätigten Umfang überholt. Kein vollständiger Binär-/Stage-Abgleich für den 03.12. aus dieser Rückmeldung ableitbar.

- PASS: Live-Hero/laufendes TV-Programm, aktueller Bestand, Weiterschauen, zuletzt angesehen, neu aufgenommen, zufälliges Genre, Genres, Serien, Filme der letzten fünf Jahre, Aufnahmeordner/Zufallsordner, Bilder (Image-Add-on).
- PASS: Tabwechsel ohne Darstellungsfehler, zunächst Home-Rückkehr ohne unnötiges Neuladen, Aufnahmedetail-Cover, Fanart, Schauspieler und flüssige Bedienung.
- EPG-Timer: Betreiber-Screenshots zeigen den tatsächlich angelegten aktiven mareTV-Timer und den hängen gebliebenen Button „Erstelle …“. Frontend-Korrekturen [91042f6](https://github.com/hotzenplotz5/vdr-suite/commit/91042f653b0f2e49fb668a80a2b1a9a9e1d4e5af) und [dd65281](https://github.com/hotzenplotz5/vdr-suite/commit/dd652813aff865c9637cc2732af709111cbc9950) behandeln den Readback während des POST, die fehlende Statusfunktion und den DOM-Einfügefehler. Betreiber bestätigt anschließend „Ok geht👍“: **REAL-VDR / BROWSER PASS für CREATE und sichtbare Rückmeldung**. Kein weiterer Timer nur zur Wiederholung dieses Nachweises erforderlich. Keine separat erfasste Operation-/ETag-/Idempotenz-Evidenz aus diesem Browser-Test.
- Kanäle sortieren: Betreiber bestätigt ausdrücklich Funktion. **REAL-VDR / BROWSER PASS** für den beobachteten Kanalsortierer; keine Aussage über Samsung-/VIDAA-Cursor-Pagination oder Restart-Persistenz.
- Spätere Beobachtung: Bei Rückkehr aus Kanäle sortieren wurden Seriencover erneut geladen. Der spezifische Home-Rückkehrfall war deshalb zunächst offen, nicht die gesamte Home-Abnahme. [0ad2a86](https://github.com/hotzenplotz5/vdr-suite/commit/0ad2a866312159dbbfa7f6f8857142a5ad535ed4) nutzt den vorhandenen Recording-Domain-Fence bei der echten Home-Resume-Route. **CI PASS; gezielte Praxis-Nachprüfung am 03.12.2026 PASS** (Betreiber bestätigt erhaltene Seriencover; siehe ergänzende F8-Abnahme unten). Kein erneuter Test der elf übrigen Home-Bereiche. Bei tatsächlicher Recording-Invalidierung bleibt Revalidierung erforderlich.
- Der Button „VDR-Suite installieren“ ist die optionale Browser-PWA-Installation; keine Serverinstallation. Eine UI-Verlagerung wurde nicht beauftragt.

**Produkt-Source-CI für `0ad2a866312159dbbfa7f6f8857142a5ad535ed4`:** [VDR-Suite CI](https://github.com/hotzenplotz5/vdr-suite/actions/runs/47191487753) 6/6 Jobs SUCCESS, einschließlich [Frontend-Job](https://github.com/hotzenplotz5/vdr-suite/actions/runs/47191487753/job/144557904350) mit EPG-Public-v1-, Series-Reuse- und Home-Navigation-Regressionen. [Recording R2 Candidate](https://github.com/hotzenplotz5/vdr-suite/actions/runs/47191487641): beide Jobs SUCCESS (einschließlich Daemon-Build). [Recording/Genre](https://github.com/hotzenplotz5/vdr-suite/actions/runs/47191487647), [Acceptance Runner](https://github.com/hotzenplotz5/vdr-suite/actions/runs/47191487805), [VIDAA](https://github.com/hotzenplotz5/vdr-suite/actions/runs/47191487709), [Native Timer](https://github.com/hotzenplotz5/vdr-suite/actions/runs/47191487685) SUCCESS. [Experimental SuiteBridge Package](https://github.com/hotzenplotz5/vdr-suite/actions/runs/47191487744) FAILED: fünf fehlgeschlagene Jobs mit belegten Launchpad-PPA-HTTP-503/fehlenden VDR-Dev-Paketen; keine vollständige Paketfreigabe. Die nachfolgende reine Dokumentationsänderung erfordert keinen neuen Produktbuild.

**Verbleibender F8-Umfang:** Nach bestätigter Home-Rückkehr, funktionaler Browser-Playback-Abnahme und Suche/Navigation einschließlich SearchTimer-Detail/Preview (siehe unten) aus der bestehenden kumulativen Matrix ausschließlich noch nicht belegte oder tatsächlich geänderte Pfade abgleichen: noch unbelegte SearchTimer-Spezialfälle sowie neue manuelle/Weekly-/AUX-/VPS-/Konfliktfälle (F5) und Marks/Cut (F6) nur im ausdrücklich genehmigten Umfang; Device-Playback/Resume (F7) bei verfügbarem Client. Historische akzeptierte Native-Timer-, SearchTimer-CRUD- und Recording-RENAME/MOVE/DELETE-Fixtures bleiben akzeptiert. Finaler gemeinsamer Paket-/ABI-/Installationsnachweis, tatsächlich offene Fehler-/Recovery-Fälle und F8-Releaseentscheidung bleiben offen. Noch nicht vollständig abgesichert: fehlerhafte Recording-Provider-JSON-Antwort bei HTTP 200 und möglicher Race zwischen Genre-Index und Recording-Cache-Read; kein realer neuer Fehler aus diesen Befunden behauptet. Keine neue Performance-Phase, kein Redispatch historischer Unknowns, keine neue Sperre, keine neue Hardware-Mutation oder Merge-Freigabe durch diesen Eintrag.

**F8 – ergänzender Source-Befund (03.12.2026, noch keine neue Hardware-Abnahme):** Beide am Ende des vorigen Absatzes benannten Recording-Randfälle wurden im bestehenden Produktpfad untersucht. [0453aeb2](https://github.com/hotzenplotz5/vdr-suite/commit/0453aeb2914fdd2bdd269184beeed3a82997e822) unterscheidet beim autoritativen RESTfulAPI-Recording-Refresh syntaktisch ungültige, unvollständige oder ungeeignete HTTP-200-Inventarantworten von gültigen leeren Beständen. Der bestehende JSON-Syntaxvalidator und der bestehende Refresh-Fehlerpfad werden wiederverwendet; die nichtautoritative Alt-Lesemethode bleibt kompatibel. [3e217d56](https://github.com/hotzenplotz5/vdr-suite/commit/3e217d56c1b20b121d0535d31b58a99b939ee724) projiziert die Public-v1-Genre-Seite aus den bereits durch den bestehenden Genre-Index mit dem Recording-Cache verknüpften Zeilen einschließlich Dauerprovenienz und Metadaten. Die erneute Cache-Lesung nach Seitenauswahl entfällt; die konkrete Lücke zwischen diesen beiden Reads wird geschlossen, ohne neue Cache-Infrastruktur oder zusätzliche Sperre. Keine Behauptung vollständiger Snapshot-Isolation aller Index-Queries. Regressionen ergänzt; exakte Produkt-Source-CI [VDR-Suite #13821](https://github.com/hotzenplotz5/vdr-suite/actions/runs/47196446214), [Recording/Genre](https://github.com/hotzenplotz5/vdr-suite/actions/runs/47196445830), [Recording R2](https://github.com/hotzenplotz5/vdr-suite/actions/runs/47196445904) und übrige Workflows beim Dokumentationsstand noch nicht abschließend verifiziert. `REAL-VDR=NOT_VERIFIED` für diese neuen Korrekturen. Keine Installation ausgeführt. Der einzelne Home-Rückkehrtest wurde unabhängig vom neuen Daemon-Code mit dem vorgesehenen Frontend-Fix aus `0ad2a866` zur Praxisprüfung vorgelegt und vom Betreiber funktional bestätigt (siehe unten). Keine Wiederholung der dokumentierten PASS-Fälle.

**F8 – ergänzende Betreiber-Abnahme 03.12.2026: REAL-VDR / BROWSER 9/9 PASS.** Der Betreiber bestätigt ausdrücklich alle folgenden beobachteten Funktionen, ohne weitere Beanstandungen:

- PASS: Home → Kanäle sortieren → Home; Seriencover bleiben erhalten.
- PASS: Live-TV mit Bild und Ton.
- PASS: Senderwechsel.
- PASS: Aufnahmewiedergabe.
- PASS: Vor- und Zurückspulen (Seek).
- PASS: Tonspurwechsel.
- PASS: Wiedergabe beenden.
- PASS: Aufnahme an gespeicherter Position fortsetzen.
- PASS: SRT-Untertitel (ergänzende ausdrückliche Betreibermeldung).

**Provenienz und Abgrenzung:** Fortsetzung der oben dokumentierten Praxisabnahme mit zuletzt bestätigtem Daemon-Kandidaten `59205eedc5eaead5ec551838bc76dccf2d0bd03c` und vorgelegter einzelner Frontend-Korrektur `0ad2a866312159dbbfa7f6f8857142a5ad535ed4`. In dieser Rückmeldung kein erneuter installierter Datei-/Binär-SHA-Abgleich, keine bestätigte Installation der späteren Daemon-Korrekturen `0453aeb2`/`3e217d56`. Der beobachtete Browser-Resume belegt Wiedereinstieg an der gespeicherten Position, nicht separat Daemon-Neustart, Device-CAS, Cross-Device-Resume, Medien-URL-/Grant-Negativfälle oder sämtliche Untertitelformate. Samsung-/VIDAA-REAL-TV bleiben getrennt offen. Keine erneute Durchführung dieser neun funktionalen Prüfungen bei unverändertem Pfad. Die anschließende nichtdestruktive Praxisprüfung von Suche/Navigation einschließlich SearchTimer-Detail/Preview ist am 04.12.2026 ebenfalls bestätigt (siehe unten). Keine neue Installation, Mutation, Sperre oder Release-/Merge-Freigabe durch diesen Eintrag.

**F8 – Login/leer bleibende Oberfläche, 04.12.2026 – REAL-VDR / BROWSER PASS:** Betreiber meldet sporadisch leeren Bildschirm nach normaler Anmeldung, Home erst nach manuellem Reload, danach weiterhin angemeldet ohne erneute Zugangsdaten (ausdrückliche Betreiberpräzisierung). Dies spricht für eine weiterhin gültige serverseitige Sitzung und einen fehlerhaften lokalen Browser-Übergang, nicht für belegten serverseitigen Sitzungsverlust; auch Skippy hatte das auf MLD gemeldet, bisheriger Fix ohne Wirkung im beobachteten Fall. [MLD.F8 `33f9914`](https://github.com/hotzenplotz5/vdr-suite/commit/33f9914cf1cfeb3a7b1e689037303a531e9afd84) führt ausschließlich nach erstmaliger Admin-Anlage einen Reload aus und lässt normale Logins unverändert. Konkreter Source-Befund: der globale Fetch-Beobachter konnte alte 401/403-Antworten ohne Beachtung der vorhandenen Session-Revision übernehmen, während Login/Restore bereits neuere Revisionen verwenden. Damit kann eine alte anonyme Antwort einen laufenden Login verwerfen oder eine neue Session löschen; ein verspäteter Restore-Transportfehler konnte die Shell ebenfalls zurücksetzen. Korrektur im bestehenden BrowserSession-Owner: Sicherheitsantworten nur für die beim Dispatch authentifizierte, unveränderte Revision übernehmen; Session-Übernahme wechselt die Revision, superseded Restore-Fehler werden nicht als aktueller Bootstrap-Fehler gemeldet, Dialog bleibt bei tatsächlich unterbrochener Anmeldung offen. Aktuelle Widerrufe/CSRF-/Autorisierungsfehler bleiben wirksam; kein automatischer Reload für normale Logins, kein Polling, kein Backend-/API-/SSE-Vertragswechsel. Regressionen in bestehenden BrowserSession- und Login-Dialog-Tests. Gezielte Reproduktion mit Produktions-Login-Dialog in isolierter V8-Testumgebung und modellierter gültiger Server-Sitzung: alte anonyme 401 vor erfolgreicher Login-Antwort lässt im Vorgänger `07abeece` die Server-Sitzung gültig, lokale Session false, Hauptoberfläche verborgen und Dialog geschlossen; frischer BrowserSession-Owner stellt dieselbe Sitzung ohne weiteren Login wieder her. Fix `95f7369e0f407f3ec489ed42c4aeb0d4acf1cb84` im selben Ablauf: Server- und lokale Sitzung true, Hauptoberfläche sichtbar, Dialog geschlossen, kein Reload. Drei gezielte Race-Szenarien im Vorgänger FAIL und im Fix PASS. [Frontend-CI #13828 / 47261379345, Job 144801381997](https://github.com/hotzenplotz5/vdr-suite/actions/runs/47261379345/job/144801381997) SUCCESS, Log bestätigt BrowserSession-, First-Admin-, authenticated-bootstrap- und session-sync-Regressionen. Modellierte Sitzung ist kein echter yaVDR-/MLD-Nachweis. **Gezielte Praxis-Nachprüfung 04.12.2026: Betreiber bestätigt ausdrücklich „Anmeldung pass!“** nach der zuvor angeleiteten Prüfung Login → Home ohne manuellen Refresh für den Frontend-Fix `95f7369e`. Der beobachtete Browser-Anmeldeablauf gilt damit als akzeptiert. Kein separat übermittelter installierter Datei-Hash, keine dokumentierte Anzahl von Anmeldezyklen und keine eigenständige MLD-/Skippy-Abnahme; sämtliche möglichen sporadischen Ursachen sind dadurch nicht ausgeschlossen. Bereits bestätigte Home-/Playback-Fälle bleiben gültig. Keine erneute Login-Prüfung bei unverändertem Pfad ohne konkreten neuen Fehlerbefund. Keine Installation oder Merge-Freigabe durch diesen Eintrag.

**F8 – Betreiber-Abnahme Suche und Navigation, 04.12.2026: REAL-VDR / BROWSER 8/8 PASS.** Der Betreiber bestätigt ohne weitere Beanstandungen:

- PASS: EPG-Suche.
- PASS: Globale Suche nach Aufnahmen.
- PASS: Globale Suche nach Sendungen.
- PASS: Suchfilter.
- PASS: Aufnahmeordner öffnen und weiterblättern.
- PASS: Genres öffnen und weiterblättern.
- PASS: Suchtimer-Details anzeigen.
- PASS: Suchtimer-Vorschau anzeigen.

**Evidenzgrenze:** Funktionale Browser-Praxisabnahme in Fortsetzung des zuletzt dokumentierten Host-Kandidaten `59205eedc5eaead5ec551838bc76dccf2d0bd03c`; kein erneuter installierter Datei-/Binär-SHA-Nachweis, keine bestätigte Installation der späteren Daemon-Korrekturen `0453aeb2`/`3e217d56`; der gesonderte Login-PASS für `95f7369e` wurde anschließend ausdrücklich gemeldet (siehe oben). Die beobachteten Such-/Filter-/Paging- und Suchtimer-Lesepfade sind akzeptiert; keine Aussage über sämtliche Cursor-/Stale-/Scope-Negativfälle, exakte Ergebnis-Parität, Provider-Ausfall oder alle Draft-Preview-Spezialfälle. Keine erneute Durchführung der acht Prüfungen bei unverändertem Pfad. Nächster Restumfang: noch nicht bestätigte F5-Timer-Felder/Preview-Spezialfälle, F6-Marks/Cut (Schreibaktionen nur nach ausdrücklicher Freigabe), verfügbare F7-Geräte, finale Recovery-/Paket-/ABI-/Installationsprüfung. Die optionale PWA-Installation ist nach Betreiberentscheidung kein zusätzlicher Freigabeblocker. Historische akzeptierte Schreibtests bleiben gültig. Keine neue Installation, Mutation, Sperre oder Release-/Merge-Freigabe durch diesen Eintrag.

**F8 – Home nach explizitem Logout/Re-Login, 04.12.2026 – SOURCE-BEFUND, keine neue Funktionsabnahme:** Betreiber beobachtet erneutes Laden der Home-Inhalte nach wiederholter Ab- und Anmeldung ohne VDR-/Daemon-Neustart. Geprüfter Quellstand `28eeca25fa1e7fe71582b1e6ca727638b2dd3894`: `live-remote-client-api.js` ruft vor/nach der Session-Mutation den vorhandenen Home-Session-Boundary auf; `home-cache-runtime.js` verwirft Proofs/Tickets und SSE-Cursor, `home-persistence.js` löscht Snapshots atomar mit dem gemeinsamen Session-Epoch-Wechsel. Der Service Worker löscht private Artwork-Daten ebenfalls an beiden Enden der Mutation. [PWA.7-Vertrag (Multiuser/Cache Isolation)](pwa-local-first-frontend-plan.md) und `core/http/include/HomeCacheScope.h` binden die serverbestätigte Cache-Partition ausdrücklich an Benutzer, konkrete Session-ID, Backend und aufgelöste Grants; die gleiche Identität mit einer neuen Session erhält daher eine andere Partition. Das Entfernen bloßer JS-Clear-Aufrufe genügt nicht und widerspräche der bestehenden Logout-Löschsemantik. Keine Änderung des Produktcodes oder Sicherheitsvertrags ohne ausdrückliche Entscheidung zur sitzungsübergreifenden Aufbewahrung privater Browserdaten; keine neue Sperre oder Performance-Phase. Die bisherigen Home-, Home-Rückkehr-, Playback-/SRT-, Login- und Suche-/Navigation-PASS bleiben unverändert. Kein neuer Messwert, keine neuen Laufzeittests, keine Installation und keine zusätzliche API-v1-Freigabebedingung aus diesem Befund.

**F8 – Medien-Cache-Korrektur (04.12.2026):** Betreiber hat sitzungsübergreifende Aufbewahrung von Medienmetadaten und Artwork bei normalem Logout/Login ausdrücklich freigegeben. Bestehende Scope-Bildung bleibt an aktuelle Authentifizierung, Benutzer, Backend und aufgelöste Grants gebunden, jedoch ohne konkrete Session-ID. IndexedDB erhält die begrenzten Aufnahme-/Genre-/Serien-/Ordner-/Film-Projektionen; Verlauf/Weiterschauen, volatile Live-/EPG-Projektionen, alte Proofs, Tickets und Cursor werden weiterhin invalidiert. Worker behält kanonische Artwork-Einträge; Generationen, Session-Mutationsfences und aktuelle Read-Proofs bleiben. Vorhandene SSE-Baseline und Revalidierung bleiben maßgeblich; keine neue Abfrage/Polling-Schleife. C++-Scope- und bestehende Frontend-Isolation-/SSE-/BrowserSession-/Artwork-Regressionen ergänzt; exakte native/Node-CI und reale Browser-Request-/Zeitmessung sind gesondert nachzuweisen. Kein neuer Installations-/Merge-Auftrag, keine neue Performance-Phase. Alle zuvor bestandenen Praxisfälle bleiben dokumentiert.

## ST.V1.7 – yaVDR-Web-Praxisabnahme (17.11.2026)

**REAL-VDR / BROWSER: PASS** für die grundlegende Suchtimer-Verwaltung im bestätigten Umfang. Backend `default`, reguläres epgsearch; installierter Produktcode [`b5ae3cc27cb25f6950e641781060a1b5a68f510d`](https://github.com/hotzenplotz5/vdr-suite/commit/b5ae3cc27cb25f6950e641781060a1b5a68f510d). Betreiber-Terminal: `BUILD=PASS`, `DAEMON_INSTALL=PASS`, `INSTALLATION=PASS`, Dienst `active`, laufende Binary-SHA256 `b319f525b9fbc7aff552279549eeb5762d00b27287320d4f83828bab5ed235d6`; `searchtimers.js` bytegleich installiert. [VDR-Suite CI #12790, Run 44098825862](https://github.com/hotzenplotz5/vdr-suite/actions/runs/44098825862): alle sechs Jobs erfolgreich auf genau diesem Code-Commit.

| Aktion | Betreiber-Nachweis / Ergebnis |
| --- | --- |
| CREATE (inaktiv) | PASS – zuvor bestätigte Browser-Anlage, Operation `op_b7855877623c100f3402381d245ab4d2` (`succeeded`); nicht wiederholt |
| LIST | PASS – vorhandene Regel und nach DELETE erfolgreich leere Liste sichtbar |
| UPDATE (Suchbegriff) | PASS – zuvor bestätigter Workflow; aktualisierter Name/Suchbegriff `STV17-Readback-20261116-K8M-update` im Browser sichtbar |
| ACTIVATE | PASS – Screenshot `image(20261117-144032).png` zeigt dieselbe Regel als aktiv |
| DEACTIVATE | PASS – Screenshot `image(20261117-144053).png` zeigt dieselbe Regel als inaktiv |
| DELETE | PASS – Screenshot `image(20261117-145234).png` zeigt 0 SearchTimer geladen / Keine SearchTimer |

Der zuvor blockierende HTTP 503 trat bei diesen erfolgreich ausgeführten Verwaltungsaktionen nicht mehr als Blocker auf. Der Fix verbindet Suchbegriff, Aktivierungszustand und Revision in VERSION; der zusätzliche DETAIL-Aufruf vor der Mutation entfällt. Der alte RESTfulAPI-Provider-PASS bleibt gültig.

**Evidenzgrenze:** Screenshots belegen den sichtbaren Browser-/Backend-Listen-Readback, nicht separat mitgeschnittene HTTP-/SSE-/Operation-IDs, native SVDRP-Rohantworten, Neustart-Persistenz oder negative Fälle der neuen Mutationen. Aktiver CREATE, vollständiges Feld-UPDATE, Preview-503-Abnahme, MLD 6.6 und Samsung-/VIDAA-Device-End-to-End sind dadurch nicht bestätigt. Keine Wiederholung der bestätigten sechs Browser-Funktionen; nur tatsächlich noch unbelegte, fachlich erforderliche Nachweise im bestehenden zentralen Abnahmeplan ergänzen. Keine Gesamtfreigabe der Public API v1.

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

## 0. Vorbedingung: Der Implementierungsumfang ist geschlossen

Alle Kästchen dieses Abschnitts müssen vor dem ersten realen VDR-Mutationstest abgehakt sein. Ein vorhandener Branch, ein grüner Unit-Test oder eine syntaktisch vorhandene Route gilt **nicht** als integrierte Funktion.

- [ ] Sämtliche für die API-v1-Freigabe vorgesehenen Implementierungen sind im gemeinsamen Integration-HEAD enthalten und durch **eine** API-v1-Versionsmatrix abgedeckt (keine schwebenden konkurrierenden Branch-Versionen).
- [ ] OpenAPI, Referenz-JS-Client, Auth-/Grant-Modell, Daemon-Komposition, Provider-/Agent-Transport und tatsächlich installierte Paketinhalte entsprechen demselben Git-Commit.
- [ ] Source-CI, Build der nativen Plugins und Release-/Packaging-CI sind grün für **genau** diesen HEAD; kein älterer erfolgreicher Lauf als Ersatz.
- [ ] Public-v1 UPDATE/ACTIVATE/DEACTIVATE/DELETE mit regulärem epgsearch, unveränderten Grants, If-Match, einmaligem Dispatch und unabhängigem Readback real nachweisen; kein natives atomare-CAS-Versprechen und kein Plugin-Patch erforderlich.
- [ ] Backend-Anbindung funktioniert durchgängig: Public-v1-Route → Device-/Browser-Gate → Backend-Grant → dauerhaft reservierter Operation-Datensatz → Agent-/SuiteBridge-Transport → native epgsearch-`Service()` → authoritative readback → Operation-Abschluss. **Keine** vorbereitete Mock-Provider-Schnittstelle wird als produktiv verdrahtete Implementierung gewertet.
- [ ] Echte Provider-Capability wird nur bei kompatiblem epgsearch/SuiteBridge aktiviert. Ist sie nicht nachweisbar, sind UPDATE, Aktivieren, Deaktivieren und Löschen explizit geschlossen (Fehler statt unsicherem Fallback).
- [ ] Ein einziger Release-Kandidat, ein Change-Log und eine Rückfallstrategie stehen fest. Keine Änderung an produktiven Daten vor dokumentierter Backup-Entscheidung.
- [ ] Die Freigabegrenzen und noch bewusst nicht implementierte Endpunkte sind in OpenAPI und Release-Notizen identisch dokumentiert.

**Stopp:** Solange eines dieser Kästchen offen ist, **kein** Hardware-Mutationstest. Dann weiter implementieren und Source-CI reparieren, aber keine neue Phase/Slice erfinden.

## 1. Vorbereitung – genau eine reale VDR-Testsitzung

- [ ] Git-Commit/SHA des Kandidaten: `______________________________`
- [ ] Datum/Zeitzone, VDR-Version, Plugin-Versionen/ABI, SuiteBridge-Version, Daemon-Version und Paketnamen festhalten.
- [ ] Aktuellen Zustand der Dienste, Backend-Zuordnung, Timer-/Suchregel-Anzahl sowie HTTP-/API-Erreichbarkeit **nur lesend** erfassen.
- [ ] Zielsystem verifizieren: Test findet ausschließlich auf dem ausdrücklich freigegebenen yaVDR statt; kein stillschweigendes Deployment aus einem Chat.
- [ ] Vorab entscheiden: Sicherung von `epgsearch.conf` samt Metadaten, VDR-Timern und Suite-SQLite; Pfade/Rechte/Owner/Checksumme dokumentieren. Datenschutzrelevante Inhalte nicht in öffentliche Logs kopieren.
- [ ] Explizite Freigabe für Testobjekte (eindeutig benannte, neu angelegte inaktive Test-Suchregel und je eine Testaufnahme/Test-Timer ohne reale Serienaufnahme). Bestehende echte Timer und Aufnahmen dürfen nicht gelöscht werden.
- [ ] Definiertes Rollback: Pakete/Services, epgsearch-Konfiguration und SQLite können auf den Ausgangszustand zurückgesetzt werden; Prüfpfade und Verantwortlichkeit stehen fest.
- [ ] Ein zentrales Ergebnisprotokoll führt **pro Prüffall** Request-ID, Zeitpunkt, HTTP-Status, korrelierte Operation-ID, nativen Provider-Status, erwartetes/tatsächliches Ergebnis und Beleg/Log-Ausschnitt.

## 2. Public API v1 – lesende Endpunkte und Vertragsprüfung

**Leseregel für die noch offenen Kästchen in Abschnitt 2–5:** Sie bezeichnen die ausstehende *gemeinsame neue Release-Kandidaten-Freigabe*, **nicht** die Verpflichtung, jeden historisch bestandenen GET, Native Timer, Recording oder Provider-CRUD erneut auszuführen. Was bereits PASS ist, steht in der einzigen kumulativen Matrix am Ende dieses Dokuments; nur der neue geänderte Pfad erhält einen zusätzlichen Nachweis.

- [ ] `/api/v1` Discovery/Capabilities, versionspezifische OpenAPI-Pfade und nicht unterstützte Methoden: konsistente Statuscodes, kein Legacy-Fallback.
- [ ] Device-Pairing, Credential-Ausgabe, -Rotation, -Sperrung und Widerruf; negative Authentifizierung mit 401/403 ohne Nebenwirkungen.
- [ ] Backend-Auswahl/Grenzen: exakt berechtigter Backend-Umfang, fremde Backend-IDs abweisen, Offline-Backend als 503 statt leerem 200.
- [ ] Channels/EPG: korrekte Sender- und Ereignisidentität, Zeitfenster, Cursor/Pagination, Grenzwerte, stabile Reihenfolge und stale-event-Verhalten.
- [ ] EPG-Suche/Genres und globale Suche: **Browser-Praxis PASS 04.12.2026** für EPG-Suche, globale Aufnahme-/Sendungssuche, Filter und Genre-Weiterblättern; separat verbleibende Vertrags-/Negativfälle (u.a. eindeutige IDs) nur bei fehlendem Nachweis oder relevant geänderten Pfaden.
- [ ] Timer-/TimerAssignment-/TimerIntent-GETs: geplante vs. wirklich native Timer korrekt unterscheiden, stabile Revisionen/ETags.
- [ ] SearchTimer-Collection/Detail/Preview/Draft-Preview: **Browser-Detail/Preview PASS 04.12.2026**, LIST bereits akzeptiert; verbleibende Draft-/Provider-/Negativfälle, private native IDs und Preview-Semantik getrennt bewerten.
- [ ] Recordings R1/R2/R3: Sammlung, **Ordner öffnen/weiterblättern Browser-PASS 04.12.2026**, Detail/Metadaten/Artwork bereits im dokumentierten Umfang akzeptiert; verbleibende Schnittmarken, ETags und Backend-Bindung nur soweit nicht belegt oder relevant geändert.
- [ ] Playback/Resume/ContinueWatching: **Browser-Funktionsabnahme PASS 03.12.2026** (Live-TV, Senderwechsel, Aufnahme, Seek, Tonspur, STOP, Resume, SRT; siehe F8 oben). Rest der gemeinsamen Releaseprüfung: Medien-URL-Berechtigung, Geräte-/Backend-Scope, separate Positionspersistenz nach Neustart und keine Weitergabe privater Dateipfade; keine Wiederholung der bestätigten Browser-Funktionen bei unverändertem Pfad.
- [ ] JSON-Schema, Content-Type, Cache-Control/no-store bei geschützten Antworten, method-not-allowed, falsche UUID-/ID-Formate und unbekannte Ressourcen.
- [ ] Referenz-JS-Client und der vorgesehene VIDAA-Client verwenden ausschließlich die dokumentierten Public-v1-Verträge; keine versteckten alten Schreibendpunkte.

## 3. Public API v1 – schreibende Endpunkte (nur freigegebene Testobjekte)

- [ ] EPG → TimerIntent: gültiger ETag/EPG-Snapshot, einmalige native Erstellung, belastbares Readback; kein Doppel-Timer bei Replay.
- [ ] Native Timer: genehmigte CREATE/MODIFY/TOGGLE/DELETE-Proben, falls Bestandteil des Freigabekandidaten; aufnahme- bzw. laufende Timer nicht unabsichtlich anfassen.
- [ ] TimerAssignment: CRUD/Zuordnung und Revisionskonflikte nur in den öffentlich implementierten Teilverträgen.
- [ ] SearchTimer CREATE: ausschließlich explizit `active:false`, separate Berechtigung und bestätigte inaktive Anlage; keine implizite Aufnahmeplanung.
- [ ] SearchTimer UPDATE: inaktive Testregel, vollständiger erwarteter ETag und Generation, neue persistierte Revision, unveränderte Generation.
- [ ] SearchTimer ACTIVATE: frisch angezeigte, begrenzte EPG-Preview und separate explizite Aktivierungsfreigabe; Zahl gefundener Sendungen nicht als Zahl aufzunehmender Sendungen behaupten.
- [ ] SearchTimer DEACTIVATE: nur richtige native Generation verändern; Revision rotieren.
- [ ] SearchTimer DELETE: keine numerische-ID-only-Löschung, keine fremden VDR-Timer löschen; endgültige Abwesenheit derselben Generation nachweisen.
- [ ] Aufnahmen: RENAME/MOVE und erlaubte MARKS/CUT-Funktionen nur an freigegebenen Testobjekten; keine echte Aufnahme unbeabsichtigt löschen.
- [ ] Jede Mutation: durable Operation, Idempotency-Key, Scope/Actor/Backend, genau ein mutierender Provider-Aufruf, autorisierter Readback-Abschluss, korrekte Audit-Einträge.

## 4. Negative Sicherheits- und Fehlerfälle (Pflicht)

- [ ] Auth fehlt/falsch/widerrufen; Grant fehlt/falscher Backend-Scope; kein Schreibvorgang.
- [ ] Stale Revision/ETag; geänderte native Generation; gelöschte und gleichnamig/-inhaltlich neu angelegte Regel mit wiederverwendeter numerischer ID; kein falscher Schreibvorgang.
- [ ] Zwei parallele Aufrufe mit gleicher Operation/gleichem Idempotency-Key: höchstens **ein** nativer Write, deterministische Konflikt-/Replay-Semantik.
- [ ] Parallel veränderte Regel und ungespeicherte zweite Regel: keinerlei fremde Änderungen durch katalogweites `Save()` unbemerkt persistieren.
- [ ] Agent/Backend/SuiteBridge/epgsearch offline, versionsinkompatibel oder fehlende Fähigkeit: fail-closed, niemals EDIS/MODS/DELS-/RESTfulAPI-Fallback.
- [ ] Simulierter Transportabbruch vor/nach Write oder Persistenzfehler: `outcome_unknown`, **keine** blinde automatische Wiederholung; anschließende autoritative Ermittlung.
- [ ] Neustart von Daemon/VDR/epgsearch: Generation/Revisionskontinuität, Wiederanlauf verwaister Operationen, keine Phantom-Operationen.
- [ ] Bösartige/zu große Felder, ungültiges UTF-8, numerischer Overflow, doppelter JSON-Schlüssel und unzulässige Methoden: verworfen, ohne Nebenwirkungen.
- [ ] Readback mit unvollständigem/dupliziertem Inventar und Out-of-order-Antwort: niemals als erfolgreicher Abschluss bestätigt.
- [ ] OSD und Backend gleichzeitig: Native-Race mit noch geöffnetem OSD-Menü, keine Use-after-free-Situation, keine Änderungen an neu verwendeter ID.

## 5. Paket, Betrieb und abschließende Entscheidung

- [ ] Pakete installieren denselben geprüften Build; alle Binärdateien/Plugins haben passende VDR-ABI und erforderliche Laufzeitabhängigkeiten.
- [ ] Dienststart, Restart und Logs ohne neue kritische Fehler; Datenbankmigration bleibt idempotent.
- [ ] Keine unbeabsichtigten neuen Listener oder erhöhte Netzwerk-/Dateisystemrechte.
- [ ] Native Konfigurationsdateien und SQLite bleiben konsistent; Backups sind bei Bedarf wiederherstellbar.
- [ ] Referenz-Client und reale TV-App lesen/bedienen freigegebene Funktionen ohne Legacy-Write-Fallback.
- [ ] Negativtests nach Produkt-Neustart wiederholen, insbesondere Rechte-Widerruf und Generation/ETag.
- [ ] Testobjekte nach sicherem Readback entfernen; keine Test-Timer/Regeln/Operationen mit unerwünschter Folgewirkung zurücklassen.
- [ ] Alle Pflichtfälle und CI für den **exakten** End-HEAD sind grün; offene Einschränkungen werden als explizite Release-Blocker oder bewusst ausgeschlossen dokumentiert.
- [ ] Abschlussprotokoll mit Entscheidung: **Freigabe** / **Blockiert**, verantwortlicher Review und Datum. Erst dann PR-Review/Merge/Release gemäß ausdrücklicher Freigabe.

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

## Source-only Recovery-Review für die vier historischen Unknown-Operations (23.10.2026)

**C++-CI-Befund und enge Reparatur, keine Hardware-Evidenz:** Auf PR-HEAD `b3ca18f34ee71603b25a9b8a02fed303863c8917` scheiterte die GitHub-Action [VDR-Suite CI #40001377834](https://github.com/hotzenplotz5/vdr-suite/actions/runs/40001377834) im Job `fast-regression-test` an der neuen Assertion in `test_native_timer_modify_dispatch.cpp:381`: Für einen möglichen Agent-Effekt nach evidence-freier Quarantäne meldete die Domain einen Revisionskonflikt statt eines expliziten Zustandskonflikts. **Kein unerlaubter SQLite-Übergang trat im Test ein.** Commit `042f873cfcc03cd0e10473e80ee6c557d5b72343` schließt diese Quarantäne gegen alle nicht als `rejectedWithoutEffect` validierten Ergebnisse mit `operationStateConflict`, bevor der generische Replay-/Revisionspfad greift. Commit `5415fa7a43b67d4dfd135401fe0fb360692e27d0` prüft zusätzlich unveränderte Operation-Revision, unveränderten Quarantäne-Marker und das Verbot einer Rejection mit begonnener Dispatch-Zeit. Der alte fehlgeschlagene CI-Lauf gilt **nicht** als bestanden; der konkrete Folgelauf ist gesondert zu bewerten. Dies ist ausschließlich Quellcode-/CI-Evidenz und ändert weder den installierten Daemon noch historische Operations.

**TimerAssignment / `timer.create`:** Der echte Altzustand `waiting_reconciliation / starting / outcome_unknown / executor_unknown` lässt keinen sicheren erneuten nativen CREATE zu. `NativeTimerCreateProductiveRuntime.cpp` aktiviert ausschließlich `accepted` oder `dispatching`-Claims; bei `outcome_unknown` folgt nur das Nachlesen bereits gespeicherter Agent-Result-Evidenz und, wenn sie zulässig ist, `NativeTimerCreateReadbackReconciliation.cpp`. Ohne gültiges Result beziehungsweise autoritatives Inventar bleibt die Operation offen. Das eine alte `provisioning`-Assignment ohne Binding ist deshalb **keine** Anweisung zum Wiederanlegen oder direktes `failed_verified`-Indiz. Hier wurden keine echten Daten verändert und kein neuer Readback ausgeführt.

**SearchTimer / zweimal `searchtimer.create`:** `SearchTimerCreateDispatchService::dispatchOnce()` nutzt seinen eigenen synchronen Providerpfad. Nach vollständiger Inventur und einzigem CAS `accepted -> dispatching` darf er höchstens einmal `executor.create()` ausführen; Exception, mehrdeutiges Ergebnis oder ungültiges Readback bleiben `outcome_unknown`. Die separat vorhandene `SearchTimerCreateRecoveryService::markOrphanedUnknown()` ist laut Source/Contract eine *dormante* Repository-Hilfe zur Quarantänemarkierung, kein produktiver Supervisor, kein Provider-Readback und keine CREATE-Wiederholung. Ohne zuordenbare native Generation/Identity darf keine der zwei historischen Operationen als erfolgreiche Erstellung oder sicher nicht ausgeführt erklärt werden. Fehlende Agent-Commands sind hierfür normal und keine Diagnose des Provider-Ergebnisses.

**REAL-VDR / ausgeführtes read-only Quarantäne-Evidence-Gate (23.10.2026):** Auf dem echten yaVDR wurde der Prüfer aus dem fest gepinnten PR-SHA `ec21b7f6bac12cacfede01075d2d880bbf5135a1` ausgeführt, Backend `default`, SQLite ausschließlich read-only. Gesamtbefund unverändert: **4 `outcome_unknown`** mit den bekannten Ressourcen (1 NativeTimerBinding/`timer.toggle`, 1 TimerAssignment/`timer.create`, 2 SearchTimer/`searchtimer.create`), **2** Agent-Commands und **2** Agent-Results. Für den historischen `timer.toggle`: `UNKNOWN_NATIVE_TOGGLE_OPERATIONS=1`, `WITH_EXACT_EVIDENCE_FREE_QUARANTINE_MARKER=1`, `WITH_NONEMPTY_TYPED_AGENT_NO_EFFECT_RESULT=0`, `WITH_BOTH_SAME_OPERATION=0`. Der exakte Marker ist also **vorhanden**, aber kein zur selben Operation und den generischen Rejection-Kriterien passend nachgewiesenes nichtleeres typisiertes Resultat. Das ist kein Beweis, dass das gesamte Result-Evidence-Feld physisch leer ist; NULL/leer und unerwartete Konstellationen werden deshalb künftig getrennt aggregiert. Eine `not_started/verified/rejected/fenced`-Zeile allein erlaubt **keine** automatische `failed_verified`-Finalisierung. Ergebnis für die historische Toggle-Operation: **RECOVERY BLOCKED**, keine native Wiederholung, keine DB-Reparatur. Der aktuelle produktive NativeTimerBinding-Zustand ist durch diese Abfrage nicht verifiziert. Keine der 30 bestandenen Public-v1-HTTP-Prüfungen muss hierfür erneut laufen.

**REAL-VDR / zweite read-only Legacy-Evidence-Triage (23.10.2026):** Die ergänzte Diagnose wurde tatsächlich auf dem produktiven yaVDR ausgeführt, gepinnt auf `4b658c86667522f532c7e9e4f3476667e29ec3c4`, Backend `default`. Es gibt exakt **1** `outcome_unknown`-`timer.toggle`-Operation mit dem Marker `native-timer-modify:missing-result-evidence`. Für **dieselbe Operation** gilt `WITH_GENERIC_VERIFIED_REJECTION_BUT_EMPTY_OR_NULL_EVIDENCE=1` und `WITH_ANY_NONEMPTY_AGENT_RESULT_EVIDENCE=0`; die neue Klassifikation bestätigt damit, dass das persistierte Agent-Result-Evidence-Feld für die generische `not_started/verified/rejected/fenced`-Ablehnung tatsächlich **leer oder NULL** ist. `TYPED_REJECTION_RECOVERY_GATE=BLOCKED`. Die vier alten Unknown-Operations, zwei Commands, zwei Results sowie die zugeordneten Familien/States sind unverändert. Auch diese Abfrage macht ausschließlich SQL-Lesezugriffe, leitet keine neue Evidenz aus generischen Feldern ab, verändert keine SQLite-Zeile und führt keinen nativen Befehl aus. **Für die historische Toggle-Operation ist der eng begrenzte neue `failed_verified`-Pfad derzeit nicht ausführbar**; eine erneute identische SQL-Aggregatabfrage ist nicht nötig.

**Source-/Recovery-Grenze:** Ein nichtleeres commandgebundenes Agent-Result wäre nur ein Kandidat für die spätere vollständig typisierte C++-Validierung. Das historische generische Ergebnis ist nicht nachträglich als typisierte Evidenz umzudeuten. `NativeTimerModifyProductiveRuntime.cpp` übergibt ein persistiertes evidenzfreies `outcome_unknown` zwar weiterhin an `applyDurableNativeTimerModifyResult()`, doch dessen erster Evidenz-Parser-Guard liefert `invalidEvidence` ohne `applyOutcome`, ohne Binding-Update und ohne Readback-Completion. An der installierten Runtime wurde nichts verändert. Der Offline-Test simuliert zusätzlich `result_evidence=NULL` und prüft den BLOCKED-Status sowie, dass keine privaten IDs ausgegeben werden. Der aktuelle native VDR-Timerzustand bleibt separat und ausdrücklich **nicht verifiziert**. Die bereits erfolgreichen 30 HTTP-GET-Prüfungen werden nicht erneut angestoßen.


## Samsung S3.3 – neue REAL-TV-Evidenz und Client-Überschneidungen (25.10.2026)

**Neue Evidenzebene: REAL-TV / Samsung Tizen 5.5, vom Betreiber durch Fotos bestätigt.** Diese Beobachtungen ergänzen die historisch akzeptierten REAL-VDR-Nachweise; sie sind **kein** neuer vollständiger API-v1-Release-Lauf und kein Nachweis für die unabhängige Hisense-VIDAA-Hardware.

1. `S3.1 / GET /api/v1` und `/capabilities`: Samsung TV erreichte den Server per HTTPS mit dem korrekten Reverse-Proxy-Prefix und meldete **31 Fähigkeiten**. Das belegt den tatsächlichen TV-Netzwerkpfad und die anonyme Discovery, nicht die Nutzungsberechtigung.
2. `S3.2 / POST /api/v1/device-pairings` → Token-Status → Admin-Genehmigung → einmaliges Credential → `GET /api/v1` als `VDR-Suite-Device`: auf dem realen TV ausgeführt. Die neue Geräteidentität erschien nach der Aktivierung im Browser-Admin-Inventar. Der Server zeigte **zwei** Samsung-Geräte mit demselben Anzeigenamen: die ältere Identität blieb nach der Testinstallation aktiv, während das TV-Frontend **„Kein gespeichertes Device-Credential“** meldete. Die neue erfolgreiche Authentifizierung belegt den aktuellen Credential-Pfad, **nicht** dessen Wiederherstellung nach einer weiteren Installation oder einem TV-Neustart.
3. `S3.3 / GET /api/v1/backends` mit expliziten Device-Grants: zunächst meldete die TV-App **„Keine Backends freigegeben“**. Nach ausdrücklicher neuer Admin-Freigabe von `channels.view@default` für die **zweite** Device-Identität wurde das Backend sichtbar. Das ist ein wertvoller positiver/negativer Grant-Nachweis. Es belegt nicht automatisch den isolierten HTTP-403-Pfad für ein explizit verbotenes Channel-Backend.
4. `S3.3 / GET /api/v1/channels?backendId=default&limit=20&sort=backendId,channelId&order=asc`: Anzeige **„20 echte Sender geladen“**, darunter Das Erste HD und SWR RP HD, mit realen Sendernummern. **Erste Seite = REAL-TV PASS.** Die beobachtete Reihenfolge entspricht aber der derzeitigen `channelId`-Sortierung und **nicht** der gewünschten `channels.conf`-/`channelNumber`-Reihenfolge.
5. Admin-Browser-Refresh (PR #539): Das neue Device erschien schließlich in der Liste; das tatsächliche Intervall von **10 Sekunden** wurde nicht gemessen. Eine Bedienung zum gezielten Widerrufen bzw. Ausblenden alter Device-Identitäten fehlt in der aktuellen Geräteoberfläche; der vorhandene autorisierte Device-Revoke-API-Vertrag ist hiervon zu unterscheiden. Kein alter Datensatz oder Grant wurde in dieser Prüfsitzung gelöscht.

**Überlappungen einmal testen, Plattformbesonderheiten getrennt akzeptieren:** Pairing-Flow, Device-Actor/SecurityHttpGate, Public-v1-Routen, Grants, Cursor-/Problem-Verträge und die Suite-eigene MediaSession-Policy werden serverseitig **einmal** für den relevanten unveränderten Produktpfad akzeptiert. Samsung KeyManager, VS-Code/Tizen-Update-Persistenz, AVPlay/Remote/Decoder und Hisense VIDAA KeyStore, MSE/Direct Play/Codec/Packaging sind **eigene** Client-/Hardware-Evidenz. Der bisherige VIDAA-`TV_ACCESS_UNAVAILABLE`-Blocker bleibt spezifisch für Hisense; der Samsung-Test darf weder als VIDAA-PASS noch als VIDAA-BLOCKER ausgegeben werden.

**Nur noch tatsächliche Lücken gezielt testen:** vollständige VDR-`channels.conf`-Reihenfolge **über Cursorseiten** (erst nach serverseitig dokumentierter, implementierter Numeric-Sort-Erweiterung), Samsung `Mehr Sender`/Cursor-409 und gegebenenfalls weitere Backends, widerrufene/fremde Grants/401/403/Backend-Isolation, Geräteschlüssel **über normalen Neustart** und einen **datenbewahrenden Updateweg**; Admin-Polling bei sichtbaren/versteckten Tabs und doppelt benannten Devices sowie ausdrücklich gewollter Revoke-/Retire-Bedienung; echte Samsung AVPlay-Live-Session mit Bild/Ton/Stop/Back, Recording MediaSession/Subtitle/Seek/Resume, EPG/Timer nur nach Client-Slice und den passenden gesonderten Grants. Keine implizite Genehmigung für neue Backend-Schreibtests, Host-Installation, Pairing-Replays oder Service-Neustarts. Die bereits abgenommenen nativen Timer-/Recording-/Provider-CRUD-Prüfungen werden **nicht erneut** ausgeführt.

## F5 – Ergänzende, rein lesende Entwurfsvorschau-Abnahme (24.11.2026)

Nach Identitätsnachweis des tatsächlich installierten gemeinsamen
Kandidaten, bestehende Human-Browser-Sitzung und bestehende Grants
verwenden. Der Read-only-Runner prüft SearchTimer-GETs nun auch mit
Browser-Session; Device-Playback bleibt Device-eigen.

Im vorhandenen Suchtimerformular ausschließlich Vorschau verwenden:
neuer ungespeicherter Entwurf und Bearbeitung einer vorhandenen Regel
ohne Speichern. Bei geeignetem EPG-Bestand nacheinander alle sechs
Suchmodi, Einzelkanal, Bereich, Gruppe, FTA, Dauer, Uhrzeit über
Mitternacht, Einzelwochentag und negative Wochentagsmaske prüfen.
Netzwerkbeleg: ausschließlich der Public-v1-Draft-GET, kein
Legacy-Fallback/POST/PATCH/DELETE. Gesamttrefferzahl, Kanalzahl,
maximal 40 sichtbare Treffer, Warnungen sowie die beschreibenden
EPG-Metadaten im technischen JSON mit dem EPG-Bestand abgleichen.
Vorher/nachher vorhandene Regelversion unverändert lesen; keine
CREATE-Experimente, keine erneuten bereits akzeptierten CRUD-Proben.
Bei fehlendem EPG oder fehlendem geeignetem Testfall NOT_VERIFIED
statt PASS. Externe MLD-Abnahme bleibt bei den vorgesehenen Testern.

## P1 – Resume, Continue Watching und geräteübergreifender Wiedereinstieg: konkrete Restabnahme (25.10.2026)

**Produktziel:** Eine angefangene Aufnahme soll auf einem berechtigten Gerät an der tatsächlich gespeicherten Position fortgesetzt werden können – auf demselben Gerät oder, **erst nach ausdrücklicher administrativer Kontoverknüpfung**, auf einem anderen berechtigten Client. Das aktuelle Public-v1-S3.3-Hardware-PASS des Samsung für **Senderlesen** enthält noch **keine** Aufnahme-, Playback-, Resume- oder Cross-Device-Abnahme. Dieses Kapitel konkretisiert die **bestehende zentrale Ergebnis-Matrix**; es ist kein zweiter Testplan.

**Bereits in `main` als P1-Source/Contract vorhanden, noch kein TV-PASS:** `GET/POST /api/v1/recording-playback-sessions/progress` (gesicherte Position mit Revision/CAS), `GET /api/v1/recording-playback-sessions/continue-watching` (bis zu 50 tatsächlich autorisierte Aufnahmen), `POST /api/v1/recording-playback-sessions` mit optionalem `startPositionSeconds`, `GET/POST /api/v1/devices/{deviceId}/playback-account` (Browser-Admin-Verknüpfung) sowie bereits vorhandene Device-MediaSession-Status-/Stop-/Track-Funktionen. Die bestehende Browser-`/api/media/continue-watching`-CAS-Anpassung ist **Browser-Kompatibilität**, keine neue Public-v1-Device-Route. Die [P1-Vertragsbeschreibung](../../api/device-recording-playback.md#p1-recording-progress-merged-source-contract-2026-10-23-pr-524) bleibt verbindlich. **Eine gespeicherte Position startet niemals automatisch den Player.** Eine positive `startPositionSeconds`-Position wird nach aktuellem Sourcevertrag **nur von einem indexbereiten HLS-Aufnahmeprofil** unterstützt; progressive/ungeeignete Medien dürfen nicht scheinbar korrekt fortgesetzt werden (409/422).

**Einmaliger realer, gezielter P1-Abnahmelauf auf einem passenden installierten Kandidaten** – ohne neue künstliche Timer oder Löschen/Umbenennen von Aufnahmen:

1. **Voraussetzungen (lesen):** Exakten installierten yaVDR-Daemon-/Agent-/Media-Build und öffentlich sichtbare P1-Routen/Grants nachweisen; eine vorhandene, erlaubte abgeschlossene Aufnahme mit sicherem HLS-Profil auswählen. `recordings.view@backend` für das Lesen und `media.recording.play@backend` für die Wiedergabe getrennt prüfen. Keine Player-/index-Ready-Annahme aus einem API-200 oder von bloßer Senderliste ableiten.
2. **Same-device Session → Position:** Gerät authentifizieren, die Aufnahme ausdrücklich starten, Bild/Ton und zurückgelieferte MediaSession/Playerfähigkeit prüfen. Während bestätigter Wiedergabe eine gemessene nichtnull Position mit `POST /progress`, eigener `operationId`, tatsächlicher aktiver/zugehöriger `sessionId` und `expectedRevision` schreiben; danach `GET /progress` mit Position und erhöhter Revision kontrollieren. Browser- oder andersgehörige Session darf die Device-Position nicht ersetzen.
3. **App-/Sitzungs-Neustart und Resume:** Geordnet STOP und später einen neuen erlaubten Wiedergabestart auslösen. Den gespeicherten Wert lesen und **nur bei passendem Profil** als `startPositionSeconds` in einer neuen Session verwenden. Tatsächliches Startbild/Zeitposition und Bild/Ton auf dem Gerät nachweisen, nicht bloß akzeptierten POST. Pause/Stop/Ende und fehlende/nullable Dauer unterscheiden; die UI muss Resume anbieten, aber keinen erdachten Seek durchführen.
4. **Continue Watching:** `GET /continue-watching?backendId=...` nur mit gültigem Actor und Backend-Grant; gespeicherte Aufnahme erscheint mit tatsächlich berechtigter `recordingId`. Eine abgeschlossene/auf Null zurückgesetzte Position darf nicht irreführend als offener Resume-Fortschritt erscheinen; entzogene, gelöschte oder nicht mehr zugängliche Aufnahmen dürfen nicht durch veraltete Einträge oder private IDs lecken.
5. **Geräteübergreifend erst mit expliziter Bindung:** Der Admin kontrolliert `GET /devices/{deviceId}/playback-account` und verknüpft bei separater ausdrücklicher Entscheidung per Browser-Session + CSRF + Revision die beteiligten Devices mit **demselben berechtigten Human Account**. Erst dann den Wiedereinstieg auf anderem berechtigten Gerät und den gemeinsamen Actor-Verlauf nachweisen. Ohne Verknüpfung bleiben individuelle Device-Fortschritte getrennt. Verknüpfung ist **weder automatische Folge des Pairing noch eine Übernahme des Admins als Benutzer**; keine echte Human-Kontoänderung ohne bewusste Freigabe.
6. **Race-/Sicherheitsfälle (gezielt, keine produktiven Altoperationen wiederholen):** Stale `expectedRevision` => konfliktbehafteter 409 ohne Überschreiben; exakte `operationId`-Wiederholung ohne zweiten Effekt; ein fremdes Device/eine fremde Session darf keine Position verändern; Human- oder Device-`media.recording.play`-Grant, Verknüpfung oder Credential-Widerruf sperrt Folgezutritt. Unsupported/nicht indexbereites HLS und Position nach verifizierter Dauer verweigern korrekt (409/422); sichere `positionSeconds=0`-Reset-Semantik sowie completed/Tombstone prüfen.
7. **Browser-Überschneidung:** Die bestehende Browser-Continue-Watching-CAS-Logik konkurriert korrekt mit gebundenen Device-Schreibvorgängen. Neue Revision wird nur vom Gewinner gesetzt; veralteter Browser-/Device-Writer darf nicht still erneut überschreiben. Diesen konkreten Konflikt **einmal** am passenden Release-Kandidaten abnehmen; ältere Legacy-Clients ohne CAS bleiben bewusst nicht race-free.

**Unabhängige Client-Gates:** Samsung S3.3 kann bislang **nur Senderlisten lesen**; Recording-Auswahl, Device-Recording-MediaSession und `AVPlay`-Wiedergabe/Positionsmeldung müssen in **späteren Samsung-Slices überhaupt erst im Client eingebaut** werden. Für VIDAA können vorhandene Medienpfade als Kandidaten dienen, der früher dokumentierte Hisense-Hardware-Zugriff war aber gesperrt. Backend-Source-`P1 merged` ist deshalb **nicht gleich produktreifes Fortsetzen am TV**. Sobald ein Client den echten P1-Pfad implementiert, die gemeinsame Backend-Security-/CAS-Route nur bei verändertem Code erneut testen; Player-Seek, UI, Decoder und Storage je Hardware eigenständig.

**Stand:** `UNIT/CONTRACT = PASS` für die historisch akzeptierten P1-Slices; `REAL-VDR` für 11 historische *lesende* Playback-Account-Proben = PASS; **`PRODUCTION-INTEGRATION` gegen exakte Release-Binäridentität und `REAL-TV-P1` = NOT_VERIFIED**. `API_V1_RELEASE = BLOCKED`. Die restliche Timer-/Recording-/SearchTimer-Abnahme bleibt unverändert und wird nicht erneut verlangt.

## S3.4 – Channel-Sortierung nach `channels.conf`: Source-Slice, Hardware offen

**Source-Kandidat VDR-Suite PR #542 (25.10.2026):** Additives `GET /api/v1/channels?backendId=default&limit=20&sort=backendId,channelNumber,channelId&order=asc`; die Produktions-Channel-Projektion sortiert die vollständige aktuelle VDR-Snapshot-Liste nach Backend, numerischer `channelNumber` und `channelId`-Tie-Break **vor** dem Paginieren. Neuer scopegebundener `ch2_`-Cursor; vorhandene `ch1_`-Sortierung/Clients unverändert. REST-, Referenzclient-, OpenAPI- und Security/Source-Regressionen sind Teil des Kandidaten. Der parallele Samsung-S3.4-Client PR #3 fordert diesen Sortiermodus an; ältere installierte Server werden mit einer sichtbaren HTTP-400-Meldung behandelt, nicht mit stillschweigend falscher Sortierung.

**Abnahmegrenze:** Implementierte und getestete **Quellen** ersetzen keinen Build-/Installationsnachweis des API-Servers. Die bereits belegten 20 echten Samsung-S3.3-Sender kamen **aus dem alten ID-sortierten Vertrag**. Erst wenn der neue API-v1-Build auf dem yaVDR installiert und identifiziert ist, darf einmalig read-only auf dem Samsung die erste und zweite Senderseite mit der tatsächlichen `channels.conf`-Reihenfolge verglichen werden. Negative Misch-Cursor/Scope-Proben bleiben Unit/REST-Kontrakt, sofern die Produktfunktion unverändert und der gesicherte HTTP-Pfad nachgewiesen ist. Keine neuen Pairings, Grants oder destruktiven Host-/VDR-Aktionen nur für diesen Slice. P1-Resume bleibt hiervon unabhängig offen.

## Eine zentrale Ergebnis-Matrix – kumulativer Stand 24.10.2026 (keine Endfreigabe)

**Ergänzungsstand 25.10.2026:** Neu sind der oben dokumentierte Samsung S3.1–S3.3-REAL-TV-Nachweis sowie die offenen Numeric-Channel-Order- und Client-Lifecycle-Gates. Die historische Überschrift vom 24.10. bleibt für bestehende Verweise erhalten.

**Eine Matrix, getrennte Evidenzebenen.** `Implementiert` meint hier nachgewiesene Source-Integration, nicht installierte Hardware. `UNIT/CONTRACT/CI` und `REAL-VDR` sind getrennt. Historische PASS gelten für ihren belegten Code-/Host-Kontext; ihr Nutzen wird anhand tatsächlicher Änderungswirkung beurteilt. Diese Tabelle ist die einzige operative Abnahmematrix; der [Dokumentations-Closeout](public-api-v1-documentation-closeout-20261024.md) erklärt Status und Release-Gates, ohne eine zweite Matrix zu eröffnen.

| API-v1-Funktion | Implementiert | Unit / Contract / CI | Echter yaVDR-Test | Originalnachweis | Was fehlt wirklich noch? |
| --- | --- | --- | --- | --- | --- |
| Auth, Device-/Human-Lifecycle, Backend-Grants | **JA**; Human/Device und P1 getrennte Actor-Grenzen | **PASS – UNIT/CONTRACT/CI**, Scoped-Gates; P1 source-merged | **PASS – REAL-VDR / HISTORISCH:** 12/12 Lifecycle; 11/11 Playback-Account-GET; 1.895 erlaubte historische Hisense-Device-Gates; negative Auth-/Backend-Proben; **PASS – BROWSER 04.12.2026**: normaler Login/Home-Übergang nach Frontend-Korrektur `95f7369e` | [Abgleich oben](#abgleich-der-bereits-akzeptierten-yavdr-evidenz-24102026-noch-keine-gesamtfreigabe), [P1](../../api/device-recording-playback.md) | Aktuelle Device-Playback-/Grant-E2E **BLOCKED – TV ACCESS**; kein neues Pairing oder Credential-Ersatz. Frühere Gates **NICHT ERNEUT ERFORDERLICH** |
| Discovery, Capabilities, Backend-GET, Operation-ID-Negativfälle | **JA** | **PASS – UNIT/CONTRACT/CI:** 19/19 Baseline, sieben fokussierte Blöcke mit 59 PASS (überlappend); Operation-ID 404/400; PR #537 Offline-Regression + Runner-CI | **PASS – REAL-VDR / HISTORISCH** für geprüfte GET-/Auth-/304- und Operation-ID-Fälle | [PR #537](https://github.com/hotzenplotz5/vdr-suite/pull/537), [Zentrale Matrix-Proben](#vorläufige-reale-yavdr-teilnachweise--keine-endabnahme-23102026) | Vollständige OpenAPI-/SDK-/Methoden-Parität nicht durch 27/27 Runner-Pfade erwiesen. Bereits bestandene GETs **NICHT ERNEUT ERFORDERLICH** |
| Channels, EPG, Window, Search und Genres | **JA**, E1-Pagination source-merged | **PASS – UNIT/CONTRACT/CI** für abgegrenzte Routen/Paging, inklusive E1 | **PASS – REAL-VDR / HISTORISCH**: Sender, EPG, Suche/Genres, ETag/304 im akzeptierten Umfang; **PASS – BROWSER 04.12.2026**: EPG-Suche, globale Aufnahme-/Sendungssuche, Filter und Genre-Weiterblättern | [CURRENT](../CURRENT.md), [E1-Vertrag](../../api/public-epg-window-pagination.md), [Abgleich oben](#abgleich-der-bereits-akzeptierten-yavdr-evidenz-24102026-noch-keine-gesamtfreigabe) | Nur bisher unbelegte neue E1-Mehrseiten-/Stale- und Integrationspfade eines tatsächlich anderen Release-Kandidaten gezielt prüfen; alte GET-Fixtures nicht erneut |
| Native Timer CREATE / UPDATE / TOGGLE OFF / ON / DELETE | **JA**, Public-v1-Agent/SuiteBridge/Readback integriert | **PASS – UNIT/CONTRACT/CI**, Native-Mutation- und Security-Verträge | **PASS – REAL-VDR:** vollständiger kontrollierter Lifecycle 21.10.2026 auf VDR 2.8.3; native Feldänderung und DELETE-Abwesenheit belegt | [Native Timer Hardware 21.10.](native-timer-api-v1-yavdr-hardware-acceptance-20261021.md) | **NICHT ERFORDERLICH:** Wiederholung sämtlicher fünf bestandener Operationen. Separat verbleiben unbekannte historische Operations, sonstige Recovery-Randfälle und exakte neue Release-Binär-/ABI-Provenienz |
| EPG → TimerIntent → native CREATE; Assignment / Durable Operation | **JA**, E2 produktiver Route-/Auth-/Agent-Pfad | **PASS – UNIT/CONTRACT/CI** für atomare Admission, Replay, Revision und Readback; E2 source-closed | **PASS – REAL-VDR:** *Tagesschau* Device-POST am 19.10., `succeeded`, nativer Readback. **PASS – HISTORISCH:** Phase 69.C CREATE/409/412/idempotenter Replay/Daemon-Restart ohne Redispatch auf VDR 2.7.9 | [EPG-TimerIntent](../../api/epg-timer-intents.md), [69.C](phase-69c-closeout.md) | Keine erneute CREATE-/Replay-Fixture; 2.7.9-Beleg **kein** ABI-Beweis für neuere 2.8.3-Builds. Agent-Boot, neue Crash-/Unknown-Pfade, installierter Release-Kandidat gesondert |
| F5.6.5: Manual/Weekly CREATE mit AUX (`POST /api/v1/manual/timer-intents`) | **JA – SOURCE PR #563** für kompatible Preview-Kandidaten; bestehende Grants, Browser-CSRF, durable Operation, Agent/SuiteBridge, SSE, OpenAPI/JS. Vorab bekannte deaktivierte/VPS-Fälle behalten den bestehenden Editorpfad | **QUELLTESTS ERGÄNZT; EXAKTE CI SEPARAT PRÜFEN**: HTTP-Felder, unbekannte/gefälschte Felder, gleiche/abweichende AUX-Bytes bei Replay, Agent-Payload und SVDRP-Transport, native Marker-/AUX-Readback, Browser-Komposition; keine neue Grant-Regel | **NOT_VERIFIED – REAL-VDR**; kein echter Timer angelegt | [F5.6.5 Roadmap](../planning/public-v1-coverage-roadmap.md), [PR #563](https://github.com/hotzenplotz5/vdr-suite/pull/563) | In der gemeinsamen Endabnahme einen ausdrücklich freigegebenen isolierten Testtimer mit repräsentativem Plugin-AUX anlegen; Operation bis `succeeded`, native AUX-Bytes einschließlich einmaliger interner Korrelation und GET/Browser kontrollieren; identischer Replay darf keinen zweiten Timer erzeugen. Keine Wiederholung historisch akzeptierter CRUD-Proben. |
| F5.6.6: Native Wochenmasken, VPS/inaktiv, Konflikte | **SOURCE**: `POST /api/v1/native-timers/actions/create` mit etabliertem VDR-Controller/Executor; `GET /api/v1/native-timers/conflicts/live` backendbezogen. Durable Manual-/EPG-Admission unverändert; nur typisiertes Nicht-Admission-Ergebnis ermöglicht den nativen Editorpfad | **QUELLTESTS; CI OFFEN** für HTTP, Scope/CSRF, native Editorfelder, Referenzclient/Browser, genau ein Write bei vorab nicht attestierbarem Vorschlag und kein Retry bei generischem Konflikt | **NOT_VERIFIED – REAL-VDR** | [Roadmap F5.6.6](../planning/public-v1-coverage-roadmap.md) | In gemeinsamer Endabnahme eine freigegebene inaktive Wochenmaske mit VPS und AUX plus native Konfliktliste auf ausgewähltem Backend prüfen; ggf. einen freigegebenen Konfliktfall ohne Eingriff in laufende Aufnahmen. Nur neue Fälle; kein Wiederholen bereits akzeptierter CRUD-Fälle. |
| F5 Restabgleich: Human-Suchtimer und backendbezogene Live-Timerliste | **SOURCE**: bestehende action-spezifische Human-Grants, CSRF, Live-Service und vollständige native Timer-Serialisierung ohne neue Writer | **CI am neuen Kandidaten zu prüfen** | **REAL-VDR / MLD OFFEN** | [Restabgleich](../planning/public-v1-coverage-roadmap.md) | In F8 gezielt normale Human-Session, backendbezogene Live-Liste und neue Rechte-/Scope-Pfade prüfen. Bereits bestätigte CRUD-Fälle bleiben gültig. |
| Timer-, Assignment- und Operation-GET; Binding-Abgleich | **JA** | **PASS – UNIT/CONTRACT/CI** für Read-/Revision-Verträge | **PASS – REAL-VDR / HISTORISCH** für GET/ETag und native vs. API-Liste 0/0; 7/7 bound/managed Links read-only konsistent | [Abgleich oben](#abgleich-der-bereits-akzeptierten-yavdr-evidenz-24102026-noch-keine-gesamtfreigabe), [69.C](phase-69c-closeout.md) | Nicht vorhandene native Timer-Detail-Fixture nicht künstlich erzeugen; vier separat unklare Operations bleiben **BLOCKED** |
| SearchTimer LIST / DETAIL / PREVIEW / CREATE-Admission | **JA**, gemeinsame Public-v1-Verträge; CREATE einmaliger RESTfulAPI-Write | **PASS – UNIT/CONTRACT/CI**; CI #12790 auf `b5ae3cc` grün | **PASS – REAL-VDR / BROWSER:** LIST, inaktiver CREATE; Detail und Vorschau am 04.12.2026 ausdrücklich PASS; historischer Provider-CRUD-PASS gültig | [yaVDR-Web-Praxisabnahme oben](#stv17--yavdr-web-praxisabnahme-17112026), [API-Vertrag](../../api/search-timers.md) | Aktiver CREATE, noch unbelegte Draft-/Preview-/Detail-Spezialfälle, Device-/MLD- und separate noch unbelegte Nachweise offen; bestätigte Aktionen nicht wiederholen |
| SearchTimer UPDATE / ACTIVATE / DEACTIVATE / DELETE (S1) | **JA**, Standard-epgsearch LSTS/EDIS/MODS/DELS, optimistische Revision, durable Operation, Readback | **PASS – CI #12790**, `b5ae3cc`; lokaler C++-Build PASS | **PASS – REAL-VDR / BROWSER:** UPDATE (vorher), ACTIVATE, DEACTIVATE, DELETE am 17.11.2026 | [yaVDR-Web-Praxisabnahme oben](#stv17--yavdr-web-praxisabnahme-17112026), [API-Vertrag](../../api/search-timers.md) | Keine Wiederholung der vier Browser-Aktionen; unabhängige Operations-/Provider-Evidenz der neuen Mutationen und Device-/MLD-Nachweise nicht separat erfasst |
| Recording RENAME / MOVE / DELETE, Validate / Dry-run | **JA**, R2/R3 Public-ID-/Backend-/Action-Verträge | **PASS – UNIT/CONTRACT/CI** auf akzeptiertem Aktionskandidaten | **PASS – REAL-VDR:** 21.10. auf ausdrücklich freigegebener *Brisant*-Fixture mit nativem und Public-ID-Readback, endgültig gelöscht | [Recording R2/R3 Hardware 21.10.](public-v1-recording-r2r3-hardware-acceptance-20261021.md) | **NICHT ERFORDERLICH:** eine weitere *Brisant*-Fixture, neue RENAME/MOVE/DELETE-Abnahme oder destruktiver Test; nur noch andere Crash-/Rollback-/Release-Installationsrisiken |
| Recordings Collection / Detail / Metadata / Artwork | **JA**, R1 + M1/M2 Source-Integration | **PASS – UNIT/CONTRACT/CI** für akzeptierte Projektionen und Source-Contracts | **PASS – REAL-VDR / HISTORISCH:** Collection, 1.037 reale Aufnahmen, Metadata/Artwork und echte Binärdaten, ETags; **PASS – BROWSER 04.12.2026**: Aufnahmeordner öffnen und weiterblättern | [Recording R2/R3](public-v1-recording-r2r3-hardware-acceptance-20261021.md), [Source-Audit](public-v1-source-audit-20261021.md) | Neue versionsspezifische Metadata-/Artwork-/Client-Sonderfälle nur bei konkret betroffenem geänderten Pfad; bestehende Reads nicht erneut |
| Recording Marks / Cut (Public v1) | **JA – SOURCE-KANDIDAT F6.2/F6.3**: vier Public-v1-Marks-/Cut-Routen, Webfrontend auf Public v1 umgestellt, bestehender nativer Marks/Cut-Owner, `recordings.edit` mit Backend-Scope; Cut-Ergebnis nur mit persistenter öffentlicher `rec_`-Identität, keine nativen Pfade/Keys | **QUELLTESTS VORHANDEN; VOLLSTÄNDIGE CI AUF AKTUELLEM PR-HEAD OFFEN**. Native-/Recording-Vertragstests und Daemon-Kompilierung wurden auf Vorläufern ausgeführt. Der vorübergehende zusätzliche Client-Router-Test wurde nach nicht auflösbaren Fremdruntime-Linker-Abhängigkeiten aus dem isolierten Testziel entfernt; vorhandene native Regression und Router-Wiring-Prüfung bleiben | **NOT_VERIFIED – REAL-VDR/DEVICE** für browser-/public-v1-GET, markenbasierte POST und native Schnittabnahme; keine produktiven Mutationen | [F6-Scope](api-v1-f6-recording-marks-cut-scope.md), [Zentrale Schreib-Checkliste](#3-public-api-v1--schreibende-endpunkte-nur-freigegebene-testobjekte) | Nur nach grüner Gesamt-CI in der **gemeinsamen** API-v1-Endabnahme autorisierte Testaufnahme/Marks/Cut mit realem Native-Readback prüfen. Keine gesonderte Hardware-Slice und keine echte Aufnahme ohne Freigabe schneiden |
| P1: Device `GET/POST /recording-playback-sessions/progress` | **JA – SOURCE**: actor-scoped, Revision/CAS, active owned Session für nonzero | **PASS – P1 UNIT/CONTRACT**, API- und Storage-Semantik | **NOT_VERIFIED – REAL-TV** für echte gemessene Wiedergabe-Position, GET nach STOP/Neustart, 409-CAS/Race, Reset/Completed | [P1-Abnahmeschritte oben](#p1--resume-continue-watching-und-geräteübergreifender-wiedereinstieg-konkrete-restabnahme-25102026), [P1-Vertrag](../../api/device-recording-playback.md) | Ein kontrollierter echter Aufnahme-/Positions-/Restart-/Fehler-Lauf; keine bereits bestandenen Recording-Aktionen wiederholen |
| P1: Device `GET /recording-playback-sessions/continue-watching` | **JA – SOURCE**, actor-/backend-/recording-gefiltert, 50 max. | **PASS – P1 UNIT/CONTRACT** | **NOT_VERIFIED – REAL-TV** für sichtbare Resume-Liste und grant-/link-revoked Filter | [P1-Abnahmeschritte oben](#p1--resume-continue-watching-und-geräteübergreifender-wiedereinstieg-konkrete-restabnahme-25102026) | Gerät zeigt echte berechtigte Aufnahmen samt gespeicherter Position; negative Filter/Reset verifizieren |
| P1: MediaSession CREATE mit `startPositionSeconds` | **JA – SOURCE**: tatsächliche positive Startposition nur für indexbereites HLS | **PASS – P1 UNIT/CONTRACT** | **NOT_VERIFIED – REAL-TV** für richtigen HLS-Start/Seek/Bild/Ton; reines HTTP 201/200 genügt nicht | [Device Recording playback](../../api/device-recording-playback.md), [P1-Abnahmeschritte oben](#p1--resume-continue-watching-und-geräteübergreifender-wiedereinstieg-konkrete-restabnahme-25102026) | Player und MediaSession-Profile/negative 409/422 samt Stop/Resume real nachweisen |
| P1: Admin `GET/POST /devices/{deviceId}/playback-account`, Device ↔ Human Resume | **JA – SOURCE**, Browser+CSRF+Revision, Device/Human grant intersection | **PASS – UNIT/CONTRACT** und **11/11 PASS HISTORISCHE REAL-VDR-GETs** | **GET PASS historisch; POST-Verknüpfung und echtes Cross-Device Playback NOT_VERIFIED** | [P1-Vertrag](../../api/device-recording-playback.md#explicit-human-account-binding-for-shared-resume), [P1-Abnahmeschritte oben](#p1--resume-continue-watching-und-geräteübergreifender-wiedereinstieg-konkrete-restabnahme-25102026) | Nur ausdrücklich bewilligte Human-Account-Zuordnung, zwei berechtigte Clients, Isolation ohne Link, Grant-/Link-Widerruf und Browser-Device-CAS-Konkurrenz prüfen |
| Playback Sessions / Resume / Continue Watching / VIDAA (Hisense) | **JA – SOURCE** für P1 Account/Progress/CAS und bestehende Media-Sessions | **PASS – UNIT/CONTRACT/CI** P1-Source, **11/11 PASS** historische Playback-Account GET-Hardware | **PASS – REAL-VDR / BROWSER 03.12.2026:** Live-TV Bild/Ton, Senderwechsel, Aufnahme, Seek, Tonspur, STOP, gespeicherte Resume-Position, SRT. **PASS – HISTORISCH** Device-Gates; **BLOCKED – HISENSE TV ACCESS** für neue VIDAA-Live-TV-/Recording-Playback-, Browser↔Device-, Track-/Resume-Ende-zu-Ende-Prüfungen; Samsung S3.3-Channel-Reads sind separat PASS (keine Playback-Freigabe) | [P1-Contract](../../api/device-recording-playback.md), [CURRENT](../CURRENT.md) | HISENSE TV_ACCESS_UNAVAILABLE bis Betreiber Hisense-Zugriff ausdrücklich bestätigt; keine neuen VIDAA Device-Credentials/Grants oder Hardwaretests. Samsung Device wurde für S3.3 separat neu gekoppelt und berechtigt; Package-/JS-/Frontend-Komposition unabhängig abgleichbar |
| Negative, Idempotenz, Restart, Crash, Recovery, Rollback | **Teilweise JA**, fail-closed Operations und Quarantäne-/Reconciliation-Pfade | **PASS – UNIT/CONTRACT/CI** für dokumentierte Fälle, **OFFEN** für vollständige finale Recovery-/Rollback-Abdeckung | **PASS – HISTORISCH** Phase-69.C Restart/Replay/409/412; **BLOCKED** vier verschiedene `outcome_unknown` (2 SearchTimer CREATE, 1 TimerAssignment CREATE, 1 NativeTimerBinding TOGGLE) | [69.C](phase-69c-closeout.md), [Unknown-Triage oben](#source-only-recovery-review-für-die-vier-historischen-unknown-operations-23102026) | Neues Risiko nur gezielt prüfen; historisches TOGGLE ohne typisierte No-Effect-Evidenz bleibt unentscheidbar. **Kein** Redispatch, generische `rejected/fenced`-Umdeutung, SQLite-Fix oder Agent-Result-Erfindung |
| S3.4 Channel-Liste nach VDR-`channels.conf` | **JA – SOURCE-KANDIDAT PR #542**, native `channelNumber`-Sortierung vor `limit` + `ch2_`-Cursor; Samsung PR #3 als abhängiger Client | **SOURCE-/CI-REGRESSIONEN GEPLANT**, endgültige PR-Head-Ergebnisse einzeln zu verifizieren | **NOT_VERIFIED – REAL-VDR / REAL-SAMSUNG** für neue numerische Seiten; bisherige S3.3 20er-ID-Seite bleibt PASS | [S3.4-Abgrenzung oben](#s34--channel-sortierung-nach-channelsconf-source-slice-hardware-offen), [Channel-Vertrag](../../api/channel-collection.md) | Ziel-Build/-Deployment-Abgleich, anschließend erster + zweiter `ch2_`-TV-Seitenread und exakte VDR-Positionsfolge; keine erneuten Pairing-/Alt-Hardwaretests |
| Samsung Tizen S3.1–S3.3 Device → Backend → Channels | **JA – SOURCE**, Samsung App S3.3 mit gespeichertem Device und Public-v1-Reads; Server-API unverändert | **PASS – Samsung UNIT/CONTRACT/CI:** 56 Tests auf akzeptiertem S3.3-PR-Head; kein Produktionsruntime-Gesamttest | **PASS – REAL-TV 25.10.:** HTTPS/31 Capabilities, neue Pairing-/Device-Auth, leeres Backend ohne Grant, nach `channels.view@default` 20 echte Channels geladen | [Samsung S3.3-Nachweis oben](#samsung-s33--neue-real-tv-evidenz-und-client-überschneidungen-25102026), [Channel-Vertrag](../../api/channel-collection.md) | Numeric-Sort aus VDR-`channels.conf` aktuell **NICHT implementiert**; Pagination Seite 2, Cursor-409, 401/403/Backend-Isolation, Neustart-/Update-Persistenz, Admin-Polling und echte TV-Wiedergabe gesondert prüfen |
| Geräteverwaltung / doppelte Samsung-Identität | **JA – SOURCE** für Device-Inventar/Grant-Verwaltung und eigenständigen Device-Revoke-HTTP-Vertrag; Browser-Auto-Refresh PR #539 | **PASS – SOURCE/CI** für Admin-Slice; kein belegter 10-Sekunden-Hardware-Timer | **TEILWEISE REAL-TV/Browser:** zweites Device erschien; gleiche Anzeigenamen, alte Serveridentität blieb bestehen, TV-KeyManager nach Run Project leer, Grant explizit neu vergeben | [Device Administration](../../api/device-administration.md), [Device Lifecycle](../../api/device-lifecycle.md) | Quelle des datenverlustfreien Updates und per-Device-Revoke-/Retire-UI klären; 10-Sekunden-Polling im sichtbaren Tab, Tab-Hide und richtige Zielidentität **nicht vollständig abgenommen** |
| Gemeinsamer Build, Packaging, OpenAPI / SDK / CI | **Source zusammengeführt** durch PR #524/#526/#537/#536; OpenAPI weiterhin `partial` | **PASS – UNIT/CONTRACT/CI** für historisch genaue Köpfe; 27/27 Runner-Routen im partiellen OpenAPI-Inventar, **keine** vollständige Parität | **OFFEN:** exakt gemeinsamer neuer versiegelter Daemon/Agent/SuiteBridge/Frontend/Plugin-/JS-Release-Kandidat; kein neuer vollständiger Hardware-Endlauf | [Runner](../../tools/api-v1-acceptance/README.md), [Abgleich oben](#abgleich-der-bereits-akzeptierten-yavdr-evidenz-24102026-noch-keine-gesamtfreigabe), [Closeout](public-api-v1-documentation-closeout-20261024.md) | Exakte releasefähige Version, ABI/Patchebene, installierte Dateien + `RUNTIME_DEPLOYMENT_MATCH=YES`, relevante Gesamt-CI, API-/SDK-Parität, Rollback-Gate und anschließend nur tatsächlich neue REAL-VDR-Risiken |

**Releaseentscheidung:** `DOCUMENTATION_CLOSEOUT=SOURCE_RECONCILED`; `API_V1_RELEASE=BLOCKED`. Die einzelnen PASS-Fälle sind verbindlich akzeptiert. Es gibt keine Freigabe für neue produktive Writes, Host-Neustarts, Deployment oder TV-Tests durch diese Tabelle.
