# Web Client API Contract Snapshot

## Navigation

- [Development Index](index.md)
- [Client API and Frontend Module Boundary Plan](client-api-frontend-module-boundary-plan.md)
- [Phase 69.F Client Contract Matrix](phase-69f-client-contract-matrix.md)
- [Phase 69.F Public Backend Collection](phase-69f-public-backend-collection.md)
- [Phase 69.F Home EPG Single-Route Hardening](phase-69f-home-epg-fallback-removal.md)
- [Phase 69.F Timer Live Single-Route Hardening](phase-69f-timer-live-fallback-removal.md)
- [Phase 69.F Public-v1 Discovery Reference Client](phase-69f-public-v1-discovery-reference-client.md)
- [Phase 69.F Public-v1 Channel Reference Client](phase-69f-public-v1-channel-reference-client.md)
- [Phase 69.F Public-v1 TimerAssignment Collection Reference Client](phase-69f-public-v1-timer-assignment-collection-reference-client.md)
- [Phase 69.F Public-v1 TimerAssignment Item Reference Client](phase-69f-public-v1-timer-assignment-item-reference-client.md)
- [Phase 69.F Public-v1 Timer CREATE Admission Reference Client](phase-69f-public-v1-timer-create-reference-client.md)
- [Phase 69.F Public-v1 Operation Reference Client](phase-69f-public-v1-operation-reference-client.md)
- [Phase 69 Closeout](phase-69-closeout.md)
- [Current Project Status](current-status.md)
- [Post-Phase-66 Home Rebuild Closeout](post-phase66-home-rebuild-closeout.md)
- [Parity Audit and Frontend Gap Roadmap](../planning/parity-audit-and-frontend-gap-roadmap.md)
- [Backend-Scoped Global Search](../architecture/global-search.md)
- [Live Remote, Overlay and Legacy OSD Contract](../architecture/live-remote-osd-contract.md)

---

## Status

Phase 59.09f introduced and guards the base Web Client API seam before UI module extraction.

This document remains the current contract snapshot after completed Phases 61-66 and the merged post-Phase-66 Home hardening/rebuild. It is intentionally a snapshot, not a design wishlist. Every exported base helper listed here must exist in `web/frontend/api/client-api.js` and must be exported through `window.VdrSuiteClientApi`; documented extension helpers must exist in their DOM-free Client API extension.

No direct `fetch()` calls in `web/frontend/app.js`.

---

## Contract Owner

Runtime API ownership:

- `web/frontend/api/client-api.js` owns base HTTP access from the web frontend.
- `web/frontend/api/genre-client-api.js` owns Genre route access.
- `web/frontend/api/live-remote-client-api.js` owns RemoteAction, LiveOverlay and live-update access.
- all Client API extensions immutably augment `window.VdrSuiteClientApi`.
- `web/frontend/app.js` owns UI orchestration and must use `window.VdrSuiteClientApi`.
- feature modules must not introduce direct backend fetches.
- private RESTfulAPI, SVDRP, TVScraper and SuiteBridge details must not enter browser contracts.

---

## Exported Client API Functions

Timer:

- `fetchClientTimers`
- `fetchClientTimerConflicts`
- `fetchPublicManualTimerCreate`, `fetchPublicNativeTimerModify`, `fetchPublicNativeTimerDelete`, `fetchPublicNativeTimerDirectCreate`, `fetchPublicNativeTimerDirectUpdate`, `fetchPublicNativeTimerDirectDelete` — shared Public-v1 Timer writer, also used for Remote REC stop; no private browser action wrappers.
- `fetchClientEpgTimerIntentCreate` — Public-v1 EPG create: authoritative `GET /api/v1/epg/event` + strong ETag, one CSRF-/Idempotency-Key-protected `POST /api/v1/epg/timer-intents`; VDR owns margins/native projection. Browser EPG and Channel-day surfaces use this function. `202` means admitted, not recorded; no retry or legacy CREATE fallback.

Channels:

- `fetchClientChannels`
- `fetchClientChannelMoveAction`

Broadcast Companion / Teletext, HbbTV discovery and application sessions:

