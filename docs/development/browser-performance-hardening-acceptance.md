# Browser performance hardening acceptance

**Current status:** [CURRENT](../CURRENT.md) owns live PERF status; [strict roadmap](../planning/roadmap.md) owns sequence. This document contains the measurement procedure and dated historical evidence. Actual installed end-to-end comparison remains open. The original Series DOM/revalidation slice was accepted on real yaVDR at `1b90f52066b717f82bf787599ae03bba17055a71`; older PR #270 and Phase 67 statements belong to that historical slice.

## Baseline and reproduced failures

Baseline: `8bdf508908454a43c3e00466d93037bb95f7dc17` on both main and the
`work/post-editing-browser-performance-hardening` branch, verified remotely
on 2026-09-08. Node.js used locally: 24.19.0 on Windows.

New assertions failed against the baseline:

- `test_phase66_series_return_scroll.js`: an unchanged detail projection
  detached the actual episode rail.
- `test_post_phase66_recording_discovery_performance.js`: same-backend
  revalidation detached the valid Series rail while metadata was pending.

Those regressions pass with the candidate correction. Existing progressive
tests use DOM doubles; their missing native `insertBefore` operation was added
to model the in-place reconciliation. No production fallback is added for a
test double. The unrelated inline-discovery timer test failed once locally and
passed on a focused rerun; hosted frontend CI must still be inspected.

## Automated gates

Run the existing `test-phase66-recording-discovery-frontend` surface. It includes
production composition, pagination, native metadata, navigation, Home retention,
warm reuse, interrupted work and backend/generation fencing. New assertions cover
retention while revalidating and stable season/episode rails during metadata updates.
Check syntax and diff whitespace. Hosted `frontend-regression-test` is required
before a targeted frontend installation; follow current root AGENTS.md for the authorized merge and applicable required checks; no blanket additional full-CI merge gate.

## Real-browser acceptance procedure

Record exact source commit, installed file SHA-256, browser/version, backend,
inventory size and viewport. Recreate the Home/Discovery owner after installing
through `install-phase66-recording-discovery-assets PREFIX=/usr`; no daemon
replacement, recording mutation or broad installation is required for this slice.

1. Load Home cold. Initial Series population must still be progressive. Scroll
   the rail well right, focus a card and retain its visible identity.
2. Allow an actual unsettled metadata retry (at least 65 seconds); record that
   the same rail, focus and horizontal position survive. Unchanged projections
   must produce zero subtree mutations; enrichment affects only relevant cards.
3. Open a Series and a season. Repeat metadata completion with those selections
   active. Keep the actual season/episode rail, horizontal position and focus.
   Open an episode and return through the canonical Recording detail callback.
4. Return to the Series list and verify its previous position. Exercise lower
   Home navigation and remote-control Home after leaving Home for over 65 seconds.
5. Trigger the existing explicit refresh. Observe retained valid UI while reads
   are pending, no loading replacement, and fresh authoritative results afterward.
   A transient failure retains UI but never marks it warm. A confirmed empty
   result withdraws old data. Backend changes must never display old-backend data.
6. Measure cold/warm cover requests, cache hits and transfer sizes, image decode,
   DOM changes, long tasks and input latency. Compare equivalent actions on the
   same inventory. Use these results to choose slices 2–4 in the plan.

Backend switch may be marked unavailable only with an explicit environment
reason; automated fencing coverage remains required. No synthetic result counts
as successful installed-runtime acceptance.

## Current environment gate

**Historical environment observation (08.09.2026), not a present host-access blocker.**

On 2026-09-08 the existing Edge tab at `https://yavdr/vdr-suite/frontend/`
showed `Nicht angemeldet`, backend loading `Failed to fetch` and no selected
backend. A read-only SSH connection to the known host `192.168.178.38` timed out.
No runtime installation was attempted. That historical real-system test required an
accessible yaVDR host and authenticated working browser session, followed by
verified candidate installation and the observations above.

The user explicitly requested continuing without yaVDR access. Runtime
installation and real-inventory measurements remain pending under that scope.

## Controlled real-browser regression evidence

On 2026-09-08 Edge 152 on Windows, viewport 2552 x 1274, ran the production
renderer in `web/frontend/tests/browser-performance.html`. Source candidate:
`a0771064acd723fa9d7caaf21dd5d9097e63cebc`. The same fixture against baseline
`8bdf508908454a43c3e00466d93037bb95f7dc17` failed ten of 24 assertions; the
candidate passed all 24. Baseline failures covered insertion focus, list identity
and scroll after detail return, unchanged-detail mutations and summary-update
episode rail/focus/scroll retention. The existing top-list no-op optimization
already passed on main and is not claimed as a new optimization.

One 20-iteration sample per inventory size, synthetic poster-free cards, includes
forced browser layout (milliseconds; timings are descriptive, not a speedup claim):

| Series | Baseline cold | Candidate cold | Baseline no-op median / P95 | Candidate no-op median / P95 | No-op mutations, both |
| --- | --- | --- | --- | --- | --- |
| 100 | 4.1 | 7.0 | 0.1 / 0.2 | 0.1 / 0.2 | 0 |
| 1000 | 29.6 | 40.6 | 1.2 / 1.6 | 0.7 / 2.2 | 0 |

Single-card enrichment generated eight mutation records, all within that card.
The actual browser confirmed focus and scroll retention on insertion and detail
return, and zero mutations for an unchanged open detail. The sample does not
measure production cover transfer, decoding, HTTP cache behavior or input latency
and does not justify virtualization by itself.

Reproduce from the checkout with `node tools/serve_browser_performance.js`, open
`http://127.0.0.1:18765/web/frontend/tests/browser-performance.html`, and click
`Run browser regressions`. Append `?baseline=1` for the exact baseline. The server
only exposes the fixture and renderer on loopback, performs no backend requests
and stops with Ctrl+C. No runtime installation is involved.

The canonical metadata retry regression additionally exercises user-style
Series-card click, season-button click and the real retry timer, then verifies
preserved rails, scroll and selection without restarting Discovery queries.

## Completion coalescing regression

The focused lifecycle fixture leaves one non-representative native metadata
read pending after the first visible Home refresh. A second Home refresh on the
same generation previously produced two Series scans. The bounded correction
keeps one scan and one pending native read by returning the existing completion
promise. The projection becomes warm only after the tail settles. Explicit
refresh, Home-exit invalidation and backend change each still start fresh work;
the old completion cannot replace the new card or certify another backend warm.

These deterministic tests pass locally. They establish request coalescing for
that exact lifecycle gap, not a measured production latency improvement.

## Publication evidence

