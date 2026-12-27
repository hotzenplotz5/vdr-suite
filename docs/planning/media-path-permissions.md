# PERM — zentrale Medienpfad- und native Rechteverwaltung

**Maintainer-Auftrag 11.12.2026, main.** Media Tools ist der erste Verbraucher,
nicht der Rechte-Owner. Fortsetzung der bestehenden [PERM.0–6](../../addons/media-tools/ROADMAP.md#perm--distributionsübergreifende-medienrechte-11122026).
Die reale MLD-Importabnahme bleibt prioritär und wartet nicht auf Music oder Image Gallery.
Keine neue Benutzerverwaltung, kein zusätzlicher Freigabeprozess, keine
pauschalen Schreibfreigaben, keine produktiven Hoständerungen durch Entwicklung/CI.

## Architekturentscheidung

- Suite-Accounts, Rollen und Backend-Zugriff bleiben in der bestehenden
  [Account-Administration](../adr/ADR-0067-human-account-backend-access-administration.md)
  und AuthorizationService. Keine Zuordnung eines Suite-Accounts zu einem
  Linux-Benutzer voraussetzen. Die bestehende Einstellungen-Oberfläche
  „Benutzer & Zugriffe“ ist der Einstieg; Medienpfade sind backendgebundene
  Hostressourcen, keine Account-Grants.
- Die technische Ausführung und bestätigte Beobachtung liegen beim jeweiligen
  Backend. Die tatsächliche Dienstidentität, DAC/ACL einschließlich Traversierung,
  Mount-Status und systemd-Namespace sind getrennte Tatsachen.
  Ein lesbarer Scan oder gespeicherter Pfad belegt keine Schreibbarkeit.
- Reuse zuerst: der lokale Media-Tools-Quellowner
  `core/daemon/include/LocalMediaImportSourceAdmin.h` besitzt bereits das
  atomar geschriebene root-eigene TSV-Inventar, Revision, Backend-ID und
  Import-Lock. Agent-Observation und `mediaImportSources`-SSE existieren.
  Für lokale Quellen gleicht der First-Run-Dienst das Inventar mit der Hostkonfiguration ab.
  Image Gallery besitzt `ImageGallerySourceSettings` mit eigener vorhandener
  Pfadpersistenz und erlaubt temporär nicht erreichbare Quellen.
  Music- und Aufnahme-Owner bleiben vor ihrer konkreten Integration zu prüfen.
  Keine Migration in einen zweiten Pfadbestand allein für eine gemeinsame Ansicht.
- Paketadapter verwenden die bestehende
  [First-Run-Integration](distribution-first-run-setup.md) und
  `tools/distribution_first_run_stage.py`. Der native VDR-Aufnahme-Root ist
  ein Schreibverbraucher; optionale ACL-Ziele und weitere explizite
  Schreibverbraucher bleiben getrennte Eingaben. Lesequellen benötigen
  Traversierung und Lesen, nicht automatisch ReadWritePaths.
- Browserkonfiguration allein ist keine OS-Privilegienfreigabe. Die vorhandene
  lokale administrative/distributionsseitige Hostautorität muss die tatsächlichen
  freigabefähigen Medienressourcen bestimmen. Remote-Backend-Pfade niemals
  auf dem Control-Plane-Dateisystem auflösen. Keine Root-Ausführung des Agenten,
  kein generischer privilegierter HTTP-Pfad- oder Shell-Executor.
- Bestehende native Rechte und Administrator-Drop-ins erhalten. Ein Entfernen
  aus der Suite-Konfiguration ist keine pauschale ACL-Entfernung. Nur die
  Suite-eigenen eindeutig zuordenbaren Einstellungen abgleichen. Keine
  rekursive Veränderung von Aufnahmen, kein chmod 777, keine root-Gruppe,
  kein Abschalten von ProtectSystem. Laufende Imports/Transcodes/Aufnahmen
  dürfen nicht durch Routine-Neustarts unterbrochen werden.
- Ereignisgesteuerte bestätigte Statusänderungen über vorhandene SSE;
  ein initialer/reconnect Readback, kein neues Status-Polling.
  Vor Änderungen an der laufenden Agent-Unit bestehende Auftrags-/
  Wartungsmechanismen und die tatsächliche Neustartsemantik prüfen.

## Fortsetzung und Abnahme

| Slice | Konkreter Umfang | Status |
| --- | --- | --- |
| PERM.7 | Gemeinsamer Pfadvertrag: Backend, bestehende Quellen-ID, Name, Zweck, native Pfadangabe, Leser-/Traversierungs-/Schreibbedarf. Bestehende Owner projizieren; keine zweite Datenbank. Native Recording-Root als expliziter Schreibverbraucher ohne doppelte Paketangabe. | Media Tools lokal integriert. Weitere Verbraucher offen. |
| PERM.8 | Native Mediengruppe/Default-ACL für ausdrücklich ausgewählte Wurzeln; vorhandene ACLs, effektive Masken, nicht unterstützte ACLs, restriktive Umask/Modi, neue Unterordner; keine rekursive Bestandsreparatur. | Lokale POSIX-ACL und optionale Vererbung implementiert. Zielhosttest offen. |
| PERM.9 | Medienpfade im bestehenden Admin-Lifecycle ändern/hinzufügen/entfernen, pro Backend. Mount-Wechsel und neue Datenträger, gezielte Rechte und Suite-eigene systemd-Pfade, koordinierter Agent-Neustart nur bei tatsächlichem Bedarf. Lesequellen bleiben read-only. | Lokales Speichern und Boot integriert. Automatischer Mount-Wechsel und Remote-Administration offen. |
| PERM.10 | Bestehende Einstellungen erweitern: Backend, Name/Zweck, Pfad, Read/Write/Traverse, Mount, effektive Identität, Namespace und konkrete Ursache. Autorisierte SSE-Statusänderungen und Resync. Keine zweite Administration. | Lokale Agentensicht und SSE integriert. Exakte Zuordnung eines ro-Mounts zu Host oder Sandbox offen. |
| PERM.11 | Gemeinsamer nativer Paket-/First-Run-Vertrag für Debian/Ubuntu/yaVDR, MLD, VDR-Suite-OS. MLD-BitBake-Overlay zuerst real integrierbar und testbar machen; VDR-Suite-OS konsumiert APT-Vertrag statt eigener Rechteverwaltung. | Gemeinsame Paketierung und MLD-Overlay implementiert. OS-APT-Abhängigkeiten geprüft. Externes Rezept und Zielhostabnahme offen. |
| PERM.12 | Neuinstallation/Upgrade, mehrere Pfade/Backends, dynamische Änderungen, neue Unterordner, Default-ACLs, restriktive Modi, root-eigene Pfade, Read-only/NAS/externe Mounts, Traversierung, Bestandserhalt, laufende Aufträge, Wiederanlauf, Web/SSE. Reale MP4- und MKV-Imports mit automatischer VDR-Sichtbarkeit und Wiedergabe auf yaVDR und MLD, anschließend neue Quelle und erneuter Import. | Isolierte Tests ergänzt. Zielsysteme und NAS offen. |

## Native ACL-Befund

Der bisherige `a+`-Eintrag ist eine **Access-ACL**, keine Vererbung. Ein
Default-ACL-Eintrag kann eine restriktive umask bei einem Erstellungsmodus
0777 übersteuern, aber ein expliziter Modus 0700 maskiert die effektiven
benannten Gruppenklassenrechte. Ein isolierter Versuch mit systemd 257 und
einem root-eigenen 0755-Verzeichnis zeigte außerdem: bei einem kombinierten
`a+ ... u:nobody:rwx,d:u:nobody:rwx` wurde die Default-ACL-Gruppenbasis rwx
statt r-x. Das ist keine zulässige allgemeine Upgrade-Reparatur.
PERM.8 muss daher die vorhandenen ACL-Basis-/Maskenrechte berücksichtigen;
nicht einfach jeden vorhandenen Access-Eintrag als Default-Regel wiederholen.
Der Versuch ist kein Paket-, VDR- oder MLD-Test.

Ein weiterer isolierter Versuch mit bereits vorhandener Default-ACL und
Maskenwert r-x zeigt: `a+ ... d:u:nobody:rwx` allein lässt die effektive
Schreibberechtigung auf neu erstellten Verzeichnissen weiterhin fehlen.
Nur im geprüften Fixture, in dem alle bisherigen Gruppenklasseneinträge
höchstens r-x besitzen, kann ein expliziter Maskenwert rwx hinzugefügt
werden, ohne vorhandene effektive Rechte zu erweitern. Der neue Fall
`test_native_default_acl_mask_and_explicit_creation_modes` in der
bestehenden nativen First-Run-Pakettest-Suite überprüft tatsächliche
Zugriffe unter zwei Nicht-root-Identitäten, umask 0077, explizite 0700/0600,
neue Dateien/Verzeichnisse und Bestandserhalt. Lokaler Mechanismusversuch
PASS; vollständige Repo-CI des neuen Tests separat zu prüfen.
Keine automatische Maskenerweiterung im Produktcode.


## Priorität und Beleggrenzen

Auf `bd41cd0153766b2c7a66d4b21c73b16290d8ac61` läuft der bestehende
MLD-Kandidat ohne die spätere dynamische Verwaltung. Die früheren
[nativen Tests 48748342950](https://github.com/hotzenplotz5/vdr-suite/actions/runs/48748342950)
und [48749173449](https://github.com/hotzenplotz5/vdr-suite/actions/runs/48749173449)
sind isolierte Import-/Namespace-/Index-Nachweise, keine Hardwareabnahme.
Sie sind nach relevanten Änderungen zu ergänzen, nicht als neue Ergebnisse auszugeben.
Das externe MLD-Rezept war nicht lesbar; siehe die
[MLD-Integration](../../packaging/mld66/README-first-run.md#perm-native-media-rights-and-service-write-paths).
Quelltests, CI, Paketinstallation, echte Wiedergabe und Hostbestandsprüfung
getrennt ausweisen. Keine Installation oder Hostmutation ohne Betreiberfreigabe.

## PERM.11 – Gemeinsamer Paketvertrag

Der Agent liest beim lokalen First-Run und beim erneuten Abgleich genau
eine dynamische Richtlinie. Die erste vorhandene Quelle gewinnt vollständig.

1. Bestehende VDR_SUITE_MEDIA_WRITE_ROOTS, VDR_SUITE_MEDIA_ACL_ROOTS oder
   VDR_SUITE_MEDIA_INHERIT_ROOTS aus dem Dienst-Environment. Bereits eine
   gesetzte Variable wählt diese Quelle, auch bei leerem Wert.
2. Die optionale lokale Datei `/etc/vdr-suite/media-paths.conf`.
3. Die optionale Paketdatei `/usr/lib/vdr-suite/media-paths.conf`.

Die Dateien enthalten pro Zeile einen Eintrag. Kommentare beginnen mit
`#`. Eine leere lokale Datei deaktiviert dynamische Paketvorgaben. Ein
ungültiger Eintrag verschiebt den Abgleich und fällt auf keine andere
Quelle zurück. Der letzte gültige Laufzeitstand kann dabei bestehen bleiben.
Lokale Dateien und ihre Verzeichnisse müssen root gehören und für Gruppe
und andere schreibgeschützt sein. Das Paket schreibt keine lokale Datei.

| Modus | Wirkung bei exakter Übereinstimmung mit dem lokalen Inventar |
|---|---|
| `write=/mnt/archiv` | systemd-Schreibpfad bei bereits passenden Linux-Rechten |
| `acl=/mnt/filme` | zusätzlich benannter Verzeichniszugriff für den Agenten |
| `inherit=/mnt/import` | zusätzlich Default-ACL für neu angelegte Einträge |

Diese Beispiele sind Alternativen für konkrete absolute Verzeichnisse.
Ein Pfad darf nur einmal vorkommen. Die dynamischen Paketpfade dürfen sich
nicht mit statischen Paketfreigaben überschneiden. Der Adapter akzeptiert
ASCII-Buchstaben, Ziffern, Punkt, Unterstrich, Bindestrich und Schrägstrich,
mindestens zwei Komponenten, maximal 512 Zeichen pro Pfad. Keine Globs.
Das Entfernen einer dynamischen Freigabe widerruft keine bereits gesetzten
ACLs oder unabhängigen systemd-Freigaben. Die bisherigen statischen
Paketoptionen für das VDR-Ziel und die .update-Datei gelten separat.

Beide VDR-Suite-OS-Profile beziehen laut [OS-Paketmanifest](https://github.com/hotzenplotz5/vdr-suite-os/blob/0e3ad1cbb0c8c8457d26138f52d00d1f11356ae8/debian/control)
Daemon, Agent und Media Tools über vdr-suite-os-common. Der [bestehende
First-Run-Aufruf](https://github.com/hotzenplotz5/vdr-suite-os/blob/0e3ad1cbb0c8c8457d26138f52d00d1f11356ae8/docs/suite-integration.md)
verwendet den gemeinsamen Dienst. Die OS-Profile benötigen dafür keine
eigene ACL-Logik. Ein installiertes Paket mit diesem Stand ist Voraussetzung.
Die Paketveröffentlichung, der externe BitBake-Lauf und die OS-VM-Abnahme
sind gesondert nachzuweisen.

## PERM.12 – Abnahme des lokalen Pfadwechsels

Der isolierte Add-on-Job führt die drei nativen Tests in
`tools/test_packaging_distribution_first_run_stage.py` aus. Die Tests
verwenden eigene temporäre Pfade unter /run. Der Pakettest ohne explizites
Fixture überspringt diese drei Fälle.

- MP4 und MKV aus zwei Verzeichnissen importieren. Beide VDR-Indizes müssen
  erhalten bleiben. FFmpeg dekodiert die Aufnahmen. Quellen und vorhandene
  Testaufnahme bleiben unverändert.
- Zwei unprivilegierte Konten prüfen Default-ACL, effektive Maske, umask
  und restriktive Erstellungsmodi.
- Den produktiven Abgleich mit lokalem Inventar, Dateisperre und echten
  Verzeichnisrechten prüfen. Die Dienststeuerung wird simuliert. Ein
  transienter Prozess prüft die erzeugte Schreibfreigabe nach dem Wechsel
  von A auf B, sofern systemd läuft. A hat weiterhin eine native ACL,
  ist im neuen Namespace aber schreibgeschützt. Bei fehlendem Manager
  wird die Namespace-Prüfung gesondert als NOT_VERIFIED ausgewiesen.

### Auf MLD und yaVDR getrennt protokollieren

Je System Paketstand, Agent-Version, Dienstzustand und vorhandene
Testfreigaben festhalten. Nur entbehrliche Testkopien verwenden. Vorhandene
Aufträge und Originalquellen unverändert lassen.

1. Im lokalen Editor den Agentenstatus für Aufnahmeziel und Quelle A
   prüfen. MP4 einmal importieren. Zeitpunkt der automatischen Bestätigung
   festhalten und die Aufnahme in VDR abspielen.
2. Quelle B hinzufügen. Eine noch ungespeicherte Eingabe beim Statuswechsel
   überprüfen. MKV aus B einmal importieren. Beide Aufnahmen in VDR und der
   Suite öffnen, Wiedergabe und Sprung prüfen.
3. Nur den Testeintrag A aus dem Editor entfernen. Zugriff auf B und
   Bestand nach regulärem Neustart prüfen. Bei ungewissem Auftrag nur
   den vorhandenen Vorgang beobachten. Kein Wiederholen oder Löschen.
4. NAS, Mountwechsel, fehlende Traversierung und Schreibschutz jeweils
   separat dokumentieren. Eine nicht vorhandene Testumgebung bleibt offen.

Die CI erbringt keinen Nachweis für das externe MLD-Rezept, Wiedergabe
auf Zielhardware, die Dauer des VDR-Abgleichs oder einen laufenden
Agentenwechsel während einer realen Aufnahme.

## PERM.14 – Automatischer Zugriff auf Importquellen

Beim Speichern und beim regulären First-Run werden alle konfigurierten
Quellen automatisch mit den Medienpfaden des Hosts abgeglichen. Der
Benutzer gibt nur Pfad und Anzeigenamen an. Quelldateien zu löschen
erfordert weiterhin eine gesonderte Bestätigung.

Mit `children=/mnt/import` bestimmt der Host einen ausschließlich für
Medien vorgesehenen Sammelordner. Die automatische Freigabe erfasst
**auch bereits gespeicherte direkte Unterordner**. Der Sammelordner selbst
erhält keine Schreibfreigabe. Für gemischte Bestände mit schreibgeschützten
Quellen stattdessen nur die gewünschten exakten Schreibpfade angeben.
Ohne passende Hostvorgabe werden keine zusätzlichen Rechte vergeben.

Das bestehende Inventar bleibt mit fünf und sechs Spalten lesbar. Die
optionale siebte Spalte `cleanup` aus PERM.13 wird beim Lesen ignoriert und
entfällt beim nächsten Speichern. Es ist keine manuelle Migration nötig.

Nur direkte Unterordner mit einfachem Namen (ASCII-Buchstaben, Ziffern,
Unterstrich, Bindestrich, Punkte außer am Anfang) sind geeignet. Die
Elternverzeichnisse müssen root gehören und dürfen für Gruppe und andere
nicht beschreibbar sein. Symlinks, separate Mounts unterhalb des
Sammelordners und Überschneidungen mit dem Aufnahmeziel sind ausgeschlossen.
Der Agent erhält eine Verzeichnis-ACL ohne Vererbung. Es gelten weiterhin
die Regeln für restriktive ACLs. Maßgeblich ist die bestätigte Agentensicht.

Beim Entfernen einer Quelle entfällt beim nächsten erfolgreichen Abgleich die zugehörige
dynamische systemd-Freigabe. Eine vorhandene ACL bleibt bestehen.
Der Abgleich startet keinen Import- oder Löschauftrag.
Reale Tests mit den von der Distribution ausgewählten Ordnern bleiben offen.

## PERM.15 – Native Aufnahmefreigabe ohne Paket-Pfadvorgabe

Fehlt auf einer bestehenden lokalen Installation jede Medienpfadvorgabe,
wird das gespeicherte Inventar trotzdem beim First-Run und beim Speichern
abgeglichen. Das Aufnahmeziel muss mit der vorhandenen Hostautorität
übereinstimmen: explizite native Recording-Root-Zuordnung oder der
tatsächliche VDR-Dienstprozess mit eindeutigem `-v` / `--video`.
Bei einem ohne Argumente gestarteten VDR wird die root-eigene native
Konfiguration unter `/etc/vdr/conf.d` berücksichtigt.
Die bestehende Dienstidentität und der lokale Backend-Bezug bleiben erhalten.

Ohne explizite Medienrichtlinie erhält der bereits nativ beschreibbare
Aufnahmeordner die passende dynamische systemd-Freigabe. Zusätzliche ACLs
für das Aufnahmeziel und den vorhandenen VDR-Refresh-Marker setzen eine
privilegierte native Pfadautorität voraus. Alte restriktive ACLs bleiben
wirksam. Gespeicherte Quellen auf demselben separaten Datenmount werden
nur dann automatisch freigegeben, wenn der Agent sie bereits nach
nativen Dateisystemrechten lesen, traversieren und beschreiben kann.
Kein neuer ACL-Grant allein aufgrund einer Webeingabe.

Explizite Host-/Paketpfadvorgaben bleiben unverändert maßgeblich; separate
Quellmounts, nicht verifizierbare VDR-Pfade und fehlende native Quellrechte
sind ohne solche Vorgaben nicht automatisch bestätigt. Der alte exakt
bekannte yaVDR-Media-Tools-Drop-in wird beim Abgleich akzeptiert, aber
nicht geändert. Die Suite-eigene Runtime-Freigabe bleibt getrennt.

Die fokussierten Tests überprüfen den Bestands-First-Run ohne Paketpfade,
eine abweichende Inventar-Zielangabe, fehlende native Rechte, fremde Mounts,
Vorrang expliziter Richtlinien sowie den alten Drop-in. Die reale Abnahme
auf MLD und yaVDR bleibt separat erforderlich.

### PERM.15 – Korrektur nach yaVDR-Hostdiagnose

Die Aufnahme- und Importverzeichnisse auf dem yaVDR-Testsystem waren
für `vdr` bereits nativ beschreibbar. Drei bisherige Prüfungen verhinderten
den Namespace-Abgleich: öffentliche HTTPS-Adresse des Control Plane,
abweichende Schreibweise `video` / `video.00` und nicht root-eigene bzw.
gruppenbeschreibbare Medien-Elternverzeichnisse.

Der Abgleich nutzt nun das vorhandene lokale root-eigene Inventar,
den passenden konfigurierten Backend-Identifier und den nativen VDR-Pfad
als Lokalitätsnachweis, unabhängig von der Control-Plane-URL. Zwei
Aufnahmepfad-Schreibweisen gelten nur dann als identisch, wenn sie sich
auf dasselbe kanonische Verzeichnis auflösen. Der Runtime-Drop-in
verwendet dieses kanonische Ziel. Ein anderes Inventarziel bleibt
unzulässig.

Die reine Namespace-Freigabe bereits nativ beschreibbarer Verzeichnisse
benötigt keine ACL-Änderung und akzeptiert native Medien-Elternverzeichnisse
auch ohne root-Eigentum. Der Quellpfad muss weiterhin ohne Symlinks
traversierbar sein, auf demselben separaten Datenmount liegen und darf
das Aufnahmeziel nicht überlappen. Für jede neue ACL bleibt die strenge
Prüfung der root-eigenen Elternverzeichnisse erhalten; über einen
Aufnahmealias wird keine neue ACL vergeben. Explizite Hostrichtlinien
haben weiterhin Vorrang.

Die drei Diagnosebefunde werden in den isolierten Regressionstests
abgedeckt. Ob beide Aufnahmepfade auf dem realen yaVDR-System tatsächlich
identisch sind und der neue Runtime-Drop-in beide Freigaben enthält,
muss der anschließende Hosttest bestätigen.

### PERM.15 – MLD-Neuinstallation und native Videoquellen

Die MLD-Abnahme vom 20.12. zeigte weiterhin einen fehlenden
Runtime-Drop-in; die ältere MLD-Diagnose belegte zudem den root-eigenen,
für vdr nur lesbaren Importordner. Die frühere yaVDR-Abnahme deckte
diesen DAC-Fall nicht ab.

Ohne explizite Medienrichtlinie wird das verifizierte native VDR-Ziel
nun schon vor dem ersten Speichern einer Quelle freigegeben. Ein
vorhandenes Inventar muss weiterhin dem konfigurierten Backend und dem
nativen Aufnahmeziel entsprechen. Bei fehlender Übereinstimmung
werden keine Inventarpfade freigegeben.

Für das native tv/video-Verzeichnislayout, wie es bei MLD verwendet
wird, kann die Suite eine einzelne Access-ACL für eine gespeicherte
direkte Video-Unterquelle vergeben. Der Container wird relativ zum
privilegiert bestätigten Aufnahmeziel ermittelt; weder ein individueller
Pfad noch ein Gerätepfad wird im Rezept hinterlegt. Die Quelle muss
root gehören, bereits für vdr les- und traversierbar sein und stabile
root-eigene Eltern besitzen. Mounts des eigentlichen Quellenordners,
Symlinks, Überlappungen und Quellen außerhalb des Video-Containers werden
nicht als neue ACL-Ziele akzeptiert. Auf dem System-Mount benötigt
der Abgleich außerdem die root-eigene MLD-Paket-Layoutdeklaration.
Explizite Hostrichtlinien bleiben vorrangig. Keine rekursiven ACLs,
keine Änderungen an Quelldateien oder ihren Eigentümern.

Das MLD-Staging und bbappend liefern jetzt die Wants-Verknüpfungen
des Daemons auf die bestehende First-Run-Service- und Path-Unit sowie
die native Layoutdeklaration. Bei einer laufenden Suite werden die
vorhandenen First-Run-Units nach einem Live-Paketupgrade automatisch
eingeplant. Der Paket-Hook startet keinen deaktivierten Daemon und
erzwingt keinen Agent-Neustart. Fehlender Helper oder fehlende
Konfiguration werden im First-Run-Journal ausdrücklich gemeldet.

Isolierte Tests decken die Neuinstallation ohne Inventar, den ACL-Fall
mit und ohne MLD-Layoutdeklaration, getrennte Datenmounts, die
Paketabhängigkeiten und den Live-Upgrade-Hook ab. Die tatsächliche
Übernahme in das externe MLD-Rezept und der Import-/Löschtest auf
Skippys System bleiben offen.

### PERM.15 – VDR ohne Kommandozeilenargumente (MLD)

Die MLD-Abnahme vom 21.12. bestätigt einen direkt gestarteten
`/usr/bin/vdr` ohne Argumente, aktiven First-Run-Pfadwächter und
`MEDIA_NATIVE_RECORDING_ROOT=NOT_VERIFIED`. Der laufende VDR darf
seine Argumente aus distributionsspezifischen Dateien oder einem
Build-Default beziehen. Deshalb fragt der Helper in diesem Fall
das tatsächliche Aufnahmeziel mit dem vorhandenen lesenden
SuiteBridge-Befehl `VPATH 1` ab. Dessen Funktion unter MLD war
bereits im Oktober bestätigt worden. Die Loopback-TCP-Verbindung
muss vor und nach der Anfrage mit dem Socket-Inode des per systemd
identifizierten VDR-Prozesses übereinstimmen. Ein anderer lokaler
SVDRP-Listener ist keine ACL-Autorität.

Die vorhandene explizite Hostrichtlinie bleibt vorrangig; die
bisherige vertrauenswürdige conf.d-Erkennung bleibt bei nicht
verfügbarem VPATH erhalten. Neue DAC-Rechte aus der Live-Antwort
setzen weiterhin einen root-laufenden VDR und die bestehenden
nativen Pfad-/ACL-Regeln voraus. Die Abfrage benötigt weder
`findmnt` noch zusätzliche Pakete oder feste Medienpfade. Der
Journalmarker `MEDIA_NATIVE_RECORDING_ROOT=VPATH_VERIFIED` zeigt
den erfolgreich verwendeten Live-Pfadnachweis an. Der MLD-Hosttest
muss anschließend die tatsächlich erzeugte Freigabe und den
Import-/Löschvorgang bestätigen.

## PERM.16 – Gespeicherte, bereits beschreibbare Importquellen

Ohne explizite Host-/Paketpolicy erhält der Backend-Agent `ReadWritePaths=` für
jede gespeicherte Importquelle, die der Dienstbenutzer (`vdr`) bereits lesen,
schreiben und betreten darf, unabhängig von Name und Datenmount. Freigegeben wird
genau dieses Verzeichnis (samt darunterliegender Pfade), nie sein Elternpfad.
Es werden keine ACLs, Modi oder Eigentümer geändert. Symlink-Komponenten,
Überschneidungen mit dem Aufnahmeverzeichnis und System-/Dienstzustandsbäume
(`UNGRANTABLE_SOURCE_TREES`) bleiben ausgeschlossen. Eine vorhandene
`media-paths.conf` ersetzt diese Automatik wie bisher vollständig.
Nachträglich geänderte Dateirechte wirken erst beim nächsten Abgleich.


## PERM.17 – MLD: identitätsgebundene Quell-ACLs (V9.1, Entwicklung)

Die MLD-Erweiterung zu PERM.15 behandelt auch gespeicherte Medienquellen
in einem gemeinsam beschreibbaren nativen Datenverzeichnis. Nur dieses
Elternverzeichnis des verifizierten Aufnahmeziels darf fremd beschreibbar
sein; neue ACLs bleiben an MLD-Paketlayout, privilegierte VDR-Pfadautorität,
root-eigene Verzeichnisse, vorhandenen Lesezugriff und Mediennachweis
gebunden. Keine System-/Konfigurationsbäume, keine Dateigrants, keine
rekursive ACL, keine pauschale Änderung der Dateimodi. Explizite
Hostrichtlinien haben unverändert Vorrang. PERM.16 bleibt ein unabhängiger,
rein namespace-bezogener Pfad ohne zusätzliche DAC-Rechte.

Der vorhandene First-Run-Abgleich verwaltet ausschließlich eigene,
vor der Mutation dauerhaft protokollierte ACL-Einträge unter
`/etc/vdr-suite/addon-sources/media-acl-grants.json`. Quelle und Unterordner
sind an die bei der Medienprüfung geöffneten Verzeichnisidentitäten
gebunden; Dateisystem-UUID und Inode identifizieren den Grant über
Neustarts. Bei Quellenentfernung und unter dem bestehenden Inventarlock
werden eigene ACLs widerrufen, solange das ursprüngliche Objekt
nachweisbar bleibt. Keine neue Benutzerfreigabe. Die Grenzen und
Abnahme stehen in [MT.MLD9.1](../../addons/media-tools/ROADMAP.md#mtmld91--autorisierte-identitätsgebundene-und-rücknehmbare-mld-acls).

- MPERM: Dynamische Agent-Gruppe über systemd-Drop-in (`10-agent-group.conf`), keine fest codierten Medienpfade, Diagnose ohne `findmnt`-Pflicht.
- MPERM Dublettenlöschung: Ein ungeklärter älterer Importauftrag sperrt das Löschen der Quelle nicht mehr, wenn (1) sein dauerhaftes Agent-Ergebnis belegt, dass der Worker beendet ist oder nie startete (`worker_failed`, `worker_signaled`, `worker_time_limit`, `publication_uncertain` oder ein Vor-Veröffentlichungs-Fehler), und (2) ein späterer Import derselben `scan_`-Quelle per VDR-Readback bestätigt ist. `worker_interrupted`, Wiederaufnahme nach Agent-Neustart und jede ungeklärte Lösch- oder Markeraktion (auch `source_removal_uncertain`) sperren weiter. Die alte Operation bleibt unverändert; der Executor prüft Quellidentität und Aufnahme erneut. Regressionen: `test-phase63-command-delivery-runtime`, `test_media_import_delete_lock.js`. yaVDR-Abnahme 26.12.2026 (Produktcode `761b107b3`): PASS – historische Importsperre überwunden, Dublette Mickey 17 gelöscht, Quelle aus der Liste entfernt, erhaltene VDR-Aufnahme erfolgreich abgespielt. Core- und Frontend-Regressionstests sowie inkrementeller Build PASS; Installation ohne VDR-Neustart. MLD-Paket- und Hostabnahme sowie produktiver privilegierter Helper-Pfad bleiben offen.

### Rückmeldung 27.12.2026 – MLD-Import/Löschen bestätigt, Veröffentlichungsrechte offen

Skippy bestätigt MP4-Import und Löschen aus dem Importordner mit `0.14.1+git-14960-341c6d7b7`. Die noch offenen Veröffentlichungsrechte (Eigentümer vdr, keine Gruppen-/Sonstige-Rechte) sind von Quell-ACL und systemd-Schreibpfaden zu unterscheiden. [Quellbefund, nächste Schritte und Abnahme](../../addons/media-tools/ROADMAP.md#mld-rückmeldung-skippy--27122026). Keine pauschale Rechteänderung oder Wiederholung des bestätigten Import-/Löschfalls ohne relevante Änderung.

### Rückmeldung 27.12.2026 – Emma53 (MLD 6.6, XFS ohne ACL-Unterstützung)

Diagnose: 14 PASS / 4 FAIL / 2 UNTESTED. VDR (root) und Agent (vdr) können
in `/data/tv` lesen, schreiben und eigene Testdateien löschen; 40 vorhandene
Aufnahmen sind aus VDR-Sicht lesbar. Beide Quellen `/data/video/Filme`
und `/data/mkv` bestehen die direkten Agent-Tests. Der Abgleich meldet
`APPLIED selected=3 sources_direct=2/2`. Das ist kein Nachweis der
Schreib-/Löschrechte für alle vorhandenen Dateien oder Unterordner.
Die root-eigene `.update` (0644) ist nicht für den Agent beschreibbar.
Die ACL-Elternprüfung endet mit EOPNOTSUPP (95); kein allgemeiner
XFS-Befund, sondern Beobachtung dieses Hosts. Das leere Image-Inventar
ist für den Media-Import kein Fehler.

- MT.REC9: Der Worker meldet einen fehlgeschlagenen Marker-Touch, ohne
  die veröffentlichte Aufnahme zurückzunehmen (`MediaImport.cpp`,
  `notifyVdrRecordingsChanged`). Der Agent sendet bei submitted über
  die vorhandene SVDRP-Verbindung bereits natives UPDR
  (`BackendAgentMediaImportRuntime.cpp`, `apps/agent/main.cpp`,
  `SuiteBridgeSvdrpTransport.cpp`). Keine zweite Refresh-Implementierung
  und keine Manipulation des root-eigenen Markers. Fehlende Marker-ACL
  wird separat diagnostiziert; tatsächlicher Import und VDR-Readback
  bleiben offen.
- PERM.16/17: Bei EOPNOTSUPP wird ausschließlich der bereits vorhandene
  direkte DAC-/Namespace-Pfad genutzt und `DIRECT_DAC_NO_ACL` gemeldet,
  wenn er Erfolg hat. Ohne direkte Berechtigung bleibt ACL_UNSUPPORTED
  sichtbar. Keine Mode-/Owner-Änderung, kein neuer Grant und keine
  Lockerung der ACL-Elternprüfung. Die Diagnose unterscheidet den
  optionalen ACL-/Markerpfad von tatsächlichen Dienstzugriffsfehlern.
  Abnahme: Helmut importiert einen Film, prüft die VDR-Aufnahmeliste
  (unabhängiger Readback) und ggf. Löschung einer vorhandenen Quelle.

Quellregression: `python3 -B tools/test_packaging_backend_agent_autostart.py`
(89 Tests, 79 PASS, 10 umgebungsbedingt übersprungen; keine Root-/MLD-Abnahme).
Shell- und eingebettete Python-Syntax der V3-Diagnose PASS. Kein C++-Build.
