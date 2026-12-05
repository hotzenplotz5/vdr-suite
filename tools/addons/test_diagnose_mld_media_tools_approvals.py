"""Isolated regression for the standalone, read-only MLD approval probe."""
import contextlib
import hashlib
import io
import json
import tempfile
import unittest
from pathlib import Path

import diagnose_mld_media_tools_approvals as diag


class MldApprovalFormatDiagnosticTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="mld-approval-format-")
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.dir = self.root / diag.APPROVAL_DIR
        self.dir.mkdir(parents=True)
        self.handler = self.root / diag.HANDLER
        self.handler.parent.mkdir(parents=True)
        self.handler.write_bytes(b"synthetic harmless handler bytes\n")
        self.digest = hashlib.sha256(self.handler.read_bytes()).hexdigest()
        self.document = dict(
            id="rectools", origin="manual",
            package="vdr-suite-addon-media-tools",
            schemaVersion=1, sha256=self.digest,
            state="approved", version="0.1.0"
        )
        self.config = self.root / diag.CONFIG
        self.config.parent.mkdir(parents=True, exist_ok=True)
        self.config.write_text("BACKEND_ID=default\n", encoding="utf-8")

    def record(self, name, obj=None):
        value = self.document if obj is None else obj
        dest = self.dir / name
        dest.write_text(json.dumps(value, sort_keys=True,
                                   separators=(",", ":")) + "\n",
                        encoding="utf-8")
        return dest

    def run_probe(self):
        result = io.StringIO()
        with contextlib.redirect_stdout(result):
            self.assertEqual(diag.main(["--root", str(self.root)]), 0)
        return result.getvalue()

    def package_manifests(self):
        shared = self.root / "usr/share/vdr-suite/addons/rectools"
        shared.mkdir(parents=True)
        meta = dict(id="rectools", version="0.1.0")
        (shared / "addon.json").write_text(json.dumps(meta))
        (shared / "media-tools-install-inventory.json").write_text("{}")
        (self.handler.parent / "addon.json").write_text(
            json.dumps(dict(meta, packageSha256=self.digest)))

    def test_package_without_legacy_approvals(self):
        self.package_manifests()
        text = self.run_probe()
        self.assertIn("PACKAGE_SHA256=PRESENT", text)
        self.assertIn("PACKAGE_HANDLER_HASH=MATCH", text)
        self.assertIn("PACKAGE_MANIFEST_PAIR=MATCH", text)
        self.assertIn("PACKAGE_INVENTORY=PRESENT", text)
        self.assertIn("LOCAL_APPROVAL_FORMAT=MISSING", text)
        self.assertIn("LEGACY_APPROVALS_OPTIONAL_FOR_MATCHING_TRUSTED_PACKAGES", text)
        self.assertNotIn(self.digest, text)

    def test_package_handler_changed_after_packaging(self):
        self.package_manifests()
        self.handler.write_bytes(b"changed")
        self.assertIn("PACKAGE_HANDLER_HASH=MISMATCH", self.run_probe())

    def test_missing_package_manifest(self):
        text = self.run_probe()
        self.assertIn("PACKAGE_SHA256=MISSING_OR_INVALID", text)
        self.assertIn("PACKAGE_HANDLER_HASH=NOT_CHECKED", text)

    def test_correct_issuer_shape_is_format_only(self):
        self.record("rectools.json")
        self.record("rectools.default.json")
        text = self.run_probe()
        self.assertIn("LOCAL_APPROVAL_FORMAT=APPROVED_FORMAT_OK", text)
        self.assertIn("BACKEND_APPROVAL_FORMAT=APPROVED_FORMAT_OK", text)
        self.assertIn("LOCAL_APPROVAL_HANDLER_HASH=MATCH", text)
        self.assertIn("APPROVAL_DIGEST_PAIR=MATCH", text)
        self.assertIn("FORMAT_ONLY=NO_TRUST_OR_ACTIVATION_DECISION", text)
        self.assertNotIn(self.digest, text)
        self.assertNotIn("default.json", text)

    def test_mld_recipe_four_fields_are_rejected_without_writing(self):
        bad = {
            "addon": "rectools", "handler": "vdr-suite-media-import",
            "backend_id": "default", "sha256": self.digest
        }
        local = self.record("rectools.json", bad)
        backend = self.record("rectools.default.json", bad)
        previous = (local.read_bytes(), backend.read_bytes())
        text = self.run_probe()
        self.assertIn("LOCAL_APPROVAL_FORMAT=WRONG_FIELDS", text)
        self.assertIn("BACKEND_APPROVAL_FORMAT=WRONG_FIELDS", text)
        self.assertIn("APPROVAL_DIGEST_PAIR=NOT_CHECKED", text)
        self.assertEqual((local.read_bytes(), backend.read_bytes()), previous)

    def test_pretty_reordered_json_and_matching_backend_are_accepted(self):
        local = self.dir / "rectools.json"
        backend = self.dir / "rectools.default.json"
        local.write_text(json.dumps(self.document, indent=2), encoding="utf-8")
        backend.write_text(json.dumps(dict(self.document, backendId="default"),
                                      indent=2), encoding="utf-8")
        previous = (local.read_bytes(), backend.read_bytes())
        text = self.run_probe()
        self.assertIn("LOCAL_APPROVAL_FORMAT=APPROVED_FORMAT_OK", text)
        self.assertIn("BACKEND_APPROVAL_FORMAT=APPROVED_FORMAT_OK", text)
        self.assertIn("LOCAL_APPROVAL_HANDLER_HASH=MATCH", text)
        self.assertIn("APPROVAL_DIGEST_PAIR=MATCH", text)
        self.assertEqual((local.read_bytes(), backend.read_bytes()), previous)

    def test_redundant_backend_field_never_overrides_filename(self):
        self.record("rectools.json", dict(self.document, backendId="default"))
        self.record("rectools.default.json", dict(self.document, backendId="other"))
        text = self.run_probe()
        self.assertIn("LOCAL_APPROVAL_FORMAT=WRONG_FIELDS", text)
        self.assertIn("BACKEND_APPROVAL_FORMAT=WRONG_FIELDS", text)

    def test_duplicate_keys_and_invalid_values(self):
        path = self.dir / "rectools.json"
        path.write_text('{"id":"rectools","id":"rectools"}\n', encoding="utf-8")
        self.assertEqual(diag.read_record(path)[0], "INVALID_JSON")
        self.record("rectools.json", dict(self.document, version="0.2.0"))
        self.assertEqual(diag.read_record(path)[0], "INVALID_VALUES")

    def test_revoked_is_not_reported_as_approved(self):
        target = self.record("rectools.json", dict(self.document, state="revoked"))
        self.assertEqual(diag.read_record(target)[0], "REVOKED_FORMAT_OK")

    def test_unknown_backend_does_not_guess_default(self):
        self.config.write_text("BACKEND_ID=first\nBACKEND_ID=second\n",
                               encoding="utf-8")
        self.record("rectools.json")
        text = self.run_probe()
        self.assertIn("BACKEND_ID=UNKNOWN", text)
        self.assertIn("BACKEND_APPROVAL_FORMAT=NOT_CHECKED", text)

    def test_actual_digest_mismatch_is_reported_without_hash(self):
        self.record("rectools.json", dict(self.document, sha256="0" * 64))
        text = self.run_probe()
        self.assertIn("LOCAL_APPROVAL_HANDLER_HASH=MISMATCH", text)
        self.assertNotIn("0" * 64, text)


if __name__ == "__main__":
    unittest.main()
