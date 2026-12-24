"""Disposable mixed-runtime snapshot and rollback regression; no real VDR writes."""
from __future__ import annotations

from pathlib import Path
import os
import shutil
import stat
import sys
import tempfile
import unittest
from unittest import mock

TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from install_runtime_stage import (
    FRONTEND_ROOT, check, deploy, load_manifest, seal, verify_sealed_stage,
)
from media_tools_install_preflight import PreflightError
import media_tools_observed_live_update as observed


def write(root: Path, path: str, content: str, mode: int = 0o644):
    file = root / path
    file.parent.mkdir(parents=True, exist_ok=True)
    file.write_text(content, encoding="utf-8")
    file.chmod(mode)
    return file


class ObservedRuntimeSnapshotTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="mt-observed-synthetic-")
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.new = self.root / "candidate"
        self.live = self.root / "live"
        self.old = self.root / "observed"
        self.new.mkdir()
        self.live.mkdir()

        write(self.new, "usr/sbin/vdr-suite-daemon", "new daemon", 0o755)
        write(self.new, "usr/sbin/vdr-suite-backend-agent", "new agent", 0o755)
        write(self.new, "usr/libexec/vdr-suite/addons/rectools/vdr-suite-media-import",
              "new handler", 0o755)
        write(self.new, "usr/share/vdr-suite/web/frontend/index.html", "new frontend")
        write(self.new, "usr/share/vdr-suite/web/frontend/app.js", "new app")
        write(self.new, "etc/vdr-suite/backend-agent.conf", "default")

        for rel in ("var/lib/vdr-suite/backend-agent", "var/lib/vdr-suite/secrets",
                    "var/lib/vdr-suite/secrets/series-artwork"):
            (self.new / rel).mkdir(parents=True, exist_ok=True)
            (self.new / rel).chmod(0o700)
            (self.live / rel).mkdir(parents=True, exist_ok=True)
            (self.live / rel).chmod(0o700)
        seal(self.new)

        write(self.live, "usr/sbin/vdr-suite-daemon", "older daemon", 0o755)
        write(self.live, "usr/sbin/vdr-suite-backend-agent", "other agent build", 0o755)
        write(self.live, "usr/libexec/vdr-suite/addons/rectools/vdr-suite-media-import",
              "hotfixed handler", 0o755)
        write(self.live, "usr/share/vdr-suite/web/frontend/index.html", "old frontend")
        write(self.live, "usr/share/vdr-suite/web/frontend/app.js", "local patch")
        write(self.live, "usr/share/vdr-suite/web/frontend/local-extra.js", "local extra")
        (self.live / FRONTEND_ROOT / "old-dir").mkdir()
        write(self.live, "etc/vdr-suite/backend-agent.conf", "private config")

    @staticmethod
    def allow_synthetic_owner(path, **kwargs):
        info = path.lstat()
        if path.is_symlink() or (
            kwargs.get("directory", False) != stat.S_ISDIR(info.st_mode)
        ):
            raise PreflightError("unacceptable synthetic file")
        return info

    def capture(self):
        with mock.patch.object(observed, "require_regular_owned",
                               side_effect=self.allow_synthetic_owner):
            observed.capture_observed_runtime(self.new, self.live, self.old)

    def test_mixed_live_files_restored_after_candidate(self):
        self.capture()
        verify_sealed_stage(self.old, load_manifest(self.old))
        check(self.old, self.live)
        assert (self.old / "usr/sbin/vdr-suite-daemon").read_text() == "older daemon"
        assert (self.old / FRONTEND_ROOT / "local-extra.js").read_text() == "local extra"
        assert (self.old / "etc/vdr-suite/backend-agent.conf").read_text() == "default"

        deploy(self.new, self.live)
        check(self.new, self.live)
        assert not (self.live / FRONTEND_ROOT / "local-extra.js").exists()
        assert (self.live / "etc/vdr-suite/backend-agent.conf").read_text() == "private config"

        deploy(self.old, self.live)
        check(self.old, self.live)
        assert (self.live / "usr/sbin/vdr-suite-backend-agent").read_text() == "other agent build"
        assert (self.live / FRONTEND_ROOT / "local-extra.js").read_text() == "local extra"
        assert (self.live / "etc/vdr-suite/backend-agent.conf").read_text() == "private config"

    def test_missing_old_file_cannot_be_invented(self):
        (self.live / "usr/sbin/vdr-suite-daemon").unlink()
        with self.assertRaises(FileNotFoundError):
            self.capture()
        assert not (self.live / "usr/sbin/vdr-suite-daemon").exists()

    def test_symlink_in_live_frontend_is_rejected(self):
        (self.live / FRONTEND_ROOT / "bad.js").symlink_to(
            self.live / FRONTEND_ROOT / "app.js"
        )
        with self.assertRaises(PreflightError):
            self.capture()

    def test_unchanged_files_share_storage_without_aliasing_changes(self):
        # The two private stages may share immutable unchanged files only;
        # replacing an old file must not modify the candidate's bytes.
        write(self.live, "usr/sbin/vdr-suite-backend-agent", "new agent", 0o755)
        self.capture()
        old_same = self.old / "usr/sbin/vdr-suite-backend-agent"
        new_same = self.new / "usr/sbin/vdr-suite-backend-agent"
        assert old_same.stat().st_ino == new_same.stat().st_ino

        old_changed = self.old / "usr/sbin/vdr-suite-daemon"
        new_changed = self.new / "usr/sbin/vdr-suite-daemon"
        assert old_changed.stat().st_ino != new_changed.stat().st_ino
        assert new_changed.read_text() == "new daemon"
        assert old_changed.read_text() == "older daemon"

    def test_capacity_budget_has_no_arbitrary_free_space_reserve(self):
        # Regression: yaVDR had 42.6 GB free and a 3.81 GB database.
        # The installation may use available space; no blanket 15% or
        # 4 GiB reserve is subtracted from measured free capacity.
        from types import SimpleNamespace

        db = self.live / "var/lib/vdr-suite/vdr-suite.db"
        db.parent.mkdir(parents=True, exist_ok=True)
        with db.open("wb") as stream:
            stream.truncate(3_809_148_928)  # sparse, no 3.8GB allocation
        usage = SimpleNamespace(
            total=234_039_422_980, free=42_629_464_064,
            used=234_039_422_980 - 42_629_464_064
        )
        with mock.patch.object(observed.shutil, "disk_usage", return_value=usage):
            observed.capacity_preflight(self.new, self.root, self.live)

        # 5 GB must pass even on a large disk: it can cover the measured
        # ~3.8 GB database backup without reserving an arbitrary 15%.
        tight = SimpleNamespace(
            total=usage.total, free=5_000_000_000,
            used=usage.total - 5_000_000_000
        )
        with mock.patch.object(observed.shutil, "disk_usage", return_value=tight):
            observed.capacity_preflight(self.new, self.root, self.live)

        # Insufficient actual capacity (2 GB) must still be rejected.
        constrained = SimpleNamespace(
            total=usage.total, free=2_000_000_000,
            used=usage.total - 2_000_000_000
        )
        with mock.patch.object(observed.shutil, "disk_usage", return_value=constrained):
            with self.assertRaises(PreflightError):
                observed.capacity_preflight(self.new, self.root, self.live)

    def test_input_stage_not_mutated(self):
        before = (self.new / "usr/sbin/vdr-suite-daemon").read_bytes()
        self.capture()
        assert (self.new / "usr/sbin/vdr-suite-daemon").read_bytes() == before



