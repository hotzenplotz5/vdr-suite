#!/usr/bin/env python3
"""No-root regression for shared first-run package configuration."""
from pathlib import Path
import os
import shutil
import stat
import subprocess
import tempfile
import unittest

from distribution_first_run_stage import NotReady, stage, stage_media_paths
from mld66_stage_first_run import stage as mld_stage


ROOT = Path(__file__).resolve().parent.parent


class DistributionFirstRunStageTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.package = Path(self.temp.name) / "staged-package"
        (self.package / "etc/vdr-suite").mkdir(parents=True)
        (self.package / "etc/default").mkdir(parents=True)
        self.agent = self.package / "etc/vdr-suite/backend-agent.conf"
        self.daemon = self.package / "etc/default/vdr-suite-daemon"
        shutil.copyfile(ROOT / "packaging/systemd/backend-agent.conf", self.agent)
        shutil.copyfile(ROOT / "packaging/systemd/vdr-suite-daemon.default", self.daemon)

    def test_ubuntu_and_yavdr_share_the_same_staging_contract(self):
        origin = "https://suite.example.org:8443"
        channels = "/var/lib/vdr/channels.conf"
        stage(self.package, origin, channels)
        first = self.agent.read_bytes()
        daemon = self.daemon.read_bytes()
        self.assertIn(b"CONTROL_PLANE_URL=https://suite.example.org:8443\n", first)
        self.assertIn(b"CHANNELS_CONF_PATH=/var/lib/vdr/channels.conf\n", first)
        self.assertIn(b"OBSERVATION_DOMAINS=backend-health,channels\n", first)
        self.assertIn(b"VDR_SUITE_LOCAL_BACKEND_SETUP_ENABLED=true\n", daemon)
        stage(self.package, origin, channels)
        self.assertEqual(first, self.agent.read_bytes())
        self.assertEqual(daemon, self.daemon.read_bytes())

    def test_mld_adapter_and_shared_staging_have_identical_effect(self):
        origin = "https://suite.mld.local:8443"
        channels = "/etc/vdr/channels.conf"
        mld_stage(self.package, origin, channels)
        config = self.agent.read_bytes()
        daemon = self.daemon.read_bytes()
        stage(self.package, origin, channels)
        self.assertEqual(config, self.agent.read_bytes())
        self.assertEqual(daemon, self.daemon.read_bytes())

    def test_managed_policy_staging_never_pregrants_access(self):
        units = self.package / "usr/lib/systemd/system"
        units.mkdir(parents=True)
        shutil.copy(ROOT / "packaging/systemd/vdr-suite-backend-agent.service", units)
        vendor = self.package / "usr/lib/vdr-suite/media-paths.conf"
        local = self.package / "etc/vdr-suite/media-paths.conf"
        local.write_text("write=/local/only\n")
        for invalid in (["acl=/srv/a", "write=/srv/a"], ["acl=/"],
                        ["inherit=/srv/../etc"], ["all=/srv/x"], ["acl=/mnt/x y"]):
            with self.assertRaises(NotReady):
                stage_media_paths(self.package, (), (), managed=invalid)
            self.assertFalse(vendor.exists())
        with self.assertRaises(NotReady):
            stage_media_paths(self.package, ("/srv/a",), (), managed=["acl=/srv/a"])
        with self.assertRaises(NotReady):
            stage_media_paths(self.package, ("/srv",), (), managed=["acl=/srv/a"])
        for _ in range(2):
            stage_media_paths(self.package, (), (), managed=["inherit=/srv/b", "acl=/srv/a"])
        self.assertEqual(vendor.read_text(), "acl=/srv/a\ninherit=/srv/b\n")
        self.assertEqual(stat.S_IMODE(vendor.stat().st_mode), 0o644)
        self.assertEqual(local.read_text(), "write=/local/only\n")
        self.assertFalse((units / "vdr-suite-backend-agent.service.d").exists())
        self.assertFalse((self.package / "usr/lib/tmpfiles.d").exists())
        with self.assertRaises(NotReady):
            stage_media_paths(self.package, (), (), managed=["write=/srv/b"])

    @unittest.skipUnless(shutil.which("dpkg-deb"), "dpkg-deb unavailable")
    def test_managed_agent_payload_roundtrip_preserves_host_policy(self):
        # Unpack only. Never invoke maintainer scripts or a running service.
        base = Path(self.temp.name)
        host = base / "isolated"
        local = host / "etc/vdr-suite/media-paths.conf"
        local.parent.mkdir(parents=True)
        local.write_text("acl=/mnt/local\n")
        for version in ("1", "2"):
            pkg = base / ("agent-" + version)
            units = pkg / "usr/lib/systemd/system"
            units.mkdir(parents=True)
            shutil.copy(ROOT / "packaging/systemd/vdr-suite-backend-agent.service", units)
            control = pkg / "DEBIAN/control"
            control.parent.mkdir()
            control.write_text("Package: vdr-suite-backend-agent\nVersion: " + version +
                               "\nArchitecture: all\nMaintainer: Test <test@example.invalid>"
                               "\nDescription: isolated media policy fixture\n")
            entry = "acl=/mnt/vendor" + version
            subprocess.run(["python3", str(ROOT / "tools/distribution_first_run_stage.py"),
                            "--stage-root", str(pkg), "--media-policy-only",
                            "--media-managed-root", entry], check=True, capture_output=True)
            archive = base / ("agent-" + version + ".deb")
            subprocess.run(["dpkg-deb", "--root-owner-group", "--build", str(pkg), str(archive)],
                           check=True, capture_output=True)
            subprocess.run(["dpkg-deb", "--extract", str(archive), str(host)], check=True)
            self.assertEqual(local.read_text(), "acl=/mnt/local\n")
            self.assertEqual((host / "usr/lib/vdr-suite/media-paths.conf").read_text(),
                             entry + "\n")
            self.assertFalse((host / "mnt").exists())

    def test_native_media_paths_and_optional_acl_stage_without_touching_media(self):
        unit_dir = self.package / "usr/lib/systemd/system"
        unit_dir.mkdir(parents=True)
        unit = unit_dir / "vdr-suite-backend-agent.service"
        unit.write_text("[Service]\nUser=mediaagent\nGroup=media\nProtectSystem=strict\n")
        dropin = unit_dir / "vdr-suite-backend-agent.service.d/20-media-tools.conf"
        acl = self.package / "usr/lib/tmpfiles.d/vdr-suite-media-tools.conf"
        stage(self.package, "", "/etc/vdr/channels.conf",
              media_write_roots=("/data/tv", "/data/import"),
              media_acl_roots=("/data/tv",), media_recording_root="/data/tv")
        self.assertEqual(dropin.read_text(),
                         "[Service]\nReadWritePaths=-/data/tv\nReadWritePaths=-/data/import\n")
        self.assertEqual(acl.read_text(), "a+ /data/tv - - - - u:mediaagent:rwx\n"
                         "a+ /data/tv/.update - - - - u:mediaagent:rw-\n")
        self.assertFalse((self.package / "data").exists())
        self.assertIn("ProtectSystem=strict", unit.read_text())
        previous = dropin.read_bytes(), acl.read_bytes()
        stage(self.package, "", "/etc/vdr/channels.conf",
              media_write_roots=("/data/tv", "/data/import"),
              media_acl_roots=("/data/tv",), media_recording_root="/data/tv")
        self.assertEqual(previous, (dropin.read_bytes(), acl.read_bytes()))
        for roots, acls in [(("/",), ()), (("/data/../etc",), ()),
                            (("/data/*",), ()), (("/data/tv",), ("/other",)),
                            (("/data/other",), ())]:
            with self.subTest(roots=roots, acls=acls), self.assertRaises(NotReady):
                stage(self.package, "", "/etc/vdr/channels.conf",
                      media_write_roots=roots, media_acl_roots=acls)
        self.assertEqual(previous, (dropin.read_bytes(), acl.read_bytes()))

    def test_recording_destination_is_a_write_root_without_duplicate_recipe_input(self):
        unit_dir = self.package / "usr/lib/systemd/system"
        unit_dir.mkdir(parents=True)
        unit = unit_dir / "vdr-suite-backend-agent.service"
        unit.write_text("[Service]\nUser=mediaagent\nGroup=media\nProtectSystem=strict\n")
        dropin = unit_dir / "vdr-suite-backend-agent.service.d/20-media-tools.conf"
        acl = self.package / "usr/lib/tmpfiles.d/vdr-suite-media-tools.conf"
        stage_media_paths(self.package, (), (), "/data/tv")
        self.assertEqual(dropin.read_text(), "[Service]\nReadWritePaths=-/data/tv\n")
        self.assertFalse(acl.exists())
        stage_media_paths(self.package, (), ("/data/tv",), "/data/tv")
        self.assertEqual(acl.read_text(), "a+ /data/tv - - - - u:mediaagent:rwx\n"
                         "a+ /data/tv/.update - - - - u:mediaagent:rw-\n")
        before = dropin.read_bytes(), acl.read_bytes()
        stage_media_paths(self.package, ("/data/tv",), ("/data/tv",), "/data/tv")
        self.assertEqual(before, (dropin.read_bytes(), acl.read_bytes()))
        self.assertFalse((self.package / "data").exists())
        with self.assertRaises(NotReady):
            stage_media_paths(self.package, (), ("/data/unrelated",), "/data/tv")
        self.assertEqual(before, (dropin.read_bytes(), acl.read_bytes()))

    def native_access(self, user, flag, path):
        # Exercise the kernel ACL checks under the target account. A test(1)
        # implementation that only inspects mode bits can miss named users.
        probe = """
import os, sys
flag, path = sys.argv[1:]
assert os.geteuid() != 0
allowed = os.access(path, {"-r": os.R_OK, "-w": os.W_OK, "-x": os.X_OK}[flag])
if flag == "-w" and os.path.isdir(path):
    try:
        fd = os.open(path + "/.write-check", os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    except PermissionError:
        assert not allowed
    else:
        os.close(fd)
        os.unlink(path + "/.write-check")
        assert allowed
print("allowed" if allowed else "denied")
"""
        result = subprocess.run(["runuser", "-u", user, "--", "/usr/bin/python3",
                                 "-I", "-B", "-c", probe, flag, str(path)],
                                capture_output=True, text=True, timeout=10)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn(result.stdout.strip(), ("allowed", "denied"))
        return result.stdout.strip() == "allowed"

    @unittest.skipUnless(os.environ.get("VDR_SUITE_PERM_NATIVE_FIXTURE") == "1",
                         "explicit isolated native CI fixture only")
    def test_native_mld_like_acl_import(self):
        # Same actual packaged policy + actual CLI worker, real FFmpeg and
        # VDR indexer; NOT a live MLD/VDR playback or authenticated API test.
        # Root owns only disposable /run fixtures. The worker always runs as
        # nobody, including the negative permission and namespace checks.
        import pwd
        import grp
        self.assertEqual(os.geteuid(), 0)
        self.assertEqual(os.environ.get("TMPDIR"), "/root")
        account = pwd.getpwnam("nobody")
        self.assertNotEqual(account.pw_uid, 0)
        group = grp.getgrgid(account.pw_gid).gr_name
        unit = self.package / "usr/lib/systemd/system/vdr-suite-backend-agent.service"
        unit.parent.mkdir(parents=True)
        unit.write_text("[Service]\nUser=nobody\nGroup=" + group + "\n")
        worker = ROOT / ".build/addons/vdr-suite-media-import"
        self.assertTrue(worker.is_file())
        with tempfile.TemporaryDirectory(prefix="suite-perm-", dir="/run") as tmp:
            root = Path(tmp)
            root.chmod(0o755)
            source_root = root / "input"
            video_root = root / "video"
            for path in (source_root, video_root):
                path.mkdir()
                path.chmod(0o755)
            executable = root / "import-worker"
            shutil.copyfile(worker, executable)
            executable.chmod(0o755)
            marker = video_root / ".update"
            marker.write_bytes(b"")
            marker.chmod(0o644)
            os.utime(marker, (1, 1))
            previous_marker = marker.stat()
            existing = video_root / "Existing/2026-01-01.00.00.1-0.rec"
            existing.mkdir(parents=True)
            sentinel = existing / "00001.ts"
            sentinel.write_bytes(b"unchanged recording fixture")
            sentinel.chmod(0o640)
            previous_sentinel = sentinel.stat()

            mp4 = source_root / "SampleMP4.mp4"
            second_root = root / "next-input"
            second_root.mkdir()
            second_root.chmod(0o755)
            mkv = second_root / "SampleMKV.mkv"
            subprocess.run([
                "/usr/bin/ffmpeg", "-nostdin", "-v", "error", "-f", "lavfi",
                "-i", "testsrc2=size=160x90:rate=25", "-f", "lavfi", "-i",
                "sine=frequency=440:sample_rate=48000", "-t", "4", "-c:v",
                "libx264", "-preset", "ultrafast", "-g", "25", "-pix_fmt",
                "yuv420p", "-c:a", "aac", str(mp4)], check=True, timeout=30)
            subprocess.run(["/usr/bin/ffmpeg", "-nostdin", "-v", "error",
                            "-i", str(mp4), "-map", "0", "-c", "copy", str(mkv)],
                           check=True, timeout=30)
            for path in (mp4, mkv):
                path.chmod(0o644)
            before = {p: p.read_bytes() for p in (mp4, mkv)}

            def run_worker(action, source, namespace=None):
                args = [str(executable), action, str(source.parent),
                        str(video_root), str(source)]
                if action == "import":
                    args.append("--confirm-writes")
                if namespace is None:
                    prefix = ["runuser", "-u", "nobody", "--"]
                else:
                    prefix = ["systemd-run", "--quiet", "--wait", "--pipe", "--collect",
                              "-p", "User=nobody", "-p", "Group=" + group,
                              "-p", "ProtectSystem=strict", "-p", "ProtectHome=true",
                              "-p", "NoNewPrivileges=true", "-p", "PrivateTmp=true",
                              "-p", "UMask=0077", "-p", "CapabilityBoundingSet="]
                    if namespace:
                        prefix.extend(["-p", "ReadWritePaths=" + namespace])
                result = subprocess.run(prefix + args, capture_output=True,
                                        text=True, timeout=90)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                return result

            self.assertIn("TARGET_WRITABLE=NO", run_worker("plan", mp4).stdout)
            stage_media_paths(self.package, [str(video_root)], [str(video_root)],
                              str(video_root))
            acl = self.package / "usr/lib/tmpfiles.d/vdr-suite-media-tools.conf"
            subprocess.run(["systemd-tmpfiles", "--create", "--prefix=" + str(root),
                            str(acl)], check=True, timeout=15)
            self.assertIn("TARGET_WRITABLE=YES", run_worker("plan", mp4).stdout)
            self.assertEqual(video_root.stat().st_uid, 0)
            self.assertEqual(marker.stat().st_uid, previous_marker.st_uid)
            self.assertEqual(marker.stat().st_ino, previous_marker.st_ino)
            self.assertFalse(self.native_access("nobody", "-w", source_root))

            # Reuse the generated ReadWritePaths in a transient CI-only unit.
            # If a runner has no system manager, report the namespace portion
            # as NOT_VERIFIED, but still execute the actual non-root imports.
            manager = subprocess.run(["systemctl", "show", "-p", "Version", "--value"],
                                     capture_output=True, text=True, timeout=10)
            namespace = None
            if manager.returncode == 0 and manager.stdout.strip():
                denied = run_worker("plan", mp4, "")
                self.assertIn("TARGET_WRITABLE=NO", denied.stdout)
                dropin = unit.parent / (unit.name + ".d/20-media-tools.conf")
                namespace = " ".join(line.split("=", 1)[1]
                    for line in dropin.read_text().splitlines()
                    if line.startswith("ReadWritePaths="))
                self.assertIn("TARGET_WRITABLE=YES", run_worker("plan", mp4, namespace).stdout)
                print("PERM_SYSTEMD_NAMESPACE=PASS")
            else:
                print("PERM_SYSTEMD_NAMESPACE=NOT_VERIFIED")

            recordings = set()
            for source in (mp4, mkv):
                self.assertIn("TARGET_WRITABLE=YES", run_worker("plan", source, namespace).stdout)
                result = run_worker("import", source, namespace)
                self.assertIn("IMPORT_STATUS=COMMITTED", result.stdout)
                self.assertNotIn("VDR recording refresh notification failed", result.stderr)
                # std::filesystem::path insertion uses std::quoted; the
                # fixture names are plain ASCII, but the quotes are data.
                import shlex
                values = shlex.split(next(line.split("=", 1)[1]
                    for line in result.stdout.splitlines() if line.startswith("RECORDING=")))
                self.assertEqual(len(values), 1)
                recording = Path(values[0])
                self.assertTrue(recording.is_relative_to(video_root))
                self.assertEqual(recording.suffix, ".rec")
                self.assertNotIn(recording, recordings)
                recordings.add(recording)
                for name in ("00001.ts", "index", "info"):
                    self.assertGreater((recording / name).stat().st_size, 0)
                self.assertEqual(recording.stat().st_uid, account.pw_uid)
                subprocess.run(["/usr/bin/ffmpeg", "-nostdin", "-v", "error",
                                "-i", str(recording / "00001.ts"), "-f", "null", "-"],
                               check=True, timeout=30)
                self.assertEqual(source.read_bytes(), before[source])
            self.assertEqual(len({mp4.parent, mkv.parent}), 2)
            for path in recordings:
                self.assertTrue((path / "index").is_file())
            after_marker = marker.stat()
            self.assertEqual(after_marker.st_ino, previous_marker.st_ino)
            self.assertEqual(after_marker.st_uid, previous_marker.st_uid)
            self.assertGreater(after_marker.st_mtime_ns, previous_marker.st_mtime_ns)
            self.assertEqual(sentinel.read_bytes(), b"unchanged recording fixture")
            self.assertEqual(sentinel.stat().st_ino, previous_sentinel.st_ino)
            self.assertEqual(sentinel.stat().st_mode, previous_sentinel.st_mode)
            self.assertEqual(sentinel.stat().st_uid, previous_sentinel.st_uid)
            print("PERM_NATIVE_MP4_MKV_IMPORT=PASS REAL_VDR_INDEX=PASS LIVE_VDR_PLAYBACK=NOT_VERIFIED")

    @unittest.skipUnless(os.environ.get("VDR_SUITE_PERM_NATIVE_FIXTURE") == "1",
                         "explicit isolated native CI fixture only")
    def test_native_default_acl_mask_and_explicit_creation_modes(self):
        # PERM.8 mechanism evidence, not a production default-ACL policy.
        # Use an isolated root-owned directory and two distinct native users.
        self.assertEqual(os.geteuid(), 0)
        with tempfile.TemporaryDirectory(prefix="suite-perm-inheritance-", dir="/run") as tmp:
            root = Path(tmp)
            root.chmod(0o755)
            video = root / "video"
            video.mkdir(mode=0o755)
            existing = video / "existing"
            existing.mkdir(mode=0o700)
            previous = existing.stat()
            policy = root / "fixture.conf"

            def apply(entries):
                policy.write_text("a+ " + str(video) + " - - - - " + entries + "\n")
                subprocess.run(["systemd-tmpfiles", "--create", "--prefix=" + str(video),
                                str(policy)], check=True, timeout=15)

            allowed = self.native_access

            # An administrator's existing default named entry has only r-x,
            # and the group class mask initially also limits access to r-x.
            apply("d:u::rwx,d:g::r-x,d:o::---,d:u:daemon:r-x,d:m::r-x")
            apply("u:nobody:rwx")
            apply("d:u:nobody:rwx")
            masked = video / "masked"
            masked.mkdir(mode=0o777)
            self.assertTrue(allowed("nobody", "-x", masked))
            self.assertFalse(allowed("nobody", "-w", masked))

            # For this known fixture only, increasing the mask does not
            # broaden the existing administrator's named r-x rights. Never
            # infer this property for arbitrary existing host ACLs.
            apply("d:u:nobody:rwx,d:m::rwx")
            old_umask = os.umask(0o077)
            try:
                normal = video / "normal"
                normal.mkdir(mode=0o777)
                restrictive = video / "restrictive"
                restrictive.mkdir(mode=0o700)
                for name, mode in (("normal-file", 0o666), ("private-file", 0o600)):
                    fd = os.open(video / name, os.O_WRONLY | os.O_CREAT | os.O_EXCL, mode)
                    os.close(fd)
            finally:
                os.umask(old_umask)

            self.assertTrue(allowed("nobody", "-w", normal))
            self.assertTrue(allowed("nobody", "-x", normal))
            self.assertTrue(allowed("nobody", "-w", video / "normal-file"))
            self.assertFalse(allowed("nobody", "-x", video / "normal-file"))
            self.assertFalse(allowed("nobody", "-w", restrictive))
            self.assertFalse(allowed("nobody", "-r", video / "private-file"))
            self.assertTrue(allowed("daemon", "-r", normal))
            self.assertFalse(allowed("daemon", "-w", normal))
            self.assertFalse(allowed("nobody", "-w", existing))
            self.assertEqual(existing.stat().st_mode, previous.st_mode)
            self.assertEqual(existing.stat().st_uid, previous.st_uid)
            self.assertEqual(existing.stat().st_ino, previous.st_ino)
            self.assertEqual(normal.stat().st_uid, 0)
            print("PERM_NATIVE_DEFAULT_ACL_MASK_AND_CREATION_MODE=PASS")

    @unittest.skipUnless(os.environ.get("VDR_SUITE_PERM_NATIVE_FIXTURE") == "1",
                         "explicit isolated native CI fixture only")
    def test_native_managed_source_lifecycle(self):
        import fcntl
        import pwd
        from unittest.mock import patch
        import vdr_suite_backend_agent_autostart as agent

        self.assertEqual(os.geteuid(), 0)
        self.assertEqual(os.environ.get("TMPDIR"), "/root")
        account = pwd.getpwnam("nobody")
        self.assertNotEqual(account.pw_uid, 0)
        # Real ledger, locks, ACLs and generated drop-in. Never address a
        # host service, switch the runner's accounts or reload its manager.
        with tempfile.TemporaryDirectory(prefix="suite-perm-managed-", dir="/run") as tmp:
            root = Path(tmp)
            root.chmod(0o755)
            a, b, ro, target = (root / name for name in ("first", "next", "read", "video"))
            for path in (a, b, ro, target):
                path.mkdir()
                path.chmod(0o755)
            original = a / "original"
            original.write_bytes(b"keep")
            before = original.stat()
            ledger, lock = root / "inventory", root / "lock"
            lock.touch()
            overlay, notice = root / "unit.d/30-vdr-suite-media.conf", root / "notice"
            policy = root / "media-paths.conf"
            policy.write_text(f"inherit={a}\nacl={b}\n")
            unit = dict(User="vdr", Group="vdr", DropInPaths="",
                        FragmentPath="/usr/lib/systemd/system/" + agent.UNIT,
                        ExecStart=agent.AGENT_BIN + " --config " + str(agent.CONFIG))

            def select(source, backend="default"):
                row = f"{backend}\tlocal-media-import\t{source}\t{target}\t*\tFilm\n"
                if source != ro:
                    row += f"{backend}\tlocal-media-root-0001\t{ro}\t{target}\t*\tRead\n"
                ledger.write_text(row)

            def writable(path):
                return self.native_access("nobody", "-w", path)

            def manager(args):
                if args == ["systemctl", "daemon-reload"]:
                    return ""
                self.assertEqual(args, ["systemctl", "show", agent.UNIT, "-p",
                                        "InvocationID", "--value"])
                return "b" * 32

            with patch.multiple(agent, MEDIA_VENDOR=root / "absent", MEDIA_LOCAL=policy,
                                MEDIA_LEDGER=ledger, MEDIA_LOCK=lock, MEDIA_RUNTIME=overlay,
                                MEDIA_RELOAD=notice), patch.dict(os.environ, {"PATH": os.environ["PATH"]},
                                                                clear=True), \
                    patch.object(agent, "properties", return_value=unit), \
                    patch.object(agent, "read_config", return_value="default"), \
                    patch.object(agent.pwd, "getpwnam", return_value=account), \
                    patch.object(agent, "command", side_effect=manager) as commands:
                self.assertFalse(writable(a))
                select(a, "remote")
                with self.assertRaises(NotReady):
                    agent.reconcile_media_paths()
                self.assertFalse(overlay.exists())
                select(a)
                agent.reconcile_media_paths()
                self.assertEqual(overlay.read_text(), agent.MEDIA_HEADER + f"[Service]\nReadWritePaths=-{a}\n")
                self.assertEqual(notice.read_text(), "b" * 32 + "\n")
                self.assertTrue(writable(a))
                self.assertFalse(writable(b))
                self.assertFalse(writable(ro))
                child = a / "child"
                child.mkdir(mode=0o777)
                self.assertTrue(writable(child))
                commands.reset_mock()
                unit["DropInPaths"] = str(overlay)
                agent.reconcile_media_paths()
                select(b)
                with lock.open("rb") as running:
                    fcntl.flock(running, fcntl.LOCK_EX)
                    with self.assertRaises(BlockingIOError):
                        agent.reconcile_media_paths()
                commands.assert_not_called()
                self.assertFalse(writable(b))
                agent.reconcile_media_paths()
                self.assertEqual(overlay.read_text(), agent.MEDIA_HEADER + f"[Service]\nReadWritePaths=-{b}\n")
                self.assertTrue(writable(b))
                self.assertNotIn("system.posix_acl_default", os.listxattr(b))
                self.assertTrue(writable(a))  # Existing native grants are retained.
                if Path("/run/systemd/system").is_dir():
                    # Only the disposable transient process sees this mount policy.
                    rw = next(line for line in overlay.read_text().splitlines()
                              if line.startswith("ReadWritePaths="))
                    subprocess.run(["systemd-run", "--quiet", "--wait", "--pipe", "--collect",
                                    "-p", "User=nobody", "-p", "ProtectSystem=strict",
                                    "-p", "NoNewPrivileges=true", "-p", "CapabilityBoundingSet=",
                                    "-p", rw, "/usr/bin/python3", "-I", "-B", "-c",
                                    "import os,sys; assert [os.access(p,os.W_OK) for p in "
                                    "sys.argv[1:]] == [False,True,False]",
                                    str(a), str(b), str(ro)], check=True, timeout=30)
                    print("PERM_MANAGED_NAMESPACE_SWITCH=PASS")
                else:
                    print("PERM_MANAGED_NAMESPACE_SWITCH=NOT_VERIFIED")
                select(ro)
                agent.reconcile_media_paths()
                self.assertFalse(overlay.exists())
                self.assertFalse(writable(ro))
                # The already saved source becomes eligible automatically
                # when the host designates its parent as a media container.
                unit["DropInPaths"] = ""
                policy.write_text(f"children={root}\n")
                unchanged = ledger.read_bytes()
                with patch.object(agent, "mount_id", side_effect=[1, 2]):
                    agent.reconcile_media_paths()
                self.assertFalse(overlay.exists())
                self.assertFalse(writable(ro))
                agent.reconcile_media_paths()
                self.assertEqual(overlay.read_text(), agent.MEDIA_HEADER + f"[Service]\nReadWritePaths=-{ro}\n")
                self.assertTrue(writable(ro))
                self.assertFalse(writable(root))
                self.assertFalse(writable(target))
                self.assertEqual(ledger.read_bytes(), unchanged)
                # Replacing the source with an out-of-scope directory
                # withdraws the dynamic namespace grant.
                nested = ro / "nested"
                nested.mkdir()
                ledger.write_text(f"default\tlocal-media-import\t{nested}\t{target}\t*\tNested\n")
                agent.reconcile_media_paths()
                self.assertFalse(overlay.exists())
                self.assertTrue(writable(ro))  # No destructive ACL rollback.
                print("PERM_CHILD_AUTOMATIC_ACCESS_AND_WITHDRAWAL=PASS")
                self.assertEqual(original.read_bytes(), b"keep")
                self.assertEqual(original.stat().st_ino, before.st_ino)
                self.assertEqual(original.stat().st_mode, before.st_mode)
            print("PERM_MANAGED_SOURCE_SWITCH_AND_LOCK=PASS")

    def test_existing_custom_configuration_is_never_replaced(self):
        self.agent.write_text(self.agent.read_text().replace(
            "https://control-plane.example.invalid",
            "https://already-configured.example.org"))
        original = self.agent.read_bytes()
        daemon = self.daemon.read_bytes()
        with self.assertRaises(NotReady):
            stage(self.package, "https://other.example.org", "/var/lib/vdr/channels.conf")
        self.assertEqual(original, self.agent.read_bytes())
        self.assertEqual(daemon, self.daemon.read_bytes())

    def test_fresh_package_defaults_to_local_control_plane(self):
        stage(self.package, "", "/var/lib/vdr/channels.conf")
        self.assertIn("CONTROL_PLANE_URL=http://127.0.0.1:18080",
                      self.agent.read_text())

    def test_rejects_unconfigured_or_live_staging(self):
        for origin in ("http://127.0.0.1:8080", "https://control-plane.example.invalid"):
            with self.subTest(origin=origin), self.assertRaises(NotReady):
                stage(self.package, origin, "/var/lib/vdr/channels.conf")
        with self.assertRaises(NotReady):
            stage("/", "https://suite.example.org", "/var/lib/vdr/channels.conf")


    def test_fresh_debian_hooks_have_valid_shell_syntax_and_skip_upgrades(self):
        for filename, expected in (
            ("vdr-suite-daemon.postinst", "deb-systemd-invoke start vdr-suite-daemon.service"),
            ("vdr-suite-backend-agent.postinst",
             "deb-systemd-invoke start vdr-suite-first-run.service"),
        ):
            with self.subTest(filename=filename):
                script = ROOT / "debian" / filename
                content = script.read_text(encoding="utf-8")
                self.assertTrue(script.stat().st_mode & stat.S_IXUSR)
                self.assertIn('if [ "$1" = configure ] && [ -z "${2:-}" ]', content)
                self.assertIn(expected, content)
                self.assertIn("#DEBHELPER#", content)
                subprocess.run(["sh", "-n", str(script)], check=True)

    def test_postinst_first_install_reloads_units_before_service_start(self):
        # --no-start need not emit a debhelper daemon-reload snippet.
        # Exercise the real maintainer scripts with stubbed systemctl helpers,
        # on a fake systemd runtime: never touch host services or /run.
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            systemd = root / "systemd-running"
            systemd.mkdir()
            trace = root / "commands.log"
            environment = dict(os.environ)
            environment["TRACE"] = str(trace)
            environment["PATH"] = str(root) + os.pathsep + environment.get("PATH", "")
            for name in ("systemctl", "deb-systemd-helper", "deb-systemd-invoke", "systemd-tmpfiles"):
                stub = root / name
                stub.write_text(
                    '#!/bin/sh\nprintf "%s %s\\n" "$(basename "$0")" "$*" >> "$TRACE"\n',
                    encoding="utf-8",
                )
                stub.chmod(0o755)

            for filename, service in (
                ("vdr-suite-daemon.postinst", "vdr-suite-daemon.service"),
                ("vdr-suite-backend-agent.postinst", "vdr-suite-first-run.service"),
            ):
                with self.subTest(filename=filename):
                    content = (ROOT / "debian" / filename).read_text(encoding="utf-8")
                    # Only the mocked test copy uses an alternative runtime root.
                    content = content.replace("/run/systemd/system", str(systemd))
                    acl = root / "native-media-policy.conf"
                    content = content.replace("/usr/lib/tmpfiles.d/vdr-suite-media-tools.conf", str(acl))
                    script = root / filename
                    script.write_text(content, encoding="utf-8")

                    def run_postinst(previous_version):
                        trace.write_text("", encoding="utf-8")
                        subprocess.run(
                            ["sh", str(script), "configure", previous_version],
                            env=environment, check=True,
                        )
                        return trace.read_text(encoding="utf-8").splitlines()

                    fresh = run_postinst("")
                    self.assertGreaterEqual(len(fresh), 2)
                    self.assertEqual(fresh[0], "systemctl --system daemon-reload")
                    self.assertIn("deb-systemd-invoke start " + service, fresh)
                    upgrade = run_postinst("0.14.0")
                    self.assertEqual(upgrade, ["systemctl --system daemon-reload"])
                    if filename == "vdr-suite-backend-agent.postinst":
                        acl.write_text("fixture only\n")
                        fresh = run_postinst("")
                        self.assertEqual(fresh[:2], [
                            "systemd-tmpfiles --create vdr-suite-media-tools.conf",
                            "systemctl --system daemon-reload"])
                        self.assertIn("deb-systemd-invoke start " + service, fresh)
                        self.assertEqual(run_postinst("0.14.0"), [
                            "systemd-tmpfiles --create vdr-suite-media-tools.conf",
                            "systemctl --system daemon-reload"])

    def test_mld_cli_refuses_missing_first_run_package_payload(self):
        # Reproduce the MLD target's missing first-run units entirely in a
        # disposable DESTDIR. Never inspect or modify installed host units.
        command = [
            "python3", str(ROOT / "tools/mld66_stage_first_run.py"),
            "--stage-root", str(self.package),
            "--channels-source", "/etc/vdr/channels.conf",
        ]
        untouched = self.agent.read_bytes()
        for missing in ("vdr-suite-first-run.service",
                        "vdr-suite-first-run.path"):
            with self.subTest(missing=missing):
                systemd = self.package / "usr/lib/systemd/system"
                systemd.mkdir(parents=True, exist_ok=True)
                for name in ("vdr-suite-daemon.service",
                             "vdr-suite-backend-agent.service",
                             "vdr-suite-first-run.service",
                             "vdr-suite-first-run.path"):
                    source = ROOT / "packaging/systemd" / name
                    shutil.copyfile(source, systemd / name)
                (systemd / missing).unlink()
                helper = self.package / "usr/sbin/vdr-suite-backend-agent-autostart"
                helper.parent.mkdir(parents=True, exist_ok=True)
                helper.write_text("#!/bin/sh\nexit 0\n", encoding="utf-8")
                helper.chmod(0o755)
                result = subprocess.run(
                    command, capture_output=True, text=True, check=False
                )
                self.assertNotEqual(result.returncode, 0)
                self.assertIn("MLD_FIRST_RUN_STAGE=BLOCKED", result.stderr)
                self.assertEqual(self.agent.read_bytes(), untouched)

        # The complete source-controlled systemd payload passes the same
        # preflight; only the staged config changes.
        shutil.copyfile(ROOT / "packaging/systemd/vdr-suite-first-run.path",
                        self.package / "usr/lib/systemd/system/vdr-suite-first-run.path")
        result = subprocess.run(
            command, capture_output=True, text=True, check=False
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("MLD_FIRST_RUN_STAGE=PASS", result.stdout)
        self.assertIn("CONTROL_PLANE_URL=http://127.0.0.1:18080",
                      self.agent.read_text())
        self.assertIn("CHANNELS_CONF_PATH=/etc/vdr/channels.conf",
                      self.agent.read_text())
        wants = self.package / "usr/lib/systemd/system/vdr-suite-daemon.service.wants"
        for name in ("vdr-suite-first-run.service", "vdr-suite-first-run.path"):
            self.assertEqual((wants / name).readlink(), Path("..") / name)
        marker = self.package / "usr/lib/vdr-suite/native-media-layout.conf"
        self.assertEqual(marker.read_text(), "mld-tv-video\n")
        # Repeated package staging preserves the same links.
        again = subprocess.run(command, capture_output=True, text=True)
        self.assertEqual(again.returncode, 0, again.stderr)

    def test_mld_bitbake_overlay_stages_unprivileged_agent_and_helper(self):
        # Reproduce do_install:append into an isolated DESTDIR, not a real
        # MLD image. BitBake useradd metadata is checked separately below.
        import re
        overlay = (ROOT / "packaging/mld66/meta/recipes-vdr/vdr-suite"
                   / "vdr-suite_%.bbappend").read_text(encoding="utf-8")
        self.assertIn("inherit useradd", overlay)
        self.assertIn('USERADD_PACKAGES = "${PN}"', overlay)
        self.assertIn('GROUPADD_PARAM:${PN} = "--system vdr"', overlay)
        self.assertIn('USERADD_PARAM:${PN} = "--system --gid vdr ', overlay)
        self.assertIn("--no-create-home --shell /bin/false vdr", overlay)
        self.assertIn("${localstatedir}/lib/vdr-suite/backend-agent", overlay)
        self.assertIn("${systemd_system_unitdir}/vdr-suite-backend-agent.service",
                      overlay)
        self.assertIn('RDEPENDS:${PN}:append = " python3-core python3-modules"',
                      overlay)
        found = re.search(r"(?ms)^do_install:append\(\) \{\n(.*?)^\}", overlay)
        self.assertIsNotNone(found)
        shell_body = found.group(1)

        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            source_root = root / "source"
            destination = root / "package"
            helper_source = source_root / "tools/vdr_suite_backend_agent_autostart.py"
            unit_source = source_root / "packaging/systemd/vdr-suite-backend-agent.service"
            helper_target = destination / "usr/sbin/vdr-suite-backend-agent-autostart"
            unit_target = destination / "usr/lib/systemd/system/vdr-suite-backend-agent.service"
            state_target = destination / "var/lib/vdr-suite/backend-agent"

            helper_source.parent.mkdir(parents=True)
            unit_source.parent.mkdir(parents=True)
            shutil.copyfile(ROOT / "tools/vdr_suite_backend_agent_autostart.py",
                            helper_source)
            shutil.copyfile(ROOT / "packaging/systemd/vdr-suite-backend-agent.service",
                            unit_source)

            for name in ("vdr-suite-first-run.path", "vdr-suite-first-run.service"):
                shutil.copy(ROOT / "packaging/systemd" / name, unit_source.parent)

            # Never change the VDR unit: MLD may continue to run it as root.
            daemon_unit = destination / "usr/lib/systemd/system/vdr.service"
            daemon_unit.parent.mkdir(parents=True, exist_ok=True)
            daemon_unit.write_text("[Service]\nUser=root\n", encoding="utf-8")
            unchanged = daemon_unit.read_bytes()

            script = (shell_body.replace("${S}", str(source_root))
                    .replace("${D}", str(destination))
                    .replace("${sbindir}", "/usr/sbin")
                    .replace("${systemd_system_unitdir}",
                             "/usr/lib/systemd/system")
                    .replace("${localstatedir}", "/var")
                    .replace("${MLD_MEDIA_MANAGED_ROOTS}", "")
                    .replace("${MLD_MEDIA_WRITE_ROOTS}", "")
                    .replace("${MLD_MEDIA_ACL_ROOTS}", "")
                    .replace("${MLD_MEDIA_RECORDING_ROOT}", ""))
            result = subprocess.run(["sh", "-c", script], check=False,
                                    capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(helper_target.read_bytes(),
                             helper_source.read_bytes())
            self.assertTrue(helper_target.stat().st_mode & stat.S_IXUSR)
            self.assertEqual(unit_target.read_bytes(), unit_source.read_bytes())
            self.assertEqual(stat.S_IMODE(unit_target.stat().st_mode), 0o644)
            self.assertIn("User=vdr\nGroup=vdr\n", unit_target.read_text())
            self.assertEqual(stat.S_IMODE(state_target.stat().st_mode), 0o700)
            self.assertEqual(daemon_unit.read_bytes(), unchanged)

            for name in ("vdr-suite-first-run.path", "vdr-suite-first-run.service"):
                self.assertEqual((unit_target.parent / name).read_bytes(),
                                 (unit_source.parent / name).read_bytes())
                dependency = unit_target.parent / "vdr-suite-daemon.service.wants" / name
                self.assertEqual(dependency.readlink(), Path("..") / name)
            self.assertEqual((destination / "usr/lib/vdr-suite/native-media-layout.conf").read_text(),
                             "mld-tv-video\n")
            # Native recipe variables drive the real shared staging tool.
            shutil.copyfile(ROOT / "tools/distribution_first_run_stage.py",
                            source_root / "tools/distribution_first_run_stage.py")
            configured = script.replace('media_write_roots=""',
                                        'media_write_roots="/data/tv /data/import"')
            configured = configured.replace('media_acl_roots=""',
                                            'media_acl_roots="/data/tv"')
            configured = configured.replace('media_recording_root=""',
                                            'media_recording_root="/data/tv"')
            configured = configured.replace('media_managed_roots=""',
                                             'media_managed_roots="acl=/mnt/films write=/mnt/music children=/srv/import"')
            result = subprocess.run(["sh", "-c", configured], check=False,
                                    capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual((destination / "usr/lib/vdr-suite/media-paths.conf").read_text(),
                             "acl=/mnt/films\nwrite=/mnt/music\nchildren=/srv/import\n")
            dropin = unit_target.parent / (unit_target.name + ".d/20-media-tools.conf")
            acl = destination / "usr/lib/tmpfiles.d/vdr-suite-media-tools.conf"
            self.assertEqual(dropin.read_text(),
                             "[Service]\nReadWritePaths=-/data/tv\nReadWritePaths=-/data/import\n")
            self.assertEqual(acl.read_text(), "a+ /data/tv - - - - u:vdr:rwx\n"
                             "a+ /data/tv/.update - - - - u:vdr:rw-\n")
            self.assertFalse((destination / "data").exists())
            self.assertEqual(daemon_unit.read_bytes(), unchanged)

            # Exercise the actual target postinst body with only fake
            # commands/paths. No package install, service or host ACL change.
            hook = re.search(r"(?ms)^pkg_postinst:\$\{PN\}:prepend\(\) \{\n(.*?)^\}", overlay)
            self.assertIsNotNone(hook)
            trace = root / "native-commands.log"
            bin_dir = root / "bin"
            bin_dir.mkdir()
            for name in ("systemd-tmpfiles", "systemctl"):
                command = bin_dir / name
                command.write_text('#!/bin/sh\nprintf "%s %s\\n" "$(basename "$0")" "$*" >> "$TRACE"\n')
                command.chmod(0o755)
            running = root / "systemd-running"
            running.mkdir()
            body = (hook.group(1).replace("/usr/lib/tmpfiles.d/vdr-suite-media-tools.conf", str(acl))
                    .replace("${systemd_system_unitdir}", str(unit_target.parent))
                    .replace("/run/systemd/system", str(running)))
            env = dict(os.environ, PATH=str(bin_dir) + ":" + os.environ["PATH"],
                       TRACE=str(trace), D=str(destination))
            subprocess.run(["sh", "-c", body], env=env, check=True)
            self.assertFalse(trace.exists())
            env["D"] = ""
            subprocess.run(["sh", "-c", body], env=env, check=True)
            self.assertEqual(trace.read_text().splitlines(), [
                "systemd-tmpfiles --create vdr-suite-media-tools.conf",
                "systemctl daemon-reload"])
            self.assertEqual(daemon_unit.read_bytes(), unchanged)
            # Without any configured media root, the live upgrade still
            # reloads unit definitions and queues the existing first-run.
            acl.unlink()
            trace.unlink()
            subprocess.run(["sh", "-c", body], env=env, check=True)
            self.assertEqual(trace.read_text().splitlines(), ["systemctl daemon-reload"])
            after = re.search(r"(?ms)^pkg_postinst:\$\{PN\}:append\(\) \{\n(.*?)^\}", overlay)
            self.assertIsNotNone(after)
            upgrade = after.group(1).replace("/run/systemd/system", str(running))
            subprocess.run(["sh", "-c", upgrade], env=env, check=True)
            self.assertEqual(trace.read_text().splitlines()[-2:], [
                "systemctl is-active --quiet vdr-suite-daemon.service",
                "systemctl --no-block start vdr-suite-first-run.path vdr-suite-first-run.service"])
            env["D"] = str(destination)
            before = trace.read_bytes()
            subprocess.run(["sh", "-c", upgrade], env=env, check=True)
            self.assertEqual(trace.read_bytes(), before)

            # A stale SRCREV lacking either source must block package staging.
            for source, target, marker in (
                (helper_source, helper_target,
                 "MLD_FIRST_RUN_HELPER=BLOCKED_SOURCE_MISSING"),
                (unit_source, unit_target, "MLD_AGENT_UNIT=BLOCKED_SOURCE_MISSING"),
            ):
                with self.subTest(missing=source.name):
                    source.unlink()
                    target.unlink()
                    failure = subprocess.run(
                        ["sh", "-c", script], check=False,
                        capture_output=True, text=True
                    )
                    self.assertNotEqual(failure.returncode, 0)
                    self.assertIn(marker, failure.stderr)
                    self.assertFalse(target.exists())
                    self.assertEqual(daemon_unit.read_bytes(), unchanged)
                    shutil.copyfile(
                        ROOT / ("tools/vdr_suite_backend_agent_autostart.py"
                                if source == helper_source else
                                "packaging/systemd/vdr-suite-backend-agent.service"),
                        source
                    )

    def test_common_install_contract_wires_auto_first_run_for_deb_and_manual(self):
        makefile = (ROOT / "mk/install.mk").read_text(encoding="utf-8")
        manifest = (ROOT / "debian/vdr-suite-daemon.install").read_text(
            encoding="utf-8")
        daemon_unit = (ROOT / "packaging/systemd/vdr-suite-daemon.service").read_text(
            encoding="utf-8")
        first_run_unit = (ROOT / "packaging/systemd/vdr-suite-first-run.service").read_text(
            encoding="utf-8")
        first_run_path = (ROOT / "packaging/systemd/vdr-suite-first-run.path").read_text(
            encoding="utf-8")
        helper = (ROOT / "tools/vdr_suite_backend_agent_autostart.py").read_text(
            encoding="utf-8")
        for name in ("vdr-suite-first-run.service", "vdr-suite-first-run.path"):
            with self.subTest(name=name):
                self.assertIn("packaging/systemd/" + name, makefile)
                self.assertIn("usr/lib/systemd/system/" + name, manifest)
                self.assertIn(name, daemon_unit)
        self.assertIn("exec /usr/sbin/vdr-suite-backend-agent-autostart --auto-first-run",
                      first_run_unit)
        self.assertIn("ExecStart=-/usr/bin/vdr-suite-media-calibrate --first-run --real-seconds 15",
                      first_run_unit)
        self.assertIn("EnvironmentFile=-/etc/default/vdr-suite-daemon", first_run_unit)
        self.assertIn("FIRST_RUN_HELPER=NOT_INSTALLED", first_run_unit)
        self.assertIn("FIRST_RUN_HELPER=CONFIGURATION_REQUIRED", first_run_unit)
        self.assertNotIn("ConditionPathExists=", first_run_unit)
        self.assertIn("usr/bin/vdr-suite-media-calibrate", manifest)
        self.assertIn("After=network-online.target vdr.service vdr-suite-daemon.service",
                      first_run_unit)
        self.assertIn("PathChanged=/etc/vdr-suite/backend-agent.conf", first_run_path)
        self.assertIn('choice.add_argument("--auto-first-run"', helper)
        self.assertIn("def automatic_first_run():", helper)


    def test_mld_readonly_caps_uses_installed_svdrp_command(self):
        # Do not probe a real VDR: isolate the PATH completely and use only
        # deterministic mock executables for both distribution variants.
        scripts = (
            "mld66-readonly-inventory.sh",
            "mld66-live-readonly-diagnostics.sh",
        )
        for filename in scripts:
            subprocess.run(["/bin/sh", "-n", str(ROOT / "tools" / filename)],
                           check=True)
        for commands, chosen in (
            (("svdrpsend",), "NATIVE"),
            (("svdrpsend.sh",), "MLD"),
            (("svdrpsend", "svdrpsend.sh"), "NATIVE"),
        ):
            with self.subTest(commands=commands):
                with tempfile.TemporaryDirectory() as temporary:
                    bin_dir = Path(temporary)
                    sed_bin = shutil.which("sed")
                    self.assertIsNotNone(sed_bin)
                    (bin_dir / "sed").symlink_to(sed_bin)
                    for name, body in (
                        ("uname", "printf 'mock-arch\n'"),
                        ("timeout", 'shift; exec "$@"'),
                    ):
                        stub = bin_dir / name
                        stub.write_text("#!/bin/sh\n" + body + "\n",
                                        encoding="utf-8")
                        stub.chmod(0o755)
                    for name in commands:
                        stub = bin_dir / name
                        marker = "NATIVE" if name == "svdrpsend" else "MLD"
                        stub.write_text(
                            "#!/bin/sh\n"
                            "case \"$3\" in\n"
                            "NLCAP) printf '250 {\"capability\":\"vdr.live.stream\","
                            "\"available\":true}\\n' ;;\n"
                            "*) printf 'SVDRP_TEST=" + marker + "\\n' ;;\n"
                            "esac\n",
                            encoding="utf-8",
                        )
                        stub.chmod(0o755)
                    environment = {"PATH": str(bin_dir), "LANG": "C"}
                    for filename in scripts:
                        with self.subTest(script=filename):
                            completed = subprocess.run(
                                ["/bin/sh", str(ROOT / "tools" / filename), "--caps"],
                                check=True, capture_output=True, text=True,
                                env=environment, timeout=10,
                            )
                            self.assertIn("SVDRP_TEST=" + chosen,
                                          completed.stdout)
                            if filename == "mld66-live-readonly-diagnostics.sh":
                                self.assertIn("SUITEBRIDGE_NLCAP=AVAILABLE",
                                              completed.stdout)
                                self.assertIn("DEFAULT_CONTROL_SOCKET=",
                                              completed.stdout)
                                self.assertIn("LIVE_TMPFILES_CONFIG=",
                                              completed.stdout)
                            self.assertNotIn(
                                "SUITEBRIDGE_CAPS=FAILED_OR_UNAVAILABLE",
                                completed.stdout,
                            )

if __name__ == "__main__":
    unittest.main()
