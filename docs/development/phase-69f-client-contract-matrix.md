# Phase 69.F — Client Contract Matrix and Stable Integration Boundary

**2026-11-30 SSE and remaining callers:** 62 classified operations (53 base, five Genre, four Live Remote). The existing shared Browser SSE is versioned at `/api/v1/browser/events`; Device SSE remains separate. An exact-head inventory of 95 productive JS/HTML files found no consumer of the general Persons wrapper. It is retired; the recording-person search remains active on Public v1. Legacy server routes remain compatible. CI/hardware acceptance pending.

**2026-11-30 runtime-wrapper retirement:** 63 classified operations (54 base, five Genre, four Live Remote). An exact-head inventory of all 95 production frontend JS/HTML files found no caller of the old Overview or Status wrappers outside their own definitions/exports. Retired both wrappers without adding a public route, changing legacy diagnostic responses, or touching the active versioned selector/snapshot. Full CI and real VDR acceptance remain pending.

**2026-11-29 historical Recording identity:** 65 classified operations (56 base, five Genre, four Live Remote). The private existing folder route has a bounded `view=identity` projection for native-only historical cards. It reuses the backend-scoped recording cache and existing PublicRecordingIdentityRepository owner with a backend/native index. Native identities remain outside Public v1, no inventory page is read on current daemons, and canonical cards need no lookup. An older daemon returning its ordinary folder contract retains the interactive fallback. Errors do not trigger a retry. Browser metadata-read authorization parity remains open.

**2026-11-29 retired Recording browser:** 64 classified operations (55 base, five Genre, four Live Remote). Exact-head inventory of 95 productive JS/HTML files confirmed the retired `app.js` Recording browser was the sole caller of both private action wrappers. Removed its load/action/refresh wiring and the obsolete EPG change-feed dispatch. Recordings 2 owns public validation/execution and its existing SSE refresh. Server routes and older-daemon folder compatibility remain unchanged. Final candidate CI and hardware acceptance pending.

**2026-11-29 earlier browser inventory reconciliation:** 66 classified operations (57 base, five Genre, four Live Remote). Ten further caller-free private browser read wrappers (runtime/capabilities, default backend, EPG, metadata and recording cache status) were removed after a complete 95-file production inventory; server routes remain unchanged. The exact-head audit of 95 production frontend JS/HTML files found no caller of the private EPGSearch browser wrapper; its implementation/export and corresponding historical live inventory requirements are removed. The unused opaque-to-private Genre detail wrapper has also been removed. Twelve unused private timer/SearchTimer wrappers removed and ten existing public Native/Manual Timer wrappers newly included in the inventory. Browser Timer and SearchTimer operations use scoped Public-v1 contracts; legacy server routes remain for compatibility. Final CI and hardware acceptance pending.

**2026-11-27 browser inventory reconciliation:** 80 classified operations (70 base, six Genre, four Live Remote). Home movie and newly-recorded reads use the existing `view=movies` and `view=new` Public-v1 contracts. Their explicit older-daemon compatibility branches are read-only and never retry on authorization/provider failure. The new-recordings view uses compact cached card metadata and event-driven page reconciliation, preserving the previous card DOM and public-ID cache provenance. Recordings2 folder navigation consumes the public mixed page with opaque breadcrumbs, retains the current selected-detail compatibility bridge and keeps its MOVE target editor as a separately private workflow.

**2026-11-26 browser inventory reconciliation:** 77 classified operations (67 base, six Genre, four Live Remote). Public recording action, metadata trailer and Genre membership wrappers are source candidates; the legacy opaque-to-private recording detail bridge remains explicitly private. This does not expand the historical accepted reference-client contracts or establish hardware acceptance.

