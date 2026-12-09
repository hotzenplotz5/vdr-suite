# VDR-Suite Changelog

## 2026-12-09 — Modern Music library and browser dock (development)

- Responsive album cover grid and detail header, clear local/TV actions, structured track rows, search/navigation and compact persistent browser player. Visible artwork uses the existing artwork lane and no new provider operation. Actual browser playback confirmed by maintainer screenshot after source fix; new visual layout acceptance pending.

## 2026-12-09 — Music source lookup physical test (development)

- 2026-12-09 real yaVDR acceptance: paired MP3 fb81421 and SuiteBridge e6875ea built/installed against VDR ABI 14, local SuiteBridge control-plane regression passed, VDR and daemon active. Exact track 4890: TrackSource 10.6 ms and TrackAudio 10.5 ms, both Result=0 Reply=900 CatalogStatus=0 Rows=1 LocalSource=True, versus previous DeadlineExpired at 1002.0/1002.3 ms. This confirms the tested native source lookup deadline is resolved, not full browser playback, actual ReplayGain tag presence, concurrent workload or full MUSIC-PERF acceptance. MP3 CI 48280583404 completed success; Suite exact-head hosted CI not observed. Browser playback and native playback continuity remain open.

## 2026-12-09 — Music exact source lookup deadline (development)

- Use optional MP3 direct exact source/ReplayGain submit over the existing local control plane; keep legacy fallback, source admission and deadline. Real yaVDR reproduced both exact reads timing out at one second despite normal catalog completing in 10.5 ms. Companion MP3 `fb81421f5b0bf5ea3309e0cc6c6725266034ab49`; existing socket regression extended, CI and physical playback pending.

## 2026-12-05 — avoid Music Home reads on playback-only events (development)

- Propagate optional detailed MusicSubscribe hints through Core and the existing SSE feed. Home skips playback-only refreshes and metadata burst reuse remains valid; broad catalog changes and unknown reconnects revalidate. Legacy bridge fallback and legacy `music` domain preserved. Regression fixtures extended; CI pending.

## 2026-12-05 — native Music change classification (development)

- Extend the existing MusicSubscribe socket stream with opt-in playback-only hints based on the native library revision and sequence. Legacy empty subscriptions still receive generic hints. Existing socket/classifier tests extended; daemon and browser integration, CI pending.

## 2026-12-05 — retain mounted Music Home rails (development)

- Insert only newly arriving Music Home sections in their established order instead of replacing all rail nodes and detaching their image elements on each progressive read. Existing rail identity, order, scope and controls preserved. Native prepared PNG prerequisite recorded; frontend regression extended, CI and physical timings pending.

## 2026-12-05 — MUSIC-PERF structural workstream (development)

- Extend the existing Music audit with MUSIC-PERF.0–12, exact source baselines, native prepared RAM reuse prerequisite and separate cold/warm/continuity acceptance. Durable native preparation, revisioned Home metadata and physical acceptance remain open. No new gate, branch, runtime installation or quality reduction.

## 2026-12-05 — remove idle readiness delays during native Music acquisition (development)

- Existing SuiteBridge accept loop checks direct native Music readiness at 10ms only while a direct job is outstanding; 100ms idle cadence unchanged. Existing artwork completion logs include acquisition and transfer durations and bytes for real cold/warm diagnosis. No new worker, polling loop, image or overall timeout changes. Batch query metrics included. Native CI and actual host measurements pending.

## 2026-12-05 — batch Music history metadata (development)

- Replace up to nine per-track native history calls with one optional ordered metadata-only catalog request. Existing actor-scoped history lookup, exact track/album identity, public response and legacy provider fallback remain. No database migration or cover quality change. Native prerequisite MP3 43e69716; native and socket regressions added, CI pending.

## 2026-12-05 — remove cached Music images from the native wait lane (development)

- Permit independent visible Music cache lookups when the existing service worker serializes only Music HTTP misses per backend; retain the old client-side ordering for uncontrolled or older browsers. Preserve scoped-cache authorization and grant drift fencing, while accepting independent out-of-order proofs of the same grant. Export native network-queue timings via existing artwork diagnostics. No cover quality or native protocol changes. End-to-end audit and remaining work recorded in the MUSIC roadmap.

## 2026-12-05 — avoid repeated Home album artwork requests (development)

- Group visible Music Home artwork demands by exact URL so duplicate cards can use the existing scoped browser request coalescing without waiting in separate native slots. Recently listened uses a common release cover by native album identity, retaining exact track playback IDs, native player artwork and per-track fallback on missing shared cover. Preserve 512px lossless PNG and all Home rail contents; physical latency not yet verified.

