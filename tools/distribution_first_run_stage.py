#!/usr/bin/env python3
"""Shared package staging for VDR-Suite local first-run on any distribution.

Called by the distribution package recipe after make install-runtime DESTDIR=... and before
creating/installing the package. Never modifies the live /etc directory.
The package/first-boot adapter, not a browser request, owns privileged onboarding.
"""
import argparse
import os
import re
from pathlib import Path
import stat
import sys
import tempfile
from urllib.parse import urlsplit

from vdr_suite_backend_agent_autostart import NotReady, read_config, managed_media_entries, MEDIA_VENDOR

PLACEHOLDER = "https://control-plane.example.invalid"
LOCAL_ORIGIN = "http://127.0.0.1:18080"
AGENT_REL = Path("etc/vdr-suite/backend-agent.conf")
DAEMON_REL = Path("etc/default/vdr-suite-daemon")


def checked_staging_file(root, rel):
    path = root / rel
    # DESTDIR must not contain links escaping into the host's real /etc.
    # Checking only the leaf would allow an intermediate /etc symlink.
    current = root
    for part in rel.parts:
        current = current / part
        if current.is_symlink():
            raise NotReady("linked package staging path: " + str(rel))
    if not path.is_file() or not path.resolve().is_relative_to(root.resolve()):
        raise NotReady("missing or escaped staged package file: " + str(rel))
    return path


def validated_origin(url):
    # Fresh same-host installations use the installed Daemon directly.
    # All non-loopback Control Plane origins still require trusted HTTPS.
    if not url:
        return LOCAL_ORIGIN
    if url == LOCAL_ORIGIN:
        return url
    if any(c.isspace() or ord(c) < 32 for c in url):
        raise NotReady("invalid Control Plane origin")
    try:
        parsed = urlsplit(url)
        # No implicit remote host, credentials, paths, query, or fragments.
        if (parsed.scheme != "https" or not parsed.hostname or
                parsed.hostname.endswith(".invalid") or
                parsed.username or parsed.password or parsed.query or
                parsed.fragment or parsed.path not in ("", "/") or
                parsed.port is not None and not 1 <= parsed.port <= 65535):
            raise NotReady("Control Plane origin must be an HTTPS origin")
    except ValueError as exc:
        raise NotReady("invalid Control Plane origin") from exc
    return url.rstrip("/")


def validated_channels(value):
    if (not value or any(c.isspace() or ord(c) < 32 for c in value)
            or not value.startswith("/") or "//" in value or
            any(segment in (".", "..") for segment in value.split("/"))):
        raise NotReady("channel source must be a stable absolute VDR path")
    # This source is installed by VDR, not by the Suite package. A symlink
    # to the user's selected channel list is valid at runtime.
    return value



def validated_ca_certificate(value):
    """distribution-selected CA file: absolute path, no interpolation or guesses."""
    if (not value or not value.startswith("/") or "//" in value or
            any(c.isspace() or ord(c) < 32 for c in value) or
            any(part in (".", "..") for part in value.split("/"))):
        raise NotReady("CA certificate path must be a stable absolute path")
    return value


def settings(text):
    items = {}
    for line in text.splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        if "=" not in line:
            raise NotReady("invalid staged Agent configuration")
        k, v = line.split("=", 1)
        if k in items:
            raise NotReady("duplicate staged Agent config: " + k)
        items[k] = v.strip()
    return items


def substitute(source, updates):
    lines = source.splitlines(keepends=True)
    seen = set()
    for i, line in enumerate(lines):
        key = line.split("=", 1)[0].strip()
        if not key.startswith("#") and key in updates:
            if key in seen:
                raise NotReady("duplicate staged Agent config: " + key)
            seen.add(key)
            lines[i] = key + "=" + updates[key] + "\n"
    if seen != set(updates):
        raise NotReady("staged Agent config is missing expected keys")
    return "".join(lines)


def update_atomically(path, content):
    previous = path.read_text(encoding="utf-8")
    if previous == content:
        return False
    details = path.stat()
    if not stat.S_ISREG(details.st_mode) or details.st_mode & 0o022:
        raise NotReady("staged package file permissions are unsafe")
    temp = None
    try:
        with tempfile.NamedTemporaryFile(
                mode="w", encoding="utf-8", dir=path.parent,
                prefix=".suite-first-run-", delete=False) as output:
            temp = Path(output.name)
            os.fchmod(output.fileno(), stat.S_IMODE(details.st_mode))
            output.write(content)
            output.flush()
            os.fsync(output.fileno())
        os.replace(temp, path)
    finally:
        if temp is not None and temp.exists():
            temp.unlink()
    return True


def checked_stage_root(root):
    root = Path(root)
    if (not root.is_absolute() or root.is_symlink() or
            root.resolve() == Path("/") or not root.is_dir()):
        raise NotReady("a separate absolute DESTDIR package staging root is required")
    return root


def media_root(value):
    """Native recipe inputs only, not web source configuration."""
    if (not re.fullmatch(r"/[A-Za-z0-9._/-]+", value) or
            value == "/" or str(Path(value)) != value or
            any(part in ("", ".", "..") for part in value[1:].split("/"))):
        raise NotReady("media root must be a canonical absolute package path")
    return value


