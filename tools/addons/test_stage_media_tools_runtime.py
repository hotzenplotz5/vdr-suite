"""No-live, no-build regression for composing optional Media Tools into Suite's sealed runtime."""
from __future__ import annotations

import hashlib
import importlib.util
import json
import os
from pathlib import Path
import shutil
import stat
import subprocess
import tempfile
import unittest
from unittest.mock import patch

HERE = Path(__file__).resolve().parent
SPEC = importlib.util.spec_from_file_location(
    "stage_media_tools_runtime", HERE / "stage_media_tools_runtime.py"
)
assert SPEC is not None and SPEC.loader is not None
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)
from install_runtime_stage import load_manifest, seal, verify_sealed_stage


def mode(path: Path) -> int:
    return stat.S_IMODE(path.stat().st_mode)


def private(path: Path) -> None:
    path.mkdir(parents=True, exist_ok=True)
    path.chmod(0o700)


@unittest.skipUnless(Path("/usr/bin/true").is_file(), "ELF test fixture unavailable")
class MediaToolsSealedStageTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="media-tools-no-deb-stage-")
        self.addCleanup(self.temp.cleanup)
        self.work = Path(self.temp.name) / "prepared"
        self.work.mkdir()
        stage = self.work / "stage"
        daemon = stage / "usr/sbin/vdr-suite-daemon"
        daemon.parent.mkdir(parents=True)
        daemon.write_bytes(b"existing Suite daemon - not a binary used by test")
        daemon.chmod(0o755)
        frontend = stage / "usr/share/vdr-suite/web/frontend/index.html"
        frontend.parent.mkdir(parents=True)
        frontend.write_text("existing frontend\n", encoding="utf-8")
        frontend.chmod(0o644)
        for rel in ("backend-agent", "secrets", "secrets/series-artwork"):
            private(stage / "var/lib/vdr-suite" / rel)
        seal(stage)
        self.original_seal = (stage / ".vdr-suite-install-runtime-manifest.json").read_bytes()
        binaries = self.work / "build/addons"
        binaries.mkdir(parents=True)
        for name in MODULE.WORKERS:
            destination = binaries / name
            shutil.copyfile("/usr/bin/true", destination)
            destination.chmod(0o755)
        self.hash = hashlib.sha256(
            (binaries / MODULE.WORKERS[0]).read_bytes()
        ).hexdigest()
        (self.work / "candidate.txt").write_text("1" * 40 + "\n" + self.hash + "\n")
        self.target = Path(self.temp.name) / "stage-with-media-tools"

    def test_sealed_suite_composition_without_dpkg_or_compilation(self):
        MODULE.compose(self.work, self.target, self.hash)
        assert self.target.is_dir()
        dirs, files = verify_sealed_stage(self.target, load_manifest(self.target))
        assert "usr/sbin/vdr-suite-daemon" in files
        assert "usr/share/vdr-suite/addons/rectools/addon.json" in files
        assert "usr/libexec/vdr-suite/addons/rectools/addon.json" in files
        shared = self.target / "usr/share/vdr-suite/addons/rectools/addon.json"
        agent = self.target / "usr/libexec/vdr-suite/addons/rectools/addon.json"
        assert agent.read_bytes() == shared.read_bytes()
        assert mode(agent) == 0o644
        for binary in MODULE.WORKERS:
            installed = self.target / "usr/libexec/vdr-suite/addons/rectools" / binary
            assert installed.is_file() and mode(installed) == 0o755
            assert installed.read_bytes() == (
                self.work / "build/addons" / binary
            ).read_bytes()
        # This package-ready file list is part of the SAME sealed tree.
        record = MODULE.verify_media_tools_stage(self.target, self.hash)
        assert record["version"] == "0.1.0"
        assert record["package"] == "vdr-suite-addon-media-tools"
        assert record["prepared_source_sha"] == "1" * 40
        assert set(record["files"]) == set(MODULE.payload_roles())
        assert record["files"][
            "usr/libexec/vdr-suite/addons/rectools/vdr-suite-media-import"
        ]["sha256"] == self.hash
        assert (self.target / MODULE.INVENTORY_REL).is_file()
        assert dirs["usr/share/vdr-suite"] == 0o755
        assert dirs["usr/share/vdr-suite/addons/rectools"] == 0o755
        assert dirs["var/lib/vdr-suite/backend-agent"] == 0o700
        assert not list(self.target.rglob("*.deb"))
        assert (self.work / "stage/.vdr-suite-install-runtime-manifest.json"
                ).read_bytes() == self.original_seal

    def test_distribution_payload_uses_final_bytes_without_host_approval(self):
        MODULE.compose(self.work, self.target, self.hash)
        root = Path(self.temp.name) / "package-root"
        for rel in MODULE.payload_roles():
            target = root / rel
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(self.target / rel, target)
        MODULE.prepare_distribution_payload(root, "1" * 40)
        manifest = json.loads((root / MODULE.WORKER_REL / "addon.json").read_text())
        record = json.loads((root / MODULE.INVENTORY_REL).read_text())
        assert manifest["packageSha256"] == self.hash
        assert record["approved_handler_sha256"] == self.hash
        rel = (MODULE.WORKER_REL / "addon.json").as_posix()
        assert record["files"][rel]["sha256"] == MODULE.digest(root / rel)
        assert not (root / "etc").exists()
        # A regular package rebuild updates the expected hash automatically.
        worker = root / MODULE.WORKER_REL / MODULE.WORKERS[0]
        with worker.open("ab") as stream:
            stream.write(b"new package bytes")
        MODULE.prepare_distribution_payload(root, "2" * 40)
        updated = json.loads((root / MODULE.WORKER_REL / "addon.json").read_text())
        assert updated["packageSha256"] == MODULE.digest(worker)
        assert updated["packageSha256"] != self.hash

    @unittest.skipUnless(shutil.which("dpkg-deb") and shutil.which("dpkg"),
                         "Debian package tools unavailable")
    def test_mt_i4_sealed_stage_build_has_exact_addon_files_and_no_activation(self):
        from build_media_tools_cpp_deb import (
            build_from_sealed_stage, stage_package_paths,
        )
        MODULE.compose(self.work, self.target, self.hash)
        output = Path(self.temp.name) / "packages"
        output.mkdir()
        before = (self.target / MODULE.INVENTORY_REL).read_bytes()
        # Check package contents using synthetic ample disk capacity;
        # a separate test verifies the real reserve rejection path.
        usage = shutil.disk_usage(output)
        ample = usage._replace(total=16 * 1024**3,
                               used=4 * 1024**3, free=12 * 1024**3)
        with patch("build_media_tools_cpp_deb.shutil.disk_usage",
                   return_value=ample):
            result = build_from_sealed_stage(
                self.target, self.hash, str(output), "Media Tools Test <ci@example.org>",
            )
        assert "~stage1+git" + "1" * 12 in result.name
        description = subprocess.check_output(
            ["dpkg-deb", "--field", str(result)], text=True,
        )
        assert "Package: vdr-suite-addon-media-tools" in description
        assert "Depends: ffmpeg, vdr" in description
        assert "Inactive VDR-Suite" in description
        extracted = Path(self.temp.name) / "package-payload"
        subprocess.run(["dpkg-deb", "--extract", str(result), str(extracted)],
                       check=True)
        files = {p.relative_to(extracted).as_posix()
                 for p in extracted.rglob("*") if p.is_file()}
        assert files == set(stage_package_paths())
        assert not any(p.startswith(("etc/", "var/")) for p in files)
        for rel in files:
            assert (extracted / rel).read_bytes() == (self.target / rel).read_bytes()
            assert mode(extracted / rel) == mode(self.target / rel)
        control = Path(self.temp.name) / "deb-control"
        subprocess.run(["dpkg-deb", "--control", str(result), str(control)],
                       check=True)
        assert sorted(p.name for p in control.iterdir()) == ["control", "preinst"]
        assert "MEDIA_TOOLS_DPKG=BLOCKED" in (control / "preinst").read_text()
        assert "systemctl" not in (control / "preinst").read_text()
        assert (self.target / MODULE.INVENTORY_REL).read_bytes() == before
        with self.assertRaisesRegex(ValueError, "overwrite"):
            build_from_sealed_stage(
                self.target, self.hash, str(output),
                "Media Tools Test <ci@example.org>",
            )

    @unittest.skipUnless(shutil.which("dpkg-deb") and shutil.which("dpkg"),
                         "Debian package tools unavailable")
    def test_mt_i4_package_reserve_gate_is_preserved(self):
        from addon_contract import ContractError
        from build_media_tools_cpp_deb import build_from_sealed_stage
        MODULE.compose(self.work, self.target, self.hash)
        output = Path(self.temp.name) / "package-reserve-check"
        output.mkdir()
        usage = shutil.disk_usage(output)
        depleted = usage._replace(free=0, used=usage.total)
        with patch("build_media_tools_cpp_deb.shutil.disk_usage",
                   return_value=depleted):
            with self.assertRaisesRegex(ContractError, "RESOURCE_PREFLIGHT=FAIL"):
                build_from_sealed_stage(
                    self.target, self.hash, str(output), "Media Tools Test <ci@example.org>",
                )
        assert not list(output.iterdir())

    @unittest.skipUnless(shutil.which("dpkg-deb") and shutil.which("dpkg"),
                         "Debian package tools unavailable")
    def test_mt_i4_unapproved_stage_never_produces_package(self):
        from build_media_tools_cpp_deb import build_from_sealed_stage
        MODULE.compose(self.work, self.target, self.hash)
        output = Path(self.temp.name) / "package-output"
        output.mkdir()
        with self.assertRaisesRegex(ValueError, "approval mismatch"):
            build_from_sealed_stage(
                self.target, "0" * 64, str(output),
                "Media Tools Test <ci@example.org>",
            )
        assert not list(output.iterdir())

    def test_mt_i4_preinst_rejects_manual_file_and_symlinked_ancestors(self):
        from build_media_tools_cpp_deb import collision_preinst, stage_package_paths
        fake = Path(self.temp.name) / "preinst-fixture"
        fake.mkdir()
        filename = MODULE.WORKER_REL / MODULE.WORKERS[0]
        target = fake / filename
        target.parent.mkdir(parents=True)
        target.write_bytes(b"operator-owned file")
        script = Path(self.temp.name) / "preinst-check"
        script.write_text(collision_preinst(stage_package_paths(), test_root=fake))
        result = subprocess.run(["sh", str(script)], capture_output=True, text=True)
        assert result.returncode != 0
        assert "MEDIA_TOOLS_DPKG=BLOCKED" in result.stderr
        assert target.read_bytes() == b"operator-owned file"
        target.unlink()
        outside = Path(self.temp.name) / "outside"
        outside.mkdir()
        worker_folder = fake / MODULE.WORKER_REL
        worker_folder.rmdir()
        worker_folder.symlink_to(outside)
        result = subprocess.run(["sh", str(script)], capture_output=True, text=True)
        assert result.returncode != 0
        assert "symlinked package directory" in result.stderr
        assert not list(outside.iterdir())

    def test_verifier_rejects_changed_payload_even_if_suite_stage_is_resealed(self):
        MODULE.compose(self.work, self.target, self.hash)
        worker = self.target / MODULE.WORKER_REL / "vdr-suite-media-check"
        worker.write_bytes(worker.read_bytes() + b"changed")
        # Someone with stage write access can re-seal Suite content; the
        # add-on inventory still catches this independent payload mismatch.
        seal(self.target)
        with self.assertRaisesRegex(ValueError, "payload differs"):
            MODULE.verify_media_tools_stage(self.target, self.hash)

    def test_verifier_rejects_unreviewed_handler_digest(self):
        MODULE.compose(self.work, self.target, self.hash)
        with self.assertRaisesRegex(ValueError, "approval mismatch"):
            MODULE.verify_media_tools_stage(self.target, "0" * 64)

    def test_inventory_excludes_mutable_config_and_private_state(self):
        MODULE.compose(self.work, self.target, self.hash)
        record = json.loads((self.target / MODULE.INVENTORY_REL).read_text())
        paths = record["files"]
        assert all(p.startswith(("usr/share/vdr-suite/addons/rectools/",
                                 "usr/libexec/vdr-suite/addons/rectools/"))
                   for p in paths)
        assert not any(p.startswith(("etc/", "var/")) for p in paths)
        assert len(paths) == 7
        assert (self.work / "stage/.vdr-suite-install-runtime-manifest.json"
                ).read_bytes() == self.original_seal

    def test_wrong_reviewed_digest_fails_before_writes(self):
        with self.assertRaises(ValueError):
            MODULE.compose(self.work, self.target, "0" * 64)
        assert not self.target.exists()

    def test_existing_stage_is_never_overwritten(self):
        self.target.mkdir()
        with self.assertRaises(ValueError):
            MODULE.compose(self.work, self.target, self.hash)
        assert self.target.is_dir() and not list(self.target.iterdir())


    def test_mt_i3_read_only_profile_refuses_unverified_distribution_claims(self):
        from media_tools_install_preflight import host_profile, PreflightError
        root = Path(self.temp.name) / "synthetic-host"
        info = root / "etc/os-release"
        info.parent.mkdir(parents=True)
        info.write_text('NAME="OpenSUSE Leap"\nID=opensuse-leap\n')
        before = info.read_bytes()
        result = host_profile(root)
        assert result["existing_host_adapter"] == "NOT_VERIFIED"
        assert result["non_ubuntu_install"] == "BLOCKED"
        assert result["vdr_abi"] == "NOT_VERIFIED"
        assert result["activation"] == "NOT_AUTHORIZED"
        assert info.read_bytes() == before

        command = ["bash", str(HERE / "install_media_tools.sh"),
                   "profile", str(root)]
        completed = subprocess.run(command, capture_output=True, text=True)
        assert completed.returncode == 0, completed.stderr
        assert '"distribution_id": "opensuse-leap"' in completed.stdout
        assert "MEDIA_TOOLS_HOST_PROFILE=READ_ONLY" in completed.stdout
        info.write_text('NAME="Ubuntu"\nID=ubuntu\n')
        ubuntu = host_profile(root)
        assert ubuntu["existing_host_adapter"] == "ubuntu-systemd-reference"
        assert ubuntu["service_state"] == "NOT_VERIFIED"

        info.unlink()
        lib = root / "usr/lib/os-release"
        lib.parent.mkdir(parents=True)
        lib.write_text('ID=ubuntu\n')
        info.symlink_to("../usr/lib/os-release")
        assert host_profile(root)["distribution_id"] == "ubuntu"
        info.unlink()
        info.symlink_to("/etc/passwd")
        with self.assertRaisesRegex(PreflightError, "untrusted distribution"):
            host_profile(root)

    def test_mt_i2_read_only_first_install_and_verify_existing_payload(self):
        from media_tools_install_preflight import inspect
        MODULE.compose(self.work, self.target, self.hash)
        live = Path(self.temp.name) / "isolated-live"
        live.mkdir()
        report = inspect(self.target, live, self.hash, query_packages=False)
        assert report["install_state"] == "absent"
        assert report["approval"] == "NOT_VERIFIED"
        assert report["payload_counts"]["missing"] == 8
        assert not any(live.iterdir())  # no files/dirs created by preflight

        # Simulate a deploy into a synthetic root only, never /.
        payload = dict(MODULE.payload_roles())
        payload[MODULE.INVENTORY_REL.as_posix()] = "stage-inventory"
        for rel in payload:
            source = self.target / rel
            destination = live / rel
            destination.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source, destination)
            destination.chmod(mode(source))
        same = inspect(self.target, live, self.hash, query_packages=False)
        assert same["install_state"] == "identical_payload"
        assert same["payload_counts"]["match"] == 8

        worker = live / MODULE.WORKER_REL / "vdr-suite-media-check"
        worker.write_bytes(worker.read_bytes() + b"drift")
        drift = inspect(self.target, live, self.hash, query_packages=False)
        assert drift["install_state"] == "partial_or_different"
        assert drift["payload_counts"]["differs"] == 1

    def test_mt_i2_missing_payload_with_existing_approval_is_not_clean_install(self):
        from media_tools_install_preflight import inspect, APPROVAL
        MODULE.compose(self.work, self.target, self.hash)
        live = Path(self.temp.name) / "isolated-live"
        live.mkdir()
        approval = live / APPROVAL
        approval.parent.mkdir(parents=True)
        approval.write_text('{"existing":"must not overwrite"}\n')
        report = inspect(self.target, live, self.hash, query_packages=False)
        assert report["install_state"] == "existing_state_without_payload"
        assert report["auxiliary"]["agent_approval"] == "present_unverified"

    def test_mt_i2_refuses_symlinked_payload_or_ancestor(self):
        from media_tools_install_preflight import inspect, PreflightError
        MODULE.compose(self.work, self.target, self.hash)
        live = Path(self.temp.name) / "isolated-live"
        live.mkdir()
        (live / "usr").symlink_to(self.target / "usr", target_is_directory=True)
        with self.assertRaisesRegex(PreflightError, "unsafe installation ancestor"):
            inspect(self.target, live, self.hash, query_packages=False)

    def test_mt_i2_rejects_writable_installed_file(self):
        from media_tools_install_preflight import inspect, PreflightError
        MODULE.compose(self.work, self.target, self.hash)
        live = Path(self.temp.name) / "isolated-live"
        live.mkdir()
        path = live / MODULE.WORKER_REL / "vdr-suite-media-import"
        path.parent.mkdir(parents=True)
        shutil.copyfile(self.target / MODULE.WORKER_REL / "vdr-suite-media-import", path)
        path.chmod(0o777)
        with self.assertRaisesRegex(PreflightError, "writable installed file"):
            inspect(self.target, live, self.hash, query_packages=False)

    def test_mt_i2_rejects_unapproved_stage(self):
        from media_tools_install_preflight import inspect
        MODULE.compose(self.work, self.target, self.hash)
        live = Path(self.temp.name) / "isolated-live"
        live.mkdir()
        with self.assertRaisesRegex(ValueError, "approval mismatch"):
            inspect(self.target, live, "0" * 64, query_packages=False)

    def test_mt_i2_package_ownership_lookup_is_read_only(self):
        from media_tools_install_preflight import package_owners
        from unittest.mock import patch
        import subprocess
        target = "usr/libexec/vdr-suite/addons/rectools/vdr-suite-media-import"
        response = subprocess.CompletedProcess(
            args=["dpkg-query", "-S", "/" + target], returncode=0,
            stdout="vdr-suite-addon-media-tools: /" + target + "\n", stderr="")
        with patch("media_tools_install_preflight.subprocess.run",
                   return_value=response) as call:
            owners = package_owners([target])
        assert owners[target].startswith("vdr-suite-addon-media-tools:")
        call.assert_called_once_with(
            ["dpkg-query", "-S", "/" + target],
            capture_output=True, text=True, check=False, timeout=5)

    def test_mt_i2_cli_check_is_read_only_and_verify_fails_closed(self):
        import subprocess
        import sys
        MODULE.compose(self.work, self.target, self.hash)
        live = Path(self.temp.name) / "isolated-live"
        live.mkdir()
        command = [sys.executable,
                   str(HERE / "media_tools_install_preflight.py"),
                   "--stage", str(self.target), "--live-root", str(live),
                   "--approved-handler-sha256", self.hash]
        before = sorted(live.rglob("*"))
        check = subprocess.run([*command[:2], "check", *command[2:]],
                               capture_output=True, text=True)
        assert check.returncode == 0, check.stderr
        assert '"install_state": "absent"' in check.stdout
        verify = subprocess.run([*command[:2], "verify", *command[2:]],
                                capture_output=True, text=True)
        assert verify.returncode != 0
        assert "installed Media Tools payload differs" in verify.stderr
        assert sorted(live.rglob("*")) == before


    def test_mt_i2_prepared_reuse_validates_all_existing_workers(self):
        from media_tools_install_preflight import prepared_state, PreflightError
        import subprocess
        target = self.work / "stage-with-media-tools"
        MODULE.compose(self.work, target, self.hash)
        before = (target / MODULE.INVENTORY_REL).read_bytes()
        state = prepared_state(self.work, self.hash)
        assert state["prepared"] == "verified_existing_artifacts"
        assert state["build"] == "REUSED_NO_COMPILATION"
        command = ["bash", str(HERE / "install_media_tools.sh"),
                   "prepare", str(self.work), self.hash]
        result = subprocess.run(command, capture_output=True, text=True)
        assert result.returncode == 0, result.stderr
        assert "MEDIA_TOOLS_PREPARED_REUSE=PASS" in result.stdout
        assert (target / MODULE.INVENTORY_REL).read_bytes() == before
        worker = self.work / "build/addons/vdr-suite-media-check"
        worker.write_bytes(worker.read_bytes() + b"modified")
        with self.assertRaisesRegex(PreflightError, "prepared worker diverges"):
            prepared_state(self.work, self.hash)
        shutil.copyfile(target / MODULE.WORKER_REL / "vdr-suite-media-check", worker)
        worker.chmod(0o644)
        with self.assertRaisesRegex(PreflightError, "nonexecutable prepared worker"):
            prepared_state(self.work, self.hash)



    def synthetic_update_fixture(self):
        from install_runtime_stage import deploy, seal
        from media_tools_runtime_transaction import MARKER, RUN_LOCK
        MODULE.compose(self.work, self.target, self.hash)
        previous = self.target
        candidate = Path(self.temp.name) / "next-stage"
        shutil.copytree(previous, candidate)
        description = candidate / MODULE.SHARED_REL / "README.md"
        description.write_bytes(description.read_bytes() + b"\nMT-I2 fixture update\n")
        inventory_path = candidate / MODULE.INVENTORY_REL
        inventory = json.loads(inventory_path.read_text())
        relative = (MODULE.SHARED_REL / "README.md").as_posix()
        inventory["files"][relative]["sha256"] = hashlib.sha256(
            description.read_bytes()).hexdigest()
        inventory["files"][relative]["size"] = description.stat().st_size
        inventory_path.write_text(
            json.dumps(inventory, indent=2, sort_keys=True) + "\n",
            encoding="utf-8")
        seal(candidate)
        MODULE.verify_media_tools_stage(candidate, self.hash)
        live = Path(self.temp.name) / "isolated-live"
        live.mkdir(mode=0o700)
        (live / MARKER).write_text("MT_I2_SYNTHETIC_ROOT\n")
        (live / MARKER).chmod(0o600)
        deploy(previous, live)
        lock = live / RUN_LOCK
        lock.parent.mkdir(parents=True, exist_ok=True)
        lock.write_bytes(b"")
        lock.chmod(0o644)
        return previous, candidate, live

    def synthetic_transaction(self, action, previous, candidate, live):
        from media_tools_runtime_transaction import transaction, MARKER
        # This test-only override accepts exactly the disposable fixture root.
        # The production ban on root-driven synthetic transactions is intact.
        assert live == Path(self.temp.name) / "isolated-live"
        assert (live / MARKER).read_text() == "MT_I2_SYNTHETIC_ROOT\n"
        if os.geteuid() == 0:
            with patch("media_tools_runtime_transaction.synthetic_only",
                       return_value=live):
                return transaction(action, previous, candidate, live,
                                   self.hash, self.hash)
        return transaction(action, previous, candidate, live,
                           self.hash, self.hash)

    def test_mt_i2_synthetic_update_and_explicit_rollback(self):
        from media_tools_runtime_transaction import transaction
        from install_runtime_stage import check
        previous, candidate, live = self.synthetic_update_fixture()
        changed = candidate / MODULE.SHARED_REL / "README.md"
        expected = changed.read_bytes()
        result = self.synthetic_transaction(
            "update", previous, candidate, live)
        assert result == "MEDIA_TOOLS_ISOLATED_UPDATE=PASS"
        assert (live / MODULE.SHARED_REL / "README.md").read_bytes() == expected
        check(candidate, live)
        reverted = self.synthetic_transaction(
            "rollback", previous, candidate, live)
        assert reverted == "MEDIA_TOOLS_ISOLATED_ROLLBACK=PASS"
        check(previous, live)

    def test_mt_i2_synthetic_update_failure_restores_previous(self):
        from media_tools_runtime_transaction import transaction, PreflightError
        from install_runtime_stage import deploy, check
        from unittest.mock import patch
        previous, candidate, live = self.synthetic_update_fixture()
        attempts = []
        def injected(stage, target):
            attempts.append(stage)
            deploy(stage, target)
            if stage == candidate:
                raise RuntimeError("synthetic post-deploy failure")
        with patch("media_tools_runtime_transaction.deploy", side_effect=injected):
            with self.assertRaisesRegex(PreflightError, "AUTOMATIC_ROLLBACK=PASS"):
                self.synthetic_transaction(
                    "update", previous, candidate, live)
        assert attempts == [candidate, previous]
        check(previous, live)

    def test_mt_i2_synthetic_update_rejects_live_host(self):
        from media_tools_runtime_transaction import transaction, PreflightError
        with self.assertRaisesRegex(PreflightError, "live root"):
            transaction("update", Path("/"), Path("/"), Path("/"),
                        self.hash, self.hash)

    def test_mt_i2_synthetic_update_rejects_stage_tree_migrations(self):
        from media_tools_runtime_transaction import transaction, PreflightError
        from install_runtime_stage import seal, check
        previous, candidate, live = self.synthetic_update_fixture()
        new_file = candidate / "usr/share/vdr-suite/addons/rectools/new-file.txt"
        new_file.write_text("extra payload\n")
        seal(candidate)
        with self.assertRaisesRegex(PreflightError, "stage tree shape differs"):
            self.synthetic_transaction(
                "update", previous, candidate, live)
        check(previous, live)

    def test_mt_i2_synthetic_cli_update_denies_missing_consent(self):
        import subprocess
        import sys
        command = ["bash", str(HERE / "install_media_tools.sh"),
                   "update", "/", "/", "/", self.hash, self.hash, "NO"]
        result = subprocess.run(command, capture_output=True, text=True)
        assert result.returncode != 0
        assert "ISOLATED-ONLY" in result.stderr


    def test_mt_i2_explicit_live_operations_deny_unapproved_use(self):
        import subprocess
        script = str(HERE / "install_media_tools.sh")
        cases = (
            (["live-update", "/", "/", self.hash, self.hash,
              "/root/backup-not-created", "WRONG"], "LIVE-UPDATE-REVIEWED"),
            (["live-rollback", "/root/backup-not-created",
              self.hash, self.hash, "WRONG"], "LIVE-ROLLBACK-REVIEWED"),
            (["0" * 40, self.hash, "backend",
              "/tmp/nonexistent-media-source", "/tmp/nonexistent-media-video"],
             "REVIEWED_FIRST_INSTALL"),
        )
        for args, reason in cases:
            with self.subTest(args=args[0]):
                result = subprocess.run(["bash", script, *args],
                                        capture_output=True, text=True)
                assert result.returncode != 0
                assert reason in result.stderr, result.stderr

    def test_mt_i2_live_api_denies_unprivileged_changes(self):
        from media_tools_runtime_transaction import (
            live_update, live_rollback, PreflightError,
        )
        # Simulate an unprivileged caller from either test runner identity.
        with patch("media_tools_runtime_transaction.os.geteuid",
                   return_value=1000):
            with self.assertRaisesRegex(PreflightError, "root invocation"):
                live_update(Path("/"), Path("/"), self.hash, self.hash,
                            Path("/root/never-constructed"))
            with self.assertRaisesRegex(PreflightError, "root invocation"):
                live_rollback(Path("/root/never-constructed"),
                              self.hash, self.hash)

    def test_mt_i2_live_maintenance_rejects_running_services(self):
        from media_tools_runtime_transaction import (
            live_services_quiescent, PreflightError,
        )
        from unittest.mock import patch
        import subprocess
        def status(command, **kwargs):
            item = command[3]
            value = {
                "LoadState": "loaded",
                "ActiveState": "active",  # live update MUST NOT stop it
                "Result": "success",
            }[item]
            return subprocess.CompletedProcess(command, 0, value + "\n", "")
        with patch("media_tools_runtime_transaction.subprocess.run",
                   side_effect=status):
            with self.assertRaisesRegex(PreflightError, "cleanly stopped"):
                live_services_quiescent()


if __name__ == "__main__":
    unittest.main()
