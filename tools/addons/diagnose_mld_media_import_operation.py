#!/usr/bin/env python3
"""Read-only, exact-operation MLD Media Import evidence (no recovery or replay)."""
import argparse
import datetime
import hashlib
import os
from pathlib import Path
import re
import sqlite3
import stat
import subprocess
import time

IMPORT = "addon.media.import"
NOTICE = IMPORT + ".readback"
PREFIX = "agent.media.import:"
STATES = "accepted rejected conflict queued dispatching executed_unverified succeeded failed_before_dispatch failed_verified outcome_unknown cancelled".split()
IDENT = re.compile(r"[A-Za-z0-9_.:-]{1,128}")
RECORDING = re.compile(r"media-import-path-sha256-v1:[0-9a-f]{64}")
SOURCE = re.compile(r"media-import-source-sha256-v1:[0-9a-f]{64}")


class Unavailable(Exception):
    pass


def database_path():
    # Operations, commands and recording cache use the main Core database,
    # not an independently configured security database.
    try:
        p = subprocess.run(["systemctl", "show", "vdr-suite-daemon.service",
                            "-p", "MainPID", "--value"], capture_output=True,
                           text=True, timeout=5, check=True)
        pid = p.stdout.strip()
        if not pid.isdecimal() or int(pid) <= 1:
            raise Unavailable("DAEMON_PID_NOT_ESTABLISHED")
        with open("/proc/" + pid + "/environ", "rb") as f:
            data = f.read(1048577)
        if len(data) > 1048576:
            raise Unavailable("DAEMON_ENVIRONMENT_TOO_LARGE")
        key = b"VDR_SUITE_DATABASE_PATH="
        vals = [os.fsdecode(x[len(key):]) for x in data.split(b"\0")
                if x.startswith(key)]
        if len(vals) != 1 or not vals[0]:
            raise Unavailable("MAIN_DATABASE_PATH_NOT_ESTABLISHED")
        return vals[0]
    except PermissionError:
        raise Unavailable("DAEMON_ENVIRONMENT_ACCESS_DENIED") from None
    except (OSError, ValueError, subprocess.SubprocessError):
        raise Unavailable("DAEMON_DISCOVERY_UNAVAILABLE") from None


def open_ro(path):
    if not os.path.isabs(path):
        raise Unavailable("DATABASE_PATH_NOT_ABSOLUTE")
    try:
        p = Path(path)
        if not stat.S_ISREG(p.lstat().st_mode):
            raise Unavailable("DATABASE_NOT_REGULAR_FILE")
        db = sqlite3.connect(p.as_uri() + "?mode=ro", uri=True, timeout=1)
        try:
            db.execute("PRAGMA query_only=ON")
        except sqlite3.Error:
            db.close()
            raise
        return db
    except FileNotFoundError:
        raise Unavailable("DATABASE_NOT_FOUND") from None
    except PermissionError:
        raise Unavailable("DATABASE_ACCESS_DENIED") from None
    except (OSError, sqlite3.Error, ValueError):
        raise Unavailable("DATABASE_READ_UNAVAILABLE") from None


def label(value, allowed):
    return value if value in allowed else "OTHER"


def proof_kind(evidence):
    if not evidence:
        return "MISSING", None
    parts = evidence.split("|")
    if len(parts) == 1 and RECORDING.fullmatch(parts[0]):
        return "RECORDING_ONLY", parts[0]
    if len(parts) == 2 and RECORDING.fullmatch(parts[0]) and SOURCE.fullmatch(parts[1]):
        return "RECORDING_AND_SOURCE", parts[0]
    return "OTHER_OR_INVALID", None


def literal_proof(path):
    # Compare complete absolute .rec identities only. No path is printed,
    # constructed from a title, or accessed on the host filesystem.
    if not isinstance(path, str) or not path.startswith("/") or "\0" in path:
        return None
    if len(path.encode("utf-8")) > 4096 or not path.endswith(".rec"):
        return None
    if any(x in ("", ".", "..") for x in path.split("/")[1:]):
        return None
    return "media-import-path-sha256-v1:" + hashlib.sha256(path.encode("utf-8")).hexdigest()


