# MLD 6.6: First-run package integration (MLD.F2.5/F2.6)

Canonical source: **`main`** (MLD integration consolidated 10 November 2026).
The former `work/mld66-skippy-feedback-20261027` branch is retained as
historical test evidence, not a package source. The proven libcurl proxy
and Basic-auth fixes, repeat-safe first-run, shared staging, and direct LAN
HTTP media-cookie fix are now on `main`. Skippy reported working Live-TV
(direct and MLD-embedded) and recording playback, while Pit confirmed
Agent synchronization and functioning timer creation/deletion on their
previously assembled test builds. The November consolidation did not establish hardware acceptance of its exact package revision. Later December tester reports document partial real-host behavior and unresolved Media Tools import failures; see the dated sections below. The exact deployed recipe/package revision and complete end-to-end acceptance remain unverified. This remains an **MLD recipe integration contract**. The MLD BitBake recipe is **not stored
in this repository**; it must explicitly adopt these source-level hooks.
The MLD recipe remains an adapter to the [shared distribution first-run staging contract](../../docs/planning/distribution-first-run-setup.md). Debian/Ubuntu/yaVDR already include the common units and first-install package hooks. Their first-boot runtime behavior, like MLD's, still needs real system verification.

## Aktueller Einstieg

Dieses Dokument ist der Rezept- und Betriebsvertrag, nicht das Entwicklungstagebuch. [CURRENT](../../docs/CURRENT.md) führt Projektstatus, [Media Tools](../../addons/media-tools/ROADMAP.md) den Importabschluss und [PERM](../../docs/planning/media-path-permissions.md) den gemeinsamen Medienpfadvertrag. [Unveränderte vollständige frühere Fassung](https://github.com/hotzenplotz5/vdr-suite/blob/0d91e08adb68e9cabaeb26f65919b22f73f97c66/packaging/mld66/README-first-run.md) enthält alle ursprünglichen Testerberichte und SHA-Nachweise.

## Build: Bitmap-Untertiteldecoder und Image Gallery

Der Bitmap-Untertiteldecoder ist ein Core-Wiedergabehelper, nicht Teil der
Image Gallery. Im Gegensatz zu den externen FFmpeg-Programmen der Media
Tools benötigt er beim Kompilieren die Ziel-Sysroot-Entwicklungsdateien
für libavcodec, libavformat und libavutil. In BitBake entsprechend
`DEPENDS += "ffmpeg"` und das Cross-pkg-config (class pkgconfig) verwenden.
Vor dem Build prüfen:

```sh
${PKG_CONFIG:-pkg-config} --exists libavcodec libavformat libavutil
${PKG_CONFIG:-pkg-config} --modversion libavcodec libavformat libavutil
```

Vollständige Pakete fordern `bitmap-subtitle-worker` zusätzlich zu
`build-installable` explizit an. `BUILD_DIR` muss bei Build und Install
identisch sein (Default in mk/common.mk: `$(CURDIR)/.build`).
Nach dem Build muss `vdr-suite-bitmap-subtitle-decode` dort ausführbar
vorliegen; nach dem Staging unter `usr/sbin/` des Paketbaums.
Das separate Gallery-Target `stage-image-gallery-runtime` benötigt
diesen Helper nicht. Install-only-Targets kompilieren nicht; die
CXX=/bin/false-Sicherung beim Runtime-Staging bleibt absichtlich erhalten.

## Optionales Wetter-Add-on

Ein separates MLD-Rezept kann `make stage-weather-runtime DESTDIR=<isolierter-Paketbaum> PREFIX=/usr` verwenden. Das Target liefert nur Wetter-Metadaten und das optionale Webmodul, ohne Build, Zugangsdaten, Provider-Konfiguration oder automatische Aktivierung. Weatherforecast bleibt ein eigenständiges, optionales natives VDR-Plugin. Externes MLD-Rezept und echte Installation sind noch nicht abgenommen.

## Media Tools: distributionsübergreifende Paketinstallation (ADDON-SIM)

Die bisherigen MLD-Laufzeittests sind noch nicht abgenommen. Der neue
Agent benötigt im normalen Dienstbetrieb keine zusätzlichen Startparameter.
Vorhandene Startparameter bleiben kompatibel.

Das reguläre Add-on-Paket liefert drei Worker, die bestehende
`addon.json` im libexec-Verzeichnis mit dem beim Paketbau ermittelten
`packageSha256` und die unveränderte beschreibende share-Metadatei samt
Inventar. Die beiden bisherigen Administratorfreigaben sind für dasselbe
vertrauenswürdig installierte Paket auf Core und Agent nicht mehr nötig.
Widerrufene Freigaben und ausdrückliche Deaktivierung bleiben wirksam.
Bei abweichenden Remote-Builds braucht Core weiterhin unabhängig
beschaffte, backendbezogene Vertrauensdaten; die Meldung des Agents genügt nicht.

Das externe MLD-Rezept kann denselben Build-Schritt nach dem finalen
Strippen der Worker auf dem isolierten Paketbaum ausführen:

```sh
python3 "${S}/tools/addons/stage_media_tools_runtime.py" \
    --package-root "${D}" --source-commit "${SRCREV}"
```

Dieser Schritt gehört in den Paketbau (finale Bytes, nicht auf den
installierten Host). Die normale Paketinstallation legt einmalig die
root-eigenen Verzeichnisse `/etc/vdr-suite/addon-sources` und
`/etc/vdr-suite/addon-approvals` und darin die vorhandene
`rectools.import-running.lock` an. Die leere Lock-Datei muss bei Updates
und Deinstallation erhalten bleiben; sie ist keine Freigabedatei.
Der Debian-Postinst zeigt die wiederholsichere Initialisierung.
Bestehende Quellenkonfiguration und Rechte bleiben erhalten.

Die alten Issuer-Skripte bleiben für Legacy-Installationen verfügbar;
sie gehören nicht mehr zum normalen Paketinstallationsablauf. Für die
lesende Prüfung des endgültigen entpackten Paketbaums bzw. des installierten
Hosts gibt es das vorhandene distributionsunabhängige Diagnoseskript
[`diagnose_mld_media_tools_approvals.py`](../../tools/addons/diagnose_mld_media_tools_approvals.py).
`--root` wählt den absoluten Paketbaum; ohne Argument gilt der installierte
Host. `PACKAGE_HANDLER_HASH=MATCH`, `PACKAGE_MANIFEST_PAIR=MATCH` und
`PACKAGE_INVENTORY_HASHES=MATCH files=7` belegen die Konsistenz der finalen
Paketbytes. Die Prüfung erwartet das reale Inventarschema mit `files` als
Pfad-Dictionary und gibt keine Hashes, Pfade oder Zugangsdaten aus. Sie
verändert keine Dateien und ist keine Ausführungsfreigabe. Lock- und
Legacy-Status im entpackten Paketbaum sind keine Hostdiagnose.
Eigene Quell-/Videoverzeichnisse müssen wie bisher für das Agent-Konto
und dessen systemd-Sandbox zugänglich sein. Die genaue Paketrevision und der vollständige Auftragsabschluss müssen auf MLD noch bestätigt werden; gemeldete Teil-PASS siehe Media-Tools-Roadmap.

## MLD: Laufenden Import-Worker und Agent prüfen (12. Dezember 2026)

Wenn der Import nach der Indexerstellung fehlschlägt und keine
`MEDIA_IMPORT_WORKER_DIAG`-Zeile erscheint, das vorhandene
[read-only Laufzeit-Diagnoseskript](../../tools/addons/diagnose_mld_media_tools_runtime.sh)
in Version 5 ausführen. Journalzugriffsfehler oder keine sichtbaren Einträge werden nicht als null Fehler ausgegeben. Direkt herunterladbar aus den
[GitHub-Sources](https://raw.githubusercontent.com/hotzenplotz5/vdr-suite/main/tools/addons/diagnose_mld_media_tools_runtime.sh).

```sh
sh diagnose_mld_media_tools_runtime.sh
```

Die Ausgabe enthält Diagnosemarker im tatsächlich laufenden Agent
(`/proc/PID/exe`), im installierten Agent und im installierten Import-Worker,
die jüngsten passenden Diagnosezeilen (altes und neues Fehlerformat, sieben
Tage über sichtbare Systemstarts hinweg), vorhandene Paketversionen,
FFmpeg-/FFprobe-Versionen und MPEG-TS-/AAC-/libx264-/H.264-BSF-Listen sowie
die vorhandenen Accountability-/SQLite-Fehlerzähler. Optional mit Python 3
und administrativem Zugriff: konfigurierte Quell- und Zielverzeichnisse
im Mount-Namespace und unter der DAC-Identität des laufenden Agents,
inklusive ACL-Metadaten, freiem Platz/Inodes, vorhandenem .update-Marker
und Anzahl der Staging-Einträge auf der obersten Zielebene sowie Metadaten
des separaten Aufnahme-Import-Locks im Ziel (kein Öffnen oder flock). Keine
Medienpfade, Backend-ID, Dateinamen oder Rohjournale in der Ausgabe.
Der Zugriffstest ist indikativ (keine echten Schreibtests, kein LSM-/Capability-
Nachweis); FFmpeg-Listen stammen aus der Diagnoseshell. Der Staging-Zähler
belegt weder vollständige Abwesenheit von Teilimporten noch Duplikatfreiheit.
Ein gesperrter Core-Auftrag kann nur über den bestehenden Vorgangsstatus
bzw. die nachfolgende Core-Diagnose aufgeklärt werden. Die Marker sind keine vollständige
Quellstands- oder Integritätsprüfung; optimierte Builds können das
Stage-Literal aufteilen, obwohl die Phasenmeldung korrekt ausgegeben wird
(lokal mit -O2 und echter Worker-Ausgabe nachgewiesen). Bei unlesbaren Prozessdateien kann
die Abfrage in der vorhandenen administrativen Shell wiederholt werden.
Kein neuer Import, keine Dienstneustarts, keine ACL- oder Lock-Änderungen.
Die Lock-Datei im Aufnahmeverzeichnis nicht manuell löschen.

## MLD.3: Gezielte Diagnose eines bestehenden Importauftrags (13.12.2026)

Bei bereits erfolgreicher nativer Wiedergabe und weiterhin `outcome_unknown` zuerst
im Webfrontend beim vorhandenen Auftrag „Vorgang prüfen“ wählen. Falls der
Status ungeklärt bleibt, die Operations-ID aus „Technische Angaben“ verwenden.
Kein erneuter Import. Für Pit bzw. den Betreiber des Core-Hosts steht das
[lesende Python-Skript](../../tools/addons/diagnose_mld_media_import_operation.py)
zur Verfügung. Im vorhandenen Quellcheckout:

```sh
python3 tools/addons/diagnose_mld_media_import_operation.py --operation 'EXAKTE_OPERATIONS_ID'
```

Der laufende Daemon bestimmt die Hauptdatenbank über VDR_SUITE_DATABASE_PATH;
alternativ ist ein tatsächlich bekannter absoluter Hauptdatenbankpfad per
--database möglich. Keine Suche in beliebigen Datenbanken, kein Root-Wechsel,
keine Rechteänderung. Bei Zugriffsmangel meldet das Skript einen konkreten
Diagnoseblocker; dann nur den zuständigen Betreiber um dieselbe lesende Abfrage
bitten. Python 3 mit sqlite3-Stdlib erforderlich.

Ausgabe: Core-Zustand, ursprünglicher Command/Receipt/Result, Referenz- und
Payload-Abgleich, Art des Aufnahmebelegs, Zeitpunkte von Abschluss und
Cache-Refresh, Anzahl wörtlich passender nativer Aufnahmeidentitäten,
Readback-Notice und deren Zustellstatus. Keine Pfade, Titel, Hashes, Payloads
oder Zugangsdaten. Die kanonische Dateisystemauflösung durch Core wird nicht
nachgebildet; null wörtliche Treffer sind kein endgültiger Beweis für
fehlende native Identität. Die Diagnose ist kein Readback und löst keine
Reconciliation, Bereinigung oder erneute Ausführung aus.

## MLD-Praxisabnahme – Rückmeldungen vom 6. Dezember 2026

**Aktueller Bezug:** Die MLD-01–07- und IMG-01-Arbeiten sind als damalige Teilbefunde archiviert. Maßgeblich für offene Media-Tools-Arbeit ist die [Media-Tools-Roadmap](../../addons/media-tools/ROADMAP.md); Image Gallery hat ihre [eigene Roadmap](../../addons/image-gallery/ROADMAP.md). Am 12.12. meldete skippy erfolgreiche Transcodierung, Veröffentlichung, native Wiedergabe und Sprungmarken; der Core-Auftrag blieb `outcome_unknown`. Exakte MLD-Rezept-/Paketrevision, korrekter Auftragsabschluss und vollständige Lebenszyklusabnahme sind offen. Keine Wiederholung eines bestätigten Imports allein wegen der Doku.

[Vollständiger früherer Abschnitt](https://github.com/hotzenplotz5/vdr-suite/blob/0d91e08adb68e9cabaeb26f65919b22f73f97c66/packaging/mld66/README-first-run.md#mld-praxisabnahme--rückmeldungen-vom-6-dezember-2026) — historischer Nachweis, kein neuer Arbeitsauftrag.

### Paketadapter und konkrete Quellenkonfiguration

Die geschützte Lock-Datei ist ein langlebiger Synchronisations-Inode, keine
manuelle Freigabe. Das MLD-Paket muss die wiederholsichere Initialisierung
aus [dem Debian-Postinst](../../debian/vdr-suite-addon-media-tools.postinst)
bei der normalen Paketinstallation übernehmen, nicht in den Worker oder
Agent verlagern. Root-eigene, nicht gruppen-/weltbeschreibbare Verzeichnisse;
die leere Datei muss für den Agent lesbar sein (normalerweise 0644).
Bestehende Datei weder ersetzen noch löschen, auch nicht bei Update oder
Deinstallation; vorhandene unsichere Pfade nicht stillschweigend ändern.
Pits tatsächliche Datei und der externe Rezept-Hook sind noch unbestätigt.

Import- und Aufnahmeverzeichnis müssen nach der bestehenden Import-Policy
verschiedene, nicht ineinander liegende reale Verzeichnisse sein. Wenn
`/data/video` tatsächlich der Aufnahme-Root ist, ist
`/data/video/Filme` kein zulässiger Import-Root. Eine separate Quelle neben
dem Aufnahme-Root konfigurieren (z. B. `/data/Filme`, sofern vorhanden);
keine produktiven Dateien automatisch verschieben. Auch Symlink-Komponenten,
Agent-Leserechte, Ziel-Schreibrechte und systemd-Sandbox sowie die
Stabilitätszeit frisch kopierter Filme prüfen. Ein Hash-Match allein beweist
weder eine lebende Agent-Verbindung noch verfügbare Quellen.

#### MLD-Rückmeldung 9. Dezember: Zielrechte und Quellenpfad

Historisch: Agent `vdr`, VDR-Aufnahmeziel `/data/tv` root:root 0755, fehlender Schreibpfad im systemd-Namespace; FFmpeg/FFprobe unter /usr/bin bestätigt. Native DAC-/ACL-Rechte und effektive systemd-ReadWritePaths getrennt prüfen; kein 0777, keine Gruppe root, keine rekursive Rechtekorrektur. Helmut meldete `invalid_sources` für /data/MP4; tatsächlichen kanonischen Pfad und getrennte Import-/Aufnahmewurzeln prüfen, keine automatische Verschiebung. Aktueller [PERM-Vertrag](../../docs/planning/media-path-permissions.md).

[Vollständiger früherer Abschnitt](https://github.com/hotzenplotz5/vdr-suite/blob/0d91e08adb68e9cabaeb26f65919b22f73f97c66/packaging/mld66/README-first-run.md#mld-rückmeldung-9-dezember-zielrechte-und-quellenpfad) — historischer Nachweis, kein neuer Arbeitsauftrag.

### MLD-02 / IMG-01.3: Rückmeldung vom 8. Dezember 2026

Pit berichtet über einen korrigierten x86-Nightly-Paketbau, weiterhin
fehlende Media-Tools-Betriebsbereitschaft und HEIC-Decoderfehler.
Der externe BitBake-Rezeptstand bleibt unbestätigt.

Der Media-Tools-Adminstatus enthält den konkreten lesenden
`agentReadinessReason` der vorhandenen Core-Prüfung. Bei
`import_capability_missing` zuerst die im Webfrontend konfigurierten
Importverzeichnisse und Agent-Laufzeitbeobachtung prüfen. Ein laufender
systemd-Dienst ohne gültige Importquelle meldet nicht automatisch die
Import-Capability. Der Agent protokolliert Änderungen des lokalen
Quellbeobachtungsstatus als `Media Import source observation: ...`
(z. B. `source_unavailable`, `import_lock_unavailable`, `handler_unavailable`,
`scan_empty`, `sources_reported`), ohne Pfade oder Heartbeat-Spam.
Die Diagnose ist unabhängig von der Autorisierung.

Image Gallery übernimmt die Linkerflags und lädt libheif-Plugins explizit.
Der installierte Helper unterstützt die lesende `--decoder-info`-Abfrage;
die Details und der direkte Dekodiertest stehen im
[Image-Gallery-README](../../addons/image-gallery/README.md#read-only-heicheif-diagnostics).
Tatsächliche Paket-/Host-Abnahme bleibt separat erforderlich.

### MLD-07: Live-Provider-Capability (Rückmeldung 8. Dezember 2026)

Helmut meldet `live_provider_capability_unavailable` beim Start von Live-TV.
Der Fehler entsteht in der Provider-Abfrage vor dem Encoder-/Streamstart.
Die allgemeine SVDRP-CAPS-Anzeige allein belegt den konkreten NLCAP-Vertrag
nicht. Das vorhandene lesende Diagnosewerkzeug
`sh tools/mld66-live-readonly-diagnostics.sh --caps` prüft zusätzlich
`NLCAP 1` auf dem SVDRP-Kompatibilitätspfad, die Standard-Socketpfade,
tmpfiles-Konfiguration und protokollierte Control-Plane-Starts.

Die MLD-Rezeptintegration muss die vorhandene
`packaging/systemd/vdr-suite-live.conf` bzw. gleichwertige private
Laufzeitverzeichnisse vor VDR-Start bereitstellen. Das eigenständige
Plugin-Makefile installiert nur die Pluginbibliothek; das gemeinsame
`install-phase65-live-socket-runtime`-Target stellt die tmpfiles-Datei
im isolierten Paketbaum bereit. Abweichende Socketpfade müssen in den
beteiligten Prozessen übereinstimmen. Socket-Existenz und SVDRP-NLCAP
belegen noch keinen erfolgreichen privaten Unix-Handshake.
Keine Rechteänderung, kein Service-Neustart und keine Umgehung der
Provider-Autorisierung aus der Diagnose ableiten. Tatsächlicher MLD-Fehler
und externe Rezeptintegration bleiben bis zum Host-Nachweis offen.

### MLD-06: praktische Lebenszyklusmatrix

Für jedes Add-on an einer regulären Paketinstallation auf MLD und
Ubuntu/yaVDR prüfen: installieren, automatisch erkennen, aktivieren,
konfigurieren, tatsächlich nutzen, aktualisieren, deaktivieren,
deinstallieren. Administrative Einstellungen dürfen nicht vom aktiven
Menüpunkt abhängen. Erlaubte Benutzerzugriffe, deaktivierter Zustand,
temporäre Backend-Störung und Entfernen des Pakets getrennt prüfen.
Konfiguration und Originaldaten erhalten; keine zusätzlichen manuellen
Freigabedateien oder Prüfsummenrotation.

| Add-on | Reale Nutzung / Update-Abnahme | MLD | Ubuntu/yaVDR |
| --- | --- | --- | --- |
| Media Tools | Scan, Vorschau, Import, HEVC-Shrink, Paketupdate ohne Freigabe | offen | offen |
| Image Gallery | Lokale Quelle, Raster/Cover Flow, Vollbild, Formate, Update | teilweise von Pit berichtet; neuer Stand offen | offen |
| Musik | Quelle, Wiedergabe, Navigation/Home, Update/Entfernen | offen | offen |
| IPTV | Quellen-/Senderkonfiguration, Wiedergabe, Update/Entfernen | offen | offen |

Commit, Package-Version, Build-/Workflow-Link und beobachtetes Ergebnis je
Test notieren. Externe MLD-BitBake-Änderung, Paketinstallation und
Geräteabnahme wurden hier nicht durchgeführt.

## MLD binary version identity (24 November 2026)

Skippy reported `source-unversioned` in **Installierter VDR-Suite-Stand**.
This is the literal compile-time fallback of
`core/runtime/include/ServerBuildIdentity.h`, not proof of which Git
revision or package was installed. The canonical `VERSION` file exists
(`0.14.1` as of this note), and `mk/common.mk` injects
`-DVDR_SUITE_SERVER_VERSION=...` into `CXXFLAGS` for the normal build.
The MLD recipe lives outside this repository. Verify that its actual
**daemon** compile/link invocation preserves the Makefile's version macro
and does not override `CXXFLAGS` without reinserting it; changing only the
Media-Tools add-on package does not repair an already built daemon.
For release builds, pass the value of the checked-out `VERSION` file
through `VDR_SUITE_SERVER_VERSION` and verify the installed daemon's
reported version after the normal package deployment. This documents
an integration check; it does not claim the external recipe or MLD
binary has been fixed.

## Consolidated main acceptance (10 November 2026)

The owning MLD BitBake recipe must point to the tested `main` revision,
not the old work branch. Its package must contain the shared first-run
service/path, the `vdr-suite-backend-agent-autostart` helper, and the
MLD `vdr:vdr` Agent account. Keep the MLD VDR service itself unchanged.

Focused source tests (run without waiting for CI):

```sh
make test-mld-agent-first-run test-systemd-unit-contract
make test-backend-agent-client
node web/frontend/tests/test_searchtimer_workflows_runtime.js
```

Do not mistake successful Agent enrollment for complete interactive
functionality. Fresh MLD installations still need validated automatic
`vdr.live` and `vdr.timer` provider ownership and a measured media
transcode performance profile for encoder mode `auto`. Browser SearchTimer
creation in `main` remains staged/inactive; direct editing/activation needs
a separate authorized feature completion, not replacement by legacy UI.

## F2.6 MLD root-VDR versus Agent service account (05 November 2026)

Pit confirmed on the MLD test system that the installed Agent unit says
`User=root` and `Group=root`, although a `vdr` user was later added
manually. The improved first-run check names the exact rejection:
`AGENT_BOOT_PREFLIGHT=BLOCKED: installed Agent service is not ready for initial setup: service-user`.
The VDR itself runs under root by MLD policy and must **not** be changed.

The candidate BitBake `.bbappend` now explicitly provisions the separate
`vdr:vdr` **Agent service account** using Yocto `useradd.bbclass`;
installs the unchanged reviewed `packaging/systemd/vdr-suite-backend-agent.service`
(`User=vdr`, `Group=vdr`) into `${systemd_system_unitdir}`;
and stages the protected root-owned `/var/lib/vdr-suite/backend-agent`
directory with mode 0700, ready for the existing first-run helper's verified
ownership handoff. It does not modify MLD `vdr.service`, create enrollment
tokens or grant the Agent root privileges. The previously added executable
first-run helper remains included.

**External recipe integration:** The owner must merge `inherit useradd` and
the `USERADD_*`/`GROUPADD_*` settings with any existing MLD account
definitions, check whether another MLD package already owns the `vdr`
account, and verify `${systemd_system_unitdir}`, `${S}`, package ownership
and `SRCREV` in the real BitBake environment. Since the external recipe
cannot be read here, these facts are not claimed as verified. The contained
staging regression checks the exact staged helper, reviewed unit, private
directory and unchanged MLD root-VDR, **not** the real `useradd`
preinstall, BitBake package manager or first boot. Source regression passing
alone does not mean an MLD test package was built.

## F2.6 missing autostart helper: targeted BitBake overlay candidate

A new MLD live diagnostic (03 November 2026, 22:05 CET) establishes:
`vdr-suite-first-run.service` is installed and its job is reached,
but systemd skips it because
`ConditionPathExists=/usr/sbin/vdr-suite-backend-agent-autostart` is unmet.
`FIRST_RUN_HELPER=NOT_INSTALLED` confirms that the executable is absent.
The agent consequently remains disabled and unenrolled. This is **not**
evidence for changing MLD's channels.conf symlink or SVDRP transports.

A concrete minimal package correction is prepared at
[`meta/recipes-vdr/vdr-suite/vdr-suite_%.bbappend`](meta/recipes-vdr/vdr-suite/vdr-suite_%.bbappend).
It appends the normal BitBake `do_install` task to install the **existing**
VDR-Suite helper from `${S}/tools/vdr_suite_backend_agent_autostart.py`,
assigns it to `${PN}` through `FILES`, and declares required Python
runtime modules. The package build **fails** if the pinned `SRCREV` lacks
that source file or the target `sbindir` differs from `/usr/sbin`.
There are no new enrollment commands, alternate binaries, or ad-hoc
actions for MLD users.

**Integration boundary:** The `.bbappend` is a candidate in the VDR-Suite
source tree and is not read by the external MLD build system until the
maintainer places/adapts it in the owning `MLD-6/meta-mld` layer.
The actual MLD recipe and its `S`, `SRCREV`, `FILES` package split
and effective Python package names are inaccessible and **not verified**.
A shell-only staged-payload test can verify the copy semantics but is
not a BitBake package build. The next acceptance must inspect the
built package's executable `/usr/sbin/vdr-suite-backend-agent-autostart`
and its interpreter dependencies, then observe the first-run systemd job
on a fresh MLD image. **MLD_RECIPE_APPLIED=NO;
MLD_PACKAGE_BUILD=NOT_RUN; REAL_FIRST_RUN=NOT_VERIFIED.**

## What the MLD recipe must do

The native MLD package build/install context (not the browser) owns all
privileged operations. **The actual installed MLD recipe payload has not been
verified.** That recipe must include the existing Suite binaries: daemon,
Backend Agent, enrollment tool, Agent administrator, and
`vdr-suite-backend-agent-autostart`. It must also stage the existing
`backend-agent.conf` and `vdr-suite-daemon` environment file, plus the
reviewed `vdr-suite-backend-agent.service` unit.

1. After the usual `make install-runtime DESTDIR=...` and
   `make install-systemd DESTDIR=...` staging steps (system package layout
   `PREFIX=/usr`, or the recipe's explicit native directory variables), run the **opt-in**
   `make stage-mld-first-run-config` target (compatibility adapter for the shared
   `make stage-distribution-first-run-config`) on that same separate
   `DESTDIR` with the actual installed MLD channel-selection path and
   the real VDR channels.conf. The local standard uses the already
   installed daemon on `http://127.0.0.1:18080` and does not need TLS
   certificates. A remote Control Plane still requires HTTPS and, if
   needed, an existing trusted CA. For the reported MLD layout,
   `/etc/vdr/channels.conf` is a link to the selected channel list;
   this is supported. **Never use an arbitrary remote HTTP endpoint.**
2. Ensure the package's installed Daemon really loads its staged
   `/etc/default/vdr-suite-daemon` file and the Agent unit runs as its
   existing reviewed **non-root** `vdr` account with access to its
   private `/var/lib/vdr-suite/backend-agent` state directory. The
   daemon and Agent must use the *same* Control Plane SQLite database
   path. The MLD recipe must own these service/account/path facts;
   this repository has not verified its external BitBake metadata.
3. Install the shared systemd units `vdr-suite-first-run.service` and
   `vdr-suite-first-run.path` via the existing `make install-systemd` contract
   and preserve the packaged daemon unit's `Wants` dependency. Once VDR and
   the Suite daemon are started, the daemon starts the common one-shot
   `/usr/sbin/vdr-suite-backend-agent-autostart --auto-first-run`
   **automatically as root, without user interaction**. If the MLD recipe
   provides a native install/first-boot hook instead, it must call the
   **same** shared `--installer-onboard` entrypoint, not implement
   another enrollment path. That shared helper checks
   the local topology, prepares an enrollment only when genuinely absent,
   starts the existing Agent only for pending first enrollment, waits for
   authenticated Agent/health/channel readback, and enables its
   existing unit for future boots. An existing active Agent is checked
   instead of re-enrolled.
4. On a first-run failure, preserve the pending enrollment/identity,
   never reissue a token speculatively, and retry the same installer-owned
   entrypoint only after the original precondition is corrected. The exact current MLD recipe/package and reboot/interrupted
   resume remain **unproven**; older tester builds do not prove this revision. Do not print secrets or ask skippy to run
   root commands.
5. After the first admin is created or signs in, the existing browser
   retrieves `/api/backends/default/health` and displays the
   opt-in `localBackendSetup.status`. `ready` requires a fresh
   identity, lease, backend health, and channel observation. The browser
   does not start services, issue enrollments, or elevate permissions.

### Example package-build wiring (illustrative)

The package build uses the local Loopback origin when no explicit HTTPS
origin is supplied. It must still supply the actual MLD VDR channels.conf path. This
is not an instruction for end users and should not run on a live machine.

```sh
make stage-mld-first-run-config \
  DESTDIR="$MLD_PACKAGE_STAGING_ROOT" \
  MLD_FIRST_RUN_CHANNELS_CONF_PATH=/etc/vdr/channels.conf \
  MLD_FIRST_RUN_CA_CERTIFICATE_PATH="$MLD_INSTALLED_CA_PATH"
```

The regular `make install` deliberately does **not** invoke this target.
The MLD recipe must install the shared units or supply an equivalent native
first-boot hook; the repo cannot edit the external BitBake recipe it does
not contain. Do not confuse
packaging-stage PASS with functional MLD setup or real Live-TV acceptance.

## Blocking/verification notes

- The same-host Agent can now reach the packaged Daemon through the exact
  built-in loopback endpoint `http://127.0.0.1:18080`. This does **not**
  allow external HTTP Agents. Remote Agent links still require HTTPS.
  The existing MLD browser URL is not used to discover Agent credentials.
- The helper currently requires the packaged Agent unit to run as the
  non-root `vdr` account, with known systemd fragment and no unreviewed
  Agent drop-ins. If MLD chooses a different service account, that is an
  explicit platform integration gap; do not run the Agent as root.
- Real MLD package file paths, service permissions, and the BitBake
  post-install execution order remain **unverified**. `vdr.service`
  and `vdr-suite-daemon.service` must actually be running for the
  installer-owned activation.
- `--installer-onboard` resumes a still-pending enrollment without
  creating another token. If a crash leaves a protected identity behind
  while the packaged Agent is inactive, it checks the existing unit and
  identity before starting **that same Agent**, then waits for an
  authenticated lease and Channel observation. It refuses unknown
  units or mismatched identities; it never re-enrolls.
- `MLD_FIRST_RUN_CA_CERTIFICATE_PATH` is optional when the MLD trust
  store already validates its HTTPS origin. Otherwise the recipe can
  supply an **existing trusted CA certificate path**, preserved by
  staging on repetition; an existing different configured CA path is
  never replaced. Staging does not issue certificates or weaken TLS.
- Host reboot and skippy's browser/live-TV acceptance are MLD.F2.6.
- No new Agent, HTTP mutation route, privileged browser workflow,
  package dependency, branch or PR is introduced here. The shared first-run
  one-shot and path units are new but use the existing Agent entrypoint.

## F2.6 verified integration boundary (03 November 2026)

- **MLD recipe directory (maintainer-reported, not independently fetched):** [`MLD-6/meta-mld`, `wrynose-ng`, `meta/recipes-vdr/vdr-suite`](https://gitlab.com/MLD-6/meta-mld/-/tree/wrynose-ng/meta/recipes-vdr/vdr-suite?ref_type=heads), recorded on 19 October in [`mld66-pit-runtime-evidence-20261019.md`](../../docs/development/mld66-pit-runtime-evidence-20261019.md). The `.bb` filename/content, effective recipe revision, package install, systemd activation, service account and database mapping remain **unverified** because this GitLab directory cannot currently be read. The separately public [`mld-dev`](https://gitlab.com/MLD-6/mld-dev) `scarthgap` KAS entrypoint is not proof of the actual `wrynose-ng` recipe payload.
- **External GitLab changes:** NONE. No recipe update, MLD BitBake package build, or MLD first-boot activation has been performed or claimed.
- **Available shared source:** `make install-systemd` stages the daemon, Backend Agent, first-run one-shot and `.path` units. `make stage-mld-first-run-config` delegates to the same validated staging implementation used by other distributions; `--auto-first-run` reuses the existing enrollment and Agent activation. These are source contracts, **not** confirmation of actual recipe inclusion.
- **Debian/Ubuntu/yaVDR:** commit [`46828dd6`](https://github.com/hotzenplotz5/vdr-suite/commit/46828dd62806dc571f17ddd7c2a91e09a559b07c) adds a systemd unit reload ahead of first-install starts in both package hooks. Package regression passed in [VDR-Suite CI run 41592697774](https://github.com/hotzenplotz5/vdr-suite/actions/runs/41592697774). Actual systemd start, enrollment, and channel readback on a VDR host remain unverified.
- **Outstanding MLD adapter work:** read the maintainer-reported `vdr-suite` recipe in `wrynose-ng` and verify that it installs the shared unit and helper files and that the Daemon's `Wants` plus the MLD package/boot ordering actually trigger the one-shot. Apply only missing recipe wiring in the owning GitLab repository when accessible; do not copy enrollment logic.
- **Read-only diagnostics portability:** `tools/mld66-readonly-inventory.sh` and `tools/mld66-live-readonly-diagnostics.sh` now prefer the installed native `svdrpsend` CLI for optional `CAPS 1` checks and fall back to the MLD `svdrpsend.sh` variant only when the native executable is absent. The live diagnostics additionally expose `vdr-suite-first-run.service`/`.path` states. Productive SuiteBridge traffic remains on the existing native SVDRP socket path; no service or enrollment change is implied.
- **Acceptance:** `SOURCE_CONTRACT=AVAILABLE`, `DEBIAN_PACKAGE_REGRESSION=PASS`, `MLD_RECIPE_INTEGRATION=NOT_VERIFIED`, `MLD_PACKAGE_BUILD=NOT_RUN`, `AUTO_FIRST_BOOT=NOT_VERIFIED`, `REAL_VDR_LIVE_TV=NOT_VERIFIED`. A passing disposable package install with service starts suppressed is not a first-boot test.


### LIVE-PERF.6 calibration helper

The shared runtime staging target includes `vdr-suite-media-calibrate`
in `$(BINDIR)`; the standard system layout is `/usr/bin`.
The native recipe must include this executable in the matching runtime
package, with its Python 3 standard library and FFmpeg/FFprobe dependencies.
If it uses an explicit native directory override, retain that configuration.
The wizard protocol is verified with `vdr-suite-media-calibrate --wizard-contract`
(expected `vdr-suite-media-calibrate-wizard=2`); this performs no benchmark.
Do not install an additional legacy copy in `/usr/local/bin`.
The external MLD recipe and real installed helper remain unverified.


### Automatic initial media calibration

The common `vdr-suite-first-run.service` invokes the packaged
`/usr/bin/vdr-suite-media-calibrate --first-run --real-seconds 15` after
daemon activation, independently of local Agent enrollment. It creates
the configured performance profile only when absent, preserving any
existing measurements. A failed or unsupported calibration does not
prevent the running daemon or Agent onboarding. Ensure the native MLD
package stages the current shared first-run unit and helper, with Python
3 and FFmpeg/FFprobe support; do not benchmark in BitBake staging or
duplicate the calibration implementation. No actual MLD installation
evidence for this new behavior exists yet.

### PERM: Native media rights and service write paths

The existing `tools/addons/configure_media_tools_paths.sh` now has an optional
`--reconcile VIDEO_ROOT SOURCE_ROOT [SOURCE_ROOT ...]` maintenance mode for a
stopped Backend Agent. Supply the actual recording root and explicitly reviewed
source roots in the existing inventory order. This updates only the Suite-owned
`20-media-tools.conf` path list, preserves the source inventory and separate
administrator drop-ins, and reloads the systemd configuration without restarting
the agent. No Linux ownership, mode or ACL is changed. The host-account
writability probe is advisory; the running agent's effective namespace is
separately verified by the existing import preview. It is not a new activation
step for ordinary users. The MLD recipe must provision the actual local media
rights separately for the distribution-selected service identity (native media
group or targeted ACL), without recursive changes, root-group membership, or
world-writable directories. A Suite account/role or web-entered path alone is
not a Linux privilege grant. Automatic package/first-run and source-editor
integration and real MLD acceptance remain pending.

#### PERM.1/3/5: Native package policy (source candidate)

The shared, existing `stage-distribution-first-run-config` and MLD adapter
`stage-mld-first-run-config` accept optional native recipe inputs
`DISTRIBUTION_MEDIA_WRITE_ROOTS` / `MLD_MEDIA_WRITE_ROOTS` and
`DISTRIBUTION_MEDIA_ACL_ROOTS` / `MLD_MEDIA_ACL_ROOTS` (space-separated
canonical absolute paths without shell or tmpfiles glob syntax). The MLD
recipe must obtain these roots from its actual VDR/media configuration;
there are no guessed defaults in Core. For the reported /data/tv root, if
confirmed by the package maintainer, both write and ACL root can be /data/tv.
Include other exact distribution-owned media roots only if intended. Omit
ACL roots when the native service account/group already has sufficient DAC
rights. The staged Agent unit supplies its actual non-root User to the ACL.

The vendor `20-media-tools.conf` contains only optional ReadWritePaths entries,
so a missing mount does not by itself prevent Agent startup. Native tmpfiles
`a+` applies a named access ACL to an existing explicitly selected directory,
without recursion or creating media directories. It does not repair existing
nested directories, existing ACL masks, read-only filesystems or missing
ancestor traversal. Never grant a broad /data tree merely to cover unknown
sources. The package's normal tmpfiles/daemon-reload lifecycle must apply
these files before the next Agent start (on boot or native package install);
no automatic service restart is introduced. Existing /etc overrides keep
normal systemd precedence. First-run accepts only the root-owned, path-only
known drop-in; other directives or drop-ins retain the existing checks.

Example recipe build inputs, not commands for Pit or ordinary users:
`MLD_MEDIA_WRITE_ROOTS=/data/tv MLD_MEDIA_ACL_ROOTS=/data/tv` if /data/tv is
the actual distribution-selected root. The optional package files must be
included by the external recipe; the candidate bbappend lists their ownership.
This source candidate is not yet a verified MLD package or real film import.

The candidate MLD bbappend now directly consumes the optional recipe
variables in its existing do_install step using the shared staging tool.
It also includes a native package postinst prepend: when installed on a
running target, invoke systemd-tmpfiles for the named package policy and
reload unit definitions before the existing package startup hook. During
image construction it performs neither live action; normal boot applies
tmpfiles. No service is restarted. The owning external recipe must merge
these hooks with its native account, actual mounted media roots and package
lifecycle; this overlay is not active merely because it exists in the Suite
repository. A running Agent needs its normal next start to take new
ReadWritePaths into its namespace. Actual MLD BitBake and mount ordering
remain NOT_VERIFIED.

PERM: Für das tatsächliche VDR-Ziel auch `MLD_MEDIA_RECORDING_ROOT` setzen.
Beispiel für einen vom MLD-Rezept bestätigten Standardpfad:

```bitbake
MLD_MEDIA_WRITE_ROOTS = "/data/tv"
MLD_MEDIA_ACL_ROOTS = "/data/tv"
MLD_MEDIA_RECORDING_ROOT = "/data/tv"
```

Die optionale Regel für `/data/tv/.update` ergänzt die gezielte Verzeichnis-ACL:
ein bereits root-eigener VDR-Refreshmarker kann vom unprivilegierten Agent
aktualisiert werden, ohne dass seine Eigentümer oder der Inode geändert
werden. Andere Quellen bleiben unverändert. Bestehende verschachtelte,
nicht beschreibbare VDR-Titelordner benötigen weiterhin eine native gezielte
Rechtezuordnung; keine rekursive Reparatur. Die neue isolierte CI-Fixture
verwendet den echten Import-Worker, FFmpeg und VDR-Index mit root-eigenem
Aufnahmeziel und unprivilegiertem Worker sowie (wenn vorhanden) dem realen
systemd-Mount-Namespace. Ein tatsächlicher MLD-Import samt Wiedergabe bleibt
ein separater Hostnachweis.


#### PERM.7: Integrationscheckliste für das externe MLD-Rezept

Der gemeinsame [PERM.7–12-Vertrag](../../docs/planning/media-path-permissions.md)
wird in der Suite weiterentwickelt. Das bisherige Drei-Variablen-Beispiel
bleibt kompatibel. Ein ausdrücklich gesetztes `MLD_MEDIA_RECORDING_ROOT`
wird nun selbst in die native Schreibpfadliste aufgenommen; eine
Wiederholung in `MLD_MEDIA_WRITE_ROOTS` ist nicht mehr notwendig.
`MLD_MEDIA_ACL_ROOTS` bleibt ein separater Opt-in. Eine gewöhnliche
Importquelle nur zum Lesen gehört nicht in diese beiden Schreiblisten.

Für Pit: Den vorhandenen
[bbappend-Kandidaten](meta/recipes-vdr/vdr-suite/vdr-suite_%25.bbappend)
in den tatsächlichen Layer übernehmen bzw. mit dessen bestehendem
`do_install`, Benutzeranlage und Paket-Hook zusammenführen, nicht als
zweiten unabhängigen Postinst betreiben. Der MLD-VDR bleibt root,
der Backend-Agent bleibt vdr:vdr. Bei bestätigtem /data/tv genügt
weiterhin die oben gezeigte explizite Konfiguration. Prüfen:

- Paket enthält die bestehende Agent-Unit und
  `vdr-suite-backend-agent.service.d/20-media-tools.conf` im nativen
  systemd-Unit-Verzeichnis sowie
  `/usr/lib/tmpfiles.d/vdr-suite-media-tools.conf`; First-Run-Helfer
  `/usr/sbin/vdr-suite-backend-agent-autostart`, Python 3 (core/modules)
  und die gemeinsamen First-Run-Units bleiben erforderlich.
- Das Ziel-Image benötigt systemd-tmpfiles mit POSIX-ACL-Unterstützung
  und ein ACL-fähiges, beschreibbares Zieldateisystem. Die tatsächliche
  Yocto-Paketaufteilung und systemd-Buildoption im externen Layer prüfen;
  kein unbestätigter MLD-Paketname wird vorausgesetzt.
- Image-Bau: nur DESTDIR schreiben; bei Live-Paketinstallation führt der
  vorhandene Hook die gezielte tmpfiles-Regel und daemon-reload aus.
  Beim Boot normale tmpfiles-Anwendung; der gemeinsame First-Run-Helfer
  kann sie nach erkanntem VDR-Start erneut anwenden, damit der vorhandene
  .update-Marker berücksichtigt wird. Der laufende Agent übernimmt neue
  ReadWritePaths erst beim nächsten regulären Start. Keine erzwungenen
  Neustarts im Hook.
- Wird ein Laufwerk erst später eingehängt, gilt eine vor dem Mount
  angewandte ACL nicht automatisch für das neue Dateisystem. Mount und
  effektive Dienstrechte prüfen; automatische Mount-/Laufzeit-Reconciliation
  und Default-ACL-Vererbung sind PERM.8/9, noch nicht implementiert.
  Eine Änderung der vorhandenen Web-Quellenliste allein gewährt keine
  nativen Rechte. Nicht mit einem rekursiven setfacl kompensieren.
- Upgrade: Benutzer, Backend-ID, Quelleninventar, Aufnahmen, bestehende
  Administrator-Drop-ins und Dateieigentümer erhalten. Paket-Hook darf
  keine laufenden Aufträge unterbrechen.
- Zieltest nach regulärem Neustart des Agenten: Unit und effektive
  ReadWritePaths prüfen; tatsächlichen Mount und ACLs des Aufnahme-Roots
  und der bestehenden .update-Datei prüfen. Im Web eine MP4- und MKV-Datei
  importieren, automatische Sichtbarkeit und Wiedergabe im echten VDR
  sowie Erhalt der Quellen und vorhandener Aufnahmen bestätigen. Neue
  Quelle mit bereits vorhandenen Leserechten hinzufügen und erneut testen;
  noch fehlende native Rechte bei später hinzugefügten Wurzeln als
  PERM.9-Restbefund separat erfassen.

Exakte externe MLD-Rezeptrevision, BitBake-Build und Zielinstallation dieses Kandidaten bleiben unbestätigt. Frühere reale Wiedergabe ist als Teilbefund in der Media-Tools-Roadmap dokumentiert; korrekter Abschluss offen. Kein neuer Paketbau ist für einen bereits installierten
Agenten allein aufgrund dieser Dokumentationsänderung erforderlich; für die
Nutzung der vereinfachten Build-Eingaben ist der entsprechende neue
Quellstand beim nächsten regulären Paketbau zu verwenden.

### PERM.7–10 – Lokale Pfade zur Laufzeit

Die MLD_MEDIA_* Angaben konfigurieren das Paket beim Bau. Für spätere
Änderungen kann die Hostadministration in /etc/default/vdr-suite-daemon
zusätzlich konkrete Verzeichnisse benennen. Beispiel für eine Importquelle
mit gewünschter Quellbereinigung, ohne Vererbung auf neue Unterverzeichnisse

```sh
VDR_SUITE_MEDIA_WRITE_ROOTS="/data/video/Filme"
VDR_SUITE_MEDIA_ACL_ROOTS="/data/video/Filme"
VDR_SUITE_MEDIA_INHERIT_ROOTS=""
```

Alle drei Listen sind standardmäßig leer. Leerzeichen trennen absolute
Pfade ohne Leerzeichen oder Platzhalter. INHERIT muss eine Teilmenge von ACL
sein und ACL eine Teilmenge von WRITE. Das Aufnahmeziel kann ebenfalls
eingetragen werden. Bereits vom Paket gewährte Rechte bleiben bestehen.

Beim Start des eingerichteten lokalen Systems und beim Speichern der
Importordner prüft vdr-suite-first-run.service die exakte Schnittmenge
von Hostliste und lokalem Inventar. Nach Änderungen der Hostliste den
First-Run-Dienst erneut starten oder die Quellen erneut speichern.
Voraussetzung ist die aktive vdr-suite-first-run.path für Änderungen
im Betrieb. Fehlende Mounts nach dem Einhängen erneut abgleichen.
Verlinkte Pfade oder für Dritte beschreibbare Elternordner werden abgelehnt.

Der Dienst verwaltet nur sein eigenes 30-vdr-suite-media.conf unter /run.
Ändert es sich, übernimmt ein kompatibler Agent den neuen Namespace durch
einen eigenen Neustart an der Befehlsgrenze. VDR bleibt aktiv. Bei Entfall
einer Quelle entfällt deren dynamischer Eintrag. Bestehende ACLs bleiben
erhalten. Keine rekursive Reparatur. Eine restriktive ACL-Maske, explizite
Modi oder Dateisysteme ohne POSIX-ACL können Rechte weiterhin begrenzen.

Die Einstellungen zeigen die letzte lokale Agentensicht für die passende
Inventarrevision. Die Meldung ist maximal 120 Sekunden alt. Ein ro-Mount
kann vom Host oder vom Dienst-Namespace stammen. Schreibzugriff auf die
Wurzel garantiert keine Löschrechte in Unterordnern. Ungeklärte
Löschaufträge werden durch den Abgleich nie wiederholt.

### PERM.11 – BitBake und spätere lokale Änderungen

Für eine vom Standort gewünschte, erst bei Auswahl wirksame Freigabe
unterstützt das mitgelieferte bbappend beispielsweise

```bitbake
MLD_MEDIA_MANAGED_ROOTS = "acl=/data/video/Filme"
```

Der Wert ist standardmäßig leer. Diesen Pfad aus den statischen WRITE-
und ACL-Listen heraushalten. Die bestehende Freigabe für das native
VDR-Ziel bleibt unabhängig davon. Das bbappend übernimmt auch die
First-Run-Service- und Path-Units. Im externen Layer auf eindeutigen
Paketbesitz und die Wants-Abhängigkeiten des Daemons achten.

Bei installiertem PERM.11-Stand kann der Betreiber dasselbe Beispiel
als einzelne Zeile `acl=/data/video/Filme` in der root-eigenen Datei
`/etc/vdr-suite/media-paths.conf` verwenden. Dafür ist kein weiterer
Paketbau nötig. Die Datei enthält die vollständige lokale Auswahl.
Vorher die [Rangfolge und Pfadregeln](../../docs/planning/media-path-permissions.md#perm11--gemeinsamer-paketvertrag)
beachten. Nach einem Upgrade die aktualisierte Path-Unit beim nächsten
regulären Start laden oder den bestehenden First-Run-Dienst gezielt
aufrufen. Den effektiven Zugriff in den Einstellungen kontrollieren.
Ein offener Löschauftrag bleibt ein eigener Vorgang.

### PERM.14 – Automatische Rechte für Importverzeichnisse

Falls MLD für einen Standort einen eigenen Medienordner bereitstellt,
kann das Rezept mit `MLD_MEDIA_MANAGED_ROOTS = "children=/mnt/import"`
die automatische Freigabe seiner als Quellen gespeicherten direkten Unterordner aktivieren. Der Pfad ist ein Beispiel.
Ohne bekannten Medienordner bleibt die Vorgabe leer. Keine persönlichen
Ordner ins allgemeine Rezept eintragen. Das gleiche Format ist in der
lokalen Datei aus PERM.11 möglich. Die Rangfolge aus PERM.11 gilt weiter.

Der Benutzer speichert Pfad und Anzeigenamen. Die Suite gleicht die Rechte
automatisch ab, auch für schon vorhandene Quellen. Bei gemischten Beständen
mit reinen Lesequellen nur einzelne Schreibpfade freigeben. Das Löschen von
Quelldateien benötigt weiterhin eine ausdrückliche Bestätigung. Einzelheiten und Grenzen im
[PERM-Vertrag](../../docs/planning/media-path-permissions.md#perm14--automatischer-zugriff-auf-importquellen).

### PERM.15 – MLD-Neuinstallation ohne individuelle Medienpfade

Alle vier optionalen Werte `MLD_MEDIA_MANAGED_ROOTS`,
`MLD_MEDIA_WRITE_ROOTS`, `MLD_MEDIA_ACL_ROOTS` und
`MLD_MEDIA_RECORDING_ROOT` können für das native tv/video-Layout leer
bleiben. Keine persönlichen Verzeichnisse im Rezept eintragen.

Der gemeinsame Helper erkennt den nativen VDR-Aufnahmepfad auch
vor dem ersten Speichern einer Importquelle. Für eine bereits
lesbare, root-eigene direkte Unterquelle des nativen Video-Containers
(z. B. Filme) kann er die fehlende Access-ACL hinzufügen. Die
Paketdatei `/usr/lib/vdr-suite/native-media-layout.conf` deklariert
lediglich das MLD-Layout `mld-tv-video`; sie enthält keinen absoluten
Pfad. Der Container ergibt sich erst zur Laufzeit aus dem privilegiert
verifizierten VDR-Aufnahmeziel. Abweichende Verzeichnislayouts bleiben
über die bestehende Host-/Paketpfadrichtlinie konfigurierbar.

Beim Übernehmen der aktualisierten generischen bbappend-Integration
darauf achten, dass auch die beiden relativen Wants-Links unter
`vdr-suite-daemon.service.wants/`, die Layoutdeklaration und der
Live-Upgrade-Hook ins MLD-Paket gelangen. Der bestehende MLD-Staging-
Aufruf erzeugt die beiden Links und die Layoutdeklaration ebenfalls.
Dies funktioniert auch bei einer eigenen MLD-Daemon-Unit, ohne diese
zu ersetzen oder VDR als anderen Benutzer starten zu müssen.

Nach dem Paketupdate im First-Run-Journal nach
`MEDIA_PATH_RECONCILIATION=APPLIED` und ggf.
`MEDIA_NATIVE_SOURCE_ACL=APPLIED` suchen. Im Runtime-Drop-in müssen
das Aufnahmeziel und die gespeicherte Importquelle erscheinen;
der tatsächliche Zugriff des Agents ist im Webfrontend zu prüfen.
`findmnt` ist dafür keine Voraussetzung.

Startet MLD VDR direkt ohne Kommandozeilenargumente, ermittelt der
Helper das laufende Aufnahmeziel zunächst über die vorhandene
SuiteBridge-Abfrage `VPATH 1` auf dem lokalen SVDRP-Port (Standard
6419). Die Verbindung wird dem tatsächlichen VDR-Prozess zugeordnet;
ein zusätzlicher Eintrag des Aufnahmeverzeichnisses im BitBake-Rezept
ist nicht erforderlich. Ein erfolgreicher Live-Nachweis erscheint
als `MEDIA_NATIVE_RECORDING_ROOT=VPATH_VERIFIED` im First-Run-Journal.
Die bestehende conf.d-Erkennung bleibt als Fallback erhalten.
