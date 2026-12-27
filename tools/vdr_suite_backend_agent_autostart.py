#!/usr/bin/env python3
"""Enable Backend Agent boot startup only after an existing enrollment is healthy.

Boot activation performs no enrollment or service start/restart. An optional\ninstaller-only --prepare-enrollment step reuses the existing enrollment binary\nand never prints credentials. No direct SQL or secret output. The existing
Agent admin --status utility performs its normal repository initialization.
Current readiness lookup requires a same-host Control Plane database; remote
Agent hosts fail closed until their authenticated status path is implemented.
The intended caller is the installed distribution's trusted first-run setup;
package wiring is not yet complete for all supported distributions.
"""
import argparse
import errno
import ipaddress
import json
import os
from pathlib import Path
import pwd
import re
import socket
import stat
import struct
import subprocess
import sys
import tempfile
import time
from urllib.parse import urlsplit

UNIT = "vdr-suite-backend-agent.service"
CONFIG = Path("/etc/vdr-suite/backend-agent.conf")
NATIVE_MEDIA_POLICY = Path("/usr/lib/tmpfiles.d/vdr-suite-media-tools.conf")
IDENTITY = "/var/lib/vdr-suite/backend-agent/identity"
ENROLLMENT = "/var/lib/vdr-suite/backend-agent/enrollment"
AGENT_BIN = "/usr/sbin/vdr-suite-backend-agent"
ENROLL_BIN = "/usr/sbin/vdr-suite-backend-agent-enroll"
DATABASE = "/var/lib/vdr-suite/vdr-suite.db"
ADMIN_BIN = "/usr/sbin/vdr-suite-backend-agent-admin"
COMMAND_ADMIN_BIN = "/usr/sbin/vdr-suite-backend-agent-command-admin"
LOCAL_CONTROL_PLANE = "http://127.0.0.1:18080"
DEFAULT_CHANNEL_SOURCES = ("/var/lib/vdr/channels.conf", "/etc/vdr/channels.conf")
MEDIA_DROPINS = tuple(str(Path(base) / (UNIT + ".d") / "20-media-tools.conf")
                      for base in ("/etc/systemd/system", "/usr/lib/systemd/system",
                                   "/lib/systemd/system"))


class NotReady(Exception):
    pass


def command(argv):
    try:
        return subprocess.run(argv, check=True, capture_output=True, text=True,
                              timeout=15).stdout.strip()
    except (OSError, subprocess.SubprocessError) as exc:
        raise NotReady("required installed command failed") from exc


def apply_native_media_policy():
    """Replay the optional distribution ACL policy after VDR is available.

    Boot tmpfiles can run before VDR creates its .update marker. This is
    only the package-selected policy, never paths received from the UI.
    No restart, enrollment change or additional admission gate.
    """
    if not NATIVE_MEDIA_POLICY.is_file():
        return
    try:
        command(["systemd-tmpfiles", "--create", NATIVE_MEDIA_POLICY.name])
    except (NotReady, OSError):
        print("Optional native media ACL policy could not be reapplied",
              file=sys.stderr)


def properties():
    names = ("LoadState", "UnitFileState", "ActiveState", "SubState",
             "User", "Group", "ExecStart", "FragmentPath", "DropInPaths")
    out = command(["systemctl", "show", UNIT] +
                  [option for name in names for option in ("-p", name)])
    values = dict(line.split("=", 1) for line in out.splitlines() if "=" in line)
    if any(name not in values for name in names):
        raise NotReady("incomplete systemd unit inspection")
    return values


def read_config(path=CONFIG):
    if path.is_symlink() or not path.is_file():
        raise NotReady("Agent configuration missing or symlinked")
    values = {}
    for raw in path.read_text(encoding="utf-8").splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        if "=" not in line:
            raise NotReady("invalid Agent configuration")
        key, value = line.split("=", 1)
        if key in values:
            raise NotReady("duplicate Agent configuration key")
        values[key] = value.strip()
    if values.get("IDENTITY_PATH") != IDENTITY or (
            values.get("ENROLLMENT_PATH") != ENROLLMENT):
        raise NotReady("unexpected Agent identity/enrollment paths")
    backend = values.get("BACKEND_ID", "")
    if not re.fullmatch(r"[A-Za-z0-9._-]{1,128}", backend):
        raise NotReady("invalid configured Backend ID")
    origin = values.get("CONTROL_PLANE_URL", "")
    parsed = urlsplit(origin)
    if origin != LOCAL_CONTROL_PLANE and (
            parsed.scheme != "https" or not parsed.hostname or parsed.username or
            parsed.password or parsed.fragment or parsed.query or
            parsed.hostname.endswith(".invalid") or
            parsed.hostname == "example.invalid" or any(
                character.isspace() for character in origin)):
        raise NotReady("local loopback or real HTTPS Control Plane required")
    return backend


def check_identity(path=Path(IDENTITY), enrollment=Path(ENROLLMENT)):
    if enrollment.exists() or enrollment.is_symlink():
        raise NotReady("enrollment package remains unconsumed")
    try:
        details = path.lstat()
    except OSError as exc:
        raise NotReady("no persisted Agent identity") from exc
    if not stat.S_ISREG(details.st_mode) or details.st_mode & 0o077:
        raise NotReady("Agent identity missing or not protected")
    if details.st_uid != pwd.getpwnam("vdr").pw_uid or details.st_nlink != 1:
        raise NotReady("Agent identity has unexpected owner or file links")
    # Read only the two non-secret identity fields. Ignore credential_secret.
    fields = {}
    try:
        with path.open("rb") as stored:
            for raw in stored:
                if raw.startswith((b"agent_id=", b"backend_id=")):
                    key, value = raw.rstrip(b"\r\n").split(b"=", 1)
                    field = key.decode("ascii")
                    if field in fields:
                        raise NotReady("duplicate protected identity field")
                    fields[field] = value.decode("ascii")
    except (OSError, UnicodeError, ValueError) as exc:
        raise NotReady("unreadable protected Agent identity") from exc
    if (not re.fullmatch(r"[A-Za-z0-9._:-]{1,128}",
                         fields.get("agent_id", "")) or
            not re.fullmatch(r"[A-Za-z0-9._-]{1,128}",
                             fields.get("backend_id", ""))):
        raise NotReady("protected Agent identity fields invalid")
    return fields["agent_id"], fields["backend_id"]


def read_status(backend):
    try:
        status = json.loads(command(
            [ADMIN_BIN, "--backend", backend, "--status"]))
    except (ValueError, TypeError) as exc:
        raise NotReady("invalid Agent status response") from exc
    now = int(time.time())
    health = status.get("backendHealthObservation") or {}
    if (status.get("present") is not True or
            status.get("backendId") != backend or
            status.get("state") != "online" or
            not isinstance(status.get("agentId"), str) or
            not status["agentId"] or
            type(status.get("backendGeneration")) is not int or
            status["backendGeneration"] < 1 or
            type(status.get("heartbeatSequence")) is not int or
            status["heartbeatSequence"] < 1 or
            type(status.get("leaseExpiresAt")) is not int or
            status["leaseExpiresAt"] <= now + 15 or
            type(status.get("lastHeartbeatAt")) is not int or
            not now - 150 <= status["lastHeartbeatAt"] <= now + 5 or
            health.get("present") is not True or
            health.get("backendGeneration") != status["backendGeneration"] or
            type(health.get("acceptedAt")) is not int or
            not now - 150 <= health["acceptedAt"] <= now + 5):
        raise NotReady("Agent not enrolled, online, or recently observed")
    return status["agentId"]


def media_paths_only(text):
    """Recognize the existing path-only drop-in, not arbitrary unit options.

    Both vendor package paths (-/path) and the existing offline helper's
    quoted paths are accepted. No privilege, executable or other directive
    may be supplied by this exception to the reviewed unit contract.
    """
    lines = text.splitlines()
    if not lines or lines[0] != "[Service]" or len(lines) < 2:
        return False
    for line in lines[1:]:
        if not line.startswith("ReadWritePaths="):
            return False
        path = line[len("ReadWritePaths="):]
        if path.startswith('"'):
            if not re.fullmatch(r'"(?:[^"\\\x00-\x1f\x7f]|\\["\\])*"', path):
                return False
            path = re.sub(r'\\(["\\])', r'\1', path[1:-1])
        elif not re.fullmatch(r"-?/[A-Za-z0-9._/%-]+", path):
            return False
        if "%" in path.replace("%%", ""):
            return False
        path = path.replace("%%", "%")
        if path.startswith("-"):
            path = path[1:]
        if (not path.startswith("/") or path == "/" or
                str(Path(path)) != path or
                any(part in ("", ".", "..") for part in path[1:].split("/"))):
            return False
    return True


def check_runtime_media_directory(*, create=False):
    for parent in reversed(MEDIA_RUNTIME.parents):
        try:
            info = parent.lstat()
        except FileNotFoundError:
            if not create or parent != MEDIA_RUNTIME.parent:
                raise
            parent.mkdir(mode=0o755, exist_ok=True)
            info = parent.lstat()
        # MLD uses a root-owned sticky /run. Its root-owned systemd
        # child cannot be replaced by an unprivileged user.
        sticky_run = parent == Path("/run") and bool(info.st_mode & stat.S_ISVTX)
        if (not stat.S_ISDIR(info.st_mode) or info.st_uid or
                (info.st_mode & 0o022 and not sticky_run)):
            raise NotReady("untrusted runtime unit directory")


def read_root_owned_media_dropin(path, *, max_bytes=32768):
    if path.is_symlink() or path.parent.is_symlink():
        raise NotReady("linked media path override")
    if path == MEDIA_RUNTIME:
        check_runtime_media_directory()
    else:
        # /lib may legitimately alias /usr/lib on usr-merged distributions.
        # Check every resolved ancestor for root ownership and writable bits.
        resolved = path.resolve(strict=True)
        for parent in resolved.parents:
            info = parent.stat()
            if info.st_uid != 0 or info.st_mode & 0o022:
                raise NotReady("untrusted media path override directory")
    fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_CLOEXEC | os.O_NONBLOCK)
    with os.fdopen(fd, "r", encoding="utf-8") as stream:
        info = os.fstat(stream.fileno())
        if (not stat.S_ISREG(info.st_mode) or info.st_uid != 0 or
                info.st_nlink != 1 or info.st_mode & 0o022 or
                (max_bytes is not None and info.st_size > max_bytes)):
            raise NotReady("untrusted media path override")
        return stream.read() if max_bytes is None else stream.read(max_bytes + 1)


