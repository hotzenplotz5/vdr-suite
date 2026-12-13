# VDR-Suite Strict Roadmap

## PERM — common media paths and native rights (11.12.2026)

The maintainer-authorized independent [PERM.7–12 continuation](media-path-permissions.md)
extends the existing PERM.0–6 Media Tools workstream across distributions and
add-ons. The real MLD import remains the first acceptance target; it does not
wait for all later integrations. Existing account/Agent/First-Run owners remain
authoritative; no second security authority and no change to numbered phase order.

## Music — optional add-on workstream

The approved independent Music workstream follows [MUSIC.0–MUSIC.6](../../addons/music/ROADMAP.md). Native MP3 remains the library and VDR playback owner; no duplicate catalog or scanner. This does not change numbered phase order or reopen completed phases.

## Purpose

This file owns the strict forward execution order, phase boundaries and phase-completion gates for VDR-Suite.

It does **not** own volatile branch heads, pull-request tips or transient CI state. Canonical operational phase status belongs in [Current State](../CURRENT.md). Exact live repository state must be read from GitHub. Completed evidence belongs in historical closeouts. Compact numbering belongs in the [Phase Map](phase-map.md).

The roadmap translates accepted architecture into an implementation sequence. It does not replace ADRs:

```text
ADR
  -> owns stable architecture and invariants

Roadmap
  -> owns execution order, coherent verticals and completion gates

Current State
  -> owns volatile completed / active / next phase status

Closeout
  -> owns exact historical implementation and acceptance evidence
```

A roadmap entry is never automatic permission to implement the next possible diff. New runtime work requires:

1. a binding product or architecture requirement;
2. an accepted-code gap proven against current `main`;
3. the smallest **coherent** change that closes that gap;
4. the applicable safety, CI, packaging and real-system acceptance gates;
5. an explicit kickoff when a new numbered runtime phase begins.

---

## Execution governance

- A chat discussion becomes a project decision only when represented in the repository through the appropriate ADR, roadmap, current-state or workflow contract.
- A slice is the smallest coherent safety/product change, not the smallest mechanically possible diff.
- Avoid artificial intermediate states and unnecessarily long stacks unless a real safety, concurrency, compatibility, migration or acceptance boundary requires them.
- Technical CI and architecture guards remain mandatory. User-visible milestones additionally use [Golden User Journeys](golden-user-journeys.md).
- Provider reachability never creates authority. An active operation, Timer assignment, media route, broadcast application or compatibility session never silently changes provider.
- Accepted architecture does not equal implemented runtime. A gap closes only through implementation plus the appropriate regression and acceptance evidence.
- Completed phase history is not renumbered. Only not-yet-started future phases may be reordered when architecture/product sequencing is explicitly updated.


## HbbTV — Discovery-/Addon-Extraktion ZURÜCKGESTELLT (Entscheidung 2026-11-23)

**Maintainer-Entscheidung 23.11.2026:** Keine separate Discovery-/Addon-Extraktion wegen zu hohen Aufwands. **Keine HDE-/HBA-Umsetzung beauftragt.** Die bisherige Integration bleibt erhalten; laufendes Ziel ist die Upstream-Anpassung der bestehenden drei HbbTV-Komponenten und deren Paket-/CI-Abnahme. Das ist **keine Wiedereröffnung von Phase 67**, kein Phase-70-Start und keine automatische Genehmigung einer physisch isolierten Addon-Runtime. Upstream-Kommentar in `Zabrimus/vdr-plugin-web` PR #1 wird berücksichtigt; die bestehende Wiedergabe/Session-Integration bleibt zunächst erhalten.

**Arbeitsplan, Phasen und Aufwandskorridore:** [HbbTV Discovery/Addon Extraction Roadmap](hbbtv-addon-extraction-roadmap.md).

---

## PWA — Local-first Webfrontend modernization (decision 2026-11-19)

**Status 2026-11-21: PAUSIERT (Performance-Optimierung; kein Rollback).**
Die funktionierende PWA-/Home-Basis bleibt bestehen. Nach den realen
yaVDR-Regressionen von PWA.15.18 und dem wieder revertierten PWA.15.24
wird die experimentelle Cold-Start-/Artwork-Beschleunigung bis zur
erneuten Priorisierung eingefroren. Der visuelle No-Artwork-Fallback
aus PWA.15.25 bleibt erhalten; das ist keine abgeschlossene
Cold-/Warm-/Return-Performanceabnahme. Spaetere Optimierung setzt
reproduzierbare Browsermessungen und gezielte Regressionspruefung
voraus. Funktionale Artwork-404-Korrekturen und unabhaengige Arbeiten
bleiben zulaessig. Details:
[PWA-Entwicklungsplan](../development/pwa-local-first-frontend-plan.md).

**Urspruenglicher Arbeitsumfang:** PWA.1–PWA.13.1 (local artwork, selected series covers, authorized Local-first startup and public logos), extending the existing
Webfrontend for both ordinary browser use and optional PWA installation.
Reuse the server read models, Client API, artwork previews and SSE feed;
add a versioned app shell, scoped IndexedDB read-model persistence and
bounded client artwork caching. Account/backend isolation starts with the
first slice. No framework migration, new polling, separate native app or
numbered Phase 70 kickoff. HOME.P real-browser acceptance remains open;
the PWA work does not waive cold-delivery or missing-artwork correctness.
Implementation order and acceptance: [PWA plan](../development/pwa-local-first-frontend-plan.md).

---

## SSE.H — Live-Update transport hardening (funktionale yaVDR-Abnahme PASS; 06.11.2026)

**SSE.H1/H2 und CW.H2 im realen yaVDR-Betrieb funktional abgenommen.** Der Operator installierte den verifizierten Daemon `b45c0cfe4a4` (`DAEMON_INSTALL=PASS`, aktiver Service, kein DB-Backup) und bestätigte direkte Wiedergabefortsetzung, Von-vorn-Start, Tonstopp beim Zurückgehen und browserübergreifende SSE-Home-Aktualisierung ohne Seiten-Neuladen. Getrennte Langzeitlast-, Cursor-Reconnect- und Mehrbenutzermessungen sind weiterhin nicht nachgewiesen. [ADR-0019 SSE strategy](../adr/ADR-0019-sse-event-stream-transport-strategy.md) bleibt gültig; Details im [SSE/Continue-Watching-Befund](../development/sse-continue-watching-hardening-2026-11-04.md).

**SSE.H3 evaluiert: Backend-weite Continue-Watching-Invalidierung vorerst beibehalten.** Die API liest Fortschritt actor-scoped nach; im SSE-Hinweis stehen keine Actor-ID oder Wiedergabeposition. Eine indirekte Aktivitätsanzeige und redundante actor-scoped Readbacks bleiben als Rest-Effekt dokumentiert. Ohne gemessene Last oder strengere Privatsphäre-Vorgabe kein zusätzlicher Actor-Fanout. **DEP.H1 auf diesem yaVDR geklärt und Installation bestanden.** Kein neuer Build, kein weiterer Dienstneustart, keine neue Branch/Phase 70, keine Zusatzberechtigungen oder Polling-Fallbacks.

**CW.H1 evaluiert (06.11.2026):** Ein Stop mit unveränderter, bereits gespeicherter Position benötigt keine weitere CAS-Mutation/SSE-Meldung, weil Continue Watching keinen separaten Stop-Status führt. Bei geändertem Endstand erfolgt ein CAS-bestätigter `notifyLive`-Write; beide Fälle sind im Frontend-Vertrag ergänzt. Keine Produktcodeänderung oder Neuinstallation nötig.

---

## PERF-E2E — Event-driven end-to-end latency (active, 29.11.2026)

**PERF-E2E.0/1 — first bounded Core slice:** recording cache completion now wakes the existing HTTP lifecycle owner via a nonblocking eventfd (commit `82bc9b8572f7c40782f42b318400c4ee2b149626`, [Core CI](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46299312144), [daemon build and regression](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46299312174)). All five workflows / fourteen jobs passed on that exact source; real VDR/browser latency acceptance remains open. No API, grants, database or Agent transport changes.

**Next bounded Core slice — Recording presentation:** background metadata enrichment queues backend/native-Recording invalidations after commit; the same lifecycle thread used to consume them at the next timed tick. Reuse the existing eventfd when the presentation queue transitions from empty to nonempty, preserving broad-hint dominance and deduplication. The extended existing wake-up regression passed locally against the exact changed queue/test source (Linux C++17). Isolated A/B using the same candidate queue, notification off/on, ten samples per mode, one-second idle select, no HTTP requests; elapsed from producer request start to queue drain: median **501.102 / 0.072 ms**, nearest-rank p95 **951.422 / 0.308 ms**, max **951.422 / 0.308 ms**. Not full-daemon, SSE-delivery or browser measurements. CI and real integration for this successor slice still open at authoring.

**Next bounded Core slice — simultaneous HTTP and worker readiness:** the first wake-up implementation consumed the notification but accepted a simultaneously ready client before publication. A native isolated socketpair/eventfd/select model with a partial request and a 150-ms receive timeout reproduced this ordering delay (20 samples/mode; median 155.947 / 0.002855 ms, nearest-rank p95 156.404 / 0.003346 ms, max 156.660 / 0.003355 ms, old/new ordering). This is not a full listener or VDR measurement. Drain the existing lifecycle tick before accepting the ready client, then accept one client in the same iteration; no new thread, request limit or global cadence change. Exact changed eventfd header contract compiled and passed locally; the real listener regression with both descriptors ready is added to the existing CI target. A request already executing can still delay publication; full integration and field measurement remain separate.

**Next bounded Core slice — wake during raw HTTP receive:** synchronous header/body recv can block lifecycle publication even after the previous readiness ordering fix. In a native socketpair/eventfd A/B, 20 samples per mode, 150-ms socket receive timeout, worker signals after 20 ms: median **135.682 / 0.0420035 ms**, p95 **136.214 / 0.048273 ms**, max **136.686 / 0.048523 ms** (blocking receive / wake-aware receive). The actual changed header compiled with C++17 and -Werror; native checks covered resumed input, timeout despite repeated wakes, simultaneous input/wake, EOF and unlimited timeout. Keep the existing socket timeout, call the existing lifecycle owner only before API dispatch and preserve the request bytes. No new handler, thread, polling interval, or restriction. Actual TCP listener header/body regressions are added to the existing CI target; full CI and field measurements for this slice remain open at authoring. Already-running API handlers and response writes are not addressed by this change.

**Next bounded Core slice — wake during ordinary HTTP response writes:** native socketpair with full send buffer, 150-ms SO_SNDTIMEO, worker signals after 20 ms, 20 samples per mode: median **135.695 / 0.0438565 ms**, p95 **135.795 / 0.097999 ms**, max **135.830 / 0.107362 ms** (blocking send / wake-aware send). Exact candidate wakeup header compiled with C++17 and -Werror, resumed send after drain, bounded timeout during repeated notifications and peer disconnect tested. Reuse the lifecycle wakeup during writes of already serialized responses, including existing queue-busy replies; no new handler, queue or worker, specialized stream/SSE/artwork writers unchanged. Actual TCP backpressure regression added to the existing listener test; full candidate CI and real field performance are not yet verified.

**Next bounded Core slice — HbbTV presentation hints:** the existing SuiteBridge event subscriber thread stores a daemon flag; publication previously waited for a lifecycle tick. Reuse the existing eventfd on the false-to-true flag transition, retaining coalescing, existing canonical publication and subscriber shutdown order. Native idle-select A/B with the actual candidate header, 12 samples per mode, worker signals after 25 ms: median **975.963 / 0.041367 ms**, p95 and maximum **976.373 / 0.075794 ms** (timed tick / event-driven). Exact header compiled with C++17 and -Werror; duplicate hints, re-arm after drain and eight concurrent producers tested. This is the local flag-to-owner handoff only, not real HbbTV frame or browser latency. No new protocol, thread or queue. The existing daemon regression is extended; CI and field verification remain open at authoring.

**Next bounded Core slice — fresh recording refresh request wake:** the existing cache worker slept for one second before consuming incoming dirty hints. The existing queue now signals its worker for fresh single-pass hints; multi-pass readback, failure backoff, startup delay and periodic metadata/artwork cadence remain on their existing timing. Native C++17 A/B with the exact candidate queue header and ten samples per mode, producer offsets 50–950 ms: median **500.202 / 0.0680585 ms**, nearest-rank p95 and max **950.142 / 0.102655 ms** (one-second sleep / condition-variable wake). Exact header compiled with -Werror; retry isolation, upgrade to multi-pass, new hints during read, timeout and shutdown tested. This measures request-to-queue-drain, not inventory I/O or full SSE/browser latency. Existing regression target extended; full daemon integration and field measurements pending.

**PERF-E2E.2 — Agent measurement instrumentation:** the existing 250-ms command interval and heartbeat capability snapshot remain unchanged (BAS.9). Extend the existing phase timing header (keep Core-side `BACKEND_AGENT_PHASE_SLOW` unchanged). Add local monotonic `AGENT_PERF phase=... duration_us=...` timings via the existing runtime logger, for slow phases (>=250 ms) or opt-in full tracing with `VDR_SUITE_AGENT_PERF_TRACE=1` in the Agent process environment. Fixed labels only; no credentials, paths, payloads or identifiers. Distinguish poll transport, reconciliation, assignment persistence/dispatch, receipt/result transport and persistence, heartbeat/observations and capability discovery. Nested durations must not be summed. A native focused test of the exact extended timing header (C++17, -Werror) verified threshold, opt-in formatting, exception isolation, return-value preservation and a deliberately delayed 260-ms operation. The existing Agent test is extended to exercise the delayed poll through the real runtime composition. No measured production speedup is claimed, no transport/lease/journal change; integration CI and real local/remote measurements remain open.

**PERF-E2E.3 — SuiteBridge recording snapshot handoff:** the embedded worker's existing accepted SNAP baseline was consumed by the Core's separate five-second VDR polling path. Notify the existing lifecycle wakeup after publication only when the recording list/marks counters, epoch, overflow or current-state boundary changes. The Core uses the same recording counter trackers on its existing thread; list hints only schedule the authoritative cache worker, and marks use the existing feed. Normal VDR polling, lease maintenance and SNAP cadence are unchanged. The exact candidate observation header was compiled with C++17 and -Werror against the unchanged handshake header; tests cover unchanged/unrelated counts, initial baseline, list/marks, epoch, overflow and freshness transitions. Isolated CV handoff model (one-second timer, ten samples per mode) median **499.452 / 0.0629955 ms**, p95 and max **949.828 / 0.248435 ms**; this is not the product's five-second cadence, actual eventfd integration, or native VDR/SSE measurement. Worker callback regression added to the existing test; complete integration remains pending. No plugin wire protocol or plugin source change.

**PERF-E2E.4 — skip redundant non-leaf Recording folder reads:** the canonical Recording folder controller always emits `singleRecordingLeaf`; the repository classifies it from the actual cached child folder structure. Outside Series, the browser now avoids probing explicitly classified non-leaves solely because their recursive recording count is one. Embedded leaves, legacy responses without the flag and existing Series artwork discovery remain unchanged. Node 22 isolated test of the exact extracted resolver (synthetic 25-ms loader, 20 non-leaves, four concurrent requests, ten samples per variant): **20 → 0** child requests, median **126.614 → 0.028 ms**, nearest-rank p95/max **128.065 → 0.228 ms**. Output parity, legacy fallback and retained Series lookup tested. This is not a browser/network or real VDR measurement. Existing frontend regression extended; full integration CI pending.

**PERF-E2E.4 — retain Recording SSE hints during initial folder read:** the owner stopped its subscription on navigation and did not subscribe again until canonical folder data and leaf resolution had completed. An update received during the initial request could therefore be missed until the existing 30-second refresh. Subscribe using the existing refresh lifecycle before issuing the first read. Existing loading guard prevents concurrent refresh; a queued hint triggers immediate canonical readback after completion. No new polling cadence, public API contract or transport. The exact changed owner and existing refresh module ran with the expanded auto-refresh harness in an isolated V8 execution (adapted Node assert/fs/vm interfaces, synthetic timers): baseline fails the early-subscription assertion, candidate passes the full harness including retained burst, hidden-tab, backend and detail tests. This is deterministic ordering evidence, not a real browser latency measurement; ordinary Node/CI execution and actual SSE reconnect timing remain pending.

