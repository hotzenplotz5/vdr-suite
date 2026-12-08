#!/usr/bin/env python3
"""Read-only, standalone MLD Media Tools package and legacy approval diagnostic.

Uses only Python's standard library. No approvals are issued, modified or
interpreted as permission to execute a handler. Outputs no backend ID,
file contents, handler hashes, import paths or secrets.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import stat
from pathlib import Path

BACKEND = re.compile(r"[A-Za-z0-9_.:-]{1,128}\Z")
DIGEST = re.compile(r"[0-9a-f]{64}\Z")
FIELDS = frozenset(("id", "origin", "package", "schemaVersion",
                    "sha256", "state", "version"))
HANDLER = "usr/libexec/vdr-suite/addons/rectools/vdr-suite-media-import"
APPROVAL_DIR = "etc/vdr-suite/addon-approvals"
CONFIG = "etc/vdr-suite/backend-agent.conf"


def _unique_pairs(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError("duplicate key")
        result[key] = value
    return result


def read_record(path, backend_id=None):
    """Report document format only, never issue authorization."""
    try:
        info = path.lstat()
        if not stat.S_ISREG(info.st_mode) or not 0 < info.st_size <= 4096:
            return "NOT_REGULAR_OR_SIZE_INVALID", None
        raw = path.read_bytes()
        if len(raw) != info.st_size:
            return "CHANGED_DURING_READ", None
        value = json.loads(raw.decode("utf-8"), object_pairs_hook=_unique_pairs)
        if not isinstance(value, dict):
            return "WRONG_FIELDS", None
        if "backendId" in value:
            if backend_id is None or value["backendId"] != backend_id:
                return "WRONG_FIELDS", None
            value.pop("backendId")
        if set(value) != FIELDS:
            return "WRONG_FIELDS", None
        if (value["id"] != "rectools" or
                value["package"] != "vdr-suite-addon-media-tools" or
                type(value["schemaVersion"]) is not int or
                value["schemaVersion"] != 1 or
                value["origin"] not in ("manual", "debian", "package") or
                value["state"] not in ("approved", "revoked") or
                value["version"] != "0.1.0" or
                not isinstance(value["sha256"], str) or
                not DIGEST.fullmatch(value["sha256"])):
            return "INVALID_VALUES", None
        if value["state"] == "revoked":
            return "REVOKED_FORMAT_OK", value["sha256"]
        return "APPROVED_FORMAT_OK", value["sha256"]
    except FileNotFoundError:
        return "MISSING", None
    except (OSError, UnicodeError):
        return "UNREADABLE", None
    except (ValueError, TypeError):
        return "INVALID_JSON", None


def backend_from_config(path):
    try:
        lines = path.read_text(encoding="utf-8").splitlines()
    except (OSError, UnicodeError):
        return None
    values = [line[len("BACKEND_ID="):].strip()
              for line in lines if line.startswith("BACKEND_ID=")]
    if len(values) != 1 or not BACKEND.fullmatch(values[0]):
        return None
    if values[0] in (".", ".."):
        return None
    return values[0]


def check_handler_digest(path, approved):
    if not approved:
        return "NOT_CHECKED"
    try:
        info = path.lstat()
        if not stat.S_ISREG(info.st_mode) or not 0 < info.st_size <= 128 * 1024 * 1024:
            return "NOT_READABLE"
        digest = hashlib.sha256()
        with path.open("rb") as stream:
            for chunk in iter(lambda: stream.read(1024 * 1024), b""):
                digest.update(chunk)
        return "MATCH" if digest.hexdigest() == approved else "MISMATCH"
    except OSError:
        return "NOT_READABLE"


def read_manifest(path):
    try:
        info = path.lstat()
        if not stat.S_ISREG(info.st_mode) or not 0 < info.st_size <= 65536:
            return "INVALID_FILE", None
        value = json.loads(path.read_text(encoding="utf-8"),
                           object_pairs_hook=_unique_pairs)
        if not isinstance(value, dict):
            return "INVALID_JSON", None
        return "PRESENT", value
    except FileNotFoundError:
        return "MISSING", None
    except (OSError, UnicodeError):
        return "UNREADABLE", None
    except ValueError:
        return "INVALID_JSON", None


def run_lock_metadata(root):
    """Describe the existing run-lock inode, not runtime availability.

    Do not open, create, acquire or replace the lock. The Agent's own
    credentials and flock result remain authoritative.
    """
    directory = root
    try:
        for component in ("etc", "vdr-suite", "addon-approvals"):
            directory = directory / component
            info = directory.lstat()
            if not stat.S_ISDIR(info.st_mode):
                return "UNSAFE_DIRECTORY_TYPE"
            if info.st_uid != 0 or info.st_mode & 0o022:
                return "UNSAFE_DIRECTORY_OWNER_OR_MODE"
    except FileNotFoundError:
        return "DIRECTORY_MISSING"
    except OSError:
        return "DIRECTORY_UNREADABLE"
    try:
        info = (directory / "rectools.import-running.lock").lstat()
    except FileNotFoundError:
        return "MISSING"
    except OSError:
        return "UNREADABLE"
    if not stat.S_ISREG(info.st_mode):
        return "INVALID_TYPE"
    if info.st_uid != 0 or info.st_mode & 0o022:
        return "INVALID_OWNER_OR_MODE"
    if info.st_nlink != 1 or info.st_size != 0:
        return "INVALID_LINK_COUNT_OR_SIZE"
    return "METADATA_OK"


def inventory_hash_status(root, record, package_sha):
    """Check all seven final payload bytes; do not infer runtime readiness."""
    if record is None:
        return "NOT_CHECKED"
    worker_dir = "usr/libexec/vdr-suite/addons/rectools/"
    share_dir = "usr/share/vdr-suite/addons/rectools/"
    expected = {share_dir + name: "metadata"
                for name in ("addon.json", "README.md", "AGENTS.md")}
    expected[worker_dir + "addon.json"] = "agent-metadata"
    expected.update({worker_dir + "vdr-suite-media-" + name: "worker"
                     for name in ("import", "check", "shrink")})
    entries = record.get("files")
    if (record.get("schema") != 1 or record.get("module") != "rectools" or
            record.get("package") != "vdr-suite-addon-media-tools" or
            not isinstance(entries, dict) or set(entries) != set(expected)):
        return "INVALID_INVENTORY"
    if (not package_sha or record.get("approved_handler_sha256") != package_sha or
            not isinstance(entries[HANDLER], dict) or
            entries[HANDLER].get("sha256") != package_sha):
        return "HANDLER_DIGEST_MISMATCH"
    for rel, role in expected.items():
        entry = entries[rel]
        if (not isinstance(entry, dict) or entry.get("role") != role or
                not isinstance(entry.get("sha256"), str) or
                not DIGEST.fullmatch(entry["sha256"])):
            return "INVALID_INVENTORY"
        result = check_handler_digest(root / rel, entry["sha256"])
        if result != "MATCH":
            return result
    return "MATCH files=7"


def report_package(root):
    handler = root / HANDLER
    shared_dir = root / "usr/share/vdr-suite/addons/rectools"
    local_status, local = read_manifest(handler.parent / "addon.json")
    shared_status, shared = read_manifest(shared_dir / "addon.json")
    print("PACKAGE_LIBEXEC_MANIFEST=" + local_status)
    print("PACKAGE_SHARE_MANIFEST=" + shared_status)
    sha = (local or {}).get("packageSha256")
    valid = isinstance(sha, str) and DIGEST.fullmatch(sha) is not None
    print("PACKAGE_SHA256=" + ("PRESENT" if valid else "MISSING_OR_INVALID"))
    print("PACKAGE_HANDLER_HASH=" +
          check_handler_digest(handler, sha if valid else None))
    companion = dict(local or {})
    companion.pop("packageSha256", None)
    print("PACKAGE_MANIFEST_PAIR=" +
          ("MATCH" if local is not None and shared is not None and companion == shared
           else "MISMATCH" if local is not None and shared is not None
           else "NOT_CHECKED"))
    inventory_status, inventory = read_manifest(shared_dir / "media-tools-install-inventory.json")
    print("PACKAGE_INVENTORY=" + inventory_status)
    print("PACKAGE_INVENTORY_HASHES=" +
          inventory_hash_status(root, inventory, sha if valid else None))
    print("IMPORT_RUN_LOCK=" + run_lock_metadata(root))
    print("IMPORT_RUN_LOCK_METADATA_ONLY=NO_WORKER_READINESS_DECISION")
    print("LEGACY_APPROVALS_OPTIONAL_FOR_MATCHING_TRUSTED_PACKAGES")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", default="/",
                        help="Read-only filesystem root; default: installed host")
    parser.add_argument("--backend-id", default=None,
                        help="Optional exact backend ID; not printed")
    args = parser.parse_args(argv)
    root = Path(args.root)
    if not root.is_absolute():
        parser.error("--root must be absolute")
    backend = args.backend_id
    if backend is None:
        backend = backend_from_config(root / CONFIG)
    elif not BACKEND.fullmatch(backend) or backend in (".", ".."):
        parser.error("invalid --backend-id")

    directory = root / APPROVAL_DIR
    local_status, local_sha = read_record(directory / "rectools.json")
    print("=== MLD MEDIA TOOLS PACKAGE AND LEGACY DIAG V3 ===")
    report_package(root)
    print("=== LEGACY APPROVAL FORMAT (NOT PACKAGE TRUST) ===")
    print("BACKEND_ID=" + ("PRESENT" if backend is not None else "UNKNOWN"))
    print("LOCAL_APPROVAL_FORMAT=" + local_status)
    print("LOCAL_APPROVAL_HANDLER_HASH=" +
          check_handler_digest(root / HANDLER, local_sha))
    if backend is None:
        print("BACKEND_APPROVAL_FORMAT=NOT_CHECKED")
        print("APPROVAL_DIGEST_PAIR=NOT_CHECKED")
    else:
        scope_status, scope_sha = read_record(
            directory / ("rectools." + backend + ".json"), backend)
        print("BACKEND_APPROVAL_FORMAT=" + scope_status)
        print("APPROVAL_DIGEST_PAIR=" +
              ("MATCH" if local_sha and scope_sha and local_sha == scope_sha
               else "MISMATCH" if local_sha and scope_sha
               else "NOT_CHECKED"))
    print("FORMAT_ONLY=NO_TRUST_OR_ACTIVATION_DECISION")
    print("=== END READ-ONLY DIAG ===")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
