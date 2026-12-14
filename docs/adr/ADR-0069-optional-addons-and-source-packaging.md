# ADR-0069: Optional Add-on Boundary and Source Packaging

> Numbering correction (2026-12-13): formerly published as ADR-0068 under
> the add-on-specific filename. The original decision and dated extensions
> remain unchanged. ADR-0068 denotes the separate router modularization
> checkpoint. This correction is not a new architecture decision.

## Status

Accepted as an architectural direction on 2026-10-08. The packageable scaffold delivered under `modules/` does **not** establish a runtime plugin loader or enabled media processing.

## Context

VDR-Suite already has internal domain modules, an in-browser `VdrSuitePlatform` module registry and empty `modules/{rectools,image,music}` placeholders. Internal C++ module boundaries are not a stable public ABI (ADR-0037). External VDR tools remain behind adapters (ADR-0005/0026); the daemon owns policy, jobs, metadata and APIs (ADR-0013/0043/0061).

Adding Rectools directly to core would couple import/optional transcode dependencies and unsafe legacy filesystem workflows to every installation. Building a general third-party C++ plugin ABI now would promise stability we cannot prove.

## Decision

VDR-Suite shall support **optional source-packageable add-ons** on top of existing Suite-owned services. Stage 1 is an inert, declarative add-on source/metadata/package contract; later product slices may add trusted adapters, workers and client UI through reviewed, versioned integration points.

### Ownership

- **Suite Core:** actor authentication/permissions, CSRF where relevant, backend registry/capabilities, protected API contracts, jobs/operation lifecycle, audit, VDR-native recording editing, media sessions and recording reconciliation.
- **Add-on:** a bounded domain handler, metadata or media workflow, optional UI bindings and capability declarations. It may maintain domain state only through an explicitly designed core-owned database/service boundary.
- **External processors:** restricted subprocess/worker behind the owning backend/Agent. They are not browser APIs, VDR plugin threads, database clients or independent schedulers.
- **Clients:** discover only server-authorized capabilities; a hidden menu item is not an authorization control.

### Mandatory Home performance and UI contract (maintainer, 2026-12-05)

Home's existing fast initial render, warm return, Live Hero and ongoing VDR
output/recording continuity take precedence over every optional add-on.
This is a binding design and implementation requirement for **all** current
and future add-ons, not merely an optimization task after feature delivery.

- Integrate with the existing Home composition, viewport demand, artwork
  and event-driven owners; never block the initial Home paint on optional
  capabilities, catalog, metadata, thumbnails, scans or external services.
- Reuse already authorized, bounded data and artwork where supported by
  the existing cache and session contracts. Avoid repeated catalog work
  on warm navigation, duplicate in-flight requests and initial SSE
  refreshes. Do not fetch a whole library to render a short rail.
- Schedule only bounded demand for visible or immediately approaching
  content, respecting the native provider's actual capacity and the
  existing priority of interactive playback. Do not burst requests for
  every tile, perform filesystem/network/SQL/decoding work on the VDR
  main thread, or introduce periodic polling, independent caches or
  speculative prefetch competing with Home or playback.
- A deferred request is not a performance fix if the same unbounded or
  redundant work is simply moved later. Prefer reduced work, cache hits,
  native bounded projections and incremental presentation.
- Match the existing Home visual language: consistent headings, compact
  cards, one clear primary action, secondary actions progressively
  disclosed. No technical control panels or repeated button walls on Home.
  Preserve the user's explicit rail order and test actual injected CSS
  and real composed runtime, not only static markup.
- Use the existing regression and real-device acceptance processes to
  demonstrate cold/warm Home behavior, optional rail loading, request
  counts, cache reuse, mobile interaction and uninterrupted TV/recording
  playback with the add-on enabled. A green CI alone is not evidence of
  physical performance. Report measured observations and remaining
  limitations honestly; no invented numeric performance claims.

Follow [the existing Home performance hardening contract](../development/post-phase-66-home-performance-hardening.md)
and [browser performance acceptance](../development/browser-performance-hardening-acceptance.md).
This requirement does not introduce new CI workflows, authorization
rules, installation gates or permissions.

### Module package metadata v1

Every `modules/<name>/` contains `addon.json`, `README.md` and `AGENTS.md`. The versioned JSON manifest has a strict schema and a unique module ID/package name. For the scaffold release its state is `scaffold`; **entrypoints, advertised capabilities, required permissions and dependencies are empty**. Presence/staging must never activate routes, inject frontend scripts, launch processes or grant rights.