**PERF-E2E.4 — stop obsolete series/leaf discovery:** the existing folder resolver continued recursively dispatching child reads after its owning view had changed; its caller previously checked the navigation guard only after all work finished and could resolve subsequent reads using the newly selected backend. Pass the existing guard into the resolver and recursive search, check it before every further read and after async completion, and bind the backend at entry. Already-issued requests finish normally; no new cancellation transport or polling. Exact before/after resolver in isolated V8 with 24 series folders, four in-flight reads and a navigation change: **28 → 4** requests (24 unnecessary reads avoided), normal recursive representative lookup unchanged. Extended auto-refresh harness (adapted Node interfaces) passes backend switch and deactivation plus existing cases. Existing regression tests extended; ordinary Node/CI and real browser measurements pending.

**PERF-E2E.4 — reuse canonical representative covers:** [9d6a38406404](https://github.com/hotzenplotz5/vdr-suite/commit/9d6a3840640425c546573c7d6bc469a27c8612fe) exposes the existing browse-index representative on classified Series folders in the legacy Recording projection without changing public-v1 or Home pagination. Recording retains its previous cached/manual precedence; empty covers are resolved results, older responses and deeper/unrecognized structures keep compatibility. Isolated V8 test: **20 → 0 additional folder reads**; cover parity, empty cover, legacy and embedded leaf tested. Native controller and frontend regressions extended; no production latency claim.

**PERF-E2E.4 — SSE-owned healthy Recording refresh:** [8770bef81efe](https://github.com/hotzenplotz5/vdr-suite/commit/8770bef81efeb56096e9f50887e9d6296dfd8a1e) removes the regular 30-second refresh in the ready/subscribed folder view. Existing timed recovery remains for failed reads, unavailable push and incomplete cache. Reconnect/resync, initial load, hidden-tab resume, pagination and navigation retain hints; detail resync also refreshes metadata. Expanded isolated V8 harness passes; synthetic 90-second idle period: zero extra reads. Opt-in browser diagnostic capture measures first matching Recording SSE hint to changed folder DOM commit and next animation-frame opportunity, reporting median/p95/max/n, with incomplete samples distinguished. Not physical paint or cross-host measurement.

**PERF-E2E.3 — native status hint to observation owner:** new private zero-payload StatusSubscribe operation on the existing Unix control socket, separate from HbbTV. Native callbacks retain bounded counters and an atomic coalescing hint, MainThreadHook transfers without blocking, existing event dispatcher sends notifications. Matching local embedded runtime wakes its existing observation worker for the authoritative SNAP; initial/reconnect readback and existing health cadence/failure backoff remain. No shorter polling interval, second counter authority or native mutation change. Existing control-plane server/client and observation worker tests extended; native CI and real VDR latency pending.

**PERF-E2E.2/1/5 — remaining Agent/Core source audit and opt-in trace:** the existing Agent loop runs one command executor; the fast poll reconciles durable inbox state, sends authenticated POST, then validates/persists/dispatches assignments. Each HTTP call currently creates a curl handle; the Core listener closes normal HTTP connections and executes handlers synchronously. A blocking long-poll inside that handler would delay unrelated requests and lifecycle work. An authenticated, generation/lease-fenced nonblocking wake stream after durable assignment commit could wake the same executor; it must not itself deliver/execute a command. This is a remaining implementation task, not an achieved push replacement. Existing 250-ms interval and heartbeat/recovery semantics unchanged. `VDR_SUITE_CORE_PERF_TRACE=1` adds fixed-label local monotonic `CORE_PERF` microsecond measurements for handler families, ordinary HTTP serialization, Agent authentication/command-poll repository and serialization phases, browser SSE frame queue age and SSE socket writes. Queue age starts at enqueue, includes initial/resync frames, and is not browser reception; failed socket writes have a separate label. Durations can overlap; no cross-host clock subtraction. Existing slow diagnostics remain. No production latency or load evidence yet.

**PERF-E2E.2 — Core command-ready SSE source:** existing command repository publishes disposable, exact-Agent/instance/generation-scoped hints after assignment commit and replay update; the private authenticated POST `/api/agent/v1/commands/events` reuses the command-poll lease check and existing bounded SSE writer. Initial/reconnect/overflow hint requests canonical readback; no reservation, command payload or second executor. Existing repository and HTTP lifecycle tests extended. The Agent consumer uses the same protected curl settings and a dedicated outbound hint reader; it wakes the single existing executor, drains coalesced assignments to empty, retains heartbeat priority and existing fallback cadence only while disconnected/unsupported. Initial/reconnect readback, queue overflow and durable recovery remain. The existing bounded SSE writer runs in a lazy separate Agent pool, avoiding Browser/Device capacity regression; the native listener regression occupies four Agent streams while Browser and Device remain usable. Native CI and real hardware pending; heartbeat recovery still covers external-process DB writers.

**PERF-E2E.4 — retire global legacy EPG change-feed polling:** the served deferred EPG runtime previously requested `/api/vdr/changes` immediately and every five seconds, independently of the shared Browser SSE socket. Use its existing authenticated session/physical EventSource, route backend-scoped update/resync hints to the same legacy Timer/Recording and Home hero owners, coalesce same-turn changes, retain hidden-tab hints and discard old-backend work. No duplicate Recordings2/Home rail refresh, no interval or fallback poll. Normal cursor-preserving reconnect is not a change; epoch/gap resync reads the authoritative owners. Synthetic idle calculation: 12 periodic HTTP requests/minute/tab removed, excluding initial read and SSE reconnect/heartbeats. Extended shared SSE regression covers actual consumer/session composition. Real browser acceptance pending.

**PERF-E2E.4 — EPG detail timer readback by event:** remove the existing 3.5-second live Timer list polling from mounted EPG detail cards. Card creation and confirmed operation response schedule a coalesced one-shot canonical live/no-store read after mount; the shared Browser SSE owner routes Timer-domain hints and resync to the same detail owner (also on Home/Genres). In-flight hints are retained, backend and logout boundaries discard stale results, hidden-tab resume revalidates, errors keep the last state with no new retry timer. The existing Timer intent/mutation and matching semantics are unchanged. Synthetic idle calculation: approximately 17.1 periodic Timer HTTP reads/minute per open detail document removed. Focused browser fixture extended; real acceptance pending.

**PERF-E2E.4 — retain Timer UI during live refresh:** the existing app owner coalesces in-flight SSE hints and skips rebuilding an unchanged same-backend Timer list; conflict responses are scoped to the current view/request. The Timer module now updates only the conflict panel and affected badges instead of recreating every editor; explicit list reload clears an obsolete conflict projection. A failed background read retains the last successful list with a stale notice. Existing canonical live Timer/conflict routes and mutation behavior remain unchanged. Focused regression covers one follow-up for a burst, no-op render, backend/navigation race and conflict-only DOM identity. Real browser acceptance pending.

**PERF-E2E.4 — avoid Recording readback on normal SSE reconnect:** the shared browser stream already replays missed events or emits an explicit resync on cursor gaps/epoch changes. Do not additionally fetch the entire folder or detail on every socket open following an error. Initial load, actual replay, explicit resync, existing sequence-reset recovery and failed-read recovery remain intact. Extended reconnect regression checks zero reads on cursor-preserving reconnect, one read on replay and one on explicit resync. Real browser acceptance pending.

**PERF-E2E.4 — Genre index invalidation from shared SSE:** route same-backend recording/EPG hints through the existing browser feed to the Genre owner. Refresh visible overview or already loaded result pages, coalesce bursts and retain pending hints through reads, pagination and open detail ownership. Unchanged result projections keep DOM and rich recording metadata; changed/new items reuse bounded existing enrichment, with obsolete metadata entries removed. Inactive views retain invalidations; logout clears the scoped cache. No new polling or socket. Focused Genre/Shared SSE fixtures extended; browser acceptance pending.

**PERF-E2E.4 — EPG timeline targeted live readback:** route event/channel invalidations from the shared browser feed to the existing timeline owner, invalidating inactive cache and refreshing the visible channel window. Event-only changes reuse the current catalog; channels changes read the catalog first. One in-flight read retains pending hints, stale backend/navigation/logout completions do not apply; unchanged content retains DOM. Changed desktop timeline updates only the workbench main, preserving the existing sidebar; mobile inline details defer refresh until close. Errors keep the last visible data. Extended existing EPG and login fixtures; real browser acceptance pending.

**PERF-E2E.4 — SearchTimer live list readback:** route the existing `searchtimers` domain and resync through the shared browser feed. The app coalesces pending canonical Public-v1 list reads and skips unchanged projections. An open card/create form or unresolved local operation defers background list replacement; closing cards, normal operation completion, explicit reload and visibility resume use existing owners. In-flight old-backend/session results are discarded; errors retain the previous list. Operation SSE/GET, revision/ETag and single-dispatch semantics remain unchanged. Extended SearchTimer workflow, shared SSE and bootstrap fixtures. EPG intermediate CI exposed a missing isolated renderer state variable; its fixture now supplies the production state. Real browser acceptance pending.

**PERF-E2E.4 — Home Now/Next live refresh ownership:** route existing EPG/channel SSE hints to the Home hero owner; coalesce during ongoing channel/programme reads and pagination, preserve hints and avoid sequence supersession. Event-only refresh reuses the channel catalog and refreshes all already exposed bounded 24-channel pages, not unloaded pages. The existing incremental keyed DOM and separate artwork owner remain unchanged. Pending near-end pagination resumes after live refresh. Deterministic regression covers burst during a two-page read, one subsequent refresh and no additional catalogue request. No recurring timer or additional SSE socket. Real browser acceptance pending.

**PERF-E2E.4 — runtime deployment regression:** the 30.11.2026 yaVDR test reproduced loss of the separately installed Image Gallery frontend during atomic base-tree replacement. Restoring only the gallery JS restored the menu without a daemon rebuild; no Debian package was registered on that host. Preserve the explicitly known optional regular file across full and frontend-only replacement, without adding it to the base stage or accepting arbitrary extra files. Extend the existing isolated deployment regression; real update acceptance and CI remain pending.

**PERF-E2E.4 — HbbTV media read single-flight:** current provider branch `479a6c797123` publishes presentation frame revision hints only; SuiteBridge rejects zero frame revisions. Media socket/geometry/pause/stop and runtime lifecycle transitions are not guaranteed to publish frames. Removing media or session status reads on this evidence would lose state transitions. Preserve the existing read/recovery cadence for now, but prevent active session STATUS or view refresh from starting overlapping MEDIA reads while a previous read/attachment is pending. The existing timer and session sequence fence are reused; no extra timer, wire contract, or playback owner. Extend the production HbbTV surface fixture with a delayed media response across multiple status ticks. Complete push replacement requires an authoritative media/session change source, including expiry/close without a new frame, and separate compatibility/field acceptance.

**PERF-E2E.4 — HbbTV session read ownership:** the same timer restart pattern also existed for STATUS when a mounted Live view reopened. Use a single in-flight read identity, invalidate it on pause/close, and retain the established status cadence without restarting the timer on render/open. A confirmed closed mutation result restores broadcast and clears the session directly; a closing result still uses the existing authoritative STATUS confirmation. Failed close resumes the existing status path. Extended surface fixture holds an active STATUS response across repeated opens and confirmed close; no new recurring timer or provider contract. Provider audit also found that close confirmation/finalize is currently driven by STATUS and asynchronous media socket failures can be discovered on read without a frame. Full push conversion therefore needs a separately reviewed provider state-notification contract and Core-owned expiry handling; frame hints alone cannot replace STATUS/MEDIA. Independent frontend/polling work may proceed.

**PERF-E2E.4 — Recording index / Media Tools preview polling audit (30.11.2026):** source baseline `7fe111323864`. The Recording playback index is the native TS seek/duration index, not a search index. `VdrRecordingIndexUpdater` already waits for the spawned worker on a detached thread and commits succeeded/failed under its shared mutex. The canonical playback-status handler owns session/actor/backend checks, independent duration/segment validation, cache update and indexed-seek enablement; the browser polls only while seek is preparing, at 750 ms (five consecutive errors terminate). No completion event is currently emitted by the worker. Proposed bounded follow-up: publish a completion hint after releasing the worker lock through the existing Core lifecycle/change-feed/SSE ownership, then one authorized readback by the persistent Recording playback owner (initial/reconnect/resync and stale session fencing). Preserve public-v1 Device status semantics and never rebuild an existing index. No new worker, route or polling loop.

**PERF-E2E.4 — Media Tools preview audit:** source inventory already uses `mediaImportSources` SSE only on actual inventory change; durable operation status has its own existing SSE. `BackendAgentMediaImportCatalog::acceptPreview` commits an authenticated, current-slot result (including unavailable/duplicate) but does not publish an invalidation. The same Agent observation path returns the next preview request and can progress without a browser. Browser repeats selected preview GET every 4 s (max 40 pending reads), batch precheck up to seven reads/source, and background preview up to 15 reads/source with a 4-s pending interval. The local background-owner wait also uses a 1-s timer while selected/batch work owns the slot; it does not itself issue HTTP in that branch. Proposed follow-up: use existing authenticated Core SSE with a distinct backend-scoped preview-completion invalidation, no filename/source payload, and coalesce authorized pending readbacks across selected/batch/background owners without replacing a current manual slot. Keep initial/cached lookup, explicit dynamic refresh, terminal timeout, generation/selection fencing and reconnect/resync; never turn a readback into an import or replay a refresh mutation. Inventory change and preview readiness are not equivalent, and no broadcast of private session/source identity is proposed. Review the event contract before implementing; no product-code change or measured speedup in this audit. Actual Agent observation/preview scheduling latency and multi-client slot arbitration remain separate measurements.

**PERF-E2E.4a — native index completion producer:** the detached index waiter now commits terminal results and one-shot directory completion under its existing job lock, then wakes the existing HTTP lifecycle outside that lock. Callback removal is synchronized with destruction; worker never accesses daemon or SSE state directly. The Recording controller maps completed directories to currently pending backend contexts; the existing lifecycle publishes a narrow `recordingIndex` backend-only hint without filesystem/session identifiers or snapshot refresh. Success/failure and one-shot drain tests extend the native updater and feed regression. Browser polling remains unchanged until the consumer and reconnect/readback regression are in place. Device/API-v1 status and native index safety unchanged. Native build/integration CI pending.

**PERF-E2E.4a — Recording browser completion consumer:** the existing progressive Recording owner subscribes to the shared Browser SSE transport while seek preparation is pending. Subscribe before one canonical status read; backend-scoped `recordingIndex`, open/reconnect and explicit resync coalesce, preserving a hint that arrives during a read. No periodic 750-ms status timer or retry loop remains; failed reads wait for a genuine event/reconnect, and missing push is shown truthfully rather than creating a fallback polling loop. The subscription closes at terminal result, stop, fallback, page teardown or destruction; session/path identity and stale owner fences remain. Extend the actual playback controls fixture to show one initial pending read, no idle/unrelated-event reads, a single completion read for a burst and enabled seek on the same MediaSession. Device status semantics and normal streaming unchanged. Full CI and field acceptance pending.

**PERF-E2E.4b — Media Tools preview completion producer:** accepted current-slot Agent observations now mark a coalesced backend-only `mediaImportPreview` invalidation, drained by the same Core lifecycle as inventory changes. Rejected/stale observations do not emit it; success, duplicate, unavailable and insufficient results share the same existing readback. No source IDs, paths, preview contents or operation commands in the event; no new endpoint, database, worker or timer. Native catalog and feed tests cover independent invalidation, one-shot draining and stale reports. Consumer migration and full CI pending.

**PERF-E2E.4b — selected Media Tools preview consumer:** selected source uses the existing shared source SSE subscription and initial authorized GET. A pending response waits for `mediaImportPreview`, reconnect/resync or foreground readback; a revision fence catches completion during the HTTP read and coalesces bursts. The previous 4-second/40-read loop is removed for selected preview; its existing maximum wait becomes a single terminal deadline without a request. Explicit cached-first and refresh-once semantics remain unchanged. Background requests cannot displace a selected preview even while cached metadata is visible. Batch, background and duplicate-destination wait paths remain for subsequent slices. Production composition fixture checks unrelated events, one completion read and resync without a duplicate refresh. CI and real acceptance pending.

**PERF-E2E.4c — Media Tools batch review consumer:** replace the seven-read/4-second loop with the same preview event revision, one initial GET per film and event-driven readback of its pending slot. Preserve the existing 24-second wait budget as a terminal deadline; it never sends a request. Explicit new selection cancels only the ephemeral unconfirmed review, and starting a review waits for a selected pending preview to settle before using the single Core slot. No submitted operations are changed. Reset/unmount cancels pending waiters. Extend composition regression to assert foreign events cannot advance a pending batch and accepted completion can. Background and duplicate-destination wait migration remain open.

**PERF-E2E.4c — Media Tools background preview:** one initial read for each unchecked source, followed only by matching backend preview events/reconnect/resync while pending. The former 15-read/4-second loop becomes a terminal 56-second deadline; no request is sent on timeout. Manual selection and batch review cancel the background waiter and fence late responses. Local blocked-owner checks no longer repeat every second: resume on existing selection/operation/review transitions and SSE. Retain the single idle scheduling turn for the first/next unchecked source, not a timer that rereads pending state. No mutation, duplicate import or source-catalog reload follows from background completion. Composition regression covers foreign events and selected priority. Full CI and field acceptance pending; duplicate-destination wait and post-import inventory reconciliation still need audit.

**PERF-E2E.4d — post-import inventory catch-up:** remove the independent twelve-retry/4-second catalog loop following confirmed VDR import success. Queue one initial canonical read through the existing source refresh owner; subsequent `mediaImportSources` events, reconnect/resync and manual refresh share the same fresh-catalog reconciliation. Stale/failed reads do not release same-source cleanup UI; the existing authoritative fresh-catalog predicate and Core revalidation remain unchanged. Preserve the verified success receipt while awaiting Agent inventory. Composition test simulates stale then changed Agent catalog without a retry timer. No changes to durable import/cleanup operation dispatch. CI pending.

**PERF-E2E.4d — existing-recording TMDb target lookup:** the last Media Import preview-status loop (20 delayed reads) uses the same preview event wait and one 80-second terminal deadline. The explicit selected metadata action has priority over background and unconfirmed batch review; it waits for an existing selected preview and fences source/metadata identity at each response. Selection change, inventory invalidation and teardown cancel the waiter; no extra metadata assignment or import is sent. The existing composition test covers pending then completion and exact target resolution. Media Import module now has no periodic HTTP status or inventory polling; the remaining timers are one-shot admission confirmation, terminal deadlines and first/next source scheduling. Full CI/field acceptance and Agent observation cadence measurement remain open.

**PERF-E2E.4 — native Recording cut producer and journal:** extend the existing SuiteBridge status counter/notification with optional schema-4 `handler_change` (legacy aggregate unchanged). Core maps it to the narrow backend-only `recordingCut` domain, independently of the Recording cache. Extend the existing cut reconciliation worker with accepted embedded rows on startup, accepted dispatch, native handler/list hints and the existing 30-second start grace; healthy long-running cuts do not trigger recurring native readback. Exact verified/failed transitions publish through the same HTTP lifecycle; no automatic unknown dispatch. Avoid unchanged verified SQLite writes. Extend native and journal regression coverage. Browser cut/marks verification migration, exact unknown-operation recovery, full CI and real VDR acceptance remain open. No measured production improvement claimed.

**PERF-E2E.4 — native editing browser:** exact journal-owned GET readback by operation ID on existing cut/marks routes; no mutation transport on that branch. Existing Recording SSE routes native marks, native handler, cache completion, reconnect/resync and explicit visibility/manual recovery to the mounted editor. Remove both recurring browser verification and cut-state timers; one POST per explicit intent, one initial readback when unresolved, then events. Preserve the cut result projection, unknown outcome, in-flight hint and playback-owner boundaries. Regression fixtures extended; legacy external-Agent terminal result notification and full CI/field acceptance remain open.

**PERF-E2E.4 — Core worker scheduling:** remove unconditional one-second cut/marks journal scans. Wake existing workers on startup, scoped native hints, observation recovery and durable legacy Agent results. Retain the embedded cut start grace and five-second recovery only for unresolved work with unavailable/older hints or failed reads. Candidate query is backend-scoped and distinguishes empty results from query failure. No native mutation replay added. Unknown native ledger recovery, embedded marks independent reconciliation and field acceptance remain open. No measured production improvement claimed.

**PERF-E2E.4 — exact native ledger recovery:** private typed NCUT/NMARKS LOOKUP reads only existing canonical provider-epoch ledger entries, never reserves or executes. Embedded journal owners recover exact accepted/rejected evidence and continue canonical native verification independently of the browser. The existing marks worker includes embedded pending rows. Stale/missing/unknown ledger evidence remains unresolved; no cross-epoch inference or automatic mutation. Targeted retry only for transport/in-flight evidence or the existing start grace. Tests and plugin build notes extended; full CI/field acceptance and HbbTV migration remain open.

**PERF-E2E.4 — Media Check completion:** the existing local read-only Media Check worker publishes a backend-scoped completion hint after its report is readable, waking the existing Core lifecycle. No report, actor, recording or check identifier enters the feed. Recording Hero subscribes through the shared Browser SSE owner before one exact authorized status read; matching hints, reconnect and resync drive further readback, retaining in-flight hints. Manual status read remains available; no two-second request timer or new worker. Detached/terminal owners close their subscription. Native completion and actual Hero control fixtures extended. The backend-scoped hint reveals check activity timing to other authorized backend-feed subscribers; report content remains actor-scoped. CI and real acceptance pending.

**PERF-E2E.4 — Series metadata completion:** remove the Home Series detail retry timer (previously 2–60 seconds, up to eight IDs per batch). The existing Core enrichment worker already publishes exact native IDs after both Found and NotFound commits. Reuse the Recording Discovery SSE batch, accept terminal negative evidence as well as available metadata, preserve unsettled/in-flight IDs across superseding feed events, and revalidate unresolved IDs once on reconnect/resync/visibility recovery. No new transport, server request timer or enrichment provider. Bound targeted readback fan-out to the existing Series concurrency per batch. Canonical membership renders first, and unrelated Home owners remain independent. Existing initial-Home fixture extended with targeted completion and reconnect coverage. CI and field acceptance pending.

**PERF-E2E.4 — readiness and demand-owned workers (2026-12-01):** EPG shell readiness and browser session readiness use their existing lifecycle events instead of retry timers (`4b6bc35066c6`, `7bbe5633f0ec`). SearchTimer editor uses the EPG form/channel readiness owner (`71b9805eb52c`). The existing EPG metadata worker wakes on queued demand while keeping batch cadence (`a86a8b75f67a`); HEVC recovery uses an interruptible wait without changing its recovery schedule (`a56c0b644e62`). All five hosted workflows passed on the latter cumulative head.

**PERF-E2E.4 — idle and visibility boundaries (2026-12-01):** Recording cache skips empty one-second maintenance ticks until queued work or the existing 60-second metadata deadline (`a35f191dce71`), preserving readback retries and artwork work. Device administration mounts on first category entry; hidden categories and tabs suspend pairing refresh and resume through the existing owner (`92b1d93c0d5d`). Terminal HbbTV sessions cannot revive media polling from late responses, and unchanged geometry avoids repeated layout work while preserving resize and legacy-browser handling (`2f523ea7b9c0`). HEVC Publish recovery loads its committed inventory only after an eligible operation passes identity and trusted-source checks, at most once per refresh. No provider, authorization or mutation contract changes. Active pairing and HbbTV status/media polling remain until their respective authorized event contracts provide equivalent coverage. See browser performance hardening acceptance for evidence boundaries. No new installed-runtime acceptance claimed.

**PERF-E2E.4 — indexed playback history and progress (2026-12-01):** the existing Recording cache resolves individual internal/native IDs using two nonunique backend-scoped indexes (`cf290ff7e509`), preserving catalog title/path ordering. Continue Watching and Recently Watched no longer materialize all recordings per history item or revision lookup. Exact actor/backend/native progress reads reuse the existing progress index and retain zero-position CAS tombstones (`6a76e746333`). History list projection loads only the requested IDs in one sorted SQL statement, retaining a filtered snapshot fallback for requests beyond SQLite's variable limit and avoiding catalog/metadata reads for an empty list. No authorization, revision, response shape or mutation contract changes. Native fixtures extended; synthetic SQLite query-plan evidence recorded separately from hosted CI and real acceptance.

**PERF-E2E.4 — page-scoped Genre and EPG projection (2026-12-01):** Genre EPG count and paging share membership predicates; the existing assignment index receives backend/type scope. Select lightweight event keys before description/artwork/genre projection, preserving overlap, film subgenre, duplicate membership and backend semantics (`3e11b9197e76`). Manual recording metadata is restricted to page-native identities and compatible cache-key aliases using the existing recording/manual indexes. Now/Next ranks only cache identities, then loads payload by the composite cache key in the same statement. Recording Genre pages likewise select target IDs before the large metadata payload and preserve numeric start/title order with a deterministic target-ID tie break. No new indexes, schema, external provider, API or ownership changes. Synthetic SQLite comparisons and native regression fixtures are recorded in the browser-performance acceptance document; hosted CI and real acceptance remain separate.

**PERF-E2E.5 — synchronous Core HTTP and backpressure (2026-12-01):** the listener still owns authorization, handler dispatch and lifecycle serially; image, streaming and SSE delivery have independent existing writers. Avoid repeated whole-request parsing and response copies (`f214e5fd137a`); release the shared EPG/Recording refresh lease for the read-only HEVC Publish probe, reacquire and recheck native evidence before existing CAS publication (`bad3f22ba009`); keep fast ordinary responses inline and hand off only an unsent serialized suffix on socket backpressure using the existing buffered writer type (`47703b580608`). Separate lazy capacity avoids starving existing writers; full/unavailable capacity retains synchronous delivery rather than rejecting requests. Extend opt-in phase diagnostics with receive/parse, lifecycle, socket write/queue and SQLite transaction mutex wait. Native fixtures cover fragmented binary bodies, lease progress/exception recovery and a second client completing while a large response remains unread. Synthetic copy measurements and unresolved handler audit are recorded in [acceptance](../development/browser-performance-hardening-acceptance.md#synchronous-core-http-handlers-and-backpressure-2026-12-01). Actual synchronous native/provider work, slow request reception, saturation fallback, staged HEVC review verification and end-to-end acceptance remain open. No parallel mutation dispatcher, provider contract or grant change.

**PERF-E2E.5 — passive Timer freshness inventory reuse:** the existing lifecycle selects up to four managed bindings. Each previously requested a strict native Timer inventory and an independently mapped inventory, both `/timers.json`, even for the same backend/generation. Reuse only a successfully compared pair within the current passive refresh pass, preserving the original observation timestamp, existing 30-second freshness check, live Agent lease/generation recheck and repository CAS. No reuse for actual CREATE/DELETE/MODIFY readback, later lifecycle passes, or other backend generations; failed pairs do not seed reuse. Four same-backend present bindings need two instead of eight provider calls (synthetic request count, not measured network latency). Existing native inventory fixture extended; opt-in lifecycle subphase timing records native work without new sensitive fields. Hosted CI and real acceptance remain separate.

**PERF-E2E.5 — native Timer snapshot refresh scope:** the existing CREATE/DELETE/MODIFY completion summaries now identify the exact affected backend (including verified no-effect MODIFY resolution). The same lifecycle coalesces pending backend IDs and retains only failed refreshes; a confirmed refresh emits its existing Timer invalidation and retires only that backend. No new readback authority, retry cadence or native effect. Independent/unrelated backends are not repeatedly queried after an operation. Existing productive CREATE runtime fixture and structural regression extended. Hosted CI and real acceptance remain separate.

**PERF-E2E.5 — staged HEVC Review GET body isolation:** after the existing actor/backend admission, exact durable review lookup and Publish capability computation, defer only the staged read-only body to a lazy separate instance of the existing buffered writer. It runs the same full media verifier and canonical source resolver already used by the Stage recovery worker; no optimistic result, cached verification, new mutation, permission, polling or route. Non-staged review states and non-native test/in-process callers remain synchronous. Response headers and JSON fields remain unchanged; saturation/resource failure retains the original synchronous path. Existing native HTTP regression holds the authorized review body while a second control request, unauthorized request and lifecycle wake complete, and the Media Tools API fixture compares synchronous/deferred payloads and actor/backend scope. Hosted CI and real acceptance remain separate.

**PERF-E2E.5 — incomplete HTTP request isolation:** the single listener now multiplexes byte assembly for accepted TCP and native OSD sockets with the existing lifecycle eventfd. Preserve existing Content-Length/parser semantics, per-read idle timeout, kernel peer admission and one serial handler owner. A bounded read quantum keeps other sockets and lifecycle hints eligible even during large fragmented transfers. Each transport uses the existing listen backlog size for its pending receive set; when full the kernel backlog remains the admission path (no new HTTP rejection). Regression: two incomplete header/body requests remain open while a third completes, then both partial requests complete successfully without early dispatch. The existing timeout, wake, native OSD and binary fragmented body tests remain in the graph. Saturated receive sets, synchronous handlers/lifecycle and real E2E latency remain separate evidence.

**PERF-E2E.5 — snapshot domain update copies:** the existing serial SnapshotCacheService previously copied the complete backend snapshot and then copied it through the cache's scoped and legacy representations for every status/timer/channel/recording/event change. Preserve the legacy last-updated-backend view and scoped storage but update only the changed member in both when that backend is already current. When switching backends, copy the scoped result once to the legacy view. Scoped recording removal/event merge copy only their changed vector; whole-snapshot updates move the final scoped copy. No new cache or threading model. Regression checks same-backend unrelated storage and cross-backend/legacy semantics. No real latency claim.

**PERF-E2E.5 — failed change-state read avoids false refresh:** the RESTfulAPI adapter retains its historical empty-counter result on non-200 but marks the transport observation unavailable. Once the normal startup snapshot is established, the existing polling owner retains the last valid counters instead of interpreting failed reads as real zeros. It clears cycle-local change events before each read and after exceptions, so an unavailable backend does not replay the previous cycle's SSE hints or trigger spurious provider refreshes. Initial startup remains unchanged for providers without the optional change-state endpoint, including MLD. Native adapter/polling regressions cover non-200/404, unchanged recovery, real subsequent changes and exception after a successful change. Actual network timeouts still occur on the serial poll path; no new gate, cadence or retry policy.

**PERF-E2E.5 — selective EPG merge:** replace the nested scan of the cached event vector per incoming event with an incoming-ID index and a single pass through the existing vector. Preserve the existing first-match rule, order, repeated IDs, empty IDs, append semantics, backend isolation, preview cache and generations. Expected average merge lookup work changes from O(cached × incoming) to O(cached + incoming), with O(unique incoming IDs) temporary index memory. Both scoped and legacy paths use the same local helper; no new cache or refresh owner. Native regression covers duplicate/empty IDs and ordering. Provider I/O is still synchronous.

**PERF-FINAL.1 — provider transport timing (initial diagnostic slice):** extend the existing opt-in Core trace with fixed DNS/connect/send/receive/parse/total/failure spans for BasicHttpClient, including failed requests. Native deadline fixture tests successful and timed-out responses with trace on/off. No provider, timeout, mutation or ownership change. Synchronous lifecycle calls, completion fencing, full regression and real E2E remain open.

**PERF-FINAL.1 — shared diagnostics prerequisite:** serialize concurrent sample append/eviction and snapshot reads on the existing RuntimeDiagnosticsService; aggregate outside the lock from a bounded value snapshot. Extend the existing native regression with concurrent writers and readers. No provider or lifecycle ownership change; full CI and real E2E remain open.

**PERF-FINAL.2 — bounded closeout (2026-12-02):** performance implementation scope complete; no further speculative optimization planned. CI #13751 on `c601ee3d266e4993b2c35f0eb97dacd1c56122c7` confirmed the native failure-preserving EPG and deferred acquisition regressions but failed linking the actual HTTP integration fixture. Candidate `7aa2de730b6258f3a6a530518debdac37afe22e4` adds only its three missing production EPG cache sources to the existing test target. [CI #13752](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46873387079) and [Recording R2 #3272](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46873387248) must confirm the complete test, including the actual-outcome audit and legacy EPG route equivalence markers. Automated acceptance and real yaVDR acceptance remain separate; no installation or measured speedup claimed. HbbTV STATUS/MEDIA retirement needs a later provider event-contract extension and is not a closeout blocker; broader successful-payload JSON parser hardening is outside this scope. Follow the existing [end-to-end protocol](../development/browser-performance-hardening-acceptance.md#real-system-end-to-end-comparison) and canonical deployment contract. Only demonstrated acceptance failures may reopen implementation in this slice.

**PERF-FINAL.2 — native checkpoint:** CI #13749 confirms five new acquisition/owner markers on `8f9a4225c533`; native aggregate failed compiling the newly extended HTTP fixture (missing complete preview-controller type). Add the defining include. Actual HTTP/security integration and final-head CI remain pending; see acceptance.

**PERF-FINAL.2 — failed EPG acquisition:** distinguish non-200 native event responses from successful empty windows in existing refresh owners. No retirement, preview publication or artwork enqueue on failed acquisition; report the actual fetch failure and retain normal legacy reads. Both manual SearchTimer entry points preserve unavailable on failure. Native adapter/service tests and actual fast-test wiring added. HTTP-200 tolerant mapper unchanged; CI and runtime evidence pending.

**PERF-FINAL.2 — acceptance preparation:** retain the canonical Home now-next dispatch after CI #13745 detected its structural owner drift; checker unchanged. The [end-to-end protocol](../development/browser-performance-hardening-acceptance.md#real-system-end-to-end-comparison) records comparable browser, Core/Agent and SQLite evidence across all requested surfaces. HbbTV STATUS/MEDIA retirement remains dependent on complete provider events; remaining serial persistence and overload fallback require measured traces. No real deployment or quantitative improvement claimed.

**PERF-FINAL.2 — direct native EPG and Live overlay reads:** use the same per-backend worker for legacy EPG query/serialization (preserve first-backend binding and HTTP status) and overlay `/info.json` acquisition; revalidate current overlay context and project domain data only on Core. Keep reads independent of ordered refreshes and existing authorization. Native route/owner/failure regression added; CI and runtime timing pending. Verified cumulative pre-refresh checkpoint `5ddf020bd4da` passed all four workflows and seven explicit native markers (see acceptance).

**PERF-FINAL.2 — explicit EPG refresh:** acquire native data for the existing protected EPG and SearchTimer preview POST routes on the existing per-backend worker, publish and account for the actual result on the serial owner. Preserve explicit refresh order, fallback and query/backend semantics, use the existing listener receive budget for pending sockets, cancel without publication. Native controller, listener and actual security outcome tests added. Hosted CI and real latency pending.

**PERF-FINAL.2 — EPG acquisition boundary:** split the existing refresh into owned native acquisition and original cache persistence/publication. Background warmup releases its shared execution lease around only provider acquisition, reacquires before cache/Genre work, and checks shutdown before publication. Native no-side-effect regression added; explicit HTTP deferral, hosted CI and runtime timing pending.

**PERF-FINAL.2 — preview cache retirement:** release replaced immutable EPG payloads and retired map nodes outside the existing cache mutex on warming, unavailable and clear paths; preserve atomic status and reader lifetimes. Avoid replay-history scan on each HbbTV frame hint. Native retirement regression added; CI and runtime contention measurements pending.

**PERF-FINAL.2 — scoped Live/HbbTV snapshot reads:** avoid full channel-list copies during HbbTV discovery and full backend EPG copies during Live overlay; retain channel membership/generation fences, provider-first ordering, missing-state semantics and existing polling. Native scoped projection regression added. Correct CI #13737 legacy default dispatch compatibility without changing existing architecture checks. Actual latency and hosted validation pending.

**PERF-FINAL.2 — live Timer provider reads:** use the existing per-backend acquisition worker for already-admitted live Timer list and conflict responses; retain serial authorization, current successful payloads and no-service fallbacks, fairness with polling/readback and synchronous fallback on saturation. Listener receives completion via its existing wakeup and ordinary response writer. No new worker, cache, polling or authorization rule. Native worker, controller and held-response regressions added; CI and runtime latency pending. The controller test link failure in CI #13733 is corrected by including VdrChangeState.cpp. See [acceptance](../development/browser-performance-hardening-acceptance.md).

**PERF-FINAL.2 — snapshot collection projection:** existing all-backends overview now projects counts through its snapshot access owner rather than copying all backend domains. Preserve original ordering/JSON and omission of disk free, legacy full-snapshot API and compatibility access implementations. Controller regression checks exact bytes and zero full-collection reads. Prior candidate `df9c376b53820` passed all four workflows, but the native logs do not contain the new markers because the existing controller target was absent from the fast aggregate. Restore the focused existing target; individual native execution and real latency remain pending. See [acceptance](../development/browser-performance-hardening-acceptance.md).

**PERF-FINAL.2 — snapshot health/summary projection:** avoid copying all four domain vectors for counts in the existing scoped/unscoped health and summary handlers. One existing serial snapshot lookup returns counts/status, preserving response bytes and backend/missing/disk semantics. Controller regression added. Previous cumulative EPG candidate 3c931e72ad56 passed all four workflows including three new native markers. New CI/runtime latency pending.

**PERF-FINAL.2 — authoritative EPG membership work:** use one ordered channel count map including explicit empty channels, hash membership for incoming event keys, and reuse each cache ID for event/evidence persistence. Preserve retirement SQL order and truncation semantics. Add mixed coverage and owned-preview-to-Artwork integration regressions; CI and runtime latency pending.

**PERF-FINAL.2 — transfer the owned EPG preview generation:** avoid copying all provider events/descriptions into the existing immutable SearchTimer cache on authoritative warmup and manual preview refresh. Retain the exact shared generation for Artwork enqueue; release replaced generation outside the existing cache mutex. Borrowed input still copies. Cumulative previous candidate a31578bc7ccc passed all four workflows including seven native performance markers. New ownership regression and hosted validation pending.

**PERF-FINAL.2 — unchanged EPG person projection:** compare the exact existing persisted person/search fields within the original replacement transaction; unchanged lists avoid all row writes, changed lists and empty sets retain the original behavior. Preserve the existing event guard inside that transaction. Native row-change, ordinal and folded-name regression added. CI and runtime latency pending.

**PERF-FINAL.2 — EPG artwork schema fast path:** reuse successful schema initialization within the existing artwork repository lifetime instead of reexecuting eight DDL statements on every ordinary read. Explicit schema preparation and retry after failed/rolled-back initialization remain. Native statement-trace fixture added; hosted CI and runtime latency pending.

**PERF-FINAL.2 — unchanged persistent channel snapshot:** compare all existing channel fields inside the authoritative file-lease transaction before replacement; identical snapshots avoid all row writes, changed sets retain the existing replacement and duplicate rollback semantics. Native fixture proves unchanged reorder, changed fields, empty set and backend isolation. No new cache, schema or polling. CI and real timing remain separate.

**PERF-FINAL.2 — EPG write phase diagnostics:** attribute successful EPG upsert and authoritative-window file-lease acquisition and transaction duration to fixed opt-in Core trace labels. Existing slow logs, transaction behavior and default output unchanged; trace-on/off modes extend the existing native test target without another build. Actual lock/latency measurements still require runtime traces. See [acceptance](../development/browser-performance-hardening-acceptance.md).

**PERF-FINAL.2 — EPG event writer and overlay reader:** keep the existing schema startup and repository ownership, use a separate same-file SQLite handle for event refresh transactions, retain fallback and cancellation, and route Live-TV overlay EPG through the existing backend-scoped read service. No new database, worker, polling or access rule. Previous authoritative cleanup candidate 3f07c13b7c66 passed all four triggered workflows. Local isolated WAL transaction model passed; actual native regression/CI and real latency for the new candidate remain open. See [acceptance](../development/browser-performance-hardening-acceptance.md).

**PERF-FINAL.2 — authoritative EPG cleanup:** prepare existing per-key dependent deletes and metadata retirement SQL once per transaction, rather than per removed event; preserve atomic rollback, backend scope, evidence cleanup and statement order. Native 128-key fixture counts artwork DELETE preparations and exercises late failure rollback. Maintainer reports very fast real UI after four refreshes on f4774b175d68; no measured latency/full acceptance claim. Installer contracts 27/27 passed at d439c495280c. New native CI pending.

**PERF-FINAL.1/2 — EPG channel ownership:** remove background borrowing of the mutable channel vector, use a narrow owned channel copy synchronized with Core map/channel writes and a separate connection for existing channel persistence. Existing file-scoped transaction lease protects channel replacement; no additional cache/worker or polling cadence. Concurrent copy/reset fixture and source recovery contract added. Prior native Timer readback candidate f4774b175d68 passed all four triggered workflows. New change CI and actual yaVDR latency acceptance pending; other EPG/SQLite ownership and remaining API provider waits stay open.

**PERF-FINAL.1 — native mutation verification:** move CREATE/DELETE/MODIFY provider I/O into the existing per-backend readback slot; owner completion re-enters the exact durable operation revision in executed-unverified/outcome-unknown only. Retain strict native evidence, Agent generation, not-before, age, original verifiers and CAS. One-pass candidate lane/operation rotation avoids persistent queue growth and starvation; CREATE shares its batch inventory. Startup unchanged. Native CI, full authenticated/real VDR acceptance and remaining API-handler I/O are open.

**PERF-FINAL.1 — explicit Timer snapshot refresh:** offload strict post-mutation inventory/mapped Timer acquisition to the existing backend readback slot; monotonic affected-backend refresh tickets and cache/Agent revision checks prevent acknowledgement or overwrite by stale results. Pending explicit refresh takes precedence over passive renewal; Core alone updates cache and SSE. Startup compatibility retained. CI pending; mutation verification remains open.

**PERF-FINAL.1 — passive native Timer freshness:** move live passive inventory acquisition onto the existing per-backend worker's single bounded readback slot; serial owner retains selection, Agent generation/lease, 30-second freshness, binding revision/CAS and pending-operation fence. Existing paired inventory reuse remains scoped to one batch. Regression covers held readback, unrelated backend progress and stale/duplicate completion. Native CI pending; mutation verification and explicit Timer snapshot refresh remain open.

**PERF-FINAL.1 — restart counter recovery:** native boot ID or Agent generation changes invalidate repeated counters through the existing domain refresh policy; retain generation-refresh intent until a completion is accepted. Cache reset recovers via existing startup builder. Native regression fixtures added; CI and real provider restart acceptance pending.

**PERF-FINAL.1 — held-provider listener transport fixture:** real listener, owner wake/drain, snapshot/change-feed and device SSE are exercised while a separate provider is deterministically blocked. Ordinary HTTP, admitted heartbeat/command-poll fixture routes and Browser/Agent SSE remain available before the gate is released. Native CI pending; actual authenticated Agent and whole-runtime/real VDR acceptance remain separate.

**PERF-FINAL.1 — provider generation non-waiting lookup (Fix 6):** reuse the SQLite maintenance lease for periodic Agent generation queries; distinguish temporary unavailability from a confirmed absent Agent. Defer scheduling and retain existing bounded completions until authoritative validation, including stale-generation rejection; no new cache or mutation authority. Regression fixtures added. Candidate compile/CI and actual yaVDR latency NOT_VERIFIED; separate Timer/Agent-handler/change-feed stalls remain open.

**PERF-FINAL.1 — ordinary provider worker integration:** existing BackendPollingCoordinator schedules at most one acquisition per configured backend in listener runtime, then wakes the existing Core completion drain independently of the maintenance cadence. Owner checks Agent generation/identity and cache revision before existing snapshot/recording/SSE publication. Startup and native timer reconciliation remain synchronous. Held-provider fixture covers independent backend progress, coalescing, owner-only publication and generation rejection; native CI/production HTTP-heartbeat-SSE acceptance pending. Other synchronous native/provider paths remain open.

**PERF-FINAL.1 — owner-side revision fencing:** capture the poll baseline, ticket and backend/domain revision on the serial owner; reject stale, duplicate and reset-invalidated observations without advancing counters or publishing stale hints. Existing cache generation and owner remain unchanged. Deterministic polling fixture covers independent backend/domain updates and mutation/reset conflicts. Production worker wiring and Agent generation fencing remain open; CI/native validation pending.

**PERF-FINAL.1 — polling acquisition/publication separation:** collect complete planned provider reads in the existing PollingService before updating the shared snapshot; preserve serial owner, baseline and event semantics. Regression injects a late channel-read failure after a successful Recording read, requires no partial publication and verifies subsequent recovery. Still synchronous; stale completion fencing and worker integration are not yet implemented. Compilation/CI and real acceptance remain pending.

**Remaining:** verify authenticated command-wake transport in real integration (including CLI/external-process writer latency); native regression confirmed on `d39e37af5780` in [VDR-Suite CI #13620, fast-regression-test](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46690277696/job/142795649249). Continue to audit other frontend views (Home/Genres/EPG/Timer/Live-TV) and synchronous Core handlers using measured traces, quantify native VDR/MainThreadHook/SNAP delay, then run actual hardware/browser end-to-end before/after acceptance. No full PERF-E2E closure claimed. Preserve scheduled tasks and the existing authorization and change-feed ownership. No additional polling, no shortened global timers, no speculative parallel handler, no production installation as part of this source work. API-v1 work remains separate.

---

## Completed maintenance/refactoring workstream: BAS — Backend-Agent Simplification

**Aktueller Abschluss (29.11.2026, nachträglicher Evidenzabgleich):** BAS.1–BAS.10 sind seit dem 23.11.2026 über [PR #564](https://github.com/hotzenplotz5/vdr-suite/pull/564) in `main` integriert (`79e9f5503a82c6ff7b7d359de941cee0e5809580`). [Final-head CI 45129579206](https://github.com/hotzenplotz5/vdr-suite/actions/runs/45129579206), [Merge-CI 45131510847](https://github.com/hotzenplotz5/vdr-suite/actions/runs/45131510847) und [Addon-CI 45131510678](https://github.com/hotzenplotz5/vdr-suite/actions/runs/45131510678): **PASS**. Reale Agent-/Health-/Channel-/Media-Import-Abnahme am 23.11. für `da29777ab` belegt; OSD-Live-Frame-Readback und nicht ausgeführte Hardwaremutationen bleiben separat offen. [Experimental SuiteBridge package 45131510661](https://github.com/hotzenplotz5/vdr-suite/actions/runs/45131510661): Noble-Installationsjob FAIL; keine vollständige Paketfreigabe abgeleitet. Die folgenden datierten Einträge sind historische Zwischenstände, keine laufenden BAS-Aufträge. Media-Tools-Restarbeiten und API v1 bleiben eigenständig; Phase 70 wird nicht gestartet. [Abschlussnachweis](../development/bas-backend-agent-simplification.md).

**Maintainer decision 2026-10-28:** Finish the currently active Media Tools/Media Import add-on work first. **The next cross-cutting refactoring phase is BAS — Backend-Agent Simplification**, not a new security framework. Its detailed scoped slices **BAS.1–BAS.5** and acceptance criteria are recorded in [Media Tools Roadmap](../../addons/media-tools/ROADMAP.md#bas--backend-agent-simplification).

**Binding direction:** Favor usable read paths and KISS: a single source observation for a selected preview, no redundant complete scans, concrete failure diagnostics rather than opaque `source_invalid`, actual CLI↔Web end-to-end tests, and reuse of existing build/install/rollback tooling. Introduce no new security, activation, authorization or installation restrictions without the maintainer's explicit consent; retain the existing protections required for authenticated access and actual mutations. The corresponding repository rule is **Usability First – No Unapproved Restrictions** in [AGENTS.md](../../AGENTS.md).

**Media-Tools-Portabilität vor BAS:** MT.I3 und MT.ENC3 enthalten jetzt den verbindlichen gemeinsamen Ausführungsvertrag für yaVDR/Ubuntu sowie spätere MLD-/openSUSE-Adapter (Werkzeugpfade, VDR-Wurzel, Backend-Konfiguration, typisierte Encoderwerte und getrennte reale Abnahme). Kein zweiter Importer und keine pauschale Distributionsfreigabe. Reihenfolge und Abnahmekriterien stehen in der [Media-Tools-Roadmap](../../addons/media-tools/ROADMAP.md#mti3--mtenc3--distributionsneutraler-ausführungsvertrag-09112026).

**Status update 2026-11-22 (explicit maintainer reprioritization):** BAS = **ACTIVE** on the separately authorized `work/bas-simplification` branch, based on `main@c8c971b7cfa01032acc4511be0cc370bfb9f9650`. BAS.1 source call-chain documented; BAS.2/3 source patches and targeted regression fixtures committed; BAS.4 retains independent Agent/operation safety; BAS.5 CI and real yaVDR acceptance remain OPEN. This supersedes only the previous sequencing constraint: deferred or unfinished Media Tools milestones stay OPEN. Parallel API v1 stays isolated on `work/api-v1-finalisierung-f2-f8`. No automatic merge to main and no Phase 70 kickoff. [BAS implementation evidence](../development/bas-backend-agent-simplification.md).

**BAS-Ausweitung 22.11.2026:** BAS umfasst ausdrücklich **den gesamten Backend-Agenten**, nicht nur den Media-Tools-Importer. BAS.6 hat die zwei redundanten Live-Agent-Context-Konstruktionen für Media Import und HEVC/Shrink in `apps/agent/main.cpp` zusammengefasst (SOURCE, Build-/CI-Abnahme noch offen). Die nächsten begrenzten Schritte BAS.7–BAS.9 prüfen Health-/Channel-/OSD-Observations, native Timer-/Marks-/Cut-Commands und Credential-/Heartbeat-/Recovery-Lifecycle. BAS.10 ist die getrennte Gesamtintegration inklusive echtem yaVDR. Zusätzlich wurde ein aus realen Importen belegter `v1`-ohne-TMDb-Snapshot-Fall durch Erhalt bestätigter automatischer Metadaten bei gleicher Source-ID adressiert; der Fall ist nicht ohne Browser-Endabnahme als vollständig behoben deklariert. [Technische Matrix](../development/bas-backend-agent-simplification.md).

**BAS.7 – Health/Kanal/OSD-Analyse und begrenztes Quell-Refactoring (23.11.2026):** Die drei bestehenden Beobachtungs- und Retry-Eigentümer bleiben getrennt. Nur die fünf identischen Snapshot-Generation-Fortschaltungen in `core/agent/src/BackendAgentClient.cpp` wurden in einen internen Hilfsbaustein vereint; vorhandene Protokolle, Journale, Berechtigungen, OSD-Transientzustände und Sequenz-Resync bleiben unverändert. Ein neuer C++-Test prüft den bisherigen Überlauf-Ablehnungscode für beide Domänen. **SOURCE implementiert; exakte HEAD-CI, echte OSD-/VDR-Abnahme offen.** Weiter: BAS.8 native Timer/Recording-Kommandos, BAS.9 Agent-Lifecycle, BAS.10 Gesamtintegration. Keine automatische Installation oder Merge-Freigabe. [BAS.7-Nachweis](../development/bas-backend-agent-simplification.md#bas7--independent-health--channel--osd-observation-audit-and-refactor-23112026).

**BAS.8 und BAS.9 – gesamte Agent-Commandseite (23.11.2026; SOURCE):** Ein gemeinsamer rein typisierter Agent-Identitätsaufbau ersetzt die fünf redundanten Adapterfelder für native Timer Create/Delete/Modify sowie Recording Marks/Cut. Die eigenständigen Result-/Readback-/Quarantäne-/Grant-Pfade bleiben unangetastet. Heartbeat und schneller Command-Poll nutzen nun dieselbe frisch gebaute Command-Konfiguration/Agent-Identität statt zweier gleicher Mappingblöcke; kein neuer Cache, keine neue Bedingung oder Command-Queue. Neue Tests prüfen Überlaufverweigerung in Health/Kanälen (BAS.7) sowie Agent-/Generation-/Credential-Parität vor und nach Heartbeat (BAS.9). **BAS.10 Gesamtabnahme ist offen**; CI und echte VDR-Tests sind getrennt zu bewerten. [BAS-Quellnachweis](../development/bas-backend-agent-simplification.md).

**BAS.10 – reale yaVDR-Abnahme (23.11.2026):** Die lokale Media-Import-Webkomposition und isolierte Agent-Integration sind `PASS`. Der Agent-Kandidat `da29777ab` ist gebaut, binär identisch installiert und seit 07:51:28 synchronisiert; nur die Agent-Unit wurde neu gestartet. Lease und Backend-Health wurden aus dem laufenden DB-Zustand als `PASS` verifiziert; Channel-Observation liefert `343` gespeicherte Fakten und gültige Generation (`PASS`); native `info` für Rom S01E02 enthält Titel, Episode und Beschreibung. OSD ist aktiviert, aber der lebende OSD-Frame-Readback fehlt noch; keine automatische Timer-/Schnittmutation und kein CI-Gesamtgrün wegen bestehendem MU.9E-Fehler. **BAS.10 Runtime-/Datenabnahme weitgehend PASS, OSD-Abnahme separat OPEN; PR #564 bleibt Draft ohne Merge.** [Exakte Evidenz und Restpunkte](../development/bas-backend-agent-simplification.md#bas10--cross-domain-integration-acceptance-ledger-23112026).

---

---

## Post-69 Public API v1 Recording and router modularization order (decision 2026-10-21)

**Binding sequence:** `R1 → R2 → R3 → behavior-preserving Public API router modularization checkpoint → E1 → E2 → M1 → M2 → S1 → P1`. This is the post-69 Public-v1 workstream ordering; it **does not renumber or start Phase 70**.

- **R1:** Existing Suite-owned `rec_` identity via current Recording resolver, safe validation/dry-run, no live writes.
- **R2:** Public-v1 RENAME/DELETE with backend-authoritative revision checks, validated write, verified readback, identity lifecycle, public errors and existing security.
- **R3:** Public-v1 MOVE with logical folder identity, verified change, persistent public Recording-ID rebind and no blind retry.
- **Checkpoint after R3, before E1:** Apply [ADR-0068](../adr/ADR-0068-public-api-router-modularization-checkpoint.md) to separate the existing `ApiRouter`/`PublicApiRuntime` domains without changing functionality. **No new API methods/routes, JSON schemas, permissions, identities or domain logic; no large router refactor during R1–R3.**
- **Then:** E1 full available EPG-cache horizon via bounded deterministic continuation; E2 EPG/TimerIntent; M1 read-only metadata; M2 artwork; S1 SearchTimer mutations; P1 Resume/device playback integration.

The post-R3 checkpoint is **closed**: [PR #517](https://github.com/hotzenplotz5/vdr-suite/pull/517) merged as [`6c05493ad`](https://github.com/hotzenplotz5/vdr-suite/commit/6c05493ad53c82e19fef4a2bc70e09bc1603e0c8), with all four required CI tracks successful on the final PR head and merge head. This establishes source-refactor acceptance only; it does not imply installation or hardware acceptance. **Historical note:** E1 was the next slice at this checkpoint; it is no longer the current next action. E1–P1 source work has subsequently been merged. Phase 70 remains not started. Progress belongs in [CURRENT](../CURRENT.md) and the [ADR-0068 implementation record](../development/adr-0068-single-branch-read-dispatch-progress.md); details remain in the [Public-v1 coverage roadmap](public-v1-coverage-roadmap.md) and [Recording source audit](../development/public-v1-source-audit-20261021.md).

---

**Public API v1 current integration checkpoint (2026-10-23):** R1/R2/R3, ADR-0068 (#517), E1 (#519), E2, M1, M2, S1 and P1 ([#524](https://github.com/hotzenplotz5/vdr-suite/pull/524), merge `052350714f5b5904a969158925cb05d8f39aed78`) have passed through their source sequence. The single [Unified Acceptance Runner](https://github.com/hotzenplotz5/vdr-suite/pull/526) is merged at `096a04ad0e6a4eb2555292929d1373df549780bc`. **Next: Public API v1 Integrationsabschluss**, not another invented slice: inspect productive wiring, source/contract parity and fail-closed releases, then prepare a single identified candidate for the [central real-VDR matrix](../development/public-v1-final-hardware-acceptance.md). Source merge and historical CI are not combined real-yaVDR/Browser↔Device/VIDAA acceptance. The SearchTimer CREATE RESTfulAPI/non-atomic-native-CAS limitation requires an explicit release-scope decision. The four historical `outcome_unknown` operations remain read-only evidence and must not be re-run. PR #525 MLD stays draft and independent. **Phase 70: NOT STARTED.**

## Current phase position

```text
Latest completed numbered runtime phase:
Phase 69 - Public API and Client Compatibility Hardening

Current active numbered runtime phase:
none - Phase 70 - Recommendation and Content Knowledge Graph not started

Next strict numbered runtime phase:
Phase 70 - Recommendation and Content Knowledge Graph

Current active cross-cutting productization workstream:
Multiuser / Account and Backend Access Administration

Current Multiuser architecture slice:
MU.5 - Administration architecture contract - ADR-0067 [COMPLETED]

Multiuser source integration checkpoint:
MU.10C1-E3 merged after MU.10B; live yaVDR/VIDAA acceptance for these successors is not established here (see docs/CURRENT.md)

Latest independently evidenced real yaVDR Multiuser acceptance:
MU.10B - Administrator Pairing Approval [ACCEPTED; see docs/CURRENT.md]

Completed MU.7 sub-slice:
Grant-set read + desired-state grant mutation [COMPLETED - REAL YAVDR PASS / PR #413 MERGED]

Next product/acceptance gate:
Read docs/CURRENT.md and the Multiuser workstream; source merges do not certify live Device acceptance
```

Phases 65 through 69 are completed. Durable Phase-69 evidence lives in [Phase 69 Closeout](../development/phase-69-closeout.md). Phase 70 is the next strict numbered phase but is not started and has no runtime authorization until its required ADR is accepted.

Historical Account-lifecycle contract pointers (retained also for existing architecture marker guards, **not** as a live status register): [MU.6B Public Account item / revision](../development/post-phase69-mu6b-public-account-item.md), [MU.6C Public Account lifecycle mutation](../development/post-phase69-mu6c-public-account-lifecycle-mutation.md), and [MU.6D Account CREATE / idempotency](../development/post-phase69-mu6d-account-create-idempotency.md). These completed boundaries keep their original acceptance evidence; [CURRENT](../CURRENT.md) remains the operational authority.

The cross-cutting Multiuser workstream reuses the accepted [ADR-0067](../adr/ADR-0067-human-account-backend-access-administration.md) security authority. MU.6A-D, MU.7 and MU.9A-F are completed for their accepted scopes; MU.8 implementation is complete through MU.8C, but MU.8A retains separate real-runtime acceptance debt. MU.10C1-E3 are source-merged, while their real yaVDR/VIDAA acceptance is a distinct question. Use the [Multiuser Workstream](../development/post-phase69-multiuser-workstream.md) for durable dependencies and [CURRENT](../CURRENT.md) for present acceptance boundaries.

Historical numbered order: Phase 67 Broadcast Companion -> Phase 68 Legacy OSD -> Phase 69 Public API hardening -> Phase 70 Recommendation / Knowledge Graph. The first three are completed; Phase 70 is still not started. Post-69 R2 Device playback is separately gated and does not retroactively reopen Phase 69.F.

## Phase 61 - Suite Metadata and Genre Platform

Status: **Completed.**

Established persistent backend-scoped Recording/EPG metadata, people relations, canonical Genre assignments, indexed query-only browse paths and frontend integration.

## Phase 62 — Identity, RBAC and Accountability Foundation

Status: **Completed.**

Established persistent identities, exact backend-scoped authorization, browser-session/CSRF protection and append-only accountability for protected mutations.

Important post-Phase-62 boundary:

- Legacy Basic retirement is completed; the transitional runtime compatibility authority is removed. Historical Phase-62 closeout text remains historical evidence only.
- Generic account/role/backend administration product surfaces were not required for Phase 62 closeout and remain a cross-cutting product milestone.

## Phase 63 — Backend Agent and Secure Multi-Site Runtime

Status: **Completed.**

Established secure Agent enrollment and identity, backend/Agent generation and lease fencing, observation ingestion, durable command/result handling, fenced native execution, explicit local-provider ownership/selection and the generic protected-write safety contract.

Historical exact foundation marker retained for traceability: `Phase 63 - Backend Agent and Secure Multi-Site Runtime`.

## Phase 64 — Timer Intent and Multi-Backend Orchestration

Status: **Completed.**

Binding architecture: [ADR-0044: Timer Intent, Assignment and Native Timer Model](../adr/ADR-0044-timer-intent-assignment-native-timer-model.md).

Phase 64 established the durable separation:

```text
TimerIntent
  -> TimerAssignment
  -> NativeTimerBinding
```

and completed deterministic scheduling, managed native Timer fulfillment, authoritative readback, reconciliation and controlled reassignment/failover.

### Completed capability boundary

The accepted engine provides:

- durable backend-neutral TimerIntent identity and optimistic concurrency;
- TimerAssignment persistence, primary/replica roles and deterministic eligible-backend selection;
- NativeTimerBinding persistence and canonical observed-state evidence;
- managed native Timer create/update/toggle/delete execution through Control Plane -> Agent -> SuiteBridge;
- durable mutation-operation state, dispatch fencing and no-blind-retry semantics;
- authoritative PRESENT and complete-inventory ABSENCE verification;
- fail-closed handling of stale generations, providers, revisions, assignments, bindings, fingerprints and operation evidence;
- controlled replacement only before native dispatch or after exact verified absence;
- atomic old-owner supersession, replacement creation and durable reassignment evidence;
- exact replay without duplicate exclusive owners;
- real yaVDR acceptance on the exact final candidate.

### Phase-64 completion gate — satisfied

The engine gate required coherent proof of ADR-0044 lifecycle semantics, safe managed native mutation, durable unknown-outcome handling, authoritative readback, reconciliation, controlled reassignment and real-system acceptance. That gate is closed.

### Historical Slice 1-3 traceability anchors

The following strings describe historical Phase-64 intermediate boundaries only. They remain because early guards protect the original slice contracts; they are not current implementation authority:

- `Phase 64 Slice 1 — TimerIntent Domain Contract`
- `Phase 64 Slice 2 — TimerIntent Persistence and Repository Semantics`
- `Phase 64 Slice 3 — TimerAssignment Domain Contract`
- `Status: **Active; Slice 3 is the TimerAssignment domain contract.**`
- `No TimerAssignment persistence; no NativeTimerBinding; no scheduler or failover execution`
- `Account/backend access management is a hard prerequisite before broad Timer UI wiring`

Later accepted Phase-64 work superseded those implementation limitations without rewriting historical slice documents.

---

# Forward numbered runtime roadmap

## Phase 65 — Streaming Gateway and Media Sessions

Status: **Completed.**

### Binding architecture

Primary ADRs:

- [ADR-0046: Streaming Gateway and Media Session Boundary](../adr/ADR-0046-streaming-gateway-media-session-boundary.md)
- [ADR-0053: Client Playback Engine and Media Adaptation Strategy](../adr/ADR-0053-client-playback-engine-media-adaptation-strategy.md)
- [ADR-0055: Media Transcode Backend Selection and Hardware Acceleration](../adr/ADR-0055-media-transcode-backend-selection-hardware-acceleration.md)
- [ADR-0056: Playback Presentation, Timeline, Continuity and Failure Semantics](../adr/ADR-0056-playback-presentation-timeline-continuity-failure-semantics.md)

Required foundations:

- ADR-0014 Recording identity;
- ADR-0017 Live transport boundary;
- ADR-0039 Control Plane / Backend Agent boundary;
- ADR-0040 backend lifecycle/generation/lease;
- ADR-0041 authentication and Agent trust;
- ADR-0042 safe mutation/revision/idempotency where media lifecycle changes state;
- ADR-0049 accountability/security events where security-sensitive lifecycle evidence is required.

### Phase goal

Create one authenticated VDR-Suite Media Plane that can deliver Recording and Live-TV media to first-party clients without exposing private backend/provider topology.

The target flow is:

```text
Recording or Live Channel
  -> authenticated/authorized MediaSession request
  -> capability and policy evaluation
  -> MediaRoute + routeEpoch
  -> explicitly owned StreamProvider
  -> ProviderStreamLease
  -> least-transformation media adaptation / internal MediaPresentationProfile
  -> Streaming Gateway
  -> short-lived MediaAccessGrant
  -> normalized MediaPlaybackContract
  -> persistent client playback owner
  -> replaceable transport adapter
  -> platform playback engine
```

The server owns authorization, resource identity, route/provider selection, internal delivery/adaptation selection and cleanup policy. The normalized playback contract owns first-party client semantic truth for timeline/capability/continuity/failure without exposing provider or encoder implementation details.

The client owns platform-appropriate decode/render execution. VDR-Suite does not build one universal decoder/rendering engine.

### Hard invariants

- Clients never receive or construct permanent Streamdev, SuiteBridge, filesystem or site-local provider URLs.
- Provider availability does not grant provider authority.
- An active route never silently switches provider.
- `mediaSessionId` is an identifier, not a bearer credential.
- Backend generation, Agent identity, provider identity/generation and route epoch are explicit fences.
- MediaSession identity, route epoch and playback presentation generation are distinct concepts and are not interchangeable.
- Slow or disconnected clients must not block VDR callbacks or retain unbounded receiver/resources.
- VDR locks/pointers never cross media-network or adaptation work.
- Transformation preference is strictly:

```text
pass-through
  -> remux / repackage only when needed
  -> transcode only when materially required
```

- Operation-specific correctness may require stronger transformation only when demonstrated and implemented fail-closed under the existing policy. Exact non-zero HLS video Recording resume is the accepted current example; ordinary start-at-zero remains copy/remux when valid.
- HLS, fragmented MP4 or any other protocol is a negotiated delivery profile, not a universal architecture requirement.
- Timeshift is not silently implied by ordinary Live TV.
- Growing Recordings report truthful readable extent and seek capability; unsupported seek is reported as unsupported rather than fabricated.
- User-owned seek preview, transport-local presentation time and canonical absolute Recording position remain separate state domains.
- Media failures remain classified; no hidden provider/profile switch or unsafe retry is allowed.

### Coherent implementation verticals

#### 65.A — Recording playback vertical — CLOSED

Accepted first product proof:

```text
Recordings 2 detail
  -> authorized MediaSession
  -> explicit MediaRoute / ProviderStreamLease
  -> Gateway
  -> selected least-transformation profile
  -> browser playback adapter
  -> real picture + sound
  -> stop
  -> deterministic cleanup
```

Accepted proof includes provider privacy, least-transformation selection, real picture/sound, deterministic stop/disconnect/revocation cleanup and real yaVDR acceptance. Durable evidence lives in [Phase 65 Recording Playback Closeout](../development/phase-65-recording-playback-closeout-readiness.md).

#### 65.B — Live-TV playback vertical — CLOSED

Accepted product flow:

```text
channel / EPG selection
  -> authorized MediaSession
  -> live provider lease
  -> Gateway
  -> first-party browser playback
  -> picture + sound
  -> channel change
  -> old route / receiver / lease released
```

The accepted hot path uses one continuous FFmpeg consumer on the conditioned SuiteBridge replay, with explicit channel replacement, bounded receiver ownership and real repeated-zap/stability acceptance. Durable evidence lives in [Phase 65 Live-TV Playback Closeout](../development/phase-65-live-tv-closeout.md).

#### 65.C — Recording delivery performance and media output/transcode settings — CLOSED

Phase 65.C was delivered in two successive coherent blocks under the same bounded authorization.

**Recording startup / progressive delivery — PR #206**

- narrow descriptor reuse only while exact completed-source fingerprints remain valid;
- `progressive-direct` for completed native MPEG-TS sources when typed client capabilities include compatible container/codecs and truthful byte ranges;
- `progressive-fmp4` as the low-latency completed-Recording browser path when fMP4 adaptation is needed;
- HLS retained as compatibility fallback rather than a mandatory startup pipeline;
- no `-re` pacing on the completed-Recording continuous fMP4 path;
- no fake `Accept-Ranges`, `Content-Range`, immutable `Content-Length` or browser time-seek semantics on continuous fMP4;
- growing/changed sources fail closed out of completed-only immutable fast paths;
- MediaSession/Gateway authorization, provider privacy and deterministic cleanup remain unchanged.

Durable startup scope is recorded in [Phase 65.C Recording Startup / Progressive Direct](../development/phase-65-recording-startup-progressive-direct.md).

**Media-transcode backend policy and output settings — PR #208**

- backend-scoped output modes `auto`, `software` and `vaapi`;
- authenticated Web/REST settings with backend scope, CSRF, permissions and accountability;
- session-stable policy resolution for new MediaSessions;
- calibrated Auto selection with a minimum 1.25x real-time threshold;
- measured quality-first x264 preset selection;
- hard execution-host VAAPI capability and exact-transform checks;
- forced VAAPI fail-closed behavior with no silent x264 fallback;
- QSV/NVENC modeled but unavailable/fail-closed and no VDPAU introduction;
- sanitized diagnostics rather than arbitrary FFmpeg arguments or browser-editable DRM paths;
- progressive-fMP4 slow-reader/backpressure hardening;
- deterministic terminal persistence for post-issuance Live policy rejection.

Real yaVDR acceptance covered Auto/forced Software/forced VAAPI Recording and Live paths, settings persistence/restart, active-session stability and fail-closed unsupported Live VAAPI transformation.

Durable output-policy scope is recorded in [Phase 65 Media Transcode Performance / Output Policy](../development/phase-65-media-transcode-performance-policy.md).

The old separate `65.D - Compatibility escalation` planning block is superseded because its demonstrated remux/transcode/hardware-policy work was completed inside 65.C rather than started as a distinct 65.D vertical.

#### Retained seek/growing-recording truthfulness boundary

The earlier `65.C - Recording seek and growing-recording semantics` heading is obsolete, but its safety intent remains mandatory across Phase 65:

- advertise range/seek only when truly supported by the selected source/profile;
- model completed versus growing source state explicitly wherever it changes capability;
- expose current readable extent truthfully when implemented;
- never treat a still-growing source as immutable merely to enable a fast path;
- normalize public media/track identity independently of provider-native paths/PIDs where required.

Phase 65.D.2 and accepted follow-ups provide arbitrary time-seek and stop/resume semantics for supported completed-Recording progressive-fMP4 and HLS restart-seek paths. Compatibility timeline interactions commit canonical absolute Recording positions rather than transport-local guesses. Exact non-zero HLS video resume provides a synchronized random-access start through the implemented adaptation path or fails closed. User-visible growing-Recording seek and broader VDR-index mapping beyond what those accepted paths require remain deferred until a demonstrated product gap justifies a coherent implementation block. Truthful non-support satisfies the safety contract; fabricated support does not.

#### 65.D — Client playback abstraction — CLOSED

Provide a small semantic first-party abstraction around platform playback engines:

```text
open session
play / pause / stop
seek where supported
select audio/subtitle track
read canonical position/state
observe continuity/discontinuity
report classified failure
close
```

Browser is the initial product-validation client. Android/Android TV, Kodi, desktop and television adapters reuse Suite MediaSession semantics but keep their mature platform-native player engines.

The abstraction must consume typed Suite media capabilities and normalized MediaSession playback semantics. It must not introduce browser-brand/user-agent routing, bypass ADR-0055 output policy, expose provider-native URLs or vendor one universal Suite decoder core.

**65.D.1 — Persistent Browser Playback Shell — CLOSED**

- one persistent browser playback owner across first-party internal navigation;
- the same HTML media element moves between the active presentation owner and the persistent shell;
- native browser/Android Picture-in-Picture remains tied to the same element/session;
- no second MediaSession or universal player core is introduced.

Durable evidence: [Phase 65.D.1 Persistent Browser Playback Shell Closeout](../development/phase-65d1-persistent-browser-playback-shell-closeout.md).

**65.D.2 — Recording Playback Controls and Seek — CLOSED**

- Play/Pause/Stop and truthful completed-Recording position/duration;
- relative, timeline and direct absolute seek;
- progressive-fMP4 MediaSession worker repositioning without fake HTTP byte ranges;
- HLS/transcoding restart-seek through a fresh authorized MediaSession with `startPositionSeconds`;
- stop/resume versus start-from-beginning choice;
- Android-friendly direct-time entry;
- real yaVDR/browser acceptance for the supported progressive-fMP4 and HLS fallback paths.

Durable evidence: [Phase 65.D.2 Recording Playback Controls and Seek Closeout](../development/phase-65d2-recording-playback-controls-seek-closeout.md).

**Normalized Recording audio/subtitle selection — CLOSED**

- normalized public audio/subtitle track identities without provider/PID leakage;
- explicit Recording audio-track selection integrated with the existing progressive/HLS owner lifecycle;
- browser-selectable Recording SRT sidecars delivered as WebVTT with normalized `subtitle-N` / `off` semantics;
- unsupported DVB bitmap/Teletext subtitle formats remain truthfully unavailable to the browser selector;
- real yaVDR/browser acceptance completed for the supported audio and SRT paths.

Operational exact PR/CI/acceptance evidence is maintained in [Current State](../CURRENT.md).

**Browser-local Volume/Mute — CLOSED**

- one Suite-owned 0–100 Volume/Mute control layer shared by Recording and Live playback owners;
- active `HTMLMediaElement.volume` / `.muted` remain the source of truth;
- state survives replaceable Recording transport ownership changes and persistent presentation reparenting without creating another media element;
- no Suite MediaSession mutation, server volume API, VDR system-volume command, browser-brand routing or provider/PID exposure;
- platform write limitations fail safely by reading back the actual media-element state;
- real browser/yaVDR acceptance passed for the bounded slice.

Durable evidence: [Phase 65.D Browser-local Volume/Mute Closeout](../development/phase-65d-browser-volume-mute-closeout.md).

**Continuous-fMP4 browser MSE forward-buffer/backpressure — CLOSED**

PR #219 closed the demonstrated progressive-fMP4 browser `SourceBuffer is full` defect. The continuous browser MSE pump now uses a bounded 12-second forward high-water mark, stops pulling while the buffer is full enough, resumes after playback/seeking creates room and releases the pending wait on transport destruction.

This remains one MediaSession, one Gateway stream and one HTML media owner. It is distinct from the earlier Phase-65.C HTTP slow-reader/backpressure boundary.

Durable exact candidate/CI/real-system evidence is maintained in [Current State](../CURRENT.md).

**Compatibility timeline ownership + exact HLS Recording resume — CLOSED**

PR #220/#221 established two separate accepted boundaries:

1. user-owned HLS fallback timeline drag preview is not overwritten by active playback `timeupdate` before commit/cancel;
2. exact non-zero HLS video Recording resume must provide synchronized random-access startup. Ordinary start-at-zero retains least-transformation copy/remux; exact non-zero HLS video resume promotes supported copied H.264/AAC A/V to the implemented transcode path under ADR-0055 policy or fails closed, with a lower worker-plan guard rejecting unsafe copied A/V.

The durable timeline model is:

```text
canonical absolute Recording position
  = presentation base position + transport-local position
```

UI preview position remains separately user-owned during an active seek interaction.

Durable exact candidate/CI/merge evidence is maintained in [Current State](../CURRENT.md).

**ADR-0056 Playback semantic consolidation — CLOSED**

ADR-0056 introduces no new player or MediaSession owner. It normalizes the semantic layer above internal `MediaPresentationProfile` execution detail:

```text
internal MediaPresentationProfile
  -> MediaSession / provider / route ownership
  -> normalized MediaPlaybackContract
  -> persistent client playback owner
  -> replaceable transport adapter
  -> platform playback engine
```

The bounded implementation sequence is:

```text
1. normalized MediaPlaybackContract
2. canonical playback-owner lifecycle snapshot/subscription
3. timeline + continuity/discontinuity semantics
4. classified playback failure semantics
5. read-only media diagnostics after semantic correctness
```

Mandatory Phase-65.D work was 1-4 and is completed. Read-only diagnostics are sequenced afterward and remain observational only. Shared fMP4/MSE helper extraction is separate technical debt and is not a Phase-65.D completion gate.

Binding implementation contract: [Phase 65.D Playback Semantics Consolidation](../development/phase-65d-playback-semantics-consolidation.md).

Binding production-owner/testing rules: [Frontend Playback Integration Contract](../development/frontend-playback-integration-contract.md).

### Phase-65 acceptance gate

Phase 65 closes only when all required supported paths prove:

1. real Recording picture + sound through Suite MediaSession/Gateway contracts;
2. real Live-TV picture + sound through the same public media architecture;
3. deterministic stop/disconnect/revocation cleanup;
4. no public provider URL/credential leakage;
5. explicit route/provider/generation fencing;
6. pass-through chosen when valid;
7. remux/transcode not selected unnecessarily, except operation-specific stronger adaptation proven necessary for correctness such as exact non-zero HLS resume;
8. truthful range/seek/growing-recording capability advertisement for implemented Recording playback, including accepted completed-Recording seek and explicit non-support where growing/other advanced seek is not implemented;
9. normalized `MediaPlaybackContract` semantics are implemented for supported first-party playback paths;
10. decoder-significant continuity/discontinuity is explicit and does not conflate MediaSession identity, route epoch or presentation generation;
11. browser/client classified failure behavior preserves detailed reasons and does not trigger silent provider/profile/session recovery;
12. real yaVDR acceptance of the first native live source and Recording source plus every later runtime-sensitive supported-path change required by the active semantic slice;
13. Golden User Journeys 1, 2 and the media portion of Journey 5 pass for the implemented scope;
14. complete repository CI, packaging/install regression and rollback documentation pass on the exact accepted candidate.

### Explicitly deferred / not required to close Phase 65

- broad polished Timer UI;
- Legacy OSD compatibility;
- Teletext/HbbTV application-domain runtime;
- public third-party `/api/v1` stabilization;
- universal transcoding support beyond demonstrated supported workloads/backends;
- user-visible growing-Recording seek when unsupported capability is reported truthfully;
- broader VDR-index time mapping beyond the accepted completed-Recording seek paths when not required by a supported profile;
- global timeshift architecture unless explicitly promoted by a later accepted contract;
- extraction/vendorization of Kodi VideoPlayer;
- one universal Suite-owned decoder/rendering core;
- shared fMP4/MSE helper deduplication;
- read-only media-pipeline diagnostics beyond what is required to prove semantic correctness.

Phase 65 is completed. Phase 65.A through 65.D are closed for their bounded accepted scopes. See [Phase 65 Closeout](../development/phase-65-closeout.md). Phase 66 is also completed; see [Phase 66 Closeout](../development/phase-66-closeout.md).

---

## Phase 66 — Media Home and Browse Experience

Status: **Completed.**

Binding architecture: [ADR-0058: Media Home, Responsive Browse and Preview Experience](../adr/ADR-0058-media-home-responsive-browse-preview.md).

Binding implementation contract: [Phase 66 Media Home and Browse Experience](../development/phase-66-media-home-browse-experience.md).

Durable completion evidence: [Phase 66 Closeout](../development/phase-66-closeout.md).

### Phase goal

Turn completed Phase-65 media and existing Channel/EPG/Recording/Metadata domains into one responsive first-party landing/browse experience without creating a second source of truth or playback lifecycle.

Core rule: **Browse first, playback second.** Browse focus updates immediately; optional Live preview is deferred, cancelable and attached only through the existing Phase-65 MediaSession / canonical playback owner.

### Coherent implementation sequence

```text
66.1 Home Shell and Responsive Information Architecture
66.2 Live-TV Hero Carousel
66.3 Deferred Live Preview
66.4 Continue Watching
66.5 Recording Discovery Rails
66.6 Recently Watched / History
66.7 Visual Polish and Accessibility
66.8 Golden User Journey and Real-System Acceptance
```

Slices 66.1 through 66.8 are completed for their accepted bounded scopes.

### Hard invariants

- Home projects existing Channel, ProgramEvent, Recording, Metadata, Genre and artwork truth.
- No Home-specific media identity, metadata database, MediaSession owner, restart path or cleanup engine.
- Browse focus, preview intent and explicit `Watch Live` remain distinct.
- Rapid focus movement creates no preview session; stale preview startup cannot attach after focus moves.
- Desktop/tablet/mobile use responsive recomposition, not a scaled desktop page.
- Continue Watching requires truthful resume evidence; Recently Watched is separate history semantics.
- Browser-local state is not silently promoted to cross-client truth.
- Teletext/HbbTV, Legacy OSD, public API hardening, recommendations, native apps and Live timeshift are outside Phase 66.

### Phase-66 acceptance gate — satisfied

Phase 66 required Home to be the accepted first-party landing experience, responsive desktop/mobile browse without waiting for preview, deferred preview through canonical Phase-65 ownership/cleanup, truthful Continue Watching and Recording rails, explicit history semantics, real supported-environment Golden Home journeys, and exact final CI/packaging/rollback gates. Those gates passed before PR #264 merged the closeout.

---

## Phase 67 — Broadcast Companion Services: Teletext and HbbTV

Status: **Completed.**

Binding architecture: [ADR-0054: Broadcast Companion Services — Teletext and HbbTV](../adr/ADR-0054-broadcast-companion-teletext-hbbtv.md).

Phase 67 completed through PR #293 (Teletext) and PR #300 / `5fe2b73abaeb85f2b5c2cecf7c0c86753aef3d30` (HbbTV discovery/session/presentation-media runtime). Durable numbered evidence is in [Phase 67 Closeout](../development/phase-67-closeout.md).

### Why this phase exists before Legacy OSD

Teletext and HbbTV are normal television product capabilities, not merely legacy OSD screens.

- Teletext data may currently be rendered by `vdr-plugin-osdteletext`, but VDR-Suite should model the underlying Teletext service/page/subpage data rather than make the VDR OSD the product contract.
- HbbTV is a broadcast-associated application lifecycle using application discovery plus a browser/application runtime. It must not be reduced to an OSD snapshot/control tunnel.

This follows ADR-0030's domain-first rule: model the underlying capability first; reserve Legacy OSD for functions that genuinely remain opaque native compatibility surfaces.

### Phase goal

Provide backend-neutral broadcast companion services associated with a Live Channel/ProgramEvent:

```text
Live Channel / ProgramEvent
  +--> Teletext service/pages/subpages
  +--> HbbTV application discovery/session
```

Both reuse Phase-62/63 identity, authorization, Agent and generation boundaries and Phase-65 media semantics where video playback is required.

### 67.A — Teletext data plane

Target domain concepts:

```text
TeletextServiceRef
TeletextPageRef
TeletextPage
TeletextSubpage
TeletextSnapshot / revision
TeletextCapability
```

Required rules:

- extract/normalize Teletext data behind an explicit local provider capability;
- do not expose `osdteletext` cache files or internal plugin paths as the public model;
- page and subpage identity are backend/channel/service scoped;
- page freshness/revision is explicit;
- color/control/text rendering information is preserved through a versioned normalized contract where required;
- page caches are bounded and provider-owned internals remain private;
- no VDR OSD frame is required for normal Teletext viewing;
- multi-backend/channel identity is explicit;
- Teletext navigation is a client/domain action, not raw remote-key replay.

Initial product flow:

```text
Live TV
  -> Teletext available
  -> open Teletext
  -> page 100 / number entry
  -> page/subpage navigation
  -> color-key navigation where represented
  -> close back to Live TV
```

Teletext subtitles may reuse decoded Teletext data but require explicit subtitle/timing semantics before being advertised as a media subtitle track.

### 67.B — HbbTV application discovery

Target domain concepts:

```text
BroadcastApplicationRef
BroadcastApplicationDescriptor
BroadcastApplicationCapability
BroadcastApplicationSession
BroadcastApplicationRoute
```

Discovery may use VDR-local AIT/DSM-CC or another proven local provider, but provider-specific parser/cache/process details remain private.

Required rules:

- application identity is tied to backend generation plus broadcast service/application identity, not only a URL;
- discovery provenance and freshness are retained;
- red-button/autostart semantics are explicit facts, not hidden UI heuristics;
- browser/application launch never exposes arbitrary local plugin command channels;
- raw `URL`, `JS`, `KEY`, `ATTACH`, `DETACH` style plugin control is not a public VDR-Suite API;
- HbbTV network access executes in an explicitly bounded application/browser runtime;
- origin/navigation/security policy is explicit;
- app lifecycle and media playback remain separately identifiable.

### 67.C — HbbTV client/application runtime

Initial first-party direction:

```text
Live Channel
  -> discovered BroadcastApplication
  -> authorized BroadcastApplicationSession
  -> sandboxed HbbTV-capable browser/application adapter
  -> normalized remote/color-key input
  -> Phase-65 MediaSession when Suite media is required
  -> deterministic close/cleanup
```

The HbbTV application runtime is not the general VDR-Suite Web frontend and not the Legacy OSD renderer.

A client may need HbbTV compatibility/polyfill facilities, but the public Suite contract remains application/session oriented rather than exposing one implementation library.

### Phase-67 safety invariants

- no arbitrary broadcaster/plugin URL or JavaScript execution endpoint becomes a general public API;
- no direct browser access to local VDR/plugin ports;
- backend generation and application-discovery revision are fenced;
- application network/browser execution is isolated from VDR locks/callbacks;
- application media requests do not bypass MediaSession authorization where Suite media resources are involved;
- normalized remote input is bounded and application-scoped;
- closing/changing channel invalidates stale application sessions;
- Teletext and HbbTV remain distinct capabilities even when one client presents them together.

### Phase-67 acceptance gate

Phase 67 closes only when:

1. one real Teletext-capable broadcast service can be discovered and browsed through Suite domain contracts without OSD proxying;
2. page/subpage navigation and bounded caching behave deterministically;
3. one real HbbTV application can be discovered from broadcast signaling through a backend-local provider;
4. the first supported HbbTV client/runtime can launch and close that application through a Suite-owned session boundary;
5. no raw plugin/browser command API is exposed publicly;
6. channel change/backend restart invalidates stale Teletext/HbbTV context correctly;
7. required Phase-65 media integration is preserved rather than bypassed;
8. representative real yaVDR/broadcast acceptance and rollback pass;
9. Golden Teletext and HbbTV user journeys pass for the supported deployment profile.

### Explicitly deferred / not required to close Phase 67

- pixel-perfect support for every broadcaster/HbbTV profile;
- unrestricted arbitrary-web browsing;
- using Legacy OSD as the primary Teletext/HbbTV surface;
- universal DSM-CC or browser implementation mandated as public contract;
- every historical `osdteletext` display option;
- every proprietary HbbTV extension.

---

---

## Phase 68 — Legacy OSD Compatibility Bridge

Status: **Completed.**

68.A through 68.G are accepted; see the Phase-68 closeout for the final real-runtime evidence.

Binding architecture: [ADR-0047: Legacy OSD Compatibility Bridge](../adr/ADR-0047-legacy-osd-compatibility-bridge.md).

Planning note: the accepted ADR-0047 architecture remains authoritative. This roadmap intentionally places its not-yet-started runtime after the Broadcast Companion phase. Accepted ADR-0054 supersedes only the older future-phase numbering statement; it does not weaken ADR-0047's architecture or safety constraints.

### Phase goal

Provide a bounded compatibility route for native VDR/plugin functions that still cannot be represented as normal Suite domains.

```text
Client
  -> authenticated Suite API
  -> LegacyOsdSession
  -> viewer binding
  -> sequenced immutable OSD frame/delta
  -> optional exclusive controller lease
  -> allowlisted native input
```

The bridge remains visibly legacy/compatibility functionality and never becomes the primary VDR-Suite application model.

### Coherent implementation verticals

#### 68.A — Read-only OSD observation

- OsdSurfaceRef identity and OSD epoch;
- immutable full-frame contract;
- bounded native copying;
- sequence/freshness metadata;
- no input.

#### 68.B — Sequence, delta and resynchronization

- full-frame authority;
- deltas only against exact base sequence;
- gap detection;
- `resync_required` instead of guessed state;
- bounded queues/backpressure.

#### 68.C — Authenticated Agent transport

- authenticated Agent path;
- typed semantic OSD observation transport;
- backend-generation fencing;
- transient bounded receiver;
- privacy/stale-state handling;
- no public client session yet.

#### 68.D — Authorized view-session admission

- explicit backend-scoped `osd.view` authorization;
- bounded transient `LegacyOsdSession`;
- actor/client/backend binding;
- generation, expiry and revocation fencing;
- no frame payload leakage through admission/status metadata;
- no control or native input.

#### 68.E — Viewer bindings and bounded multi-viewer delivery

- `OsdViewerBinding` lifecycle;
- several bounded viewers per authorized session/surface;
- exact session/backend/surface/epoch association;
- bounded backpressure and resynchronization;
- no controller authority implied by viewing.

#### 68.F — Controller lease

- separate `osd.control` permission;
- exactly one active Suite controller per native surface scope;
- lease epoch, expiry and revocation;
- read-only backend denial;
- no native input yet until the lease boundary passes.

#### 68.G — Allowlisted input

- normalized safe key vocabulary;
- generation/OSD-epoch/lease fencing;
- bounded repeat/rate/deadline;
- no raw SVDRP, shell, plugin-service or arbitrary key-code tunnel;
- no delayed replay after Agent disconnect.

### Phase-68 acceptance gate

- domain-first product surfaces remain primary;
- view and control permissions are independent;
- read-only backends cannot obtain OSD control;
- sequence loss is detectable and recoverable from a full frame;
- stale generation/OSD epoch/controller lease commands fail closed;
- several viewers can observe within limits;
- exactly one Suite controller lease exists per surface scope;
- no arbitrary command tunnel exists;
- VDR locks/callbacks remain bounded and non-blocking;
- sensitive frame payloads do not enter normal logs/audit;
- local and multi-site real VDR acceptance passes;
- direct legacy endpoint migration/rollback is documented.

**Gate status: satisfied for the accepted Phase-68 scope.** 68.G real yaVDR acceptance proved native DOWN/UP effect, idempotent replay, dispatch fencing, stale-authority rejection, cleanup and unchanged VDR/daemon/Agent processes. See [Phase 68 Closeout](../development/phase-68-closeout.md).

---

---

## Phase 69 — Public API and Client Compatibility Hardening

Status: **Completed.** Durable evidence: [Phase 69 Closeout](../development/phase-69-closeout.md).

Phase 69 is completed through 69.A-F. The completed boundary stabilizes the deliberately declared public-v1 set, preserves pre-v1/private separation, hardens first-party fallback behavior and provides an executable independent reference-client seam without promoting unrelated domains by analogy.

Binding architecture: [ADR-0048: Public API Versioning, Error and Compatibility Contract](../adr/ADR-0048-public-api-versioning-error-compatibility-contract.md).

Planning note: ADR-0048 architecture remains accepted. Phase 69 now consumes the mature Streaming, Broadcast Companion and Legacy OSD implementations without freezing their private transport shapes into the public API. The kickoff inventory is documented in [Phase 69.A Public API Route Inventory Kickoff](../development/phase-69-public-api-kickoff.md).

### Phase goal

Stabilize an independent-client platform contract below:

```text
/api/v1
```

without confusing it with:

- Agent protocol versions;
- Media Plane connections;
- Legacy OSD frame/input transport;
- plugin-local schemas;
- internal C++ services.

### Coherent implementation verticals

#### 69.A — Public resource and route inventory

Status: **Completed.**

- classify existing routes as public v1, internal/transition, deprecated alias or private;
- define stable Suite identities for every public representation;
- prevent backend/provider implementation details from leaking into public contracts.

#### 69.B — Common request/response metadata and errors

Status: **Completed.** Durable evidence: [Phase 69.B Closeout](../development/phase-69b-closeout.md).

- request/correlation IDs;
- stable problem/error codes;
- correct HTTP status mapping;
- retry/deprecation metadata;
- no machine logic based on human error strings.

#### 69.C — Revision/precondition/idempotency exposure

Status: **Completed.** Durable evidence: [Phase 69.C Closeout](../development/phase-69c-closeout.md).

- resource-specific revisions;
- ETag/conditional requests where appropriate;
- explicit idempotency for mutation submission;
- no unsafe client fallback after ambiguous mutation errors.

#### 69.D — Collections, pagination and partial results

Status: **Completed.** Durable evidence: [Phase 69.D Closeout](../development/phase-69d-closeout.md).

- stable ordering;
- pagination/cursors;
- bounded limits;
- multi-backend partial-result semantics;
- source failure is explicit rather than silently omitted.

#### 69.E — Compatibility and deprecation policy

Status: **Completed.** Durable evidence: [Phase 69.E Closeout](../development/phase-69e-closeout.md).

Accepted slices:
[Phase 69.E Compatibility Policy Foundation](../development/phase-69e-compatibility-policy-foundation.md)
and
[Phase 69.E Retained Legacy Route Classification](../development/phase-69e-legacy-route-classification.md).

- additive versus breaking schema rules;
- versioned capability negotiation;
- alias retirement policy;
- deprecation headers/metadata;
- compatibility matrix and contract tests.

#### 69.F — First-party and third-party client hardening

Status: **Completed.** Durable evidence: [Phase 69 Closeout](../development/phase-69-closeout.md).

- common client error representation;
- no fallback probing after arbitrary errors;
- client wrappers consume stable v1 contracts;
- browser, TV, mobile, desktop and Kodi integrations receive a documented stable boundary for supported domains.

### Phase-69 acceptance gate

- `/api/v1` exists for the declared stable domain set;
- stable error and HTTP semantics are verified;
- revisions/preconditions/idempotency behave correctly across restart and concurrency cases;
- collection/pagination/partial-result contracts are deterministic;
- deprecation policy is testable;
- clients do not depend on private Agent/provider/plugin shapes;
- schema/compatibility tests prevent accidental breaking changes;
- migration from supported aliases is documented and rollback-safe;
- media/OSD/broadcast data planes remain separately versioned where appropriate.

**Gate status: satisfied.** 69.A-F collectively satisfy the declared Phase-69
gate. The accepted independent reference client covers all eight stable
public-v1 method/resource contracts exactly; retained pre-v1/private domains
remain explicitly non-public; the productive Timer CREATE native-effect path
retains its exact-head real-yaVDR acceptance from 69.C. See
[Phase 69 Closeout](../development/phase-69-closeout.md).

---

---

## Phase 70 — Recommendation and Content Knowledge Graph

Status: **Next; not started.**

A dedicated accepted ADR is required before implementation.

### Prerequisites

- stable Recording/ProgramEvent/MetadataEntity identity and provenance;
- mature people/genre/metadata graph foundations;
- actor privacy/preferences and authorization;
- accountability boundaries;
- stable public resource semantics from Phase 69;
- explicit correction and explainability behavior.

### Direction

Potential domain flow:

```text
stable content identities
  -> provenance-aware facts and relations
  -> actor-scoped preferences/history
  -> deterministic baseline ranking
  -> explainable recommendation
  -> optional provider-neutral AI enrichment
  -> user correction / feedback
```

### Hard boundary

Recommendation logic never becomes hidden authority for:

- Timer creation;
- metadata relationship changes;
- access policy;
- provider selection;
- destructive Recording actions.

Any later automation using recommendation evidence must enter the owning domain contract explicitly.

---

# Cross-cutting product milestones

These milestones are intentionally **not inserted as numbered runtime phases**. They may progress when their prerequisites are satisfied without blocking unrelated numbered work.

## Milestone A — Account and Backend Access Administration

Status: **Active Multiuser workstream; foundation complete, administration architecture gate current.**

Durable workstream authority:
[Post-Phase-69 Multiuser Productization Workstream](../development/post-phase69-multiuser-workstream.md).

Binding accepted architecture:

- [ADR-0061](../adr/ADR-0061-actor-permissions-federation-client-access.md) — normalized server-owned permissions and resource scopes;
- [ADR-0065](../adr/ADR-0065-human-account-profile-device-identity-boundary.md) — Human Account / Profile / Device identity separation;
- [ADR-0066](../adr/ADR-0066-unclaimed-server-first-admin-bootstrap-recovery.md) — First Admin, bootstrap, Human Account login and local recovery.

Current architecture gate:

- [ADR-0067](../adr/ADR-0067-human-account-backend-access-administration.md) — **Accepted architecture; MU.5 completed.**

Completed Multiuser slices:

```text
MU.0 Identity authority audit + ADR-0065                         [DONE]
MU.1 Human Account persistence/read foundation                  [DONE]
MU.2 Public-v1 read-only Account collection                     [DONE]
MU.3 First Admin/bootstrap/browser login/local recovery         [DONE]
MU.4 Legacy Basic guarded migration + runtime retirement        [DONE]
```

Implemented progression and deferred successors:

```text
MU.5 Administration architecture contract / ADR-0067            [DONE]
MU.6 Human Account lifecycle administration                     [DONE — MU.6A-D COMPLETED]
MU.7 Backend access / permission grant administration           [COMPLETED — REAL YAVDR PASS / PR #413 MERGED]
MU.8A Safe credential/session metadata                          [IMPLEMENTATION MERGED — PR #415 / RUNTIME ACCEPTANCE PENDING]
MU.8B Session Revoke                                            [IMPLEMENTATION MERGED - PR #416 / FOCUSED YAVDR PASS / HOSTED CI GREEN]
MU.8C Human-password Credential Revoke                           [IMPLEMENTATION MERGED - PR #417 / FOCUSED YAVDR PASS / HOSTED CI GREEN]
MU.9 Account and access administration UI                       [COMPLETED - MU.9A-F / PR #430]
MU.10 Device/app pairing                                        [ACTIVE - MU.10C1-E3 SOURCE MERGED; LIVE ACCEPTANCE DISTINCT]
MU.11 Profiles / household personalization                      [LATER]
```

Required product capability:

- list and manage explicit Human Accounts without synthesizing generic User Actors;
- inspect backend-scoped access grants;
- grant/revoke supported backend permissions according to server-owned policy;
- protect against accidental removal of the final usable administrator authority;
- expose only safe credential/session metadata and bounded lifecycle actions;
- preserve CSRF, accountability, revision/concurrency and backend scope;
- never return password verifiers, bootstrap material, browser secrets or reusable credentials;
- keep local operator recovery separate from ordinary Public-v1 Account CRUD.

This milestone remains cross-cutting and independent of numbered Phase 70. Completed Human Account/grant administration and Device pairing/credential source milestones must not be conflated with a live Device deployment: MU.10A/B have separately documented real acceptance; MU.10C1-E3 are source-merged with exact-head CI but require their own runtime evidence. The canonical implementation and acceptance details are linked from [Current State](../CURRENT.md) and the [Multiuser workstream](../development/post-phase69-multiuser-workstream.md).

## Milestone B — Broad Timer Product UI

Status: **Planned; Phase-64 engine complete, UI still gated on access administration.**

Prerequisites:

```text
Phase 62 identity/RBAC foundation [DONE]
+ Phase 64 Timer engine [DONE]
+ required account/backend access administration [OPEN]
```

The broad Timer UI must be intent-first, not a return to native VDR Timer ownership.

### Product surface

- TimerIntent list and detail;
- create one-off TimerIntent from EPG and explicit manual form;
- edit desired schedule/recording options through intent revision semantics;
- enable/disable/cancel/delete according to the TimerIntent lifecycle contract;
- show current primary assignment and deliberate replicas;
- explain selected backend and relevant eligibility/conflict evidence in user-appropriate form;
- show fulfillment state separately from intent state;
- display reconciliation/failover state without collapsing `outcome_unknown` into generic failure;
- expose read-only/permission denial clearly;
- preserve backend-neutral default behavior while allowing only policy-level backend preferences that the Timer model explicitly supports;
- provide advanced diagnostics for NativeTimerBinding/operation evidence only to appropriately authorized users.

### UI safety rules

- browser code never directly calls private SuiteBridge/SVDRP Timer commands;
- UI optimistic updates never invent verified native success;
- stale revisions produce conflict/reload behavior rather than overwrite;
- an ambiguous dispatch does not present a safe Retry button that can duplicate mutation;
- replicas are explicit user/policy intent, not duplicate detection heuristics;
- failover status reflects actual durable handover evidence.

### Product acceptance

The user-facing portion of Golden Journey 3 must pass from real EPG interaction through TimerIntent, assignment, native readback and visible final state. Permission/read-only/conflict and at least one reconciliation/failover presentation path must also be demonstrated.

The milestone is independent of the current numbered runtime status and does not silently advance it.

## Milestone C — Audit, Security and Operations Product Surfaces

Status: **Deferred product layer over completed accountability foundation.**

Phase 62/ADR-0049 established accountability foundations. Remaining product work may include:

- protected audit reader;
- filtering and backend/actor/resource correlation;
- redaction and retention policy;
- export/integration;
- security-event presentation;
- operation/job/reconciliation diagnostics.

Do not reopen Phase 62 to implement these surfaces.

## Milestone D — Legacy Basic Retirement

Status: **Completed — Real-deployment migration gate accepted; transitional Legacy Basic runtime implementation removed.**

Durable closeout: [Post-Phase-69 P2 Legacy Basic Retirement Closeout](../development/post-phase69-p2-legacy-basic-retirement-closeout.md).

The supported real yaVDR deployment completed the guarded
`legacy-basic -> enforced -> legacy-basic -> enforced` acceptance on
2026-10-01 before deletion. The retained evidence proves Human Account browser
login across every transition, the expected Legacy Basic denial/restoration
behavior during the migration test and an unchanged persistent Human Account
identity. The accepted deployment was left on the enforced identity model.

The subsequent bounded retirement slice removes the runtime compatibility
implementation itself:

- no Legacy Basic deployment mode or authenticator remains;
- stale `VDR_SUITE_SECURITY_MODE`, `VDR_SUITE_BASIC_AUTH` and
  `VDR_SUITE_LEGACY_BASIC_*` values are ignored;
- no compatibility identity is provisioned at startup;
- HTTP/browser-session gates and HbbTV grants have no Legacy Basic fallback;
- fresh package defaults no longer publish a security-mode setting;
- package installation still preserves an existing defaults file, so old
  operator lines may remain without becoming authentication authority.

Human Account browser sessions and optional Managed Basic remain the supported
authentication paths. Older unclaimed installations use the local trusted
bootstrap/First Admin claim contract rather than a compatibility credential.

The retained real-runtime acceptance and its rollback sequence are historical
migration evidence. They are not a current rollback procedure after removal.

This remains a deployment compatibility milestone, not a prerequisite for
Streaming unless a concrete security requirement later makes it one.

## Milestone E — First-party client family rollout

Status: **Progressive.**

- Browser is the first Phase-65 playback validator.
- Browser/TV surfaces should reuse the same Suite media and broadcast companion semantics.
- Android/Android TV should use a mature platform engine such as Media3/ExoPlayer behind the Suite playback abstraction.
- Kodi integration should obtain authorized Suite resources and delegate playback to Kodi's own player; Kodi VideoPlayer is not vendored as the Suite player core.
- Desktop/Apple/native clients select mature platform-appropriate engines.
- Independent/third-party client compatibility becomes a formal Phase-69 contract.

---

# Cross-cutting completion gates

Every numbered phase and milestone applies the relevant subset of these gates.

## Identity and ownership

- stable Suite identity exists;
- native/provider identity is an explicit binding, never the Suite resource itself;
- actor/backend/site/provider identities remain distinct.

## Authorization and policy

- authentication does not imply permission;
- exact backend/resource scope is enforced server-side;
- read-only policy remains independent and authoritative;
- UI visibility is never the enforcement boundary.

## Provider and generation fencing

- provider facts carry provenance and version/generation evidence;
- reachability does not grant authority;
- active work never silently switches provider;
- stale backend/Agent/provider generation fails closed.

## Mutation and side effects

Where side effects exist:

- expected revision/preconditions;
- idempotency scope;
- durable pre-dispatch/starting evidence where required;
- exact dispatch boundary;
- no blind retry after possible dispatch;
- authoritative readback/verification;
- bounded reconciliation;
- accountability evidence.

## Native VDR boundary

- no raw VDR pointer, lock guard or native iterator crosses async/network/database work;
- callbacks remain bounded;
- expensive serialization, media processing and client waits occur outside VDR locks;
- shutdown/rollback removes callbacks, listeners, receivers, leases and temporary resources deterministically.

## Client boundary

- clients consume Suite-owned resources/sessions;
- provider URLs, credentials, local paths and plugin command channels remain private;
- client capabilities are negotiation facts, not authority to select private providers;
- first-party playback consumes normalized ADR-0056 semantics rather than deriving new capability only from provider/profile/DOM implementation details.

## Acceptance

As applicable:

```text
domain/value tests
  -> repository/migration tests
  -> service/controller tests
  -> architecture/static guards
  -> frontend/client contract tests
  -> aggregate regression
  -> production build
  -> packaging/install validation
  -> real yaVDR/native acceptance
  -> Golden User Journey acceptance
  -> rollback verification
```

A user-visible milestone is not complete from component CI alone.

---

# Revised forward sequence

```text
Phase 64 - Timer Intent and Multi-Backend Orchestration [COMPLETED]
  -> Phase 65 - Streaming Gateway and Media Sessions [COMPLETED]
  -> Phase 66 - Media Home and Browse Experience [COMPLETED]
  -> Phase 67 - Broadcast Companion Services: Teletext and HbbTV [COMPLETED]
  -> Phase 68 - Legacy OSD Compatibility Bridge [COMPLETED]
  -> Phase 69 - Public API and Client Compatibility Hardening
  -> Phase 70 - Recommendation and Content Knowledge Graph
```

Cross-cutting, non-numbered product milestones:

```text
Account / Backend Access Administration
  -> enables Broad Timer Product UI

Audit / Security / Operations product surfaces
Legacy Basic retirement [COMPLETED]
First-party client family rollout
```

This ordering intentionally places Teletext/HbbTV **before** Legacy OSD because they are ordinary television-domain capabilities and should be modeled domain-first. Legacy OSD remains the compatibility fallback for functions that still lack a proper Suite domain.

---

## Next authorization boundary

Phases 65 through 69 are completed for their accepted bounded scopes. Durable Phase-69 evidence is in [Phase 69 Closeout](../development/phase-69-closeout.md).

The post-Phase-69 P2 Human Account / First Admin / recovery sequence and Legacy Basic retirement are completed for the accepted bounded scope; see [P2 Legacy Basic Retirement Closeout](../development/post-phase69-p2-legacy-basic-retirement-closeout.md). The Multiuser / Account and Backend Access Administration workstream is the active cross-cutting productization line, with MU.0-MU.7 complete; MU.6D merged as PR #411 and MU.7 grant administration merged as PR #413 after REAL YAVDR acceptance. MU.8 implementation is complete through MU.8C; MU.8A retains its separately documented real-runtime acceptance debt. MU.9 is completed through MU.9F / PR #430: MU.9A merged as PR #418 after exact merged-main yaVDR acceptance, with PR and post-merge hosted CI green; MU.9B Account Lifecycle Mutation UI merged as PR #420 after real yaVDR acceptance; PR and post-merge hosted CI are green. MU.9C Session Revoke UI merged as PR #426 after focused yaVDR acceptance and green hosted PR CI. MU.9D Human-password Credential Revoke UI merged as PR #428 after focused yaVDR acceptance; PR and post-merge hosted CI are green. MU.9E Backend Grant Mutation UI merged as PR #429 after focused real-yaVDR acceptance, and post-merge main CI #9763 completed successfully with all six jobs green. MU.9F Account CREATE UI passed focused real-yaVDR acceptance, merged as PR #430, and both PR CI #9764 and post-merge main CI #9765 completed with all six jobs green. MU.9A-F are complete; no MU.9G is selected. MU.8A merged as PR #415. MU.8B passed focused yaVDR acceptance, merged as PR #416, and both PR and post-merge hosted CI are green; live daemon installation/restart was not required for that bounded slice. This explicit selection is separate from the historical fact that Legacy Basic retirement itself did not automatically choose a successor. Phase 70 remains not started and cannot begin runtime implementation until its dedicated ADR is accepted.

Completed-Recording arbitrary time-seek and stop/resume are accepted for the supported progressive-fMP4 and HLS restart-seek profiles. Growing-Recording seek, Live-TV timeshift and broader VDR-index mapping not required by those accepted paths remain deferred and must stay explicit/fail-safe until separately justified.

Bounded post-phase performance/correctness or productization work does not reopen a completed numbered phase and does not authorize Phase 70.

---

## Related documents

- [Current State](../CURRENT.md)
- [Phase Map](phase-map.md)
- [Architecture Audit Gap Matrix](architecture-audit-gap-matrix.md)
- [Implementation Dependency Map](implementation-dependency-map.md)
- [Golden User Journeys](golden-user-journeys.md)
- [Target Platform Architecture](../architecture/target-platform-architecture.md)
- [Phase 64 Closeout](../development/phase-64-closeout.md)
- [Phase 65 Closeout](../development/phase-65-closeout.md)
- [Phase 65 Recording Playback Closeout](../development/phase-65-recording-playback-closeout-readiness.md)
- [Phase 65 Live-TV Playback Closeout](../development/phase-65-live-tv-closeout.md)
- [Phase 65.C Recording Startup / Progressive Direct](../development/phase-65-recording-startup-progressive-direct.md)
- [Phase 65 Media Transcode Performance / Output Policy](../development/phase-65-media-transcode-performance-policy.md)
- [Phase 65.D.1 Persistent Browser Playback Shell Closeout](../development/phase-65d1-persistent-browser-playback-shell-closeout.md)
- [Phase 65.D.2 Recording Playback Controls and Seek Closeout](../development/phase-65d2-recording-playback-controls-seek-closeout.md)
- [Phase 65.D Browser-local Volume/Mute Closeout](../development/phase-65d-browser-volume-mute-closeout.md)
- [Phase 65.D Playback Semantics Consolidation](../development/phase-65d-playback-semantics-consolidation.md)
- [Phase 66 Media Home and Browse Experience](../development/phase-66-media-home-browse-experience.md)
- [Phase 66 Closeout](../development/phase-66-closeout.md)
- [Post-Phase-66 Home Performance Hardening](../development/post-phase-66-home-performance-hardening.md)
- [Frontend Playback Integration Contract](../development/frontend-playback-integration-contract.md)
- [ADR-0030 Domain-First UI](../adr/ADR-0030-domain-first-ui-over-osd-proxy.md)
- [ADR-0044 Timer Model](../adr/ADR-0044-timer-intent-assignment-native-timer-model.md)
- [ADR-0046 Streaming Gateway](../adr/ADR-0046-streaming-gateway-media-session-boundary.md)
- [ADR-0053 Playback/Adaptation](../adr/ADR-0053-client-playback-engine-media-adaptation-strategy.md)
- [ADR-0054 Broadcast Companion Services](../adr/ADR-0054-broadcast-companion-teletext-hbbtv.md)
- [ADR-0055 Media Transcode Backend Selection](../adr/ADR-0055-media-transcode-backend-selection-hardware-acceleration.md)
- [ADR-0056 Playback Presentation, Timeline, Continuity and Failure Semantics](../adr/ADR-0056-playback-presentation-timeline-continuity-failure-semantics.md)
- [ADR-0058 Media Home, Responsive Browse and Preview Experience](../adr/ADR-0058-media-home-responsive-browse-preview.md)
- [ADR-0047 Legacy OSD](../adr/ADR-0047-legacy-osd-compatibility-bridge.md)
- [ADR-0048 Public API](../adr/ADR-0048-public-api-versioning-error-compatibility-contract.md)
- [ADR-0049 Audit/Security](../adr/ADR-0049-audit-security-event-model.md)

---

# Cross-cutting platform productization roadmap

The following milestones are binding product work but do not silently start or renumber Phase 68/69.

Detailed plan: [Platform Productization Roadmap](platform-productization-roadmap.md).

## Federated MultiBackend sharing

This continues the architecture already defined by:

- [ADR-0013 Permission Model](../adr/ADR-0013-permission-model.md), where a remote VDR-Suite instance is an Actor and Remote Suite B may have selected Recording rights while Live TV/Timer rights are denied;
- [ADR-0020 Multi-Source Federation Architecture](../adr/ADR-0020-multi-source-federation-architecture.md), where a BackendNode may wrap a remote VDR-Suite instance.

Binding completion architecture:

- [ADR-0060: Federated VDR-Suite Sharing and Reciprocal Site Trust](../adr/ADR-0060-federated-vdr-suite-sharing-reciprocal-site-trust.md)
- [ADR-0061: Actor Permissions, Federation and Client Access](../adr/ADR-0061-actor-permissions-federation-client-access.md)

The target product is two autonomous VDR-Suite installations that explicitly pair and then grant rights in **each direction independently**.

Required rights include granular owner-side control over Recording visibility/streaming, marks/cutting and destructive actions, Live TV, Timer view/create/modify/delete, and later other domain operations. Folder/channel/backend scopes remain possible.

Backend Agent multi-site is not redefined as federation: one Control Plane managing a remote Agent/backend remains a supported topology, while independent Control Plane federation adds the long-planned Suite-to-Suite actor/source relationship.

Pairing grants no content rights automatically; capabilities never substitute for permission; the owner site always performs final authorization and native/media execution.

Pure clients are equally valid permissioned actors: a browser, Android app, television app or first-party output/living-room client may receive scoped access without providing any VDR/backend or reciprocal federation service.

## First-party VDR output / living-room client

Binding architecture: [ADR-0062: First-Party Living-Room Output Client](../adr/ADR-0062-first-party-living-room-output-client.md).

The supported product direction is a first-party television client using Suite domain and MediaSession semantics. A VDR output plugin is a supported integration path, but it must remain a thin integration boundary rather than a second control/media plane.

Supported rollout depends on Phase 69's stable client/API contract. The initial Linux real-hardware acceptance targets the current yaVDR Intel Gemini Lake/UHD 605 system and a mature hardware-accelerated playback engine; legacy VDPAU hardware is not the primary architecture target.

## Debian/Ubuntu package productization

Binding install boundary: [ADR-0037: Packaging, Install Layout and API Boundary](../adr/ADR-0037-packaging-install-api-boundary.md).

Phase 56 established staged install readiness only. Release-grade Debian/Ubuntu packaging remains open and is explicitly scheduled **after Phase 69 Public API and Client Compatibility Hardening**.

The packaging milestone must add real `debian/` metadata, reproducible package build, dependencies, systemd/conffile/state ownership, database migration/upgrade behavior, remove-versus-purge semantics, SuiteBridge/Agent/Web/output-client ownership, clean-install and upgrade acceptance, and parity with the supported `make install DESTDIR=...` contract.

No public C++ ABI or `-dev` package is implied.


### Media Tools MT.ENC3.2 – Software-Encoding-Einstellungen (14.11.2026)

Eigene Settings-Karte für H.264-Import und HEVC-Shrink; persistiert ausschließlich in der vorhandenen Backend-Agent-Konfiguration. Die vier typisierten Werte werden vor einem neuen Auftrag erneut eingelesen und eingefroren. Software-CRF/Presets nicht mit VAAPI-/QSV-/NVENC-Qualitätssteuerungen gleichsetzen. Implementierung im Quellstand; isolierte und reale yaVDR-/SSE-/VDR-/Playback-Abnahmen bleiben getrennt offen. Die ursprüngliche BAS-Reihenfolge ist historisch; BAS ist seit 23.11.2026 in main integriert. Die Media-Tools-Restabnahme bleibt eigenständig.

PWA performance follow-up before PWA.14: PWA.13.1 public logo/negative cache (operator-installed PASS); PWA.13.2 scoped EPG artwork including Hero and PWA.13.3 non-blocking snapshot/count startup (operator-installed PASS at `26149a168`); PWA.13.4 decouple navigation and snapshot, measure HTTP phase (operator-installed PASS at `60c92fe13`); PWA.13.5 recent-movie rail ordering/pagination optimization (operator-installed PASS at `6ca56e8b`); PWA.13.6 progressive independent Home rails and bounded lookahead (operator-installed PASS at `b3925f80`); PWA.13.7 bounded random folder cards (source candidate); PWA.14 controlled browser/PWA acceptance. Real warm performance acceptance remains open.