def stage_media_paths(root, write_roots, acl_roots, recording_root=None, managed=()):
    """Stage native systemd policy for explicitly distribution-owned roots.

    No media directories are created, inspected or changed at package build
    time. ACLs are optional; the distro may instead provision a media group.
    The existing local /etc drop-in can override the vendor drop-in.
    """
    root = checked_stage_root(root)
    entries = managed_media_entries(managed)
    policy = MEDIA_VENDOR.relative_to("/")
    if not entries and ((root / policy).exists() or (root / policy).is_symlink()):
        raise NotReady("stale managed media policy in staging tree")
    if not write_roots and not acl_roots and not recording_root and not entries:
        return
    write_roots = list(dict.fromkeys(media_root(p) for p in write_roots))
    acl_roots = list(dict.fromkeys(media_root(p) for p in acl_roots))
    # The explicitly distribution-selected VDR recording destination is a
    # write consumer in its own right. Do not require the recipe to repeat it
    # in the generic write list; ACLs remain independently opt-in.
    if recording_root:
        recording_root = media_root(recording_root)
        if recording_root not in write_roots:
            write_roots.append(recording_root)
    if not set(acl_roots).issubset(write_roots):
        raise NotReady("ACL roots must be included in the native write roots")
    unit_dir = next((p for p in (Path("usr/lib/systemd/system"),
                                Path("lib/systemd/system"))
                     if (root / p / "vdr-suite-backend-agent.service").is_file()),
                    None)
    if unit_dir is None:
        raise NotReady("staged Backend Agent unit unavailable")
    unit = checked_staging_file(root, unit_dir / "vdr-suite-backend-agent.service")
    users = [line[5:] for line in unit.read_text(encoding="utf-8").splitlines()
             if line.startswith("User=")]
    if (len(users) != 1 or users[0] == "root" or
            not re.fullmatch(r"[a-z_][a-z0-9_-]*", users[0])):
        raise NotReady("staged Agent must have an explicit non-root service user")
    if entries and users != ["vdr"]:
        raise NotReady("managed media roots require the reviewed vdr Agent")
    if any(static == name or static in Path(name).parents or name in Path(static).parents
           for static in map(Path, write_roots) for name in map(Path, entries)):
        raise NotReady("managed media root overlaps static grant")
    static_file = unit_dir / "vdr-suite-backend-agent.service.d/20-media-tools.conf"
    if not write_roots and ((root / static_file).exists() or (root / static_file).is_symlink()):
        raise NotReady("stale static media policy in staging tree")
    outputs = {
        static_file:
            "[Service]\n" + "".join("ReadWritePaths=-" + p + "\n"
                                     for p in write_roots),
    } if write_roots else {}
    if entries:
        outputs[policy] = "".join(entries[name] + "=" + name + "\n" for name in sorted(entries))
    acl_file = Path("usr/lib/tmpfiles.d/vdr-suite-media-tools.conf")
    if acl_roots:
        # Native tmpfiles a+ adds only named access entries; no recursive
        # operation, no owner/group replacement or new directories.
        outputs[acl_file] = "".join(
            "a+ " + p + " - - - - u:" + users[0] + ":rwx\n" for p in acl_roots)
        # VDR may already own its .update file (root on MLD). The existing
        # worker touches this exact marker after atomic recording publication.
        # Do not touch markers in import source directories, replace the
        # inode, create a missing marker or grant recursive access.
        if recording_root in acl_roots:
            outputs[acl_file] += ("a+ " + recording_root + "/.update - - - - u:"
                                  + users[0] + ":rw-\n")
    elif (root / acl_file).exists() or (root / acl_file).is_symlink():
        raise NotReady("do not silently retain a different staged media ACL policy")
    for rel, text in outputs.items():
        current = root
        for part in rel.parts[:-1]:
            current /= part
            if current.is_symlink() or (current.exists() and not current.is_dir()):
                raise NotReady("unsafe media policy staging path")
        target = root / rel
        if target.is_symlink() or (target.exists() and
                (not target.is_file() or target.read_text(encoding="utf-8") != text)):
            raise NotReady("do not replace existing staged media policy")
    for rel, text in outputs.items():
        target = root / rel
        target.parent.mkdir(parents=True, exist_ok=True)
        if not target.exists():
            with target.open("x", encoding="utf-8") as out:
                out.write(text)
            target.chmod(0o644)


