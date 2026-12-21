# Zentraler Senderlogo-Manager für VDR-Suite

**Stand** · Planung, LOGO.1 bis LOGO.8 offen. Die Fertigstellung des IPTV-Addons bleibt unabhängig.

## Ziel und Ausgangslage

DVB und IPTV sollen für denselben eindeutig zugeordneten Sender in Web, SuiteOSD, Samsung und VIDAA dasselbe Logo anzeigen. Ein fehlendes Bild darf weder Senderlisten noch Wiedergabe verzögern. Ohne Netz bleiben lokale Logos verfügbar.

- [Logo-Synchronisierung](../../tools/vdr_suite_logo_sync.py) unterstützt lokale Ordner, ZIP-Quellen, Vorschau und Selbsttest. Standardziel ist `/var/cache/vdr-suite/channel-logos`.
- [HTTP-Auslieferung](../../core/http/src/TestHttpServerAssets.inc) bedient die öffentliche Route `/channel-logos/`. Der [Web-Client](../../web/frontend/channel-logos.js) ermittelt heute Dateinamen und Ersatzdarstellung.
- Die regionalen Namensvarianten und der optionale Import aus der öffentlichen Deutschland-Liste auf `work/iptv-addon` sind vor LOGO.2 und LOGO.3 abzugleichen. Funktionierende Regeln mit Tests übernehmen und doppelte Downloader vermeiden.

## Verbindliche Grenzen für die Umsetzung

- Im Repository nur Zuordnungen, Code, eigene Ersatzgrafiken und Testdaten mit geklärten Rechten pflegen. Fremde Logos nur mit dokumentierter Erlaubnis zur Weiterverbreitung aufnehmen. Bei jeder Quelle Nutzung, Aktualisierung und erlaubte Weitergabe getrennt prüfen.
- Manuelle Zuordnung vor lokalen Logos, danach freigegebene Quellen und zuletzt ein neutrales Senderkürzel. Regionale Treffer haben Vorrang. Bei Unklarheit keine fremde Region anzeigen.
- Zuordnungen nach Backend und stabiler Senderkennung trennen, bei IPTV zusätzlich nach Quelle und Eintrag. Ein Namensvergleich erzeugt keine VDR-Bindung und ändert weder EPG noch Timer.
- Öffentliche und private Bilder getrennt speichern. Private Logos ausschließlich nach Berechtigungsprüfung über eine geschützte Route ausliefern. Keine privaten Bilder im öffentlichen Cache, keine Anbieter-URLs oder Zugangsdaten in Clients, Protokollen oder Diagnosen.

## Etappen und Abnahme

| Phase | Umsetzung | Prüfkriterium |
|---|---|---|
| LOGO.1 · Bestand | Bestehende Suchpfade und Cache lesend erfassen. Herkunft, Treffer, Konflikte und fehlende Logos ausgeben. | Zwei Läufe auf unverändertem Bestand liefern identische Ergebnisse. Keine Downloads oder Schreibzugriffe im Vorschaumodus. |
| LOGO.2 · Zuordnung | Gemeinsame Regeln für HD, SD, Umlaute, Kurzformen und Regionen. Eindeutige Kennungen bevorzugen. | SWR BW und RP, rbb Berlin und Brandenburg sowie NDR HH und SH bleiben getrennt. Allgemeine Sender erhalten einen neutralen Ersatz. |
| LOGO.3 · Quellen | Fehlende Bilder im Hintergrund aus konfigurierten Quellen laden. Ziele, Weiterleitungen, Bildformat, Größe und Pixelzahl prüfen. Rasterbilder neu kodieren. | Tests mit lokalen Testdaten für ungültige Bilder, unerlaubte Ziele und Zeitüberschreitung. Kein direkter Anbieterabruf aus dem Browser. |
| LOGO.4 · Pflege | Nur fällige Einträge aktualisieren, Änderungen atomar übernehmen und Fehler mit wachsendem Abstand erneut versuchen. Speicherverbrauch begrenzen. | Bei Ausfall bleibt das letzte gültige Bild erhalten. Ein unveränderter Bestand löst keinen vollständigen Neuimport aus. |
| LOGO.5 · Eigene Logos | Eigene Bilder hinterlegen, ersetzen, einem Sender zuordnen und die Zuordnung zurücksetzen. | Aktualisierungen überschreiben keine manuelle Auswahl. Zurücksetzen stellt die automatische Auswahl wieder her. |
| LOGO.6 · Webverwaltung | Unter Einstellungen einen Bereich Senderlogos mit Vorschau, Herkunft, fehlenden Logos, Konflikten und Aktualisierungsstatus ergänzen. | Eine berechtigte Person kann eine falsche Zuordnung ohne Shell korrigieren. Änderungen erreichen offene Ansichten über bestehende SSE-Mechanismen. |
| LOGO.7 · Clients | Gemeinsamen API-v1-Vertrag für Logo-Referenz und Version definieren. Web, SuiteOSD und beide TV-Clients schrittweise anbinden. | Derselbe Sender zeigt auf allen vier Clients dieselbe Variante. Backendwechsel und Abmeldung entfernen private Inhalte. Ältere Clients bleiben nutzbar. |
| LOGO.8 · Distribution | Cache-Rechte, automatische Ersterfassung und geplante Aktualisierung in yaVDR und MLD integrieren. | Neuinstallation, Update und Offline-Start auf beiden Systemen prüfen. Lokale Dateien und Benutzerzuordnungen bleiben erhalten. |

## Erster Umsetzungsschritt

LOGO.1 beginnt mit einem reproduzierbaren, rein lesenden Bestandsbericht für yaVDR und MLD. Als Referenz dienen die vorhandenen Web-Tests und der Selbsttest der Synchronisierung. Neue Tests nutzen selbst erzeugte Bilder. Änderungen je zusammengehörigem Paket lokal prüfen und gemeinsam in die CI geben.