# Native host authority only. The ledger selects paths but cannot authorize
# new filesystem ACLs. Keep the runtime overlay separate from admin files.
MEDIA_VENDOR = Path("/usr/lib/vdr-suite/media-paths.conf")
MLD_MEDIA_LAYOUT = Path("/usr/lib/vdr-suite/native-media-layout.conf")
MEDIA_LOCAL = Path("/etc/vdr-suite/media-paths.conf")
MEDIA_HEADER = "# Generated by vdr-suite media reconciliation\n"
MEDIA_RUNTIME = Path("/run/systemd/system") / (UNIT + ".d") / "30-vdr-suite-media.conf"
MEDIA_RELOAD = Path("/run/vdr-suite-media-reload")
MEDIA_LEDGER = Path("/etc/vdr-suite/addon-sources/media-import.tsv")
MEDIA_LOCK = Path("/etc/vdr-suite/addon-approvals/rectools.import-running.lock")


def media_roots(value):
    roots = set(value.split())
    for name in roots:
        path = Path(name)
        if (not re.fullmatch(r"/[A-Za-z0-9._/-]+", name) or str(path) != name or name.startswith("//") or
                ".." in path.parts or len(path.parts) < 3 or len(name) > 512):
            raise NotReady("invalid native media root")
    return roots


def managed_media_entries(entries):
    """Data only, no shell expressions or systemd directives."""
    result = {}
    for entry in entries:
        mode, sep, name = entry.partition("=")
        if (not sep or mode not in ("write", "acl", "inherit", "children") or
                media_roots(name) != {name} or name in result):
            raise NotReady("invalid or duplicate managed media root")
        result[name] = mode
    for path, mode in result.items():
        if mode == "children" and any(Path(path) in Path(other).parents for other in result):
            raise NotReady("ambiguous managed media scope")
    if sum(len(k) + len(v) + 2 for k, v in result.items()) > 32768:
        raise NotReady("oversized managed media policy")
    return result


def media_policy(children=None):
    # A host always replaces the complete vendor policy. Never merge an
    # administrator's narrower choices with new package defaults.
    keys = ("VDR_SUITE_MEDIA_WRITE_ROOTS", "VDR_SUITE_MEDIA_ACL_ROOTS",
            "VDR_SUITE_MEDIA_INHERIT_ROOTS")
    if any(key in os.environ for key in keys):
        allowed, acl, inherit = (media_roots(os.environ.get(key, "")) for key in keys)
        if not inherit <= acl <= allowed:
            raise NotReady("inconsistent native media policy")
        return allowed, acl, inherit
    for path in (MEDIA_LOCAL, MEDIA_VENDOR):
        try:
            path.lstat()
        except FileNotFoundError:
            continue
        data = read_root_owned_media_dropin(path)
        entries = managed_media_entries(line for line in data.splitlines()
                                        if line and not line.startswith("#"))
        # A media container is never a write grant in its own right.
        containers = {p for p, m in entries.items() if m == "children"}
        if children is not None:
            children.update(containers)
        return (set(entries) - containers, {p for p, m in entries.items() if m in ("acl", "inherit")},
                {p for p, m in entries.items() if m == "inherit"})
    return set(), set(), set()


def selected_media_roots(text, backend, allowed, children=()):
    selected = set()
    rows = text.splitlines()
    if not 1 <= len(rows) <= 17:
        raise NotReady("invalid local media inventory")
    target = rows[0].split("\t")[3:4]
    for index, row in enumerate(rows):
        cols = row.split("\t")
        ident = "local-media-import" if not index else f"local-media-root-{index:04d}"
        # Legacy PERM.13 rows are equivalent to normal saved sources.
        if len(cols) == 7 and cols[6] == "cleanup":
            cols.pop()
        if (len(cols) not in (5, 6) or
                cols[:2] != [backend, ident] or cols[4] != "*" or cols[3:4] != target):
            raise NotReady("unexpected local media inventory")
        selected.update(allowed.intersection(cols[2:4]))
        if str(Path(cols[2]).parent) in children:
            source, video = Path(cols[2]), Path(cols[3])
            # A syntactically valid read source can still be ineligible for
            # cleanup. Do not retain an old grant when switching to one.
            if (str(source) != cols[2] or len(cols[2]) > 512 or
                    not re.fullmatch(r"[A-Za-z0-9_-][A-Za-z0-9._-]*", source.name) or
                    source == video or video in source.parents or source in video.parents):
                continue
            selected.add(cols[2])
    return selected


def directory_acl(original, mode, uid, grant=7):
    """Linux POSIX ACL xattr. Preserve every existing entry and its effective
    permissions. An explicit narrower grant or mask takes precedence."""
    import struct
    if uid <= 0:
        raise NotReady("invalid media account")
    undefined = 0xffffffff
    if original is None:
        entries = [(1, (mode >> 6) & 7, undefined), (4, (mode >> 3) & 7, undefined),
                   (32, mode & 7, undefined)]
    else:
        if len(original) < 28 or original[:4] != b"\x02\0\0\0" or len(original) % 8 != 4:
            raise NotReady("invalid ACL")
        entries = list(struct.iter_unpack("<HHI", original[4:]))
    for tag, perm, ident in entries:
        if tag == 2 and ident == uid:
            return original
    mask = next((p for t, p, _ in entries if t == 16), 7)
    if any(p & ~mask for t, p, _ in entries if t in (2, 4, 8)):
        raise NotReady("restricted ACL mask retained")
    entries = [e for e in entries if e[0] != 16]
    entries.extend([(2, grant, uid), (16, mask | grant, undefined)])
    entries.sort(key=lambda e: (e[0], e[2]))
    return b"\x02\0\0\0" + b"".join(struct.pack("<HHI", *e) for e in entries)


def apply_directory_acl(fd, uid, inherit):
    info = os.fstat(fd)
    if info.st_uid == uid:
        return  # Do not change the owner's permissions.
    install_directory_entries(fd, info.st_mode, uid, inherit)


def install_directory_entries(fd, mode, uid, inherit):
    import errno
    updates = []
    access = None
    for key in ["system.posix_acl_access"] + (["system.posix_acl_default"] if inherit else []):
        try:
            existing = os.getxattr(fd, key)
        except OSError as exc:
            if exc.errno != errno.ENODATA:
                raise
            existing = None
        # A new default ACL is based on the original mode, never the extended
        # group mask of a prior access grant.
        if key.endswith("_default") and existing is None and access is not None:
            import struct
            base = {t: p for t, p, _ in struct.iter_unpack("<HHI", access[4:])}
            mode = (base[1] << 6) | ((base[4] & base.get(16, 7)) << 3) | base[32]
        if key.endswith("_access"):
            access = existing
        replacement = directory_acl(existing, mode, uid)
        if replacement != existing:
            updates.append((key, existing, replacement))
    for key, old, new in updates:
        if old is not None and os.getxattr(fd, key) != old:
            raise NotReady("media ACL changed during inspection")
        os.setxattr(fd, key, new, os.XATTR_CREATE if old is None else os.XATTR_REPLACE)


def mount_id(fd):
    for line in Path(f"/proc/self/fdinfo/{fd}").read_text().splitlines():
        if line.startswith("mnt_id:"):
            return int(line.split()[1])
    raise NotReady("media mount identity unavailable")


class UntrustedMediaParent(NotReady):
    pass


def media_directory(path, *, same_mount=False, namespace_only=False):
    # DAC mutations always require stable root-owned ancestors. A namespace-
    # only check may inspect directories owned by the native media accounts;
    # callers must independently confirm native DAC and media scope.
    # Neither mode follows symlinks during directory traversal.
    flags = os.O_DIRECTORY | os.O_NOFOLLOW | os.O_CLOEXEC | os.O_RDONLY
    fd = os.open("/", flags)
    try:
        components = Path(path).parts[1:]
        for index, component in enumerate(components):
            info = os.fstat(fd)
            if not namespace_only and (info.st_uid or info.st_mode & 0o022):
                raise UntrustedMediaParent("untrusted media parent")
            child = os.open(component, flags, dir_fd=fd)
            if same_mount and index == len(components) - 1:
                try:
                    if mount_id(fd) != mount_id(child):
                        raise NotReady("mounted child needs its own host policy")
                except BaseException:
                    os.close(child)
                    raise
            os.close(fd)
            fd = child
        return fd
    except BaseException:
        os.close(fd)
        raise


def atomic_media_file(path, data, *, durable=False):
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as out:
        try:
            out.write(data.encode("utf-8"))
            out.flush()
            os.fchmod(out.fileno(), 0o644)
            if durable:
                os.fsync(out.fileno())
            os.replace(out.name, path)
            if durable:
                directory = os.open(path.parent, os.O_DIRECTORY | os.O_RDONLY | os.O_CLOEXEC)
                try:
                    os.fsync(directory)
                finally:
                    os.close(directory)
        finally:
            Path(out.name).unlink(missing_ok=True)


def sync_media_namespace(selected):
    old = ""
    if MEDIA_RUNTIME.exists() or MEDIA_RUNTIME.is_symlink():
        old = read_root_owned_media_dropin(MEDIA_RUNTIME)
        if not old.startswith(MEDIA_HEADER) or not media_paths_only(old[len(MEDIA_HEADER):]):
            raise NotReady("unexpected runtime media override")
    def directive(name):
        if re.fullmatch(r"/[A-Za-z0-9._/-]+", name):
            return "ReadWritePaths=-" + name + "\n"
        return 'ReadWritePaths="-' + name.replace("%", "%%") + '"\n'

    desired = (MEDIA_HEADER + "[Service]\n" + "".join(
        directive(name) for name in sorted(selected))) if selected else ""
    if old == desired:
        return
    check_runtime_media_directory(create=True)
    invocation = command(["systemctl", "show", UNIT, "-p", "InvocationID", "--value"])
    if desired:
        atomic_media_file(MEDIA_RUNTIME, desired)
    else:
        MEDIA_RUNTIME.unlink()
    try:
        command(["systemctl", "daemon-reload"])
        # Ask only this instance to drain. Never signal a running worker.
        if re.fullmatch("[0-9a-f]{32}", invocation) and invocation != "0" * 32:
            atomic_media_file(MEDIA_RELOAD, invocation + "\n")
    except (OSError, NotReady):
        if old:
            atomic_media_file(MEDIA_RUNTIME, old)
        else:
            MEDIA_RUNTIME.unlink(missing_ok=True)
        command(["systemctl", "daemon-reload"])
        raise