class FrontendApiCompatibilityTests(unittest.TestCase):
    def setUp(self):
        from media_tools_runtime_transaction import check_frontend_api_compatibility
        self.check = check_frontend_api_compatibility
        tmp = tempfile.TemporaryDirectory(prefix="mt-api-compat-")
        self.addCleanup(tmp.cleanup)
        self.old = Path(tmp.name) / "old"
        self.new = Path(tmp.name) / "new"
        self.base = ("getApiRoot", "getCapabilities", "getBackends")
        self.iptv = ("getIptvLibrary", "getIptvSources", "getIptvGroups",
                     "getIptvChannels", "saveIptvSource", "importIptvChannel",
                     "refreshIptvSource")

    def client(self, stage, names):
        source = "  function createClient(config) {\n    return Object.freeze({\n"
        source += "".join("      " + name + "(options) {\n        return options;\n      },\n"
                          for name in names)
        source += "    });\n  }\n"
        return write(stage, str(FRONTEND_ROOT / "api/public-v1-client.js"), source)

    def test_iptv_methods_cannot_disappear(self):
        self.client(self.old, self.base + self.iptv)
        self.client(self.new, self.base)
        with self.assertRaisesRegex(PreflightError, "getIptvLibrary"):
            self.check(self.old, self.new)

    def test_additive_media_recovery_update(self):
        self.client(self.old, self.base + self.iptv)
        candidate = self.client(self.new, self.base + self.iptv +
                                ("getMediaImportCapability",))
        before = candidate.read_bytes()
        self.check(self.old, self.new)
        self.assertEqual(candidate.read_bytes(), before)

    def test_identical_api_is_accepted(self):
        self.client(self.old, self.base)
        self.client(self.new, self.base)
        self.check(self.old, self.new)

    def test_unrecognized_client_fails_closed(self):
        self.client(self.old, self.base)
        self.client(self.new, ("getApiRoot",))
        with self.assertRaises(PreflightError):
            self.check(self.old, self.new)

    def test_missing_client_fails_closed(self):
        self.client(self.old, self.base)
        with self.assertRaises(OSError):
            self.check(self.old, self.new)



