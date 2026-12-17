# Erste Schritte nach der Installation – VDR-Suite (Ubuntu / PPA)

Diese Anleitung richtet sich an Betreiber, die **VDR-Suite erstmals einrichten** möchten: vom Ubuntu-Paket über das erste Administratorkonto bis zum Webfrontend, den Aufnahmen und weiteren Benutzern. Sie beschreibt den auf den GitHub-Quellständen überprüften Ablauf, **keine bereits freigegebene universelle Produktivinstallation**.

> **Wichtig (Stand 17.10.2026):** Die experimentelle Ubuntu-/Debian-
> Paketierung liegt nach [PR #494](https://github.com/hotzenplotz5/vdr-suite/pull/494)
> auf [`main`](https://github.com/hotzenplotz5/vdr-suite/tree/main).
> Das bestehende [VDR-Suite-Test-PPA](https://launchpad.net/~hotzenplotz5/+archive/ubuntu/vdr-suite)
> lieferte im dokumentierten Oktober-Test für Noble 24.04 und Resolute 26.04 die drei VDR-Suite-Basispakete und
> `vdr-plugin-web` (amd64). Alle diese Pakete bleiben **experimentell**;
> die PPA-Installation auf einem bestehenden yaVDR ist nicht allgemein
> freigegeben. Vor jeder Installation Version, Architektur, VDR-ABI und
> vorhandene Dateien/Services prüfen. Der
> [P8-Installationsschutz](https://github.com/hotzenplotz5/vdr-suite/blob/main/docs/planning/packaging-p8-install-gate.md)
> darf nicht umgangen werden.

**Nachgewiesene Pakettests:** Der echte PPA-Bezug, die Installation,
Daemon-/HTTP-Laufzeit und VDR-Plugin-ABI wurden isoliert für
[Noble (Run #39038795095)](https://github.com/hotzenplotz5/vdr-suite/actions/runs/39038795095)
und
[Resolute (Run #39070097283)](https://github.com/hotzenplotz5/vdr-suite/actions/runs/39070097283)
geprüft. Das sind keine Hardware- oder Produktivmigrationstests.
Der damalige Daily-Status ist keine Aussage über aktuelle Launchpad-Rezepte. Aktuelle Kandidaten und deren Herkunft separat prüfen; siehe [Packaging-Status](../packaging/README.md).

## 1. Welchen Installationsfall habe ich?

| Situation | Vorgehen |
| --- | --- |
| **Neues, entbehrliches Ubuntu-24.04-Testsystem mit bestehendem, funktionierendem VDR** | PPA prüfen, Abhängigkeiten/Dateikonflikte prüfen und die *experimentellen* Pakete erst nach ausdrücklicher Entscheidung installieren. |
| **Bestehender yaVDR mit manuell installierter VDR-Suite** | **Nicht** per `apt install` darüberinstallieren! Zuerst Besitz/Kollisionen von Binärdateien, nginx, systemd, Konfiguration und SQLite mit dem [P6/P8-Migrationskonzept](https://github.com/hotzenplotz5/vdr-suite/blob/main/docs/planning/packaging-p8-yavdr-adoption-boundary.md) klären. |
| **Ubuntu 26.04 / andere Architektur / anderer VDR** | Verfügbarkeit und passende **VDR-ABI** separat prüfen; kein pauschales Funktionsversprechen. |
| **VDR-Suite läuft bereits** | Bei [Schritt 4](#4-dienste-webadresse-und-erster-aufruf) einsteigen; nichts neu installieren oder die Datenbank zurücksetzen. |

VDR-Suite **ersetzt VDR nicht**. Tuner, Sender, EPG, Aufnahmeverzeichnis, VDR-Timer und native Plugins müssen auf der VDR-Seite funktionieren. Ein VDR-Plugin mit falscher ABI darf nicht ungeprüft installiert werden.

## 2. Ubuntu-Pakete verstehen und PPA prüfen

Der [aktuelle Paketquellbaum](../debian/control) unterscheidet drei Basiskomponenten und zwei optionale Add-on-Pakete. Welche davon für das eigene System im PPA veröffentlicht sind, ist separat zu prüfen:

| Paket | Aufgabe |
| --- | --- |
| `vdr-suite-daemon` | Zentrale Suite mit Webfrontend, APIs, Identitäten und SQLite-Zustand |
| `vdr-plugin-suitebridge` | VDR-natives Plugin; muss exakt zur eingesetzten VDR-ABI passen |
| `vdr-suite-backend-agent` | Backend-Anbindung für lokale oder entfernte VDR-Systeme; Ersteinrichtung und Topologie bestimmen die tatsächliche Verwendung |
| `vdr-suite-addon-media-tools` | Optional: [Medienimport, Prüfung, HEVC-Shrink](../addons/media-tools/README.md) |
| `vdr-suite-addon-image` | Optional: [Bildergalerie](../addons/image-gallery/README.md) |

**Für eine bereits bestehende Installation nur lesen, nicht installieren:**

```bash
lsb_release -ds
dpkg-query -W 'vdr*' 2>/dev/null || true
apt-cache policy vdr-suite-daemon vdr-suite-backend-agent vdr-plugin-suitebridge \
  vdr-suite-addon-media-tools vdr-suite-addon-image
systemctl status vdr.service vdr-suite-daemon.service --no-pager
```

Ein neues, isoliertes Testsystem darf nach Prüfung der Paketquelle und einer bewussten Installationsfreigabe das PPA einbinden:

```bash
sudo add-apt-repository ppa:hotzenplotz5/vdr-suite
sudo apt update
apt-cache policy vdr-suite-daemon vdr-suite-backend-agent vdr-plugin-suitebridge \
  vdr-suite-addon-media-tools vdr-suite-addon-image
```

**Hier noch nicht blind installieren.** Für `vdr-plugin-suitebridge` müssen VDR-ABI und Paket-Abhängigkeiten passen; dafür kann zusätzlich die passende [Seahawk-VDR-PPA-Quelle](https://launchpad.net/~seahawk1986-hotmail/+archive/ubuntu/vdr-2.8.3) nötig sein. Ein PPA, das Launchpad **zum Bauen** verwendet, wird nicht automatisch zum APT-Repository des Nutzers. Vor der ersten Installation müssen außerdem vorhandene Dateien, systemd-Overrides, nginx-Snippets und `/var/lib/vdr-suite` auf Konflikte geprüft sein. Die derzeitige [P8-Installationsfreigabe](https://github.com/hotzenplotz5/vdr-suite/blob/main/docs/planning/packaging-p8-install-gate.md) ist für reale Übernahmen ausdrücklich noch blockiert.

Nach einer **separat geprüften und erlaubten** Installation lässt sich der tatsächliche Paketstand ausschließlich lesend prüfen:

```bash
dpkg-query -W vdr-suite-daemon vdr-suite-backend-agent vdr-plugin-suitebridge 2>/dev/null
dpkg -L vdr-suite-daemon
```

**Erstinstallation und Update sind verschieden:** Der aktuelle Debian-Quellstand versucht bei einer echten Erstinstallation mit systemd, den Daemon zu aktivieren und zu starten. Der gemeinsame First-Run des Daemons versucht anschließend die lokale Agent-Einrichtung, soweit die vorhandenen Voraussetzungen erfüllt sind. Ein unenrollter Agent wird vom Paket nicht direkt gestartet. Bei Updates bleibt der vorhandene Dienstzustand erhalten. Das ist der implementierte Ablauf, kein Nachweis für jedes veröffentlichte Paket oder jede Topologie. Die [gemeinsame Ersteinrichtung](planning/distribution-first-run-setup.md) und die [Paketübersicht](../packaging/README.md) beschreiben die Details. Bei bestehender Installation zunächst den tatsächlich laufenden Zustand prüfen, nicht vorsorglich Dienste neu starten oder neu enrollen.

## 3. Erste Datenbank: Was wird angelegt?

VDR-Suite verwendet eine **zentrale SQLite-Datenbank** (Standardpfad: `/var/lib/vdr-suite/vdr-suite.db`). Sie hält Suite-eigene Identitäten, Berechtigungen, Metadaten und weitere persistente Zustände. Der Backend Agent ist **kein separater Datenbankserver**.

- **Frische, geprüfte Installation:** Der Daemon bzw. die zuständigen Runtime-Repositories initialisieren ihre jeweils benötigten Schemata im konfigurierten Zustand. Die Datei wird nicht durch Import einer beliebigen SQL-Datei aus dem Quellbaum „vorbereitet“.
- **Bereits vorhandene Datenbank:** **Nicht neu initialisieren, löschen, austauschen oder blind migrieren.** Sie enthält womöglich Benutzer, Sitzungen, Grants, Medienzustände und aktive SQLite-WAL-Dateien.
- **Backup/Upgrade:** Eine konsistente Sicherung muss den laufenden SQLite-Schreibbetrieb und mögliche `-wal`/`-shm`-Dateien korrekt berücksichtigen. Nicht einfach die offene `.db` kopieren; vor einem Upgrade die tatsächlich unterstützte Schema-/Rollback-Strategie prüfen.
- **Keine Demo-Daten:** `database/testdata/sample-data.sql` ist Testmaterial, keine Erstinstallation. `database/migrations/` enthält keinen universellen produktiven Migrationsrunner.

Zum **reinen Nachsehen** (ohne SQLite-Änderung) eignen sich die Dienstkonfiguration und der Dateistatus:

```bash
systemctl cat vdr-suite-daemon.service
ls -ld /var/lib/vdr-suite 2>/dev/null
ls -l /var/lib/vdr-suite/vdr-suite.db* 2>/dev/null
```

Die Quelle der konkreten DB-Konfiguration ist entscheidend; der Paket-Service setzt `VDR_SUITE_DATABASE_PATH=/var/lib/vdr-suite/vdr-suite.db`. Mehr Hintergrund: [Datenbankverträge](../database/README.md).

## 4. Dienste, Webadresse und erster Aufruf

1. Prüfen, ob **VDR** und der **Suite-Daemon** laufen. Kein Dienst-Neustart nur zum Testen der Dokumentation.
2. Die installierte Paketkonfiguration prüfen: `/etc/default/vdr-suite-daemon`, systemd-Einheit und den tatsächlich aktiven HTTPS-Reverse-Proxy. **Keine Geheimnisse aus Konfiguration oder Journal veröffentlichen.**
3. Das mitgelieferte nginx-Snippet (`/etc/nginx/snippets/vdr-suite.conf`) aktiviert sich **nicht von allein**. Die Beispielkonfiguration verwendet den Pfad `/vdr-suite/`, leitet den Browser zu `/vdr-suite/frontend/` und proxyt intern zu `127.0.0.1:18080`. Die tatsächliche URL hängt vom eingerichteten HTTPS-Host und Proxy ab.
4. Diese HTTPS-Webadresse öffnen; niemals einen erfundenen Standardhost oder ein Standardpasswort voraussetzen.

Bei der Diagnose zunächst `systemctl status vdr-suite-daemon.service --no-pager`, VDR-Status und die aktive Reverse-Proxy-Konfiguration **nur lesend** kontrollieren. Der interne API-Port ist kein Ersatz für den abgesicherten Browser-Zugang.

## 5. Ersten Administrator anlegen

**MLD-Vorbereitung (nicht auf echtem MLD-System abgenommen):** Bei der ersten Installation
erscheint im Webfrontend automatisch die Einrichtung, solange noch kein
Administratorkonto existiert. Dort werden **nur Benutzername, Anzeigename und
Passwort mit Wiederholung** ausgefüllt und **„Administrator erstellen“**
ausgewählt. Es gibt keine weiteren Bestätigungsdialoge, keine Codes und
keinen Konsolenbefehl für diese Einrichtung.

**Sicherheitsgrenze dieser Vorabversion:** Die einmalige Ersteinrichtung
funktioniert von einem PC oder Smartphone im **direkt angeschlossenen privaten
Heimnetz** aus, beispielsweise über
`http://<MLD-IP>:18080/frontend/`. Der Daemon prüft dazu die tatsächliche
TCP-Gegenstelle und die lokale Netzmaske, nicht bloß einen HTTP-Header.
Die Einrichtung ist nicht für den Zugriff über das öffentliche Internet
freigegeben. Eine Portweiterleitung zum VDR-Suite-Daemon darf nicht bestehen.
Über **HTTP** werden Passwörter nicht transportverschlüsselt übertragen:
Daher ausschließlich ein vertrauenswürdiges, entsprechend geschütztes
Heimnetz verwenden; **HTTPS** ist, wenn eingerichtet, vorzuziehen.

Die vorhandene sichere interne Bootstrap-/Claim-Logik übernimmt die
Kontoanlage atomar; sie erzeugt die erforderliche einmalige Freigabe
automatisch im Backend. Der Benutzer sieht oder kopiert keine Secrets.
Nach erfolgreicher Anlage meldet sich der Browser regulär an; danach
erscheint ausschließlich die normale Anmeldung.

**Browser-Sitzungen auf MLD:** Bei direktem Zugriff mit
`http://<MLD-IP>:18080/frontend/` muss das Sitzungs-Cookie auch über
HTTP wieder an den VDR gesendet werden können. Der Browser-Login verwendet
deshalb **nur für verifizierte direkte HTTP-LAN-Verbindungen** ein Cookie
ohne `Secure`. Bei HTTPS hinter einem lokalen Reverse-Proxy und bei
anderen Verbindungen bleibt `Secure` gesetzt. `HttpOnly` und
`SameSite=Strict` gelten immer. Das ändert nichts daran, dass
**HTTP im Heimnetz Benutzername, Passwort und Sitzung unverschlüsselt
überträgt** – HTTPS ist klar vorzuziehen, und der Backend-Port darf
nicht ins Internet freigegeben sein.

**Abnahme nach dem Fix:** Admin einmalig anlegen; Anmeldung mit dem
korrekten Passwort; Webfrontend nach einem Seitenreload weiterhin
angemeldet; explizit abmelden; mit absichtlich falschem Passwort
eine verständliche deutsche Meldung erhalten; danach mit korrektem
Passwort wieder anmelden. Browser mit direktem HTTP und HTTPS/Proxy
getrennt prüfen. Formularreihenfolge: Benutzername, Anzeigename,
Passwort, Passwort bestätigen, mit Sichtbarkeitsschalter und sofortiger
Übereinstimmungsprüfung.

**Wichtig für MLD:** Im selben Heimnetz reicht der normale Browser auf
einem anderen Gerät; auf dem VDR selbst muss kein Browser installiert sein.
Diese Heimnetzfreigabe ist keine Anmeldung: Solange noch kein Administrator
existiert, könnte auch ein anderes Gerät im gleichen vertrauenswürdigen
Subnetz die Ersteinrichtung vornehmen. Gäste- und IoT-Netze sollten daher
vom VDR getrennt sein. Nach der ersten erfolgreichen Anlage greift nur noch
die reguläre Anmeldung. Installation und echte MLD-Abnahme sind vor einer
Freigabe erforderlich.

### Ersteinrichtung ist genau einmal möglich

Die Ersteinrichtung ist **einmalig pro Installation**, nicht pro Browser
oder Gerät. Die SQLite-Datenbank bewahrt die bereits verbrauchte
First-Admin-Freigabe auf. Ein erfolgreicher Claim sperrt jede erneute
Einrichtung dauerhaft, auch wenn später sämtliche Administratorkonten oder
-rechte deaktiviert beziehungsweise widerrufen werden. Bei älteren
Installationen ohne Claim-Nachweis verhindern auch vorhandene historische
Administrator-Grants (einschließlich inaktiver oder widerrufener Einträge)
eine erneute Ersteinrichtung. Es werden keine Konten, Passwörter, Rechte oder
Gerätekopplungen automatisch verändert.

Ein erneuter Claim wird auch bei direktem API-Aufruf mit **HTTP 409 Conflict**
abgewiesen. Abmelden, Browserwechsel, ein vergessenes Passwort und ein
VDR-Neustart geben den Dialog nicht wieder frei. Bei falschem Passwort bleibt
nur die normale Anmeldung; für die lokale Passwort-Wiederherstellung ist
`vdr-suite-human-account-recover` vorgesehen. Eine gelöschte Datenbank ist
keine zulässige Passwort-Wiederherstellung. Die reale MLD-Paket- und
Laufzeitabnahme bleibt davon unabhängig offen.

### Administratorpasswort vergessen – lokale Wiederherstellung

Hierfür gibt es **keinen anonymen Passwort-Reset im Web oder LAN**. Ein
berechtigter Betreiber meldet sich lokal auf dem VDR an und verwendet das
bereits implementierte, nur für `root` zugelassene Werkzeug
`vdr-suite-human-account-recover`. Es ändert **das Passwort eines bestehenden
Kontos** und legt keinen neuen Administrator an. Die vorhandenen Konten,
Actors und Rechte bleiben unverändert. Betroffene bestehende
Browser-Sitzungen werden widerrufen; anschließend meldet man sich mit dem
neuen Passwort regulär im Webfrontend an.

Der Recovery-Aufruf benötigt **zwei passende Angaben**: die bestehende
Konto-ID (`--account-id`) und den vorhandenen Loginnamen (`--login`).
Für die Konto-ID kann man die Datenbank **nur lesend** abfragen. Falls das
Werkzeug `sqlite3` auf dem betreffenden System installiert ist:

```bash
sudo sqlite3 -readonly /var/lib/vdr-suite/vdr-suite.db \
  "SELECT a.account_id, v.login_name
   FROM security_human_accounts AS a
   JOIN security_credentials AS c ON c.actor_id = a.actor_id
   JOIN security_basic_credential_verifiers AS v
     ON v.credential_id = c.credential_id
   WHERE a.active = 1
     AND c.credential_type = 'human-password'
     AND c.active = 1 AND c.revoked_at = ''
   ORDER BY v.login_name;"
```

Danach mit der ausgegebenen **Konto-ID des gewünschten Benutzers** und dem
zugehörigen Login auf dem VDR ausführen (die Platzhalter ersetzen):

```bash
sudo vdr-suite-human-account-recover \
  --account-id 'HIER_DIE_KONTO_ID' \
  --login 'admin'
```

Das Werkzeug fordert das neue Passwort **zweimal ohne Anzeige** an. Das
Passwort gehört weder in die Kommandozeile noch in eine Textdatei. Standard-
Datenbankpfad: `/var/lib/vdr-suite/vdr-suite.db`. Falls MLD einen anderen
Datenbankpfad verwendet, müssen die Abfrage und das optionale Argument
`--database` denselben **tatsächlich konfigurierten** Pfad verwenden.
Ein installiertes Paket muss das Werkzeug `vdr-suite-human-account-recover`
enthalten; seine Aufnahme in die MLD-Paketierung ist gesondert zu prüfen.

**Nicht** die Datenbank löschen, die Admin-Rolle entfernen oder einen neuen
First-Admin-Claim versuchen, um das Passwort zurückzusetzen. Recovery
widerruft nur betroffene Anmeldesitzungen und rotiert das bestehende
Passwort-Credential. Details: `man vdr-suite-human-account-recover` sowie
[ADR-0066](adr/ADR-0066-unclaimed-server-first-admin-bootstrap-recovery.md).

### MLD-Testfälle für Kontoanlage und Passwort-Recovery

Die folgenden Prüfschritte betreffen ausschließlich eine isolierte
Testinstallation mit vollständiger Sicherung; keine produktive Datenbank für
den Test löschen oder zurücksetzen:

1. Auf einem **noch nicht eingerichteten** MLD-System vom PC im selben Heimnetz
   den ersten Administrator über das Webformular anlegen und anmelden.
2. Abmelden, den Browser wechseln und den VDR neu starten: Es muss jeweils
   die **normale Anmeldung** erscheinen, niemals ein erneuter First-Admin-Dialog.
   Ein erneuter Claim muss serverseitig abgewiesen werden.
3. Auf der Testinstallation die bestehende Konto-ID ermitteln und mit dem
   lokalen Root-Werkzeug das Passwort dieses Kontos ändern. Danach darf
   **ausschließlich das neue Passwort** funktionieren; das alte darf weder
   neue Logins noch vorherige Browser-Sitzungen legitimieren.
4. Prüfen, dass Konto-ID und vorhandene Berechtigungen unverändert bleiben
   und die Ersteinrichtung auch nach der Wiederherstellung gesperrt bleibt.

Den MLD-Paketumfang einschließlich des Recovery-Werkzeugs vor dem praktischen
Test gesondert prüfen.

**Teststatus MLD:** Der Quellstand ist inzwischen in `main` enthalten,
benötigt jedoch weiterhin eine echte MLD-Paket- und Laufzeitabnahme.
Dokumentationstests sind kein Nachweis einer ausgelieferten Funktion.

## 6. Erstes Backend, Sender, EPG und Aufnahmen

Nach der Anmeldung zuerst ein tatsächlich erreichbares VDR-Backend auswählen. Die Weboberfläche zeigt Backends samt Online-/Offline- und Zugriffsstatus. Ein Backend ist **nicht automatisch** allein durch Installation eines Agents verbunden.

| Prüfung | Woran erkennt man ein sinnvolles Ergebnis? |
| --- | --- |
| **Backend-Status** | Das ausgewählte VDR-Backend ist sichtbar und meldet einen plausiblen Online-/Berechtigungsstatus. |
| **Kanäle und EPG** | Die erwarteten Sender und aktuelle/kommende Sendungen erscheinen; VDR muss selbst Sender- und EPG-Daten haben. |
| **Aufnahmen** | Vorhandene VDR-Aufnahmen erscheinen samt Details; Zugriffspfade und Dateirechte müssen zur echten VDR-Konfiguration passen. |
| **Timer** | Ein bestehender Timer kann betrachtet werden; erst danach eine neue Aufnahme gezielt und berechtigt ausprobieren. |
| **Wiedergabe** | Bild, Ton, Stoppen, ggf. Spulen/Untertitel auf dem *wirklich verwendeten* Browser/TV prüfen; ein Vorschaubild ist kein Wiedergabenachweis. |

Die lokale SuiteBridge-Anbindung und ein zusätzlich registrierter Backend Agent sind unterschiedliche Möglichkeiten. Bei zusätzlichen Geräten muss der Agent gesondert konfiguriert und sicher eingeschrieben werden. In der Paket-Agent-Vorlage ist die Control-Plane-URL absichtlich ungültig, bis sie vom Betreiber gesetzt wird. Niemals private VDR-Plugin-Ports einfach ins Internet freigeben.

## 7. Die Reiter im Webfrontend

Die tatsächlich vorhandene Navigation im Quellstand umfasst:

| Bereich | Typischer erster Schritt |
| --- | --- |
| **Home** | „Was läuft jetzt“, Now/Next, aktuelle Sender, zuletzt aufgenommene und empfohlene Inhalte entdecken. |
| **Live TV / Kanäle** | Sender wählen, Sendungsinformationen ansehen und auf unterstützten Quell-/Client-Kombinationen live abspielen. |
| **EPG / Zeitleiste** | Programm in der Zeitachse erkunden und Sendungsdetails öffnen. |
| **Aufnahmen** | Aufnahmen durchsehen, suchen, Detailseite/Artwork ansehen, passende Wiedergabe starten. |
| **Genres** | Filme und Serien nach Genres entdecken, soweit Quellen und Metadaten vorliegen. |
| **Suche** | Aufnahmen, EPG-Einträge und Personen recherchieren. |
| **Kanäle sortieren** | Reihenfolge ansehen und – nur bei vorhandener Berechtigung und funktionierender Backend-Anbindung – verändern. |
| **Timer** | Bestehende Aufträge und ihre VDR-Zuordnung prüfen, berechtigte neue Timer anlegen. |
| **SearchTimer** | Automatische Such-/Aufnahmeregeln prüfen und bei vorhandenem Backend-Support verwalten. |
| **OSDTeletext / HbbTV / Fernbedienung** | Über die jeweilige Live-TV- oder Companion-Oberfläche verwenden, **wenn** der aktuelle Sender, das Plugin, der Server und der Client die Funktion anbieten. Keine universellen eigenen Hauptreiter versprechen. |
| **Einstellungen** | Sprache, Konto/Zugriffe, Backend-Informationen und unterstützte Medien-/Darstellungsoptionen prüfen. |

Siehe die [echten Screenshots in der README](../README.md#screenshots--vdr-suite-web-frontend). Nicht alle Backend-Funktionen stehen für jeden Benutzer, Sender oder Client zur Verfügung.

## 8. Einstellungen im Webfrontend

Unter **Einstellungen** zunächst in dieser Reihenfolge vorgehen:

1. **Sprache** (Deutsch/Englisch) und die angezeigte Backend-Auswahl prüfen.
2. **Backendinfo** ansehen: Name/ID, Onlinezustand, Zugriff, Schreibrechte, Timer- und Aufnahmenberechtigungen. Anzeige einer Berechtigung ist kein Freibrief, sie zu umgehen.
3. **Kontenverwaltung** (nur mit globalen Adminrechten): Konto, Zugriff, Anmeldung und Geräte/Sitzungen – siehe unten.
4. **Medien-/Transcoding-Einstellungen** nur anpassen, wenn die dazugehörige Server-Funktion angeboten wird. Ein backendbezogener Encoderwert kann den Deployment-Standard überschreiben; die Verfügbarkeit von VAAPI und reale Performance müssen gesondert geprüft sein.
5. **Artwork/Metadaten**: Externe Anbieter und optionale Tokens nur über unterstützte Konfigurations-/Secret-Quellen konfigurieren; kein API-Token in GitHub oder ein öffentliches Frontend eintragen. Fehlende Cover bedeuten nicht automatisch einen Datenbankfehler.
6. **Frontend/EPG-Anzeige und Fernbedienung**: Anzeigeinformationen und Bedienhilfe prüfen; technische System-, nginx- oder Serviceeinstellungen sind nicht automatisch über den Browser editierbar.

## 9. Multiuser: weitere Personen, Rechte und Geräte

**Human Accounts** sind echte Konten auf dem Server, nicht bloß Profile oder voneinander getrennte Browser-Lesezeichen.

1. Als erster Administrator zu **Einstellungen → Benutzer-/Kontenverwaltung** wechseln.
2. **Benutzer hinzufügen**: Loginname, Anzeigename und initiales Passwort vergeben. Neue Konten erhalten **nicht automatisch Berechtigungen**.
3. Konto auswählen und unter **Zugriff** die vom Server angebotenen **Berechtigungen und Geltungsbereiche** zuordnen. Ein Grant kann global oder backendbezogen sein; gewöhnlichen Benutzern nur die benötigten Lese-, Wiedergabe- oder Timer-Rechte geben.
4. Unter **Anmeldung** Credentials und unter **Geräte/Sitzungen** aktive Sessions prüfen. Bei Bedarf ausdrücklich widerrufen; das kann eine sofortige Abmeldung auslösen.
5. In einem **separaten privaten Browserfenster** als neuer Benutzer anmelden: Stimmt die angezeigte Backend-Auswahl? Kann der Benutzer genau die erlaubten Dinge und keine administrativen Änderungen ausführen?
6. **Mindestens einen nutzbaren Administrator behalten.** Die Serverlogik schützt gegen das Entfernen der letzten verwendbaren Administrator-Autorität. Ein Admin-Konto nicht als normalen Fernsehzuschauer-Zugang verteilen.

Die Optionen im Zugriffsdialog kommen vom **Server**; die Oberfläche darf keine beliebigen Rechte frei erfinden. Die Plattform kennt auch **technische Device-Identitäten** für TV-/App-Clients: Bei unterstützter Kopplung folgt auf eine Pairing-Anfrage erst eine Admin-Genehmigung, dann eine einmalige Geräte-Credential-Ausgabe und **separat** zugewiesene Geräte-Berechtigungen. Ein TV ist danach **nicht** automatisch Administrator. Pairing und dauerhafter App-Login müssen auf dem echten Zielgerät geprüft werden. **Personenprofile und Familien-Personalisierung nicht mit den bereits vorhandenen Accounts/Grants gleichsetzen.**

Vertiefung: [Benutzer und Grants](../api/accounts-and-grants.md), [TV-/Gerätekopplung](../api/device-pairing.md), [Geräteadministration](../api/device-administration.md).

## 10. Erste Inbetriebnahme abhaken

- [ ] Ubuntu-Version, VDR-Version, ABI und **tatsächlich installierte** Paketversionen geklärt.
- [ ] Beim bestehenden System: keine ungeprüfte Übernahme durch APT; alle fremden Dateien und SQLite-State erhalten.
- [ ] VDR-Tuner, Sender und VDR-Aufnahmen arbeiten schon ohne Suite.
- [ ] Dienste und HTTPS-Reverse-Proxy sind kontrolliert eingerichtet; keine privaten VDR-Provider öffentlich erreichbar.
- [ ] SQLite-Datenbank wurde ohne manuellen SQL-Import im richtigen Pfad initialisiert.
- [ ] Erster Admin einmalig beansprucht; Bootstrap-Secret sicher verworfen; Login funktioniert.
- [ ] Backend online, EPG und Aufnahmen plausibel; mindestens **ein realer** Live-/Aufnahme-Abspieltest mit Bild und Ton.
- [ ] Timer-/Aufnahmenänderungen nur mit expliziten Rechten getestet.
- [ ] Weitere Benutzer mit minimalen Rechten angelegt und getrennt getestet.
- [ ] Falls genutzt: TV/App-Pairing, Credential-Aufbewahrung und Gerätegrants geprüft.
- [ ] Backup, Update-/Rollback-Plan, Speicherplatz, HTTPS und Datenschutz geregelt.

## 11. Häufige Stolperstellen

| Symptom | Zuerst prüfen |
| --- | --- |
| **Paket fehlt / Abhängigkeit nicht erfüllbar** | Paketversion/Ubuntu-Serie/Architektur per `apt-cache policy`; VDR-ABI und nötige eigene APT-Quelle. |
| **Paketinstallation verweigert fremde Dateien** | **Nicht** `dpkg --force-overwrite` nutzen. P6/P8-Kollisionsschutz befolgen und Eigentümer von Binärdatei, nginx, systemd und DB klären. |
| **Daemondienst läuft nicht** | Tatsächlich installierte Paketversion, Dienstzustand, First-Run und Journal prüfen; ältere Testpakete können abweichendes Startverhalten haben. |
| **Browser zeigt 404 / keine Anmeldung** | Tatsächlichen HTTPS-Pfad, nginx-Include, Proxy-Prefix und Browser-Session prüfen, nicht blind neue Ports freigeben. |
| **Erster Admin lässt sich nicht claimen** | Bereits beanspruchter Server? Kurzlebiges Secret abgelaufen oder schon verbraucht? Richtige Datenbank und Route? Setup ist keine wiederholbare Passwort-Rücksetzung. |
| **Keine Sender/EPG/Aufnahmen** | Native VDR-Daten, Plugin-/Agent-Verbindung, Backendwahl, Dateirechte und Benutzer-Grants unterscheiden. |
| **Video ohne Ton / kein Seek** | Client, Codec, MediaSession, Backend und getestetes Wiedergabeprofil prüfen; Screenshots/EPG-Daten belegen das nicht. |
| **Neuer Benutzer sieht nichts** | Konto aktiv, **Grants explizit gesetzt**, richtiger Backend-Scope, neue Anmeldung und eigener Backend-Zugriff? |
| **TV verbunden, aber ohne Inhalt** | Pairing-Genehmigung allein genügt nicht: Geräte-Credential und getrennte Gerätegrants kontrollieren. |

## Weiterführende Dokumentation

- [README und echte Web-Screenshots](../README.md)
- [Einführung / vorhandene Installation](getting-started.md)
- [Packaging-/PPA-Arbeitsstand](https://github.com/hotzenplotz5/vdr-suite/blob/main/docs/planning/packaging-launchpad-ppa.md)
- [Installations- und Migrationsgrenzen](https://github.com/hotzenplotz5/vdr-suite/blob/main/docs/planning/packaging-p8-install-gate.md)
- [Erste Admin- und Recovery-Architektur](adr/ADR-0066-unclaimed-server-first-admin-bootstrap-recovery.md)
- [Multiuser-Kontoverwaltung](development/post-phase69-multiuser-administration-usability.md)
- [Dokumentationsstartseite](index.md)