- `fetchClientTeletextService`
- `fetchClientTeletextPage`
- `fetchClientHbbtvApplications`
- `fetchClientHbbtvSessionLaunch`
- `fetchClientHbbtvSessionStatus`
- `fetchClientHbbtvSessionInput`
- `fetchClientHbbtvSessionClose`
- `fetchClientHbbtvMedia`
- `fetchClientHbbtvPresentation`
- the wrappers use Suite-owned authorized Broadcast Companion read and
  application-session surfaces;
- the browser receives normalized service/page/application/session descriptors,
  normalized HbbTV media state/geometry and a session-owned QOI presentation
  frame for the Live-TV overlay;
- HbbTV input is expressed only as normalized semantic actions within the
  authorized application session;
- HbbTV browser contracts do not expose provider entry-point URLs, raw AIT
  transport data, SuiteBridge commands, browser commands, JavaScript execution
  or raw remote-key codes.

The unused Overview and Status browser wrappers were retired after the exact-head caller audit. Legacy server diagnostics remain available; the active Home uses the selected backend snapshot.

Backend selection:

- `fetchClientBackends` — versioned first-party-private `/api/v1/browser/backends`, one registry read.
- `fetchClientBackendSnapshot` — returns the existing count-composed snapshot with raw-snapshot fallback on status failure. An optional third argument callback receives the authorized raw snapshot before count completion; the Home owner renders a pending count and updates only that metric after settlement. No additional request. PWA.13.4 dispatches this read before Home resume; the authenticated backend selection enables independent module reads before the response. A late snapshot updates only its owned metrics/settings fields. The existing backend-scoped snapshot summary may additionally contain `diskFreeMb` (VDR video disk free MiB), sourced from that backend's existing RESTfulAPI status snapshot (`diskusage.free_mb`); omission means unavailable, not zero. Home displays this alongside recording, channel and timer counts, plus a browser-local date/clock. No new backend request or polling cadence.

EPG:

- `fetchClientEpgCacheStatus`
- `fetchClientEpgCacheNowNext`
- `fetchClientEpgCacheNowNextArtwork`
- `fetchClientEpgCacheWindow` — Public-v1 single-channel window, versioned first-party `/api/v1/browser/epg/window` for batch/cache compatibility.
- `fetchClientEpgCacheRefresh` — existing protected cache-maintenance action (not Public-v1 guide read). The historical channel-detail bundle uses this owner with its Browser CSRF headers, then one backend-/channel-scoped versioned Now/Next read. No mutation retry.
- `fetchClientEpgChannelWindow` — versioned first-party `/api/v1/browser/epg/channel-window` with unchanged query semantics.
- `epg-metadata-detail.js` — versioned first-party `/api/v1/browser/epg/metadata` via the existing JSON client; pending reads reconcile on the shared `epgMetadata` SSE domain, not timer retries. Existing binary Artwork identities remain compatible.

The historical server-appended `epg-cache.js` channel list and overview use the existing complete backend-scoped channel catalog owner and the shared Now/Next client method. Legacy direct live Now/Next, binary Artwork compatibility URLs and other server routes remain subject to the final caller inventory.

Home H2/H2.1 EPG contract:

- `fetchClientEpgCacheNowNext` owns the compact Home critical-path request at `/api/v1/browser/epg/now-next` and remains artwork-free.
- `fetchClientEpgCacheNowNextArtwork` owns the optional bounded artwork manifest at `/api/v1/browser/epg/now-next-artwork` for the same channel page and `fromTime`.
- Home artwork enrichment starts only after the compact Now/Next page has rendered.
- the Home frontend must not perform per-event Metadata or Artwork requests.

Metadata and persons:

- `fetchClientRecordingPersons`

Global search:

- `fetchClientGlobalSearch`

Recordings:

- `fetchClientRecordings` — Recent Movies requests `sort=movieReleaseDate&order=desc` with the existing movie release-year bounds and limit/offset; matching server orders effective metadata before paging, first 12 items then near-end pages.
- `fetchClientRecordingFolder`
- `fetchClientRecordingIdentity` — private compatibility projection of the existing folder owner (`view=identity`); exact indexed backend/native lookup with the existing public identity owner. An actual older folder response retains the prior interactive fallback; public cards bypass the lookup.
- `fetchClientRecordingTrailer`
- `fetchPublicRecordingAction` — Recordings 2 uses Public-v1 validation and execution with the existing ETag, CSRF and backend-scoped action contract. The retired private Browser action wrappers are removed; server aliases remain for compatibility.