class ApprovedUpdateRollbackTests(unittest.TestCase):
    def test_shell_orchestration(self):
        import subprocess
        script = Path(__file__).with_name("install_media_tools.sh")
        for failures, expected, success in (
            ("", ["preflight", "live-update", "new"], True),
            ("preflight", ["preflight"], False),
            ("live-update", ["preflight", "live-update"], False),
            ("new", ["preflight", "live-update", "new", "live-rollback", "old"], False),
            ("new live-rollback", ["preflight", "live-update", "new", "live-rollback"], False),
            ("new old", ["preflight", "live-update", "new", "live-rollback", "old"], False),
        ):
            with self.subTest(failures=failures), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                log = root / "calls"
                fake = root / "python3"
                fake.write_text(
                    "#!/bin/bash\n"
                    "case \"$1\" in\n"
                    " -) cat >/dev/null; action=preflight;;\n"
                    " */media_tools_runtime_transaction.py) action=$2;;\n"
                    " */reconcile_media_tools_approvals.py) action=$5;;\n"
                    " *) exit 99;;\n"
                    "esac\n"
                    "printf '%s\\n' \"$action\" >> \"$CALL_LOG\"\n"
                    "case \" $FAILURES \" in *\" $action \"*) exit 1;; esac\n"
                    "exit 0\n", encoding="utf-8")
                fake.chmod(0o755)
                env = dict(os.environ, PATH=str(root) + ":" + os.environ["PATH"],
                           CALL_LOG=str(log), FAILURES=failures)
                result = subprocess.run(
                    ["bash", str(script), "live-update-approved", "old-stage",
                     "new-stage", "old", "new", "backup", "default",
                     "LIVE-UPDATE-AND-ROTATE-REVIEWED"],
                    env=env, capture_output=True, text=True)
                self.assertEqual(log.read_text().splitlines(), expected)
                self.assertEqual(result.returncode == 0, success)
                self.assertEqual("MEDIA_TOOLS_APPROVED_UPDATE=PASS" in result.stdout,
                                 success)


if __name__ == "__main__":
    unittest.main()