def native_video_argument(args):
    """Use explicit VDR video-directory arguments, never a distro default."""
    roots = []
    for index, arg in enumerate(args):
        if arg == "--":
            break
        if arg in ("-v", "--video"):
            if index + 1 >= len(args):
                return None
            roots.append(args[index + 1])
        elif arg.startswith("--video="):
            roots.append(arg.split("=", 1)[1])
        elif arg.startswith("-v") and not arg.startswith("--") and len(arg) > 2:
            roots.append(arg[2:])
    if len(roots) != 1:
        return None
    try:
        return roots[0] if media_roots(roots[0]) == {roots[0]} else None
    except NotReady:
        return None


def native_video_configuration(directory=Path("/etc/vdr/conf.d")):
    """VDR reads these option files when launched without arguments.

    Debian/yaVDR normally use conf.d links into conf.avail. Only root-owned
    directories, links and resolved regular files are host authority.
    """
    try:
        # Validate the directory itself and every ancestor before following
        # any package-created config links.
        for parent in (directory, *directory.parents):
            info = parent.lstat()
            if not stat.S_ISDIR(info.st_mode) or info.st_uid or info.st_mode & 0o022:
                return None
        args = []
        for path in sorted(directory.glob("*.conf")):
            if path.name.startswith("."):
                continue
            if path.lstat().st_uid:
                return None
            section = ""
            for line in read_root_owned_media_dropin(path.resolve(strict=True)).splitlines():
                line = line.strip()
                if not line or line.startswith("#"):
                    continue
                if line.startswith("[") and line.endswith("]"):
                    section = line[1:-1]
                    continue
                if section == "vdr":
                    # One option and its optional argument per line.
                    args.extend(line.split(None, 1))
        return native_video_argument(args)
    except (NotReady, OSError, UnicodeError):
        return None


def tcp_endpoint(value):
    """Decode a Linux /proc/net/tcp{,6} endpoint, including mapped IPv4."""
    address, port = value.split(":")
    packed = b"".join(struct.pack("=I", int(address[i:i + 8], 16))
                      for i in range(0, len(address), 8))
    ip = ipaddress.ip_address(packed)
    if isinstance(ip, ipaddress.IPv6Address) and ip.ipv4_mapped:
        ip = ip.ipv4_mapped
    return str(ip), int(port, 16)


def native_vdr_peer(proc, connection):
    """Prove the connected server endpoint belongs to the verified VDR PID.

    Loopback by itself is not authority for ACL changes: an unrelated local
    listener could impersonate SVDRP. Match the exact established TCP tuple
    to an inode held by VDR, also for IPv4-mapped IPv6 sockets.
    """
    if not os.path.samefile(proc / "ns/net", "/proc/self/ns/net"):
        return False
    local = connection.getsockname()[:2]
    remote = connection.getpeername()[:2]
    inodes = set()
    for table in ("tcp", "tcp6"):
        try:
            lines = (proc / "net" / table).read_text().splitlines()[1:]
        except FileNotFoundError:
            continue
        for line in lines:
            fields = line.split()
            if (len(fields) >= 10 and fields[3] == "01" and
                    tcp_endpoint(fields[1]) == remote and
                    tcp_endpoint(fields[2]) == local and fields[9] != "0"):
                inodes.add("socket:[" + fields[9] + "]")
    if not inodes:
        return False
    for fd in (proc / "fd").iterdir():
        try:
            if os.readlink(fd) in inodes:
                return True
        except FileNotFoundError:
            continue
    return False


def native_svdrp_line(connection):
    deadline = time.monotonic() + 2
    data = b""
    while len(data) < 8192:
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            break
        connection.settimeout(remaining)
        chunk = connection.recv(8192 - len(data))
        if not chunk:
            break
        data += chunk
        if b"\n" in data:
            if data.count(b"\n") == 1 and data.endswith(b"\n"):
                return data.rstrip(b"\r\n").decode("ascii")
            break
    raise NotReady("invalid native SVDRP reply")


def native_vpath(proc):
    """Discover the actual runtime root when VDR options omit it.

    Reuse SuiteBridge's read-only VPATH 1, never a user path or guessed
    distribution directory. Only query the local verified VDR process.
    """
    port = os.environ.get("VDR_SUITE_SUITE_BRIDGE_PORT", "6419")
    if not re.fullmatch(r"[0-9]{1,5}", port) or not 1 <= int(port) <= 65535:
        return None
    for host in ("127.0.0.1", "::1"):
        try:
            with socket.create_connection((host, int(port)), timeout=2) as connection:
                if not native_svdrp_line(connection).startswith("220 "):
                    continue
                # The greeting confirms accept() has run; authenticate the
                # connection before the query and again before using its reply.
                if not native_vdr_peer(proc, connection):
                    continue
                connection.sendall(b"PLUG suitebridge VPATH 1\r\n")
                reply = native_svdrp_line(connection)
                if not reply.startswith("900 ") or not native_vdr_peer(proc, connection):
                    continue
                path = reply[4:]
                if media_roots(path) == {path}:
                    return path
        except (NotReady, OSError, UnicodeError, ValueError):
            continue
    return None


def native_recording_root(backend):
    """Read the host's existing recording-root authority, not a web path.

    A root-owned daemon environment or VDR options file is explicit
    authority. Otherwise inspect the actual VDR service process. Only
    root-run VDR authorizes a new DAC grant from process arguments.
    """
    configured = os.environ.get("VDR_SUITE_RECORDING_VIDEO_ROOTS", "")
    if configured:
        entries = [item.split("=", 1) for item in configured.split(";")]
        if any(len(item) != 2 for item in entries):
            return None, False
        matches = [path for key, path in entries if key == backend]
        if len(matches) != 1:
            return None, False
        try:
            return (matches[0], True) if media_roots(matches[0]) == {matches[0]} else (None, False)
        except NotReady:
            return None, False
    try:
        raw = command(["systemctl", "show", "vdr.service", "-p", "MainPID", "--value"])
        if not raw.isdecimal() or int(raw) <= 1:
            return None, False
        proc = Path("/proc") / raw
        executable = proc / "exe"
        if Path(os.readlink(executable)).name != "vdr":
            return None, False
        details = executable.stat()
        if details.st_uid or details.st_mode & 0o022:
            return None, False
        status = (proc / "status").read_text().splitlines()
        uids = next(line.split()[1:] for line in status if line.startswith("Uid:"))
        args = (proc / "cmdline").read_bytes().decode("utf-8").rstrip("\0").split("\0")
        if command(["systemctl", "show", "vdr.service", "-p", "MainPID", "--value"]) != raw:
            return None, False
        if len(args) == 1:
            # VDR may use a distribution-specific argument directory or a
            # compiled default; even readable conf.d can be stale. Prefer
            # the running plugin's answer to assumptions about that build.
            root = native_vpath(proc)
            fallback = native_video_configuration() if not root else None
            if not root and not fallback:
                # Type=simple can be active before SuiteBridge accepts SVDRP.
                # One startup retry, with the same peer and PID checks.
                time.sleep(1)
                if command(["systemctl", "show", "vdr.service", "-p", "MainPID", "--value"]) != raw:
                    return None, False
                root = native_vpath(proc)
            if command(["systemctl", "show", "vdr.service", "-p", "MainPID", "--value"]) != raw:
                return None, False
            if root:
                print("MEDIA_NATIVE_RECORDING_ROOT=VPATH_VERIFIED")
                return root, uids == ["0"] * 4
            return fallback, bool(fallback)
        return native_video_argument(args[1:]), uids == ["0"] * 4
    except (NotReady, OSError, UnicodeError, StopIteration):
        return None, False


def apply_recording_marker_acl(fd, uid):
    """Give access to the existing VDR refresh marker only, never create it."""
    import errno
    try:
        marker = os.open(".update", os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK | os.O_CLOEXEC,
                         dir_fd=fd)
    except FileNotFoundError:
        return
    try:
        info = os.fstat(marker)
        if not stat.S_ISREG(info.st_mode) or info.st_nlink != 1 or info.st_uid == uid:
            return
        key = "system.posix_acl_access"
        try:
            old = os.getxattr(marker, key)
        except OSError as exc:
            if exc.errno != errno.ENODATA:
                raise
            old = None
        new = directory_acl(old, info.st_mode, uid, grant=6)
        if new != old:
            if old is not None and os.getxattr(marker, key) != old:
                raise NotReady("recording marker ACL changed during inspection")
            os.setxattr(marker, key, new, os.XATTR_CREATE if old is None else os.XATTR_REPLACE)
    finally:
        os.close(marker)


def native_account_access(path, account, mode):
    # Check DAC under the very service identity, not root's access.
    try:
        return subprocess.run([sys.executable, "-I", "-B", "-c",
                               "import os,sys; sys.exit(not os.access(sys.argv[1], int(sys.argv[2])))",
                               path, str(mode)],
                              user=account.pw_uid, group=account.pw_gid,
                              extra_groups=os.getgrouplist(account.pw_name, account.pw_gid),
                              check=False, timeout=5).returncode == 0
    except (OSError, subprocess.SubprocessError):
        return False


def native_account_writable(path, account):
    return native_account_access(path, account, os.R_OK | os.W_OK | os.X_OK)


def verified_native_recording_root(configured, target):
    """Match the native VDR path and saved target by canonical directory.

    yaVDR may use video and video.00 as aliases. Only the same resolved
    directory is authorized; a different user-supplied target is not.
    """
    if not configured:
        return None
    try:
        if media_roots(configured) != {configured} or media_roots(target) != {target}:
            return None
        native = str(Path(configured).resolve(strict=True))
        saved = str(Path(target).resolve(strict=True))
        if native != saved or media_roots(native) != {native}:
            return None
        fd = media_directory(native, namespace_only=True)
        os.close(fd)
        return native
    except (NotReady, OSError, RuntimeError):
        return None


def report_recording_marker_acl_error(error):
    # The worker's marker is optional; the Agent also requests native UPDR.
    # No chmod/chown or replacement of VDR's existing marker.
    if isinstance(error, OSError) and error.errno == errno.EOPNOTSUPP:
        print("MEDIA_REFRESH_ACL=ACL_UNSUPPORTED", file=sys.stderr)
    else:
        print("Recording refresh marker ACL not applicable", file=sys.stderr)