def stage(root, origin, channels, ca_certificate_path=None,
          media_write_roots=(), media_acl_roots=(), media_recording_root=None, media_managed_roots=()):
    root = checked_stage_root(root)
    origin = validated_origin(origin)
    channels = validated_channels(channels)
    if ca_certificate_path is not None and ca_certificate_path != "":
        ca_certificate_path = validated_ca_certificate(ca_certificate_path)
    else:
        ca_certificate_path = None
    config = checked_staging_file(root, AGENT_REL)
    daemon = checked_staging_file(root, DAEMON_REL)
    content = config.read_text(encoding="utf-8")
    fields = settings(content)
    if fields.get("BACKEND_ID") != "default":
        raise NotReady("local first-run expects the existing default Backend")
    if fields.get("CONTROL_PLANE_URL") not in (PLACEHOLDER, origin):
        raise NotReady("do not replace an existing configured Control Plane")
    if fields.get("CHANNELS_CONF_PATH") not in (
            "/var/lib/vdr/channels.conf", channels):
        raise NotReady("do not replace an existing selected VDR channel source")
    if (ca_certificate_path is not None and
            fields.get("CA_CERTIFICATE_PATH") not in ("", ca_certificate_path)):
        raise NotReady("do not replace an existing Agent CA trust path")
    adapters = [item.strip() for item in fields.get("ADAPTERS", "").split(",")
                if item.strip()]
    observations = [item.strip() for item in
                    fields.get("OBSERVATION_DOMAINS", "").split(",")
                    if item.strip()]
    if "channels-conf" not in adapters:
        adapters.append("channels-conf")
    if "backend-health" not in observations:
        observations.append("backend-health")
    if "channels" not in observations:
        observations.append("channels")
    updates = {
        "CONTROL_PLANE_URL": origin,
        "CHANNELS_CONF_PATH": channels,
        "ADAPTERS": ",".join(adapters),
        "OBSERVATION_DOMAINS": ",".join(observations),
    }
    if ca_certificate_path is not None:
        updates["CA_CERTIFICATE_PATH"] = ca_certificate_path
    next_config = substitute(content, updates)
    # Reuse the Agent's existing HTTPS/identity validation before staging.
    with tempfile.TemporaryDirectory() as tmp:
        candidate = Path(tmp) / "backend-agent.conf"
        candidate.write_text(next_config, encoding="utf-8")
        read_config(candidate)
    daemon_content = daemon.read_text(encoding="utf-8")
    if "VDR_SUITE_LOCAL_BACKEND_SETUP_ENABLED=" in daemon_content:
        if any(line.strip() not in (
                "VDR_SUITE_LOCAL_BACKEND_SETUP_ENABLED=true",)
                for line in daemon_content.splitlines()
                if line.strip().startswith(
                    "VDR_SUITE_LOCAL_BACKEND_SETUP_ENABLED=")):
            raise NotReady("do not override existing Suite daemon setup policy")
        next_daemon = daemon_content
    else:
        next_daemon = daemon_content.rstrip("\n") + (
            "\nVDR_SUITE_LOCAL_BACKEND_SETUP_ENABLED=true\n")
    # Inspect and validate both inputs before touching either staged file.
    for path in (config, daemon):
        info = path.stat()
        if not stat.S_ISREG(info.st_mode) or info.st_mode & 0o022:
            raise NotReady("unsafe staged package config permissions")
    stage_media_paths(root, media_write_roots, media_acl_roots, media_recording_root,
                      media_managed_roots)
    update_atomically(config, next_config)
    update_atomically(daemon, next_daemon)


def main(status_prefix="DISTRIBUTION_FIRST_RUN_STAGE", package_preflight=None,
         package_finalize=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage-root", required=True)
    parser.add_argument("--control-plane-url", default="",
                        help="optional HTTPS origin; default: local VDR-Suite daemon")
    parser.add_argument("--channels-source")
    parser.add_argument("--media-policy-only", action="store_true",
                        help="stage the native media policy without changing onboarding config")
    parser.add_argument("--ca-certificate-path", default="",
                        help="optional existing trusted CA certificate for remote HTTPS")
    parser.add_argument("--media-write-root", action="append", default=[],
                        help="native package-owned media root, repeatable")
    parser.add_argument("--media-acl-root", action="append", default=[],
                        help="optional native named Agent ACL on an exact write root")
    parser.add_argument("--media-recording-root", default="",
                        help="native VDR write root; include existing .update in selected ACL policy")
    parser.add_argument("--media-managed-root", action="append", default=[],
                        help="inventory-dependent write=/path, acl=/path, inherit=/path or children=/path")
    args = parser.parse_args()
    if not args.media_policy_only and args.channels_source is None:
        parser.error("--channels-source is required unless staging media policy only")
    if args.media_policy_only and (args.channels_source is not None or
            args.control_plane_url or args.ca_certificate_path):
        parser.error("media policy only does not accept onboarding configuration")
    try:
        if args.media_policy_only:
            stage_media_paths(args.stage_root, args.media_write_root, args.media_acl_root,
                              args.media_recording_root, args.media_managed_root)
        else:
            if package_preflight is not None:
                package_preflight(args.stage_root)
            stage(args.stage_root, args.control_plane_url, args.channels_source,
                  args.ca_certificate_path, args.media_write_root, args.media_acl_root,
                  args.media_recording_root, args.media_managed_root)
            if package_finalize is not None:
                package_finalize(args.stage_root)
    except (NotReady, OSError, UnicodeError) as exc:
        print(status_prefix + "=BLOCKED: " + str(exc), file=sys.stderr)
        return 1
    print(status_prefix + "=PASS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
