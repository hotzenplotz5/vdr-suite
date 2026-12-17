# VDR 2.8.4 on yaVDR Resolute: ABI transition inventory

**Status: preparation only — 2026-12-04.** No production update, Launchpad PPA mutation, package publication, or real-host acceptance is asserted here. This note records the operator's APT output, not a fresh remote-package audit.

## Observed host state

- `vdr -V`: `vdr (2.8.3/14)`.
- Installed `vdr` and `vdr-dev`: `2.8.3-0yavdr0~resolute`; candidate `2.8.4-0yavdr1~resolute` from `ppa:seahawk1986-hotmail/vdr-2.8.4`.
- Both Seahawk `vdr-2.8.3` and `vdr-2.8.4` package sources were enabled during inspection; `resolute-main` was also enabled.
- The installed plugins shown in the operator's dependency report require `vdr-abi-2.8.3-0yavdr`. The 2.8.4 VDR package provides `vdr-abi-2.8.4-0yavdr`. An unchanged VDR plugin API 14 does **not** make these virtual Debian dependencies interchangeable.
- `apt-get -s full-upgrade` held back `vdr` while selecting an update of `vdr-dev`, along with unrelated system updates.
- `apt-get -s install vdr=2.8.4-0yavdr1~resolute vdr-dev=2.8.4-0yavdr1~resolute` proposed **20 package removals**, including `vdr-plugin-suiteosd`, `vdr-plugin-streamdev-server`, `vdr-plugin-restfulapi`, `vdr-plugin-mp3`, `vdr-plugin-image-next`, `vdr-plugin-epgsearch`, `vdr-plugin-osdteletext` and related components.
- Installed `vdr-plugin-web`: `0.0.1+git20261126-b621852-1yavdr1+vdrsuite2`. APT selected Seahawk's `0.0.1+git20261130-199-9793ee3-0yavdr0~resolute` instead. Do not lose the local VDR-Suite modifications in that transition; their presence in the Seahawk candidate has **not** been verified.
- Installed `vdr-plugin-osdteletext` also carries a local `+local1` package suffix. `vdr-plugin-suiteosd` is locally installed as `0.9.29~dev`, with no candidate in the shown APT policy. These custom packages require their own provenance and 2.8.4 packaging check.

**Consequence:** Do not execute the simulated 2.8.4 install or `apt autoremove` as a migration. The existing `apt-mark hold vdr-plugin-web` recommendation is **not confirmed to have been applied** on this host.

## Source and build responsibilities

| Surface | Existing evidence | Required preparation |
| --- | --- | --- |
| VDR-Suite `vdr-plugin-suitebridge` | `debian/control` uses `${vdr:Depends}`; `debian/rules` invokes `dh --with vdrplugin`, and `vdr-plugin-suite-bridge/AGENTS.md` requires the target `vdr.pc` ABI suffix. | Rebuild in a **disposable Resolute packaging environment** with Seahawk `vdr-dev 2.8.4`, verify the generated `vdr-abi-2.8.4-0yavdr` Depends, package contents, loadability, and matching PPA dependency. No hardcoded ABI bump. |
| MP3/MPlayer fork | The fork's `PACKAGING.md` records successful Noble/Resolute 2.8.4 ABI package tests in GitHub Actions run 46236613613 and later isolated container tests. The installed host package still requires the 2.8.3 ABI. | Verify the **current** head, packaging workflow and exact published package; a successful disposable CI build is not evidence that a compatible package has reached the user's configured PPA. Preserve local library state and both binary plugin names. |
| `suiteosd` and `image-next` | Host-provided installed versions and 2.8.3 ABI requirement; an eligible published 2.8.4 candidate was not verified. | Locate their actual maintained source/packaging, rebuild or repackage against 2.8.4 and test before migration. `suiteosd` is distinct from `suitebridge`. |
| Patched `vdr-plugin-web`, local `osdteletext` | Locally modified package versions on the host. | Compare custom patches and upstream candidate; produce a compatible successor without replacing those modifications blindly. |
| Other third-party VDR plugins | 2.8.4 Seahawk PPA exists, but identical package version labels appear in both PPA indexes for several plugins. | Inspect the **candidate package Depends and ABI**, not just the PPA name or version string; coordinate missing 2.8.4 builds with the maintainer. |

**2026-12-04 isolated build progress:** The existing experimental SuiteBridge workflow now exercises **both** Resolute ABI variants without turning the new 2.8.4 variant into a mandatory CI gate. [Run 47314878125](https://github.com/hotzenplotz5/vdr-suite/actions/runs/47314878125), job `Ubuntu 26.04 Resolute VDR 2.8.4 API 14 plugin-only build` (job ID 144979245303), completed successfully at source SHA `ad7959d8d89eded6ec654fb30d4392ce974ea401`. This proves that scoped CI package job, **not** release publication or complete installed-plugin migration. SuiteOSD, Image-Next, MP3/MPlayer have independent 2.8.4-ABI CI paths; their current run results must be checked separately.

VDR-Suite's plugin-only packaging profile already exists: `dpkg-buildpackage -B -Pplugin-only -us -uc` in an isolated build environment with matching `vdr-dev`. It must not compile the daemon/agent or install onto the real host. See [Debian packaging](../../debian/README.md), [SuiteBridge building](../../vdr-plugin-suite-bridge/BUILDING.md), and [package architecture](phase-56.29-packaging-boundary-guide.md).

## Read-only migration checks

The existing Launchpad dependency inspection now allows either archive to be selected:

```bash
python3 tools/check_launchpad_ppa_dependency.py --vdr-version 2.8.4 --diagnose
python3 -m unittest tools.test_packaging_launchpad_dependency
```

The check reports the selected Launchpad archive **dependency only**. Even a PASS does not prove that the correct Resolute binaries were built, published, installed, or loaded by VDR.

For the host, use `apt-cache policy`, `apt-cache show`, `dpkg-query`, and **simulated** APT transactions to verify exact versions, generated ABI dependencies and that the full plugin set is preserved. Keep unrelated distribution upgrades and Firefox package selection out of the VDR-specific acceptance decision.

## Completion evidence still missing

- Actual 2.8.4 ABI binaries for the **complete installed plugin set**, including custom patches, available from the intended sources.
- Isolated package build and install/load tests for the exact candidates; no unexplained plugin removal or custom package overwrite in an APT simulation.
- Explicit operator-approved, separately staged upgrade and real-VDR functional acceptance (live TV, playback, recordings, OSD, timers, SuiteBridge, Streamdev and Web/API paths).

**Neither the unchanged API 14 nor the existence of the Seahawk 2.8.4 PPA alone closes these items.**