Recording trailer contract:

- `fetchClientRecordingTrailer` owns the authenticated Suite route for an explicit user-requested Recording trailer lookup.
- the browser passes only a bounded media type and provider identity already present in Suite metadata;
- provider credentials and TMDB transport remain server-side;
- normal Recording/metadata rendering performs no trailer provider lookup.

SearchTimer:

- `fetchClientSearchTimerPreviewCacheRefresh`
- `fetchClientSearchTimerCreateAction`
- `fetchClientSearchTimerCreateStaged` — Browser administrator, CSRF + Idempotency-Key, Public-v1 SearchTimer CREATE (active or inactive, explicitly confirmed; no legacy mutation fallback)
- `fetchPublicSearchTimerPage` — scoped Public-v1 page
- `fetchPublicSearchTimers` — all pages for current backend
- `fetchPublicSearchTimerDetail` — opaque id and backend
- `fetchPublicSearchTimerVersion` — native revision
- `fetchPublicSearchTimerPreview` — saved-rule preview
- `fetchPublicSearchTimerDraftPreview` — scoped read-only draft preview for create and edit, with EPG filters
- `mutatePublicSearchTimer` — confirmed version-fenced Public-v1 mutation, existing CSRF and idempotency; no fallback
- `fetchClientSearchTimerOperation` — actor-bound, read-only Public-v1 Operation GET to inspect the admitted CREATE result; no blind retry

Genre Client API extension:

- the Genre extension owns the `/api/metadata/genres...` route family used by the `genres` module;
- it exposes backend-scoped overview and paged Recording/EPG Genre queries;
- the `genres` module contains no direct `fetch()` and reuses Recordings 2 and the existing EPG detail owner.

Live Remote Client API extension:

- `fetchClientRemoteAction`
- `fetchClientLiveOverlay`
- `createClientLiveUpdateSource` — one shared authenticated `GET /api/v1/browser/events` EventSource; legacy replay/cursor/resync and session lifecycle unchanged.

Remote actions use the Suite-owned `/api/vdr/remote/actions` route; overlay reads use `/api/vdr/live/overlay`; live updates use the Suite SSE route. The in-flight guard remains frontend dispatch state and does not move transport or authorization into the module.

Global Search contract:

- `fetchClientGlobalSearch` uses the combined `/api/v1/search` route for its standard query, mapping `backendId` to the versioned scope;
- the legacy `/api/search` route remains a narrowly scoped compatibility read for unsupported query shapes, older daemons and the documented existing browser-only grant difference;
- abort signals support stale-response protection and the mobile timeout;
- persisted EPG people are searched through this provider-free read path rather than a second browser/provider route.

---


## Phase 69.F Public-Contract Classification

The Web Client API snapshot is a first-party browser ownership contract, not a
statement that every exported wrapper is suitable for independent clients.

[Phase 69.F Client Contract Matrix](phase-69f-client-contract-matrix.md)
classifies every current base, Genre and Live Remote Client API operation against
the stable public-v1 surface. External TV, mobile, desktop, Kodi and automation
clients must use only deliberately stabilized public resources for supported
domains and must not infer compatibility from browser cache/session/helper
routes.

The current browser wrapper has no direct `/api/v1` consumer yet. The stable
Channel, TimerAssignment and public-Capability contracts are not drop-in
semantic replacements for the corresponding browser transition routes, and the
new [public Backend collection](phase-69f-public-backend-collection.md) is
deliberately narrower than the browser's richer `/api/backends` selection/
snapshot contract. Independent clients may use `GET /api/v1/backends` for
stable Backend identity discovery without forcing a browser route substitution.

The dedicated [Home EPG single-route hardening](phase-69f-home-epg-fallback-removal.md)
retains the first-party canonical `/api/epg/now-next?from=-1` owner but no
longer substitutes `/api/vdr/events` after arbitrary failure. This is client
routing hardening only; it does not declare either pre-v1 route to be a stable
public ProgramEvent contract.

The dedicated [Timer live single-route hardening](phase-69f-timer-live-fallback-removal.md)
keeps `fetchClientTimers()` on `/api/vdr/timers/live` only. The separate
snapshot route remains pre-v1 and available to its own consumers; it is no
longer a browser retry target after arbitrary live-request failure. The server
retains ownership of its explicit live-service-unavailable snapshot decision.


