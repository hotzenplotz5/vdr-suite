#!/usr/bin/env python3
from __future__ import annotations

import os
from pathlib import Path
import stat
import subprocess
import sys
import tempfile

TOOL = Path(__file__).with_name("install_runtime_stage.py")


def write(path: Path, content: str, mode: int = 0o644) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(content, encoding="utf-8")
    os.chmod(path, mode)


def mkdir(path: Path, mode: int) -> None:
    path.mkdir(parents=True, exist_ok=True)
    os.chmod(path, mode)


def mode(path: Path) -> int:
    return stat.S_IMODE(path.stat().st_mode)


def run(*args: str, expect: int = 0) -> subprocess.CompletedProcess[str]:
    completed = subprocess.run(
        [sys.executable, str(TOOL), *args],
        text=True,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        check=False,
    )
    if completed.returncode != expect:
        raise AssertionError(
            f"unexpected rc={completed.returncode}, expected={expect}: {' '.join(args)}\n{completed.stdout}"
        )
    return completed


def main() -> int:
    # Keep the production make stage contract in this deployment regression.
    # A restrictive operator umask must not create a private Suite metadata
    # ancestor that the unprivileged Agent cannot traverse.
    make_source = (Path(__file__).resolve().parents[1] / "mk/install.mk").read_text()
    public_install = "$(INSTALL) -d -m 0755 $(DESTDIR)$(DATADIR)"
    frontend_install = "$(INSTALL) -d $(DESTDIR)$(DATADIR)/web/frontend"
    assert make_source.count(public_install) == 1
    assert make_source.index(public_install) < make_source.index(frontend_install)
    # install-runtime runs after its composition prerequisites; a later raw
    # source copy would discard the transport/seek/volume decorators.
    assert "$(INSTALL) -m 0644 web/frontend/api/session-frontend-sync.js " not in make_source
    live_remote = (Path(__file__).resolve().parents[1] / "mk/live-remote.mk").read_text()
    assert "install-runtime: install-live-remote-frontend" in live_remote
    assert "web/frontend/api/recording-fallback-controls.js" in live_remote
    assert "web/frontend/api/recording-fallback-restart-seek.js" in live_remote

    with tempfile.TemporaryDirectory(prefix="vdr-suite-runtime-deploy-test-") as tmp:
        root = Path(tmp)
        stage = root / "stage"
        live = root / "live"

        write(stage / "usr/sbin/vdr-suite-daemon", "daemon-v2\n", 0o755)
        write(stage / "etc/vdr-suite/backend-agent.conf", "DEFAULT=1\n")
        write(stage / "usr/share/vdr-suite/web/frontend/index.html", "index-v2\n")
        write(stage / "usr/share/vdr-suite/web/frontend/app.js", "app-v2\n")
        write(stage / "usr/share/vdr-suite/web/frontend/composed.js", "part-a\npart-b\n")
        mkdir(stage / "usr/share/vdr-suite/web/frontend/modules", 0o755)
        # Public metadata ancestor must be traversable in sealed stages,
        # even when the enclosing build uses umask 077.
        mkdir(stage / "usr/share/vdr-suite", 0o755)
        mkdir(stage / "usr/share/vdr-suite/channel-logos", 0o755)
        mkdir(stage / "usr/share/vdr-suite/channel-logos/vdr-suite-brand", 0o755)
        write(stage / "usr/share/vdr-suite/channel-logos/vdr-suite-brand/recording-genre-action.svg", "<svg/>")
        mkdir(stage / "var/lib/vdr-suite/backend-agent", 0o700)
        mkdir(stage / "var/lib/vdr-suite/secrets/series-artwork", 0o700)
        mkdir(stage / "var/lib/vdr-suite/secrets", 0o700)
        # Reproduce a staging tree built with umask 077. Those
        # ancestor modes must NEVER alter existing system folders.
        for rel in ("usr", "usr/bin", "usr/sbin", "usr/share",
                    "var", "var/lib", "var/cache", "var/lib/vdr-suite"):
            mkdir(stage / rel, 0o700)

        # A byte-for-byte sealed stage may still be unusable if the raw
        # session source overwrote the fully composed Recording Player.
        playback = stage / "usr/share/vdr-suite/web/frontend/api/session-frontend-sync.js"
        write(playback, "/* naked playback owner */\n")
        incomplete = run("seal", "--stage-root", str(stage), expect=1)
        assert "incomplete Recording playback bundle" in incomplete.stdout
        for marker in (
            "__vdrSuiteRecordingFallbackControlsBound",
            "__vdrSuiteRecordingFallbackRestartSeekBound",
            "__vdrSuiteRecordingTrackControlsBound",
            "__vdrSuitePlaybackVolumeControlsBound",
        ):
            assert marker in incomplete.stdout
        write(playback, "\n".join((
            "__vdrSuiteRecordingFallbackControlsBound",
            "__vdrSuiteRecordingFallbackRestartSeekBound",
            "__vdrSuiteRecordingTrackControlsBound",
            "__vdrSuitePlaybackVolumeControlsBound",
        )) + "\n")

        sealed = run("seal", "--stage-root", str(stage))
        assert "INSTALL_RUNTIME_STAGE_SEALED=YES" in sealed.stdout
        assert "DIRS=" in sealed.stdout

        write(live / "usr/sbin/vdr-suite-daemon", "daemon-v2\n", 0o755)
        write(live / "etc/vdr-suite/backend-agent.conf", "SITE_LOCAL=keep\n")
        write(live / "usr/share/vdr-suite/web/frontend/index.html", "index-v2\n")
        write(live / "usr/share/vdr-suite/web/frontend/app.js", "app-v1-stale\n")
        write(live / "usr/share/vdr-suite/web/frontend/stale-only.js", "stale\n")
        mkdir(live / "usr/share/vdr-suite/web/frontend/stale-empty-dir", 0o755)
        # Separately installed Image Gallery (also manual, non-dpkg).
        addon_rel = "usr/share/vdr-suite/web/frontend/modules/image-gallery.js"
        write(live / addon_rel, "installed-gallery\n")
        addon_inode = (live / addon_rel).stat().st_ino
        music_rel = "usr/share/vdr-suite/web/frontend/modules/music.js"
        write(live / music_rel, "installed-music\n")
        music_inode = (live / music_rel).stat().st_ino
        write(live / "usr/share/vdr-suite/web/frontend/modules/unknown-addon.js", "stale\n")
        # Repair only the package-owned public path, never shared ancestors.
        mkdir(live / "usr/share/vdr-suite", 0o700)
        mkdir(live / "usr/share/vdr-suite/channel-logos", 0o700)
        mkdir(live / "usr/share/vdr-suite/channel-logos/vdr-suite-brand", 0o700)
        mkdir(live / "var/cache/vdr-suite", 0o700)
        for rel in ("usr", "usr/bin", "usr/sbin", "usr/share",
                    "var", "var/lib", "var/cache", "var/lib/vdr-suite"):
            mkdir(live / rel, 0o755)

        drift = run("check", "--stage-root", str(stage), "--live-root", str(live), expect=1)
        assert "RUNTIME_DEPLOYMENT_DRIFT=content:usr/share/vdr-suite/web/frontend/app.js" in drift.stdout
        assert "RUNTIME_DEPLOYMENT_DRIFT=missing:usr/share/vdr-suite/web/frontend/composed.js" in drift.stdout
        assert "RUNTIME_DEPLOYMENT_DRIFT=extra:usr/share/vdr-suite/web/frontend/stale-only.js" in drift.stdout
        assert "RUNTIME_DEPLOYMENT_DRIFT=extra-dir:usr/share/vdr-suite/web/frontend/stale-empty-dir" in drift.stdout
        assert "RUNTIME_DEPLOYMENT_DRIFT=extra:" + addon_rel not in drift.stdout
        assert "RUNTIME_DEPLOYMENT_DRIFT=extra:" + music_rel not in drift.stdout
        assert "RUNTIME_DEPLOYMENT_DRIFT=missing-dir:var/lib/vdr-suite/backend-agent" in drift.stdout
        assert "RUNTIME_DEPLOYMENT_DRIFT=missing-dir:var/lib/vdr-suite/secrets/series-artwork" in drift.stdout

        # Frontend-only update must preserve daemon, /etc and private state.
        frontend_live = root / "frontend-only-live"
        write(frontend_live / "usr/sbin/vdr-suite-daemon", "daemon-original\n", 0o755)
        write(frontend_live / "etc/vdr-suite/backend-agent.conf", "PRIVATE=unchanged\n")
        write(frontend_live / "usr/share/vdr-suite/web/frontend/index.html", "old\n")
        write(frontend_live / "usr/share/vdr-suite/web/frontend/stale.js", "stale\n")
        write(frontend_live / addon_rel, "frontend-only-gallery\n")
        frontend_addon_inode = (frontend_live / addon_rel).stat().st_ino
        write(frontend_live / music_rel, "frontend-only-music\n")
        frontend_music_inode = (frontend_live / music_rel).stat().st_ino
        for rel in ("usr", "usr/sbin", "usr/share", "usr/share/vdr-suite",
                    "usr/share/vdr-suite/web", "etc", "etc/vdr-suite",
                    "var", "var/lib"):
            mkdir(frontend_live / rel, 0o755)
        drift_frontend = run("check-frontend", "--stage-root", str(stage),
                             "--live-root", str(frontend_live), expect=1)
        assert "FRONTEND_DEPLOYMENT_DRIFT=" in drift_frontend.stdout
        deployed_frontend = run("deploy-frontend", "--stage-root", str(stage),
                                "--live-root", str(frontend_live))
        assert "FRONTEND_ONLY_DEPLOYED=YES" in deployed_frontend.stdout
        assert "PRESERVE_OPTIONAL_FRONTEND=modules/image-gallery.js" in deployed_frontend.stdout
        assert (frontend_live / addon_rel).read_text() == "frontend-only-gallery\n"
        assert (frontend_live / addon_rel).stat().st_ino == frontend_addon_inode
        assert mode(frontend_live / addon_rel) == 0o644
        assert "PRESERVE_OPTIONAL_FRONTEND=modules/music.js" in deployed_frontend.stdout
        assert (frontend_live / music_rel).read_text() == "frontend-only-music\n"
        assert (frontend_live / music_rel).stat().st_ino == frontend_music_inode
        assert mode(frontend_live / music_rel) == 0o644
        assert (frontend_live / "usr/sbin/vdr-suite-daemon").read_text() == "daemon-original\n"
        assert (frontend_live / "etc/vdr-suite/backend-agent.conf").read_text() == "PRIVATE=unchanged\n"
        assert not (frontend_live / "var/lib/vdr-suite").exists()
        assert not (frontend_live / "usr/share/vdr-suite/web/frontend/stale.js").exists()
        assert (frontend_live / "usr/share/vdr-suite/web/frontend/composed.js").read_text() == "part-a\npart-b\n"
        assert mode(frontend_live / "usr/share/vdr-suite/web") == 0o755
        assert "FRONTEND_DEPLOYMENT_MATCH=YES" in run(
            "check-frontend", "--stage-root", str(stage), "--live-root", str(frontend_live)
        ).stdout

        deployed = run("deploy", "--stage-root", str(stage), "--live-root", str(live))
        assert "INSTALL_RUNTIME_DEPLOYED=YES" in deployed.stdout
        assert "PRESERVE_OPTIONAL_FRONTEND=modules/image-gallery.js" in deployed.stdout
        assert (live / addon_rel).read_text() == "installed-gallery\n"
        assert (live / addon_rel).stat().st_ino == addon_inode
        assert mode(live / addon_rel) == 0o644
        assert not (live / "usr/share/vdr-suite/web/frontend/modules/unknown-addon.js").exists()
        assert not (stage / addon_rel).exists()
        assert "PRESERVE_OPTIONAL_FRONTEND=modules/music.js" in deployed.stdout
        assert (live / music_rel).read_text() == "installed-music\n"
        assert (live / music_rel).stat().st_ino == music_inode
        assert mode(live / music_rel) == 0o644
        assert not (stage / music_rel).exists()
        assert (live / "etc/vdr-suite/backend-agent.conf").read_text(encoding="utf-8") == "SITE_LOCAL=keep\n"
        assert (live / "usr/share/vdr-suite/web/frontend/composed.js").read_text(encoding="utf-8") == "part-a\npart-b\n"
        assert not (live / "usr/share/vdr-suite/web/frontend/stale-only.js").exists()
        assert not (live / "usr/share/vdr-suite/web/frontend/stale-empty-dir").exists()
        assert (live / "var/lib/vdr-suite/backend-agent").is_dir()
        assert mode(stage / "usr/share/vdr-suite") == 0o755
        for rel in ("usr/share/vdr-suite", "usr/share/vdr-suite/channel-logos",
                    "usr/share/vdr-suite/channel-logos/vdr-suite-brand"):
            assert mode(live / rel) == 0o755
        assert mode(live / "var/cache/vdr-suite") == 0o700
        assert mode(live / "var/lib/vdr-suite/backend-agent") == 0o700
        assert (live / "var/lib/vdr-suite/secrets/series-artwork").is_dir()
        assert mode(live / "var/lib/vdr-suite/secrets/series-artwork") == 0o700
        for rel in ("usr", "usr/bin", "usr/sbin", "usr/share",
                    "var", "var/lib", "var/cache", "var/lib/vdr-suite"):
            assert mode(live / rel) == 0o755, f"installer changed system permissions: {rel}"

        matched = run("check", "--stage-root", str(stage), "--live-root", str(live))
        assert "RUNTIME_DEPLOYMENT_MATCH=YES" in matched.stdout

        # An absent optional file is valid; neither deployment path
        # automatically installs or activates an add-on.
        (frontend_live / addon_rel).unlink()
        run("deploy-frontend", "--stage-root", str(stage), "--live-root", str(frontend_live))
        assert not (frontend_live / addon_rel).exists()
        (live / addon_rel).unlink()
        run("deploy", "--stage-root", str(stage), "--live-root", str(live))
        assert not (live / addon_rel).exists()

        # A symlink at the same path is not a regular optional asset.
        outside = root / "outside.js"
        write(outside, "do-not-touch\n")
        (frontend_live / addon_rel).symlink_to(outside)
        linked = run("check-frontend", "--stage-root", str(stage),
                     "--live-root", str(frontend_live), expect=1)
        assert "frontend-symlink:modules/image-gallery.js" in linked.stdout
        run("deploy-frontend", "--stage-root", str(stage), "--live-root", str(frontend_live))
        assert not (frontend_live / addon_rel).is_symlink()
        assert not (frontend_live / addon_rel).exists()
        assert outside.read_text() == "do-not-touch\n"

        # A pre-existing private directory with unsafe permissions must
        # fail closed without repairing or replacing live files.
        private_dir = live / "var/lib/vdr-suite/secrets"
        os.chmod(private_dir, 0o755)
        rejected = run("deploy", "--stage-root", str(stage),
                       "--live-root", str(live), expect=1)
        assert "private runtime directory needs explicit repair" in rejected.stdout
        assert mode(private_dir) == 0o755
        os.chmod(private_dir, 0o700)
        assert "RUNTIME_DEPLOYMENT_MATCH=YES" in run(
            "check", "--stage-root", str(stage), "--live-root", str(live)
        ).stdout

        write(stage / "usr/share/vdr-suite/web/frontend/app.js", "tampered-after-seal\n")
        tampered = run("check", "--stage-root", str(stage), "--live-root", str(live), expect=1)
        assert "sealed stage content changed" in tampered.stdout
        blocked = run("deploy-frontend", "--stage-root", str(stage),
                      "--live-root", str(frontend_live), expect=1)
        assert "sealed stage content changed" in blocked.stdout
        assert (frontend_live / "usr/share/vdr-suite/web/frontend/app.js").read_text() == "app-v2\n"

        # A sealed stage explicitly owning the path wins over the live file.
        write(stage / addon_rel, "stage-owned-gallery\n")
        write(frontend_live / addon_rel, "older-gallery\n")
        run("seal", "--stage-root", str(stage))
        run("deploy-frontend", "--stage-root", str(stage), "--live-root", str(frontend_live))
        assert (frontend_live / addon_rel).read_text() == "stage-owned-gallery\n"
        write(frontend_live / addon_rel, "changed-after-deploy\n")
        changed = run("check-frontend", "--stage-root", str(stage),
                      "--live-root", str(frontend_live), expect=1)
        assert "FRONTEND_DEPLOYMENT_DRIFT=content:" + addon_rel in changed.stdout

    print("install-runtime deployment guard passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