def prepare_native_recording_namespace(path, account, allow_acl):
    """Select an already writable directory without changing native DAC.

    A new ACL (including on the refresh marker) is still only permitted
    on a directly configured path with stable root-owned ancestors.
    """
    if native_account_writable(path, account):
        if allow_acl:
            try:
                fd = media_directory(path)
                try:
                    apply_recording_marker_acl(fd, account.pw_uid)
                finally:
                    os.close(fd)
            except UntrustedMediaParent:
                print("MEDIA_REFRESH_ACL=UNTRUSTED_PARENT", file=sys.stderr)
            except (NotReady, OSError) as error:
                # Existing native DAC is sufficient for namespace access.
                report_recording_marker_acl_error(error)
        return True
    if not allow_acl:
        return False
    try:
        fd = media_directory(path)
        try:
            apply_directory_acl(fd, account.pw_uid, False)
            if not native_account_writable(path, account):
                return False
            try:
                apply_recording_marker_acl(fd, account.pw_uid)
            except (NotReady, OSError) as error:
                report_recording_marker_acl_error(error)
            return True
        finally:
            os.close(fd)
    except (NotReady, OSError):
        return False


def automatic_source_writable(path, video, account):
    """Restore namespace access only to already writable native media.

    Without a host ACL policy, never grant new DAC rights based on a browser
    path. Limit defaults to the VDR's separate data mount, and never its root
    or an overlapping recording directory. Explicit host policies still
    support other mounts, ACLs and inheritance as before.
    """
    source, target = Path(path), Path(video)
    if source == target or source in target.parents or target in source.parents:
        return False
    try:
        if media_roots(path) != {path}:
            return False
        with_root = os.open("/", os.O_RDONLY | os.O_DIRECTORY | os.O_CLOEXEC)
        try:
            root_mount = mount_id(with_root)
        finally:
            os.close(with_root)
        fd = media_directory(video, namespace_only=True)
        try:
            video_mount = mount_id(fd)
        finally:
            os.close(fd)
        if video_mount == root_mount:
            return False
        fd = media_directory(path, same_mount=True, namespace_only=True)
        try:
            if mount_id(fd) != video_mount:
                return False
        finally:
            os.close(fd)
        return native_account_writable(path, account)
    except (NotReady, OSError, subprocess.SubprocessError):
        return False


# OS, service state and ProtectHome trees never receive the registered-source
# namespace grant below. Removable media under /run/media remains eligible.
UNGRANTABLE_SOURCE_TREES = tuple(map(Path, (
    "/bin", "/boot", "/dev", "/etc", "/home", "/lib", "/lib64", "/proc",
    "/root", "/run", "/sbin", "/sys", "/usr", "/var/lib/vdr",
    "/var/lib/vdr-suite")))


def registered_source_writable(path, video, account):
    """Open the sandbox for exactly one saved source the service can already
    write. Adds no DAC right: no ACL, mode or ownership change, and only the
    registered directory itself, never its parent."""
    source, target = Path(path), Path(video)
    if source == target or source in target.parents or target in source.parents:
        return False
    if Path("/run/media") not in source.parents and any(
            source == tree or tree in source.parents or source in tree.parents
            for tree in UNGRANTABLE_SOURCE_TREES):
        return False
    try:
        if not source_path_ok(path):
            return False
        # Rejects symlinks in every component.
        os.close(media_directory(path, namespace_only=True))
        return native_account_writable(path, account)
    except (NotReady, OSError, subprocess.SubprocessError):
        return False


def mld_native_video_layout():
    # The MLD package declares a layout, not an absolute media path.
    # This root-owned marker is never supplied by a browser or source row.
    try:
        return read_root_owned_media_dropin(MLD_MEDIA_LAYOUT).strip() == "mld-tv-video"
    except (NotReady, OSError, UnicodeError):
        return False


def automatic_native_source_acl(path, video, account, native_authority):
    """Add one named access ACL in a verified native tv/video layout.

    The native recording root, not a browser-supplied path, identifies the
    conventional sibling video container. A saved direct child on a
    separate data mount may receive a cleanup grant if already readable by
    the Agent. The video container may live on a different native media
    disk; mounted children and unrelated paths are not eligible. The
    root filesystem is eligible only with the package-owned MLD layout
    declaration. Never grant the container itself or a private unreadable
    directory.
    """
    source, target = Path(path), Path(video)
    if (not native_authority or target.name != "tv" or
            source.parent != target.with_name("video") or
            not re.fullmatch(r"[A-Za-z0-9_-][A-Za-z0-9._-]*", source.name)):
        return False
    try:
        if media_roots(path) != {path} or media_roots(video) != {video}:
            return False
        root_fd = os.open("/", os.O_RDONLY | os.O_DIRECTORY | os.O_CLOEXEC)
        try:
            root_mount = mount_id(root_fd)
        finally:
            os.close(root_fd)
        # Prove the root-owned recording ancestry independently, then open
        # the source without following links and reject a mounted child.
        target_fd = media_directory(video)
        os.close(target_fd)
        fd = media_directory(path, same_mount=True)
        try:
            info = os.fstat(fd)
            if (info.st_uid != 0 or
                    (mount_id(fd) == root_mount and not mld_native_video_layout())):
                return False
            if not native_account_access(path, account, os.R_OK | os.X_OK):
                return False
            apply_directory_acl(fd, account.pw_uid, False)
            if not native_account_writable(path, account):
                return False
            print("MEDIA_NATIVE_SOURCE_ACL=APPLIED")
            return True
        finally:
            os.close(fd)
    except UntrustedMediaParent:
        print("MEDIA_NATIVE_SOURCE_ACL=UNTRUSTED_PARENT", file=sys.stderr)
        return False
    except OSError as error:
        print(f"MEDIA_NATIVE_SOURCE_ACL=OS_ERROR errno={error.errno}", file=sys.stderr)
        return False
    except (NotReady, subprocess.SubprocessError):
        return False


# --- MLD shared data directory: authorised, identity-bound, revocable ACLs ---
#
# Authorisation is the saved source row, written by the authenticated source
# editor. On first use the directory is pinned to filesystem UUID and inode;
# a different object at that path never receives a grant. Every ACL entry the
# Suite adds is recorded BEFORE it is set, so only those are ever removed.
MEDIA_ACL_GRANTS = Path("/etc/vdr-suite/addon-sources/media-acl-grants.json")
VIDEO_SUFFIXES = (".mkv", ".mp4", ".m4v", ".mov", ".avi", ".ts", ".m2ts",
                  ".mpg", ".mpeg", ".iso", ".webm")
ACL_KEY = "system.posix_acl_access"


def source_path_ok(path):
    """Saved source names may contain spaces and any printable Unicode."""
    name = Path(path)
    return (path.startswith("/") and not path.startswith("//") and
            str(name) == path and len(path) <= 512 and len(name.parts) >= 3 and
            ".." not in name.parts and path.isprintable() and
            '"' not in path and "\\" not in path)


def acl_entries(fd):
    import errno
    import struct
    try:
        raw = os.getxattr(fd, ACL_KEY)
    except OSError as error:
        if error.errno != errno.ENODATA:
            raise
        return None
    if len(raw) < 28 or raw[:4] != b"\x02\0\0\0" or len(raw) % 8 != 4:
        raise NotReady("invalid ACL")
    return list(struct.iter_unpack("<HHI", raw[4:]))


def others_can_write(fd, uid):
    """Write access for anyone except root and the service account."""
    mode = os.fstat(fd).st_mode
    entries = acl_entries(fd)
    if entries is None:
        return bool(mode & 0o022)
    mask = next((p for t, p, _ in entries if t == 16), 7)
    return any(p & mask & 2 for t, p, i in entries
               if t in (4, 8) or (t == 2 and i != uid)) or bool(mode & 0o002)


def open_below_data(path, data, uid):
    """Descriptor for a root directory below the data directory. Only the data
    directory itself may be writable by others; no symlink, no other mount."""
    flags = os.O_DIRECTORY | os.O_NOFOLLOW | os.O_CLOEXEC | os.O_RDONLY
    target, root = Path(path), Path(data)
    if root == Path("/") or root not in target.parents:
        raise NotReady("outside media data directory")
    fd = os.open("/", flags)
    data_mount = None
    try:
        current = Path("/")
        for component in target.parts[1:]:
            child = os.open(component, flags, dir_fd=fd)
            os.close(fd)
            fd = child
            current = current / component
            info = os.fstat(fd)
            if (info.st_uid != 0 or
                    (current in root.parents and info.st_mode & 0o022) or
                    (root in current.parents and others_can_write(fd, uid))):
                raise UntrustedMediaParent("untrusted media directory")
            if current == root:
                data_mount = mount_id(fd)
            elif data_mount is not None and mount_id(fd) != data_mount:
                raise NotReady("mounted below the data directory")
        # Parents above the data directory follow the strict rule.
        os.close(media_directory(str(root.parent)) if root.parent != Path("/")
                 else os.open("/", flags))
        return fd
    except BaseException:
        os.close(fd)
        raise



def descriptor_identity(fd):
    info = os.fstat(fd)
    return (info.st_dev, info.st_ino, mount_id(fd))


def video_folders(fd, uid, depth=2, limit=64):
    """Media folders and the exact inspected identity, without following
    links, crossing mounts or reading a device/FIFO substituted for a file."""
    found, budget, pending = {}, 4000, [("", os.dup(fd), 0)]
    source_mount = mount_id(fd)
    try:
        while pending:
            relative, current, level = pending.pop(0)
            try:
                holds = False
                for name in sorted(os.listdir(current)):
                    budget -= 1
                    if budget < 0:
                        raise NotReady("media source too large to inspect")
                    try:
                        handle = os.open(name, os.O_PATH | os.O_NOFOLLOW |
                                         os.O_CLOEXEC, dir_fd=current)
                    except FileNotFoundError:
                        continue
                    try:
                        info = os.fstat(handle)
                        if mount_id(handle) != source_mount:
                            continue
                        if stat.S_ISREG(info.st_mode):
                            holds = holds or name.lower().endswith(VIDEO_SUFFIXES)
                            if not holds:
                                # Open the already inspected regular file, not
                                # a pathname that could now name a FIFO/device.
                                try:
                                    content = os.open(f"/proc/self/fd/{handle}",
                                                      os.O_RDONLY | os.O_NONBLOCK |
                                                      os.O_CLOEXEC)
                                    try:
                                        holds = os.read(content, 4) == b"\x1a\x45\xdf\xa3"
                                    finally:
                                        os.close(content)
                                except OSError:
                                    continue
                        elif (stat.S_ISDIR(info.st_mode) and level < depth and
                              not name.startswith(".")):
                            child = os.open(".", os.O_DIRECTORY | os.O_NOFOLLOW |
                                            os.O_RDONLY | os.O_CLOEXEC, dir_fd=handle)
                            try:
                                if os.fstat(child).st_uid != 0 or others_can_write(child, uid):
                                    continue
                                pending.append((os.path.join(relative, name),
                                                os.dup(child), level + 1))
                            finally:
                                os.close(child)
                    finally:
                        os.close(handle)
                if holds:
                    found[relative] = descriptor_identity(current)
            finally:
                os.close(current)
        return dict(list(found.items())[:limit])
    finally:
        for _, handle, _ in pending:
            os.close(handle)