**2026-10-11 reconciliation:** The Phase-69.F **original eight accepted method/resource contracts** and their accepted reference-client coverage remain the frozen closeout baseline. Subsequent Account work extends the accepted inventory; the later Recording R2 collection is represented in the machine-readable `publicV1Resources` inventory as a separately gated candidate. The 2026-10-11 matrix currently contains **10 entries: nine accepted plus one named Recording candidate**; inclusion in the JSON array or merge into `main` does not itself promote R2 to accepted compatibility. The historical slice-specific statements below retain their acceptance-time meaning. See [Current State](../CURRENT.md).

## Status

**ACCEPTED — fourth bounded 69.F slice via PR #372.**

Accepted evidence:

```text
PR #372
accepted head=97739a82b59913edf268bc33beece1b074f58aec
merge/main=ca7ddce8c1f4dcd94960c87d49c87533c5b0630b
CI #9324 / run 36335165236 = SUCCESS (6/6)
```

The successor [Phase 69.F Public Backend Collection](phase-69f-public-backend-collection.md)
now stabilizes the Backend-discovery gap derived by this matrix.

Baseline:

```text
main=83bd7c3522d4cdaef6d24b529fc46c44994275b9
phase69=ACTIVE
slice=69.F
```

Binding architecture: [ADR-0048](../adr/ADR-0048-public-api-versioning-error-compatibility-contract.md).

Machine-readable inventory:
[phase-69f-client-contract-matrix.json](phase-69f-client-contract-matrix.json).

## Problem proved by the live repository

The first three 69.F slices removed unsafe fallback behavior from the bundled
browser. That does **not** make the remaining browser HTTP surface a stable API
for TV, mobile, desktop or Kodi clients.

The live repository currently contains 53 base `fetchClient*` wrappers plus
the Genre and Live Remote Client API extensions. Their routes span several
different contract classes:

- retained pre-v1 transition routes;
- first-party cache/session/helper surfaces;
- accepted bounded domain planes such as Broadcast Companion;
- a much smaller explicitly stabilized `/api/v1` surface.

Treating all browser routes as public would freeze implementation details that
ADR-0048 explicitly keeps outside the public compatibility promise.

## Original Phase-69.F stable public-v1 surface (acceptance-time baseline)

The matrix records only contracts that the current repository has deliberately
stabilized:

| Method | Resource | Stable meaning |
| --- | --- | --- |
| GET | `/api/v1` | Public API discovery and compatibility metadata. |
| GET | `/api/v1/capabilities` | Public API capability/compatibility policy discovery. |
| GET | `/api/v1/backends` | Actor-filtered minimal Backend discovery with stable `backendId ASC` keyset pagination. |
| GET | `/api/v1/operations/{operationId}` | Durable public mutation-operation read. |
| GET | `/api/v1/timer-assignments?backend={backendId}` | Backend-scoped keyset TimerAssignment collection. |
| GET | `/api/v1/timer-assignments/{timerAssignmentId}?backend={backendId}` | Backend-scoped TimerAssignment item read. |
| POST | `/api/v1/timer-assignments/{timerAssignmentId}?backend={backendId}` | Preconditions + Idempotency-Key protected native Timer CREATE admission for an existing assignment. |
| GET | `/api/v1/channels?backendId={backendId}` | Explicit-source federated Channel collection with keyset pagination and partial-source metadata. |

The R2 successor workstream adds a **candidate** `GET /api/v1/recordings?backendId={backendId}` public collection. It uses a Suite-owned opaque ID, `recordings.view` grants, a backend-bound cursor and a private-field-free response. This successor is **not accepted or deployed** until the recording identity lifecycle and focused build/security tests pass. The existing Phase 69.F acceptance remains unchanged.

No route is promoted by this slice. The matrix describes repository truth only.

## Why the existing browser wrappers are not migrated blindly

### Channels

`fetchClientChannels()` currently consumes `/api/vdr/channels`.
The accepted public `/api/v1/channels` contract is deliberately different:
it requires explicit backend sources, has stable keyset ordering/pagination and
reports partial-source state. It is therefore not a drop-in browser replacement.

`fetchClientChannelMoveAction()` has no public-v1 mutation equivalent.

### Timers