## 2026-12-05 — MUSIC uses existing scoped browser artwork cache (development)

- Admit successful canonical music PNG responses to the existing artwork cache after browser authorization; enabled-provider capabilities furnish the music scope. Warm covers reuse stored bytes without native provider requests, including on reload. Existing shared bounds, session fences and validators retained; 1 MiB cache admission limit does not resize or modify the image. Native 512px Lanczos quality restored in MP3 3f9bc891. CI and physical timings pending.

## 2026-12-05 — remove native cover main-thread waits (development)

- Prefer optional MP3 direct artwork submit/take/cancel services on the existing SuiteBridge socket worker. Preserve legacy service fallback and the same bounded transfer, validate result identity/PNG and cancel exact expired jobs. Prerequisite MP3 f21825c8; native tests added, runtime performance unverified.

## 2026-12-05 — Music reads must not block Home (development)

- Move already-authorized Music native reads out of the synchronous HTTP listener via the existing deferred provider-read owner and bounded backend foreground worker. Keep actor history lookup, admission and completion on the serial owner. Reuse the current native snapshot for short metadata bursts, while playback and mutations retain fresh snapshots. Do not wake the lifecycle owner again when the native Music event subscription is already active. Frontend/MP3 ABI unchanged; test and physical latency evidence pending. This change does not implement a persistent Music artwork cache.


## 2026-12-05 — Music catalog transport latency (development)

- Prefer optional MP3 nonblocking metadata submit/take/cancel services in the existing SuiteBridge socket worker; preserve the legacy main-thread path for older providers and for native source resolution, queue and lyrics. The existing native QueryWorker remains the sole catalog reader. Distinguish success, deadline and rejection in catalog diagnostics. Native MP3 prerequisite c034a40ea4d178cc34b1d3a8086e7ba334faa8e8; build and real-host latency acceptance pending.

## 2026-12-05 — Mandatory add-on Home performance and Music artwork demand (development)

- Document the maintainer's cross-add-on Home performance and UI requirement in ADR-0068. Music Home starts individual visible artwork requests in the native single-slot order, retains unchanged rails, avoids redundant warm catalog reads and uses a compact playback-target choice. Real cold/warm Home and TV continuity remain unverified.

## 2026-12-05 — Correct Music Home order against optional gallery runtime (development)

- Place Music at the existing Home flex position before Image (90/100), leaving metrics below both. Compare the dynamically injected gallery and continue-watching CSS in the existing regression. Retain loaded Music rails across backend-scoped Home navigation, show explicit loading/unavailable state, and avoid duplicate initial SSE open refresh. Real Home/TV acceptance remains open.

## 2026-12-05 — Music public-origin playback and Home load (development)

- Use the existing public-origin base for Music audio URLs; place Music immediately before Image Gallery in the navigation and at the bottom of Home above Image. Defer native Home catalog reads until the optional rail approaches the viewport, coalesce offscreen invalidations, and lower artwork fetch priority. Native playback remains unchanged. Frontend regression coverage updated; real mobile audio and TV-output performance acceptance remain open.

## 2026-12-03 — Direct Home music playback and catalog ordering (development)

- Start local favorites, albums, playlists and recently listened tracks directly from Media Home on the persistent player. Serialize optional Music catalog/history reads across the local owner and views, skip obsolete queued requests and preserve backend scoping. Focused production composition regression extended; CI pending.

## 2026-12-03 — Recently listened (development)

- Actor/backend-scoped local listening history through existing media-session persistence and exact native metadata. Media Home track and album cards; direct and Gapless playback evidence, not prefetched titles. No second catalog or new permission. CI pending.

## 2026-12-03 — Music history persistence foundation (development)

- Extend existing media-session persistence with a bounded actor/backend-scoped confirmed local listening projection; idempotent observations and retention on existing session rows, no second music catalog. API and frontend integration pending.

## 2026-12-03 — Native Music discovery and genre navigation (development)

- Native capability-aware random album discovery and grouped genre pages through existing SuiteBridge and API v1. Stable Home sample, album/artist/track genre navigation and direct exact release expansion; older providers retain ordinary browsing. CI pending.

## 2026-12-03 — Persistent local Music player (development)

- Extract the existing independent browser playback owner from Music view mounting and retain it across internal navigation. Global bottom controls, queue access and full-view Gapless/ReplayGain controls; owner cleanup on backend/add-on/session reset. CI and real-browser acceptance pending.

## 2026-12-03 — Music Home catalog rails (development)

