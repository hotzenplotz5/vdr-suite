python3 -I -B - <<'PY'
import ctypes, errno, importlib.machinery, importlib.util, json, os, pwd, secrets, select, signal, subprocess, time
from pathlib import Path
UNIT = "vdr-suite-backend-agent.service"
HELPER = "/usr/sbin/vdr-suite-backend-agent-autostart"
SOURCES_DIR = Path("/etc/vdr-suite/addon-sources")
results = []
signal.alarm(900)  # Gesamtlimit ohne externes timeout-Werkzeug

def report(state, name, why=""):
    results.append(state)
    print(f"{state:8} {name} {why}".rstrip())

def why(e):
    # Nie den Meldungstext ausgeben: er kann Konfigurationsinhalte enthalten.
    if isinstance(e, OSError):
        return f"{type(e).__name__} errno={e.errno} {os.strerror(e.errno) if e.errno else ''}"
    return type(e).__name__

def run(*a):
    try:
        return subprocess.run(a, capture_output=True, text=True, errors="replace", timeout=20).stdout.strip()
    except (OSError, subprocess.SubprocessError) as e:
        return "NICHT_VERFUEGBAR " + why(e)

def identity(unit):
    pid = run("systemctl", "show", unit, "-p", "MainPID", "--value")
    if not pid.isdecimal() or int(pid) <= 1:
        return None
    try:
        f = dict(l.split(":", 1) for l in Path(f"/proc/{pid}/status").read_text().splitlines())
        ident = {"pid": int(pid), "uid": int(f["Uid"].split()[3]), "gid": int(f["Gid"].split()[3]),
                 "groups": [int(g) for g in f["Groups"].split()]}
        print(f"{unit}: pid={pid} Uid={f['Uid'].split()} Gid={f['Gid'].split()} Groups={ident['groups']}")
        return ident
    except (OSError, KeyError, ValueError) as e:
        print(unit, "Identitaet nicht lesbar:", why(e))

def in_service(ident, action):
    """action() im Mount-Namespace und unter UID/GID/Gruppen des Dienstes."""
    r, w = os.pipe()
    child = os.fork()
    if not child:
        os.close(r)
        try:
            for s in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP):
                signal.signal(s, signal.SIG_IGN)
            ns = os.open(f"/proc/{ident['pid']}/ns/mnt", os.O_RDONLY)
            if ctypes.CDLL(None, use_errno=True).setns(ns, 0x00020000):
                raise OSError(ctypes.get_errno(), "setns")
            os.setgroups(ident["groups"]); os.setgid(ident["gid"]); os.setuid(ident["uid"])
            out = action()
        except BaseException as e:
            out = {"error": why(e)}
        os.write(w, json.dumps(out).encode()); os._exit(0)
    os.close(w)
    data, end = b"", time.monotonic() + 20
    while select.select([r], [], [], max(0, end - time.monotonic()))[0]:
        chunk = os.read(r, 65536)
        if not chunk:
            break
        data += chunk
    else:
        try: os.kill(child, signal.SIGKILL)
        except ProcessLookupError: pass
    os.close(r)
    # Ein Kind im D-Zustand (Netzlaufwerk) darf die Diagnose nicht anhalten.
    for _ in range(20):
        if os.waitpid(child, os.WNOHANG)[0]:
            break
        time.sleep(0.1)
    try:
        return json.loads(data)
    except ValueError:
        return {"error": "Zeitueberschreitung oder Abbruch"}

def attempt(fn):
    try:
        fn(); return "PASS", ""
    except OSError as e:
        return "FAIL", why(e)

def rights(label, ident, path):
    if not ident:
        for k in ("lesen", "schreiben", "loeschen"):
            report("UNTESTED", f"{label} {k} {path}", "Dienst laeuft nicht")
        return False
    name = os.path.join(path, f".vdr-suite-diagnose-{secrets.token_hex(8)}")
    def action():
        out = {"lesen": attempt(lambda: os.listdir(path))}
        def create():
            fd = os.open(name, os.O_CREAT | os.O_EXCL | os.O_WRONLY | os.O_NOFOLLOW, 0o600)
            try:
                os.write(fd, b"x")
            except BaseException:
                try: os.unlink(name)
                except OSError: pass
                raise
            finally: os.close(fd)
        out["schreiben"] = attempt(create)
        # Nur die eben selbst angelegte Datei wird geloescht.
        if out["schreiben"][0] == "PASS":
            out["loeschen"] = attempt(lambda: os.unlink(name))
        else:
            out["loeschen"] = ["UNTESTED", "keine Testdatei angelegt"]
        return out
    out = in_service(ident, action)
    for k in ("lesen", "schreiben", "loeschen"):
        state, reason = out.get(k, ["UNTESTED", out.get("error", "")])
        report(state, f"{label} {k} {path}", reason)
    if "error" in out or out.get("loeschen", ["UNTESTED"])[0] != "PASS" and out.get("schreiben", ["UNTESTED"])[0] == "PASS":
        print("  Falls vorhanden, Testdatei manuell pruefen:", name)
    return all(out.get(k, ["UNTESTED"])[0] == "PASS"
               for k in ("lesen", "schreiben", "loeschen"))

