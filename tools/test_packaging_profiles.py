#!/usr/bin/env python3
"""No-root contracts for independent SuiteBridge packaging and build-artifact ignores."""
import shutil
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

ROOT = Path(__file__).resolve().parents[1]


class PackagingProfileTests(unittest.TestCase):
    @unittest.skipUnless(shutil.which("make"), "GNU make unavailable")
    def test_plugin_only_build_and_install_do_not_build_server(self):
        for target in ("override_dh_auto_build", "override_dh_auto_install"):
            with self.subTest(target=target):
                run = subprocess.run(
                    ["make", "-n", "-f", "debian/rules", target,
                     "DEB_BUILD_PROFILES=plugin-only", "MAKE=/bin/echo"],
                    cwd=ROOT, text=True, capture_output=True, check=True)
                self.assertIn("vdr-plugin-suite-bridge", run.stdout)
                self.assertNotIn("build-installable", run.stdout)
                self.assertNotIn("addon-image-heif", run.stdout)
                self.assertNotIn("make install DESTDIR=", run.stdout)
                self.assertNotIn("/bin/echo install DESTDIR=", run.stdout)

    @unittest.skipUnless(shutil.which("make"), "GNU make unavailable")
    def test_default_build_includes_daemon_and_plugin(self):
        run = subprocess.run(
            ["make", "-n", "-f", "debian/rules", "override_dh_auto_build",
             "DEB_BUILD_PROFILES=", "MAKE=/bin/echo"],
            cwd=ROOT, text=True, capture_output=True, check=True)
        self.assertIn("build-installable", run.stdout)
        self.assertIn("bitmap-subtitle-worker", run.stdout)
        self.assertIn("addon-image-heif", run.stdout)
        self.assertLess(run.stdout.index("addon-image-heif"),
                        run.stdout.index("build-installable"))
        self.assertIn("vdr-plugin-suite-bridge", run.stdout)

    @unittest.skipUnless(shutil.which("make"), "GNU make unavailable")
    def test_plugin_only_stages_transport_tmpfiles_without_daemon(self):
        run = subprocess.run(
            ["make", "-n", "-f", "debian/rules", "override_dh_auto_install",
             "DEB_BUILD_PROFILES=plugin-only", "MAKE=/bin/echo"],
            cwd=ROOT, text=True, capture_output=True, check=True)
        self.assertIn("packaging/systemd/vdr-suite-live.conf", run.stdout)
        self.assertIn("usr/lib/tmpfiles.d/vdr-suite-live.conf", run.stdout)
        self.assertNotIn("make install DESTDIR=", run.stdout)
        self.assertNotIn("build-installable", run.stdout)

    @unittest.skipUnless(shutil.which("make"), "GNU make unavailable")
    def test_optional_native_media_policy_only_in_agent_package(self):
        for profile in ("", "plugin-only"):
            with self.subTest(profile=profile):
                run = subprocess.run(
                    ["make", "-n", "-f", "debian/rules", "override_dh_install",
                     "DEB_BUILD_PROFILES=" + profile, "MAKE=/bin/echo",
                     "DISTRIBUTION_MEDIA_WRITE_ROOTS=/data/tv /data/import",
                     "DISTRIBUTION_MEDIA_ACL_ROOTS=/data/tv",
                     "DISTRIBUTION_MEDIA_MANAGED_ROOTS=acl=/mnt/films",
                     "DISTRIBUTION_MEDIA_RECORDING_ROOT=/data/tv"],
                    cwd=ROOT, text=True, capture_output=True, check=True)
                if profile:
                    self.assertNotIn("--media-policy-only", run.stdout)
                else:
                    self.assertIn("debian/vdr-suite-backend-agent", run.stdout)
                    self.assertIn("--media-policy-only", run.stdout)
                    self.assertIn('--media-write-root "/data/tv"', run.stdout)
                    self.assertIn('--media-write-root "/data/import"', run.stdout)
                    self.assertIn('--media-managed-root "acl=/mnt/films"', run.stdout)
                    self.assertIn('--media-acl-root "/data/tv"', run.stdout)
                    self.assertIn('--media-recording-root "/data/tv"', run.stdout)
        generic = subprocess.run(
            ["make", "-n", "-f", "debian/rules", "override_dh_install",
             "DEB_BUILD_PROFILES=", "MAKE=/bin/echo",
             "DISTRIBUTION_MEDIA_WRITE_ROOTS=", "DISTRIBUTION_MEDIA_ACL_ROOTS="],
            cwd=ROOT, text=True, capture_output=True, check=True)
        self.assertNotIn("--media-policy-only", generic.stdout)

    def test_packaging_manifests_assign_all_staged_helpers(self):
        daemon = (ROOT / "debian/vdr-suite-daemon.install").read_text(encoding="utf-8").splitlines()
        plugin = (ROOT / "debian/vdr-plugin-suitebridge.install").read_text(encoding="utf-8").splitlines()
        for name in ("etc/nginx/snippets/vdr-suite.conf", "usr/bin/vdr-suite-media-calibrate", "usr/sbin/vdr-suite-bitmap-subtitle-decode"):
            self.assertIn(name, daemon)
            self.assertNotIn(name, plugin)
        socket_config = "usr/lib/tmpfiles.d/vdr-suite-live.conf"
        self.assertIn(socket_config, plugin)
        self.assertNotIn(socket_config, daemon)
        self.assertEqual(len(plugin), len(set(plugin)))

    def test_daemon_helper_manpages_staged_and_assigned(self):
        stage = (ROOT / "mk/install.mk").read_text(encoding="utf-8")
        manifest = (ROOT / "debian/vdr-suite-daemon.install").read_text(
            encoding="utf-8").splitlines()
        plugin = (ROOT / "debian/vdr-plugin-suitebridge.install").read_text(
            encoding="utf-8").splitlines()
        for name in ("vdr-suite-logo-sync", "vdr-suite-media-calibrate"):
            with self.subTest(name=name):
                self.assertTrue((ROOT / "docs/man/man1" / (name + ".1")).is_file())
                self.assertIn("docs/man/man1/" + name + ".1", stage)
                target = "usr/share/man/man1/" + name + ".1"
                self.assertEqual(manifest.count(target), 1)
                self.assertNotIn(target, plugin)

    def test_packaged_brand_assets_are_immutable_data_not_runtime_cache(self):
        rules = (ROOT / "debian/rules").read_text(encoding="utf-8")
        manifest = (ROOT / "debian/vdr-suite-daemon.install").read_text(
            encoding="utf-8").splitlines()
        installer = (ROOT / "mk/install.mk").read_text(encoding="utf-8")
        assets = (ROOT / "core/http/src/TestHttpServerAssets.inc").read_text(
            encoding="utf-8")
        self.assertIn("CACHEDIR=/usr/share/vdr-suite", rules)
        self.assertIn("usr/share/vdr-suite/", manifest)
        self.assertFalse(any(p.startswith("var/cache/") for p in manifest))
        self.assertIn("CACHEDIR ?= $(LOCALSTATEDIR)/cache/vdr-suite", installer)
        cache = 'roots.emplace_back("/var/cache/vdr-suite/channel-logos");'
        packaged = 'roots.emplace_back("/usr/share/vdr-suite/channel-logos");'
        self.assertIn(cache, assets)
        self.assertIn(packaged, assets)
        self.assertLess(assets.index(cache), assets.index(packaged))
        self.assertIn("channel-logos/vdr-suite-brand/logo-vdr-suite.svg", installer)
        self.assertIn("channel-logos/vdr-suite-brand/vdr-remote-photorealistic.png",
                      (ROOT / "mk/live-remote.mk").read_text(encoding="utf-8"))

    def test_backend_agent_command_admin_manual_is_in_stage_and_package(self):
        name = "vdr-suite-backend-agent-command-admin.8"
        self.assertTrue((ROOT / "docs/man/man8" / name).is_file())
        stage = (ROOT / "mk/install.mk").read_text(encoding="utf-8")
        manifest = (ROOT / "debian/vdr-suite-backend-agent.install").read_text(
            encoding="utf-8").splitlines()
        self.assertIn("docs/man/man8/" + name, stage)
        self.assertIn("usr/share/man/man8/" + name, manifest)
        self.assertEqual(manifest.count("usr/share/man/man8/" + name), 1)

    def test_binary_package_systemd_unit_paths_are_usr_merged(self):
        rules = (ROOT / "debian/rules").read_text(encoding="utf-8")
        self.assertIn("SYSTEMDUNITDIR=/usr/lib/systemd/system", rules)
        for name in ("vdr-suite-daemon", "vdr-suite-backend-agent"):
            with self.subTest(package=name):
                entries = (ROOT / ("debian/" + name + ".install")).read_text(
                    encoding="utf-8").splitlines()
                self.assertIn("usr/lib/systemd/system/" + name + ".service", entries)
                self.assertNotIn("lib/systemd/system/" + name + ".service", entries)

    def test_control_declares_profile_and_abi_dependency(self):
        data = (ROOT / "debian/control").read_text(encoding="utf-8")
        self.assertEqual(data.count("Build-Profiles: <!plugin-only>"), 6)
        self.assertIn("libsqlite3-dev <!plugin-only>", data)
        for name in ("libcurl4-openssl-dev", "libssl-dev", "libcrypt-dev"):
            with self.subTest(dependency=name):
                self.assertIn(name + " <!plugin-only>", data)
        self.assertIn("${vdr:Depends}", data)

    @unittest.skipUnless(shutil.which("make"), "GNU make unavailable")
    def test_media_tools_makefile_is_parseable(self):
        run = subprocess.run(
            ["make", "-n", "test-addon-media-tools-package", "MAKE=/bin/echo"],
            cwd=ROOT, text=True, capture_output=True, check=True)
        self.assertIn("test_debian_media_tools_lifecycle.py", run.stdout)

    def test_media_tools_uses_existing_sealed_stage_and_is_not_in_plugin_only(self):
        control = (ROOT / "debian/control").read_text(encoding="utf-8")
        self.assertIn("Package: vdr-suite-addon-media-tools", control)
        rules = (ROOT / "debian/rules").read_text(encoding="utf-8")
        self.assertIn("stage-install-runtime", rules)
        self.assertIn("debian_media_tools.py", rules)
        self.assertIn("dh_strip -Nvdr-suite-addon-media-tools", rules)
        self.assertIn("dh_dwz -Nvdr-suite-addon-media-tools", rules)
        self.assertIn("override_dh_installdeb:", rules)
        helper = (ROOT / "tools/addons/debian_media_tools.py").read_text(encoding="utf-8")
        self.assertIn("from build_media_tools_cpp_deb import collision_preinst, stage_package_paths", helper)
        self.assertIn("from stage_media_tools_runtime import INVENTORY_REL, WORKERS, compose", helper)
        daemon = (ROOT / "debian/vdr-suite-daemon.install").read_text(encoding="utf-8")
        self.assertIn("usr/share/vdr-suite/", daemon)
        self.assertNotIn("media-tools-install-inventory.json", daemon)

    @unittest.skipUnless(shutil.which("make"), "GNU make unavailable")
    def test_plugin_only_never_stages_media_tools(self):
        for target in ("override_dh_auto_build", "override_dh_install", "override_dh_installdeb"):
            with self.subTest(target=target):
                done = subprocess.run(
                    ["make", "-n", "-f", "debian/rules", target,
                     "DEB_BUILD_PROFILES=plugin-only", "MAKE=/bin/echo"],
                    cwd=ROOT, text=True, capture_output=True, check=True)
                self.assertNotIn("debian_media_tools.py", done.stdout)
                self.assertNotIn("addon-media-import", done.stdout)
                self.assertNotIn("stage-install-runtime", done.stdout)
                self.assertNotIn("stage-image-gallery-runtime", done.stdout)
                self.assertNotIn("stage-weather-runtime", done.stdout)
                self.assertNotIn("stage-iptv-runtime", done.stdout)

    def test_weather_runtime_package_is_optional(self):
        control = (ROOT / "debian/control").read_text(encoding="utf-8")
        stanza = next(p for p in control.split("\n\n") if p.startswith("Package: vdr-suite-addon-weather\n"))
        self.assertIn("Build-Profiles: <!plugin-only>", stanza)
        self.assertIn("Depends: vdr-suite-daemon (>= ${source:Version}), ${misc:Depends}", stanza)
        self.assertIn("Suggests: vdr-plugin-weatherforecast", stanza)
        rules = (ROOT / "debian/rules").read_text(encoding="utf-8")
        self.assertIn('stage-weather-runtime DESTDIR="$(CURDIR)/debian/vdr-suite-addon-weather"', rules)

    def test_image_gallery_heif_build_dependencies(self):
        control = (ROOT / "debian/control").read_text(encoding="utf-8")
        for dependency in ("libheif-dev", "libjpeg-dev", "zlib1g-dev", "libavcodec-dev", "libavformat-dev", "libavutil-dev"):
            with self.subTest(dependency=dependency):
                self.assertIn(dependency + " <!plugin-only>", control)

    @unittest.skipUnless(shutil.which("make"), "GNU make unavailable")
    def test_image_gallery_heif_pkg_config_failure_stops_compile(self):
        with TemporaryDirectory(prefix="image-heif-build-") as temp:
            run = subprocess.run(
                ["make", "addon-image-heif", "BUILD_DIR=" + temp,
                 "PKG_CONFIG=/bin/false", "CXX=/bin/true"],
                cwd=ROOT, text=True, capture_output=True)
            self.assertNotEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertFalse((Path(temp) / "addons/vdr-suite-heif-preview").exists())

    @unittest.skipUnless(shutil.which("make"), "GNU make unavailable")
    def test_bitmap_subtitle_worker_missing_target_devel_files(self):
        with TemporaryDirectory(prefix="bitmap-subtitle-build-") as temp:
            run = subprocess.run(
                ["make", "bitmap-subtitle-worker", "BUILD_DIR=" + temp,
                 "PKG_CONFIG=/bin/false", "CXX=/bin/true"],
                cwd=ROOT, text=True, capture_output=True)
            self.assertNotEqual(run.returncode, 0)
            self.assertIn("requires target development files", run.stderr)
            self.assertFalse((Path(temp) / "vdr-suite-bitmap-subtitle-decode").exists())

    @unittest.skipUnless(shutil.which("make"), "GNU make unavailable")
    def test_bitmap_subtitle_worker_honors_linker_flags(self):
        with TemporaryDirectory(prefix="bitmap-subtitle-build-") as temp:
            run = subprocess.run(
                ["make", "-n", "bitmap-subtitle-worker", "BUILD_DIR=" + temp,
                 "PKG_CONFIG=/bin/true", "LDFLAGS=-Wl,--as-needed"],
                cwd=ROOT, text=True, capture_output=True, check=True)
            self.assertIn("-Wl,--as-needed", run.stdout)
            self.assertIn("vdr-suite-bitmap-subtitle-decode", run.stdout)

    def test_image_gallery_stages_separately(self):
        control = (ROOT / "debian/control").read_text(encoding="utf-8")
        self.assertIn("Package: vdr-suite-addon-image\nArchitecture: any", control)
        rules = (ROOT / "debian/rules").read_text(encoding="utf-8")
        self.assertIn('stage-image-gallery-runtime DESTDIR="$(CURDIR)/debian/vdr-suite-addon-image"', rules)
        install = (ROOT / "mk/install.mk").read_text(encoding="utf-8")
        self.assertNotIn("modules/image-gallery.js", install)
        index = (ROOT / "web/frontend/index.html").read_text(encoding="utf-8")
        self.assertNotIn('src="../frontend/modules/image-gallery.js"', index)

    @unittest.skipUnless(shutil.which("make") and shutil.which("install"), "stage tools unavailable")
    def test_image_gallery_ui_stage_contains_exact_files(self):
        with TemporaryDirectory(prefix="image-gallery-stage-") as temp:
            root = Path(temp)
            subprocess.run(["make", "stage-image-gallery-ui",
                            "DESTDIR=" + str(root), "PREFIX=/usr"],
                           cwd=ROOT, check=True, capture_output=True, text=True)
            files = {str(p.relative_to(root)): p for p in root.rglob("*") if p.is_file()}
            expected = {
                "usr/share/vdr-suite/addons/image/" + name: ROOT / "modules/image" / name
                for name in ("addon.json", "README.md", "AGENTS.md")
            }
            expected["usr/share/vdr-suite/web/frontend/modules/image-gallery.js"] = (
                ROOT / "web/frontend/modules/image-gallery.js")
            self.assertEqual(set(files), set(expected))
            for rel, source in expected.items():
                self.assertEqual(files[rel].read_bytes(), source.read_bytes(), rel)

    @unittest.skipUnless(shutil.which("make") and shutil.which("install"), "stage tools unavailable")
    def test_music_runtime_stage_contains_exact_files(self):
        install = (ROOT / "mk/install.mk").read_text(encoding="utf-8")
        self.assertNotIn("modules/music.js", install)
        index = (ROOT / "web/frontend/index.html").read_text(encoding="utf-8")
        self.assertNotIn('src="../frontend/modules/music.js"', index)
        with TemporaryDirectory(prefix="music-stage-") as temp:
            root = Path(temp)
            subprocess.run(["make", "stage-music-runtime",
                            "DESTDIR=" + str(root), "PREFIX=/usr"],
                           cwd=ROOT, check=True, capture_output=True, text=True)
            files = {str(p.relative_to(root)): p for p in root.rglob("*") if p.is_file()}
            expected = {
                "usr/share/vdr-suite/addons/music/" + name: ROOT / "modules/music" / name
                for name in ("addon.json", "README.md", "AGENTS.md")
            }
            expected["usr/share/vdr-suite/web/frontend/modules/music.js"] = (
                ROOT / "web/frontend/modules/music.js")
            self.assertEqual(set(files), set(expected))
            for rel, source in expected.items():
                self.assertEqual(files[rel].read_bytes(), source.read_bytes(), rel)

    @unittest.skipUnless(shutil.which("make") and shutil.which("install"), "stage tools unavailable")
    def test_weather_runtime_stage_contains_exact_files(self):
        install = (ROOT / "mk/install.mk").read_text(encoding="utf-8")
        self.assertNotIn("modules/weather.js", install)
        index = (ROOT / "web/frontend/index.html").read_text(encoding="utf-8")
        self.assertNotIn('src="../frontend/modules/weather.js"', index)
        with TemporaryDirectory(prefix="weather-stage-") as temp:
            root = Path(temp)
            subprocess.run(["make", "stage-weather-runtime",
                            "DESTDIR=" + str(root), "PREFIX=/usr"],
                           cwd=ROOT, check=True, capture_output=True, text=True)
            files = {str(p.relative_to(root)): p for p in root.rglob("*") if p.is_file()}
            expected = {
                "usr/share/vdr-suite/addons/weather/" + name: ROOT / "modules/weather" / name
                for name in ("addon.json", "README.md", "AGENTS.md")
            }
            expected["usr/share/vdr-suite/web/frontend/modules/weather.js"] = (
                ROOT / "web/frontend/modules/weather.js")
            self.assertEqual(set(files), set(expected))
            for rel, source in expected.items():
                self.assertEqual(files[rel].read_bytes(), source.read_bytes(), rel)

    @unittest.skipUnless(shutil.which("make") and shutil.which("install"), "stage tools unavailable")
    def test_iptv_runtime_stage_contains_exact_files(self):
        install = (ROOT / "mk/install.mk").read_text(encoding="utf-8")
        self.assertNotIn("modules/iptv.js", install)
        index = (ROOT / "web/frontend/index.html").read_text(encoding="utf-8")
        self.assertNotIn('src="../frontend/modules/iptv.js"', index)
        with TemporaryDirectory(prefix="iptv-stage-") as temp:
            root = Path(temp)
            subprocess.run(["make", "stage-iptv-runtime",
                            "DESTDIR=" + str(root), "PREFIX=/usr"],
                           cwd=ROOT, check=True, capture_output=True, text=True)
            files = {str(p.relative_to(root)): p for p in root.rglob("*") if p.is_file()}
            expected = {
                "usr/share/vdr-suite/addons/iptv/" + name: ROOT / "modules/iptv" / name
                for name in ("addon.json", "README.md", "AGENTS.md")
            }
            expected["usr/share/vdr-suite/web/frontend/modules/iptv.js"] = (
                ROOT / "web/frontend/modules/iptv.js")
            helper = "usr/share/vdr-suite/iptv/extepg.py"
            expected[helper] = ROOT / "addons/iptv/extepg.py"
            self.assertEqual(files[helper].stat().st_mode & 0o777, 0o644)
            help_result = subprocess.run(
                [sys.executable, "-I", "-B", str(files[helper]), "--help"],
                check=True, capture_output=True, text=True)
            self.assertIn("--mapping-preview", help_result.stdout)
            self.assertEqual(set(files), set(expected))
            for rel, source in expected.items():
                self.assertEqual(files[rel].read_bytes(), source.read_bytes(), rel)

    def test_iptv_runtime_package_is_optional(self):
        control = (ROOT / "debian/control").read_text(encoding="utf-8")
        stanza = next(p for p in control.split("\n\n") if p.startswith("Package: vdr-suite-addon-iptv\n"))
        self.assertIn("Build-Profiles: <!plugin-only>", stanza)
        self.assertIn("Depends: vdr-suite-daemon (>= ${source:Version}), ${misc:Depends}", stanza)
        rules = (ROOT / "debian/rules").read_text(encoding="utf-8")
        self.assertIn('stage-iptv-runtime DESTDIR="$(CURDIR)/debian/vdr-suite-addon-iptv"', rules)

    @unittest.skipUnless(shutil.which("git"), "Git unavailable")
    def test_build_artifacts_ignored_but_metadata_tracked(self):
        with TemporaryDirectory(prefix="packaging-ignore-") as temp:
            root = Path(temp)
            (root / "vdr-plugin-suite-bridge").mkdir()
            (root / ".gitignore").write_bytes((ROOT / ".gitignore").read_bytes())
            (root / "vdr-plugin-suite-bridge/.gitignore").write_bytes(
                (ROOT / "vdr-plugin-suite-bridge/.gitignore").read_bytes())
            subprocess.run(["git", "init", "-q", str(root)], check=True)
            excluded = (
                "debian/tmp/usr/sbin/vdr-suite-daemon",
                "debian/vdr-plugin-suitebridge/DEBIAN/control",
                "debian/.debhelper/build-stamp",
                "vdr-plugin-suite-bridge/libvdr-suitebridge.so.2.6.0",
                "vdr-suite_0.14.1-1_amd64.deb",
                "vdr-suite_0.14.1-1_source.changes",
                ".build/vdr-suite-daemon",
            )
            included = (
                "debian/rules",
                "debian/control",
                "debian/vdr-plugin-suitebridge.install",
                "debian/changelog",
                "vdr-plugin-suite-bridge/Makefile",
                "vdr-plugin-suite-bridge/suitebridge.cpp",
                "VERSION",
            )
            for name, expected in [(p, True) for p in excluded] + [(p, False) for p in included]:
                with self.subTest(path=name):
                    run = subprocess.run(
                        ["git", "-C", str(root), "check-ignore", "--no-index", "-q", "--", name],
                        capture_output=True, text=True)
                    self.assertIn(run.returncode, (0, 1), run.stderr)
                    self.assertEqual(run.returncode == 0, expected)


if __name__ == "__main__":
    unittest.main()
