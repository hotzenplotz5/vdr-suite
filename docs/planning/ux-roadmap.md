# VDR-Suite – UX-Roadmap 2027

**Planungsstand: 01.01.2027.** Freigabe zur Dokumentation; kein Runtime-Kickoff, keine Änderung der verbindlichen Phasenreihenfolge und kein neues Gate. [Hauptroadmap](roadmap.md), [CURRENT](../CURRENT.md), [Golden User Journeys](golden-user-journeys.md) und die jeweiligen Owner-Roadmaps bleiben maßgeblich.

## Ziel

VDR-Suite soll für Einsteiger ohne Fachkenntnisse intuitiv bedienbar sein, ohne die Funktionen für erfahrene Benutzer zu entfernen. Web, Smartphone, Fernbedienung und native TV-Clients verwenden dieselbe verständliche Bedienlogik, jedoch keine erzwungene identische Oberfläche.

Der Quellcodevergleich vom 30.12.2026 bezog sich auf [VDR-Suite a0df1a6](https://github.com/hotzenplotz5/vdr-suite/commit/a0df1a6f5532aa1b212209061c83eac9b5fc5175) und [IPTVnator 31200e1](https://github.com/4gray/iptvnator/commit/31200e138edd31dedeb1870ff8f21588a3e0743f). Die Planung wurde mit dem dokumentierten Stand von main `3ea701e74416db4aca072d5a7d488a2a29bad850` abgeglichen. Der Vergleich ist keine reale Bedienmessung. IPTVnator dient als funktionale Referenz, nicht als Vorlage für eine identische Oberfläche.

## Verbindliche Produktentscheidung für dieses Zielbild: DVB und IPTV bleiben getrennt

- Eigenständige DVB- und IPTV-Ansichten bleiben erhalten. Eine zusätzliche **optionale** Ansicht „Alle Sender“ kann beide Quellen gemeinsam durchsuchbar machen; kein erzwungener Wechsel und keine Abschaffung der bisherigen Bereiche.
- Filter „Alle“, „DVB“, „IPTV“ und „Favoriten“ ermöglichen den gezielten Zugriff. Empfangsart und gegebenenfalls Backend/Quelle bleiben erkennbar. Gleiche Sendernamen oder Logos allein begründen keine Zusammenführung von Identitäten und keinen automatischen Quellenwechsel.
- Gemeinsame Präsentation für Senderübersicht, Suche, Favoriten, Jetzt/Danach, EPG und Player-Bedienelemente, soweit die vorhandenen Verträge dies unterstützen. Keine zweite EPG-Datenbank, kein dritter Player.
- Getrennt bleiben DVB-Tuner, native Senderliste/-sortierung, IPTV-Playlists, Anbieter, Kategorien und Zugangsdaten, Fehlerdiagnose, Empfangs- und Transportwege. VOD und Catch-up bleiben IPTV-spezifische Fähigkeiten; native Aufnahme- und Timeraktionen behalten ihre tatsächliche Verfügbarkeit und eindeutige native Identität.
- Ohne aktives IPTV-Addon funktioniert DVB unverändert. Ein IPTV-Ausfall darf den DVB-Betrieb und seine Liste nicht blockieren (umgekehrt ebenso). Keine neuen Berechtigungen, Sperren, Pflicht-Add-ons oder externen Dienste.

## Produktentscheidung: lokale Videothek und Online-Videothek getrennt

| Bereich | Inhalt und primäre Aktion |
| --- | --- |
| Aufnahmen | Native DVB- und IPTV-Aufnahmen sowie als VDR-Aufnahmen importierte Medien; Abspielen |
| Videothek | Lokal vorhandene Filme und Serien, einschließlich erfolgreich importierter Medien; Abspielen |
| Online-Videothek | Online verfügbare IPTV-VOD-Filme und Serien mit eigener Navigation; Streamen, optional Importieren |
| TV-Archiv | Anbieter-Catch-up innerhalb des IPTV-Bereichs; nicht als lokale Aufnahme ausgeben |

- Die Online-Videothek ist ein eigenständiger, klar benannter Einstieg; vorhandene IPTV.8-Film-/Serienansichten wiederverwenden, nicht duplizieren. Ohne IPTV-Addon bleiben lokale Videothek und Aufnahmen unverändert nutzbar.
- **Webfrontend umgesetzt (IPTV.8j):** eigener Menüpunkt Online-Videothek neben Media Tools, startet direkt bei Filmen; Serien im selben VOD-Owner. IPTV bleibt Live-TV. Gemeinsame Addon-Erkennung und Mount-Lifecycle; lokale Medien unverändert. Fokussierte Tests PASS, reale Bedienabnahme noch offen.
- Home, Suche, Weiterschauen und Merklisten dürfen beide Medienarten gemeinsam präsentieren, aber immer eindeutig als „Lokal“ oder „Online“ kennzeichnen. Identitäten und tatsächliche Quellverfügbarkeit bleiben getrennt; gleicher Titel bedeutet nicht dasselbe Medium.
- **Importieren** in den Film-/Episodendetails der Online-Videothek vorsehen, sofern die Quelle eine zulässige Übernahme unterstützt. Zielordner und ggf. verfügbare Qualität verständlich auswählen; expliziten Auftrag über [IPTV.9](../../addons/iptv/ROADMAP.md) und die [vorhandenen Media Tools](../../addons/media-tools/ROADMAP.md) ausführen. Kein neuer Download- oder Importdienst.
- Fortschritt, Fehler, Abbruch und Wiederanlauf über bestehende Operationen/SSE; verdeutlichen, wann nur eine Übertragung läuft und wann ein lokales Medium tatsächlich erfolgreich importiert wurde. Bestehende native VDR-Finalisierung/Readback, Metadaten, Cover, Staffel-/Episodenordnung und Dublettenbehandlung wiederverwenden. Keine Aufnahme vortäuschen, keine automatische Löschung oder Überschreibung.
- Ein optionaler späterer Staffelimport wird unter IPTV.9 geprüft (explizite Auswahl, Fortschritt pro Folge, vorhandene Teil-Ergebnisse erhalten, keine unbeabsichtigten Doppelimporte). Keine gesonderte Importarchitektur und keine Vorziehung von IPTV.9.

## Priorisierte Arbeitspakete (keine neuen nummerierten Runtime-Phasen)

| ID | Priorität | Ziel / kleinster sinnvoller Umfang | Bestehender Owner / Abhängigkeit | Status |
| --- | --- | --- | --- | --- |
| UX.0 | Sehr hoch | Vorher-/Nachher-Bedienabläufe und reale Latenz erfassen, vorhandene Messverfahren nutzen | PERF / SUITE-I.1 | Offen; vorhandene Messungen wiederverwenden |
| UX.1 | Sehr hoch | Doppelte Navigation reduzieren; Home, Fernsehen, TV-Programm, Aufnahmen, Videothek, Online-Videothek, Listen und Timer verständlich erreichbar; zusätzliche Module unter verständlichen Einstiegen, keine Funktionen streichen | Web-Shell, vorhandene Modulnavigation | Offen; zuerst konkreten Gap prüfen |
| UX.2 | Sehr hoch | Reale Inhalte in Home priorisieren: jetzt im TV, Weiterschauen, Lieblingssender, neue Aufnahmen, lokale und gekennzeichnete Online-Filme/Serien und Verlauf; technische Details nachrangig, bestehende Rails erhalten | Home / SUITE-I.1, I.3, I.5 | Bestehende Rails und Progress vorhanden; gezielte UX-/Performance-Abnahme offen |
| UX.3 | Sehr hoch | Optionale gemeinsame DVB/IPTV-Senderansicht mit Quellenfiltern; EPG und Senderwechsel in laufender Wiedergabe verbessern; eigenständige Ansichten und Verwaltung erhalten | Live/EPG / SUITE-I.4, IPTV.4/6/7 | Planung; kein Ersatz bestehender Ansichten |
| UX.4 | Sehr hoch | Einheitliche, fähigkeitsabhängige Player-Symbole, Vollbild, Ton, Untertitel, Wiederverbindung, verständliche Fehler und echte Diagnosewerte | MediaSession / VAAPI / SUITE-I.2 | Bestehende Player weiterverwenden; fehlende Bedienpfade gezielt prüfen |
| UX.5 | Sehr hoch | Quellenübergreifende Favoritenordner und Merklisten; stabiler benutzer-/backend-/quellenbezogener Zugriff | SUITE-I.5 / IPTV.8 | Bestandsprüfung; keine parallele Favoriten-Datenhaltung |
| UX.6 | Hoch | Serienkomfort: vorhandene Staffel-/Folgenansicht, Fortschritt, Gesehen, nächste Folge und optionales Autoplay konsistent nutzen | SUITE-I.3 / IPTV.8f.1/.2 / bestehender ContinueWatching-Owner | Nächste IPTV-Folge und dauerhafter VOD-Fortschritt bereits implementiert; reale Abnahme und verbleibende geräteübergreifende UX offen |
| UX.7 | Hoch | Bestehende globale Suche um fehlende zugelassene Sender-/VOD-Treffer erweitern; Lokal/Online klar unterscheiden; Suchkontext erhalten | SUITE-I.7 / IPTV.8 / bestehender Suchindex | Globale Suche und VOD-Browse/Search vorhanden; Integration prüfen |
| UX.8 | Hoch | Einfache Einrichtung, verständliche Einstellungskategorien, Einstellungssuche; erweiterte Optionen weiterhin verfügbar | Settings / Add-ons / Media Tools | Bestehende Kategorien und Einrichtungsfunktionen nutzen |
| UX.9 | Hoch | Touch, Tastatur, D-Pad, Zurück-/Fokusverhalten und bestehende Clients konsistent halten | SUITE-I.6 / IPTV.12 / jeweilige Client-Roadmaps | Geräteabnahme und bestehende Arbeiten berücksichtigen |
| UX.10 | Hoch | Reale UX-Gesamtprüfung anhand bestehender Golden User Journeys | jeweilige Owner / PERF | Offen; keine zusätzliche Freigabesperre |

Erst die tatsächlichen Lücken und aktiven Änderungen auf dem aktuellen main abgleichen. UX.0-Messungen können gezielt mit UX.1 beginnen; nicht auf eine neue Gesamt-Benchmark-Infrastruktur oder die vollständige IPTV-Fertigstellung warten. Keine konkurrierenden Arbeiten an PERF, VAAPI oder laufenden IPTV-Slices.

## Konkrete UX.3-Reihenfolge

1. Bestehende DVB- und IPTV-Ansichten, Channel-ID/Backend-/Source-/Generation-Identitäten, Favoriten und EPG-Aktionen inventarisieren. Navigation und Rechte unverändert lassen.
2. Kleinste optionale, lesende gemeinsame Projektion über bestehende autorisierte APIs und paginierte Bestände prüfen. Bestehende Filter, Senderdarstellung und Cache-Owner wiederverwenden; keine Vollkatalog-/N+1-Abfragen, keine providerseitigen Abfragen pro sichtbarer Karte. Ohne IPTV-Addon keinen benötigten IPTV-Aufruf einführen.
3. Explizite Auswahl führt zum vorhandenen Wiedergabe-Owner der tatsächlichen Quelle. Bestehende Einzelansichten bleiben direkt erreichbar. Kein stiller Wechsel zwischen gleichnamigen Sendern, keine Änderung der VDR-Kanalliste.
4. Jetzt/Danach, Programmübersicht, Timeraktionen und Player-Navigation über vorhandene Verträge ergänzen, nur wo tatsächlich verfügbar. Beim Schließen der Programmübersicht bleibt die laufende Wiedergabe erhalten; Fokus und Filter werden wiederhergestellt.
5. Tests: DVB-only, IPTV-only (soweit bisher unterstützt), gemischter Bestand, gleiche Namen in beiden Quellen, Quellenwechsel, je eine langsame/fehlerhafte Quelle, fehlendes EPG, widerrufener Zugriff, unterstützte native Timer-/Aufnahmeaktion und Rückkehr in ursprüngliche Liste. Reale Geräte-/Provider-Abnahme getrennt von Quellcode-/Mock-Tests ausweisen.

## Messbare Bedienungsziele (vorgeschlagen, noch keine Ist-Messungen)

| Aufgabe | Ziel ab geeignetem Einstieg |
| --- | --- |
| Alltäglichen Hauptbereich aus Home öffnen | 1 bewusst ausgelöste Aktion |
| Favoriten hinzufügen / Weiterschauen aus Home | Je 1 Aktion |
| EPG während Wiedergabe öffnen / nächsten Sender wählen | Je 1 Aktion |
| Nächste verfügbare Serienfolge starten | 1 Aktion |
| Sichtbares EPG-Ereignis aufnehmen (wenn vorhandene native Aktion verfügbar) | Möglichst höchstens 2 Aktionen einschließlich bestehender Bestätigung |
| Zur vorherigen Liste zurück | 1 Aktion; Filter, Scrollposition und Fokus wiederhergestellt |
| Online-Videothek öffnen | Eigener Einstieg; Online-Inhalte eindeutig gekennzeichnet |
| Online-Film importieren (wenn unterstützt) | Direkt aus der Detailansicht; ein zusammenhängender Ablauf bis zum Auftrag und bestätigten lokalen Ergebnis |
| IPTV-Quelle hinzufügen | Ein zusammenhängender Ablauf, keine unnötigen Technikdialoge |
| Ausfall einer Quelle | Unabhängige, weiterhin autorisierte Bereiche bleiben bedienbar |

Kalt-/Warmstart, Eingabe bis sichtbarer Fokusreaktion, erste echte Karten/Artwork, Senderklick bis Bild und Ton, Abfragezahl, Fehler/Recovery und Gerätebedienbarkeit mit vorhandenen Mess- und Testverfahren vergleichen. Zeiten als tatsächlich gemessene Istwerte berichten; keine willkürlichen Zeitgrenzen oder neuen CI-Gates. Keine belegte Performance-Regression als Abnahmeerfolg ausgeben.

## Wiederverwendung und Abgrenzung

- [SUITE-IDEAS I.1–I.10](../../addons/iptv/SUITE-IDEAS.md) ist der bestehende Ideenkatalog; UX-Kennungen koordinieren, duplizieren aber keine Implementierungsaufträge.
- [IPTV-Roadmap](../../addons/iptv/ROADMAP.md): IPTV.8a–d Katalog/Persistenz/Metadaten/Web-Browse, 8e finite Playback-Pfade, 8f nächste Folge und vorhandener ContinueWatching-Owner, 8g/8h Kompatibilitätsarbeit. Stand 01.01.: 8h.3 Quellseek über bestehendes MediaGateway als Worker-/Transportnachweis, produktiver adaptierter Ausgabe-/Sessionpfad und reale Abnahme noch offen. Keine zweite VOD-Bibliothek, Fortschrittsdatenbank oder Player-Abstraktion.
- [Playback-Quality-Roadmap](playback-quality.md) inkl. laufendem nativem PiP bleibt zuständig; kein paralleles Multiview/PiP-Projekt.
- [Frontend-Architektur](../development/frontend-architecture.md), [Playback-Integrationsvertrag](../development/frontend-playback-integration-contract.md), [Performance-Abnahme](../development/browser-performance-hardening-acceptance.md): bestehende Owner, API v1, SSE, Cache und echte Produktionskomposition wiederverwenden. Neue persistente Strukturen/Verträge nur bei nachgewiesenem Bedarf nach geltenden AGENTS-Regeln.
- Phase 70 und MU.11 werden nicht gestartet oder vorgezogen; keine neuen Runtime-Gates, keine Berechtigungsänderungen. Die Hauptroadmap und einzelnen Client-Roadmaps bleiben verbindlich.

## Quellen der UX-Beobachtungen vom 30.12.

- Suite: [index.html](https://github.com/hotzenplotz5/vdr-suite/blob/a0df1a6f5532aa1b212209061c83eac9b5fc5175/web/frontend/index.html) (primäre und Modulnavigation), [app.js](https://github.com/hotzenplotz5/vdr-suite/blob/a0df1a6f5532aa1b212209061c83eac9b5fc5175/web/frontend/app.js) (Modul- und Settings-Owner), [channel-day-program.js](https://github.com/hotzenplotz5/vdr-suite/blob/a0df1a6f5532aa1b212209061c83eac9b5fc5175/web/frontend/channel-day-program.js), [IPTV-Modul](https://github.com/hotzenplotz5/vdr-suite/blob/a0df1a6f5532aa1b212209061c83eac9b5fc5175/web/frontend/modules/iptv.js) (Browserfavoriten, separate Ansicht, Vollbild), [Continue Watching](../development/phase-66-continue-watching-closeout.md).
- IPTVnator: [Dashboard](https://github.com/4gray/iptvnator/blob/31200e138edd31dedeb1870ff8f21588a3e0743f/libs/workspace/dashboard/feature/src/lib/rails/workspace-dashboard-rails.component.html), [Player](https://github.com/4gray/iptvnator/blob/31200e138edd31dedeb1870ff8f21588a3e0743f/libs/ui/playback/src/lib/player-controls/player-controls.component.ts), [Favoritenordner](https://github.com/4gray/iptvnator/blob/31200e138edd31dedeb1870ff8f21588a3e0743f/libs/portal/shared/data-access/src/lib/collection/favorite-channel-folders.document.ts), [Performance-Journeys](https://github.com/4gray/iptvnator/blob/31200e138edd31dedeb1870ff8f21588a3e0743f/docs/architecture/performance-journeys.md).

Die UX-Roadmap ist eine Planung, keine Aussage über aktuelle praktische Funktionsfähigkeit. Fokussierte Tests, Produktionsintegration, CI und realer VDR-/Gerätebetrieb bleiben getrennt dokumentiert.