def mount_of(pid, path):
    best = None
    try:
        for line in Path(f"/proc/{pid}/mountinfo").read_text().splitlines():
            head, _, tail = line.partition(" - ")
            c = head.split()
            point = c[4].replace("\\040", " ")
            if (path == point or path.startswith(point.rstrip("/") + "/")) and (not best or len(point) >= len(best[0])):
                # Ohne Quelle und Superoptionen: CIFS kann dort Zugangsdaten nennen.
                best = (point, c[5], tail.split()[0])
    except OSError as e:
        return why(e)
    return best

def chain(path):
    for p in list(reversed(Path(path).parents)) + [Path(path)]:
        try:
            i = os.lstat(p)
            try:
                os.getxattr(p, "system.posix_acl_access", follow_symlinks=False); acl = "ja"
            except OSError as e:
                acl = {61: "keine", 95: "nicht_unterstuetzt"}.get(e.errno, f"errno={e.errno}")
            note = " FREMD_BESCHREIBBAR" if i.st_mode & 0o022 else ""
            print(f"  {i.st_mode:o} {i.st_uid}:{i.st_gid} acl={acl} {p}{note}")
        except OSError as e:
            print("  ", p, why(e))

def recordings(path):
    """Vorhandene Aufnahmen aus Sicht von VDR; nur Anzahlen, keine Titel."""
    seen = found = bad = 0
    errors = []
    end = time.monotonic() + 12
    for root, dirs, files in os.walk(path, onerror=lambda e: errors.append(1)):
        seen += 1
        if root.endswith(".rec"):
            found += 1
            if not os.access(root, os.R_OK | os.X_OK) or any(
                    not os.access(os.path.join(root, f), os.R_OK) for f in files):
                bad += 1
        if seen >= 4000 or time.monotonic() > end:
            return {"found": found, "bad": bad, "errors": len(errors), "complete": False}
    return {"found": found, "bad": bad, "errors": len(errors), "complete": True}

print("== Version ==")
print("\n".join(l for l in run("opkg", "list-installed").splitlines() if "vdr" in l))
print(run("sha256sum", HELPER))
print("== Dienste ==")
print("Hinweis: Namespace und Dateisystem-UID/GID/Gruppen werden nachgebildet; Capabilities, LSM und Seccomp nicht.")
agent, vdr = identity(UNIT), identity("vdr.service")
for line in run("systemctl", "show", UNIT, "-p", "User", "-p", "Group", "-p", "ProtectSystem",
                "-p", "ReadWritePaths", "-p", "DropInPaths").splitlines():
    print(" ", line)
for f in ("/usr/lib/vdr-suite/native-media-layout.conf", "/usr/lib/vdr-suite/media-paths.conf",
          "/etc/vdr-suite/media-paths.conf", str(SOURCES_DIR / "media-acl-grants.json")):
    print(" ", f, "vorhanden" if os.path.exists(f) else "fehlt")

h = None
try:
    loader = importlib.machinery.SourceFileLoader("helper", HELPER)
    h = importlib.util.module_from_spec(importlib.util.spec_from_loader("helper", loader))
    loader.exec_module(h)
except BaseException as e:
    h = None
    report("UNTESTED", "Helper-Pruefungen", why(e))

print("== Medienprofile ==")
targets, sources, backends = [], [], []
for ledger in sorted(SOURCES_DIR.glob("*.tsv")):
    try:
        rows = ledger.read_text().splitlines()
    except (OSError, UnicodeError) as e:
        report("FAIL", f"Inventar {ledger.name}", why(e)); continue
    if not rows:
        report("INFO" if ledger.name != "media-import.tsv" else "UNTESTED",
               f"Inventar {ledger.name}", "leer")
    for n, row in enumerate(rows, 1):
        c = row.split("\t")
        if len(c) < 5 or not c[2].startswith("/") or not c[3].startswith("/"):
            report("FAIL", f"Inventar {ledger.name} Zeile {n}", "ungueltig"); continue
        print(f"  {c[1]}: Quelle={c[2]} Ziel={c[3]}")
        backends.append(c[0]); sources.append(c[2]); targets.append(c[3])
if not sources:
    report("UNTESTED", "Quellen und Profilziele", "kein gueltiges Inventar")
if len(set(targets)) > 1:
    report("FAIL", "Inventar", "mehrere Aufnahmeziele; der Helper akzeptiert nur eines")

native = None
if h and vdr:
    try:
        ids = set(backends) or {h.read_config()}
        for backend in ids:
            native = h.native_recording_root(backend)[0] or native
    except BaseException as e:
        print("  Aufnahmeverzeichnis nicht ermittelbar:", why(e))