def load_acl_grants():
    if not MEDIA_ACL_GRANTS.exists() and not MEDIA_ACL_GRANTS.is_symlink():
        return {}
    data = json.loads(read_root_owned_media_dropin(MEDIA_ACL_GRANTS, max_bytes=None))
    if (not isinstance(data, dict) or data.get("version") != 1 or
            not isinstance(data.get("grants"), dict)):
        raise NotReady("unknown ACL grant record")
    return data["grants"]


def save_acl_grants(grants):
    atomic_media_file(MEDIA_ACL_GRANTS, json.dumps(
        {"version": 1, "grants": grants}, sort_keys=True) + "\n", durable=True)


def acl_bytes(entries):
    return b"\x02\0\0\0" + b"".join(struct.pack("<HHI", *e) for e in entries)


def remove_own_acl(fd, record):
    """Restore the previous ACL when unchanged; retain foreign edits."""
    uid = record["uid"]
    entries = acl_entries(fd)
    if entries is None or (2, 7, uid) not in entries:
        return
    if entries == [tuple(e) for e in record["installed"]]:
        rest = [tuple(e) for e in record["previous"]]
    else:
        rest = [e for e in entries if not (e[0] == 2 and e[2] == uid)]
        if not any(t in (2, 8) for t, _, _ in rest):
            rest = [e for e in rest if e[0] != 16]
    if acl_entries(fd) != entries:
        raise NotReady("media ACL changed during inspection")
    os.setxattr(fd, ACL_KEY, acl_bytes(rest), os.XATTR_REPLACE)


def revoke_mld_grants(grants, registered):
    """Withdraw grants whose source is no longer saved. A directory that cannot
    be identified keeps its record and is retried; nothing else is touched."""
    for path, record in list(grants.items()):
        record["sources"] = [s for s in record["sources"] if s in registered]
        if record["sources"]:
            continue
        try:
            fd = open_below_data(path, record["data"], record["uid"])
            try:
                if os.fstat(fd).st_ino != record["inode"]:
                    raise NotReady("directory identity changed")
                remove_own_acl(fd, record)
            finally:
                os.close(fd)
            del grants[path]
            print("MEDIA_MLD_SOURCE_ACL=REVOKED")
        except (NotReady, OSError):
            print("MEDIA_MLD_SOURCE_ACL=REVOKE_PENDING", file=sys.stderr)


def grant_mld_directory(grants, path, source, data, account, expected):
    uid = account.pw_uid
    fd = open_below_data(path, data, uid)
    try:
        info = os.fstat(fd)
        if descriptor_identity(fd) != expected:
            print("MEDIA_MLD_SOURCE_ACL=IDENTITY_CHANGED", file=sys.stderr)
            return False
        record = grants.get(path)
        if record and (record["inode"] != info.st_ino or record["uid"] != uid):
            print("MEDIA_MLD_SOURCE_ACL=IDENTITY_CHANGED", file=sys.stderr)
            return False
        if not native_account_access(path, account, os.R_OK | os.X_OK):
            return False
        entries = acl_entries(fd)
        present = entries and any(t == 2 and i == uid for t, _, i in entries)
        if present and not record:
            # A foreign grant for this account is left exactly as it is.
            return native_account_writable(path, account)
        original = acl_bytes(entries) if entries is not None else None
        replacement = directory_acl(original, info.st_mode, uid)
        if record:
            old_sources = record["sources"]
            updated_sources = sorted(set(old_sources) | {source})
            changed = updated_sources != record["sources"]
            # A crash before applying the recorded ACL may be retried, but
            # never claim ownership of a different administrator ACL.
            if not present:
                prior = [tuple(e) for e in record["previous"]]
                current = entries if entries is not None else [
                    (1, (info.st_mode >> 6) & 7, 0xffffffff),
                    (4, (info.st_mode >> 3) & 7, 0xffffffff),
                    (32, info.st_mode & 7, 0xffffffff)]
                if current != prior:
                    return False
            record["sources"] = updated_sources
        else:
            changed = True
            previous = entries if entries is not None else [
                (1, (info.st_mode >> 6) & 7, 0xffffffff),
                (4, (info.st_mode >> 3) & 7, 0xffffffff),
                (32, info.st_mode & 7, 0xffffffff)]
            granted = list(struct.iter_unpack("<HHI", replacement[4:]))
            grants[path] = dict(inode=info.st_ino, data=data, sources=[source],
                                uid=uid, previous=previous, installed=granted)
        # Persist ownership before touching DAC, also across a power loss.
        if changed:
            try:
                save_acl_grants(grants)
            except OSError:
                if record is None:
                    del grants[path]
                else:
                    record["sources"] = old_sources
                raise
        if replacement != original:
            if acl_entries(fd) != entries:
                raise NotReady("media ACL changed during inspection")
            os.setxattr(fd, ACL_KEY, replacement,
                        os.XATTR_CREATE if original is None else os.XATTR_REPLACE)
    finally:
        os.close(fd)
    # The path must still name the inspected directory before publication.
    again = open_below_data(path, data, uid)
    try:
        return (descriptor_identity(again) == expected and
                native_account_writable(path, account))
    finally:
        os.close(again)


def mld_data_source_acls(sources, video, account, native_authority):
    """Reconcile the Suite's own MLD ACLs; returns the sources now writable.
    video=None only withdraws grants of removed sources."""
    ready = set()
    try:
        grants = load_acl_grants()
        if not grants and (video is None or not mld_native_video_layout()):
            return ready
        before = json.dumps(grants, sort_keys=True)
        revoke_mld_grants(grants, set(sources))
        if json.dumps(grants, sort_keys=True) != before:
            save_acl_grants(grants)
    except (NotReady, OSError, ValueError, KeyError, TypeError, UnicodeError):
        print("MEDIA_MLD_SOURCE_ACL=RECORD_UNAVAILABLE", file=sys.stderr)
        return ready
    if video is None or not native_authority or not mld_native_video_layout():
        return ready
    data = str(Path(video).parent)
    for source in sources:
        target, path = Path(video), Path(source)
        # Preserve the existing exclusion of system/state trees and V9's
        # native MLD configuration directory; a filename is not authority.
        protected = UNGRANTABLE_SOURCE_TREES + (Path(data) / "etc",)
        if (not source_path_ok(source) or path == target or
                path in target.parents or target in path.parents or
                any(path == tree or tree in path.parents or path in tree.parents
                    for tree in protected)):
            continue
        try:
            fd = open_below_data(source, data, account.pw_uid)
            try:
                expected = descriptor_identity(fd)
                folders = video_folders(fd, account.pw_uid)
            finally:
                os.close(fd)
            if not folders and source not in grants:
                print("MEDIA_MLD_SOURCE_ACL=NO_VIDEOS", file=sys.stderr)
                continue
            # The pinned source first; a changed source grants nothing below.
            if not grant_mld_directory(grants, source, source, data, account, expected):
                continue
            ready.add(source)
            print("MEDIA_MLD_SOURCE_ACL=APPLIED")
            for relative, expected_child in folders.items():
                if relative:
                    # Re-opening must confirm the same inspected child.
                    grant_mld_directory(grants, os.path.join(source, relative),
                                        source, data, account, expected_child)
        except UntrustedMediaParent:
            print("MEDIA_MLD_SOURCE_ACL=UNTRUSTED_PARENT", file=sys.stderr)
        except (NotReady, OSError, ValueError, KeyError, TypeError,
                subprocess.SubprocessError) as error:
            unsupported = getattr(error, "errno", None) == errno.EOPNOTSUPP
            # An unsupported ACL is not a missing DAC permission. Reuse exactly
            # the existing namespace-only admission paths; do not grant any DAC
            # rights or claim that nested folders / existing files are writable.
            if unsupported and (automatic_source_writable(source, video, account) or
                                registered_source_writable(source, video, account)):
                ready.add(source)
                print("MEDIA_MLD_SOURCE_ACL=DIRECT_DAC_NO_ACL")
            else:
                print("MEDIA_MLD_SOURCE_ACL=" +
                      ("ACL_UNSUPPORTED" if unsupported else "NOT_PROVEN"), file=sys.stderr)
    return ready


def revoke_after_inventory_removal(account):
    if not MEDIA_ACL_GRANTS.exists() and not MEDIA_ACL_GRANTS.is_symlink():
        return
    import fcntl
    try:
        with os.fdopen(os.open(MEDIA_LOCK, os.O_RDONLY | os.O_NOFOLLOW |
                               os.O_NONBLOCK), "rb") as lock:
            info = os.fstat(lock.fileno())
            if not stat.S_ISREG(info.st_mode) or info.st_uid or info.st_mode & 0o022:
                raise NotReady("invalid media lock")
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            if not MEDIA_LEDGER.exists() and not MEDIA_LEDGER.is_symlink():
                mld_data_source_acls([], None, account, False)
    except (NotReady, OSError):
        print("MEDIA_MLD_SOURCE_ACL=REVOKE_PENDING", file=sys.stderr)