`make stage-addon MODULE=<name> DESTDIR=<isolated-root> PREFIX=/usr` stages only this metadata and human documentation under `/usr/share/vdr-suite/addons/<name>/`. No optional add-on is part of base `make install`. An explicit `make build-addon-deb` can produce an inert `~scaffold1` binary Debian package from that source staging and user-supplied maintainer metadata; it does not install or activate anything. Full runnable add-on packages and Debian source-package metadata require implementation-specific dependency, maintainer and migration work.

Package builders must use the same staging contract rather than maintaining an independent file list. They must not install runtime components into live paths from a checkout. FHS paths, configuration ownership, upgrades, remove/purge and migration rules continue to be governed by ADR-0037.

### Future runtime activation gate

Before any manifest can declare runnable entrypoints/capabilities, add a separate approved design and tests for:
- signed/trusted or administrator-installed package provenance and version compatibility;
- fail-closed activation, provider presence/health and capability negotiation;
- least-privilege actor/operation permissions and backend/source scoping;
- versioned public API contracts, client feature discovery and UI asset ownership;
- isolated worker process, fixed command allowlist, safe path handling, job/idempotency/fencing and restart recovery where required;
- migrations, upgrades/rollback, optional dependency management and removal lifecycle;
- independent, safely package-staged install/test and real backend acceptance.

Do not expose an arbitrary dynamic library loader, arbitrary shell hooks or manifest-specified host paths as an extension API. No generic plug-in manager service should be created without a demonstrated runtime owner and failure model (ADR-0063).

### First proof: Media Tools

The Rectools-backed Media Tools add-on is the first intended runtime slice, limited to import, **read-only** media checking and later explicitly gated shrink. No repair/smart_repair, PES-to-TS, cutting, marks, rename or move. The existing Rectools source must be hardened before Suite can execute it; do not reuse the legacy world-writable worker.

Images and Music are independent media domains (not forced into VDR Recording identity). TVScraper is an existing native SuiteBridge-to-Core provider integration under ADR-0036, **not** an add-on. The optional add-on manifest/AGENTS/staging contract applies only to Media Tools, Images and Music.

## Verification, rollout and non-goals

`make check-addon-contract` must validate the source/manifest contract, unique IDs/packages and isolated metadata staging. It does not prove user-visible add-on execution. No live services, packages, VDR plugins or databases are touched by this scaffold.

Out of scope for this decision: dynamic third-party marketplace, untrusted arbitrary code execution, public C++ ABI, automatic `apt` installation from the Suite web UI, and activation of any Rectools mutation.

## Related

- [Modules overview](../../modules/README.md)
- [Source-package contract](../development/addon-source-packaging.md)
- [ADR-0037](ADR-0037-packaging-install-api-boundary.md)
- [ADR-0043](ADR-0043-job-claim-retry-saga-execution-model.md)
- [ADR-0063](ADR-0063-mutation-complexity-proportionality-reuse.md)

## C++ import implementation clarification (2026-10-08)

The first Media Tools implementation is being written in C++17 and built as an **optional, standalone CLI/library**, not as a port of Rectools' Bash worker. The old CLI remains available for existing installations but is **not** the execution provider for new Suite import. A later Slice must stage the architecture-specific executable in a distinct add-on package, define its constrained backend Agent invocation and enforce core-owned actor permissions, durable jobs and recording reconciliation before enabling capabilities. The metadata-only scaffold packages remain inert. No public C++ ABI is promised.

## Installed metadata registry extension (2026-10-08)

A distinct, read-only installed module inventory is now implemented by
`tools/addons/installed_registry.py` and tested with isolated installed
package roots. It uses the same source-manifest validator and a core-owned
list of reviewed module/package identities. A manifest cannot grant
capabilities, insert rights or activate itself. The `plan-enable` entrypoint
only explains why activation is denied and never changes state. **No production
module management API or activation flow is implied.** See the
[installed registry contract](../development/addon-installed-registry-contract.md).

## Activation-intent persistence proof (2026-10-09)

A separate internal SQLite repository now models *administrative intent*
per known module/backend with CAS revision, fail-closed global administrator
authorization and evidence requirements for future enable intentions. It
does **not** activate modules. No executor, daemon API, background service,
effective capability, upgrade migration or production DB schema activation
is introduced. The existing runtime trust, audit, grant-vocabulary and
backend reconciliation gates remain mandatory.

## Source layout clarification (2026-11-30)

The metadata contract in `modules/<name>/` is independent of the runnable implementation. Following Media Tools (`addons/media-tools/`), Image Gallery owns its domain sources, headers, tests, artwork and product documentation in `addons/image-gallery/`. `modules/image/` retains only its metadata contract. Existing daemon and browser integration, module identity, package name, staging targets and installed paths remain unchanged. Future implemented add-ons should follow this separation.
