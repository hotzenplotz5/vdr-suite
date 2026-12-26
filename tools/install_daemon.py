#!/usr/bin/env python3
"""Conservative, persistent daemon-only candidate builder and installer.

CHECK never writes, BUILD never installs, APPLY never builds.  A DB backup is
never implicit.  Source provenance and schema risk must be known before APPLY.
"""

from __future__ import annotations

import argparse
from collections import Counter
import fcntl
import hashlib
import json
import os
from pathlib import Path
import re
import signal
import shutil
import sqlite3
import stat
import subprocess
import sys
import tempfile
import time

SHA40 = re.compile(r"[0-9a-f]{40}\Z")
SHA256 = re.compile(r"[0-9a-f]{64}\Z")
LEGACY_SOURCE = "legacy-unversioned"
VERSION = re.compile(rb"git-([0-9a-f]{12})(?![0-9a-f])")
# Compare SQL-bearing expressions, not whole files containing schema words.
# Adjacent C++ string literals are combined before comparison so column or
# constraint changes in a multiline DDL statement are not missed.
CPP_STRINGS = re.compile(r'(?:R"(?P<delimiter>[^ ()\\\t\r\n]{0,16})\((?P<raw>.*?)\)(?P=delimiter)"|"(?:\\.|[^"\\])*"(?:\s+"(?:\\.|[^"\\])*")*)', re.DOTALL)
QUOTED = re.compile(r'"((?:\\.|[^"\\])*)"')
# Keep actual literals intact while removing comments and character literals.
# This also handles adjacent SQL strings separated by a C++ comment.
CPP_NON_CODE = re.compile(
    r'R"(?P<raw_delimiter>[^ ()\\\t\r\n]{0,16})\(.*?\)(?P=raw_delimiter)"'
    r'|"(?:\\.|[^"\\])*"'
    r'|(?P<ignored>//[^\n]*|/\*.*?\*/|\'(?:\\.|[^\'\\\n]){1,4}\')',
    re.DOTALL)
SCHEMA_SQL = re.compile(
    r"\b(?:CREATE\s+(?:UNIQUE\s+)?(?:TABLE|INDEX|TRIGGER|VIEW|VIRTUAL\s+TABLE)"
    r"|ALTER\s+TABLE|DROP\s+(?:TABLE|INDEX|TRIGGER|VIEW)"
    r"|PRAGMA\s+(?:user_version|schema_version|writable_schema)"
    r"|DELETE\s+FROM|REPLACE\s+INTO|ATTACH\s+DATABASE|DETACH\s+DATABASE)\b",
    re.IGNORECASE)
SAFE_INDEX = re.compile(
    r"CREATE\s+INDEX\s+IF\s+NOT\s+EXISTS\s+[A-Za-z_]\w*\s+ON\s+"
    r"[A-Za-z_]\w*\s*\(\s*[A-Za-z_]\w*(?:\s*,\s*[A-Za-z_]\w*)*\s*\)\s*;",
    re.IGNORECASE)
MIGRATION_CODE = re.compile(
    r"\b(?:ensure\w*Schema|schema_version|user_version|migrat\w*|"
    r"sqlite3_(?:exec|open(?:_v2)?))\b", re.IGNORECASE)
FEATURES = (
    b"device_subtitle_delivery_invalid", b"track-status", b"/tracks",
    b"/subtitles",
    # Device-owned bounded recording JPEG from backend PR #473.
    b"trickplay_request_invalid", b"trickplay_worker_busy",
    b"trickplay_source_not_ready", b"/trickplay",
)
LIVE_PATH = Path("/usr/sbin/vdr-suite-daemon")
INSTALL_LOCK = Path("/run/lock/vdr-suite-daemon-installer.lock")


class Rejected(RuntimeError):
    pass


def require(condition: bool, reason: str) -> None:
    if not condition:
        raise Rejected(reason)


def run(*args: str, cwd: Path | None = None) -> str:
    result = subprocess.run(args, cwd=cwd, text=True, capture_output=True, check=False, timeout=45)
    require(result.returncode == 0,
            f"COMMAND_FAILED:{' '.join(args[:3])}: {result.stderr.strip()[-400:]}")
    return result.stdout.strip()