The browser Timer wrappers expose native/live Timer semantics.
Public v1 exposes Suite-owned `TimerAssignment` identity plus a specific
idempotent native CREATE admission on an existing assignment. Those are not the
same resource model.

### Capabilities

The former `fetchClientCapabilities()` wrapper read the VDR/backend capability report; it had no remaining production caller and was removed.
`GET /api/v1/capabilities` describes the public API contract and compatibility
policy. Replacing one with the other would destroy semantics rather than migrate
a route.

### Backends

The successor slice now stabilizes `GET /api/v1/backends` as minimal,
actor-filtered discovery. It intentionally exposes only `backendId`, `name`,
`enabled` and `online`; provider/backend implementation type stays private.

The bundled browser now uses the versioned first-party-private
`/api/v1/browser/backends` selector and scoped backend snapshot. Generic discovery
remains non-equivalent; registry order and presentation flags are preserved.

Therefore the current browser can legitimately keep transition routes while
new independent clients consume only the explicitly supported public contract
for domains that are already stabilized.

## Client classification rule

Every current browser Client API operation is classified exactly once in the
machine-readable matrix as one of:

- **pre-v1-transition** — Suite-owned and usable by current first-party code,
  but not a stable external compatibility promise;
- **first-party-private** — cache, browser-session, presentation, helper or
  lifecycle support that external clients must not copy;
- **bounded-domain-plane** — an accepted Suite-owned domain plane whose current
  browser contract is not implicitly part of public `/api/v1`.

This is intentionally stricter than saying “the web UI can call it, therefore
an app can call it.”

## Browser, TV, mobile, desktop and Kodi boundary

For independent clients the rule is now explicit:

1. use `/api/v1` only for the domain resources that are listed as stable;
2. do not infer public support from a route used by the bundled browser;
3. do not depend on Agent, SuiteBridge, provider/plugin, RESTfulAPI or SVDRP
   shapes;
4. do not copy EPG-cache, Recording-cache, preview-cache or browser-session
   helper routes into a third-party/client SDK;
5. MediaSession, Broadcast Companion and Legacy OSD remain their owning domain
   planes unless a later public-resource slice explicitly integrates them;
6. human-readable problem text is never machine control flow; clients branch on
   HTTP status, stable problem `code` and structured fields;
7. mutations never gain speculative fallback/retry behavior merely because an
   older alias exists.

The same public contract is intended for browser, TV, mobile, desktop, Kodi and
automation clients. Client-specific presentation and player engines remain
outside the platform resource contract.

## Public-v1 discovery reference client

The initial reference seam is accepted via PR #376.

After the dedicated fallback-hardening successors, the fresh live audit found a
different gap: the repository had stable public-v1 resources but no client/SDK
seam that consumed them. Blindly migrating the bundled browser remains invalid
because its Backend, Channel and Timer semantics are intentionally richer or
non-equivalent.

The bounded successor therefore adds
`clients/reference-js/public-v1-client.js` as a browser-independent reference
implementation for only these already-stable discovery contracts:

```text
GET /api/v1
GET /api/v1/capabilities
GET /api/v1/backends
```

The reference client accepts an injected fetch transport and caller-owned
headers/credentials. It does not invent login/session semantics, does not know
browser-session/cache/provider routes, performs no fallback/retry, and does not
publish a package. Its purpose is to prove that the stable public boundary can
be consumed independently before language/platform-specific TV, mobile,
desktop or Kodi clients are implemented.

## Public-v1 Channel reference extension

The Channel reference extension is accepted via PR #377.

The fresh post-#376 audit selects the existing public Channel collection as the
next bounded external-client read. It is already stabilized by Phase 69.D and
forms a direct dependency chain after Backend discovery:

```text
GET /api/v1/backends
  -> choose 1..16 authorized backendId values
  -> GET /api/v1/channels?backendId=...
```