The separate [Public-v1 Discovery Reference Client](phase-69f-public-v1-discovery-reference-client.md)
is deliberately **not** another Web Client API wrapper. It consumes only stable
public discovery contracts and therefore must not be used as justification to
replace richer browser Backend/Channel/Timer semantics.

The [Public-v1 Channel Reference Client](phase-69f-public-v1-channel-reference-client.md)
extends that independent seam with the already-stable federated Channel read.
It preserves explicit backend-source and partial-result semantics and does not
replace the browser's non-equivalent Channel wrapper.

The [Public-v1 TimerAssignment Collection Reference Client](phase-69f-public-v1-timer-assignment-collection-reference-client.md)
adds the already-stable Suite-owned TimerAssignment collection to the independent
reference seam. It does not replace the browser's native Timer list or imply
that TimerAssignment and legacy/native Timer representations are equivalent.

The [Public-v1 TimerAssignment Item Reference Client](phase-69f-public-v1-timer-assignment-item-reference-client.md)
adds the accepted revisioned TimerAssignment item read with ETag/
`If-None-Match` handling. It remains separate from the browser native-Timer
surface.

The [Public-v1 Timer CREATE Admission Reference Client](phase-69f-public-v1-timer-create-reference-client.md)
adds the accepted protected Timer CREATE POST to the independent reference seam.
The caller owns the opaque ETag and Idempotency-Key; the client neither retries
the mutation nor polls the returned Operation automatically.

The [Public-v1 Operation Reference Client](phase-69f-public-v1-operation-reference-client.md)
adds the accepted durable Operation item GET as the final stable public-v1
reference gap. It supports explicit ETag conditional reads but deliberately
adds no timer/polling loop or Operation mutation surface.

The completed [Phase 69 Closeout](phase-69-closeout.md) freezes only the
deliberately stable public-v1 set. The independent reference client covers all
eight accepted public method/resource contracts exactly; missing-public-v1
browser domains remain transition/private surfaces rather than inferred public
API.

## Current Direct Fetch Inventory

Remaining known direct API fetch inventory in `web/frontend/app.js`:

- none

The ownership guard must fail if `web/frontend/app.js` calls `fetch()` directly.

---

## Missing Backend Route Gaps

The former missing-route list that treated Phase-62 identity, Phase-63 Agent, Phase-64 Timer orchestration and Phase-65 media routes as future work is retired: those numbered foundations are completed.

The remaining forward route/compatibility gaps follow the current strict roadmap:

- **Phase 67** — completed: normalized Teletext plus HbbTV application discovery, authorized application sessions, normalized input and session-owned Live-TV presentation/media contracts are merged and accepted on the supported real yaVDR/browser deployment;
- **Phase 68** — legacy OSD viewer/controller/session contracts;
- **Phase 69** — stable `/api/v1`, ETags/preconditions and common public error/compatibility contracts;
- **Phase 70** — recommendation/content-graph contracts after an accepted runtime design.

Post-Phase-66 Recording marks/cutting and Home read-model helpers are implemented Suite-owned capabilities and are not future phase gaps. Future public shapes must not be frozen merely because a private provider or experimental internal route is reachable.

---

## Next Use

This snapshot remains the handoff point for frontend work:

- extract or extend UI modules without moving HTTP ownership back into `app.js`;
- keep all Client API files DOM-free;
- keep new backend route wrappers explicit and guarded;
- preserve Recordings 2 and the existing EPG detail/playback owners as single destination owners;
- update this snapshot whenever a real new `fetchClient*` wrapper or Client API extension is added.

---

## Back

- [Development Index](index.md)
- [Documentation Index](../index.md)

### PWA.13.7 optional Home folder card view

The established `fetchClientRecordingFolder` route accepts `homeCards=1` for the auto-expanded Home folder. Limit/offset apply across child folders (including single-recording leaves) followed by direct recordings, rather than only direct recordings. Response adds `homeCardPage:true`, `cardCount`, `returnedCards`, `hasMore`; existing folderCount/recordingCount/totalCount retain their meanings. Legacy callers omit the option and are unchanged. No new route or permission.
