import contextlib
import hashlib
import io
from pathlib import Path
import sqlite3
import tempfile
import unittest
from unittest.mock import patch

import diagnose_mld_media_import_operation as diag


class DiagnosisTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.path = str(Path(self.temp.name) / "fixture.db")
        db = sqlite3.connect(self.path)
        db.executescript("""
        CREATE TABLE mutation_operations(operation_id,backend_id,backend_generation,state,result_reference,updated_at,verification_policy,action_family,resource_type);
        CREATE TABLE backend_agent_commands(command_id,operation_id,backend_id,backend_generation,state,assigned_at,command_type,payload_version,payload);
        CREATE TABLE backend_agent_command_receipts(command_id,received_at);
        CREATE TABLE backend_agent_command_results(command_id,dispatch_state,verification_state,result_category,error_category,retry_classification,result_evidence,completed_at);
        CREATE TABLE mutation_operation_payloads(operation_id,payload_type,payload_version,payload);
        CREATE TABLE vdr_recording_cache_status(backend_id,state,started_at,finished_at,last_error);
        CREATE TABLE vdr_recording_cache(backend_id,recording_id,backend_native_id,title,path);
        INSERT INTO mutation_operations VALUES('op_a','private-backend',7,'outcome_unknown','agent.media.import:private-command',100,'reconciliation_required','media.import','MediaImportSource');
        INSERT INTO backend_agent_commands VALUES('private-command','op_a','private-backend',7,'completed',90,'addon.media.import',1,'private-payload');
        INSERT INTO backend_agent_command_receipts VALUES('private-command',91);
        INSERT INTO mutation_operation_payloads VALUES('op_a','addon.media.import',1,'private-payload');
        INSERT INTO vdr_recording_cache_status VALUES('private-backend','ready','1970-01-01 00:01:41','1970-01-01 00:01:42','');
        INSERT INTO vdr_recording_cache VALUES('private-backend','private-id','/secret/movie.rec','private-title','/secret/movie.rec');
        INSERT INTO vdr_recording_cache VALUES('other','other-id','/secret/movie.rec','private-title','/secret/movie.rec');
        """)
        db.commit()
        db.close()

    def write(self, sql, params=()):
        with contextlib.closing(sqlite3.connect(self.path)) as db, db:
            db.execute(sql, params)

    def result(self, evidence):
        self.write("INSERT INTO backend_agent_command_results VALUES(?,?,?,?,?,?,?,?)",
                   ("private-command","accepted_by_executor","outcome_unknown","outcome_unknown","executor_unknown","reconcile_only",evidence,100))

    def read(self, operation="op_a"):
        db = diag.open_ro(self.path)
        try:
            self.assertEqual(db.execute("PRAGMA query_only").fetchone()[0], 1)
            with self.assertRaises(sqlite3.Error):
                db.execute("DELETE FROM mutation_operations")
            # Python opens an implicit transaction even when the write is
            # rejected. End that test-only transaction before the read snapshot.
            db.rollback()
            return diag.inspect(db, operation)
        finally:
            db.close()

    def test_recording_only_fresh_unique(self):
        proof = diag.literal_proof("/secret/movie.rec")
        self.result(proof)
        before = Path(self.path).read_bytes()
        value = self.read()
        self.assertEqual(value["RECORDING_EVIDENCE"], "RECORDING_ONLY")
        self.assertEqual(value["LITERAL_RECORDING_MATCHES"], 1)
        self.assertEqual(value["CACHE_AFTER_RESULT"], "YES")
        self.assertEqual(value["READBACK_NOTICE"], "MISSING")
        self.assertEqual(value["CORE_STATE"], "outcome_unknown")
        self.assertEqual(before, Path(self.path).read_bytes())
        for secret in ("private-", "/secret", proof):
            self.assertNotIn(secret, str(value))

    def test_missing_result_and_missing_operation(self):
        self.assertEqual(self.read()["RESULT"], "MISSING")
        self.assertEqual(self.read("op_other")["OPERATION"], "NOT_FOUND_IN_SELECTED_DATABASE")

    def test_missing_proof_stale_cache(self):
        self.result("")
        self.write("UPDATE vdr_recording_cache_status SET started_at='1970-01-01 00:01:40'")
        value = self.read()
        self.assertEqual(value["RECORDING_EVIDENCE"], "MISSING")
        self.assertEqual(value["CACHE_AFTER_RESULT"], "NO")
        self.assertNotIn("LITERAL_RECORDING_MATCHES", value)

    def test_source_proof_and_ambiguous_match(self):
        proof = diag.literal_proof("/secret/movie.rec")
        self.result(proof + "|media-import-source-sha256-v1:" + "a"*64)
        self.write("INSERT INTO vdr_recording_cache VALUES('private-backend','id2','/secret/movie.rec','title2','/secret/movie.rec')")
        self.write("INSERT INTO backend_agent_commands VALUES('notice','op_a','private-backend',7,'assigned',102,'addon.media.import.readback',2,'private')")
        value = self.read()
        self.assertEqual(value["RECORDING_EVIDENCE"], "RECORDING_AND_SOURCE")
        self.assertEqual(value["LITERAL_RECORDING_MATCHES"], 2)
        self.assertEqual(value["READBACK_NOTICE"], "UNIQUE")
        self.assertEqual(value["NOTICE_RESULT"], "MISSING")

    def test_bad_evidence_and_db_missing(self):
        self.result("private-invalid-data")
        self.assertEqual(self.read()["RECORDING_EVIDENCE"], "OTHER_OR_INVALID")
        with self.assertRaisesRegex(diag.Unavailable, "DATABASE_NOT_FOUND"):
            diag.open_ro(self.path + ".missing")
        self.assertFalse(Path(self.path + ".missing").exists())

    def test_identity_validation(self):
        self.assertEqual(diag.literal_proof("/secret/movie.rec"),
                         "media-import-path-sha256-v1:" + hashlib.sha256(b"/secret/movie.rec").hexdigest())
        for path in ("relative.rec", "/x/../y.rec", "/x//y.rec", "/x/file.ts"):
            self.assertIsNone(diag.literal_proof(path))

    def test_discovery_permission_failure(self):
        class Process:
            stdout = "1234\n"
        with patch.object(diag.subprocess, "run", return_value=Process()), patch("builtins.open", side_effect=PermissionError):
            with self.assertRaisesRegex(diag.Unavailable, "DAEMON_ENVIRONMENT_ACCESS_DENIED"):
                diag.database_path()


if __name__ == "__main__":
    unittest.main()