The reference client preserves the existing Channel contract rather than
inventing a simpler browser-like route: explicit source selection is mandatory,
ordering remains `backendId ASC, channelId ASC`, keyset cursor semantics stay
opaque, and `meta.partial` / per-source failure evidence is returned unchanged.
No retry, source substitution or legacy `/api/vdr/channels` fallback is added.

TimerAssignment and Operation reads are intentionally not bundled into this
slice because they introduce separate backend-scope/ETag/operation-lifecycle
client responsibilities.

## Public-v1 TimerAssignment collection reference extension

The TimerAssignment collection reference extension is accepted via PR #378.

The fresh post-#377 audit selects the existing single-backend public
TimerAssignment collection as the next bounded external-client read:

```text
GET /api/v1/backends
  -> choose one authorized backendId
  -> GET /api/v1/timer-assignments?backend=...
```

This collection is Suite-owned and performs no backend/provider/native-VDR I/O.
The reference client preserves the accepted `timerAssignmentId ASC` keyset
contract, bounded `limit`, opaque `cursor`, `meta.partial=false`, and
structured repository failure. It does not invent collection ETags, offset
pagination, multi-backend aggregation or a legacy native-Timer fallback.

TimerAssignment item ETag/conditional reads and Operation reads remain separate
successor slices because they introduce resource-revision or mutation-lifecycle
client responsibilities.

## Public-v1 TimerAssignment item reference extension

The TimerAssignment item reference extension is accepted via PR #379.

The fresh post-#378 audit selects the existing public TimerAssignment item as
the next bounded external-client read. The accepted collection gives the client
the exact pair required by the item contract:

```text
timerAssignmentId + backendId
  -> GET /api/v1/timer-assignments/{timerAssignmentId}?backend={backendId}
```

The item is revisioned. The reference client therefore exposes the strong opaque
`ETag` returned by the server and supports caller-supplied
`If-None-Match`. A bodyless `304` is a successful conditional-read result,
not an HTTP error. The client does not decode or manufacture ETags.

This slice does not add mutation `If-Match`, Timer CREATE, native Timer
semantics or durable Operation reads.

## Public-v1 Timer CREATE admission reference extension

The Timer CREATE admission reference extension is accepted via PR #380.

The fresh post-#379 audit proves the remaining stable mutation/read pair has a
strict dependency order:

```text
TimerAssignment item GET
  -> caller holds opaque ETag
  -> POST /api/v1/timer-assignments/{timerAssignmentId}?backend={backendId}
     If-Match: <opaque ETag>
     Idempotency-Key: <caller-owned key>
  -> 202 + Location + operationId + Operation ETag
  -> durable Operation GET (separate successor)
```

The reference client therefore consumes the accepted Timer CREATE admission
before adding Operation reconciliation. It does not generate idempotency keys,
decode ETags, retry failed/unknown submissions, or poll the returned Operation
automatically. Exact replay remains an explicit caller action using the same
If-Match and Idempotency-Key as required by the accepted server contract.

## Public-v1 durable Operation reference extension

The fresh post-#380 audit selects the durable Operation item as the final
stable-contract reference-client gap:

```text
POST Timer CREATE admission
  -> 202 + operationId + Location + Operation ETag
  -> GET /api/v1/operations/{operationId}
     [If-None-Match: <opaque Operation ETag>]
```

The read remains explicit and actor-owned. The reference client exposes the
server ETag, supports caller-supplied `If-None-Match`, and represents a
bodyless `304` as a successful conditional-read result. It does not interpret
HTTP 200 as mutation success; callers inspect the public Operation `state`.

No Operation collection, cancellation endpoint, mutation helper, timer or
polling loop is added.

After this candidate, the union of reference-client resources equals the eight
stable public-v1 method/resource contracts exactly. The next justified work is
therefore a fresh 69.F/Phase-69 closeout audit, not another inferred public
route.

## 69.F closeout state

The accepted reference-client resource union now equals the stable public-v1
method/resource inventory exactly:

```text
8 stable public-v1 contracts
8 reference-covered contracts
0 uncovered stable contracts
0 extra inferred public contracts
```