- Optional genre, favorites and playlists rails above pictures; bounded native catalog queries and existing playback/navigation paths. Initial genre track navigation; grouped discovery and global playback remain pending. CI pending.

## 2026-12-02 — Music provider-aware web controls (development)

- Select supported native functions from capability evidence, and mark timed lyrics at the authoritative position anchor without a synthetic playback clock.

## 2026-12-02 — Music playlist editing (development)

- Native playlist creation, rename, deletion, track append/remove/reorder through the existing catalog edit API, with opaque IDs and server-state refresh.

## 2026-12-02 — Music native web view and optional staging (development)

- Optional German/English library, native transport, queue and lyrics view through the canonical public-v1 client and shared SSE. Existing administrator activation and separate isolated runtime staging; base updates preserve the optional Music asset. No automatic activation, independent client audio or real-VDR acceptance yet.

## 2026-12-02 — Music web scan controls (development)

- Native incremental/full scan and cancellation in the Music view, using existing provider capabilities, authorized mutation API and shared Music SSE state readback. No separate scanner or polling. CI pending.

## 2026-12-02 — Music API v1 current-track lyrics (development)

- Native on-demand paged synchronized/plain lyrics through the existing catalog transport and shared Music SSE. Existing native preferences, worker and cancellation remain authoritative.

## 2026-12-02 — Music API v1 native queue pages (development)

- Paged native queue reads with exact revision, selected row, total and catalog identities through the existing catalog transport. No new queue owner.

## 2026-12-02 — Music API v1 SSE and administrator intent (development)

- Native Music invalidations through the existing change feed and shared Browser/Device SSE; audited backend-scoped desired activation, separate from optional runtime payload. No new polling or permissions.

## 2026-12-02 — Music API v1 native mutations (development)

- Backend-scoped player control, track/album/playlist play and enqueue, favorites, playlist edits and scans through existing native MP3 workers and remote.control/CSRF/audit. No automatic replay or new database.

## 2026-12-02 — Music API v1 exact album expansion (development)

- Stable native album source alias and opaque albumId separate from artwork; exact paged track expansion through existing provider. Older providers retain browsing. No database or path exposure.

## 2026-12-02 — Music API v1 artwork (development)

- Backend-scoped native cover PNG by track identity with complete binary transfer and existing read authorization. No new cache or album identity shortcut.

## 2026-12-02 — Music API v1 catalog collections (development)

- Native paged artists/albums/tracks/genres/playlists, track search/favorites and playlist filtering. Preserve counts and provider flags; no source paths or guessed album identities.

## 2026-12-02 — Music API v1 read foundation (development)

- Backend-scoped capabilities/playback GET routes using existing add-on read authorization, stored activation intent and native snapshot projection. Inactive package remains disabled; no public mutation or SSE yet.

## 2026-12-02 — Music private backend runtime (development)

- Compose a backend-bound local Music facade in the existing daemon runtime context; typed snapshot, explicit invalidation lifecycle and native transport operations. Metadata remains inactive; no public API or automatic subscription.

## 2026-12-02 — Music native library editing and scan (development)

- Native typed favorite and saved playlist mutations with matched asynchronous completion, and incremental/full/cancel scan admission using existing native scanner. No second database or scanner.

## 2026-12-02 — Music native artwork transport (development)

- Transfer native PNG previews by track identity over bounded nonblocking same-socket frames. Complete images only, no second renderer or persistent cover cache. Dedicated artwork timeout accounts for native cold conversion.

## 2026-12-02 — Music native catalog playback (development)

- Play or enqueue track, exact album or playlist through native asynchronous completion with typed status/count, independently of catalog reads. No replay on uncertain timeout.

## 2026-12-02 — Music native playback control (development)

- Private typed MP3 playback control through native main-thread handoff, independently of pending catalog queries. Accepted is not decoder success; no replay after timeout. Development continues on work/music-addon.

## 2026-12-02 — Music private catalog query (development)

- Asynchronous private MP3 catalog page transport over SuiteBridge: native main-thread submission, correlated borrowed-row copy, bounded socket response and Agent typed codec. Existing service lanes stay free. CI pending.

## 2026-12-01 — Music native change hints (development)

- Private MP3 event invalidation via the existing SuiteBridge event worker and Agent subscription; initial/reconnect snapshot hint and domain isolation. No public SSE or runtime activation. Verification pending.

## 2026-12-01 — Music native snapshot (development)

- Private read-only SuiteBridge MP3 capability/playback snapshot and matching Agent transport operation; no public route, activation, stream or catalog mutation. Focused control-plane regressions added; verification pending.

## 2026-12-01 — Music workstream planning