def reconcile_media_paths():
    import fcntl
    children = set()
    allowed, acl, inherit = media_policy(children)
    explicit_policy = any(key in os.environ for key in (
        "VDR_SUITE_MEDIA_WRITE_ROOTS", "VDR_SUITE_MEDIA_ACL_ROOTS",
        "VDR_SUITE_MEDIA_INHERIT_ROOTS")) or any(
            p.exists() or p.is_symlink() for p in (MEDIA_LOCAL, MEDIA_VENDOR))
    if (explicit_policy and not allowed and not children and
            not MEDIA_RUNTIME.exists() and not MEDIA_LEDGER.exists() and
            not MEDIA_ACL_GRANTS.exists() and not MEDIA_ACL_GRANTS.is_symlink()):
        return
    backend = read_config()
    unit = properties()
    if (not reviewed_media_dropins(unit, allow_legacy=True) or unit["User"] != "vdr" or
            unit["Group"] != "vdr" or AGENT_BIN not in unit["ExecStart"] or
            "--config " + str(CONFIG) not in unit["ExecStart"] or
            unit["FragmentPath"] not in ("/usr/lib/systemd/system/" + UNIT,
                                        "/lib/systemd/system/" + UNIT)):
        raise NotReady("unexpected media service")
    account = pwd.getpwnam(unit["User"])
    uid = account.pw_uid
    if not uid:
        raise NotReady("privileged media service")
    if not MEDIA_LEDGER.exists():
        # A fresh installation needs its native VDR recording destination
        # before the first import source is saved. The host's own verified
        # recording path is the authority; no web path or source ACL here.
        ready = set()
        if not explicit_policy:
            configured, native_acl = native_recording_root(backend)
            native = verified_native_recording_root(configured, configured)
            if native and prepare_native_recording_namespace(
                    native, account, native_acl and native == configured):
                ready.add(native)
            else:
                print("MEDIA_NATIVE_RECORDING_ROOT=NOT_READY", file=sys.stderr)
        revoke_after_inventory_removal(account)
        sync_media_namespace(ready)
        print(f"MEDIA_PATH_RECONCILIATION=APPLIED selected={len(ready)} inventory=absent")
        return
    with os.fdopen(os.open(MEDIA_LOCK, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK), "rb") as lock:
        info = os.fstat(lock.fileno())
        if not stat.S_ISREG(info.st_mode) or info.st_uid or info.st_mode & 0o022:
            raise NotReady("invalid media lock")
        # PathChanged can arrive between atomic rename and editor unlock.
        for attempt in range(11):
            try:
                fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                break
            except BlockingIOError:
                if attempt == 10:
                    raise
                time.sleep(0.05)
        inventory = read_root_owned_media_dropin(MEDIA_LEDGER)
        selected = selected_media_roots(inventory, backend, allowed, children)
        ready = set()
        sources = [row.split("\t")[2] for row in inventory.splitlines()]
        # Removed sources lose the Suite's own grant under every policy.
        mld_data_source_acls(sources, None, account, False)
        # Explicit managed policy wins. Without one, the root-owned local
        # inventory, matching configured backend ID and verified native VDR
        # path establish locality. A public HTTPS control-plane URL does not
        # make these local filesystem resources remote.
        if not explicit_policy:
            configured, native_acl = native_recording_root(backend)
            native = verified_native_recording_root(
                configured, inventory.splitlines()[0].split("\t")[3])
            if native:
                # A canonical alias is enough for namespace-only access,
                # never a reason to grant new DAC rights via a mutable link.
                if prepare_native_recording_namespace(
                        native, account, native_acl and native == configured):
                    ready.add(native)
                else:
                    print("MEDIA_NATIVE_RECORDING_ROOT=NOT_WRITABLE", file=sys.stderr)
                granted = mld_data_source_acls(
                    sources, native, account, native_acl and native == configured)
                # On MLD every new source ACL must be recorded and revocable.
                mld = mld_native_video_layout()
                for source in sources:
                    if (source in granted or
                            automatic_source_writable(source, native, account) or
                            (not mld and automatic_native_source_acl(
                                source, native, account,
                                native_acl and native == configured)) or
                            registered_source_writable(source, native, account)):
                        ready.add(source)
            else:
                print("MEDIA_NATIVE_RECORDING_ROOT=NOT_VERIFIED", file=sys.stderr)
        for path in sorted(selected):
            try:
                child = path not in allowed
                fd = media_directory(path, same_mount=True) if child else media_directory(path)
                try:
                    if child or path in acl:
                        apply_directory_acl(fd, uid, path in inherit)
                    ready.add(path)
                finally:
                    os.close(fd)
            except (NotReady, OSError):
                print("Media root unavailable or ACL policy not applicable", file=sys.stderr)
        sync_media_namespace(ready)
        direct = len(ready.intersection(sources))
        state = "APPLIED" if direct == len(set(sources)) else "INCOMPLETE"
        print(f"MEDIA_PATH_RECONCILIATION={state} selected={len(ready)} "
              f"sources_direct={direct}/{len(set(sources))}")


def reconcile_media_fileop_socket():
    """Configure the optional file helper for the Agent account."""
    socket = "vdr-suite-media-fileop.socket"
    helper = Path("/usr/libexec/vdr-suite/vdr-suite-media-fileop")

    if not helper.is_file():
        return

    unit = properties()
    user = unit["User"]
    if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_-]*", user):
        raise NotReady("invalid fileop Agent account")

    account = pwd.getpwnam(user)
    if account.pw_uid == 0:
        raise NotReady("privileged fileop Agent account")

    directory = Path("/run/systemd/system") / (socket + ".d")
    directory.mkdir(mode=0o755, exist_ok=True)

    override = directory / "30-agent-owner.conf"
    desired = (
        "[Socket]\n"
        "SocketUser=" + user + "\n"
        "SocketMode=0600\n"
    )

    changed = not override.exists() or override.read_text() != desired

    if changed:
        atomic_media_file(override, desired)
        command(["systemctl", "daemon-reload"])
        command(["systemctl", "restart", socket])
    else:
        command(["systemctl", "start", socket])


def reconcile_optional_media_policy():
    try:
        reconcile_media_fileop_socket()
    except (NotReady, OSError, KeyError) as error:
        print("MEDIA_FILEOP_SOCKET=DEFERRED: " + type(error).__name__,
              file=sys.stderr)
    try:
        reconcile_media_paths()
    except (NotReady, OSError, UnicodeError, KeyError) as error:
        print("Local media path reconciliation deferred: " + type(error).__name__,
              file=sys.stderr)


def reviewed_media_dropins(unit, allow_legacy=False):
    actual = unit["DropInPaths"].split()
    if not actual:
        return True
    trusted = set(MEDIA_DROPINS) | {str(MEDIA_RUNTIME)}
    if len(actual) > 2 or not set(actual) <= trusted or (
            len(actual) == 2 and str(MEDIA_RUNTIME) not in actual):
        return False
    try:
        for path in actual:
            content = read_root_owned_media_dropin(Path(path))
            if Path(path) == MEDIA_RUNTIME:
                if not content.startswith(MEDIA_HEADER):
                    return False
                content = content[len(MEDIA_HEADER):]
            if allow_legacy and path == MEDIA_DROPINS[0]:
                # Recognize the exact old installer-generated Media Tools
                # command override on upgrades; never accept arbitrary ExecStart.
                legacy = ("ExecStart=", "ExecStart=" + AGENT_BIN +
                          " --config " + str(CONFIG) +
                          " --enable-media-import --enable-media-shrink"
                          " --media-shrink-state-dir /var/lib/vdr-suite/backend-agent/media-shrink")
                lines = content.splitlines()
                if (lines and lines[0] == "[Service]" and
                        all(lines.count(line) == 1 for line in legacy) and
                        lines.index(legacy[0]) + 1 == lines.index(legacy[1])):
                    content = "\n".join(line for line in lines if line not in legacy)
            if not media_paths_only(content):
                return False
        return True
    except (NotReady, OSError, UnicodeError):
        return False


def preflight():
    unit = properties()
    if (unit["LoadState"] != "loaded" or
            unit["ActiveState"] != "active" or
            unit["SubState"] != "running" or
            unit["UnitFileState"] not in ("disabled", "enabled") or
            unit["User"] != "vdr" or unit["Group"] != "vdr" or
            not reviewed_media_dropins(unit) or
            unit["FragmentPath"] not in (
                "/usr/lib/systemd/system/" + UNIT,
                "/lib/systemd/system/" + UNIT) or
            AGENT_BIN not in unit["ExecStart"] or
            "--config " + str(CONFIG) not in unit["ExecStart"]):
        raise NotReady("installed Agent unit differs from reviewed running unit")
    backend = read_config()
    agent_id, identity_backend = check_identity()
    if identity_backend != backend or read_status(backend) != agent_id:
        raise NotReady("Agent status does not match local identity")
    return unit["UnitFileState"], agent_id, backend


def first_run_service_state(unit):
    """Read-only service discovery; no install, enroll, systemctl mutation."""
    properties = command(["systemctl", "show", unit, "-p", "LoadState",
                          "-p", "ActiveState"])
    values = dict(line.split("=", 1) for line in properties.splitlines()
                  if "=" in line)
    if values.get("LoadState") != "loaded":
        return "NOT_INSTALLED"
    return "RUNNING" if values.get("ActiveState") == "active" else "NOT_RUNNING"


def first_run_agent_state():
    """Classify local setup without reading or changing protected credentials.

    This is an internal preflight for a later installer-owned setup flow,
    not an end-user command and not proof that the Agent is connected.
    """
    if first_run_service_state("vdr.service") != "RUNNING":
        return "VDR_UNAVAILABLE"
    if first_run_service_state("vdr-suite-daemon.service") != "RUNNING":
        return "DAEMON_UNAVAILABLE"
    if first_run_service_state(UNIT) == "NOT_INSTALLED":
        return "AGENT_NOT_INSTALLED"
    if CONFIG.is_symlink() or not CONFIG.is_file():
        return "CONFIGURATION_REQUIRED"
    # An existing enrollment/identity must never be overwritten or
    # automatically recreated after an interrupted first run.
    identity = Path(IDENTITY)
    enrollment = Path(ENROLLMENT)
    if identity.is_symlink() or enrollment.is_symlink():
        return "UNEXPECTED_AGENT_STATE"
    if identity.is_file():
        return "IDENTITY_PRESENT"
    if enrollment.is_file():
        return "ENROLLMENT_PENDING"
    if identity.exists() or enrollment.exists():
        return "UNEXPECTED_AGENT_STATE"
    try:
        read_config()
    except (NotReady, OSError):
        return "CONFIGURATION_REQUIRED"
    return "ENROLLMENT_REQUIRED"