All explicit browser route fallbacks inventoried by 69.E/69.F are retired.
Domains still classified `missing-public-v1` remain intentionally pre-v1;
Phase 69 does not manufacture Recording, ProgramEvent/EPG, SearchTimer,
metadata/person, global-search or Genre public resources merely to expand the
surface.

The live post-#381 audit therefore finds no further bounded 69.F runtime/client
slice. The successor is [Phase 69 Closeout](phase-69-closeout.md). Phase 70 is
not started by this result.

## Explicit fallback debt and successor status

No catch-all browser route fallback remains in the current Client API.

The former Timer fallback:

```text
/api/vdr/timers/live
-> /api/vdr/timers
```

is retired by the dedicated Timer successor slice. The routes remain distinct
pre-v1 reads: the live route is the browser owner, while
`VdrController::getLiveTimers()` keeps the explicit server-side decision to
return snapshot timers only when the live VDR service itself is unavailable.
An arbitrary HTTP/auth/backend failure no longer causes a second browser request
with different semantics.

The former Home EPG fallback:

```text
/api/epg/now-next?from=-1
-> /api/vdr/events
```

was Home/LiveTV-sensitive and therefore was not removed as generic alias
cleanup. Its dedicated successor slice proved that the two paths have different
server owners and retired only the arbitrary-error alternate-source retry while
preserving the canonical EPG route and fail-soft empty-event behavior. No
public-v1 ProgramEvent contract is implied by that client hardening.

## Derived Backend gap — successor status

The matrix originally proved that stable Channel and TimerAssignment resources
required explicit backend identifiers while public Backend discovery was
missing. That gap is now **stabilized by the successor Backend collection slice**:

```text
GET /api/v1/backends
```

The successor is intentionally not a declaration that legacy `/api/backends`
has become deprecated or that the bundled browser can switch paths unchanged.
Its representation and authorization semantics are narrower and public-client
oriented.

After Backend discovery, this matrix deliberately does **not** preselect another
public route. The next 69.F runtime candidate requires a **fresh live audit** of
remaining client gaps, dependency order and already-stable domain contracts.

## Guard contract

The dedicated architecture guard must fail when:

- a current base/Genre/Live-Remote Client API operation is not classified;
- one operation is classified twice;
- an unknown classification is introduced;
- the browser Client API starts consuming `/api/v1` without the matrix being
  intentionally advanced;
- the declared stable public resources disappear from the accepted runtime/docs;
- a new public resource is introduced without an explicit contract-inventory successor;
- `/api/v1/program-events` or `/api/v1/search-timers` is silently invented;
- the stabilized `/api/v1/backends` contract disappears or is treated as a
  drop-in legacy-browser replacement;
- the retired Timer live/snapshot fallback or generic
  `requestJsonWithFallback()` helper is reintroduced;
- the retired Home EPG alternate-source fallback is reintroduced;
- Browser-session routes are presented as a generic app authentication
  contract.

## Acceptance boundary

This slice changes documentation and architecture guards only.

It changes no daemon runtime, public route implementation, authorization,
native VDR behavior, SuiteBridge/Agent transport, Home lifecycle or LiveTV
playback. No real-yaVDR native-effect acceptance is required.

Acceptance requires the exact branch head to pass the complete repository CI
graph. Merge still requires explicit user approval.

## API-v1 finalization successor: combined search

The browser's `fetchClientGlobalSearch` now uses the scoped GET
`/api/v1/search` for its standard query, with existing public Recording and
EPG artwork resources. Both existing read grants apply to the same backend.
The historic accepted resource/reference counts above remain unchanged;
this is a source candidate until exact-head CI and deployed parity are proven.
The old authenticated browser route is retained for unsupported legacy query
shapes, older daemons, and explicitly typed browser-only permission cases;
no retry on authentication loss, revoked actors, transport or server failures.
Canonical Recording hits now open through the Public-v1 detail owner. Legacy hits retain their existing compatibility path.
