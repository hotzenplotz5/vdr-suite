#!/usr/bin/env python3
"""Compatibility entrypoint for MLD package recipes.

The first-run configuration implementation is shared by all distributions.
Keep the established MLD command and output contract for existing recipes.
"""
from pathlib import Path
import stat

from distribution_first_run_stage import (  # noqa: F401
    NotReady,
    stage,
    checked_staging_file,
    validated_origin,
    validated_channels,
    validated_ca_certificate,
    settings,
    substitute,
    update_atomically,
    main as _shared_main,
)


def package_preflight(stage_root):
    """Reject a staged MLD package missing the existing first-run contract.

    Run before modifying either staged config file. The actual MLD recipe
    must invoke this established staging target after installing runtime
    binaries and all shared systemd units.
    """
    root = Path(stage_root)
    if (not root.is_absolute() or root.is_symlink() or
            root.resolve() == Path("/") or not root.is_dir()):
        raise NotReady("a separate absolute MLD DESTDIR is required")
    helper = checked_staging_file(
        root, Path("usr/sbin/vdr-suite-backend-agent-autostart"))
    if not helper.stat().st_mode & stat.S_IXUSR:
        raise NotReady("staged first-run helper is not executable")
    units = ("vdr-suite-daemon.service", "vdr-suite-backend-agent.service",
             "vdr-suite-first-run.service", "vdr-suite-first-run.path")
    for unit_dir in (Path("usr/lib/systemd/system"),
                     Path("lib/systemd/system")):
        if all((root / unit_dir / name).is_file() for name in units):
            for name in units:
                checked_staging_file(root, unit_dir / name)
            return root / unit_dir
    raise NotReady("MLD staged package missing shared first-run systemd units")


def stage_first_run_dependencies(stage_root):
    """Keep automatic first-run even with a distribution-owned daemon unit.

    The vendor Wants links follow daemon activation, not multi-user.target;
    never enable a disabled daemon or restart services during staging.
    """
    units = package_preflight(stage_root)
    wants = units / "vdr-suite-daemon.service.wants"
    if wants.is_symlink() or (wants.exists() and not wants.is_dir()):
        raise NotReady("unsafe staged daemon Wants directory")
    names = ("vdr-suite-first-run.service", "vdr-suite-first-run.path")
    for name in names:
        link = wants / name
        if link.is_symlink():
            if link.readlink() != Path("..") / name:
                raise NotReady("unexpected staged first-run dependency")
        elif link.exists():
            raise NotReady("unexpected staged first-run dependency")
    wants.mkdir(mode=0o755, exist_ok=True)
    for name in names:
        link = wants / name
        if not link.is_symlink():
            link.symlink_to(Path("..") / name)
    # The platform owns the layout declaration, never an individual path.
    marker = Path(stage_root) / "usr/lib/vdr-suite/native-media-layout.conf"
    for parent in (marker.parent, *marker.parent.parents):
        if parent == Path(stage_root):
            break
        if parent.is_symlink() or (parent.exists() and not parent.is_dir()):
            raise NotReady("unsafe staged native media layout directory")
    if marker.is_symlink() or (marker.exists() and
            (not marker.is_file() or marker.read_text() != "mld-tv-video\n")):
        raise NotReady("unexpected staged native media layout")
    marker.parent.mkdir(parents=True, exist_ok=True)
    if not marker.exists():
        with marker.open("x", encoding="ascii") as out:
            out.write("mld-tv-video\n")
        marker.chmod(0o644)


def main():
    return _shared_main(status_prefix="MLD_FIRST_RUN_STAGE",
                        package_preflight=package_preflight,
                        package_finalize=stage_first_run_dependencies)


if __name__ == "__main__":
    raise SystemExit(main())