def prepare_local_enrollment():
    """Installer-owned one-time setup. The Agent consumes this package later.

    Reuses the existing Control Plane enrollment command and does not start
    services, create credentials itself, or replace prior identities.
    """
    if os.geteuid() != 0:
        raise NotReady("root required for initial Agent enrollment")
    if first_run_agent_state() != "ENROLLMENT_REQUIRED":
        raise NotReady("local Agent is not awaiting a first enrollment")
    backend = read_config(CONFIG)
    if backend != "default":
        raise NotReady("automatic local setup requires the default Backend")
    unit = properties()
    # Report the exact rejected property without logging ExecStart,
    # environment, enrollment material or any systemd override contents.
    # Keep the existing reviewed-unit requirements unchanged.
    checks = (
        ("load-state", unit["LoadState"] == "loaded"),
        ("active-state", unit["ActiveState"] == "inactive"),
        ("unit-file-state", unit["UnitFileState"] in ("disabled", "enabled")),
        ("service-user", unit["User"] == "vdr"),
        ("service-group", unit["Group"] == "vdr"),
        ("drop-ins", reviewed_media_dropins(unit)),
        ("agent-executable", AGENT_BIN in unit["ExecStart"]),
        ("agent-config-argument",
         "--config " + str(CONFIG) in unit["ExecStart"]),
    )
    for property_name, accepted in checks:
        if not accepted:
            raise NotReady("installed Agent service is not ready for initial setup: "
                           + property_name)

    state_dir = Path(ENROLLMENT).parent
    try:
        directory = state_dir.lstat()
        vdr = pwd.getpwnam("vdr")
    except (OSError, KeyError) as exc:
        raise NotReady("Agent state directory or service account missing") from exc
    if (not stat.S_ISDIR(directory.st_mode) or
            directory.st_mode & 0o077 or
            directory.st_uid not in (0, vdr.pw_uid) or
            Path(IDENTITY).exists() or Path(IDENTITY).is_symlink() or
            Path(ENROLLMENT).exists() or Path(ENROLLMENT).is_symlink() or
            Path(ENROLLMENT + ".pending").exists()):
        raise NotReady("Agent state is not a clean first-install state")
    database = Path(DATABASE)
    if database.is_symlink() or not database.is_file():
        raise NotReady("configured local Control Plane database unavailable")
    if directory.st_uid == 0 and vdr.pw_uid != 0:
        os.chown(state_dir, vdr.pw_uid, vdr.pw_gid)

    # Existing tool registers the one-time verifier with the Control Plane;
    # the raw token is contained only in the protected enrollment file.
    command([ENROLL_BIN, "--database", str(database), "--backend", backend,
             "--output", ENROLLMENT])

    # The enrollment binary runs as root. Hand over only the created file
    # to the packaged vdr:vdr Agent, without reading or printing its token.
    try:
        fd = os.open(ENROLLMENT, os.O_RDONLY | os.O_NOFOLLOW | os.O_CLOEXEC)
        try:
            entry = os.fstat(fd)
            if (not stat.S_ISREG(entry.st_mode) or
                    stat.S_IMODE(entry.st_mode) != 0o600 or
                    entry.st_nlink != 1 or entry.st_uid != 0):
                raise NotReady("created enrollment package is not protected")
            os.fchown(fd, vdr.pw_uid, vdr.pw_gid)
        finally:
            os.close(fd)
    except OSError as exc:
        raise NotReady("enrollment created but Agent ownership setup failed") from exc
    return "ENROLLMENT_PREPARED"


def channel_observation_source(path=CONFIG):
    """Require installer-selected channel facts before starting an Agent.

    No guessing the MLD VDR configuration directory or changing a pre-existing
    Agent configuration. The distribution setup owns this configuration.
    """
    fields = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if line and not line.startswith("#") and "=" in line:
            key, value = line.split("=", 1)
            fields[key] = value.strip()
    adapters = [x.strip() for x in fields.get("ADAPTERS", "").split(",") if x.strip()]
    domains = [x.strip() for x in fields.get("OBSERVATION_DOMAINS", "").split(",") if x.strip()]
    if "channels-conf" not in adapters or "channels" not in domains:
        raise NotReady("Channel observation is not configured")
    source = Path(fields.get("CHANNELS_CONF_PATH", ""))
    # MLD channels.conf may legitimately link to the selected channel list.
    if not source.is_absolute() or not source.is_file():
        raise NotReady("configured VDR channel source is unavailable")
    return source


def check_channel_observation(backend, agent_id):
    """Read the existing Agent administration cursor; never infer freshness."""
    try:
        status = json.loads(command([ADMIN_BIN, "--backend", backend, "--status"]))
    except (TypeError, ValueError) as exc:
        raise NotReady("invalid Channel observation response") from exc
    observation = status.get("channelObservation") or {}
    now = int(time.time())
    if (status.get("present") is not True or
            status.get("backendId") != backend or
            status.get("agentId") != agent_id or
            type(status.get("backendGeneration")) is not int or
            not observation.get("present") or
            observation.get("backendGeneration") != status["backendGeneration"] or
            type(observation.get("snapshotGeneration")) is not int or
            observation["snapshotGeneration"] < 1 or
            type(observation.get("producerSequence")) is not int or
            observation["producerSequence"] < 1 or
            not isinstance(observation.get("resourceRevision"), str) or
            not observation["resourceRevision"] or
            type(observation.get("factCount")) is not int or
            observation["factCount"] < 1 or
            type(observation.get("acceptedAt")) is not int or
            not now - 150 <= observation["acceptedAt"] <= now + 5):
        raise NotReady("matching current VDR Channel observation unavailable")


def activate_local_agent():
    """Installer-owned activation, not a browser or ordinary user command.

    Consumes prepared enrollment through the actual packaged Agent service;
    checks its original security/health and Channel cursor before enabling
    boot startup through the existing guarded preflight.
    """
    if os.geteuid() != 0:
        raise NotReady("root required for local Agent activation")
    if first_run_agent_state() != "ENROLLMENT_PENDING":
        raise NotReady("local Agent has no pending first enrollment")
    backend = read_config()
    if backend != "default":
        raise NotReady("automatic local activation requires the default Backend")
    unit = properties()
    # A previous first-run attempt may have started the reviewed Agent,
    # then timed out while its enrollment transport was unavailable. Resume
    # the same pending enrollment without starting a second Agent process.
    if (unit["LoadState"] != "loaded" or
            unit["ActiveState"] not in ("inactive", "active") or
            (unit["ActiveState"] == "active" and unit["SubState"] != "running") or
            unit["UnitFileState"] not in ("disabled", "enabled") or
            unit["User"] != "vdr" or unit["Group"] != "vdr" or
            not reviewed_media_dropins(unit) or
            unit["FragmentPath"] not in (
                "/usr/lib/systemd/system/" + UNIT,
                "/lib/systemd/system/" + UNIT) or
            AGENT_BIN not in unit["ExecStart"] or
            "--config " + str(CONFIG) not in unit["ExecStart"]):
        raise NotReady("Agent service does not match packaged local setup")
    channel_observation_source()
    enrollment = Path(ENROLLMENT)
    info = enrollment.lstat()
    vdr = pwd.getpwnam("vdr")
    if (not stat.S_ISREG(info.st_mode) or
            stat.S_IMODE(info.st_mode) != 0o600 or
            info.st_nlink != 1 or info.st_uid != vdr.pw_uid or
            Path(IDENTITY).exists() or Path(IDENTITY).is_symlink()):
        raise NotReady("pending enrollment is not owned by packaged Agent")

    if unit["ActiveState"] == "inactive":
        command(["systemctl", "start", UNIT])

    # Enrollment, first heartbeat and a complete Channel snapshot are
    # asynchronous. Never treat a successful systemctl start as readiness.
    ready = None
    deadline = time.monotonic() + 90
    while time.monotonic() < deadline:
        try:
            state, agent_id, current_backend = preflight()
            if current_backend != backend:
                raise NotReady("Agent bound to unexpected Backend")
            check_channel_observation(backend, agent_id)
            ready = (state, agent_id, current_backend)
            break
        except NotReady:
            time.sleep(2)
    if ready is None:
        raise NotReady("Agent or Channel observation not ready after first start")

    # Reuse the same approved post-enrollment autostart path and its
    # mandatory second preflight. No restart and no second enrollment.
    state, agent_id, current_backend = preflight()
    if ready[1:] != (agent_id, current_backend):
        raise NotReady("Agent identity changed before enabling boot startup")
    check_channel_observation(current_backend, agent_id)
    if state == "disabled":
        command(["systemctl", "enable", UNIT])
    if (command(["systemctl", "is-enabled", UNIT]) != "enabled" or
            command(["systemctl", "is-active", UNIT]) != "active"):
        raise NotReady("could not verify Agent boot startup and running state")
    return "READY"




def initialize_fresh_local_provider_ownership(backend):
    """Set only missing local owner bindings during first-time enrollment.

    Existing records, including inactive ones, are deliberate admin choices.
    Ordinary restarts and upgrades with an existing identity skip this path.
    """
    for status_option, set_option in (
            ("--live-provider-ownership-status", "--set-live-owner"),
            ("--timer-provider-ownership-status", "--set-timer-create-owner")):
        argv = [COMMAND_ADMIN_BIN, "--database", DATABASE, "--backend", backend]
        try:
            status = json.loads(command(argv + [status_option]))
        except (TypeError, ValueError) as exc:
            raise NotReady("invalid local provider ownership status") from exc
        if not isinstance(status, dict) or type(status.get("present")) is not bool:
            raise NotReady("invalid local provider ownership status")
        if status["present"]:
            continue
        try:
            result = json.loads(command(argv + [set_option]))
        except (TypeError, ValueError) as exc:
            raise NotReady("invalid local provider ownership update") from exc
        if not isinstance(result, dict) or result.get("accepted") is not True:
            raise NotReady("local provider ownership update was not accepted")


def installer_onboard_local():
    """One installer-owned, resumable step; no browser/daemon privileges.

    Every supported distribution should call this after installing the
    packaged Agent unit and configuring its actual HTTPS Control Plane and
    channels.conf. It never creates a second enrollment or changes an
    existing Agent identity. Distribution-specific automatic triggers
    remain packaging integration work.
    """
    if os.geteuid() != 0:
        raise NotReady("root required for package-owned local onboarding")
    state = first_run_agent_state()
    if state not in ("ENROLLMENT_REQUIRED", "ENROLLMENT_PENDING",
                     "IDENTITY_PRESENT"):
        raise NotReady("local VDR/Agent installation is not ready: " + state)
    if read_config() != "default":
        raise NotReady("automatic local setup requires the default Backend")
    channel_observation_source()
    apply_native_media_policy()
    reconcile_optional_media_policy()

    if state == "IDENTITY_PRESENT":
        # A power loss after enrollment can leave the protected identity on
        # disk while the service was never enabled. Resume that exact identity
        # through the reviewed package unit; NEVER create another enrollment.
        unit = properties()
        if (unit["LoadState"] != "loaded" or
                unit["UnitFileState"] not in ("disabled", "enabled") or
                unit["User"] != "vdr" or unit["Group"] != "vdr" or
                not reviewed_media_dropins(unit) or
                unit["FragmentPath"] not in (
                    "/usr/lib/systemd/system/" + UNIT,
                    "/lib/systemd/system/" + UNIT) or
                AGENT_BIN not in unit["ExecStart"] or
                "--config " + str(CONFIG) not in unit["ExecStart"] or
                unit["ActiveState"] not in ("active", "inactive")):
            raise NotReady("existing Agent service differs from reviewed unit")
        agent_id, existing_backend = check_identity()
        if existing_backend != "default":
            raise NotReady("existing identity belongs to another Backend")
        if unit["ActiveState"] == "inactive":
            command(["systemctl", "start", UNIT])
        # The previous process may still be establishing its first lease and
        # Channel observation. Neither a transient offline state nor a
        # running service is sufficient proof of readiness.
        deadline = time.monotonic() + 90
        while True:
            try:
                unit_state, current_agent, backend = preflight()
                if current_agent != agent_id or backend != existing_backend:
                    raise NotReady("existing Agent identity changed")
                check_channel_observation(backend, current_agent)
                break
            except NotReady:
                if time.monotonic() >= deadline:
                    raise NotReady("existing Agent did not become ready")
                time.sleep(2)
        if unit_state == "disabled":
            # Re-check the same identity and observations immediately before
            # touching the boot policy.
            next_state, next_agent, next_backend = preflight()
            if (next_state != "disabled" or next_agent != agent_id or
                    next_backend != backend):
                raise NotReady("Agent changed before boot enable")
            check_channel_observation(backend, agent_id)
            command(["systemctl", "enable", UNIT])
        if (command(["systemctl", "is-enabled", UNIT]) != "enabled" or
                command(["systemctl", "is-active", UNIT]) != "active"):
            raise NotReady("Agent boot/runtime state not confirmed")
        return "READY"

    if state == "ENROLLMENT_REQUIRED":
        # A successful first call leaves an enrollment file, so retrying
        # cannot issue a second token or re-register the same Backend.
        prepare_local_enrollment()
    # A pending enrollment resumes here. Seed missing owners before the
    # Agent consumes the enrollment; existing identities are never changed.
    initialize_fresh_local_provider_ownership("default")
    return activate_local_agent()