First product commit: `a0771064acd723fa9d7caaf21dd5d9097e63cebc`,
[Draft PR #270](https://github.com/hotzenplotz5/vdr-suite/pull/270).
Hosted `frontend-regression-test` passed on that commit in
[VDR-Suite CI #8856, run 34193007136](https://github.com/hotzenplotz5/vdr-suite/actions/runs/34193007136).
This is a completed frontend-job result, not a claim that the entire workflow
or the real runtime was accepted. Final-head CI is checked separately.

## Real yaVDR acceptance checkpoint — 2026-09-08

The previously unavailable host and authenticated browser became accessible. The user completed the instructed real-browser workflow and reported "Funktioniert perfekt". This accepts the bounded Series DOM/revalidation behavior on the installed candidate, not the remaining measurement-gated performance work.

- Source and clean isolated checkout: `1b90f52066b717f82bf787599ae03bba17055a71`, `/root/vdr-suite-browser-performance-test`.
- The installed `home-recording-discovery-bootstrap.js` SHA-256 matched the candidate: `878a10ec8c7925ea1a94fd1722567b1e5953fcfd3c7ba4b076fec7787c45a2cf`.
- The installed `home-recording-discovery.js` SHA-256 matched the candidate: `6602329be8d538e4690de12bcdb9f71f185df7321f85ccc4e532918eaf6710b4`.
- The production HTTP response for `/frontend/home-recording-discovery.js` was verified byte-for-byte against the installed primary file, two newlines and `home-recently-watched.js`: 116978 bytes, SHA-256 `af8765edfce64979af8d7f6cde29992ebe1a23d1ff5744f78cbec9f717f7a708`, comparison RC=0 and Node syntax RC=0. The larger response is the intended server-side bundle, not evidence of a stale asset.
- The user confirmed successful browser authentication and the instructed Home/Series/season/episode navigation, position-retention, waiting and refresh checks. No defect was reported. Exact browser version, viewport, backend identity, inventory count, retry timestamps and production performance measurements were not captured in this acceptance exchange.
- The deployed files were already identical before this checkpoint. No installation, daemon replacement, service restart or Recording mutation was performed. The local self-signed HTTPS certificate required `curl -k` for these controlled localhost-origin diagnostics; no global certificate verification setting was changed.
- The prior completed six-job CI remains [#8876 / run 34208859246](https://github.com/hotzenplotz5/vdr-suite/actions/runs/34208859246) on the accepted product head. This is separate from the final CI required after branch reconciliation.

The accepted product behavior is unchanged by the subsequent documentation and merge-history reconciliation. The branch was merged with current main `0ad3296f402b4af0c0be5c0e72959eb66826bd8c` in reconciliation commit `303892a5a704a8b55b53417cc301e35acfad3bde`, preserving both histories and the current Makefile's HTTP deadline and optional diagnostics hooks. The additional HTTP/RMARKS recovery is not claimed to have been installed on yaVDR.

### Remaining evidence boundaries

This user-reported acceptance does not establish forced transient-failure or backend-switch behavior, exact DOM mutation counts in production, measured cover transfer/decode/cache performance, long-task or input-latency improvements, or a need for virtualization. Those remain separately gated by the existing automated contracts and real-inventory measurements. No new full-system runtime acceptance, recording cut or Phase 67 kickoff is implied.


### Native editing event-owned verification (candidate)

The shared Recording SSE source routes `recordingMarks`, `recordingCut`, cache
completion, resync and reconnect to the mounted editor. Explicit refresh and
visibility restoration also recover pending readbacks. No recurring status or
mutation replay timer remains in the editor. Exactly one mutation POST per
explicit intent; subsequent verification uses GET with the exact operation ID.
Unknown outcomes remain unresolved without automatic redispatch. Automated
fixtures exercise idle traffic, pending hints, native completion, exact identity
and result projection; real VDR/browser acceptance is still open.


### Media Check completion (PERF-E2E.4)

Source candidate: replace the Recording Hero's two-second Media Check status
poll with a backend-scoped completion hint from the existing worker. The
worker wakes Core after storing its terminal report (including incomplete
reports); Core publishes only the narrow domain. The existing status API
remains the actor-authorized report authority. Initial, reconnect, resync,
matching events and explicit manual refresh perform readback. No worker,
permission, API route or playback owner is added. A backend subscriber can
infer that a check completed but receives no check ID or report. Idle running
check saves about 30 HTTP reads/minute by cadence calculation, not measured.
Tests exercise the existing Hero button, in-flight event coalescing, cleanup,
and native completion wakeup. Hosted CI and real acceptance pending.


### Home Series metadata retry retirement (PERF-E2E.4)

The native enrichment service already queues a presentation change after a
persisted Found or NotFound result. The browser now uses the existing scoped
recordings feed, retaining IDs through superseding batches and accepting the
terminal negative result as well as found metadata. Unresolved/in-flight
metadata is rechecked once on reconnect/resync/return, with bounded targeted
readback. The 2–60 second retry timer is removed. Explicit detail enrichment
and the server's own metadata scheduling are unchanged. No promise of a
terminal result while the provider remains unavailable. Regression coverage
and hosted CI apply to source behavior, real Home acceptance remains open.

## December 1, 2026 — readiness, idle work and visibility

The cumulative source head `a56c0b644e62e5603c72271e74324fff4a4f5a93`
passed all five hosted workflows. Later candidates are separate CI/field
acceptance checkpoints. EPG and session readiness, SearchTimer editor readiness,
EPG metadata demand wakeup and HEVC interruptible recovery preserve their
existing owners, scheduled maintenance and failure recovery.

| Candidate | Source behavior | Evidence |
| --- | --- | --- |
| `a35f191dce71` | Recording cache waits for queued work or the existing metadata deadline when completely idle | Isolated native queue test; cadence calculation: up to 60 to 1 idle maintenance cycles/minute (98.3% fewer for that worker, not CPU utilization) |
| `92b1d93c0d5d` | Device category lazy mount, hidden category/tab suspension, immediate visible refresh, owner teardown | 160 isolated JavaScript assertions on existing production composition; calculated up to six fewer recurring HTTP reads/minute per hidden browser plus applicable activation reads |
| `2f523ea7b9c0` | Terminal HbbTV media reads stop, late responses cannot reattach media, unchanged geometry avoids redundant layout | 88 isolated JavaScript assertions; both regressions reproduced against preceding source |
| HEVC Publish inventory demand | Load committed inventory after operation identity and trusted-source checks, once per refresh | Existing structural regression extended; no change to native verification or mutation dispatch |

The counts above are synthetic/structural evidence or cadence calculations,
not production latency or power measurements. Active HbbTV and pairing
polling is not fully replaced by SSE: equivalent provider and authorization
contracts are required. No external provider changes or production installation.

For the remaining real acceptance, capture matched cold/warm runs on the same
inventory and client, HTTP request counts and transfer sizes, daemon/Agent CPU
and wakeups, browser long tasks/layout and input latency, and native
VDR/MainThreadHook/SNAP timing. Exercise device-category/tab transitions,
pending-to-terminal HbbTV transitions and exact HEVC recovery with eligible
and empty queues. Record the installed source/package identity and any
unavailable scenarios rather than treating an isolated test as field evidence.

### Playback history and revision lookups (December 1)

The preceding cumulative candidate `d39e37af5780fa1390b8a57afecd952fc68c6b77`
passed all five workflows ([Core CI #13620](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46690277696)).
The subsequent history changes replace per-item full catalog scans with exact
indexed reads, use the existing actor/backend/native revision index, and restrict
list projection to the requested internal recording IDs. Preserve the existing
catalog sort, backend scope, legacy aliases, progress tombstones and JSON shape.
An isolated SQLite experiment using 10,003 synthetic rows confirmed use of both
new Recording indexes and equivalent sorted duplicate/backend results. This is
query-plan and semantic evidence, not an installed daemon or real latency test.
The native repository fixtures cover duplicate IDs, missing/empty subsets,
backend isolation, variable-limit fallback, rebind and CAS tombstones. Final
hosted CI and field measurements remain separate checkpoints.

### Genre and EPG database projection (December 1)

Genre EPG pagination now projects only selected identities into full payload,
using the existing backend/type/source/genre index for membership. The manual
recording projection uses existing native/cache-key and manual resource indexes
and preserves the prior effective native ID and missing-cache alias fallback.
Now/Next retains one statement and numeric timestamp ordering, but carries
only backend/channel/event keys through the ranking window. The existing
native tests cover pagination, overlap boundaries, aliases, duplicate channel
requests, same-time ordering, payload integrity and backend isolation.

Isolated in-memory SQLite fixture results (single measurements; synthetic,
not installed VDR or whole-page latency; 2,048-byte synthetic descriptions):

| Query | Fixture | Old | New | Evidence |
| --- | --- | ---: | ---: | --- |
| Genre EPG movie page | 40,000 bindings across two backends, 48 results | 63.03 ms | 29.23 ms | 1,126,400 to 745,100 approximate SQLite VM instructions |
| Genre EPG film subgenre page | same fixture | 47.22 ms | 30.11 ms | 1,071,700 to 846,700 approximate VM instructions |
| Now/Next per channel | 80,000 events / 80 channels, 160 results | 628.3 ms | 108.2 ms | complete returned rows equal; no new index |
| Manual recording metadata | 5,002 selected backend rows; two requested native IDs | 5,002 rows | 3 rows | exact matching rows preserved, including alias and collision rejection |

Genre EPG old/new results matched in twelve backend/subgenre/offset
comparisons. The exact SQLite query plans showed the existing composite
assignment and recording/manual indexes; the narrow Now/Next rank can use the
existing covering time-expression index without loading descriptions for all
ranked rows. Measurements are indicative only, not latency guarantees.
Hosted CI and field measurements remain separate checkpoints.

The analogous Recording Genre projection was measured in a separate synthetic
fixture with 20,000 target bindings across two backends and 8,192-byte metadata
payloads. Three repeated reads of a 48-record page took 178.36/187.42/182.00 ms
before and 24.60/24.72/25.06 ms after the narrow selection (median 182.00 vs
24.72 ms). Six old/new backend/offset comparisons matched, including missing
cache rows and locked manual metadata suppressing native genre evidence.
The product query additionally defines a target-ID tie break for equal start
and title; native pagination coverage was extended for this previously
unspecified order. The enrichment-candidate query was also evaluated: a narrow
projection alone had less consistent benefit because freshness/priority lookups
dominated, so its established query was retained. No production claims.

## Synchronous Core HTTP handlers and backpressure (2026-12-01)

Source baseline: `28101200cf0de523b30f3e84d53306f2b7e4345a` on main. Source slices: `f214e5fd137a`, `bad3f22ba009`, `47703b580608` and the accompanying SQLite mutex trace. Hosted CI must be checked on the actual resulting HEAD; this entry is not a CI or installed-runtime acceptance claim.

### Confirmed architecture and remaining risks

- `SimpleHttpListener::runUntilStopped` accepts one connection, reads/parses, invokes `server_.handleRequest` and runs lifecycle ticks on the same thread. `ApiRouter` remains synchronous. Existing artwork, stream, browser/device/Agent SSE writers isolate transport, not handler execution. Established SSE writers can drain queued frames independently; lifecycle publication and new subscriptions may still wait for a handler.
- `DaemonCacheRefreshExecutionGate` serializes EPG/Recording refresh work. HEVC Publish recovery previously retained it during FFprobe (configured 120 s process timeout, not a measured stall). The same worker now drops only that lease during the probe and reacquires on success or exception; current native inventory, directory and first-segment identity are rechecked before the existing durable CAS transition and SSE path.
- `Database::acquireTransactionLease` serializes writers by SQLite filename across connections; SQLite busy timeout is 5000 ms. Preserve transaction semantics and avoid arbitrary parallel routing. The new wait timing excludes SQLite's own busy wait, transaction duration and filename registry lookup.
- `DaemonRuntimePolling::pollVdrAndUpdateChangeFeed` includes synchronous backend polling and native Timer readback. `DaemonMediaShrinkPlanRuntime::reviewStatus` can synchronously verify a staged candidate with a 120 s process runner. This remains a concrete handler risk; do not remove its current evidence requirement or claim it fixed by Publish recovery. Other native/provider, HbbTV, session and metadata calls require route-specific measurement and ownership review.
- A slow ordinary response previously occupied the listener even while the eventfd allowed lifecycle work. The candidate attempts nonblocking delivery first, then uses a lazy instance of the existing buffered writer (one worker, four pending) for the unsent suffix; no new HTTP handler or rejection. Queue saturation/allocation failure retains original synchronous fallback. Slow request reception and genuinely slow handlers are not solved by this change.

### Evidence and acceptance

Isolated C++17 `-O2` synthetic model, 11 samples per variant, median, equal payload/output assertions: 2 MiB request in 4096-byte fragments, repeated whole-body copy/header parsing versus append-only body **29.1882 / 0.223236 ms**; 16 MiB response, whole-body stringstream then `str()` versus header stream and payload append **17.7387 / 1.68016 ms**. This measures a standalone model of the copy paths, not the complete production parser, socket throughput, CPU consumption or real VDR latency.

Existing native tests extended: `test-http-listener-partial-request-timeout` checks exact binary payload and a second client receiving a health response before draining a blocked 16 MiB response, after lifecycle publication; `test-recording-cache-refresh-queue` verifies the same refresh mutex is available during the probe callback and reacquired after success/exception. The existing HEVC structural regression checks production use/revalidation. Verify all corresponding jobs at the final source SHA; do not equate adding assertions with passing them.

With `VDR_SUITE_CORE_PERF_TRACE=1`, correlate `http.request_read_parse`, `handler.*`, `http.serialization`, `http.lifecycle_tick`, `http.socket_write`, `http.socket_write_queue`, `http.socket_write_async`, `sqlite.transaction_mutex_wait` and existing SSE queue/write timings. Fixed labels and monotonic durations only. Receive/parse starts after accept (not kernel backlog); handler timing includes domain calls and JSON construction; serialization here is HTTP wire formatting. Socket queue time is not client reception. SQLite engine waits, transaction duration, external RPC spans and pre-accept delay are not separately measured by this slice. Nested/overlapping spans must not be summed.

Remaining real acceptance: record exact installed code, same inventory and clients; compare p50/p95/max for independent navigation/status, heartbeat and SSE while provider/DB operations are slow, while multiple clients connect, and after disconnect/timeout/reconnect. Exercise native provider unavailability and staged-review verification independently. Preserve authentication, operation ordering, SQLite and existing SSE ownership. No installation on productive yaVDR as part of this source work; no complete HTTP.1–6 or PERF-E2E closure claimed.

### Passive native Timer refresh: reuse complete paired evidence

The existing passive freshness selection is bounded to four managed bindings. The productive reader still requires two direct HTTP results whose complete identity sets agree. A pass-local snapshot now reuses that validated pair for exact present observations from the same backend and generation, keeps the actual first observation time and retains the existing 30-second finish-age, live Agent and repository revision/operation checks. The snapshot is discarded at the end of the passive loop. Failed/inconsistent pairs never seed it. The original mutation `read()` path always issues independent reads; no cached evidence is used for mutation verification. The existing native inventory test asserts four same-backend bindings with two provider calls, missing ID, generation/backend changes, expiration, next-pass refresh, mutation bypass and inconsistent-pair recovery. The calculated request count is eight to two in the successful four-binding case, not a measured network/production latency. Existing `VDR_SUITE_CORE_PERF_TRACE` adds `lifecycle.*` fixed-label subphase timings for native polling and readback. The serial lifecycle and staged HEVC review risk remain open.

### Native Timer completion snapshot refresh scope

Previously a single completed Timer operation raised a global refresh flag and every configured backend received two further inventory calls. Any failed backend kept the flag true, including for all successful or unrelated providers. Existing productive completion summaries now identify the affected backend; the lifecycle accumulates those IDs, requests the same strict inventory and mapped Timer read only for pending backends, retires each after its successful snapshot update and retains the existing scoped change event. A subsequent operation on the same backend can schedule it again. The old normal provider polling is unchanged. For three backends and one completion this changes the explicit refresh from six to two provider calls in the successful case; an unavailable unrelated backend no longer retains the completed backend's explicit retry. This is a calculated request count, not measured native latency. The existing CREATE runtime test verifies exact backend completion and no terminal replay; structural checks cover all three productive owners and the refresh filter/retirement. Real failure/recovery and multi-backend acceptance remain open.

### Staged HEVC review GET: deferred read-only body

The staged review route previously called the full independent FFprobe verification on the listener, even though its verifier already runs on the existing HEVC recovery thread. Keep the existing route admission, exact durable review lookup and Publish capability on the HTTP owner. The native listener now executes only the read-only staged body (full same verifier including canonical source recheck) on a separate lazy instance of the existing buffered response writer. No response bytes are sent until the actual verification result is known; no cached/optimistic publish availability, mutation dispatch, new provider contract, authorization or retry mechanism. The normal read-only repositories retain their existing synchronization. Direct/in-process callers and non-staged responses remain synchronous. One worker and four pending reviews are isolated from ordinary response, image, stream and SSE capacity; saturation/resource failure retains the original synchronous behavior. Shutdown joins active work and discards queued reads as existing buffered image shutdown does. `http.media_shrink_review_queue` and `http.media_shrink_review_readback` trace actual queue and body time. The native listener regression uses a condition-variable-held review callback to require fast status, rejected unauthenticated request and lifecycle publication before release. Existing Media Tools API fixture checks actor/backend scope, response parity and synchronous publishing-state behavior. No real FFprobe latency or complete dispatcher independence claimed; lifecycle provider polling and slow upload admission remain open.

### Incomplete HTTP receive isolation (single dispatch owner)

The listener formerly waited on one accepted socket through its complete headers and body. Now a single poll services the kernel listen queues, existing lifecycle eventfd and pending request byte assembly, with a 64 KiB per-socket read quantum. The existing parser, content-length semantics, socket idle timeout, TCP/local peer authorization and serial router dispatch remain unchanged. The in-flight set for each transport is sized from the existing listen backlog; saturation leaves new clients in the kernel backlog rather than introducing a new rejection. Incomplete sockets are closed on their existing inactivity timeout/disconnect or shutdown, not dispatched as a request. No concurrent API handlers, extra polling worker, request-size restrictions or new security rules. The native regression holds an incomplete header and incomplete body until a third request returns, then completes both and checks the exact dispatch count; existing native OSD/timeout/fragmented payload/wake tests remain. This is a deterministic concurrency test, not a measured real VDR performance claim. Saturation, memory under concurrent uploads, and synchronous provider/lifecycle work remain limitations.

### Snapshot partial-update copy elimination

The existing serial backend polling owner updates individual VDR domains through SnapshotCacheService. Previously each scoped partial update copied the entire snapshot into a temporary, again into SnapshotCache::updateForBackend's temporary, then into both scoped and legacy storage. Now the cache privately assigns the changed domain to scoped and already-current legacy views; a backend switch still copies the full scoped view once to preserve last-updated-backend compatibility. Scoped event merge/recording removal copy only their own vector, and full updates move the final scoped copy. Generation increments, preview-cache updates, backend isolation, empty/new backends and legacy unscoped semantics remain unchanged. No new ownership, caching, locking or parallel dispatch. The existing native snapshot service fixture checks a 4096-event backend's unrelated storage and contents, generation, legacy view, backend switching and creation. Actual time and memory savings require separate measurement; native provider waits remain open.

### Failed change-state observation and stale cycle hints

`RestfulApiVdrAdapter` historically returned a default counter value on any non-200 `/change-state.json`. Once a snapshot existed that could appear as a real counter reset and trigger further native reads and invalidation. Retain the old empty result and add transport availability to the observation; the existing poll owner does not compare unavailable reads to its last successful counters. This is not a new provider capability or startup restriction: the first lightweight startup snapshot remains unchanged, including MLD/older providers returning 404. Clear change events and update plan before each attempt and on exceptions, avoiding stale SSE publication/refresh scheduling from an earlier or incomplete cycle. Existing cadence and valid counter semantics remain unchanged. The native adapter regression checks non-200 and 404; the polling fixture checks a failed read after a real change, no further domain requests or snapshot changes, unchanged recovery, a new change, exception and legacy startup. The serial initial network wait itself is not removed.

Synthetic snapshot copy model (not a production daemon benchmark): C++17 `g++ -O2`, 4096 synthetic events with 80-byte titles and 512-byte descriptions, 128 recordings and 64 channels, 100 same-backend status updates, 11 samples, median old whole-snapshot-copy pattern 131.474 ms versus changed-member pattern 0.003666 ms. Equality checks for representative unchanged domain values and final status passed. This isolates copy mechanics only; do not use the ratio as a production latency claim.

### Regression reconciliation for HTTP receive and representative artwork

On HEAD `6936bd3412f1627ee2fead3c12eb744ebf2980e4` native full regression confirmed the snapshot/poll tests but VDR-final failed its legacy Series representative assertion: the established recording serializer emits a preferred native-image fallback URL even when no cached artwork ref exists. The fixture now checks that exact URL and keeps its no-extra-native-lookup assertions; the runtime artwork policy is unchanged. Fast Regression and Recording R2 also failed the bind/shutdown checker because it matched the previous select/accept source spelling. Keep the existing bind-failure and EINTR checks, scoped to the new main poll/accept boundary (not the stream writer). New CI results remain required.

### Selective EPG merge lookup complexity

Both legacy and backend-scoped SnapshotCacheService event merges previously scanned the cached EPG for each incoming event. The shared merge helper indexes only incoming IDs, finds the first matching cached index in one pass, and applies inputs in order. Expected average lookup work is O(cached + incoming), with O(unique incoming IDs) temporary memory, instead of O(cached × incoming). It does not deduplicate existing events or change their order, and repeated incoming IDs update the same first matching/newly appended event. Preview cache, generation, isolation and empty merge semantics remain unchanged. The native fixture checks both paths, duplicate and empty IDs, append order, another backend and an empty merge. No provider wait or real E2E timing claim.

### PERF-FINAL.1 — provider transport timing (initial diagnostic slice)

The existing opt-in `VDR_SUITE_CORE_PERF_TRACE=1` now records fixed, monotonic microsecond spans for `provider.http.preflight`, `dns`, `connect`, `send`, `receive`, `parse`, `total` and `failure` (all prefixed `provider.http.`). A transport exception reports the interrupted phase and total; non-2xx HTTP responses are transport completions, not transport exceptions. No URL, backend address, credentials or body is added to the trace. Total and failure spans overlap; receive includes waiting for the remote service and does not distinguish its internal queue/MainThreadHook/serialization time. DNS remains synchronous and is not interruptible by the existing socket deadline. No shared diagnostics state, retry, polling, timeout, provider or snapshot ownership change. The existing native HTTP deadline fixture verifies a held response timeout and subsequent successful request with tracing on; isolated execution with tracing off verifies no trace output. Focused test compiled with GCC C++17 against blob-verified source and headers; hosted CI and real VDR traces remain pending. The lifecycle still performs synchronous provider I/O; no responsiveness or real latency improvement is claimed by this diagnostic slice.

### PERF-FINAL.1 — shared diagnostics concurrency prerequisite

The existing recording and EPG cache workers and foreground provider calls share RuntimeDiagnosticsService. Concurrent append/eviction and HTTP diagnostic reads previously accessed the same vector without synchronization. Protect the bounded sample collection with a mutex and return a value snapshot; calculate summaries outside the lock. The serializer continues to receive the same diagnostic data format. No provider I/O or lifecycle work occurs under this mutex. Existing retention and clear semantics remain intact. The existing native test now exercises two concurrent writers, snapshots, summaries and snapshot independence after clear; isolated GCC C++17/pthread execution passed ten times. This is a prerequisite for provider worker ownership, not lifecycle decoupling or a measured performance gain; full CI and real VDR acceptance remain pending.

### PERF-FINAL.1 — separate polling acquisition and publication

The existing PollingService now collects the planned provider values in one cycle-local observation before any shared SnapshotCacheService write. Publication, baseline advancement and change events remain on the existing serial owner; poll() still calls both phases synchronously. A late provider exception previously could update an earlier snapshot domain before the remaining read failed and cycle hints were cleared. The existing native polling fixture now throws during channel acquisition after successful Recording acquisition and checks unchanged snapshot generation, no partial Recording data, no stale hints, and successful retry of both domains. Preserve startup, unavailable change-state compatibility, refresh policy, selective EPG merge and change-feed ownership. Individual refresh timing now measures acquisition; Poll cycle timing includes publication. No worker, new persistent state, retry cadence or provider contract. This is a preparatory implementation, not asynchronous listener isolation; stale completion fencing, production worker integration and deterministic listener/SSE tests remain open. Native compilation and hosted regression evidence for this slice remain pending.

### PERF-FINAL.1 — owner-side observation revision fence

PollingService exposes a value request/observation boundary: the serial owner captures its native counter baseline, unique request ticket and scoped snapshot revision; collection performs provider reads without inspecting the shared cache. The serial owner rejects duplicate/superseded tickets and results that would overwrite a newer domain, whole snapshot or reset. The public snapshot generation is unchanged; a separate in-memory monotonic clock prevents reset ABA and avoids invalidating an observation because another backend or unrelated scoped domain was updated. Legacy whole-cache writes conservatively invalidate all domains for their target backend. A rejected completion does not advance the baseline or publish change hints. Regression covers same-domain mutation, unrelated domain/backend progress, duplicate completion and cache reset. Worker scheduling and native Agent generation fencing are still pending; CI/native execution pending for this slice.

### PERF-FINAL.1 — ordinary snapshot provider workers in listener runtime

The existing BackendPollingCoordinator now owns one lazy, persistent acquisition worker/slot per configured backend. Startup remains synchronous; the productive runRecordingMediaHttpRuntime lifecycle schedules the existing poll cadence without waiting for ordinary change-state/domain provider reads. Busy backends coalesce requests until the current result is drained; no additional periodic scheduler. Each worker returns only an owned observation/error, then signals the existing HttpListenerWakeup. The Core drains before the cadence check, checks the Agent identity/instance/generation/revocation/compatibility stamp and the snapshot-domain revision/ticket, and alone publishes snapshots, existing recording-refresh hints and SSE. Maintenance never republishes a prior provider cycle. Shutdown joins acquisition workers before dependencies are released. Native deterministic fixture holds one provider, proves a different backend can complete without publishing from its worker, rejects a generation-changed completion, and recovers after release. Existing fast regression includes this test. This slice does not yet isolate native timer passive inventory/verification, startup, arbitrary API-handler provider I/O or prove independent production HTTP/heartbeat/SSE service under a held provider; those remain open. Provider native boot-id/counter reset behavior and real shutdown/DNS cancellation remain to be verified. No measured latency gain or native execution claimed before CI.

### PERF-FINAL.1 — deterministic held-provider listener transport regression

The existing native device-live HTTP stream fixture now exercises the real SimpleHttpListener, BackendPollingCoordinator, HttpListenerWakeup, PollingService, SnapshotChangeFeedService and DeviceLiveEventHub together. A condition-variable gate holds one mock provider's change-state call until the test explicitly releases it. While it remains held, the owner accepts a different backend's timer observation and publishes a real device SSE frame, an admitted Browser SSE frame, ordinary HTTP, admitted heartbeat/command-poll fixture responses and an Agent command SSE stream. All assertions precede release; no sleep simulates overlap. Fixture endpoints and generation stamp are not authenticated production Agent routes. This is native transport integration evidence once CI runs, not full DaemonRuntime maintenance, actual Agent auth/heartbeat/command or real VDR acceptance. Existing native timer reconciliation and handler provider reads remain to be isolated.

### PERF-FINAL.1 — repeated counters after provider/Agent restart

A changed known native boot ID now marks all existing change domains dirty, even if their counters repeat; the existing planner still selects policy-specific refreshes (including selective EPG). An absent boot ID alone is not treated as restart evidence. The coordinator retains a per-backend generation-change refresh request until accepted publication; an in-flight generation mismatch cannot acknowledge the new baseline. A subsequent accepted observation refreshes existing domains even when native counters match, while independent backends retain their normal no-op path. A cleared scoped snapshot requests the existing lightweight startup rebuild on the next poll. Polling and coordinator fixtures exercise repeated counters, reset recovery and unaffected backends. Legacy unavailable change-state behavior is unchanged. Native CI pending; actual provider restart and real VDR evidence remain separate.

### PERF-FINAL.1 — recording cache recovery guard follows owner completion routing

CI #13664 (run 46806816932, job 143206908406, af19dad28a714c101afbdcf3693c34634448a43c) executed the native held-provider HTTP/SSE fixture successfully. The recording queue target failed only in its Python source-wiring guard, which still required the pre-refactor local variable spelling after the recording dirty hint moved into collectVdrPollingChanges. Retain the existing retry and commit-before-feed checks and verify the shared routing helper, accepted-completion filter, startup-only synchronous routing and drain-before-cadence ordering. No change to production behavior or access policy. Equivalent source checks evaluated against the pinned revision; updated Python guard and complete regression require CI confirmation.

### PERF-FINAL.1 — passive native Timer binding readback on the existing provider worker

The Core retains the existing four-candidate freshness cursor, Agent eligibility checks and database owner. It copies a bounded batch of Timer IDs, Agent generations and binding IDs/revisions per backend. The existing BackendPollingCoordinator serializes ordinary snapshot reads and one additional bounded native readback slot on its same per-backend worker, alternating ready slots. Only direct passive inventory reads and local validated pair reuse execute there. The returned owned publication action is invoked on the Core completion drain after checking the Agent stamp; it rechecks the current lease/generation, 30-second observation age and selected binding identity/revision before the existing NativeTimerBindingReadbackService and repository CAS/nonterminal mutation fence. A busy/failed/stale batch remains eligible through the existing cursor/cadence; no new periodic job, cache or mutation dispatcher. Startup stays synchronous. The coordinator fixture covers bounded slot, held readback with unrelated backend progress, stale generation and exactly-once owner publication. Existing source-wiring checks follow the new owner/worker split and retain repository guards. CI and real VDR validation pending. CREATE/DELETE/MODIFY mutation verification and explicit post-mutation snapshot refresh still run synchronously; those are not certified by passive evidence.

CI #13669 (run 46810878583, job 143220471184, a967ff4a60dfed771e0c730b340bb262a9a209fa) confirmed the recording recovery wiring and all previous polling/held-provider/restart native markers. The subsequent existing daemon modularity check failed because DaemonRuntime.cpp exceeded its 240-line lifecycle limit. Move provider worker stop/join into DaemonRuntimePolling.cpp and reuse from normal exit, exceptional exit and shutdown. Retain the unchanged modularity check; candidate lifecycle is 237 lines. The passive readback service checks selected binding ID and revision in its own CAS read to avoid a separate pre-check race with an external writer; a native regression covers delayed/replaced binding conflict. Full CI still required on the resulting HEAD.

### PERF-FINAL.1 — explicit post-mutation Timer snapshot acquisition

Keep the original affected-backend-only refresh intent, now carrying a monotonic owner ticket for each newly verified CREATE/DELETE/MODIFY completion. The existing per-backend native readback slot acquires the strict inventory and independent mapped Timer vector off the listener; the Core rechecks Agent generation, observation age, current refresh ticket and Timer/full/reset revision before publishing. Failed, busy, superseded or stale observations retain the refresh intent. Passive renewal yields to a pending explicit refresh. Startup retains the established synchronous path and deduplicated Timer change hint; listener completion emits the existing Timer-domain SSE only after accepted snapshot publication. The existing production wiring guard follows this owner/worker split and checks the retained invariants. CI/native validation pending. Actual CREATE/DELETE/MODIFY operation verification remains synchronous in this slice.

### PERF-FINAL.1 — operation-specific native mutation readback continuations

Ordinary lifecycle discovery still uses the three existing CREATE/DELETE/MODIFY productive runtime owners. In listener mode their readback acquirers now copy immutable requests instead of doing HTTP on the Core. One bounded readback slot on the same backend worker selects from this pass's candidate values, rotates explicit snapshot, mutation verification and passive freshness lanes, and rotates operation keys within a lane. No durable or persistent second queue, no new thread and no new cadence. CREATE preserves shared direct strict/mapped inventory acquisition for the same backend/generation within one batch; DELETE requires complete strict absence inventory; UPDATE/TOGGLE preserve direct pair consistency and the existing historical-unknown-generation policy. Worker completion supplies owned evidence and wakes the serial owner. The owner checks Agent stamp/generation, evidence age and not-before, and re-enters only the selected already executed-unverified/outcome-unknown operation at the exact durable revision via its existing state machine and verifier/CAS. No dispatch or activation is reachable from a targeted completion. A verified completion requests the existing affected-backend snapshot refresh promptly. Failed/unselected/stale work stays in the existing durable operation journal, eligible on normal maintenance cadence. Passive page selection continues its existing keyset cursor; lane rotation replaces strict explicit priority to prevent indefinite starvation. Startup remains synchronous. Native fixtures cover fair lane/key selection and targeted CREATE continuation with stale revision rejection and no duplicate command. Native CI and actual authenticated Agent/real VDR mutation and whole-runtime slow-provider acceptance remain pending. API-handler provider I/O remains open.

### PERF-FINAL.1/2 — EPG channel snapshot lifetime and SQLite connection ownership

CI #13675 (run 46815087835, fast job 143234636420, f4774b175d68582c2ba2756ace824fe5d82f262d) completed successfully, including the daemon build and the native held-provider HTTP/SSE, readback lane fairness, generation/revision, delayed binding CAS and targeted CREATE continuation fixtures. Public v1, Recording R2 and VIDAA workflows also passed on that exact head. Actual yaVDR acceptance remains separate.

The existing background EPG warmup borrowed a raw SnapshotCache pointer and passed its mutable channel vector into a SQLite transaction. Core snapshot replacement, scoped channel updates and reset could invalidate it during persistence. Provide a narrow synchronized owned channel copy (missing versus empty remains distinct) in the existing cache, not a second cache or background mutation owner. The serial owner protects scoped map insertion/replacement/erase and channel assignment; unrelated scoped domain copies and the legacy last-backend view are not held under the copy lock. No provider or SQLite I/O under this mutex. Background channel persistence uses its own short-lived connection to the configured existing database file rather than the Core handle, and VdrChannelCacheRepository joins the existing file-scoped transaction lease for the complete replacement. Startup remains on the original connection before workers start. Existing EPG service/metadata connection ownership outside this channel path is unchanged. Add native concurrent read/owner-update/clear coverage and a recovery-contract assertion forbidding borrowed snapshots and Core DB use in this worker path. Native CI and real lock/latency measurements pending; no claim that the entire snapshot cache or other EPG repository paths are thread-safe.

### PERF-FINAL.2 — reuse EPG cleanup statements within the authoritative transaction

Maintainer reports a very fast UI after four refreshes on the actual installed daemon f4774b175d68582c2ba2756ace824fe5d82f262d (DAEMON_INSTALL=PASS, service active). This is positive qualitative real-yaVDR intermediate evidence, not a measured latency benchmark or full acceptance. The later installer-only fix d439c495280c26b39b58eaab638bacfaf03713a6 passed all 27 isolated installer contracts (run 46819910972, job 143250775529).

Previously each missing EPG event repeated optional-table discovery and prepared every dependent deletion and metadata retirement statement inside the same authoritative-window write transaction. Prepare the same ordered statements once for a nonempty removal batch and bind/step them per event. No schema change, no new cleanup owner, no change to atomicity, backend scope, metadata retirement or evidence cleanup. Failed selection now rolls back instead of accepting a partially read removal set. The native fixture checks 128 removals, one artwork DELETE preparation via SQLite authorizer, retained other-backend rows and rollback of all changes when a later key fails. This reduces preparation count, not a claimed measured wall-clock speedup. Native CI and actual SQLite contention measurements remain open.

### PERF-FINAL.2 — EPG event connection and Live-TV overlay read ownership

The existing EPG event repository previously shared the primary Core SQLite handle, so its background transaction could share the foreground connection's transaction state even though normal EPG readers had separate connections. Initialize the schema on the original connection as before, then use a dedicated handle to the same file for the existing event repository; failed setup and in-memory databases retain the original repository. The existing file-scoped transaction lease, synchronous policy, backend scope, authoritative transaction and shutdown cancellation are retained. The Live-TV overlay now resolves its backend's existing EpgCacheService and uses its dedicated read repository, with the old fallback retained. No new cache, database, provider, worker, polling or authorization contract.

The previous cleanup candidate 3f07c13b7c66 passed all four triggered workflows, including VDR-Suite CI #13684 ([run 46820535211](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46820535211), [native fast regression](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46820535211/job/143252936527)) and the 128-key preparation/rollback marker. Isolated C++17 -O2 SQLite 3.46.1 model, 201 alternating samples per variant, 128 indexed artwork deletes in an in-memory transaction (setup and commit excluded), median 336.469 us per-key prepare/finalize versus 82.515 us reuse. All samples preserved the other backend row. This is a microbenchmark of statement preparation and deletion, not whole EPG, disk or daemon latency. A separate local SQLite WAL model verified that a reader keeps its old transaction snapshot while the separate writer commits, then sees the new rows after ending its transaction. The native repository regression and production wiring checks are included; hosted validation of the new connection/overlay candidate and actual Core latency remain pending. The separate connection does not remove file-wide SQLite writer contention or synchronous native provider calls.

### PERF-FINAL.2 — attribute successful EPG write time

Extend the existing slow EPG write diagnostic with opt-in `VDR_SUITE_CORE_PERF_TRACE=1` microsecond spans for `sqlite.epg.upsert.lease_wait`, `sqlite.epg.upsert.transaction`, `sqlite.epg.authoritative_window.lease_wait` and `sqlite.epg.authoritative_window.transaction`. The lease interval starts before the existing file-lease acquisition and includes filename lookup; the transaction interval starts before BEGIN IMMEDIATE and ends after the successful COMMIT. It includes SQLite engine waits but does not separately attribute them. Failed transactions, repository mutex wait and preceding schema work are not covered by these success-only spans. Existing slow logging remains unchanged. These spans overlap the generic SQLite mutex and enclosing EPG/handler timings; do not sum overlapping durations. Fixed phase names and local durations only; no backend IDs, event details or other payloads. The existing native target runs two additional lightweight modes on the same binary to verify opt-in/disabled output and unchanged committed rows. CI and actual runtime trace evidence remain pending.

### PERF-FINAL.2 — unchanged persistent channel snapshot

The existing EPG warmup previously deleted and reinserted every channel for a backend even when its persisted fields were unchanged. Compare the exact nonempty channel IDs and all persisted channel fields inside the existing file lease and authoritative transaction, independent of input order. An identical snapshot commits without row writes (and retains its row update timestamps). A changed or unreadable comparison falls through to the original atomic replacement; duplicate IDs still fail and roll back, empty authoritative lists still clear that backend, and other backends are untouched. No new schema, cache, cadence, or source authority. The native repository fixture uses aborting insert/update/delete triggers to prove that an identical reordered snapshot causes zero row writes, then checks changed fields, duplicate rollback, empty replacement and another backend. For N unchanged channels, N deletes and N inserts are avoided; no production timing claim. Hosted validation pending.

### PERF-FINAL.2 — EPG artwork schema fast path

The existing artwork repository previously executed eight idempotent CREATE TABLE/INDEX statements on every ordinary artwork, batch, metadata JSON and image read, even after successful startup schema preparation. Reuse the repository-local schema-ready pattern already used by native Recording metadata and Genre repositories, protected by the existing mutex. Cache only successful preparation outside a transaction; explicit ensureSchema still runs the original schema preparation and failed or rolled-back preparation remains retryable. The repository and connection retain their existing runtime lifetime. The native fixture checks rollback recovery and counts actual SQLite statement traces: 40 ordinary reads must execute no DDL after successful preparation, whereas an explicit schema call must execute all eight statements. No new schema, provider, access check or persistence owner. CI and real timing remain separate.

### PERF-FINAL.2 — unchanged EPG person projection

Successful scraper metadata resolution previously deleted and reinserted the complete person projection even when the persisted ordinals, roles, names, character names and folded search fields were unchanged. Compare exactly those fields in the existing authoritative transaction and skip row writes only for a complete match. Changed, missing or unreadable comparisons retain the established replacement path. Empty-name entries still do not persist and valid entries keep their original ordinals; stale folded search fields are repaired. The existing event-existence guard now executes inside that same transaction rather than before the write lease, without changing its compatibility or authorization semantics. The native repository test verifies zero row changes on repeat, changed ordinal gaps, folded-name repair, empty replacement and the retired-event guard. No new cache, schema or provider contract. Hosted CI and real timing remain pending.

### PERF-FINAL.2 — combined repository regression confirmation

Exact HEAD a31578bc7ccca95f0f90d825015c08d2f2b99c2e passed all four triggered workflows: VDR-Suite CI #13697 (46828481392), Public-v1 #3258 (46828481428), Recording R2 #3217 (46828481380), VIDAA #3239 (46828481387). The [native fast regression log](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46828481392/job/143279493060) contains CHANNEL_CACHE_UNCHANGED_NO_WRITES, EPG_SEPARATE_WRITER_CORE_TRANSACTION, EPG_AUTHORITATIVE_CLEANUP_PREPARE_ONCE_ATOMIC_BATCH, EPG_PERF_TRACE_ON/OFF, EPG_ARTWORK_SCHEMA_FAST_PATH and EPG_METADATA_PEOPLE_UNCHANGED_NO_WRITES, all PASS. This confirms the cumulative source candidate, not deployment or production latency.

### PERF-FINAL.2 — transfer the owned EPG preview generation

The existing authoritative warmup and explicit SearchTimer preview refresh formerly deep-copied the already-owned provider event vector (including descriptions) into the immutable preview cache. Transfer that vector into the existing shared immutable generation instead. The warmup retains the exact published generation for its subsequent Artwork enqueue, including after replacement/invalidation; selective refreshes and failed persistence retain their existing non-publication behavior. The borrowed-vector API used by snapshot owners still copies. Publishing replaces the old pointer under the original mutex and releases the previous generation outside that mutex. No additional cache, provider request, worker or access change. Native cache regression checks vector/description storage identity, retained old generations, and independent borrowed-vector copies; existing warmup and manual refresh integration tests remain. Hosted validation pending; no measured whole-daemon speedup claimed.

### PERF-FINAL.2 — reduce authoritative EPG membership work

Build the sorted authoritative channel list from a single count map, including explicitly requested empty channels; no second tree or repeated lookup of counts. The existing per-event membership lookup during retirement now uses a reserved hash set rather than a tree. Retirement order remains the existing ordered SQL result and event/source-evidence binding reuses the same cache ID. The mixed-coverage regression verifies complete, truncated, explicitly empty and unrequested channels, repeated event IDs across channels and another backend. A separate service integration regression exercises the owned preview publication followed by real Artwork queue processing and a selective refresh that retains the full preview. No change to source completeness, expiry, provider calls, ordering, schema or cache ownership. The reduction in membership complexity is structural; runtime speedup not yet measured. Hosted validation pending.

### PERF-FINAL.2 — combined EPG regression confirmation

Exact HEAD 3c931e72ad56f12363a0da6f66bce9be57b46e0f passed all four workflows: VDR-Suite CI #13701 (46831668413), Public-v1 #3262 (46831668328), Recording R2 #3221 (46831668506), VIDAA #3243 (46831668383). The [native fast regression log](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46831668413/job/143290131169) contains SEARCHTIMER_PREVIEW_OWNED_GENERATION, EPG_MIXED_AUTHORITATIVE_COVERAGE and EPG_OWNED_PREVIEW_ARTWORK, all PASS. Real installed latency remains unmeasured on this head.

### PERF-FINAL.2 — constant-size snapshot health and summary projection

The existing unscoped/scoped health and snapshot-summary handlers previously copied four full domain vectors just to call size(), along with separate status/availability lookups. Build a value-only count/status projection from a single existing serial-owner snapshot lookup. No full vector copy, new cache, provider read, route, response schema or access change. Keep the legacy last-backend view/default label, explicit backend scope, missing-snapshot values and disk-free sentinel behavior. Existing controller regression checks exact serializer output with 4096 events, two backends, missing/cleared snapshots and one snapshot lookup per response. No new concurrency contract for borrowed snapshot pointers; this is the existing Core read ownership. Hosted validation and actual response latency pending.

### PERF-FINAL.2 — bounded snapshot collection projection

The existing /api/vdr/snapshots handler also copied every full backend snapshot (including domains that are not in the response). Reuse the value-only summary type through the existing snapshot access/read owner. Runtime access enumerates the same ordered backend IDs and projects counts from each current snapshot; the compatibility interface fallback retains the old full-snapshot access for non-runtime implementations. The existing serializer contract is unchanged: collection entries omit disk free and retain backend IDs, count fields and order; existing full-snapshot API remains available to other callers. Extend the existing controller fixture to compare exact collection response bytes against the previous serializer with two backends, one removed backend and an empty collection, requiring one lookup per present backend and zero full-collection reads. No new cache, public route or permission rule; same serial owner, no new concurrency guarantee. Hosted validation pending.

### PERF-FINAL.2 — restore execution of existing Snapshot controller regression

The exact snapshot projection candidate `df9c376b53820dbfe191856a64285d3026f7153a` passed all four triggered workflows: [VDR-Suite CI #13709](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46835914213), [Recording R2 #3229](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46835914029), [Public-v1 #3270](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46835914241) and [VIDAA #3251](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46835913806). The actual fast and Recording R2 native logs do not contain either new Snapshot marker: `test-vdr-controller` was defined but not selected by the hosted fast aggregate. Restore the existing controller fixture to `CI_FAST_TESTS` and narrow its compile inputs to the actual in-memory controller/snapshot dependencies, avoiding unrelated VDR and SQLite sources. No production code, new test job or runtime gate. Both `VDR_SNAPSHOT_SUMMARY_SINGLE_READ=PASS` and `VDR_SNAPSHOT_COLLECTION_NO_DOMAIN_COPIES=PASS` still require execution evidence from the resulting CI. Real-runtime measurements remain open.

The first execution attempt on `2ad97422a7deacfadb4fbe468a1e0f48352d4ddb` exposed a missing link input in the narrowed target: [native CI #13733](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46841647398/job/143323516768) reported an undefined reference to `VdrChangeState::VdrChangeState()` from MockVdrAdapter. Restore that source input; the two Snapshot PASS markers remain unconfirmed until the corrected run.

### PERF-FINAL.2 — live Timer provider reads on existing backend worker

The three existing live Timer route spellings previously performed RESTfulAPI provider I/O inline in the serial HTTP listener. After the same HTTP admission, defer only the response body of the live Timer list and conflict report to the existing first-backend acquisition worker. Preserve the existing synchronous controller routes, successful response bytes, backend selection, provider status mapping and no-live-service fallbacks. The worker alternates foreground tasks with existing snapshot/readback slots; the four pending foreground slots do not introduce a new worker or admission restriction. Saturation, unavailable wakeup or non-listener calls retain the synchronous path. A completed owned result wakes the existing lifecycle eventfd; the listener never waits on the future and sends the final response through the existing ordinary response/backpressure path. Provider exceptions in the deferred path return HTTP 503 rather than escaping the listener; this is not a stale snapshot substitution. Shutdown releases waiting client sockets and joins the existing provider worker. No new SSE contract, auth rule, polling interval, cache or mutation. Native regressions cover same-worker fairness and capacity, controller body equivalence and fallback, and a held response with concurrent ordinary and denied requests. Hosted compilation/validation and actual yaVDR latency remain pending; overload fallback and a slow acquisition already occupying the same backend worker can still delay a live read.

### PERF-FINAL.2 — scoped Live/HbbTV snapshot projections and CI correction

CI #13737 on `dad309f5f5c9f220e036967d6b542b3b2bee3edb` failed in the existing Genre architecture contract because the legacy default GET routing expression changed. Restore the exact ordinary default dispatch while passing the deferred parameter only for opted-in listener requests; the existing LiveRemote/GlobalSearch/Genre routing order is unchanged. No check removed or relaxed. HbbTV discovery now tests channel membership without copying the complete channel list, retaining the distinct missing-snapshot and absent-channel errors and both generation fences. Live overlay copies only its selected channel and matching snapshot events, preserving provider-first then snapshot order, tie selection, and the original timer projection. The new native snapshot fixture checks two backends, missing/empty snapshots, 4096 events, matching order and owned result lifetime. No cache, route, polling, event or permission change; STATUS/MEDIA polling remains pending a complete provider change contract. CI and real timing remain pending.

### PERF-FINAL.2 — shorten SearchTimer cache invalidation critical sections

The existing immutable preview publication already releases its replaced vector outside the cache lock, but markWarming, markUnavailable, clearBackend and clear could still destroy thousands of event strings while holding that mutex. Move the old payload, extracted map node or whole map into a local owner under the same mutex and destroy it after unlock. Status and ready payload remain atomically paired; stale retention, unknown/empty distinctions, normalization and lifetime of admitted readers are unchanged. Existing native fixture adds 4096-event retirement checks for all four paths and independent backend retention. HbbTV presentation publication now checks only the newly appended retained change-feed entry rather than rescanning the entire replay history per frame. The existing sequence high-water/retention behavior and the event domain are unchanged. Structural reductions only; native CI and measured contention remain pending.

### PERF-FINAL.2 — EPG provider acquisition outside shared warmup lease

Split the existing EPG refresh into owned provider acquisition and the original persistence/publication phase; the synchronous entry point composes both unchanged. During background EPG warmup, release the existing shared cache execution lease only around acquisition and restore it before SQLite, preview, artwork and Genre work (including exception recovery). Recording/Genre cache work no longer holds that lease waiting for unrelated provider network I/O. Shutdown after acquisition skips publication. Native test proves acquisition performs no cache/status publication, completion does not refetch, and invalid queries do not read the provider. Explicit HTTP refresh still needs deferred acquisition and actual-outcome accounting; no new gate or worker. Hosted validation and measured contention remain pending.

### PERF-FINAL.2 — explicit EPG and SearchTimer preview refresh acquisition

The three existing protected POST paths previously read the native EPG provider inline on the serial listener. Defer only provider acquisition onto the existing per-backend worker. Keep query parsing, backend selection, SQLite/cache publication, status/body and actual outcome accountability on the serial owner. The existing listener pending-response list retains explicit refresh order; its existing accept budget also counts pending refresh sockets. If the worker cannot accept a refresh, the original synchronous path executes at the front of that ordered list, never ahead of an earlier refresh. No new worker, permission, polling cadence, or separate cache. Invalid and unknown requests retain their ordinary responses. Provider failure does not publish an empty authoritative window, and shutdown cancels outstanding acquisitions without publishing them. Existing controller, native listener and actual HTTP/security integration fixtures cover delayed publication, serialized explicit refresh order, fallback, cancellation, failure and actual outcome audit; no success audit at admission. Native CI and real latency pending. The serial owner still performs cache persistence/publication, and a saturated/unavailable worker retains the legacy synchronous wait. HbbTV STATUS/MEDIA cannot safely retire until the provider event contract covers independent session/media transitions.

### PERF-FINAL.2 — direct legacy EPG and Live overlay reads

The four existing direct legacy EPG GET routes (search, now-next, time-window, channel-window) still used the first configured backend's native provider inline. Move only that existing query/serialization onto the existing backend acquisition worker; preserve the first-backend binding, query parsing and full HTTP status/body, including invalid search 400. The live overlay's `/info.json` read uses the same worker but registry validation, snapshot lookup, time projection, EPG read and timer state remain on the serial owner. Validate the existing backend/capability/snapshot context again at completion and reject a replaced provider context without using its stale channel. Use the same listener pending-response transport; read-only completions are not serialized behind protected refreshes. No new event, data cache, worker, polling or authorization rule. Native overlay revalidation, actual HTTP response equivalence/authentication, and independent read versus held refresh fixtures added. Completion owner and accept-to-completion trace spans are distinct from admission; nested spans are not added. Native CI and actual runtime latency pending; worker saturation retains the previous synchronous path.

### Verified cumulative checkpoint before explicit refresh changes

Exact source `5ddf020bd4dabc278809702c81a3231fead742ab` passed [VDR-Suite CI #13739](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46844112011), [Recording R2 #3259](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46844111867), [Public-v1 #3300](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46844111862) and [VIDAA #3281](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46844111917). The actual [fast native log](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46844112011/job/143332036320) contains `VDR_SNAPSHOT_SUMMARY_SINGLE_READ=PASS`, `VDR_SNAPSHOT_COLLECTION_NO_DOMAIN_COPIES=PASS`, `POLL_FOREGROUND_SAME_WORKER_FAIRNESS=PASS`, `VDR_LIVE_TIMER_DEFERRED_BODY_EQUIVALENCE=PASS`, `DEFERRED_LIVE_TIMER_CONTROL_PLANE=PASS`, `VDR_SCOPED_LIVE_CHANNEL_EVENT_PROJECTION=PASS`, and `SEARCHTIMER_PREVIEW_RETIRE_GENERATIONS=PASS`. This resolves the prior missing-marker and legacy-routing failures on that exact head, not later candidates or production latency.

### PERF-FINAL.2 — canonical now-next routing and measured acceptance

CI #13745 on `8dff0affa9b3a29416a7ba4bea65c04cf300e7e6` failed the existing Phase 69.F canonical Home EPG owner assertion in both [frontend](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46847754156/job/143344441870) and [fast regression](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46847754156/job/143344442514). Retain the explicit now-next dispatch and the original EpgController owner in the deferred and synchronous paths; do not modify the checker or remove its coverage.

#### Remaining provider boundary

HbbTV frame hints carry session identity and frame revision, not a complete status/media change contract. Pause, stop, session failure and media transitions can occur without a new frame. Keep existing STATUS/MEDIA polling and recovery. No provider ABI or separate repository change is authorized in this source work. Stateful remote operations retain their existing owners and result semantics. Worker saturation retains existing synchronous fallback; cache persistence and protected outcome accounting still execute on Core. These are explicit remaining measurement boundaries, not claims that all listener waits have vanished.

#### Real-system end-to-end comparison

No installation, daemon restart, service override, cache reset, test mutation or intentional provider outage is performed by this source work. The maintainer's earlier qualitative observation at f4774b175d68 is not a recorded numerical baseline.

Record, separately for baseline and candidate: exact installed daemon source identity, frontend deployment identity, timestamp, browser/version, viewport, hardware, local/remote backend and connection conditions, counts of channels/events/recordings, active add-ons, concurrent clients and cache state. Use equivalent inventory and equivalent operations. An older sample on a different host or workload must not be used to calculate a speedup. If a valid baseline cannot be captured, report absolute candidate results only.

Use the existing optional `/frontend/browser-performance-diagnostics.html` on an authenticated authorized installation, under its normal reverse-proxy prefix if applicable. Its Home reload is not a fully cold browser; use a separate browser profile for a cold sample and keep warm samples separate. Do not clear the production artwork cache merely to run a benchmark. Export the existing JSON and use browser performance recordings for input-to-visible-result, long tasks and actual rendering. Resource Timing completion and image readiness are not paint times. Do not add browser timing spans to server spans or compare unrelated clocks.

| Surface | Repeatable action and observation |
| --- | --- |
| Home | Cold first usable content, visible covers, warm return, Home refresh; focus and scroll retention during enrichment |
| Recordings | Open catalog, folder, Series, season and episode; detail and back; exact identity, no stale metadata |
| EPG / Genre | Now-next, channel/time window, search, Genre open/return; correct backend, pagination, complete updates |
| Timers / SearchTimers | Live list, conflict report, preview, explicit refresh; correct status/count and one logical request, no fallback duplication |
| Artwork / persons | Visible cover readiness, detail gallery and person metadata, request count and bytes, unchanged and changed metadata |
| Media Tools | Open existing Media Import/Shrink views; review/preview responsiveness during normal activity, no unauthorized job execution |
| Backend switch | Local and remote as separate cohorts, switch and return while a read is pending; no previous-backend publication |
| Concurrent clients | One versus two or more authenticated clients; ordinary read responsiveness while another client waits for a provider |
| Agent and SSE | Observe authenticated heartbeat, command wake, event delivery, reconnect/resync; compare natural or isolated-fixture changes, not repeated production writes |
| Provider and SQLite contention | In a non-production fixture exercise slow/unavailable provider, recovery, simultaneous legitimate writes and reads; verify independent backend, owner publication and absence of false success |
| Live-TV / HbbTV | Overlay channel and EPG, session launch/close and pause/stop/error on an authorized fixture; preserve status/media recovery |

For each repeatable action collect 20 samples when practical, retain raw observations, and report count, median, nearest-rank p95 (ceil(0.95 * n)), maximum, failures and timeouts. Never silently omit a failed action; label latency percentiles as successful samples and report failures separately. Record request counts, transferred bytes, long-task count/time and relevant correctness observations. Use fewer repetitions for exceptional recovery scenarios only with the actual sample size stated.

If the running process was already explicitly started with the existing `VDR_SUITE_CORE_PERF_TRACE=1` option, collect the matching journal interval for the daemon and, where applicable, Agent. No new systemd configuration or restart is implied. Group `CORE_PERF phase=... duration_us=...` by exact phase and by process/host, convert microseconds to milliseconds. Compare handler/owner, provider HTTP, polling/readback, SQLite lease/transaction, SSE and socket phases separately. Deferred total includes waiting; owner is completion work, not the whole request. Nested phase durations must not be added. If there are no trace samples, record that explicitly.

Report each surface as measured pass, regression, or not exercised with its reason. Preserve existing route, authorization, generation, recovery and no-false-success invariants. A native held-provider fixture is valuable regression evidence, not proof of actual hardware/network latency. Final acceptance requires the exact source candidate's hosted workflows and actual observed runtime results, or a separately stated unresolved field acceptance; no estimated speedup is substituted.

#### Candidate preparation (not an installation authorization)

Use the existing [runtime deployment contract](install-runtime-deployment-reliability.md). In the verified existing checkout, after the exact approved candidate has been selected, first run `python3 tools/install_daemon.py check --sha <full-approved-sha>` and reuse any verified sealed binary. For a full runtime deployment, use the canonical stage/deploy/check Make targets, or the existing `make install-runtime-managed` entrypoint if no reusable verified stage is present; never copy the raw source frontend tree. Require `RUNTIME_DEPLOYMENT_MATCH=YES` before claiming the deployment matches. The installer check, DB-risk outcome, existing artifact reuse and separate approval remain applicable. Service restart and actual execution are explicitly outside this source-only work.

### PERF-FINAL.2 — failed native EPG acquisition is not authoritative emptiness

During the offline-provider review, the legacy RESTfulAPI adapter was found to map every non-200 event response to an empty vector, the same value as a successful empty window. An explicit channel refresh could consequently retire valid stored events and report successful persistence after an HTTP failure. The existing refresh owners now use a failure-preserving read of the same provider and query; legacy non-refresh reads retain their existing fail-soft semantics. The acquisition result carries its fetched bit independently from event count. A failed acquisition updates the existing refresh status on its owner with provider-fetch-failed and does not persist, retire, publish preview events or enqueue artwork. Actual successful empty windows still retire authoritative records. The manual SearchTimer refresh uses the same failure-preserving read, including the compatibility snapshot-builder entry point and existing unavailable response. Native adapter (HTTP 503 versus 200 empty), repository/owner status and SearchTimer recovery fixtures cover the distinction. Include the already existing adapter test in the fast aggregate so the HTTP regression actually runs. No new route, cache, provider, worker, permission, polling cadence or persistence schema. This slice distinguishes HTTP/transport failure; the existing tolerant HTTP-200 event mapper is unchanged and does not validate every malformed successful payload. Hosted validation and actual latency remain pending.

### Native validation of pre-failure-preserving checkpoint

On exact `8f9a4225c5333e4187cf9f181822030b14dcbdc7`, CI #13749 architecture, frontend, packaging, documentation and Make audit passed; Public-v1 #3310 and VIDAA #3291 also passed. The [actual native fast log](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46848635236/job/143347283241) confirms `LIVE_OVERLAY_DEFERRED_PROVIDER_OWNER_PROJECTION=PASS`, `EPG_ACQUISITION_NO_CACHE_SIDE_EFFECTS=PASS`, `EPG_EXPLICIT_REFRESH_ACQUIRE_BEFORE_PUBLICATION=PASS`, `SEARCHTIMER_EXPLICIT_REFRESH_ACQUIRE_BEFORE_PUBLICATION=PASS`, and `DEFERRED_CACHE_REFRESH_OWNER_COMPLETION=PASS`. The later `test-test-http-server` compilation fails because the newly instantiated preview refresh controller is only forward-declared. Include its defining header directly in that fixture. The two actual HTTP/security integration markers still require execution; no green claim for the failed aggregate or later head.

### PERF-FINAL.2 — final linkage stabilization (2026-12-02)

The actual [CI #13751 fast regression log](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46851016605/job/143355426128) on
`c601ee3d266e4993b2c35f0eb97dacd1c56122c7` confirms
`LIVE_OVERLAY_DEFERRED_PROVIDER_OWNER_PROJECTION=PASS`,
`EPG_NATIVE_HTTP_FAILURE_NOT_EMPTY_SUCCESS=PASS`,
`EPG_FAILED_PROVIDER_RETAINS_AUTHORITATIVE_WINDOW=PASS`,
`EPG_ACQUISITION_NO_CACHE_SIDE_EFFECTS=PASS`,
`EPG_EXPLICIT_REFRESH_ACQUIRE_BEFORE_PUBLICATION=PASS` and
`DEFERRED_CACHE_REFRESH_OWNER_COMPLETION=PASS`.
The aggregate subsequently fails linking EpgEventRepository, EpgCacheService
and EpgCacheController in the HTTP fixture. The focused fix at
`7aa2de730b6258f3a6a530518debdac37afe22e4` adds these existing implementation
units to `test-test-http-server`; artwork, metadata, VDR and preview dependencies
are already supplied by its source groups. No test assertion or production
behavior is changed by the linkage fix.

Evidence levels for this closeout:

| Level | State at linkage-fix checkpoint |
| --- | --- |
| Implementation | Bounded scope complete; test linkage repaired in source |
| Unit/contract | Preceding native markers above verified; final candidate rerun pending |
| Production integration | `DEFERRED_CACHE_REFRESH_ACTUAL_OUTCOME_AUDIT` and `LEGACY_EPG_DEFERRED_ROUTE_RESPONSE_EQUIVALENCE` must be confirmed from executed final-candidate logs |
| Hosted CI | [Core #13752](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46873387079), [Recording R2 #3272](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46873387248), [Public-v1 #3313](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46873387350), [VIDAA #3294](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46873387088) on the exact linkage-fix SHA; record completed results separately |
| Runtime deployment | Not performed; verify installed source and canonical staged runtime match |
| Real yaVDR | Not exercised on this candidate; use the existing end-to-end comparison above |

Only concrete acceptance failures remain implementation work in this slice.
HbbTV STATUS/MEDIA polling is a documented, intentionally retained provider
boundary, not a closeout blocker. Broader HTTP-200 JSON parser hardening is
outside scope unless a concrete acceptance regression proves it necessary.
No additional performance optimization or real speedup is claimed.