def digest(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def verify_source(root: Path, expected: str) -> None:
    require(root.is_dir() and not root.is_symlink(), "SOURCE_DIRECTORY_UNSAFE")
    require(run("git", "rev-parse", "--show-toplevel", cwd=root) == str(root.resolve()),
            "SOURCE_NOT_GIT_ROOT")
    head = run("git", "rev-parse", "HEAD", cwd=root)
    if head != expected:
        # A sealed daemon may be installed after an installer-only fix.
        # Never reuse a candidate when product/build inputs changed.
        run("git", "merge-base", "--is-ancestor", expected, head, cwd=root)
        changed = run("git", "diff", "--name-only", expected, head, cwd=root)
        require(set(changed.splitlines()) <= {
            "tools/install_daemon.py", "tools/test_install_daemon.py",
            "docs/development/daemon-only-installer.md"},
            "SOURCE_CANDIDATE_CODE_CHANGED")
    require(not run("git", "status", "--porcelain", "--untracked-files=no", cwd=root),
            "SOURCE_TRACKED_DIRTY")
    installer = root / "tools" / "install_daemon.py"
    require(installer.is_file() and not installer.is_symlink(), "INSTALL_TOOL_NOT_IN_CHECKOUT")
    require(digest(Path(__file__).resolve()) == digest(installer), "INSTALL_TOOL_SOURCE_MISMATCH")
    require((root / "mk" / "runtime-api-tests.mk").is_file(), "DAEMON_TARGET_MISSING")


def embedded_source(binary: Path, root: Path) -> str:
    require(binary.is_file() and not binary.is_symlink(), "LIVE_BINARY_MISSING_OR_SYMLINK")
    require(binary.stat().st_nlink == 1, "LIVE_BINARY_HARDLINK")
    # Keep host memory bounded; do not trust a version merely from a file name.
    require(0 < binary.stat().st_size <= 256 * 1024 * 1024, "BINARY_UNEXPECTED_SIZE")
    versions = set(VERSION.findall(binary.read_bytes()))
    require(len(versions) == 1, "INSTALLED_SOURCE_ID_UNKNOWN")
    prefix = next(iter(versions)).decode("ascii")
    try:
        full = run("git", "rev-parse", "--verify", prefix + "^{commit}", cwd=root)
    except Rejected as exc:
        raise Rejected("INSTALLED_SOURCE_COMMIT_NOT_LOCAL:fetch reviewed history first") from exc
    require(full.startswith(prefix), "INSTALLED_SOURCE_AMBIGUOUS")
    return full


def git_bytes(root: Path, ref: str, path: str) -> bytes:
    result = subprocess.run(["git", "show", f"{ref}:{path}"], cwd=root,
                            capture_output=True, check=False)
    return result.stdout if result.returncode == 0 else b""


def cpp_without_comments(source: str) -> str:
    return CPP_NON_CODE.sub(
        lambda m: " " + "\n" * m.group().count("\n")
        if m.group("ignored") is not None else m.group(), source)


def literal_value(match) -> str:
    value = match.group("raw")
    return "".join(QUOTED.findall(match.group())) if value is None else value


def schema_expressions(source: str) -> Counter:
    expressions = Counter()
    for match in CPP_STRINGS.finditer(cpp_without_comments(source)):
        value = literal_value(match)
        if not SCHEMA_SQL.search(value):
            continue
        # SQLite's tokenizer checks completeness without executing SQL.
        # Do not split inside a trigger or a quoted default containing ';'.
        statements = []
        start = 0
        for separator in re.finditer(";", value):
            end = separator.end()
            if sqlite3.complete_statement(value[start:end]):
                statements.append(value[start:end])
                start = end
        if value[start:].strip():
            statements.append(value[start:])
        for statement in statements:
            statement = statement.strip()
            if statement:
                # A changed data statement in the same migration batch also
                # deserves review. Do not normalize whitespace inside values.
                expressions[statement.rstrip(";") + ";"] += 1
    return expressions


def database_risk(root: Path, previous: str, target: str) -> tuple[str, list[str]]:
    """Source-to-source review of actual schema changes, including siblings.

    Normal source edits and additive plain non-unique cache indexes need no
    backup. Explicit migration files and changed schema SQL still need review.
    This is a conservative static comparison, not a SQL execution engine.
    """
    changed = subprocess.run(
        ["git", "diff", "--no-renames", "--name-only", "-z", previous, target],
        cwd=root, capture_output=True, check=False)
    require(changed.returncode == 0, "SOURCE_DIFF_FAILED")
    flagged = []
    for pathbytes in changed.stdout.split(b"\0"):
        if not pathbytes:
            continue
        path = pathbytes.decode("utf-8")
        pl = path.lower()
        # Test fixtures and separate VDR plugins are not installed by apply.
        if "/tests/" in pl or pl.startswith("vdr-plugin-"):
            continue
        if "/migrations/" in pl or "/schema/" in pl or pl.endswith(".sql"):
            flagged.append(path)
            continue
        if not pl.endswith((".cpp", ".h", ".hpp", ".cc", ".cxx")):
            continue
        old = git_bytes(root, previous, path).decode("utf-8", errors="replace")
        new = git_bytes(root, target, path).decode("utf-8", errors="replace")
        before, after = schema_expressions(old), schema_expressions(new)
        if before - after or any(not SAFE_INDEX.fullmatch(sql)
                                for sql in after - before):
            flagged.append(path)
            continue
        # Also notice changed migration dispatch / dynamic SQL construction,
        # without treating an unchanged schema declaration elsewhere as risk.
        def code_lines(source):
            # DDL content was compared above; remove whole literal runs so
            # adding a safe index on an extra source line is not mistaken
            # for a changed ensureSchema call.
            source = CPP_STRINGS.sub(
                lambda m: '""' if SCHEMA_SQL.search(literal_value(m))
                else m.group(), cpp_without_comments(source))
            return [line.strip() for line in source.splitlines() if line.strip()]
        old_lines, new_lines = code_lines(old), code_lines(new)
        # Compare actual migration-related lines, not unrelated code in
        # SQL-bearing files. The full SQL expressions were checked above.
        if (Counter(line for line in old_lines if MIGRATION_CODE.search(line)) !=
                Counter(line for line in new_lines if MIGRATION_CODE.search(line))):
            flagged.append(path)
    return ("REVIEW_REQUIRED" if flagged else "NOT_REQUIRED", flagged)


def candidate(root: Path, sha: str) -> tuple[Path, Path, Path]:
    d = root / ".build" / "daemon-installer" / sha
    return d, d / "vdr-suite-daemon", d / "candidate.json"


def verify_binary(path: Path, sha: str) -> None:
    require(path.is_file() and not path.is_symlink(), "BUILD_BINARY_MISSING")
    require(os.access(path, os.X_OK), "BUILD_BINARY_NOT_EXECUTABLE")
    require(0 < path.stat().st_size <= 256 * 1024 * 1024, "BUILD_BINARY_UNEXPECTED_SIZE")
    data = path.read_bytes()
    require(data.startswith(b"\x7fELF"), "BUILD_BINARY_NOT_ELF")
    require(all(feature in data for feature in FEATURES), "BUILD_DEVICE_FEATURE_MISSING")
    require(b"git-" + sha[:12].encode("ascii") in data, "BUILD_PROVENANCE_MISMATCH")


def verified_candidate(root: Path, sha: str) -> Path:
    d, binary, seal = candidate(root, sha)
    require(not any(p.is_symlink() for p in (d, d.parent, d.parent.parent)),
            "CANDIDATE_PATH_SYMLINK")
    require(seal.is_file() and not seal.is_symlink(), "NO_SEALED_BUILD_RUN_BUILD_FIRST")
    record = json.loads(seal.read_text())
    require(record == {"schema": 1, "source": sha, "binary_sha256": digest(binary)},
            "BUILD_SEAL_MISMATCH")
    verify_binary(binary, sha)
    return binary


def build(root: Path, sha: str) -> None:
    directory, binary, seal = candidate(root, sha)
    require(not any(p.is_symlink() for p in (directory, directory.parent, directory.parent.parent)),
            "CANDIDATE_PATH_SYMLINK")
    if seal.exists():
        verified_candidate(root, sha)
        print(f"BUILD=REUSED CANDIDATE={binary}", flush=True)
        return
    if binary.exists():
        # Interrupted *after* a successful link but before sealing: certify
        # the retained artifact instead of spending another 20 minutes.
        verify_binary(binary, sha)
        payload = {"schema": 1, "source": sha, "binary_sha256": digest(binary)}
        seal.write_text(json.dumps(payload, sort_keys=True) + "\n")
        print(f"BUILD=RECOVERED_NO_COMPILE CANDIDATE={binary}", flush=True)
        return
    directory.mkdir(parents=True, exist_ok=True, mode=0o700)
    require(not directory.is_symlink(), "UNSAFE_CANDIDATE_DIRECTORY")
    # The candidate output is source-pinned, but compatible objects must
    # survive source changes. Keep the existing checkout cache by default
    # and honor an explicitly selected compatible cache.
    object_cache = os.environ.get("OBJECT_CACHE_DIR") or str(root / ".build" / "obj")
    log = directory / "build.log"
    print(f"BUILD=START LOG={log}", flush=True)
    print(f"BUILD_OBJECT_CACHE={object_cache}", flush=True)
    with log.open("ab") as stream:
        completed = subprocess.run(
            ["make", "-C", str(root), "daemon", f"BUILD_DIR={directory}",
             f"OBJECT_CACHE_DIR={object_cache}",
             f"VDR_SUITE_SERVER_VERSION=git-{sha[:12]}"],
            stdout=stream, stderr=subprocess.STDOUT, check=False)
    require(completed.returncode == 0, f"BUILD_FAILED:see {log}")
    verify_binary(binary, sha)
    payload = {"schema": 1, "source": sha, "binary_sha256": digest(binary)}
    temporary = seal.with_suffix(".tmp")
    temporary.write_text(json.dumps(payload, sort_keys=True) + "\n")
    temporary.replace(seal)
    print(f"BUILD=PASS CANDIDATE={binary}", flush=True)


def service_bin_identity(service: str, live: Path) -> None:
    require(service == "vdr-suite-daemon.service", "SERVICE_NAME_UNEXPECTED")
    entry = run("systemctl", "show", "--property=ExecStart", "--value", service)
    require(re.search(r"(?:^|[ ;])path=/usr/sbin/vdr-suite-daemon(?:[ ;]|$)",
                      entry) is not None, "SERVICE_EXECSTART_UNEXPECTED")
    require(run("systemctl", "is-active", service) == "active", "SERVICE_NOT_ACTIVE")
    pid = run("systemctl", "show", "-p", "MainPID", "--value", service)
    require(pid.isdigit() and int(pid) > 0, "SERVICE_NO_PID")
    process_executable = Path("/proc") / pid / "exe"
    require(digest(process_executable) == digest(live), "RUNNING_BINARY_DIFFERS_FROM_DISK")


def atomic_replace(source: Path, target: Path, owner: os.stat_result) -> None:
    fd, temp = tempfile.mkstemp(prefix=".vdr-suite-daemon.", dir=target.parent)
    try:
        with os.fdopen(fd, "wb") as out, source.open("rb") as inp:
            shutil.copyfileobj(inp, out, length=1024 * 1024)
            out.flush()
            os.fsync(out.fileno())
        os.chown(temp, owner.st_uid, owner.st_gid)
        os.chmod(temp, stat.S_IMODE(owner.st_mode))
        os.replace(temp, target)
    finally:
        if os.path.exists(temp):
            os.unlink(temp)


def backup_database_offline(database: Path, destination: Path) -> None:
    require(database.is_file() and not database.is_symlink(), "DATABASE_PATH_UNSAFE")
    last_progress = last_report = time.monotonic()
    best_remaining = None
    def bounded_progress(_status: int, remaining: int, total: int) -> None:
        nonlocal last_progress, last_report, best_remaining
        now = time.monotonic()
        # A large offline copy may take minutes. Limit stalls, not total
        # runtime; a busy retry or a restarted copy is not forward progress.
        if total > 0 and (best_remaining is None or remaining < best_remaining):
            best_remaining = remaining
            last_progress = now
        elif now - last_progress > 120:
            raise Rejected("DATABASE_BACKUP_TIMEOUT")
        if (total > 0 and remaining == 0) or now - last_report >= 15:
            print(f"DATABASE_BACKUP_PROGRESS={total - remaining}/{total} pages", flush=True)
            last_report = now
    try:
        source = sqlite3.connect(f"file:{database}?mode=ro", uri=True, timeout=5)
        try:
            dest = sqlite3.connect(destination, timeout=5)
            try:
                source.backup(dest, pages=256, progress=bounded_progress)
                print("DATABASE_BACKUP_VERIFY=START", flush=True)
                require(dest.execute("PRAGMA quick_check").fetchone()[0] == "ok", "BACKUP_INVALID")
            finally:
                dest.close()
        finally:
            source.close()
    except BaseException:
        if destination.exists():
            destination.unlink()
        raise
    print(f"DATABASE_BACKUP=PASS PATH={destination}", flush=True)


def apply(root: Path, sha: str, args: argparse.Namespace,
          prior: str, risk: str) -> None:
    require(os.geteuid() == 0, "ROOT_REQUIRED_FOR_APPLY")
    require(args.confirm_apply, "EXPLICIT_APPLY_CONFIRMATION_REQUIRED")
    built = verified_candidate(root, sha)  # crucial: APPLY never invokes make
    require(args.live.is_file() and not args.live.is_symlink(), "UNSAFE_LIVE_BINARY")
    require(args.live.stat().st_nlink == 1, "LIVE_BINARY_HARDLINK")
    require(args.live.resolve() == LIVE_PATH,
            "LIVE_BINARY_PATH_UNEXPECTED")
    require(not args.live.parent.is_symlink(), "LIVE_PARENT_SYMLINK")
    require(args.service == "vdr-suite-daemon.service",
            "SERVICE_NAME_UNEXPECTED")
    if risk == "REVIEW_REQUIRED":
        require(args.db_review in ("backup", "no-backup"), "DB_REVIEW_DECISION_REQUIRED")
        require(args.db_review_reason and len(args.db_review_reason.strip()) >= 20,
                "DB_REVIEW_RATIONALE_REQUIRED")
        if args.db_review == "backup":
            require(args.database is not None, "EXPLICIT_DATABASE_PATH_REQUIRED")
    else:
        require(args.db_review is None, "DB_BACKUP_NOT_NEEDED_REVIEW_FLAG_REFUSED")
    # A legacy source remains unknown. Only an explicitly reviewed decision
    # (including a maintainer-authorized no-backup exception) may proceed;
    # the exact old binary hash and rollback receipt remain mandatory.
    service_bin_identity(args.service, args.live)
    if prior == LEGACY_SOURCE:
        require(args.legacy_live_sha256 and
                digest(args.live) == args.legacy_live_sha256 and
                not VERSION.findall(args.live.read_bytes()),
                "LEGACY_LIVE_IDENTITY_CHANGED")
    else:
        require(embedded_source(args.live, root) == prior, "LIVE_SOURCE_CHANGED")
    require(digest(args.live) != digest(built), "CANDIDATE_ALREADY_INSTALLED")
    directory, _, _ = candidate(root, sha)
    backup_binary = directory / "previous-daemon"
    backup_receipt = directory / "previous-daemon.json"
    receipt = {"schema": 1, "previous_source": prior, "target_source": sha,
               "previous_sha256": digest(args.live),
               "candidate_sha256": digest(built),
               "db_risk": risk,
               "db_review": args.db_review or "not-required"}
    # Serialize receipt preparation and deployment together. A failed
    # attempt must not require manual file moves before a retry.
    with INSTALL_LOCK.open("a+b") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        service_bin_identity(args.service, args.live)
        require(digest(args.live) == receipt["previous_sha256"],
                "LIVE_BINARY_CHANGED_DURING_PREFLIGHT")
        require(not backup_binary.is_symlink() and
                not backup_receipt.is_symlink(), "ROLLBACK_FILE_SYMLINK")
        if backup_binary.exists():
            require(backup_binary.stat().st_nlink == 1, "ROLLBACK_BINARY_HARDLINK")
            require(digest(backup_binary) == digest(args.live),
                    "ROLLBACK_BINARY_COLLISION")
            require(backup_receipt.is_file(), "ROLLBACK_RECEIPT_MISSING")
            recorded = json.loads(backup_receipt.read_text())
            require(recorded == {**receipt, "db_risk": recorded.get("db_risk"),
                                 "db_review": recorded.get("db_review")},
                    "ROLLBACK_RECEIPT_MISMATCH")
            require(recorded.get("db_risk") in ("NOT_REQUIRED", "REVIEW_REQUIRED") and
                    recorded.get("db_review") in ("not-required", "backup", "no-backup"),
                    "ROLLBACK_RECEIPT_MISMATCH")
            previous_database = directory / "database-before.sqlite"
            if recorded != receipt or previous_database.exists() or previous_database.is_symlink():
                # The exact old binary is running again. Retain the old
                # receipt and any completed database backup, then publish
                # the current reviewed decision atomically. A fresh explicit
                # backup must reflect the current state, not the last attempt.
                archive = Path(tempfile.mkdtemp(prefix="previous-attempt.", dir=directory))
                shutil.copy2(backup_binary, archive / backup_binary.name)
                shutil.copy2(backup_receipt, archive / backup_receipt.name)
                if previous_database.exists() or previous_database.is_symlink():
                    require(previous_database.is_file() and not previous_database.is_symlink(),
                            "DATABASE_BACKUP_COLLISION")
                    shutil.move(previous_database, archive / previous_database.name)
                temporary = archive / "new-receipt.json"
                temporary.write_text(json.dumps(receipt, sort_keys=True) + "\n")
                os.replace(temporary, backup_receipt)
                print("ROLLBACK_RETRY=PASS", flush=True)
        else:
            require(not backup_receipt.exists(), "ROLLBACK_RECEIPT_COLLISION")
            shutil.copy2(args.live, backup_binary)
            require(digest(backup_binary) == digest(args.live),
                    "ROLLBACK_BINARY_FAILED")
            backup_receipt.write_text(json.dumps(receipt, sort_keys=True) + "\n")
            require(json.loads(backup_receipt.read_text()) == receipt,
                    "ROLLBACK_RECEIPT_WRITE_FAILED")
        require(digest(args.live) == digest(backup_binary),
                "LIVE_BINARY_CHANGED_DURING_PREFLIGHT")
        before = args.live.stat()
        changed = False
        try:
            print("DAEMON_STOP=START", flush=True)
            changed = True  # even SIGINT during stop must trigger recovery
            run("systemctl", "stop", args.service)
            if args.db_review == "backup":
                db_backup = directory / "database-before.sqlite"
                require(not db_backup.exists(), "DATABASE_BACKUP_COLLISION")
                backup_database_offline(args.database, db_backup)
            else:
                print("DATABASE_BACKUP=SKIPPED_EXPLICIT_REVIEW" if risk == "REVIEW_REQUIRED"
                      else "DATABASE_BACKUP=NOT_REQUIRED", flush=True)
                if risk == "REVIEW_REQUIRED":
                    print("DB_REVIEW_REASON=" + args.db_review_reason, flush=True)
            atomic_replace(built, args.live, before)
            require(digest(args.live) == digest(built), "DAEMON_INSTALL_MISMATCH")
            run("systemctl", "start", args.service)
            time.sleep(3)
            service_bin_identity(args.service, args.live)
            require(digest(args.live) == digest(built), "DAEMON_POSTSTART_MISMATCH")
            print(f"DAEMON_INSTALL=PASS SOURCE_SHA={sha} RUNNING_SHA256={digest(args.live)}", flush=True)
        except BaseException:
            if changed:
                print("DAEMON_ROLLBACK=START", flush=True)
                try:
                    run("systemctl", "stop", args.service)
                    # A failed backup precedes replacement. Do not replace
                    # the original inode unnecessarily during recovery.
                    if not args.live.is_file() or digest(args.live) != receipt["previous_sha256"]:
                        atomic_replace(backup_binary, args.live, before)
                    run("systemctl", "start", args.service)
                    time.sleep(3)
                    service_bin_identity(args.service, args.live)
                    require(digest(args.live) == receipt["previous_sha256"],
                            "DAEMON_ROLLBACK_MISMATCH")
                    print("DAEMON_ROLLBACK=PASS", flush=True)
                except Exception as exc:
                    print(f"DAEMON_ROLLBACK=FAILED:{exc}", flush=True)
            raise


def rollback(root: Path, sha: str, args: argparse.Namespace,
             prior: str, risk: str) -> None:
    """Explicit binary-only rollback; never silently roll back SQLite state."""
    require(os.geteuid() == 0, "ROOT_REQUIRED_FOR_ROLLBACK")
    require(args.confirm_rollback, "EXPLICIT_ROLLBACK_CONFIRMATION_REQUIRED")
    # Risk printed by main() compares currently installed -> target and
    # is always NOT_REQUIRED during rollback. Re-evaluate the actual
    # *original* source -> target after reading the sealed receipt below.
    require(risk in ("REVIEW_REQUIRED", "NOT_REQUIRED"),
            "ROLLBACK_RISK_UNKNOWN")
    require(args.live.resolve() == LIVE_PATH and not args.live.is_symlink() and
            args.live.is_file() and args.live.stat().st_nlink == 1,
            "ROLLBACK_LIVE_PATH_UNSAFE")
    require(args.service == "vdr-suite-daemon.service",
            "SERVICE_NAME_UNEXPECTED")
    require(prior == sha, "ROLLBACK_TARGET_NOT_RUNNING")
    built = verified_candidate(root, sha)
    require(digest(args.live) == digest(built),
            "ROLLBACK_LIVE_BINARY_NOT_CANDIDATE")
    directory, _, _ = candidate(root, sha)
    old = directory / "previous-daemon"
    receipt = directory / "previous-daemon.json"
    require(old.is_file() and not old.is_symlink() and old.stat().st_nlink == 1
            and receipt.is_file() and not receipt.is_symlink(),
            "ROLLBACK_BACKUP_NOT_VERIFIED")
    record = json.loads(receipt.read_text())
    old_source = record.get("previous_source")
    if old_source == LEGACY_SOURCE:
        require(not VERSION.findall(old.read_bytes()),
                "ROLLBACK_LEGACY_BINARY_MISMATCH")
        require(record.get("db_risk") == "REVIEW_REQUIRED" and
                record.get("db_review") in ("backup", "no-backup"),
                "ROLLBACK_LEGACY_RECEIPT_INVALID")
    else:
        require(old_source == embedded_source(old, root),
                "ROLLBACK_SOURCE_MISMATCH")
    require(record == {"schema": 1,
                       "previous_source": old_source,
                       "target_source": sha,
                       "previous_sha256": digest(old),
                       "candidate_sha256": digest(built),
                       "db_risk": record.get("db_risk"),
                       "db_review": record.get("db_review")},
            "ROLLBACK_RECEIPT_MISMATCH")
    if old_source == LEGACY_SOURCE:
        original_risk, original_paths = "REVIEW_REQUIRED", []
    else:
        original_risk, original_paths = database_risk(root, old_source, sha)
    # Older installers recorded REVIEW_REQUIRED for unchanged SQL elsewhere
    # in a changed file. A newly proven non-destructive comparison may
    # accept that historic receipt without demanding another DB decision.
    require(record["db_risk"] == original_risk or
            (original_risk == "NOT_REQUIRED" and
             record["db_risk"] == "REVIEW_REQUIRED" and
             record["db_review"] == "no-backup"),
            "ROLLBACK_DB_RISK_MISMATCH")
    if original_risk == "REVIEW_REQUIRED":
        require(record["db_review"] in (("backup", "no-backup") if old_source == LEGACY_SOURCE else ("no-backup",)) and
                args.db_review == "no-backup" and
                args.db_review_reason and
                len(args.db_review_reason.strip()) >= 20,
                "ROLLBACK_DB_REVIEW_REQUIRED")
        print("ROLLBACK_DB_REVIEW_PATHS=" + ",".join(original_paths),
              flush=True)
    else:
        require(record["db_review"] in ("not-required", "no-backup") and
                args.db_review is None, "ROLLBACK_DB_REVIEW_UNEXPECTED")
    with INSTALL_LOCK.open("a+b") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        service_bin_identity(args.service, args.live)
        require(digest(args.live) == record["candidate_sha256"],
                "ROLLBACK_LIVE_CHANGED")
        before = args.live.stat()
        changed = False
        try:
            changed = True
            run("systemctl", "stop", args.service)
            atomic_replace(old, args.live, before)
            run("systemctl", "start", args.service)
            service_bin_identity(args.service, args.live)
            require(digest(args.live) == record["previous_sha256"],
                    "ROLLBACK_RUNNING_BINARY_MISMATCH")
            print("DAEMON_MANUAL_ROLLBACK=PASS", flush=True)
        except BaseException:
            if changed:
                print("DAEMON_MANUAL_ROLLBACK_RECOVERY=START", flush=True)
                try:
                    run("systemctl", "stop", args.service)
                    atomic_replace(built, args.live, before)
                    run("systemctl", "start", args.service)
                    service_bin_identity(args.service, args.live)
                    require(digest(args.live) == record["candidate_sha256"],
                            "ROLLBACK_RECOVERY_BINARY_MISMATCH")
                    print("DAEMON_MANUAL_ROLLBACK_RECOVERY=PASS", flush=True)
                except BaseException as exc:
                    print(f"DAEMON_MANUAL_ROLLBACK_RECOVERY=FAILED:{exc}",
                          file=sys.stderr, flush=True)
            raise


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("check", "build", "apply", "rollback"))
    parser.add_argument("--source", type=Path, default=Path(__file__).resolve().parent.parent)
    parser.add_argument("--sha", required=True)
    parser.add_argument("--live", type=Path, default=Path("/usr/sbin/vdr-suite-daemon"))
    parser.add_argument("--service", default="vdr-suite-daemon.service")
    parser.add_argument("--confirm-apply", action="store_true")
    parser.add_argument("--confirm-rollback", action="store_true")
    parser.add_argument("--db-review", choices=("backup", "no-backup"))
    parser.add_argument("--legacy-live-sha256",
                        help="SHA-256 pin for unversioned previous daemon; requires explicit database review")
    parser.add_argument("--db-review-reason")
    parser.add_argument("--database", type=Path)
    args = parser.parse_args(argv)
    if args.action in ("apply", "rollback"):
        # SIGTERM must not bypass the same guarded recovery as Ctrl+C.
        def interrupted(_number: int, _frame: object) -> None:
            raise KeyboardInterrupt("INSTALL_INTERRUPTED")
        signal.signal(signal.SIGTERM, interrupted)
    try:
        require(SHA40.fullmatch(args.sha) is not None, "SOURCE_SHA_MUST_BE_FULL_40_HEX")
        root = args.source.resolve()
        verify_source(root, args.sha)
        # Build is independent of the currently installed daemon. Failed checks
        # must never destroy a built candidate or trigger another compilation.
        if args.action == "build":
            build(root, args.sha)
            return 0
        require(args.live.is_file(), "LIVE_BINARY_MISSING")
        if args.legacy_live_sha256 is not None:
            require(args.action != "rollback", "LEGACY_FLAG_NOT_FOR_ROLLBACK")
            require(SHA256.fullmatch(args.legacy_live_sha256) is not None,
                    "LEGACY_HASH_INVALID")
            require(digest(args.live) == args.legacy_live_sha256,
                    "LEGACY_LIVE_HASH_MISMATCH")
            require(not VERSION.findall(args.live.read_bytes()),
                    "LEGACY_FLAG_REFUSES_VERSIONED_BINARY")
            current = LEGACY_SOURCE
            risk, flagged = "REVIEW_REQUIRED", []
        else:
            current = embedded_source(args.live, root)
            risk, flagged = database_risk(root, current, args.sha)
        print(f"INSTALLED_SOURCE_SHA={current}", flush=True)
        print(f"TARGET_SOURCE_SHA={args.sha}", flush=True)
        print(f"DB_RISK_SCOPE={'current-to-target' if args.action != 'rollback' else 'target-to-target; original risk rechecked from receipt'}", flush=True)
        print(f"DB_BACKUP_DECISION={risk}", flush=True)
        if current == LEGACY_SOURCE:
            print("LEGACY_SOURCE_ID=UNKNOWN; DATABASE_BACKUP_DECISION_REQUIRED=YES", flush=True)
            print("LEGACY_SOURCE_SHA256=" + args.legacy_live_sha256, flush=True)
        for entry in flagged:
            print(f"DB_REVIEW_PATH={entry}", flush=True)
        directory, binary, seal = candidate(root, args.sha)
        if seal.is_file():
            verified_candidate(root, args.sha)
            print(f"BUILD=REUSABLE PATH={binary}", flush=True)
        else:
            print(f"BUILD=NOT_SEALED PATH={binary}", flush=True)
        if args.action == "apply":
            apply(root, args.sha, args, current, risk)
        elif args.action == "rollback":
            rollback(root, args.sha, args, current, risk)
        else:
            print("CHECK=PASS_NO_CHANGES", flush=True)
        return 0
    except (Rejected, OSError, sqlite3.Error, subprocess.SubprocessError, ValueError, KeyboardInterrupt) as exc:
        print(f"RESULT=FAIL REASON={exc}", file=sys.stderr, flush=True)
        return 1


if __name__ == "__main__":
    sys.exit(main())