def local_channels_path():
    """Locate the existing single local VDR channel file, including MLD links."""
    present = []
    for candidate in DEFAULT_CHANNEL_SOURCES:
        path = Path(candidate)
        if path.is_file() and path.stat().st_size > 0:
            present.append(path)
    if not present:
        raise NotReady("local VDR channels.conf is not available")
    if len(present) > 1 and present[0].resolve() != present[1].resolve():
        raise NotReady("multiple different channel sources; select one in the Agent config")
    return str(present[0])


def configure_local_first_run():
    """Fill only fresh packaged defaults from the local VDR; never edit identity."""
    if os.geteuid() != 0:
        raise NotReady("root required for local first-run configuration")
    if Path(IDENTITY).exists() or Path(ENROLLMENT).exists():
        return False
    path = CONFIG
    if path.is_symlink() or not path.is_file():
        raise NotReady("packaged Agent configuration unavailable")
    original = path.read_text(encoding="utf-8")
    values = {}
    for line in original.splitlines():
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        if "=" not in line:
            raise NotReady("invalid Agent configuration")
        key, value = line.split("=", 1)
        if key in values:
            raise NotReady("duplicate Agent configuration key")
        values[key] = value.strip()
    if (values.get("BACKEND_ID") != "default" or
            values.get("IDENTITY_PATH") != IDENTITY or
            values.get("ENROLLMENT_PATH") != ENROLLMENT):
        raise NotReady("not a packaged local default backend")
    origin = values.get("CONTROL_PLANE_URL", "")
    if origin == "https://control-plane.example.invalid":
        origin = LOCAL_CONTROL_PLANE
    elif origin != LOCAL_CONTROL_PLANE:
        # An administrator's existing HTTPS origin is not changed.
        read_config(path)
    channel = values.get("CHANNELS_CONF_PATH", "")
    if not channel or not Path(channel).is_file():
        # Only the packaged default may be replaced automatically.
        if channel not in ("", *DEFAULT_CHANNEL_SOURCES):
            raise NotReady("configured VDR channel source is unavailable")
        channel = local_channels_path()
    elif Path(channel).stat().st_size == 0:
        raise NotReady("VDR channel file is empty")
    adapters = [v for v in values.get("ADAPTERS", "").split(",") if v]
    domains = [v for v in values.get("OBSERVATION_DOMAINS", "").split(",") if v]
    if "channels-conf" not in adapters:
        adapters.append("channels-conf")
    for domain in ("backend-health", "channels"):
        if domain not in domains:
            domains.append(domain)
    updates = {
        "CONTROL_PLANE_URL": origin,
        "CHANNELS_CONF_PATH": channel,
        "ADAPTERS": ",".join(adapters),
        "OBSERVATION_DOMAINS": ",".join(domains),
    }
    changed = {k: v for k, v in updates.items() if values.get(k) != v}
    if not changed:
        return False
    details = path.stat()
    if (not stat.S_ISREG(details.st_mode) or details.st_mode & 0o022 or
            details.st_nlink != 1):
        raise NotReady("Agent config has unexpected file permissions")
    next_lines = []
    found = set()
    for line in original.splitlines(keepends=True):
        key = line.split("=", 1)[0]
        if key in changed and not line.lstrip().startswith("#"):
            next_lines.append(key + "=" + changed[key] + "\n")
            found.add(key)
        else:
            next_lines.append(line)
    if found != set(changed):
        raise NotReady("Agent configuration is missing packaged keys")
    # Validate the exact resulting file before replacing the original.
    candidate = None
    try:
        with tempfile.NamedTemporaryFile(
                mode="w", encoding="utf-8", dir=path.parent,
                prefix=".vdr-suite-first-run-", delete=False) as tmp:
            candidate = Path(tmp.name)
            os.fchmod(tmp.fileno(), stat.S_IMODE(details.st_mode))
            os.fchown(tmp.fileno(), details.st_uid, details.st_gid)
            tmp.write("".join(next_lines))
            tmp.flush()
            os.fsync(tmp.fileno())
        read_config(candidate)
        if Path(IDENTITY).exists() or Path(ENROLLMENT).exists():
            raise NotReady("Agent identity appeared during setup")
        os.replace(candidate, path)
    finally:
        if candidate is not None and candidate.exists():
            candidate.unlink()
    return True


def local_control_plane_configured():
    """Only the exact packaged loopback origin uses the daemon-ready gate."""
    try:
        return ("CONTROL_PLANE_URL=" + LOCAL_CONTROL_PLANE in
                CONFIG.read_text(encoding="utf-8").splitlines())
    except OSError:
        return False


def wait_for_local_daemon_listener(attempts=30):
    """Wait for the daemon's actual loopback listener, not just systemd active.

    On MLD the daemon can be active while its HTTP runtime is still starting.
    This never performs enrollment, touches credentials or follows redirects.
    """
    for attempt in range(attempts + 1):
        try:
            with socket.create_connection(("127.0.0.1", 18080), timeout=1):
                return True
        except OSError:
            if attempt < attempts:
                time.sleep(1)
    return False


def automatic_first_run():
    """Same-host automatic entrypoint for packaged boot/start orchestration.

    Configuration may not exist on a newly installed machine. Report a
    deferred state without modifying anything; a later service start or
    config-file change can retry. This reuses the exact installer pathway.
    """
    if os.geteuid() != 0:
        raise NotReady("root required for automatic first-run")
    state = first_run_agent_state()
    if state == "IDENTITY_PRESENT":
        # Existing installations must not be started or re-enrolled during
        # a daemon reboot or an ordinary upgrade. Explicit installer-onboard
        # remains available for a deliberately resumed incomplete install.
        apply_native_media_policy()
        reconcile_optional_media_policy()
        return "ALREADY_CONFIGURED"
    if state == "CONFIGURATION_REQUIRED":
        # A fresh package can contain a placeholder origin and no selected
        # channels. Reuse its existing local daemon without any TLS proxy.
        try:
            configure_local_first_run()
        except (NotReady, OSError):
            return "DEFERRED_CONFIGURATION_REQUIRED"
        state = first_run_agent_state()
    if state not in ("ENROLLMENT_REQUIRED", "ENROLLMENT_PENDING",
                     "IDENTITY_PRESENT"):
        return "DEFERRED_" + state
    try:
        read_config()
        channel_observation_source()
    except (NotReady, OSError):
        return "DEFERRED_CONFIGURATION_REQUIRED"
    # systemd 'active' only means the daemon process started. On a fresh
    # MLD boot its API can become available several seconds later. Do not
    # create a one-time enrollment before the local daemon is listening.
    if (local_control_plane_configured() and
            not wait_for_local_daemon_listener()):
        return "DEFERRED_DAEMON_UNAVAILABLE"
    return installer_onboard_local()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    choice = parser.add_mutually_exclusive_group(required=True)
    choice.add_argument("--check", action="store_true",
                        help="readiness check only; never change systemd")
    choice.add_argument("--enable", action="store_true",
                        help="after enrollment, enable boot startup without restart")
    choice.add_argument("--setup-status", action="store_true",
                        help="inspect local first-run state without enrollment or changes")
    choice.add_argument("--prepare-enrollment", action="store_true",
                        help="installer-only: prepare one-time local enrollment")
    choice.add_argument("--activate-local", action="store_true",
                        help="installer-only: start enrolled local Agent, confirm Channels, enable boot")
    choice.add_argument("--installer-onboard", action="store_true",
                        help="installer-only: resume local Agent enrollment and activation once")
    choice.add_argument("--auto-first-run", action="store_true",
                        help="package-owned automatic first-run; defer if not configured")
    args = parser.parse_args()
    try:
        if args.auto_first_run:
            print("LOCAL_BACKEND_SETUP=" + automatic_first_run())
            return 0
        if args.installer_onboard:
            print("LOCAL_BACKEND_SETUP=" + installer_onboard_local())
            return 0
        if args.activate_local:
            print("LOCAL_BACKEND_SETUP=" + activate_local_agent())
            return 0
        if args.prepare_enrollment:
            print("LOCAL_BACKEND_SETUP=" + prepare_local_enrollment())
            return 0
        if args.setup_status:
            print("LOCAL_BACKEND_SETUP=" + first_run_agent_state())
            return 0
        if args.enable and os.geteuid() != 0:
            raise NotReady("root required for systemd enable")
        state, agent_id, backend = preflight()
        if args.check:
            print("AGENT_BOOT_PREFLIGHT=PASS")
            print("AGENT_AUTOSTART=" + state)
            return 0
        # Recheck immediately before changing the persistent boot policy.
        state2, agent_id2, backend2 = preflight()
        if agent_id2 != agent_id or backend2 != backend or state2 != state:
            raise NotReady("Agent identity or systemd state changed")
        if state == "disabled":
            command(["systemctl", "enable", UNIT])  # Deliberately NOT --now.
        if command(["systemctl", "is-enabled", UNIT]) != "enabled" or (
                command(["systemctl", "is-active", UNIT]) != "active"):
            raise NotReady("could not verify enabled and still-running service")
        print("AGENT_AUTOSTART=ENABLED")
        print("AGENT_RESTART=NOT_REQUESTED")
        return 0
    except NotReady as exc:
        print("AGENT_BOOT_PREFLIGHT=BLOCKED: " + str(exc), file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
