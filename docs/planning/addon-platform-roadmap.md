# Optional Add-on Platform — Execution Roadmap

**Scope:** Non-numbered add-on productization workstream; this document does
not reopen completed VDR-Suite phases or authorize Phase 70.
**PR #551 source base:** Merge `ab8eb1f6990e9e0e24bdf5ee9ca0182368c9df0b` is in `main`.
The former Add-on Registry branch is entirely contained in `main`;
PR #556 subsequently integrated Media Tools at
`2ebb2d077736e5bbcdeb7472512644095ef06481`.
`main` is now the source reference; this does **not** imply automatic
deployment, add-on activation, MLD approval or PPA publication.
Verify actual `main` and docs/CURRENT.md before a new source/host release.

**Binding architecture:** [ADR-0069](../adr/ADR-0069-optional-addons-and-source-packaging.md),
[ADR-0037](../adr/ADR-0037-packaging-install-api-boundary.md) and the
[existing API/backend security owners](../development/current-architecture-state.md).

## Independent Music workstream (2026-12-01)

[Music roadmap](../../addons/music/ROADMAP.md) owns the approved separate native MP3-backed workstream. Its initial native runtime and browser integration was merged in PR #569 on 06.12.2026. Package metadata alone still confers no activation. The following Media Tools-specific historical milestones remain unchanged; Image Gallery is already separately integrated under `addons/image-gallery/`.

## Product boundary

The platform recognizes independent optional identities for **Media Tools (Rectools)**,
**Images** and **Music**, but **this roadmap's productive implementation and
acceptance scope is Media Tools only**. Images and Music are separate implemented-source workstreams, not milestones or prerequisites of Media Tools. Their package and runtime acceptance are independent; metadata alone remains inert.
TVScraper is **not an add-on**: its VDR plugin remains a native metadata
provider integrated through SuiteBridge and the Suite Core under
[ADR-0036](../adr/ADR-0036-tvscraper-recording-metadata-integration.md).

The existing browser UI module registry does not confer backend authority.
No add-on may self-register permission grants, HTTP routes, arbitrary code,
package install scripts or executable capability merely by dropping a manifest.

## Current execution order

The source integration of the registry and Media Tools is complete in the merged scopes; current remaining development/acceptance is owned by the [Media Tools roadmap](../../addons/media-tools/ROADMAP.md), [shared media path contract](media-path-permissions.md) and [MLD first-run](../../packaging/mld66/README-first-run.md). Complete MLD import result reconciliation before the remaining shared media path work. Initial Image and Music source integration is separate, not a Media Tools prerequisite. [Image roadmap](../../addons/image-gallery/ROADMAP.md) · [Music roadmap](../../addons/music/ROADMAP.md).

## Milestones and acceptance gates

| Milestone | Retained product boundary / next evidence |
| --- | --- |
| A1/A2 | Optional independent disabled manifests and read-only inventory; no manifest confers executable authority. |
| A2M/A4 | One manual/package registration and provenance owner. Trusted local package provenance or independently sourced evidence for differing remote/manual builds, exact handler identity/version, root-controlled installed metadata, revocation and maintenance fences. Package ledger is diagnostic, not cryptographic proof. |
| A5 | Backend-scoped exact grants, CAS/audit-bound admin intent, revocation and Agent identity/instance/backend generation binding. No enable authority from desired-state metadata alone. |
| A6 | Existing fixed Agent handler and command/operation fences, bounded worker and durable once-only recovery. Maintain descriptor verification and child-lifetime maintenance locks. |
| A7 | Public-v1 authorized discovery, source listing, operation admission/readback and canonical frontend. Preserve actor-owned status, backend scope, CSRF, source expiry and uncertain-state reconciliation. |
| M1 Import | Existing protected remux/transcode, staged VDR result and Core reconciliation. MLD publication/playback reported, correct operation completion still open. No source deletion without the existing required evidence. |
| M2 Check | Existing bounded read-only TS/FFprobe/FFmpeg report and Recording UI; no marker/message/recording writes. Remote Agent/host acceptance remains separate. |
| M3 Shrink | Existing stage/review/publish with source preservation, opt-in and durable operation. Validate actual duration, unchanged source, readback and native recording reconciliation. |
| MT.LC | Independent optional installation, disable, upgrade/remove and recovery. No browser arbitrary package execution; distinguish actual installed/active from desired state. |
| MT.HA | Preserve accepted hardware results and verify actual remaining delta. No new host action or test merely because this document changed. |

## Current ADDON-SIM provenance model

The [ADDON-SIM contract](../development/addon-installed-registry-contract.md#addon-sim-normal-distribution-packages) supersedes older blanket manual-approval requirements for normal distribution packages.

| Installation path | Existing trust evidence |
| --- | --- |
| Normal trusted distribution package, matching local/Agent build | Package-generated digest of final worker bytes, independently read trusted local metadata and authenticated Agent comparison; no duplicate manual Core/Agent approval or hash rotation. |
| Different remote build | Independently sourced backend-scoped version/origin/digest evidence; Agent self-report alone is insufficient. |
| Legacy/manual installation | Existing separately reviewed provenance/approval path; positive legacy records remain compatible. |

Revocation, explicit disable, existing actor/backend grants, handler identity, enrollment-bound intent and pinned execution checks remain. Installation is not activation; no new gates or runtime policy change.

## Actual install and packaging boundary

- Manual/source deployment and Debian/Ubuntu packages share existing Core/Agent execution, approval and lifecycle ownership; the manually maintained yaVDR is not assumed to be dpkg-managed. `installed_registry.py --verify-dpkg` is optional diagnostics, not a manual-install prerequisite.
- Media Tools workers stay outside the base payload. Do not equate source integration, package installation, activation intent or runtime capability. Inventory distinguishes not_installed, installed_disabled, active, unavailable_or_partial, migration_required and unknown; an unverified remote provider is unknown, not absent.
- Existing lifecycle status, protected API and UI must not invent an install action where the backend only accepts activation intent. Actual install/update/remove uses the existing independently reviewed paths.
- Keep established package/runtime provenance, fixed trusted handlers, backend fencing, grant semantics and recovery; no new gates, no new Agent, no parallel DB or execution authority.
- Maintain existing [PPA and distribution acceptance](packaging-launchpad-ppa.md); historical four-package PPA evidence is not current five-package acceptance. Live manual-to-dpkg migration is deferred. External MLD recipe and hardware acceptance remain separate.

## Validation and technical references

Use existing focused checks for the changed surface: `check-addon-contract`, `check-addon-registry`, `check-addon-deb`, `test-addon-media-tools-package`, `test-addon-media-import`, `test-addon-access-policy`, `test-addon-activation-intent`, `test-addon-admission-preview`. No routine build/retest for docs-only edits.

[Installed-registry contract](../development/addon-installed-registry-contract.md) · [Source packaging](../development/addon-source-packaging.md) · [Media Tools audit](../development/rectools-cpp-import-audit.md) · [Full immutable previous roadmap](https://github.com/hotzenplotz5/vdr-suite/blob/739f5f5664ab06b3b956091c282f8371ccd7ce36/docs/planning/addon-platform-roadmap.md). The snapshot preserves all A1–A7, A2M/A4, MT.HA/LC and M1–M3 detailed architecture, evidence and accepted boundaries; earlier pending states do not supersede later merged source and recorded acceptance.
