# Medien-Dateioperationen ohne ACL-Voraussetzung

## Befund (MLD, Tester skippy)

`/data` ist mergerfs ohne POSIX-ACLs, die Quelle ist `root:root 0755`, der Agent
läuft unprivilegiert und sieht sie zusätzlich read-only. Weder ACL-Abgleich noch
`ReadWritePaths` allein können dort Schreibrechte herstellen.

## Schutz & Härtung

- Aufrufer: Eigentümer von `/var/lib/vdr-suite/backend-agent` (`SO_PEERCRED` + `O_PATH | O_DIRECTORY | O_NOFOLLOW` + `fstat`).
- Socket: `SocketMode=0660` mit dynamisch ermittelter Agent-Gruppe über Drop-in `10-agent-group.conf` (kein `nobody`-Fallback).
- Quelle/Ziel: Zeile im root-eigenen Inventar; Systembäume ausgeschlossen; `..`- und Grenzprüfungen.
- Verbindungsabbruch nach Dispatch wird niemals als „sicher ohne Wirkung“ behandelt.
- FUSE-`linkat`+`unlinkat`-Rollback prüft Identität und toleriert `st_nlink==2` nur beim Fallback bei unveränderten übrigen Merkmalen.
