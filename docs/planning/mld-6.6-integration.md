# MLD 6.6 integration — separate distribution target

## Current priority — 28.12.2026

**MLD MP4 import and source deletion confirmed on 27.12.2026** by skippy (`0.14.1+git-14960-341c6d7b7`); remaining formats and exact operation evidence are not inferred. Latest open items: [Media Tools permissions and UX](../../addons/media-tools/ROADMAP.md#mld-rückmeldung-skippy--27122026), [SearchTimer CREATE, alternative epgd provider and remote snapshot](mld-searchtimer-public-v1-roadmap.md#mld-rückmeldung-skippy--27122026-offene-fehler-und-erweiterung). Historical preceding checkpoint: Tester skippy reported successful transcode, publication, native playback and jump marks on 12.12.; Core operation remains `outcome_unknown`. The current Agent fix retains validated recording proof even if source cleanup evidence is missing. Real closure of the operation and full host acceptance remain open. The common path/ACL contract, native package adapter and bounded rename fallback are partly implemented. [Current Media Tools plan](../../addons/media-tools/ROADMAP.md) · [PERM](media-path-permissions.md) · [MLD first-run](../../packaging/mld66/README-first-run.md).

Emma53: [Import failure, safe retry, FFmpeg and ACL/refresh-marker follow-up](../../addons/media-tools/ROADMAP.md#mld-rückmeldung-emma53--28122026). REAL-MLD acceptance remains open and the historical Stargate failure is not yet diagnosed.

MLD.1A inventory is retained; MLD.1B/C native package/lifecycle work is partly implemented, MLD.1D real end-to-end acceptance and MLD.1E official distribution publication remain distinct. Do not treat old October HTTP findings as current blockers without renewed evidence. No new branch or rights authority; no automatic host changes.

## Parallel workstream: MLD.8 – independent Live-TV

[Source evaluation and implementation/acceptance roadmap](mld-independent-live-tv.md). MLD.8.0 identifies the existing SuiteBridge local channel switch as the coupling point. Keep the existing MediaSession/Gateway and native VDR ownership; implementation MLD.8.1–8.6 is open. Independent of the pending real import and package acceptance; no distribution fork.

## Goal and authority

Provide **MLD 6.6 as an alternative supported installation and update path** alongside Ubuntu/yaVDR, using the same VDR-Suite source and public API contract. MLD packaging must be a distribution integration, not a permanent feature fork, a new authentication authority, or a parallel HTTP API.

This is a **cross-cutting platform productization milestone**, provisionally `MLD.1`; it does not renumber or start [Phase 70](roadmap.md), reopen completed Phases 68/69, or alter current [multiuser/VIDAA](../CURRENT.md) acceptance. The primary [platform productization roadmap](platform-productization-roadmap.md) and [ADR-0037 install boundary](../adr/ADR-0037-packaging-install-api-boundary.md) remain applicable.

## External starting point and questions to verify

- The MLD team reports **MLD 6.6**, VDR running as **root**, and `vdr-plugin-restfulapi` **0.2.6.6**. These are integration inputs, not yet independently verified capabilities on an actual MLD 6.6 host.
- The [MLD-6 build repository](https://gitlab.com/MLD-6/mld-dev) documents Yocto/BitBake builds orchestrated with `kas`; the distribution builds its own packages and package index. Check the *actual target branch, recipes, machine, VDR package and dependency feed* before deciding package names or implementation paths. **Do not assume Ubuntu PPA binaries are compatible with the MLD build environment**, even if both package managers use `.deb`.
- RESTfulAPI is an **internal optional Suite backend provider**, not the public browser API. [Adapter contract](../architecture/restfulapi-integration.md). A plugin version string is not proof of compatible event/channel/timer/recording semantics.
- SuiteBridge must be built/packaged against the **exact VDR plugin API/ABI** of the selected MLD image; never copy an Ubuntu-built `.so` blindly.
- Running VDR as root is **not** authorization for running the Suite HTTP daemon, Agent, database or client sessions as root. Inventory permissions and process ownership; preserve the existing actor/grant and device-pairing security model. Do not weaken authentication or authorize native mutations by default.

## Implementation workstream

### MLD.1A — Reproducible read-only compatibility inventory

Collect versioned evidence for VDR core/API, plugin versions and loading, RESTfulAPI response semantics, SuiteBridge `CAPS` / native capability discovery, service manager, runtime paths, package feeds, toolchain, filesystem layout, service users/groups and privileged access needs. Map every known incompatibility and provide evidence before a workaround. Do not modify live MLD or yaVDR.

### MLD.1B — Native build and package ownership

Agree with MLD maintainers on the owning Yocto layer/recipe location and update path. Reuse the supported staged source/install contract from `mk/install.mk`, adapt it to MLD without an alternative manually maintained binary file list, and package daemon, web assets, Backend Agent and SuiteBridge with explicit dependencies, VDR ABI constraints and reproducible source SHA. Document config/state/log file ownership; optional VDR/client components remain deliberate packages. Test build in an isolated MLD development environment, **not** as a root script on production yaVDR.

### MLD.1C — Lifecycle and security

Verify init/service startup order, native service environment, restart/shutdown, locally managed secrets, First Admin bootstrap, account/Device grants, Web CSRF/auth gates, Agent trust and loopback/backend transport. For root-running VDR, allow only the minimum required local interoperability. Validate database migrations and upgrade/remove semantics without overwriting configuration or user data; preserve independent authorization and fail-closed native mutation gates.

### MLD.1D — Real-system functional acceptance

Against the exact installed MLD package set, test version discovery and public `/api/v1`, authenticated channels/EPG/timer reads, controlled Timer CREATE with safe validation and readback, recording reads/actions, SuiteBridge capability discovery, web assets, live/recording playback where supported, pairing/authorization and explicit degradation for absent plugins/capabilities. Capture logs, exact VDR and plugin versions, recipe/source SHA, CPU architecture, test fixture, expected versus actual results. **No blind live timer creation, database edits or root permission changes**.

### MLD.1E — Publication and maintenance

Publish a documented MLD-supported installation/update flow only after clean install, upgrade/rollback, plugin ABI failure handling, restart, and relevant Golden User Journeys pass on MLD. Maintain a version/feature matrix for MLD and Ubuntu independently; one public API and one source-owned product architecture. Coordinate package-feed maintenance with the MLD team.

## Coordination and acceptance

- **MLD maintainers:** confirm official 6.6 build baseline, recipe owner, package feed, expected supported architectures and distribution service policy.
- **VDR-Suite:** supply install manifest, source build boundaries, optional capability checks, API/authorization invariants, compatibility tests and necessary upstream fixes.
- The existing VDR-Portal thread [“VDR-Suite in MLD verfügbar machen”](https://www.vdr-portal.de/forum/thread/137533-vdr-suite-in-mld-verf%C3%BCgbar-machen/) is **already dedicated to this MLD integration** and remains the shared question/answer venue. Do **not** propose opening a second thread.
- MLD is **not supported** until the real clean-install and functional acceptance described above succeeds. Do not advertise the preparatory branch, recipe drafts or Ubuntu PPA CI as MLD runtime acceptance.

## Non-goals and safety

No migration/reinstallation of the existing yaVDR host, no root-level modifications to a live VDR, documentation and approved integration on `main` are authorized; no unapproved deployment, no unrelated codec/timer/API-v1/VIDAA changes, no new universal VDR plugin ABI, and no deployment or publication from this planning document. Any later branch-to-main integration requires explicit approval, exact-commit tests and dependency checks.

## Source pointers

- [MLD.1A compatibility matrix, sources and maintainer questions](../development/mld66-compatibility-inventory.md)
- [Pit: initial MLD 6.6 runtime results, recipe links and observed RESTfulAPI gaps](../development/mld66-pit-runtime-evidence-20261019.md)
- [Read-only MLD host probe](../../tools/mld66-readonly-inventory.sh) — optional, never an installation step
- [MLD-6 developer build tree](https://gitlab.com/MLD-6/mld-dev)
- [Platform productization roadmap](platform-productization-roadmap.md)
- [Current state](../CURRENT.md)
- [Packaging status](../../packaging/README.md)
- [RESTfulAPI adapter](../architecture/restfulapi-integration.md)
- [Branch/PR lifecycle](../development/branch-pull-request-lifecycle.md)

<details>
<summary>Historical October/November compatibility evidence</summary>

**Subsequent Pit evidence (2026-10-23, 22:14 CEST):** A single-item HTML recording request returned 200 twice in 0.012861s and 0.001116s, while an *unlimited* JSON recording request previously timed out after 30 seconds. The formats have **not** yet been compared with the same limit. One read-only, bounded `recordings.json?start=0&limit=1` request is the next controlled check. Pit clarifies VDR restarts occur **only with VDR-Suite installed**; his present SuiteBridge-only configuration is the stable comparison state. Determine whether the failing trigger is package scripts, service startup or later runtime before changing sources, rebuilding packages or touching Pit's host. [Evidence and next step](../development/mld66-pit-vpath-http-crash-evidence-20261023.md).

**Pit's EPG root confirmation (2026-10-23, late):** VDR logs report `eimgs:` **empty** at RESTfulAPI startup, while `/var/cache/vdr/epgimages` does **not** exist. Only `/var/cache/vdr/plugins/tvscraper` exists for the scraper's separate cache. The empty-root precondition for the source-confirmed `cleanImagePath` / `StringExtension::replace` infinite loop is now **confirmed on the MLD host**; reaching that call and target-side fix success remain unverified. The patch candidate has now passed a no-fuzz application to pinned source excerpts and four compiled standalone C++17 runtime assertions (`-Wall -Wextra -Werror`); this is *not* a full RESTfulAPI/MLD build. See [evidence](../development/mld66-pit-vpath-http-crash-evidence-20261023.md).

**Latest RESTfulAPI blocker (2026-10-23):** Pit's **single-item** `/recordings.json?start=0&limit=1` times out with 0 bytes after 10 seconds, while the matching HTML request returns in 1–13 ms. Source analysis at the pinned RESTfulAPI revision identified a **conditional infinite loop** when the effective EPG image root is empty: `SetEpgImageDirectory()` requires a path that exists, but `cleanImagePath()` calls `StringExtension::replace()` on the possibly empty root, and `replace()` never advances for an empty substring. We have **not** established Pit's effective `eimgs:` value or demonstrated this is his live cause. An isolated-source, unapplied [MLD vendor patch candidate](../../packaging/mld66/patches/0001-restfulapi-guard-empty-epg-image-root.patch) is staged and [read-only follow-up](../development/mld66-pit-vpath-http-crash-evidence-20261023.md) documented. Treat the ~4-minute VDR restart after full Suite install as unproven but potentially related to daemon-triggered recording reads; get evidence before touching Pit's stable SuiteBridge-only host.

**Latest Pit update (2026-10-23):** On his MLD VDR 2.8.3, `PLUG suitebridge VPATH 1` returned `900 /data/tv` (read-only command PASS). `GET /recordings.json` still exceeded five seconds without a response; he separately reports VDR restarting roughly every four minutes and a Linux kernel dump during package-rebuild work. Do not conflate the provider timeout and crashes. Do not run additional recording stress probes while VDR is unstable. See [separate evidence and single-shot diagnostics](../development/mld66-pit-vpath-http-crash-evidence-20261023.md). MLD package/daemon integration remains unaccepted.

**Status:** MLD.1A source/read-only inventory, [Oct 19 initial HTTP observations](../development/mld66-pit-runtime-evidence-20261019.md), and [Oct 23 successful SuiteBridge `CAPS 1` plus host/network findings](../development/mld66-pit-readonly-inventory-20261023.md) are documented as maintainer-reported evidence. RESTfulAPI `/recordings.json` still times out after 30 seconds while `/info.json` returns 200 in 0.001798 seconds; `/change-state.json` is untested after plugin update; the private listener binds every IPv4 interface and network isolation must be verified. MLD RESTfulAPI recipe `SRC_URI` and `SRCREV=79f9bd26370a08d6c5186c19cefa300c569045ea` are maintainer-reported, but other MLD recipe inspection, installed binary provenance, native Suite build/package acceptance and end-to-end acceptance remain open. The source-contract matrix is in [MLD.1A compatibility inventory](../development/mld66-compatibility-inventory.md).

**Distributionspfade / Ubuntu-compatibility:** The [opt-in path contract](../development/mld66-distribution-path-contract-20261023.md) now preserves every existing Ubuntu/yaVDR default **without requiring any new configuration**. MLD may override backend recording roots, private SuiteBridge Unix sockets and local EPG artwork allowlists explicitly. Source work and tests are in this topic branch; real MLD build/runtime verification is pending. Pit's earlier pinned `SRCREV` does not include these new source changes.

**Pit's latest host layout (2026-10-23):** `/etc/vdr/` with
`channels.conf` as a symlink to a selected channel list, and `/data/tv`
as the currently selected recording mount/share. The mount may be local or
NAS-backed and is user-configurable, **not a general MLD default**.
Pit showed a `.rec` directory containing VDR data as well as
`tvscraper.json`, `poster.jpg` and `fanart.jpg`. The optional Agent
direct-file channel reader now accepts symlink targets resolving to a regular
file. Plugin cache/resource directory attachment has not been inspected.
[Read maintainer-reported filesystem evidence](../development/mld66-pit-filesystem-evidence-20261023.md).
For the ultimate distribution-independent implementation prefer read-only
SuiteBridge now has candidate read-only `VPATH 1` discovery for VDR's
`cVideoDirectory::Name()`, wired to the matching daemon backend with explicit
root override precedence. It is **not yet verified on a real MLD VDR build**;
VDR-owned recording mutations remain future work.

**Source status (2026-11-03):** The earlier MLD implementation branch,
originally based on `main` at `01b74e30ec1a09ee68986059f508284564ef67e1`,
has **no commits absent from `main`** after the VDR-Suite integration.
The historical branch name is no longer an active source or CI dependency;
its removal requires the normal explicit branch-cleanup decision.
**Acceptance remains open:** This ancestry result does not mean that
MLD packages, native VDR runtime or host-specific behavior were verified.
Keep the MLD workstream and its independent package/hardware gates; follow
[branch lifecycle](../development/branch-pull-request-lifecycle.md).


</details>
