# VDR-Suite Projektübersicht

> **Deutschsprachige Einführung.** Diese Seite ist eine zusammenfassende Projektbeschreibung, keine zweite Quelle für den laufenden Projektstatus. Maßgeblich sind die [kanonische Projektübersicht](project-overview.md), [CURRENT](CURRENT.md) und die [aktuelle Architektur](development/current-architecture-state.md).

## Navigation

- [README](../README.md)
- [Documentation Index](index.md)
- [Project Overview](project-overview.md)

---

VDR-Suite – Moderne Plattform für den VDR

Was ist VDR-Suite?

VDR-Suite ist eine moderne Plattform rund um den Video Disk Recorder (VDR). Der Quellcode ist öffentlich einsehbar. Für berechtigt lizenzierbaren Originalcode wurde GPL-3.0-or-later gewählt; der [GPLv3-Lizenztext](../LICENSE) liegt im Repository. Rechte an Drittkomponenten und Distributionsfragen bleiben separat zu prüfen. Siehe [Lizenz- und Veröffentlichungsstatus](publication-readiness.md).

Das Projekt verfolgt nicht das Ziel, den VDR zu ersetzen. Stattdessen soll eine moderne, langfristig wartbare Plattform entstehen, die den VDR um zeitgemäße Schnittstellen, Dienste und Frontends ergänzt.

Der VDR bleibt weiterhin für Empfang, Aufnahmen, Timer und Live-TV verantwortlich.

VDR-Suite stellt darüber eine zusätzliche Schicht bereit, die Daten zusammenführt, verarbeitet und modernen Anwendungen zugänglich macht.

Warum entsteht VDR-Suite?

Viele bestehende VDR-Komponenten stammen aus einer Zeit, in der:

- Webanwendungen noch selten waren
- mobile Geräte keine Rolle spielten
- mehrere VDR-Systeme kaum genutzt wurden
- Echtzeit-APIs ungewöhnlich waren

VDR-Suite soll diese Lücke schließen.

Ziele

- Moderne Backend-Architektur
- Klare Schnittstellen
- Mehrere Frontends
- Mehrere VDR-Systeme
- Echtzeitdaten
- Hohe Erweiterbarkeit
- Langfristige Wartbarkeit

Mehrere VDR-Systeme

VDR-Suite wird von Anfang an für den Betrieb mit mehreren VDR-Instanzen vorbereitet.

Beispiele:

- Hauptsystem im Wohnzimmer
- Zweitsystem im Keller
- Zweiter Standort
- Ferienhaus
- Testsystem

Langfristig sollen alle Systeme zentral verwaltet werden können.

Moderne Frontends

VDR-Suite trennt Backend und Frontend.

Das Webfrontend ist im Hauptrepository enthalten. [Samsung](https://github.com/hotzenplotz5/vdr-suite-samsung), [VIDAA](https://github.com/hotzenplotz5/vdr-suite-vidaa) und [SuiteOSD](https://github.com/hotzenplotz5/vdr-plugin-suiteosd) werden separat entwickelt; SuiteOSD bedient den lokalen VDR nativ. [VDR-Suite OS](https://github.com/hotzenplotz5/vdr-suite-os) ist das Ubuntu-basierte Appliance-Projekt. Weitere mögliche Client-Kategorien:

- Windows-Anwendungen
- Web-Frontends
- Android-Apps
- iOS-Apps
- Smart-TV-Anwendungen
- zukünftige OSD-Erweiterungen

Alle greifen auf dieselben Daten und Dienste zu.

Echtzeit statt Polling

VDR-Suite unterstützt Ereignisse und Statusänderungen in Echtzeit.

Dadurch können Frontends unmittelbar auf Änderungen reagieren, ohne ständig komplette Datenbestände neu laden zu müssen.

Effizienz

Ein wichtiges Entwicklungsziel ist die Vermeidung unnötiger Vollabfragen.

Die selektive EPG-Aktualisierung, gezielte Event-Abfragen und ressourcenschonende Snapshot-Verarbeitung gehören inzwischen zur umgesetzten Plattform. Die nummerierten Phasen bis einschließlich Phase 69 sind für ihren jeweils abgenommenen Umfang abgeschlossen. Die nicht nummerierte Multiuser-/Geräteintegration wird separat weiterentwickelt; Phase 70 ist noch nicht gestartet. Der verbindliche aktuelle Stand steht in [CURRENT.md](CURRENT.md).

Dies wird insbesondere bei mehreren VDR-Systemen wichtig.

Kein Plex- oder Jellyfin-Klon

VDR-Suite soll kein Ersatz für Plex, Jellyfin oder Kodi werden.

Der Fokus bleibt bewusst auf den klassischen Stärken des VDR:

- DVB
- Live-TV
- Aufnahmen
- Timer
- EPG

Ziel ist eine moderne Plattform rund um den VDR, nicht die Nachbildung anderer Mediensysteme.

Aktueller Entwicklungsstand

Bereits umgesetzt wurden unter anderem:

- Backend-Grundarchitektur
- REST-Schnittstellen
- VDR-Adapter-Schicht
- Snapshot-System
- Cache-System
- Änderungsverfolgung
- Live-Updates
- Backend-übergreifende Identitäts- und Rechteverwaltung
- Selektive Aktualisierungsstrategien
- Streaming Gateway und MediaSessions für Live-TV und Aufnahmen
- Responsive Media Home, Videotext/HbbTV und Legacy-OSD-Brücke
- Native Schnittmarken und Aufnahmebearbeitung
- Public-v1-API und getrennte Device-Wiedergabeschnittstellen
- Umfangreiche Testinfrastruktur

Langfristige Vision

VDR-Suite soll langfristig eine moderne Plattform bilden, auf der verschiedene Anwendungen und Frontends rund um den VDR aufsetzen können.

Der VDR bleibt das Herzstück.

VDR-Suite soll ihn für moderne Anforderungen zugänglich machen.

---

## Weiterlesen

1. [Funktionsübersicht](project-status-dashboard.md) – Live-TV, Aufnahmen, Medienübersicht, Timer und weitere Fähigkeiten im Überblick.
2. [Passendes Thema auswählen](index.md#choose-your-topic) – direkt zu API, Berechtigungen/Geräte-Pairing, Wiedergabe, Entwicklung oder Installation.

Erst für technische Details sind die [aktuelle Architektur](development/current-architecture-state.md), [Architekturentscheidungen](adr/index.md), [Phasenplanung](planning/phase-map.md) und [historische Nachweise](history/index.md) gedacht. Den verbindlichen aktuellen Stand enthält [CURRENT](CURRENT.md).

## Back

- [Back to README](../README.md)
- [Back to Documentation Index](index.md)
- [Back to Project Overview](project-overview.md)