- Start the independent [Music roadmap](addons/music/ROADMAP.md) and document native MP3 v1 service inventory and remaining integration gaps. No runtime, package activation or daemon change.

## 2026-10-11 — main documentation reconciliation (post-Phase 69)

The repository's `main` history has advanced beyond the July 2026 Phase-61 documentation entry below. Verified source baseline: `8d8dcfbf26d0b6760ad81dc4b2af4fbbd15d55b0` (merge: R2 Recording Device audio/index/SRT/WebVTT). This section reports **source merged to `main`**, not installed binary identity, live yaVDR acceptance or Phase-69.F compatibility acceptance.

- Numbered Phase 62 identity/security, Phase 63 Agent, Phase 64 Timer orchestration, Phase 65 media sessions, Phase 66 Home, Phase 67 Teletext/HbbTV, Phase 68 Legacy OSD and Phase 69 public API/client hardening reached their bounded closeouts; Phase 70 remains not started.
- Post-Phase-69 Multiuser added Human Account lifecycle, administration UI, Device pairing bootstrap and administrator approval. See [Current State](docs/CURRENT.md) for accepted scope and runtime gates.
- R2 Public-v1 Recording gained backend-scoped canonical Recording identities, bounded collection/folder/genre browsing, now/next EPG and Device-owned Recording session creation/status/stop. Access is grant- and backend-scoped; the R2 candidate is **not automatically promoted** into the accepted Phase-69.F baseline.
- 2026-10-11 changes add bounded Device index-backed duration/preparing status, authorized audio/subtitle track inventory, canonical WebVTT/SRT rendering and Device-owned subtitle selection without exposing native Recording paths or Browser sessions. Existing VDR index files are never silently overwritten for regeneration.
- 2026-10-10 deployment hardening avoids applying staged restrictive umask permissions to pre-existing system directories and keeps secrets modes explicit; a documentation reconciliation never modifies host permissions or databases.
- CI and merge history must not be confused with a real installed yaVDR daemon or Hisense audio/subtitle playback acceptance. Separate deployment authorization and runtime evidence remain necessary.

## Historical changelog entries

## Unreleased — documentation truth refresh

Repository documentation was reconciled against `origin/main` commit `44ae3102ab202ee0dfc974ee0bc9624b9219ad2d` on 2026-07-27.

Documentation changes:

- Phase 61 is recorded as completed and accepted rather than an open feature branch;
- PRs #102 through #108 are recorded as completed Post-Phase 61 Performance Hardening (B1-B4);
- PR #110 Remote/Live Overlay interaction hardening and PR #111 backend-scoped Global Search are recorded as completed cross-cutting features;
- Phase 62 Identity, RBAC and Accountability is the next strict runtime phase;
- current, planned, completed, historical, superseded and deferred states are separated;
- current architecture, parity, provider strategy and gap-matrix assessments were refreshed;
- stale Phase 46/49/58/60.15 current-position claims were removed from active entry points;
- completion/phase coverage guardrails were updated.

## Recent merged milestones

### Backend-scoped Global Search — PR #111

- Recording and EPG title/subtitle/person search for the selected backend;
- query-only SQLite read path with no provider lookup;
- deterministic pagination, detail-owner reuse and mobile timeout/stale-response handling;
- regression fixture with 174,164 EPG events.

### VDR Remote interaction hardening — PR #110

- only the pressed key moves;
- other keys remain visually available;
- internal in-flight guard prevents duplicate dispatch;
- browser calls remain within `VdrSuiteClientApi`.

### Post-Phase-61 Performance Hardening — PRs #102-#108

- faster EPG candidate and time-window queries;
- atomic EPG Genre evidence writes;
- no-op Recording Genre synchronization;
- no-op unchanged EPG upserts;
- throttled completed ETYPES cycles.

### Phase 61 — PR #100

- persistent backend-scoped Recording/EPG metadata, people and Genre platform;
- provider/derived evidence and explicit assignment states;
- query-only Genre browser and EPG Film/Serie/Dokumentation/Sport hierarchy;
- restart persistence and real-system acceptance.

## Authoritative history

- [Current State](docs/CURRENT.md)
- [Current Project Status](docs/development/current-status.md)
- [Completed Phases](docs/development/completed-phases.md)
- [Phase 61 Closeout](docs/development/phase-61-metadata-genre-performance-closeout.md)
- [Post-Phase-61 Platform Closeout](docs/development/post-phase-61-platform-runtime-closeout.md)

Future tagged releases can be summarized above this history without reintroducing branch-specific current-state claims.
- Music: coordinate explicit local music/video playback through the existing browser playback shell; preserve music during navigation and automatic Live preview.
