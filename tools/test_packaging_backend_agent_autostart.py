#!/usr/bin/env python3
"""Isolated, no-root tests for the post-enrollment boot activation helper."""
import importlib.util
import io
import json
import os
from pathlib import Path
import stat
import tempfile
import threading
import time
import unittest
from contextlib import ExitStack, redirect_stderr, redirect_stdout
from unittest.mock import Mock, patch

SOURCE = Path(__file__).resolve().parent / "vdr_suite_backend_agent_autostart.py"
spec = importlib.util.spec_from_file_location("agent_autostart", SOURCE)
subject = importlib.util.module_from_spec(spec)
spec.loader.exec_module(subject)


class AutostartTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        policy = patch.object(subject, "NATIVE_MEDIA_POLICY",
                              Path(tmp.name) / "vdr-suite-media-tools.conf")
        policy.start()
        self.addCleanup(policy.stop)
        grants = patch.object(subject, "MEDIA_ACL_GRANTS",
                              Path(tmp.name) / "media-acl-grants.json")
        grants.start()
        self.addCleanup(grants.stop)

    def test_managed_policy_host_precedence_on_upgrade(self):
        with tempfile.TemporaryDirectory() as tmp, patch.dict(os.environ, {}, clear=True):
            vendor, local = Path(tmp) / "vendor", Path(tmp) / "local"
            with patch.object(subject, "MEDIA_VENDOR", vendor), \
                    patch.object(subject, "MEDIA_LOCAL", local), \
                    patch.object(subject, "read_root_owned_media_dropin",
                                 side_effect=lambda p: p.read_text()):
                empty = (set(), set(), set())
                self.assertEqual(subject.media_policy(), empty)
                vendor.write_text("inherit=/mnt/media\nwrite=/mnt/films\n")
                self.assertEqual(subject.media_policy(), ({"/mnt/media", "/mnt/films"},
                                                          {"/mnt/media"}, {"/mnt/media"}))
                local.write_text("acl=/data/local\n")
                vendor.write_text("inherit=/mnt/new\n")
                self.assertEqual(subject.media_policy(), ({"/data/local"}, {"/data/local"}, set()))
                local.write_text("")
                self.assertEqual(subject.media_policy(), empty)
                local.write_text("write=/\n")
                with self.assertRaises(subject.NotReady):
                    subject.media_policy()
                os.environ["VDR_SUITE_MEDIA_WRITE_ROOTS"] = "/srv/old"
                self.assertEqual(subject.media_policy(), ({"/srv/old"}, set(), set()))

    def test_saved_children_automatically_follow_host_policy(self):
        def selected(source, flag="", target="/srv/tv"):
            line = f"local\tlocal-media-import\t{source}\t{target}\t*\tFilm{flag}\n"
            return subject.selected_media_roots(line, "local", set(), {"/mnt/media"})
        self.assertEqual(selected("/mnt/media/films"), {"/mnt/media/films"})
        self.assertEqual(selected("/mnt/media/films", "\tcleanup"), {"/mnt/media/films"})
        self.assertFalse(selected("/mnt/other/films", "\tcleanup"))
        plain = "local\tlocal-media-import\t/mnt/media/films\t/srv/tv\t*\n"
        self.assertEqual(subject.selected_media_roots(plain, "local", set(), {"/mnt/media"}),
                         {"/mnt/media/films"})
        self.assertFalse(subject.selected_media_roots(plain, "local", set()))
        for path in ("/mnt/media", "/mnt/media/films/extra", "/mnt/media2/films",
                     "/mnt/media/.admin", "/mnt/media/..", "/mnt/media//unsafe",
                     "/mnt/media/dir%p", "/etc/systemd"):
            self.assertFalse(selected(path), path)
        self.assertFalse(selected("/mnt/media/films", target="/mnt/media/films/tv"))
        with self.assertRaises(subject.NotReady):
            selected("/mnt/media/films", "\tother")
        with self.assertRaises(subject.NotReady):
            subject.managed_media_entries(["children=/mnt/media", "acl=/mnt/media/films"])

    def test_exact_native_scope_and_backend(self):
        roots = subject.media_roots("/mnt/New/Film /media/usb")
        rows = ("local\tlocal-media-import\t/mnt/New/Film\t/srv/tv\t*\tFilm\n"
                "local\tlocal-media-root-0001\t/media/usb/other\t/srv/tv\t*\tOther\n")
        self.assertEqual(subject.selected_media_roots(rows, "local", roots), {"/mnt/New/Film"})
        self.assertEqual(subject.selected_media_roots(rows, "local", set()), set())
        self.assertEqual(subject.selected_media_roots(rows, "local", {"/srv/tv"}), {"/srv/tv"})
        with self.assertRaises(subject.NotReady):
            subject.selected_media_roots(rows, "another", roots)
        for unsafe in ("/", "/mnt", "/mnt/../etc", "/mnt/path%p", "/srv/x\nUser=root"):
            with self.assertRaises(subject.NotReady):
                subject.media_roots(unsafe)

    def test_media_policy_uses_only_selected_host_roots(self):
        env = dict(VDR_SUITE_MEDIA_WRITE_ROOTS="/srv/a /srv/b /srv/tv",
                   VDR_SUITE_MEDIA_ACL_ROOTS="/srv/a",
                   VDR_SUITE_MEDIA_INHERIT_ROOTS="/srv/a")
        unit = dict(User="vdr", Group="vdr", FragmentPath="/lib/systemd/system/" + subject.UNIT,
                    DropInPaths="", ExecStart=subject.AGENT_BIN + " --config " + str(subject.CONFIG))
        rows = ("local\tlocal-media-import\t/srv/a\t/srv/tv\t*\tA\n"
                "local\tlocal-media-root-0001\t/srv/read\t/srv/tv\t*\tR\n")
        with tempfile.TemporaryDirectory() as tmp:
            file = Path(tmp) / "fixture"
            file.write_text(rows)
            with patch.dict(os.environ, env), patch.object(subject, "MEDIA_LOCK", file), \
                    patch.object(subject, "MEDIA_LEDGER", file), \
                    patch.object(subject, "read_config", return_value="local"), \
                    patch.object(subject, "properties", return_value=unit), \
                    patch.object(subject.pwd, "getpwnam", return_value=Mock(pw_uid=42)), \
                    patch.object(subject.os, "fstat", return_value=Mock(st_uid=0, st_mode=stat.S_IFREG | 0o644)), \
                    patch.object(subject, "read_root_owned_media_dropin", return_value=rows), \
                    patch.object(subject, "media_directory", side_effect=lambda path: os.open(tmp, os.O_RDONLY)) as opened, \
                    patch.object(subject, "apply_directory_acl") as acl, \
                    patch.object(subject, "sync_media_namespace") as sync:
                subject.reconcile_media_paths()
                sync.assert_called_once_with({"/srv/a", "/srv/tv"})
                self.assertEqual([x.args[0] for x in opened.call_args_list], ["/srv/a", "/srv/tv"])
                self.assertEqual(acl.call_count, 1)
                self.assertEqual(acl.call_args.args[1:], (42, True))

    def test_native_video_directory_parser(self):
        for args in (["-v", "/data/tv"], ["--video=/data/tv"],
                     ["-v/data/tv"], ["--video", "/data/tv"]):
            self.assertEqual(subject.native_video_argument(args), "/data/tv")
        for args in ([], ["-v"], ["-v", "/etc/../data/tv"], ["--video=/"],
                     ["-v/data/tv", "--video=/srv/tv"], ["--", "-v/data/tv"]):
            self.assertIsNone(subject.native_video_argument(args))
        with patch.dict(os.environ, {"VDR_SUITE_RECORDING_VIDEO_ROOTS":
                                      "default=/data/tv;remote=/srv/tv"}, clear=True):
            self.assertEqual(subject.native_recording_root("default"), ("/data/tv", True))
            self.assertEqual(subject.native_recording_root("unknown"), (None, False))

    def test_native_video_conf_d_ignores_plugin_options_and_rejects_duplicates(self):
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp) / "conf.d"
            directory.mkdir()
            main = directory / "00-vdr.conf"
            main.write_text("[vdr]\n# ignored\n--video=/srv/vdr/video.00\n")
            plugin = directory / "50-plugin.conf"
            plugin.write_text("[plugin]\n-v /etc/systemd\n")
            real_lstat = Path.lstat
            def root_lstat(path):
                info = real_lstat(path)
                return Mock(st_uid=0, st_mode=stat.S_IFDIR | 0o755 if
                            path == directory or path in directory.parents else info.st_mode)
            with (patch.object(Path, "lstat", root_lstat),
                  patch.object(subject, "read_root_owned_media_dropin", side_effect=lambda p: p.read_text())):
                self.assertEqual(subject.native_video_configuration(directory), "/srv/vdr/video.00")
                (directory / "90-vdr.conf").write_text("[vdr]\n-v /data/tv\n")
                self.assertIsNone(subject.native_video_configuration(directory))

    def test_native_vpath_peer_and_response(self):
        # A real local TCP exchange exercises the Linux socket-inode
        # ownership check, not just a mocked successful reply.
        sock = subject.socket
        for reply, owner, expected in (
                (b"900 /data/tv\r\n", "self", "/data/tv"),
                (b"900 /mnt/other/recordings\r\n", "self", "/mnt/other/recordings"),
                (b"900 /data/tv\r\n", "1", None),
                (b"900 /etc/../data/tv\r\n", "self", None),
                (b"900-/data/tv\r\n900 /srv/tv\r\n", "self", None),
                (b"451 unavailable\r\n", "self", None)):
            with self.subTest(reply=reply, owner=owner), sock.socket() as server:
                server.bind(("127.0.0.1", 0))
                server.listen(1)
                server.settimeout(3)
                commands = []
                def serve():
                    with server.accept()[0] as client:
                        client.settimeout(3)
                        client.sendall(b"220 test SVDRP\r\n")
                        request = client.recv(4096)
                        if request:
                            commands.append(request)
                            client.sendall(reply)
                            # Keep the accepted socket in the owning process
                            # until the client has verified the reply.
                            client.recv(4096)
                thread = threading.Thread(target=serve)
                thread.start()
                try:
                    with patch.dict(os.environ, {"VDR_SUITE_SUITE_BRIDGE_PORT":
                                                 str(server.getsockname()[1])}):
                        self.assertEqual(subject.native_vpath(Path("/proc") / owner), expected)
                finally:
                    thread.join(4)
                self.assertFalse(thread.is_alive())
                self.assertEqual(commands, [b"PLUG suitebridge VPATH 1\r\n"] if owner == "self" else [])

    def test_native_vpath_ipv4_mapped_kernel_endpoint(self):
        # Linux tcp6 encodes each 32-bit word in native byte order.
        packed = subject.socket.inet_pton(subject.socket.AF_INET6, "::ffff:127.0.0.1")
        encoded = "".join(f"{word:08X}" for word in subject.struct.unpack("=IIII", packed))
        self.assertEqual(subject.tcp_endpoint(encoded + ":1913"), ("127.0.0.1", 6419))

    def test_native_vpath_fallback_for_mld_no_args(self):
        with tempfile.TemporaryDirectory() as tmp, patch.dict(os.environ, {}, clear=True):
            process = Path(tmp) / "96618"
            process.mkdir()
            binary = Path(tmp) / "vdr"
            binary.touch()
            (process / "exe").symlink_to(binary)
            (process / "status").write_text("Uid:\t0\t0\t0\t0\n")
            (process / "cmdline").write_bytes(b"/usr/bin/vdr\0")
            real_stat = Path.stat
            def binary_stat(path, *args, **kwargs):
                if path == process / "exe":
                    return Mock(st_uid=0, st_mode=stat.S_IFREG | 0o755)
                return real_stat(path, *args, **kwargs)
            with (patch.object(subject, "Path", side_effect=lambda *p: Path(tmp) if p == ("/proc",) else Path(*p)),
                  patch.object(Path, "stat", binary_stat),
                  patch.object(subject, "command", return_value="96618") as command,
                  patch.object(subject, "native_video_configuration", return_value=None) as config,
                  patch.object(subject, "native_vpath", return_value="/data/tv") as vpath):
                self.assertEqual(subject.native_recording_root("default"), ("/data/tv", True))
                vpath.assert_called_once_with(process)
                with patch.object(subject.time, "sleep") as pause:
                    vpath.side_effect = [None, "/data/tv"]
                    self.assertEqual(subject.native_recording_root("default"), ("/data/tv", True))
                    pause.assert_called_once_with(1)
                    vpath.side_effect = [None, None]
                    self.assertEqual(subject.native_recording_root("default"), (None, False))
                    vpath.side_effect = None
                # VDR running unprivileged cannot authorize a new DAC grant.
                (process / "status").write_text("Uid:\t42\t42\t42\t42\n")
                self.assertEqual(subject.native_recording_root("default"), ("/data/tv", False))
                command.side_effect = ["96618", "96618", "96619"]
                self.assertEqual(subject.native_recording_root("default"), (None, False))
                command.side_effect = None
                vpath.reset_mock()
                config.return_value = "/srv/vdr/video.00"
                # The actual running root wins over a stale conf.d file.
                self.assertEqual(subject.native_recording_root("default"), ("/data/tv", False))
                vpath.return_value = None
                self.assertEqual(subject.native_recording_root("default"), ("/srv/vdr/video.00", True))
                vpath.reset_mock()
                config.return_value = None
                (process / "cmdline").write_bytes(b"/usr/bin/vdr\0--video=/srv/native/tv\0")
                self.assertEqual(subject.native_recording_root("default"), ("/srv/native/tv", False))
                vpath.assert_not_called()

    def test_yaVDR_native_alias_and_namespace_only_media_parent(self):
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            video = base / "video.00"
            video.mkdir()
            alias = base / "video"
            alias.symlink_to(video, target_is_directory=True)
            other = base / "other"
            other.mkdir()
            self.assertEqual(subject.verified_native_recording_root(str(alias), str(video)),
                             str(video))
            self.assertEqual(subject.verified_native_recording_root(str(video), str(alias)),
                             str(video))
            self.assertIsNone(subject.verified_native_recording_root(str(alias), str(other)))
            # The temp directory lies below a non-root-owned or world-
            # writable parent. Namespace inspection works, ACL inspection
            # remains forbidden.
            fd = subject.media_directory(str(video), namespace_only=True)
            os.close(fd)
            with self.assertRaises((subject.NotReady, OSError)):
                subject.media_directory(str(video))
            with self.assertRaises(OSError):
                subject.media_directory(str(alias), namespace_only=True)
            account = Mock(pw_uid=42, pw_gid=42, pw_name="vdr")
            with (patch.object(subject, "native_account_writable", return_value=True) as dac,
                  patch.object(subject, "apply_directory_acl") as acl,
                  patch.object(subject, "apply_recording_marker_acl") as marker):
                self.assertTrue(subject.prepare_native_recording_namespace(str(video), account, True))
                acl.assert_not_called()
                marker.assert_not_called()
                dac.return_value = False
                self.assertFalse(subject.prepare_native_recording_namespace(str(video), account, True))
                acl.assert_not_called()
                marker.assert_not_called()

    def test_native_source_only_on_separate_recording_mount_with_dac(self):
        account = Mock(pw_uid=42, pw_gid=42, pw_name="vdr")
        with (patch.object(subject, "media_directory",
                           side_effect=lambda *a, **k: os.open("/", os.O_RDONLY)) as opened,
              patch.object(subject, "mount_id") as mount,
              patch.object(subject, "native_account_writable", return_value=True) as dac):
            mount.side_effect = [1, 2, 2]
            self.assertTrue(subject.automatic_source_writable("/data/movies", "/data/tv", account))
            opened.assert_called_with("/data/movies", same_mount=True, namespace_only=True)
            dac.assert_called_once_with("/data/movies", account)
            mount.side_effect = [1, 2, 3]
            self.assertFalse(subject.automatic_source_writable("/etc/systemd", "/data/tv", account))
            mount.side_effect = [1, 1]
            self.assertFalse(subject.automatic_source_writable("/srv/movies", "/srv/tv", account))
            mount.side_effect = [1, 2, 2]
            dac.return_value = False
            self.assertFalse(subject.automatic_source_writable("/data/movies", "/data/tv", account))
            self.assertFalse(subject.automatic_source_writable("/data/tv/sub", "/data/tv", account))
            self.assertFalse(subject.automatic_source_writable("/data", "/data/tv", account))

    def test_mld_native_layout_requires_exact_trusted_package_marker(self):
        with patch.object(subject, "read_root_owned_media_dropin", return_value="mld-tv-video\n") as read:
            self.assertTrue(subject.mld_native_video_layout())
            read.assert_called_once_with(subject.MLD_MEDIA_LAYOUT)
            read.return_value = "other"
            self.assertFalse(subject.mld_native_video_layout())
            read.side_effect = subject.NotReady("untrusted media path override")
            self.assertFalse(subject.mld_native_video_layout())

    def test_mld_root_owned_source_acl_uses_verified_native_video_container(self):
        account = Mock(pw_uid=42, pw_gid=42, pw_name="vdr")
        video = "/data/tv"
        source = "/data/video/Filme"
        with (patch.object(subject, "media_directory",
                           side_effect=lambda *a, **k: os.open("/", os.O_RDONLY)) as opened,
              patch.object(subject, "mount_id") as mount,
              patch.object(subject.os, "fstat", return_value=Mock(st_uid=0)),
              patch.object(subject, "native_account_access", return_value=True) as readable,
              patch.object(subject, "native_account_writable", return_value=True) as writable,
              patch.object(subject, "apply_directory_acl") as acl,
              patch.object(subject, "mld_native_video_layout", return_value=False) as mld_layout):
            mount.side_effect = [1, 2]
            self.assertTrue(subject.automatic_native_source_acl(source, video, account, True))
            opened.assert_called_with(source, same_mount=True)
            readable.assert_called_with(source, account, os.R_OK | os.X_OK)
            self.assertEqual(acl.call_args.args[1:], (42, False))
            writable.assert_called_with(source, account)
            acl.reset_mock()
            # No native authority, no arbitrary path, no container itself,
            # no nested path or source on the system mount.
            for path, target, authority in (
                    (source, video, False), ("/etc/systemd", video, True),
                    ("/data/video", video, True), ("/data/video/Filme/extra", video, True),
                    (source, "/data/other", True), ("/data/video/..", video, True)):
                self.assertFalse(subject.automatic_native_source_acl(path, target, account, authority))
            mount.side_effect = [1, 1]
            self.assertFalse(subject.automatic_native_source_acl(source, video, account, True))
            # The root-owned package declaration also covers MLD layouts
            # sharing the system filesystem, within the same exact scope.
            mld_layout.return_value = True
            mount.side_effect = [1, 1]
            self.assertTrue(subject.automatic_native_source_acl(source, video, account, True))
            acl.reset_mock()
            self.assertFalse(subject.automatic_native_source_acl("/etc/systemd", video, account, True))
            mount.side_effect = [1, 2]
            readable.return_value = False
            self.assertFalse(subject.automatic_native_source_acl(source, video, account, True))
            acl.assert_not_called()
            # Traversal rejection covers symlinks, untrusted parents and
            # nested mounts; no new ACL may be written in those cases.
            opened.side_effect = subject.NotReady("unsafe media path")
            mount.side_effect = [1]
            readable.return_value = True
            self.assertFalse(subject.automatic_native_source_acl(source, video, account, True))
            acl.assert_not_called()

    def test_first_run_discovers_native_paths_without_packaged_media_policy(self):
        account = Mock(pw_uid=42, pw_gid=42, pw_name="vdr")
        unit = dict(User="vdr", Group="vdr", FragmentPath="/usr/lib/systemd/system/" + subject.UNIT,
                    DropInPaths="", ExecStart=subject.AGENT_BIN + " --config " + str(subject.CONFIG))
        rows = ("default\tlocal-media-import\t/data/movies\t/data/tv\t*\tMovies\n"
                "default\tlocal-media-root-0001\t/etc/systemd\t/data/tv\t*\tR\n")
        with tempfile.TemporaryDirectory() as tmp, patch.dict(os.environ, {}, clear=True):
            root = Path(tmp)
            ledger = root / "inventory"
            ledger.write_text(rows)
            lock = root / "lock"
            lock.touch()
            with ExitStack() as stack:
                for name, value in (("MEDIA_LOCK", lock), ("MEDIA_LEDGER", ledger),
                                    ("MEDIA_LOCAL", root / "local"), ("MEDIA_VENDOR", root / "vendor"),
                                    ("MEDIA_RUNTIME", root / "runtime")):
                    stack.enter_context(patch.object(subject, name, value))
                for name, value in (("read_config", "default"), ("properties", unit),
                                    ("local_control_plane_configured", False),
                                    ("first_run_agent_state", "IDENTITY_PRESENT")):
                    stack.enter_context(patch.object(subject, name, return_value=value))
                stack.enter_context(patch.object(subject.pwd, "getpwnam", return_value=account))
                stack.enter_context(patch.object(subject.os, "fstat", return_value=Mock(
                    st_uid=0, st_mode=stat.S_IFREG | 0o644)))
                stack.enter_context(patch.object(subject.os, "geteuid", return_value=0))
                stack.enter_context(patch.object(subject, "read_root_owned_media_dropin",
                                                 side_effect=lambda p: p.read_text()))
                stack.enter_context(patch.object(subject, "media_directory",
                                                 side_effect=lambda path, **kw: os.open(tmp, os.O_RDONLY)))
                stack.enter_context(patch.object(subject, "verified_native_recording_root",
                                                 side_effect=lambda configured, target:
                                                 target if configured == target or configured == "/data/video" else None))
                native = stack.enter_context(patch.object(subject, "native_recording_root",
                                                          return_value=("/data/tv", True)))
                writable = stack.enter_context(patch.object(subject, "native_account_writable",
                                                            return_value=True))
                source = stack.enter_context(patch.object(subject, "automatic_source_writable",
                                                          side_effect=lambda path, *_: path == "/data/movies"))
                acl = stack.enter_context(patch.object(subject, "apply_directory_acl"))
                marker = stack.enter_context(patch.object(subject, "apply_recording_marker_acl"))
                sync = stack.enter_context(patch.object(subject, "sync_media_namespace"))
                stack.enter_context(patch.object(subject, "apply_native_media_policy"))
                self.assertEqual(subject.automatic_first_run(), "ALREADY_CONFIGURED")
                sync.assert_called_once_with({"/data/tv", "/data/movies"})
                acl.assert_not_called()  # Native DAC was already sufficient.
                marker.assert_called_once()
                self.assertEqual(source.call_count, 2)
                # A native alias is sufficient for namespace only, without
                # any new DAC or marker grant through the alias.
                native.return_value = ("/data/video", True)
                subject.reconcile_media_paths()
                sync.assert_called_with({"/data/tv", "/data/movies"})
                acl.assert_not_called()
                marker.assert_called_once()
                # A web-supplied target is never native authority.
                native.return_value = ("/srv/other", True)
                subject.reconcile_media_paths()
                sync.assert_called_with(set())
                marker.assert_called_once()
                # Unprivileged VDR may not authorize a new recording ACL.
                native.return_value = ("/data/tv", False)
                writable.return_value = False
                subject.reconcile_media_paths()
                sync.assert_called_with({"/data/movies"})
                acl.assert_not_called()
                # Exercise the new MLD fallback for a natively read-only
                # source while the native recording root is authoritative.
                native.return_value = ("/data/tv", True)
                writable.return_value = True
                ledger.write_text("default\tlocal-media-import\t/data/video/Filme\t/data/tv\t*\tMovies\n")
                with patch.object(subject, "automatic_native_source_acl", return_value=True) as native_source:
                    subject.reconcile_media_paths()
                    native_source.assert_called_once_with("/data/video/Filme", "/data/tv", account, True)
                    sync.assert_called_with({"/data/tv", "/data/video/Filme"})
                # Before any inventory exists a fresh install still gets
                # its native recording namespace, never source rights.
                ledger.unlink()
                with patch.object(subject, "automatic_native_source_acl") as native_source:
                    subject.reconcile_media_paths()
                    sync.assert_called_with({"/data/tv"})
                    native_source.assert_not_called()
                ledger.write_text(rows)
                # Explicit host policy, including an empty one, still wins.
                (root / "local").touch()
                native.reset_mock()
                subject.reconcile_media_paths()
                sync.assert_called_with(set())
                native.assert_not_called()
                acl.assert_not_called()

    def test_legacy_media_tools_override_is_reviewed_only_for_reconciliation(self):
        unit = {"DropInPaths": subject.MEDIA_DROPINS[0]}
        legacy = ("[Service]\nReadWritePaths=/srv/vdr/video.00\nExecStart=\nExecStart=" +
                  subject.AGENT_BIN + " --config " + str(subject.CONFIG) +
                  " --enable-media-import --enable-media-shrink"
                  " --media-shrink-state-dir /var/lib/vdr-suite/backend-agent/media-shrink\n")
        with patch.object(subject, "read_root_owned_media_dropin", return_value=legacy) as read:
            self.assertTrue(subject.reviewed_media_dropins(unit, allow_legacy=True))
            self.assertFalse(subject.reviewed_media_dropins(unit))
            read.return_value = legacy.replace(" --enable-media-import", " --unexpected")
            self.assertFalse(subject.reviewed_media_dropins(unit, allow_legacy=True))

    def test_native_marker_acl_unsupported_does_not_block_writable_recording_root(self):
        import errno
        account = Mock(pw_uid=42, pw_gid=42, pw_name="vdr")
        output = io.StringIO()
        with (patch.object(subject, "native_account_writable", return_value=True),
              patch.object(subject, "media_directory",
                           side_effect=lambda *a, **k: os.open("/", os.O_RDONLY)),
              patch.object(subject, "apply_recording_marker_acl",
                           side_effect=OSError(errno.EOPNOTSUPP, "no ACL")),
              patch.object(subject, "apply_directory_acl") as acl,
              redirect_stderr(output)):
            self.assertTrue(subject.prepare_native_recording_namespace("/data/tv", account, True))
            acl.assert_not_called()
        self.assertIn("MEDIA_REFRESH_ACL=ACL_UNSUPPORTED", output.getvalue())

    def test_recording_marker_acl_does_not_grant_execute(self):
        import struct
        acl = subject.directory_acl(None, 0o644, 12345, grant=6)
        entries = list(struct.iter_unpack("<HHI", acl[4:]))
        self.assertIn((2, 6, 12345), entries)

    def test_media_acl_never_unmasks_existing_permissions(self):
        import struct
        acl = subject.directory_acl(None, 0o750, 12345)
        entries = list(struct.iter_unpack("<HHI", acl[4:]))
        self.assertEqual([(t, p) for t, p, _ in entries],
                         [(1, 7), (2, 7), (4, 5), (16, 7), (32, 0)])
        self.assertEqual(subject.directory_acl(acl, 0o770, 12345), acl)
        limited = acl.replace(struct.pack("<HHI", 16, 7, 0xffffffff),
                              struct.pack("<HHI", 16, 5, 0xffffffff))
        with self.assertRaises(subject.NotReady):
            subject.directory_acl(limited, 0o750, 4567)
        self.assertEqual(subject.directory_acl(limited, 0o750, 12345), limited)
        with self.assertRaises(subject.NotReady):
            subject.directory_acl(None, 0o700, 0)

    def test_media_acl_real_isolated_directory_and_default(self):
        import errno
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            root.chmod(0o750)
            before = root / "existing"
            before.mkdir(mode=0o700)
            fd = os.open(tmp, os.O_RDONLY | os.O_DIRECTORY)
            self.addCleanup(os.close, fd)
            # A single-UID namespace cannot represent an unrelated uid.
            mapped = [tuple(map(int, line.split())) for line in
                      Path("/proc/self/uid_map").read_text().splitlines()]
            uid = 12345 if any(a <= 12345 < a+n for a, _, n in mapped) else os.geteuid()
            def install():
                if uid == os.geteuid():
                    subject.install_directory_entries(fd, os.fstat(fd).st_mode, uid, True)
                else:
                    subject.apply_directory_acl(fd, uid, True)
            try:
                install()
            except OSError as e:
                if e.errno == errno.ENOTSUP:
                    self.skipTest("test mount without POSIX ACLs")
                raise
            actual = os.getxattr(fd, "system.posix_acl_access")
            self.assertEqual(actual, subject.directory_acl(None, 0o750, uid))
            self.assertEqual(os.getxattr(fd, "system.posix_acl_default"), actual)
            install()
            child = root / "child"
            child.mkdir(mode=0o777)
            self.assertEqual(os.getxattr(child, "system.posix_acl_access"), actual)
            restricted = root / "restricted"
            restricted.mkdir(mode=0o700)
            self.assertEqual(stat.S_IMODE(restricted.stat().st_mode), 0o700)
            self.assertEqual(stat.S_IMODE(before.stat().st_mode), 0o700)
            self.assertNotIn("system.posix_acl_access", os.listxattr(before))

    def test_runtime_parent_trust_is_limited_to_sticky_run(self):
        for path, uid, mode, accepted in (
                ("/run", 0, 0o755, True), ("/run", 0, 0o1777, True),
                ("/run", 0, 0o777, False), ("/run", 42, 0o1777, False),
                ("/run/systemd", 0, 0o1777, False),
                ("/run/systemd", 0, stat.S_IFLNK | 0o755, False)):
            def metadata(parent):
                if str(parent) == path:
                    return Mock(st_uid=uid, st_mode=mode if stat.S_ISLNK(mode) else stat.S_IFDIR | mode)
                return Mock(st_uid=0, st_mode=stat.S_IFDIR | 0o755)
            with self.subTest(path=path, uid=uid, mode=mode), patch.object(Path, "lstat", metadata):
                if accepted:
                    subject.check_runtime_media_directory()
                else:
                    with self.assertRaises(subject.NotReady):
                        subject.check_runtime_media_directory(create=True)

    def test_sticky_run_overlay_roundtrip(self):
        # Use real atomic writes and reads. Simulate only privileged metadata
        # and the mapping of the temporary directory to the system run root.
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            overlay = root / "unit.d" / "media.conf"
            real_stat = os.fstat
            def metadata(parent):
                if parent == overlay.parent and not parent.exists():
                    raise FileNotFoundError
                return Mock(st_uid=0, st_mode=stat.S_IFDIR | (0o1777 if parent == root else 0o755))
            def root_file(fd):
                return Mock(wraps=real_stat(fd), st_uid=0, st_mode=stat.S_IFREG | 0o644,
                            st_nlink=1, st_size=real_stat(fd).st_size)
            with (patch.object(subject, "MEDIA_RUNTIME", overlay),
                  patch.object(subject, "Path", side_effect=lambda p: root if p == "/run" else Path(p)),
                  patch.object(Path, "lstat", metadata),
                  patch.object(os, "fstat", root_file),
                  patch.object(subject, "command", return_value="") as execute):
                subject.sync_media_namespace({"/data/tv"})
                execute.reset_mock()
                self.assertTrue(subject.reviewed_media_dropins({"DropInPaths": str(overlay)}))
                subject.sync_media_namespace({"/data/tv"})
                execute.assert_not_called()
                subject.sync_media_namespace(set())
                self.assertFalse(overlay.exists())

    def test_unstable_media_parent_never_gets_a_grant(self):
        with (patch.object(subject, "media_directory", side_effect=subject.UntrustedMediaParent()),
              patch.object(subject, "native_account_writable", return_value=True),
              patch.object(subject, "apply_recording_marker_acl") as marker,
              patch.object(subject, "apply_directory_acl") as acl,
              redirect_stderr(io.StringIO()) as log):
            account = Mock(pw_uid=42)
            self.assertTrue(subject.prepare_native_recording_namespace("/data/tv", account, True))
            self.assertFalse(subject.automatic_native_source_acl(
                "/data/video/Filme", "/data/tv", account, True))
            self.assertIn("MEDIA_REFRESH_ACL=UNTRUSTED_PARENT", log.getvalue())
            self.assertIn("MEDIA_NATIVE_SOURCE_ACL=UNTRUSTED_PARENT", log.getvalue())
            marker.assert_not_called()
            acl.assert_not_called()

    def test_runtime_overlay_no_restart_for_identical_paths(self):
        with patch.object(subject, "read_root_owned_media_dropin",
                          return_value=subject.MEDIA_HEADER + "[Service]\nReadWritePaths=-/srv/movies\n"), \
                patch.object(subject, "MEDIA_RUNTIME", Mock()), \
                patch.object(subject, "command") as execute:
            subject.sync_media_namespace({"/srv/movies"})
            execute.assert_not_called()

    def test_media_reload_scope_and_rollback(self):
        old = subject.MEDIA_HEADER + "[Service]\nReadWritePaths=-/mnt/older\n"
        with patch.object(subject, "MEDIA_RUNTIME", Mock(parents=[])) as overlay, \
                patch.object(subject, "read_root_owned_media_dropin", return_value=old), \
                patch.object(subject, "atomic_media_file") as write, \
                patch.object(subject, "command", side_effect=["b"*32, ""]) as execute:
            subject.sync_media_namespace({"/mnt/movies"})
            self.assertEqual(write.call_args_list[0].args,
                             (overlay, subject.MEDIA_HEADER + "[Service]\nReadWritePaths=-/mnt/movies\n"))
            write.assert_called_with(subject.MEDIA_RELOAD, "b"*32+"\n")
            execute.assert_called_with(["systemctl", "daemon-reload"])
            execute.side_effect = ["b"*32, subject.NotReady("failed"), ""]
            with self.assertRaises(subject.NotReady):
                subject.sync_media_namespace(set())
            write.assert_called_with(overlay, old)

    def test_native_media_policy_is_optional_and_failure_is_advisory(self):
        with patch.object(subject, "command") as execute:
            subject.apply_native_media_policy()
            execute.assert_not_called()
            subject.NATIVE_MEDIA_POLICY.touch()
            subject.apply_native_media_policy()
            execute.assert_called_once_with(["systemd-tmpfiles", "--create",
                                             "vdr-suite-media-tools.conf"])
            execute.side_effect = subject.NotReady("fixture failure")
            with redirect_stderr(io.StringIO()) as output:
                subject.apply_native_media_policy()
            self.assertIn("could not be reapplied", output.getvalue())

    def test_check_does_not_enable_or_restart(self):
        with (
            patch.object(subject, "preflight", return_value=(
                "disabled", "agt_existing", "default")),
            patch.object(subject, "command") as execute,
            patch("sys.argv", ["helper", "--check"]),
            redirect_stdout(io.StringIO()) as output,
        ):
            self.assertEqual(subject.main(), 0)
            self.assertIn("AGENT_BOOT_PREFLIGHT=PASS", output.getvalue())
            self.assertIn("AGENT_AUTOSTART=disabled", output.getvalue())
            execute.assert_not_called()

    def test_enable_once_without_start_or_restart(self):
        with (
            patch.object(subject, "preflight", return_value=(
                "disabled", "agt_existing", "default")) as preflight,
            patch.object(subject, "command", side_effect=(
                "", "enabled", "active")) as execute,
            patch.object(subject.os, "geteuid", return_value=0),
            patch("sys.argv", ["helper", "--enable"]),
            redirect_stdout(io.StringIO()) as output,
        ):
            self.assertEqual(subject.main(), 0)
            self.assertEqual(preflight.call_count, 2)
            self.assertEqual(execute.call_args_list[0].args[0],
                             ["systemctl", "enable", subject.UNIT])
            self.assertIn("AGENT_RESTART=NOT_REQUESTED", output.getvalue())
            for call in execute.call_args_list:
                self.assertNotIn("--now", call.args[0])
                self.assertNotIn("restart", call.args[0])
                self.assertNotIn("start", call.args[0])

    def test_reject_identity_change_before_enable(self):
        with (
            patch.object(subject, "preflight", side_effect=[
                ("disabled", "agt_original", "default"),
                ("disabled", "agt_replaced", "default")]),
            patch.object(subject, "command") as execute,
            patch.object(subject.os, "geteuid", return_value=0),
            patch("sys.argv", ["helper", "--enable"]),
            redirect_stderr(io.StringIO()),
        ):
            self.assertEqual(subject.main(), 1)
            execute.assert_not_called()

    def test_non_root_cannot_enable(self):
        with (
            patch.object(subject.os, "geteuid", return_value=1000),
            patch.object(subject, "preflight") as preflight,
            patch("sys.argv", ["helper", "--enable"]),
            redirect_stderr(io.StringIO()),
        ):
            self.assertEqual(subject.main(), 1)
            preflight.assert_not_called()

    def test_configuration_rejects_template_and_wrong_paths(self):
        with tempfile.TemporaryDirectory() as tmp:
            config = Path(tmp) / "backend-agent.conf"
            content = ("BACKEND_ID=default\n"
                       "IDENTITY_PATH=" + subject.IDENTITY + "\n"
                       "ENROLLMENT_PATH=" + subject.ENROLLMENT + "\n"
                       "CONTROL_PLANE_URL=https://control-plane.example.invalid\n")
            config.write_text(content)
            with self.assertRaises(subject.NotReady):
                subject.read_config(config)
            config.write_text(content.replace(
                "control-plane.example.invalid", "suite.example.org"))
            self.assertEqual(subject.read_config(config), "default")
            config.write_text(content.replace(
                "control-plane.example.invalid", "suite.example.org").replace(
                subject.IDENTITY, "/tmp/untrusted-identity"))
            with self.assertRaises(subject.NotReady):
                subject.read_config(config)

    def test_unconsumed_enrollment_and_unprotected_identity_fail(self):
        with tempfile.TemporaryDirectory() as tmp:
            identity = Path(tmp) / "identity"
            enrollment = Path(tmp) / "enrollment"
            identity.write_text("agent_id=agt_existing\nbackend_id=default\ncredential_secret=fixture-only\n")
            os.chmod(identity, 0o600)
            with patch.object(subject.pwd, "getpwnam",
                              return_value=Mock(pw_uid=os.stat(identity).st_uid)):
                self.assertEqual(subject.check_identity(identity, enrollment),
                                 ("agt_existing", "default"))
                enrollment.write_text("pending")
                with self.assertRaises(subject.NotReady):
                    subject.check_identity(identity, enrollment)
                enrollment.unlink()
                os.chmod(identity, 0o644)
                with self.assertRaises(subject.NotReady):
                    subject.check_identity(identity, enrollment)

    def test_fresh_authoritative_status_required(self):
        now = int(time.time())
        status = {
            "present": True, "backendId": "default", "agentId": "agt_existing",
            "state": "online", "backendGeneration": 286,
            "heartbeatSequence": 13, "lastHeartbeatAt": now - 3,
            "leaseExpiresAt": now + 100, "backendHealthObservation": {
                "present": True, "backendGeneration": 286,
                "acceptedAt": now - 5}}
        with patch.object(subject, "command", return_value=json.dumps(status)):
            self.assertEqual(subject.read_status("default"), "agt_existing")
            for change in [
                {"state": "offline"},
                {"leaseExpiresAt": now - 2},
                {"backendHealthObservation": {"present": False}},
                {"backendId": "other"}
            ]:
                bad = dict(status, **change)
                with patch.object(subject, "command", return_value=json.dumps(bad)):
                    with self.assertRaises(subject.NotReady):
                        subject.read_status("default")

    def test_no_enable_for_masked_or_overridden_unit(self):
        standard = {
            "LoadState": "loaded", "UnitFileState": "disabled",
            "ActiveState": "active", "SubState": "running",
            "User": "vdr", "Group": "vdr", "DropInPaths": "",
            "FragmentPath": "/usr/lib/systemd/system/" + subject.UNIT,
            "ExecStart": "{ path=" + subject.AGENT_BIN + " ; argv[]=" +
                         subject.AGENT_BIN + " --config " + str(subject.CONFIG) + " }"}
        with (
            patch.object(subject, "properties", return_value=standard),
            patch.object(subject, "read_config", return_value="default"),
            patch.object(subject, "check_identity",
                         return_value=("agt_existing", "default")),
            patch.object(subject, "read_status", return_value="agt_existing"),
        ):
            self.assertEqual(subject.preflight(),
                             ("disabled", "agt_existing", "default"))
            for change in [
                {"UnitFileState": "masked"},
                {"DropInPaths": "/etc/systemd/system/override.conf"},
                {"ActiveState": "inactive"},
                {"User": "root"}
            ]:
                with patch.object(subject, "properties",
                                  return_value=dict(standard, **change)):
                    with self.assertRaises(subject.NotReady):
                        subject.preflight()


    def test_only_reviewed_media_path_override_is_compatible_with_first_run(self):
        path = subject.MEDIA_DROPINS[0]
        for valid in ("[Service]\nReadWritePaths=-/data/tv\n",
                      "[Service]\nReadWritePaths=/data/tv\nReadWritePaths=/data/import\n",
                      '[Service]\nReadWritePaths="/srv/Media Files"\n'):
            with patch.object(subject, "read_root_owned_media_dropin", return_value=valid):
                self.assertTrue(subject.reviewed_media_dropins({"DropInPaths": path}))
        for invalid in ("[Service]\nReadWritePaths=/\n",
                        "[Service]\nReadWritePaths=/data/../etc\n",
                        "[Service]\nReadWritePaths=/data/tv\nUser=root\n",
                        "[Service]\nReadWritePaths=/data/tv\nExecStart=/bin/sh\n",
                        "[Service]\nReadWritePaths=\n",
                        "[Service]\nReadWritePaths=/data/%n\n",
                        "[Service]\nReadWritePaths=/data/tv /etc\n"):
            with patch.object(subject, "read_root_owned_media_dropin", return_value=invalid):
                self.assertFalse(subject.reviewed_media_dropins({"DropInPaths": path}))
        self.assertFalse(subject.reviewed_media_dropins(
            {"DropInPaths": path + " /etc/systemd/system/custom.conf"}))
        with patch.object(subject, "read_root_owned_media_dropin",
                          side_effect=subject.NotReady("unsafe owner")):
            self.assertFalse(subject.reviewed_media_dropins({"DropInPaths": path}))
        standard = {
            "LoadState": "loaded", "UnitFileState": "disabled",
            "ActiveState": "active", "SubState": "running",
            "User": "vdr", "Group": "vdr", "DropInPaths": path,
            "FragmentPath": "/usr/lib/systemd/system/" + subject.UNIT,
            "ExecStart": subject.AGENT_BIN + " --config " + str(subject.CONFIG)}
        with (patch.object(subject, "properties", return_value=standard),
              patch.object(subject, "read_root_owned_media_dropin",
                           return_value="[Service]\nReadWritePaths=-/data/tv\n"),
              patch.object(subject, "read_config", return_value="default"),
              patch.object(subject, "check_identity", return_value=("agt_existing", "default")),
              patch.object(subject, "read_status", return_value="agt_existing")):
            self.assertEqual(subject.preflight(), ("disabled", "agt_existing", "default"))

    def test_mld_first_run_status_without_enrollment_or_service_changes(self):
        with tempfile.TemporaryDirectory() as tmp:
            config = Path(tmp) / "agent.conf"
            identity = Path(tmp) / "identity"
            enrollment = Path(tmp) / "enrollment"
            config.write_text("BACKEND_ID=default\n")
            with (
                patch.object(subject, "CONFIG", config),
                patch.object(subject, "IDENTITY", str(identity)),
                patch.object(subject, "ENROLLMENT", str(enrollment)),
                patch.object(subject, "first_run_service_state", return_value="RUNNING"),
                patch.object(subject, "read_config", return_value="default") as read,
                patch.object(subject, "command") as execute,
                patch("sys.argv", ["helper", "--setup-status"]),
                redirect_stdout(io.StringIO()) as output,
            ):
                self.assertEqual(subject.main(), 0)
                self.assertIn("LOCAL_BACKEND_SETUP=ENROLLMENT_REQUIRED",
                              output.getvalue())
                read.assert_called_once()
                execute.assert_not_called()
                self.assertFalse(identity.exists())
                self.assertFalse(enrollment.exists())

                enrollment.write_text("fixture only")
                self.assertEqual(subject.first_run_agent_state(), "ENROLLMENT_PENDING")
                enrollment.unlink()
                identity.write_text("fixture only")
                self.assertEqual(subject.first_run_agent_state(), "IDENTITY_PRESENT")
                identity.unlink()
                with patch.object(subject, "read_config",
                                  side_effect=subject.NotReady("template")):
                    self.assertEqual(subject.first_run_agent_state(),
                                     "CONFIGURATION_REQUIRED")
                config.unlink()
                self.assertEqual(subject.first_run_agent_state(),
                                 "CONFIGURATION_REQUIRED")

    def test_mld_first_run_status_requires_running_vdr_and_daemon(self):
        with patch.object(subject, "first_run_service_state",
                          side_effect=["NOT_RUNNING"]) as status:
            self.assertEqual(subject.first_run_agent_state(), "VDR_UNAVAILABLE")
            status.assert_called_once_with("vdr.service")
        with patch.object(subject, "first_run_service_state",
                          side_effect=["RUNNING", "NOT_RUNNING"]) as status:
            self.assertEqual(subject.first_run_agent_state(), "DAEMON_UNAVAILABLE")
            self.assertEqual(status.call_count, 2)
        with patch.object(subject, "first_run_service_state",
                          side_effect=["RUNNING", "RUNNING", "NOT_INSTALLED"]):
            self.assertEqual(subject.first_run_agent_state(), "AGENT_NOT_INSTALLED")

    def test_prepare_local_enrollment_uses_existing_tool_once(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            state = root / "backend-agent"
            state.mkdir(mode=0o700)
            os.chmod(state, 0o700)
            database = root / "vdr-suite.db"
            database.write_text("fixture")
            enrollment = state / "enrollment"
            identity = state / "identity"
            uid, gid = os.getuid(), os.getgid()
            agent_unit = {
                "LoadState": "loaded", "ActiveState": "inactive",
                "UnitFileState": "disabled", "User": "vdr", "Group": "vdr",
                "DropInPaths": "",
                "ExecStart": subject.AGENT_BIN + " --config " + str(subject.CONFIG)
            }
            invocations = []

            def enroll_tool(argv):
                invocations.append(argv)
                enrollment.write_text("version=1\\nfixture-only")
                os.chmod(enrollment, 0o600)
                return ""

            with (
                patch.object(subject, "DATABASE", str(database)),
                patch.object(subject, "IDENTITY", str(identity)),
                patch.object(subject, "ENROLLMENT", str(enrollment)),
                patch.object(subject, "first_run_agent_state",
                             return_value="ENROLLMENT_REQUIRED"),
                patch.object(subject, "read_config", return_value="default"),
                patch.object(subject, "properties", return_value=agent_unit),
                patch.object(subject.pwd, "getpwnam",
                             return_value=Mock(pw_uid=uid, pw_gid=gid)),
                patch.object(subject.os, "geteuid", return_value=0),
                patch.object(subject.os, "fstat",
                             return_value=Mock(st_mode=stat.S_IFREG | 0o600,
                                               st_nlink=1, st_uid=0)),
                patch.object(subject.os, "fchown") as ownership,
                patch.object(subject, "command", side_effect=enroll_tool),
                patch("sys.argv", ["helper", "--prepare-enrollment"]),
                redirect_stdout(io.StringIO()) as output,
            ):
                self.assertEqual(subject.main(), 0)
                self.assertIn("LOCAL_BACKEND_SETUP=ENROLLMENT_PREPARED",
                              output.getvalue())
                self.assertEqual(invocations, [[
                    subject.ENROLL_BIN, "--database", str(database),
                    "--backend", "default", "--output", str(enrollment)
                ]])
                ownership.assert_called_once()
                self.assertEqual(ownership.call_args.args[1:], (uid, gid))
                self.assertFalse(identity.exists())
                self.assertTrue(enrollment.is_file())
                # Existing state cannot be re-enrolled by retrying the helper.
                self.assertEqual(subject.main(), 1)
                self.assertEqual(len(invocations), 1)

    def test_prepare_local_enrollment_identifies_rejected_unit_property(self):
        # Read-only systemd property classification must not leak the unit's
        # ExecStart, credentials, environment, or attempt registration.
        valid = {
            "LoadState": "loaded", "ActiveState": "inactive",
            "UnitFileState": "disabled", "User": "vdr", "Group": "vdr",
            "DropInPaths": "",
            "ExecStart": subject.AGENT_BIN + " --config " + str(subject.CONFIG),
        }
        mismatches = (
            ("LoadState", "not-found", "load-state"),
            ("ActiveState", "active", "active-state"),
            ("UnitFileState", "static", "unit-file-state"),
            ("User", "root", "service-user"),
            ("Group", "root", "service-group"),
            ("DropInPaths", "/etc/systemd/system/secret.conf", "drop-ins"),
            ("ExecStart", "/usr/sbin/different-agent --config /some/file",
             "agent-executable"),
            ("ExecStart", subject.AGENT_BIN + " --other hidden-token",
             "agent-config-argument"),
        )
        with (
            patch.object(subject.os, "geteuid", return_value=0),
            patch.object(subject, "first_run_agent_state",
                         return_value="ENROLLMENT_REQUIRED"),
            patch.object(subject, "read_config", return_value="default"),
            patch.object(subject, "command") as execute,
        ):
            for key, value, failure in mismatches:
                with self.subTest(field=key, value=failure), (
                    patch.object(subject, "properties",
                                 return_value=dict(valid, **{key: value}))
                ):
                    with self.assertRaises(subject.NotReady) as context:
                        subject.prepare_local_enrollment()
                    self.assertEqual(
                        str(context.exception),
                        "installed Agent service is not ready for initial setup: "
                        + failure,
                    )
                    self.assertNotIn("hidden-token", str(context.exception))
                    self.assertNotIn("secret.conf", str(context.exception))
            execute.assert_not_called()

    def test_prepare_local_enrollment_refuses_non_root_and_setup_error(self):
        with (
            patch.object(subject.os, "geteuid", return_value=1000),
            patch.object(subject, "first_run_agent_state") as state,
            patch.object(subject, "command") as execute,
        ):
            with self.assertRaises(subject.NotReady):
                subject.prepare_local_enrollment()
            state.assert_not_called()
            execute.assert_not_called()
        with (
            patch.object(subject.os, "geteuid", return_value=0),
            patch.object(subject, "first_run_agent_state",
                         return_value="IDENTITY_PRESENT"),
            patch.object(subject, "command") as execute,
        ):
            with self.assertRaises(subject.NotReady):
                subject.prepare_local_enrollment()
            execute.assert_not_called()

    def test_local_activation_starts_once_checks_channels_and_enables_boot(self):
        with tempfile.TemporaryDirectory() as tmp:
            enrollment = Path(tmp) / "enrollment"
            enrollment.write_text("fixture-only")
            os.chmod(enrollment, 0o600)
            vdr_uid = os.stat(enrollment).st_uid
            current_unit = {
                "LoadState": "loaded", "ActiveState": "inactive",
                "UnitFileState": "disabled", "User": "vdr", "Group": "vdr",
                "DropInPaths": "",
                "FragmentPath": "/usr/lib/systemd/system/" + subject.UNIT,
                "ExecStart": subject.AGENT_BIN + " --config " + str(subject.CONFIG)
            }
            calls = []

            def systemctl(argv):
                calls.append(argv)
                if argv[:2] == ["systemctl", "is-enabled"]:
                    return "enabled"
                if argv[:2] == ["systemctl", "is-active"]:
                    return "active"
                return ""

            with (
                patch.object(subject.os, "geteuid", return_value=0),
                patch.object(subject, "first_run_agent_state",
                             return_value="ENROLLMENT_PENDING"),
                patch.object(subject, "read_config", return_value="default"),
                patch.object(subject, "properties", return_value=current_unit),
                patch.object(subject, "channel_observation_source") as channels,
                patch.object(subject, "ENROLLMENT", str(enrollment)),
                patch.object(subject, "IDENTITY", str(Path(tmp) / "identity")),
                patch.object(subject.pwd, "getpwnam",
                             return_value=Mock(pw_uid=vdr_uid)),
                patch.object(subject, "preflight", side_effect=[
                    ("disabled", "agt_first", "default"),
                    ("disabled", "agt_first", "default")]),
                patch.object(subject, "check_channel_observation") as observation,
                patch.object(subject, "command", side_effect=systemctl),
                patch("sys.argv", ["helper", "--activate-local"]),
                redirect_stdout(io.StringIO()) as output,
            ):
                self.assertEqual(subject.main(), 0)
                self.assertIn("LOCAL_BACKEND_SETUP=READY", output.getvalue())
                self.assertEqual(calls, [
                    ["systemctl", "start", subject.UNIT],
                    ["systemctl", "enable", subject.UNIT],
                    ["systemctl", "is-enabled", subject.UNIT],
                    ["systemctl", "is-active", subject.UNIT]
                ])
                channels.assert_called_once()
                self.assertEqual(observation.call_count, 2)
                observation.assert_any_call("default", "agt_first")

    def test_local_activation_resumes_running_agent_without_start_or_reenrollment(self):
        # The MLD failure leaves the protected enrollment file present while
        # the reviewed Agent is active. A safe retry must not start or enroll
        # a second time; it can only enable boot after authenticated readback.
        with tempfile.TemporaryDirectory() as tmp:
            enrollment = Path(tmp) / "enrollment"
            enrollment.write_text("fixture-only")
            os.chmod(enrollment, 0o600)
            agent_unit = {
                "LoadState": "loaded", "ActiveState": "active",
                "SubState": "running", "UnitFileState": "disabled",
                "User": "vdr", "Group": "vdr", "DropInPaths": "",
                "FragmentPath": "/usr/lib/systemd/system/" + subject.UNIT,
                "ExecStart": subject.AGENT_BIN + " --config " + str(subject.CONFIG)
            }
            calls = []
            def systemctl(argv):
                calls.append(argv)
                if argv[:2] == ["systemctl", "is-enabled"]:
                    return "enabled"
                if argv[:2] == ["systemctl", "is-active"]:
                    return "active"
                return ""
            with (
                patch.object(subject.os, "geteuid", return_value=0),
                patch.object(subject, "first_run_agent_state",
                             return_value="ENROLLMENT_PENDING"),
                patch.object(subject, "read_config", return_value="default"),
                patch.object(subject, "properties", return_value=agent_unit),
                patch.object(subject, "channel_observation_source"),
                patch.object(subject, "ENROLLMENT", str(enrollment)),
                patch.object(subject, "IDENTITY", str(Path(tmp) / "identity")),
                patch.object(subject.pwd, "getpwnam",
                             return_value=Mock(pw_uid=enrollment.stat().st_uid)),
                patch.object(subject, "preflight", return_value=(
                    "disabled", "agt_first", "default")),
                patch.object(subject, "check_channel_observation"),
                patch.object(subject, "command", side_effect=systemctl),
            ):
                self.assertEqual(subject.activate_local_agent(), "READY")
                self.assertEqual(calls, [
                    ["systemctl", "enable", subject.UNIT],
                    ["systemctl", "is-enabled", subject.UNIT],
                    ["systemctl", "is-active", subject.UNIT],
                ])
                self.assertFalse(any(call[:2] == ["systemctl", "start"]
                                     for call in calls))
                self.assertTrue(enrollment.exists())

                # An active unit without the reviewed 'running' substate
                # must still be rejected without any service mutation.
                agent_unit["SubState"] = "exited"
                calls.clear()
                with self.assertRaises(subject.NotReady):
                    subject.activate_local_agent()
                self.assertEqual(calls, [])

    def test_local_activation_refuses_unconfigured_channels_before_start(self):
        with tempfile.TemporaryDirectory() as tmp:
            enrollment = Path(tmp) / "enrollment"
            enrollment.write_text("fixture-only")
            os.chmod(enrollment, 0o600)
            service = {
                "LoadState": "loaded", "ActiveState": "inactive",
                "UnitFileState": "disabled", "User": "vdr", "Group": "vdr",
                "DropInPaths": "",
                "FragmentPath": "/usr/lib/systemd/system/" + subject.UNIT,
                "ExecStart": subject.AGENT_BIN + " --config " + str(subject.CONFIG)
            }
            with (
                patch.object(subject.os, "geteuid", return_value=0),
                patch.object(subject, "first_run_agent_state",
                             return_value="ENROLLMENT_PENDING"),
                patch.object(subject, "read_config", return_value="default"),
                patch.object(subject, "properties", return_value=service),
                patch.object(subject, "channel_observation_source",
                             side_effect=subject.NotReady("Channel observation is not configured")),
                patch.object(subject, "command") as execute,
            ):
                with self.assertRaises(subject.NotReady):
                    subject.activate_local_agent()
                execute.assert_not_called()

    def test_local_channel_readback_requires_fresh_matching_cursor(self):
        now = int(time.time())
        good = {
            "present": True, "backendId": "default", "agentId": "agt_first",
            "backendGeneration": 12,
            "channelObservation": {
                "present": True, "backendGeneration": 12,
                "snapshotGeneration": 1, "producerSequence": 4,
                "resourceRevision": "channels-v1", "factCount": 35,
                "acceptedAt": now - 3
            }
        }
        with patch.object(subject, "command", return_value=json.dumps(good)):
            subject.check_channel_observation("default", "agt_first")
        for item in [
            dict(good, agentId="agt_wrong"),
            dict(good, channelObservation=dict(good["channelObservation"],
                                               present=False)),
            dict(good, channelObservation=dict(good["channelObservation"],
                                               backendGeneration=11)),
            dict(good, channelObservation=dict(good["channelObservation"],
                                               acceptedAt=now - 10000))
        ]:
            with patch.object(subject, "command", return_value=json.dumps(item)):
                with self.assertRaises(subject.NotReady):
                    subject.check_channel_observation("default", "agt_first")

    def test_local_channel_source_requires_declared_adapter_and_file(self):
        with tempfile.TemporaryDirectory() as tmp:
            config = Path(tmp) / "agent.conf"
            channels = Path(tmp) / "channels.conf"
            channels.write_text("fixture")
            config.write_text("ADAPTERS=\nOBSERVATION_DOMAINS=backend-health\n"
                              f"CHANNELS_CONF_PATH={channels}\n")
            with self.assertRaises(subject.NotReady):
                subject.channel_observation_source(config)
            config.write_text(
                "ADAPTERS=channels-conf\nOBSERVATION_DOMAINS=backend-health,channels\n"
                f"CHANNELS_CONF_PATH={channels}\n")
            self.assertEqual(subject.channel_observation_source(config), channels)
            # MLD channels.conf may be a symlink to a selected channel set.
            selected = Path(tmp) / "selected.conf"
            channels.rename(selected)
            channels.symlink_to(selected)
            self.assertEqual(subject.channel_observation_source(config), channels)
            selected.unlink()
            with self.assertRaises(subject.NotReady):
                subject.channel_observation_source(config)

    def test_fresh_local_providers_seeded_once_and_repeat_safe(self):
        current = {"--live-provider-ownership-status": False,
                   "--timer-provider-ownership-status": False}
        writes = []

        def execute(argv):
            self.assertEqual(argv[:5], [
                subject.COMMAND_ADMIN_BIN, "--database", subject.DATABASE,
                "--backend", "default"])
            action = argv[-1]
            if action in current:
                return json.dumps({"present": current[action],
                                   "active": current[action]})
            writes.append(action)
            if action == "--set-live-owner":
                current["--live-provider-ownership-status"] = True
            elif action == "--set-timer-create-owner":
                current["--timer-provider-ownership-status"] = True
            else:
                self.fail("unexpected provider owner command")
            return '{"accepted":true}'

        with patch.object(subject, "command", side_effect=execute):
            subject.initialize_fresh_local_provider_ownership("default")
            subject.initialize_fresh_local_provider_ownership("default")
        self.assertEqual(writes, ["--set-live-owner", "--set-timer-create-owner"])

    def test_fresh_local_providers_preserve_inactive_and_custom(self):
        calls = []

        def execute(argv):
            calls.append(argv[-1])
            if argv[-1] == "--live-provider-ownership-status":
                return '{"present":true,"active":false,"providerId":"custom"}'
            if argv[-1] == "--timer-provider-ownership-status":
                return '{"present":true,"active":true,"providerId":"custom"}'
            self.fail("existing owner must never be overwritten")

        with patch.object(subject, "command", side_effect=execute):
            subject.initialize_fresh_local_provider_ownership("default")
        self.assertEqual(calls, ["--live-provider-ownership-status",
                                 "--timer-provider-ownership-status"])

    def test_fresh_local_provider_rejects_invalid_status(self):
        with patch.object(subject, "command",
                          return_value='{"present":"false"}') as execute:
            with self.assertRaises(subject.NotReady):
                subject.initialize_fresh_local_provider_ownership("default")
        self.assertEqual(execute.call_count, 1)

    def test_fresh_local_provider_requires_accepted_write(self):
        def execute(argv):
            if argv[-1] == "--live-provider-ownership-status":
                return '{"present":false,"active":false}'
            return '{"accepted":false}'
        with patch.object(subject, "command", side_effect=execute) as calls:
            with self.assertRaises(subject.NotReady):
                subject.initialize_fresh_local_provider_ownership("default")
        self.assertEqual(calls.call_count, 2)

    def test_installer_onboard_prepares_once_then_activates(self):
        with (
            patch.object(subject.os, "geteuid", return_value=0),
            patch.object(subject, "first_run_agent_state",
                         return_value="ENROLLMENT_REQUIRED"),
            patch.object(subject, "read_config", return_value="default"),
            patch.object(subject, "channel_observation_source") as channels,
            patch.object(subject, "apply_native_media_policy") as apply,
            patch.object(subject, "prepare_local_enrollment") as prepare,
            patch.object(subject, "initialize_fresh_local_provider_ownership") as owners,
            patch.object(subject, "activate_local_agent",
                         return_value="READY") as activate,
            patch("sys.argv", ["helper", "--installer-onboard"]),
            redirect_stdout(io.StringIO()) as output,
        ):
            self.assertEqual(subject.main(), 0)
            self.assertIn("LOCAL_BACKEND_SETUP=READY", output.getvalue())
            channels.assert_called_once()
            apply.assert_called_once_with()
            prepare.assert_called_once()
            owners.assert_called_once_with("default")
            activate.assert_called_once()

    def test_installer_onboard_pending_never_registers_twice(self):
        with (
            patch.object(subject.os, "geteuid", return_value=0),
            patch.object(subject, "first_run_agent_state",
                         return_value="ENROLLMENT_PENDING"),
            patch.object(subject, "read_config", return_value="default"),
            patch.object(subject, "channel_observation_source"),
            patch.object(subject, "prepare_local_enrollment") as prepare,
            patch.object(subject, "initialize_fresh_local_provider_ownership") as owners,
            patch.object(subject, "activate_local_agent",
                         return_value="READY") as activate,
        ):
            self.assertEqual(subject.installer_onboard_local(), "READY")
            prepare.assert_not_called()
            owners.assert_called_once_with("default")
            activate.assert_called_once()

    def test_installer_onboard_existing_identity_is_readback_only(self):
        calls = []
        def systemctl(argv):
            calls.append(argv)
            if argv[:2] == ["systemctl", "is-enabled"]:
                return "enabled"
            if argv[:2] == ["systemctl", "is-active"]:
                return "active"
            return ""
        unit = {
            "LoadState": "loaded", "ActiveState": "active",
            "UnitFileState": "enabled", "User": "vdr", "Group": "vdr",
            "DropInPaths": "",
            "FragmentPath": "/usr/lib/systemd/system/" + subject.UNIT,
            "ExecStart": subject.AGENT_BIN + " --config " + str(subject.CONFIG)
        }
        with (
            patch.object(subject.os, "geteuid", return_value=0),
            patch.object(subject, "first_run_agent_state",
                         return_value="IDENTITY_PRESENT"),
            patch.object(subject, "read_config", return_value="default"),
            patch.object(subject, "channel_observation_source"),
            patch.object(subject, "apply_native_media_policy"),
            patch.object(subject, "properties", return_value=unit),
            patch.object(subject, "check_identity",
                         return_value=("agt_existing", "default")),
            patch.object(subject, "prepare_local_enrollment") as prepare,
            patch.object(subject, "activate_local_agent") as activate,
            patch.object(subject, "preflight",
                         return_value=("enabled", "agt_existing", "default")),
            patch.object(subject, "check_channel_observation") as observe,
            # Media discovery has its own tests and may query the host VDR.
            patch.object(subject, "reconcile_media_paths") as media,
            patch.object(subject, "command", side_effect=systemctl),
        ):
            self.assertEqual(subject.installer_onboard_local(), "READY")
            prepare.assert_not_called()
            activate.assert_not_called()
            observe.assert_called_once_with("default", "agt_existing")
            media.assert_called_once_with()
            self.assertEqual(calls, [
                ["systemctl", "is-enabled", subject.UNIT],
                ["systemctl", "is-active", subject.UNIT]
            ])

    def test_installer_onboard_resumes_consumed_enrollment_after_power_loss(self):
        # Enrollment was consumed and the identity stored, but the service
        # was stopped before the first Channel observation and boot enable.
        unit = {
            "LoadState": "loaded", "ActiveState": "inactive",
            "UnitFileState": "disabled", "User": "vdr", "Group": "vdr",
            "DropInPaths": "",
            "FragmentPath": "/lib/systemd/system/" + subject.UNIT,
            "ExecStart": subject.AGENT_BIN + " --config " + str(subject.CONFIG)
        }
        calls = []
        def execute(argv):
            calls.append(argv)
            if argv[:2] == ["systemctl", "is-enabled"]:
                return "enabled"
            if argv[:2] == ["systemctl", "is-active"]:
                return "active"
            return ""
        with (
            patch.object(subject.os, "geteuid", return_value=0),
            patch.object(subject, "first_run_agent_state",
                         return_value="IDENTITY_PRESENT"),
            patch.object(subject, "read_config", return_value="default"),
            patch.object(subject, "channel_observation_source"),
            patch.object(subject, "apply_native_media_policy"),
            patch.object(subject, "properties", return_value=unit),
            patch.object(subject, "check_identity",
                         return_value=("agt_original", "default")),
            patch.object(subject, "prepare_local_enrollment") as enroll,
            patch.object(subject, "activate_local_agent") as activate,
            patch.object(subject, "preflight",
                         return_value=("disabled", "agt_original", "default")) as live,
            patch.object(subject, "check_channel_observation") as channels,
            # Media discovery has its own tests and may query the host VDR.
            patch.object(subject, "reconcile_media_paths") as media,
            patch.object(subject, "command", side_effect=execute),
        ):
            self.assertEqual(subject.installer_onboard_local(), "READY")
            enroll.assert_not_called()
            activate.assert_not_called()
            self.assertEqual(live.call_count, 2)
            self.assertEqual(channels.call_count, 2)
            media.assert_called_once_with()
            self.assertEqual(calls, [
                ["systemctl", "start", subject.UNIT],
                ["systemctl", "enable", subject.UNIT],
                ["systemctl", "is-enabled", subject.UNIT],
                ["systemctl", "is-active", subject.UNIT]
            ])

    def test_installer_onboard_refuses_unreviewed_identity_unit(self):
        unit = {
            "LoadState": "loaded", "ActiveState": "inactive",
            "UnitFileState": "disabled", "User": "root", "Group": "root",
            "DropInPaths": "",
            "FragmentPath": "/usr/lib/systemd/system/" + subject.UNIT,
            "ExecStart": subject.AGENT_BIN + " --config " + str(subject.CONFIG)
        }
        with (
            patch.object(subject.os, "geteuid", return_value=0),
            patch.object(subject, "first_run_agent_state",
                         return_value="IDENTITY_PRESENT"),
            patch.object(subject, "read_config", return_value="default"),
            patch.object(subject, "channel_observation_source"),
            patch.object(subject, "properties", return_value=unit),
            patch.object(subject, "command") as command,
            patch.object(subject, "prepare_local_enrollment") as enroll,
        ):
            with self.assertRaises(subject.NotReady):
                subject.installer_onboard_local()
            command.assert_not_called()
            enroll.assert_not_called()

    def test_installer_onboard_requires_channels_and_local_topology(self):
        with (
            patch.object(subject.os, "geteuid", return_value=0),
            patch.object(subject, "first_run_agent_state",
                         return_value="ENROLLMENT_REQUIRED"),
            patch.object(subject, "read_config", return_value="default"),
            patch.object(subject, "channel_observation_source",
                         side_effect=subject.NotReady("not configured")),
            patch.object(subject, "prepare_local_enrollment") as prepare,
        ):
            with self.assertRaises(subject.NotReady):
                subject.installer_onboard_local()
            prepare.assert_not_called()
        with (
            patch.object(subject.os, "geteuid", return_value=0),
            patch.object(subject, "first_run_agent_state",
                         return_value="VDR_UNAVAILABLE"),
            patch.object(subject, "prepare_local_enrollment") as prepare,
        ):
            with self.assertRaises(subject.NotReady):
                subject.installer_onboard_local()
            prepare.assert_not_called()
        with (
            patch.object(subject.os, "geteuid", return_value=1001),
            patch.object(subject, "first_run_agent_state") as state,
        ):
            with self.assertRaises(subject.NotReady):
                subject.installer_onboard_local()
            state.assert_not_called()

    def test_package_stages_post_enrollment_helper_without_auto_start(self):
        root = SOURCE.parents[1]
        make = (root / "mk/install.mk").read_text(encoding="utf-8")
        manifest = (root / "debian/vdr-suite-backend-agent.install").read_text(
            encoding="utf-8").splitlines()
        rules = (root / "debian/rules").read_text(encoding="utf-8")
        control = (root / "debian/control").read_text(encoding="utf-8")
        self.assertIn("dh_installsystemd --no-enable --no-start", rules)
        self.assertIn("tools/vdr_suite_backend_agent_autostart.py", make)
        self.assertIn("usr/sbin/vdr-suite-backend-agent-autostart", manifest)
        self.assertIn("usr/share/man/man8/vdr-suite-backend-agent-autostart.8",
                      manifest)
        self.assertIn("Depends: ${shlibs:Depends}, ${misc:Depends}, python3",
                      control)
        self.assertTrue((root / "docs/man/man8/vdr-suite-backend-agent-autostart.8")
                        .is_file())


    def test_auto_first_run_preserves_existing_identity_service_policy(self):
        with (
            patch.object(subject.os, "geteuid", return_value=0),
            patch.object(subject, "first_run_agent_state",
                         return_value="IDENTITY_PRESENT"),
            patch.object(subject, "configure_local_first_run") as config,
            patch.object(subject, "installer_onboard_local") as onboard,
            patch.object(subject, "apply_native_media_policy") as apply,
        ):
            self.assertEqual(subject.automatic_first_run(), "ALREADY_CONFIGURED")
            apply.assert_called_once_with()
            config.assert_not_called()
            onboard.assert_not_called()

    def test_automatic_first_run_configures_fresh_package_and_enrolls_once(self):
        with (
            patch.object(subject.os, "geteuid", return_value=0),
            patch.object(subject, "first_run_agent_state",
                         side_effect=("CONFIGURATION_REQUIRED", "ENROLLMENT_REQUIRED")),
            patch.object(subject, "configure_local_first_run", return_value=True) as setup,
            patch.object(subject, "read_config", return_value="default"),
            patch.object(subject, "channel_observation_source") as channels,
            patch.object(subject, "installer_onboard_local",
                         return_value="READY") as onboard,
        ):
            self.assertEqual(subject.automatic_first_run(), "READY")
            setup.assert_called_once_with()
            channels.assert_called_once_with()
            onboard.assert_called_once_with()

    def test_runtime_config_is_idempotent_and_never_reenrolls_existing_identity(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            config = root / "backend-agent.conf"
            channels = root / "channels.conf"
            channels.write_text("fixture channels")
            identity = root / "identity"
            enrollment = root / "enrollment"
            config.write_text(
                "CONTROL_PLANE_URL=https://control-plane.example.invalid\n"
                "BACKEND_ID=default\n"
                "IDENTITY_PATH=" + str(identity) + "\n"
                "ENROLLMENT_PATH=" + str(enrollment) + "\n"
                "ADAPTERS=\n"
                "OBSERVATION_DOMAINS=backend-health\n"
                "CHANNELS_CONF_PATH=\n")
            with (
                patch.object(subject, "CONFIG", config),
                patch.object(subject, "IDENTITY", str(identity)),
                patch.object(subject, "ENROLLMENT", str(enrollment)),
                patch.object(subject, "DEFAULT_CHANNEL_SOURCES", (str(channels),)),
                patch.object(subject.os, "geteuid", return_value=0),
            ):
                # This test uses fixture identity paths, so validation is
                # represented by the already tested read_config() contract.
                with patch.object(subject, "read_config", return_value="default"):
                    self.assertTrue(subject.configure_local_first_run())
                    content = config.read_text()
                    self.assertIn("CONTROL_PLANE_URL=http://127.0.0.1:18080", content)
                    self.assertIn("ADAPTERS=channels-conf", content)
                    self.assertIn("OBSERVATION_DOMAINS=backend-health,channels", content)
                    self.assertIn("CHANNELS_CONF_PATH=" + str(channels), content)
                    self.assertFalse(subject.configure_local_first_run())
                    identity.write_text("fixture existing identity")
                    self.assertFalse(subject.configure_local_first_run())
                    self.assertEqual(config.read_text(), content)

    def test_automatic_first_run_defers_without_touching_existing_system(self):
        for state in ("VDR_UNAVAILABLE", "DAEMON_UNAVAILABLE",
                      "AGENT_NOT_INSTALLED", "CONFIGURATION_REQUIRED",
                      "UNEXPECTED_AGENT_STATE"):
            with self.subTest(state=state):
                with (
                    patch.object(subject.os, "geteuid", return_value=0),
                    patch.object(subject, "first_run_agent_state", return_value=state),
                    patch.object(subject, "installer_onboard_local") as onboard,
                    patch.object(subject, "configure_local_first_run",
                                 side_effect=subject.NotReady("not configured")) as configure,
                    patch.object(subject, "command") as execute,
                ):
                    self.assertEqual(subject.automatic_first_run(), "DEFERRED_" + state)
                    if state == "CONFIGURATION_REQUIRED":
                        configure.assert_called_once_with()
                    else:
                        configure.assert_not_called()
                    onboard.assert_not_called()
                    execute.assert_not_called()

    def test_automatic_first_run_deferred_on_missing_channels(self):
        with (
            patch.object(subject.os, "geteuid", return_value=0),
            patch.object(subject, "first_run_agent_state",
                         return_value="ENROLLMENT_REQUIRED"),
            patch.object(subject, "read_config", return_value="default"),
            patch.object(subject, "channel_observation_source",
                         side_effect=subject.NotReady("not configured")),
            patch.object(subject, "installer_onboard_local") as onboard,
        ):
            self.assertEqual(subject.automatic_first_run(),
                             "DEFERRED_CONFIGURATION_REQUIRED")
            onboard.assert_not_called()

    def test_automatic_first_run_uses_same_existing_onboard_path(self):
        with (
            patch.object(subject.os, "geteuid", return_value=0),
            patch.object(subject, "first_run_agent_state",
                         return_value="ENROLLMENT_PENDING"),
            patch.object(subject, "read_config", return_value="default"),
            patch.object(subject, "channel_observation_source"),
            patch.object(subject, "installer_onboard_local",
                         return_value="READY") as onboard,
            patch("sys.argv", ["helper", "--auto-first-run"]),
            redirect_stdout(io.StringIO()) as output,
        ):
            self.assertEqual(subject.main(), 0)
            self.assertIn("LOCAL_BACKEND_SETUP=READY", output.getvalue())
            onboard.assert_called_once_with()

    def test_local_daemon_origin_match_is_exact_and_read_only(self):
        with tempfile.TemporaryDirectory() as temporary:
            config = Path(temporary) / "backend-agent.conf"
            with patch.object(subject, "CONFIG", config):
                self.assertFalse(subject.local_control_plane_configured())
                config.write_text("CONTROL_PLANE_URL=http://127.0.0.1:18080\n")
                self.assertTrue(subject.local_control_plane_configured())
                for value in ("http://127.0.0.1:18080/",
                              "http://localhost:18080",
                              "https://remote.example.test"):
                    config.write_text("CONTROL_PLANE_URL=" + value + "\n")
                    self.assertFalse(subject.local_control_plane_configured())

    def test_first_run_waits_for_local_daemon_listener_before_enrollment(self):
        with (
            patch.object(subject.os, "geteuid", return_value=0),
            patch.object(subject, "first_run_agent_state",
                         return_value="ENROLLMENT_REQUIRED"),
            patch.object(subject, "read_config", return_value="default"),
            patch.object(subject, "channel_observation_source"),
            patch.object(subject, "local_control_plane_configured",
                         return_value=True),
            patch.object(subject, "wait_for_local_daemon_listener",
                         return_value=False) as listener,
            patch.object(subject, "installer_onboard_local") as onboard,
        ):
            self.assertEqual(subject.automatic_first_run(),
                             "DEFERRED_DAEMON_UNAVAILABLE")
            listener.assert_called_once_with()
            onboard.assert_not_called()

        with (
            patch.object(subject.os, "geteuid", return_value=0),
            patch.object(subject, "first_run_agent_state",
                         return_value="ENROLLMENT_PENDING"),
            patch.object(subject, "read_config", return_value="default"),
            patch.object(subject, "channel_observation_source"),
            patch.object(subject, "local_control_plane_configured",
                         return_value=True),
            patch.object(subject, "wait_for_local_daemon_listener",
                         return_value=True),
            patch.object(subject, "installer_onboard_local",
                         return_value="READY") as onboard,
        ):
            self.assertEqual(subject.automatic_first_run(), "READY")
            onboard.assert_called_once_with()

    def test_local_daemon_listener_poll_is_bounded(self):
        with (
            patch.object(subject.socket, "create_connection",
                         side_effect=OSError("unavailable")) as connect,
            patch.object(subject.time, "sleep") as sleep,
        ):
            self.assertFalse(subject.wait_for_local_daemon_listener(attempts=2))
            self.assertEqual(connect.call_count, 3)
            self.assertEqual(sleep.call_count, 2)
            connect.assert_called_with(("127.0.0.1", 18080), timeout=1)
        with patch.object(subject.socket, "create_connection") as connect:
            self.assertTrue(subject.wait_for_local_daemon_listener(attempts=2))
            connect.assert_called_once_with(("127.0.0.1", 18080), timeout=1)

    def test_automatic_first_run_does_not_run_unprivileged(self):
        with (
            patch.object(subject.os, "geteuid", return_value=1000),
            patch.object(subject, "first_run_agent_state") as detect,
            patch.object(subject, "installer_onboard_local") as onboard,
        ):
            with self.assertRaises(subject.NotReady):
                subject.automatic_first_run()
            detect.assert_not_called()
            onboard.assert_not_called()


class RegisteredSourceNamespaceTest(unittest.TestCase):
    """Saved, freely named sources that the service can already write."""

    def setUp(self):
        temporary = tempfile.TemporaryDirectory(dir=Path.cwd())
        self.addCleanup(temporary.cleanup)
        self.base = Path(temporary.name).resolve()
        grants = patch.object(subject, "MEDIA_ACL_GRANTS",
                              self.base / "media-acl-grants.json")
        grants.start()
        self.addCleanup(grants.stop)
        self.video = self.base / "tv"
        self.source = self.base / "Meine-Filme"
        self.video.mkdir()
        self.source.mkdir()

    def check(self, path, writable=True, trees=()):
        with patch.object(subject, "native_account_writable",
                               return_value=writable), \
             patch.object(subject, "UNGRANTABLE_SOURCE_TREES",
                               tuple(map(Path, trees))), \
             patch.object(subject.os, "setxattr") as acl, \
             patch.object(subject.os, "chmod") as mode:
            result = subject.registered_source_writable(
                str(path), str(self.video), object())
        acl.assert_not_called()
        mode.assert_not_called()
        return result

    def test_only_already_writable_registered_directory(self):
        self.assertTrue(self.check(self.source))
        self.assertFalse(self.check(self.source, writable=False))
        self.assertFalse(self.check(self.base / "missing"))

    def test_recording_overlap_and_symlinks_are_refused(self):
        self.assertFalse(self.check(self.video))
        self.assertFalse(self.check(self.base))
        (self.video / "inner").mkdir()
        self.assertFalse(self.check(self.video / "inner"))
        link = self.base / "link"
        link.symlink_to(self.source)
        self.assertFalse(self.check(link))

    def test_system_and_state_trees_and_shallow_paths_are_refused(self):
        with patch.object(subject, "native_account_writable",
                               return_value=True):
            for name in ("/data", "/etc/vdr", "/var/lib/vdr", "/var/lib",
                         "/var/lib/vdr-suite/backend-agent", "/usr/share"):
                self.assertFalse(subject.registered_source_writable(
                    name, str(self.video), object()), name)
        self.assertFalse(self.check(self.source, trees=(self.base,)))

    def test_reconciliation_publishes_only_the_registered_source(self):
        account = Mock(pw_uid=42, pw_gid=42, pw_name="vdr")
        unit = dict(User="vdr", Group="vdr", DropInPaths="",
                    FragmentPath="/usr/lib/systemd/system/" + subject.UNIT,
                    ExecStart=subject.AGENT_BIN + " --config " + str(subject.CONFIG))
        rows = "default\tlocal-media-import\t/mnt/disk/Meine-Filme\t/srv/vdr/tv\t*\tA\n"
        ledger = self.base / "inventory"
        ledger.write_text(rows)
        with patch.dict(os.environ, {}, clear=True), ExitStack() as stack:
            for name, value in (("MEDIA_LOCK", ledger), ("MEDIA_LEDGER", ledger),
                                ("MEDIA_LOCAL", self.base / "local"),
                                ("MEDIA_VENDOR", self.base / "vendor")):
                stack.enter_context(patch.object(subject, name, value))
            for name, value in (
                    ("read_config", "default"), ("properties", unit),
                    ("read_root_owned_media_dropin", rows),
                    ("native_recording_root", ("/srv/vdr/tv", False)),
                    ("verified_native_recording_root", "/srv/vdr/tv"),
                    ("prepare_native_recording_namespace", True),
                    ("automatic_source_writable", False),
                    ("automatic_native_source_acl", False),
                    ("native_account_writable", True)):
                stack.enter_context(patch.object(subject, name, return_value=value))
            stack.enter_context(patch.object(
                subject, "media_directory",
                side_effect=lambda path, **kw: os.open(self.base, os.O_RDONLY)))
            stack.enter_context(patch.object(subject.pwd, "getpwnam", return_value=account))
            stack.enter_context(patch.object(subject.os, "fstat", return_value=Mock(
                st_uid=0, st_mode=stat.S_IFREG | 0o644)))
            sync = stack.enter_context(patch.object(subject, "sync_media_namespace"))
            subject.reconcile_media_paths()
        sync.assert_called_once_with({"/srv/vdr/tv", "/mnt/disk/Meine-Filme"})


@unittest.skipUnless(os.geteuid() == 0 and Path("/srv").is_dir(),
                     "needs root for real ownership, ACLs and service user")
class MldSharedDataDirectoryTest(unittest.TestCase):
    """Real tree, ACLs and service user below a 0777 data directory like MLD.
    Only the filesystem UUID is simulated (no udev in test containers)."""

    def setUp(self):
        temporary = tempfile.TemporaryDirectory(dir="/srv")
        self.addCleanup(temporary.cleanup)
        self.base = Path(temporary.name)
        self.base.chmod(0o755)
        self.data = self.base / "data"
        self.video = self.data / "tv"
        self.video.mkdir(parents=True)
        self.data.chmod(0o777)
        self.video.chmod(0o777)
        self.source = self.folder("Eigene Filme \u00c4/Kino")
        self.account = subject.pwd.getpwnam("nobody")
        for name, value in (("MEDIA_ACL_GRANTS", self.base / "grants.json"),
                            ("mld_native_video_layout", lambda: True)):
            patcher = patch.object(subject, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)

    def folder(self, name, film="film.mkv"):
        path = self.data / name
        path.mkdir(parents=True)
        for part in [path] + list(path.parents):
            if part == self.data:
                break
            part.chmod(0o755)
        if film:
            (path / film).write_bytes(b"\x1a\x45\xdf\xa3")
            (path / film).chmod(0o644)
        return path

    def run_grants(self, *sources, video=True, authority=True):
        return subject.mld_data_source_acls(
            [str(p) for p in sources], str(self.video) if video else None,
            self.account, authority)

    def writable(self, path):
        return subject.native_account_writable(str(path), self.account)

    def acl(self, path):
        fd = os.open(path, os.O_RDONLY)
        try:
            return subject.acl_entries(fd)
        finally:
            os.close(fd)

    def test_grant_and_revoke_restores_the_original_permissions(self):
        sub = self.folder("Eigene Filme \u00c4/Kino/SciFi", "Mickey.php")
        other = self.folder("Eigene Filme \u00c4/Kino/Texte", None)
        (other / "a.txt").write_text("x")
        self.assertEqual(self.run_grants(self.source), {str(self.source)})
        self.assertTrue(self.writable(self.source) and self.writable(sub))
        self.assertFalse(self.writable(other))
        self.assertFalse(self.writable(self.source.parent))
        self.assertEqual(self.run_grants(self.source), {str(self.source)})
        self.assertEqual(self.run_grants(), set())  # source removed
        for path in (self.source, sub):
            self.assertIsNone(self.acl(path))
            self.assertEqual(path.stat().st_mode & 0o7777, 0o755)
        self.assertEqual(self.data.stat().st_mode & 0o7777, 0o777)
        self.assertEqual(subject.load_acl_grants(), {})

    def test_nested_sources_keep_a_grant_until_the_last_owner_leaves(self):
        inner = self.folder("Eigene Filme \u00c4/Kino/SciFi")
        self.assertEqual(self.run_grants(self.source, inner),
                         {str(self.source), str(inner)})
        self.assertEqual(self.run_grants(inner), {str(inner)})
        self.assertIsNone(self.acl(self.source))
        self.assertTrue(self.writable(inner))

    def test_foreign_acl_is_never_changed_or_removed(self):
        foreign = (2, 5, 12345)
        raw = subject.directory_acl(None, 0o755, 12345, grant=5)
        os.setxattr(self.source, subject.ACL_KEY, raw)
        self.run_grants(self.source)
        self.run_grants()
        self.assertIn(foreign, self.acl(self.source))
        self.assertFalse(any(e[0] == 2 and e[2] == self.account.pw_uid
                             for e in self.acl(self.source)))
        # A foreign entry for the service account itself stays as it is.
        own = self.folder("Fremd")
        os.setxattr(own, subject.ACL_KEY, subject.directory_acl(
            None, 0o755, self.account.pw_uid, grant=5))
        before = os.getxattr(own, subject.ACL_KEY)
        self.assertEqual(self.run_grants(own), set())
        self.run_grants()
        self.assertEqual(os.getxattr(own, subject.ACL_KEY), before)

    def test_original_extended_acl_is_restored_exactly(self):
        original = subject.acl_bytes([
            (1, 7, 0xffffffff), (2, 5, 12345), (4, 5, 0xffffffff),
            (16, 5, 0xffffffff), (32, 5, 0xffffffff)])
        os.setxattr(self.source, subject.ACL_KEY, original)
        self.assertEqual(self.run_grants(self.source), {str(self.source)})
        self.assertNotEqual(os.getxattr(self.source, subject.ACL_KEY), original)
        self.run_grants()
        self.assertEqual(os.getxattr(self.source, subject.ACL_KEY), original)

    def test_large_grant_record_roundtrip_uses_root_owned_reader(self):
        grants = {f"/data/detail/{index}": {"detail": "x" * 512}
                  for index in range(100)}
        subject.save_acl_grants(grants)
        self.assertGreater(subject.MEDIA_ACL_GRANTS.stat().st_size, 32768)
        self.assertEqual(subject.load_acl_grants(), grants)

    def test_swapped_directory_or_changed_filesystem_gets_nothing(self):
        self.run_grants(self.source)
        parent = self.source.parent
        parent.rename(self.data / "weg")  # anyone may do this in a 0777 /data
        victim = self.folder("Eigene Filme \u00c4/Kino")
        self.assertEqual(self.run_grants(self.source), set())
        self.assertIsNone(self.acl(victim))
        self.assertEqual(self.run_grants(), set())  # revoke cannot identify
        self.assertIsNone(self.acl(victim))
        self.assertTrue(subject.load_acl_grants())  # kept for a later retry
        fresh = self.folder("Neu")
        self.run_grants(fresh)

    def test_links_system_folders_and_missing_authority_are_refused(self):
        etc = self.folder("etc", None)
        (etc / "passwd").write_text("x")
        (etc / "looks-like-video.mkv").write_text("not media")
        link = self.data / "link"
        link.symlink_to(self.source)
        shared = self.folder("offen/Kino")
        shared.parent.chmod(0o777)
        for path in (etc, link, shared, self.data, self.video):
            self.assertEqual(self.run_grants(path), set(), path)
        self.assertEqual(self.run_grants(self.source, authority=False), set())
        self.assertIsNone(self.acl(self.source))

    def test_reconciliation_publishes_quoted_paths_and_revokes(self):
        video, source = str(self.video), str(self.source)
        unit = dict(User="vdr", Group="vdr", DropInPaths="",
                    FragmentPath="/usr/lib/systemd/system/" + subject.UNIT,
                    ExecStart=subject.AGENT_BIN + " --config " + str(subject.CONFIG))
        ledger = self.base / "inventory"
        ledger.write_text(
            f"default\tlocal-media-import\t{source}\t{video}\t*\tKino\n")
        with patch.dict(os.environ, {}, clear=True), ExitStack() as stack:
            for name, value in (("MEDIA_LOCK", ledger), ("MEDIA_LEDGER", ledger),
                                ("MEDIA_LOCAL", self.base / "local"),
                                ("MEDIA_VENDOR", self.base / "vendor")):
                stack.enter_context(patch.object(subject, name, value))
            for name, value in (
                    ("read_config", "default"), ("properties", unit),
                    ("native_recording_root", (video, True)),
                    ("verified_native_recording_root", video)):
                stack.enter_context(patch.object(subject, name, return_value=value))
            stack.enter_context(patch.object(
                subject.pwd, "getpwnam", return_value=self.account))
            sync = stack.enter_context(patch.object(subject, "sync_media_namespace"))
            subject.reconcile_media_paths()
        sync.assert_called_once_with({video, source})
        self.assertTrue(self.writable(self.source))

    def test_drop_in_quotes_names_and_is_accepted_again(self):
        written = []
        with patch.object(subject, "MEDIA_RUNTIME", self.base / "drop.conf"), \
             patch.object(subject, "check_runtime_media_directory"), \
             patch.object(subject, "atomic_media_file",
                          side_effect=lambda p, d: written.append(d)), \
             patch.object(subject, "command", return_value=""):
            subject.sync_media_namespace({"/data/Meine Filme \u00c4 100%"})
        self.assertIn('ReadWritePaths="-/data/Meine Filme \u00c4 100%%"', written[0])
        self.assertTrue(subject.media_paths_only(
            written[0][len(subject.MEDIA_HEADER):]))

class MldGrantProtocolTest(unittest.TestCase):
    """Actual descriptor/ledger flow; emulate DAC because CI may be unprivileged."""

    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.base = Path(temporary.name)
        self.data = self.base / "data"
        self.data.mkdir()
        self.video = self.data / "tv"
        self.video.mkdir()
        self.source = self.data / "Kino"
        self.source.mkdir(mode=0o755)
        (self.source / "film.mkv").write_bytes(b"fixture")
        self.account = subject.pwd.getpwnam("nobody")
        self.acls = {}
        self.record = self.base / "grants.json"
        stack = ExitStack()
        self.addCleanup(stack.close)
        for name, value in (
                ("MEDIA_ACL_GRANTS", self.record),
                ("mld_native_video_layout", lambda: True),
                ("open_below_data", lambda path, data, uid: os.open(
                    path, os.O_DIRECTORY | os.O_NOFOLLOW | os.O_RDONLY)),
                ("read_root_owned_media_dropin", lambda path, **kwargs: path.read_text()),
                ("native_account_access", lambda *args: True),
                ("native_account_writable", self.writable),
                ("acl_entries", self.entries)):
            stack.enter_context(patch.object(subject, name, value))
        self.set_acl = stack.enter_context(patch.object(subject.os, "setxattr",
                                                       side_effect=self.write_acl))

    def entries(self, fd):
        blob = self.acls.get(subject.descriptor_identity(fd))
        return list(subject.struct.iter_unpack("<HHI", blob[4:])) if blob else None

    def write_acl(self, fd, key, blob, flags):
        self.assertEqual(key, subject.ACL_KEY)
        identity = subject.descriptor_identity(fd)
        # The ownership record must exist before the first actual ACL write.
        self.assertTrue(self.record.is_file())
        self.acls[identity] = blob

    def identity(self, path):
        fd = os.open(path, os.O_DIRECTORY | os.O_RDONLY)
        try:
            return subject.descriptor_identity(fd)
        finally:
            os.close(fd)

    def writable(self, path, account):
        identity = self.identity(path)
        blob = self.acls.get(identity, b"")
        return (2, 7, account.pw_uid) in list(
            subject.struct.iter_unpack("<HHI", blob[4:]))

    def run_grants(self, *sources):
        return subject.mld_data_source_acls(
            [str(p) for p in sources], str(self.video), self.account, True)

    def test_unsupported_acl_uses_only_existing_direct_dac_admission(self):
        import errno
        for direct, registered in ((True, False), (False, True), (False, False)):
            with self.subTest(direct=direct, registered=registered):
                output, errors = io.StringIO(), io.StringIO()
                with (patch.object(subject, "open_below_data",
                                   side_effect=OSError(errno.EOPNOTSUPP, "no ACL")),
                      patch.object(subject, "automatic_source_writable", return_value=direct),
                      patch.object(subject, "registered_source_writable", return_value=registered),
                      redirect_stdout(output), redirect_stderr(errors)):
                    self.assertEqual(self.run_grants(self.source),
                                     {str(self.source)} if direct or registered else set())
                self.assertIn("DIRECT_DAC_NO_ACL" if direct or registered else "ACL_UNSUPPORTED",
                              output.getvalue() + errors.getvalue())
                self.assertFalse(self.record.exists())
        self.set_acl.assert_not_called()

    def test_other_acl_errors_do_not_claim_direct_dac(self):
        import errno
        with (patch.object(subject, "open_below_data",
                           side_effect=OSError(errno.EIO, "io")),
              patch.object(subject, "automatic_source_writable") as direct,
              patch.object(subject, "registered_source_writable") as registered):
            self.assertEqual(self.run_grants(self.source), set())
            direct.assert_not_called()
            registered.assert_not_called()
        self.set_acl.assert_not_called()

    def test_descriptor_swap_between_scan_and_grant(self):
        original = subject.video_folders
        def swapped(fd, uid):
            result = original(fd, uid)
            self.source.rename(self.data / "old")
            self.source.mkdir()
            (self.source / "new.mkv").write_bytes(b"fixture")
            return result
        with patch.object(subject, "video_folders", side_effect=swapped):
            self.assertEqual(self.run_grants(self.source), set())
        self.set_acl.assert_not_called()
        self.assertFalse(self.record.exists())

    def test_revoke_exact_original_mask_and_foreign_entries(self):
        original = subject.acl_bytes([
            (1, 7, 0xffffffff), (2, 5, 12345), (4, 5, 0xffffffff),
            (16, 5, 0xffffffff), (32, 5, 0xffffffff)])
        identity = self.identity(self.source)
        self.acls[identity] = original
        # The narrower original ACL mask must survive a complete grant cycle.
        self.assertEqual(self.run_grants(self.source), {str(self.source)})
        self.assertNotEqual(self.acls[identity], original)
        self.assertEqual(self.run_grants(), set())
        self.assertEqual(self.acls[identity], original)
        self.assertEqual(subject.load_acl_grants(), {})

    def test_record_write_failure_never_authorizes_acl(self):
        with patch.object(subject, "save_acl_grants", side_effect=OSError("disk")):
            self.assertEqual(self.run_grants(self.source), set())
        self.set_acl.assert_not_called()
        self.assertFalse(self.record.exists())

    def test_record_pending_after_acl_failure_is_retried(self):
        with patch.object(subject.os, "setxattr", side_effect=OSError("temporary")):
            self.assertEqual(self.run_grants(self.source), set())
        self.assertIn(str(self.source), subject.load_acl_grants())
        self.assertEqual(self.run_grants(self.source), {str(self.source)})

    def test_record_larger_than_dropin_is_read_completely(self):
        grants = {f"/data/detail/{index}": {"detail": "x" * 512}
                  for index in range(100)}
        subject.save_acl_grants(grants)
        self.assertGreater(self.record.stat().st_size, 32768)
        with patch.object(subject, "read_root_owned_media_dropin",
                          wraps=lambda path, **kwargs: path.read_text()) as reader:
            self.assertEqual(subject.load_acl_grants(), grants)
            reader.assert_called_once_with(self.record, max_bytes=None)

    def test_replaced_child_never_gets_the_inspected_acl(self):
        child = self.source / "SciFi"
        child.mkdir()
        expected = self.identity(child)
        child.rename(self.source / "old")
        child.mkdir()
        self.assertFalse(subject.grant_mld_directory(
            {}, str(child), str(self.source), str(self.data), self.account, expected))
        self.set_acl.assert_not_called()

    def test_corrupt_record_does_not_grant_dac(self):
        self.record.write_text("[]")
        self.assertEqual(self.run_grants(self.source), set())
        self.set_acl.assert_not_called()

    def test_system_directory_with_video_suffix_still_excluded(self):
        protected = self.data / "etc"
        protected.mkdir()
        (protected / "fake.mkv").write_bytes(b"fixture")
        self.assertEqual(self.run_grants(protected), set())
        self.set_acl.assert_not_called()

    def test_scan_detects_misnamed_video_never_follows_link_or_fifo(self):
        (self.source / "film.mkv").unlink()
        (self.source / "film.php").write_bytes(b"\x1a\x45\xdf\xa3")
        os.mkfifo(self.source / "fifo")
        (self.source / "link.mkv").symlink_to(self.source / "film.php")
        fd = os.open(self.source, os.O_DIRECTORY | os.O_RDONLY)
        try:
            self.assertEqual(subject.video_folders(fd, self.account.pw_uid),
                             {"": subject.descriptor_identity(fd)})
            (self.source / "film.php").unlink()
            self.assertEqual(subject.video_folders(fd, self.account.pw_uid), {})
        finally:
            os.close(fd)


if __name__ == "__main__":
    unittest.main()