if native:
    print("  Aufnahmeverzeichnis laut VDR:", native)
else:
    report("UNTESTED", "Aufnahmeverzeichnis laut VDR", "nicht ermittelt")

recroots = list(dict.fromkeys(([native] if native else []) + targets))
for path in recroots + list(dict.fromkeys(sources)):
    print(f"== {path} ==")
    chain(path)
    for who, ident in (("Host", {"pid": "self"}), ("Agent", agent), ("VDR", vdr)):
        if ident:
            print(f"  Mount {who}:", mount_of(ident["pid"], path))

for path in recroots:
    print(f"== Aufnahmezugriff {path} ==")
    rights("VDR Aufnahme", vdr, path)
    agent_writable = rights("Agent Aufnahme", agent, path)
    if vdr:
        out = in_service(vdr, lambda: recordings(path))
        if "error" in out:
            report("UNTESTED", "VDR vorhandene Aufnahmen lesen", out["error"])
        else:
            state = "FAIL" if out["bad"] or out["errors"] else ("PASS" if out["complete"] and out["found"] else "UNTESTED")
            report(state, "VDR vorhandene Aufnahmen lesen", json.dumps(out))
    marker = os.path.join(path, ".update")
    if agent and os.path.lexists(marker):
        i = os.lstat(marker)
        print(f"  .update {i.st_mode:o} {i.st_uid}:{i.st_gid} groesse={i.st_size}")
        ok = in_service(agent, lambda: {"ok": os.access(marker, os.W_OK)})
        # No write to the real marker: native UPDR is an independent refresh
        # path. A writable recording directory is not a writable marker.
        state = ("UNTESTED" if "error" in ok else
                 ("PASS" if ok.get("ok") else ("INFO" if agent_writable else "FAIL")))
        report(state, f"Agent darf VDR-Marker setzen {path}",
               ok.get("error", "") or ("" if ok.get("ok") else
               "Marker nicht beschreibbar; nativer UPDR/Import-Readback separat zu pruefen"))
    else:
        report("UNTESTED", f"Agent darf VDR-Marker setzen {path}", "kein Marker oder Agent gestoppt")

source_dac = {path: rights("Agent Quelle", agent, path)
              for path in dict.fromkeys(sources)}
report("UNTESTED", "Loeschrecht fuer vorhandene Importdateien", "produktive Dateien werden nicht angefasst")
report("UNTESTED", "Aufnahmeliste ueber SVDRP/API und Testimport")

if h:
    print("== Helper (installierter Stand) ==")
    def helper(name, fn):
        try:
            report("PASS" if fn() is not False else "FAIL", name)
        except BaseException as e:
            reason = h.failure_reason(e) if hasattr(h, "failure_reason") and type(e).__name__.endswith(("NotReady", "Parent")) else why(e)
            report("FAIL", name, reason)
    for path in recroots:
        helper(f"strenge Elternpruefung {path}", lambda: os.close(h.media_directory(path)))
    for source in dict.fromkeys(sources):
        if not native or not agent:
            report("UNTESTED", f"MLD-Quellpruefung {source}", "VDR-Verzeichnis oder Agent fehlt"); continue
        data, fd = str(Path(native).parent), None
        print("  Helper-Datenwurzel (abgeleitet, nicht unabhaengig verifiziert):", data)
        try:
            fd = h.open_below_data(source, data, agent["uid"])
            report("PASS", f"MLD-Elternpruefung {source}")
        except BaseException as e:
            # This strict inspection authorizes new ACLs, not ordinary
            # access under the existing service identity.
            if isinstance(e, OSError) and e.errno == errno.EOPNOTSUPP and source_dac.get(source):
                report("INFO", f"MLD-Elternpruefung {source}",
                       "ACL nicht unterstuetzt; direkter Zugriff getestet, keine neue ACL")
            else:
                report("FAIL", f"MLD-Elternpruefung {source}", why(e))
            continue
        helper(f"Videos gefunden {source}", lambda: bool(h.video_folders(fd, agent["uid"])))
        helper(f"Dateisystem-UUID {source}", lambda: h.filesystem_identity(fd))
        os.close(fd)

print("/dev/disk/by-uuid:", "vorhanden" if os.path.isdir("/dev/disk/by-uuid") else "fehlt")
print("== Journal ==")
log = run("journalctl", "-b", "-u", "vdr-suite-first-run.service", "--no-pager")
print("\n".join(l[l.index("MEDIA_"):] for l in log.splitlines() if "MEDIA_" in l)[-3000:])
print("== ZUSAMMENFASSUNG ==")
print(" ".join(f"{s}={results.count(s)}" for s in ("PASS", "FAIL", "UNTESTED", "INFO")))
PY
rc=$?; [ "$rc" = 0 ] || echo "UNTESTED Diagnose vorzeitig beendet (Exit $rc)"
exit "$rc"