def utc(value):
    try:
        if isinstance(value, int) and value > 0:
            return datetime.datetime.fromtimestamp(value, datetime.timezone.utc)
        if isinstance(value, str):
            return datetime.datetime.strptime(value, "%Y-%m-%d %H:%M:%S").replace(tzinfo=datetime.timezone.utc)
    except (ValueError, OverflowError, OSError):
        pass
    return None


def stamp(value):
    parsed = utc(value)
    return parsed.isoformat() if parsed else "UNKNOWN"


def inspect(db, operation):
    if not IDENT.fullmatch(operation):
        raise Unavailable("INVALID_OPERATION_ID")
    # One bounded consistent SQLite read snapshot. No retries, no changes
    # to the operation, source, cache, result or notification.
    deadline = time.monotonic() + 5
    db.set_progress_handler(lambda: int(time.monotonic() > deadline), 1000)
    out = {"DATABASE_ACCESS": "READ_ONLY"}
    try:
        db.execute("BEGIN")
        op = db.execute("""SELECT backend_id, backend_generation, state,
            result_reference, updated_at, verification_policy
            FROM mutation_operations WHERE operation_id=?
            AND action_family='media.import' AND resource_type='MediaImportSource'""",
                        (operation,)).fetchone()
        if op is None:
            out["OPERATION"] = "NOT_FOUND_IN_SELECTED_DATABASE"
            return out
        backend, generation, state, reference, updated, policy = op
        out.update(OPERATION="FOUND", CORE_STATE=label(state, STATES),
                   CORE_UPDATED_UTC=stamp(updated),
                   RECONCILIATION_POLICY="MATCH" if policy == "reconciliation_required" else "OTHER")
        rows = db.execute("""SELECT c.command_id,c.backend_generation,c.state,
            c.assigned_at,r.received_at,x.dispatch_state,x.verification_state,
            x.result_category,x.error_category,x.retry_classification,
            x.result_evidence,x.completed_at,
            CASE WHEN p.payload_type='addon.media.import'
                 AND p.payload_version=c.payload_version AND p.payload=c.payload
                 THEN 1 ELSE 0 END
            FROM backend_agent_commands c
            LEFT JOIN backend_agent_command_receipts r ON r.command_id=c.command_id
            LEFT JOIN backend_agent_command_results x ON x.command_id=c.command_id
            LEFT JOIN mutation_operation_payloads p ON p.operation_id=c.operation_id
            WHERE c.operation_id=? AND c.backend_id=? AND c.command_type=?
            LIMIT 3""", (operation, backend, IMPORT)).fetchall()
        out["ORIGINAL_COMMAND"] = "MISSING" if not rows else "UNIQUE" if len(rows) == 1 else "MULTIPLE"
        if len(rows) != 1:
            return out
        cid, gen, command_state, assigned, received, dispatch, verification, category, error, retry, evidence, completed, payload = rows[0]
        out.update(COMMAND_STATE=label(command_state, ("assigned","received","completed","expired","waiting_reconciliation")),
                   COMMAND_GENERATION_MATCH="YES" if gen == generation else "NO",
                   CORE_RESULT_REFERENCE="MATCH" if reference == PREFIX + cid else "MISSING" if not reference else "OTHER",
                   PAYLOAD_MATCH="YES" if payload else "NO",
                   COMMAND_ASSIGNED_UTC=stamp(assigned),
                   RECEIPT="PRESENT" if received is not None else "MISSING",
                   RESULT="PRESENT" if completed is not None else "MISSING")
        proof = None
        if completed is not None:
            kind, proof = proof_kind(evidence)
            out.update(RESULT_COMPLETED_UTC=stamp(completed),
                       DISPATCH=label(dispatch, ("not_started","starting","accepted_by_executor","effect_reported")),
                       VERIFICATION=label(verification, ("verified","outcome_unknown")),
                       RESULT_CATEGORY=label(category, ("succeeded","rejected","outcome_unknown")),
                       ERROR_CATEGORY=label(error, ("none","expired","fenced","unsupported","executor_unknown")),
                       RETRY_CLASS=label(retry, ("none","reconcile_only")),
                       RECORDING_EVIDENCE=kind)
        cache = db.execute("""SELECT state,started_at,finished_at,last_error
            FROM vdr_recording_cache_status WHERE backend_id=?""", (backend,)).fetchone()
        if cache is None:
            out["CACHE_STATE"] = "MISSING"
        else:
            cstate, started, finished, last_error = cache
            a, b, c = utc(started), utc(finished), utc(completed)
            out.update(CACHE_STATE=label(cstate, ("empty","refreshing","ready","error","failed","stale")),
                       CACHE_STARTED_UTC=stamp(started), CACHE_FINISHED_UTC=stamp(finished),
                       CACHE_ERROR="PRESENT" if last_error else "NONE")
            out["CACHE_AFTER_RESULT"] = (
                "UNKNOWN" if not all((a,b,c)) else
                "YES" if cstate == "ready" and not last_error and c < a <= b <= datetime.datetime.now(datetime.timezone.utc)
                else "NO")
        if proof:
            matches = 0
            for path, native in db.execute("""SELECT path,backend_native_id
                FROM vdr_recording_cache WHERE backend_id=? AND recording_id<>''
                AND backend_native_id<>'' AND title<>''""", (backend,)):
                if time.monotonic() > deadline:
                    raise Unavailable("QUERY_BUDGET_EXCEEDED")
                if literal_proof(path) == proof or literal_proof(native) == proof:
                    matches += 1
            out["LITERAL_RECORDING_MATCHES"] = matches
            out["CANONICAL_FILESYSTEM_MATCH"] = "NOT_CHECKED"
        notices = db.execute("""SELECT c.backend_generation,c.state,
            r.received_at,x.completed_at
            FROM backend_agent_commands c
            LEFT JOIN backend_agent_command_receipts r ON r.command_id=c.command_id
            LEFT JOIN backend_agent_command_results x ON x.command_id=c.command_id
            WHERE c.operation_id=? AND c.backend_id=? AND c.command_type=?
            LIMIT 3""", (operation, backend, NOTICE)).fetchall()
        out["READBACK_NOTICE"] = "MISSING" if not notices else "UNIQUE" if len(notices)==1 else "MULTIPLE"
        if len(notices)==1:
            ng, ns, nr, nx = notices[0]
            out.update(NOTICE_GENERATION_MATCH="YES" if ng == generation else "NO",
                       NOTICE_STATE=label(ns, ("assigned","received","completed","expired","waiting_reconciliation")),
                       NOTICE_RECEIPT="PRESENT" if nr is not None else "MISSING",
                       NOTICE_RESULT="PRESENT" if nx is not None else "MISSING")
        return out
    except (sqlite3.Error, UnicodeError, TypeError, ValueError):
        raise Unavailable("SCHEMA_OR_READ_QUERY_UNAVAILABLE") from None
    finally:
        db.set_progress_handler(None, 0)
        if db.in_transaction:
            db.rollback()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--operation", required=True, help="exact Operation ID from technical details")
    parser.add_argument("--database", help="explicit absolute main Core database path, if known")
    args = parser.parse_args()
    print("MLD_MEDIA_IMPORT_OPERATION_DIAG=V1")
    try:
        if not IDENT.fullmatch(args.operation):
            raise Unavailable("INVALID_OPERATION_ID")
        db = open_ro(args.database or database_path())
        try:
            result = inspect(db, args.operation)
        finally:
            db.close()
        for key, value in result.items():
            print(f"{key}: {value}")
        print("NATIVE_VERIFICATION: NOT_PERFORMED")
        return 0 if result["OPERATION"] == "FOUND" else 2
    except Unavailable as e:
        print("DIAGNOSIS_UNAVAILABLE:", str(e))
        return 2
    finally:
        print("OPERATION_REPLAY_OR_CHANGE: NO")


if __name__ == "__main__":
    raise SystemExit(main())
