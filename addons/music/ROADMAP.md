# Music — optional Add-on Roadmap

**Initial development integrated into main on 06.12.2026** ([PR #569](https://github.com/hotzenplotz5/vdr-suite/pull/569), `de275b5739e4c0281b59b853955dadf220180642`). Existing `work/music-addon` continues independent follow-up work; no automatic merge or installation. Native [VDR MP3](https://github.com/hotzenplotz5/vdr-plugin-mp3) remains catalog/native playback owner.

| Scope | Status / remaining work |
| --- | --- |
| MUSIC.0 | Initial inventory and integration architecture completed. |
| MUSIC.1–3 | Initial native integration, API and web UI source-merged; further UI/behavior improvements on existing branch. |
| MUSIC.4 | Independent browser playback implemented; real local source lookup and observed browser playback confirmed 09.12.; physical gapless/codec/seek/concurrent playback acceptance remains separate. |
| MUSIC.5 | Further native clients/remote integration later; no duplicate MP3 ABI. |
| MUSIC.6 | Complete optional Debian Music package and real distribution acceptance outstanding. |
| MUSIC.H / MUSIC-PERF | Existing Home/global player, library presentation and measured performance follow-up; no new player or scanner. Retain the approved outstanding MUSIC-PERF.10–12 scope. |

[Implementation](README.md) · [Music API](API-v1.md) · [Previous full roadmap](https://github.com/hotzenplotz5/vdr-suite/blob/09250e3060737d0ddbb3ef319ac505b25761a5fa/addons/music/ROADMAP.md). Initial completion does not assert that every later branch candidate is merged, all playback cases pass or the package is published. No new release prerequisite for core API v1.

<details>
<summary>Original implementation contracts and dated development evidence</summary>

## MUSIC.0 — verified inventory and integration design (in progress)

Historical kickoff heading; initial inventory/design completed by subsequent source integration. Dated text is evidence, not a live branch-status register.

Source evidence: Suite `63af08773c2007dd85fa193d2088e311a8cce7e1`;
MP3 `49603d937933598ff697e9c6db5b8ce408c02598`.
Native ABI: [service.h](https://github.com/hotzenplotz5/vdr-plugin-mp3/blob/49603d937933598ff697e9c6db5b8ce408c02598/service.h),
[ServiceCatalog](https://github.com/hotzenplotz5/vdr-plugin-mp3/blob/49603d937933598ff697e9c6db5b8ce408c02598/music-service-catalog.h),
[dispatch](https://github.com/hotzenplotz5/vdr-plugin-mp3/blob/49603d937933598ff697e9c6db5b8ce408c02598/mp3.c#L4395),
[EventBus](https://github.com/hotzenplotz5/vdr-plugin-mp3/blob/49603d937933598ff697e9c6db5b8ce408c02598/music-events.h).
Native UI reference: MP3-13.12 `622e53b0a2b2149b33eb99eaa529402a4ed6ec2e`
and album count `7142cf310b5c8e5afffeffee5c368a4778ba74d7`;
[track-count CI](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/46717505952)
15/15 jobs successful as observed on 2026-12-01. Real track-count hardware
acceptance remains separate.

| Requirement | Existing provider contract | Remaining work |
| --- | --- | --- |
| Discovery | MP3-Capabilities-v1; flags 1/2/4 for state/control/events, 8/16/32/64/128/256 for library/query/play/edit/artwork/scan | Probe optional native provider; distinguish absent and disabled library; do not activate from manifest |
| Playback | MP3-PlaybackState-v1: sequence, queue/library revision, track ID, position/duration, title/artist, selected/count, repeat/shuffle, scan | Album and richer metadata absent; position is last-change snapshot, not fresh clock |
| Controls | MP3-PlaybackControl-v1: play/pause/stop/next/previous, relative seek seconds, loop/shuffle | Main-thread only, active native control required; absolute seek not exposed |
| Events | MP3-Event-v1: state/track/queue/seek/scan/library; 64-slot event queue | Copy on main-thread callback; resnapshot after sequence gap or reconnect; backend-scoped SSE |
| Catalog | MP3-CatalogQuery-v1 / MP3-CatalogResult-v1: tracks, artists, albums, genres, playlists; 1–128 rows, offset, MORE/TRUNCATED | Native filtered albums added on MP3 master; capability bit 512, full group count and standalone regression; native CI revalidation passed (see below) |
| Album identity/count | Group rows carry title, source, albumArtist, count; group ID is zero for albums; SQL groups by source/album/effective album artist | Never use truncated display strings as identity. Preserve full provider identity, handle truncation explicitly; no second index |
| Cover | MP3-CatalogArtwork-v1 / MP3-CatalogArtworkResult-v1: async PNG <=512x512 by track ID | Native opt-in artwork candidate track ID added (capability 1024, request/result flag 64); use existing artwork service without path roundtrip. native CI passed; real-VDR online/local cover parity pending |
| Play | MP3-CatalogPlay-v1 / MP3-CatalogPlayResult-v1: track, album, playlist; replace/enqueue | Accepted is admission, not decode success; confirm actual playback events |
| Favorites/playlists | MP3-CatalogEdit-v1 / MP3-CatalogEditResult-v1: favorite, create, append by name, remove, rename, delete, move up/down | Use existing owner and result correlation; no second write store |
| Scan | MP3-CatalogScan-v1 incremental/full/cancel; scan state and library revision in events | Expose existing scan lifecycle; no second scanner or invented percentage |
| Queue | Count/selected/revision and replace/enqueue | No full queue query/reorder/remove service in v1 |
| Lyrics | Native implementation exists | No lyrics ABI in service.h; expose native owner via compatible versioned service if needed |
| Client audio | No audio transport in MP3 service ABI | Separate MUSIC.4; verify media-session gateway and provider-authorized track resolution |

Native structures require exact size; null is a service probe. Control and
catalog submissions require VDR main thread. Query/play/edit/artwork accept
one outstanding request per service worker; correlate by backend, service
kind and provider request ID (not globally unique). Copy borrowed rows and PNG
bytes before callbacks return; do not block HTTP or perform SQL/network I/O
on native callbacks. Existing busy/disabled/error results are not success.
Never blindly replay an uncertain mutation.

Architecture: MP3 owns catalog, metadata, native playback and scan. SuiteBridge
owns native integration, existing backend transport forwards results/events;
Suite Core owns authentication, backend access, API and MediaSessions.
No direct access to MP3 SQLite, no duplicate library, no new daemon, no
arbitrary source path from clients. See [ADR-0068](../../docs/adr/ADR-0068-optional-addons-and-source-packaging.md).
The [Teletext adapter](../../vdr-plugin-suite-bridge/suitebridge_teletext_adapter.cpp)
demonstrates optional VDR service discovery; MP3 needs asynchronous dispatch
and copied callbacks, not a blocking copy of the Teletext read path.
The existing typed SuiteBridge local control plane (`SuiteBridgeControlPlaneProtocol.h`)
uses AF_UNIX SOCK_SEQPACKET, a bounded external-plugin lane and a 131072-byte
maximum response payload. Use typed Music operations on this transport, not
another socket/server. Read-only snapshot first; marshal mutations and catalog
submissions onto VDR's main thread. Separate the native async result correlation
from HTTP request lifetime. Catalog row batches and PNG data may exceed one
response; evaluate the existing chunked presentation transport rather than
raising global bounds. Reuse change-feed/SSE lifecycle with Music-specific
sequencing, snapshot on initial load/reconnect/gap; no periodic client polling.
No new permission or activation framework.

## MUSIC.1 — native backend integration
First vertical: capabilities and authoritative state through existing bridge
and backend transport, then catalog query/result and events. Preserve native
standalone operation and Suite without provider. Test absent provider, disabled
library, thread affinity, delayed/busy results, callback lifetime, reconnect,
sequence gaps and bounded payloads. Add native ABI extensions only for proven
missing capabilities; do not change existing struct layouts.

## MUSIC.2 — public API v1
Backend-scoped library/artists/albums/tracks/search/artwork, favorites/playlists,
playback/queue, scan, lyrics and capability discovery. Reuse existing request
security, access policy, operations and SSE; API conventions from actual
production routes. No native paths in public IDs. Snapshot on initial load
and reconnection; local interpolation only from authoritative time anchor.
Prove route-to-provider-to-result production composition and negative cases.

## MUSIC.3 — web/PWA
Native MP3-13.12 is the visual/interaction reference. Cover browser: selected
album cover, name, artist and track count; artist-specific browsing, open tracks,
preserve focus on Back/Stop. Now Playing: rounded large cover, ambient background,
title/artist/album, elapsed/duration, progress; two equal rows of six capsule
buttons: previous, rewind, play/pause, stop, fast-forward, next; player, lyrics,
cover, music, repeat, shuffle. No oversized Play/Pause. Synchronized lyrics
highlight and unsynchronized manual navigation. Stop returns to previous
library context, never unnecessarily to Live TV. Keyboard/remote/touch/mouse,
existing i18n/theme/PWA registration. Compare against native behavior and
Kodi/Plex prior to UI acceptance; competitor parity not yet verified.

## MUSIC.4 — audio transport / MediaSessions
A: remote control of native VDR playback and shared authorized state.
B: independent client playback via existing MediaSession/streaming owners.
Verify direct play, Range, codecs, optional transcode, seek, gapless,
ReplayGain and concurrent independent clients. No coupling to native queue,
no new server if existing gateway suffices. Follow
[frontend playback integration contract](../../docs/development/frontend-playback-integration-contract.md).

## MUSIC.5 — other clients
Use common API for Samsung Tizen, Hisense VIDAA, Android and future clients.
Implement after shared API and web integration. No frontend-specific MP3 ABI.

## MUSIC.6 — package and acceptance
Separate optional Debian package; preserve manifest/implementation separation,
existing activation, MP3 dependency, removal without database deletion,
Noble/Resolute, investigate MLD. Isolated package tests, native and API/SSE/UI
regressions, production composition and separately recorded real hardware tests.
No automatic installation or core dependency.

**Evidence (2026-12-01):** MP3 provider extension
[`6ebfe9a`](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/6ebfe9a9559759619b03ed008a6ea7f40d589bd8)
adds `MP3_CAP_FILTERED_ALBUMS` (512) and accepts artist filters for album
queries without modifying ABI layouts. Standalone catalog job
[142910396953](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/46722212924/job/142910396953)
passed. Native job [142910396664](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/46722212924/job/142910396664)
failed at the former album-filter rejection assertion (service check 4).
Test-only follow-up [`1374958`](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/1374958cfa98de1f64d274d5c1eee9bb22b3bd1a)
retains rejection for unsupported artist-group filtering and adds actual native
positive/empty-result album queries, count assertion and new capability check.
Full native CI on the follow-up is not yet verified. No Music production bridge,
API, streaming, package or real-VDR acceptance yet.

### MUSIC.1 — first private read path (2026-12-01)

Read native MP3 capabilities and playback snapshot through the existing private
SuiteBridge control plane (typed empty-request MusicSnapshot operation 26).
The ABI mirror is limited to the two read-only services. No source path or
stream URL is forwarded. Existing external-plugin lane and Agent transport
are reused. State is a last-change snapshot, not a live clock; capability bits
are provider evidence, not actor grants. Added adapter and socket transport
regressions. Source implementation only; exact-head CI and runtime integration
pending. Catalog asynchronous dispatch, event/SSE wiring and API remain open.

### MUSIC.1 — private Music change subscription (2026-12-01)

Native `MP3-Event-v1` becomes a coalesced Music invalidation hint through the
existing private control-plane event worker (`MusicSubscribe`, operation 27).
The provider callback copies no paths or borrowed pointers, performs no I/O,
and retains only a pending flag. Initial and reconnect hints trigger snapshot
readback. Agent uses the existing event-stream transport; Music, status and
HbbTV subscriptions are isolated. Tests cover invalid event layout, routing,
reconnect and cross-domain isolation. Public backend-scoped SSE and API are
still open, and no new periodic status polling is introduced.

MP3 [`9e84f05`](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/9e84f05a35a3fad755007648c66959285196fd18)
adds an opt-in track ID for the native representative album cover. Existing
album query, identity tuple, title count, and artwork service are preserved;
legacy album row IDs remain zero. [Exact-head MP3 CI](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/46728314132)
not yet fully verified at documentation time.

### MUSIC.1 — native catalog query transport (2026-12-02)

MP3 native CI [46723199060](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/46723199060)
and [46728314132](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/46728314132)
passed 15/15 each. Actual native job 142932374981 confirms artist-filtered
full album counts and opt-in artwork track identity. SuiteBridge package
[46728854694](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46728854694)
passed 23/23 for 57cdf5d; Suite CI 46728854350 was cancelled at fast regression
(5/6 successful). Real-VDR Music integration remains unverified.

Private MusicCatalogQuery (operation 28) uses a bounded single asynchronous
slot, native main-thread submission, callback request-ID/kind correlation,
borrowed-row copy, deadline cleanup and existing socket response correlation.
A maximum 12 projected rows fits the unchanged frame bound even with maximum
field lengths. Exact source/album identities stay private, track paths and
native error strings are omitted. Existing external-plugin workers do not
wait on catalog SQL. Agent codec and socket tests cover paging flags, borrowed
row lifetime, wrong IDs, busy/deadline/invalid input and concurrent snapshot.
CI for the new implementation pending. Add-on runtime wiring, public API,
controls, artwork transfer and mutation families remain open.

### MUSIC.1 — playback control transport (2026-12-02)

Private operation 29 invokes MP3-PlaybackControl-v1 on MainThreadHook. Separate
bounded slot allows native playback control during an outstanding catalog query.
Typed action/argument, exact native accepted/inactive/invalid/wrong-thread status,
request deadline, no replay after uncertain timeout. Acceptance is not playback
confirmation; consume the existing events/snapshot. No independent client audio.
Socket regressions cover negative seek, invalid args, native inactive rejection,
and concurrent pending catalog. Catalog package build on 92f0a89 passed on
Resolute VDR 2.8.3 (job 143176127681); overall CI incomplete. New slice CI pending.

### MUSIC.1 — native catalog playback (2026-12-02)

Private operation 30 submits track/playlist ID or exact native album identity,
replace/enqueue, and correlates native play completion separately from catalog
reads and synchronous controls. Cover candidate ID is not album identity.
Returns native status and admitted track count, never treats admission as
successful decoding; use playback events/snapshot. No replay of uncertain
mutations. Previous playback-control Suite CI 46799777189 passed 6/6; actual
fast-regression log includes both local control-plane transport tests. Catalog
package CI 46797807495 passed 23/23. New native playback slice CI pending.

### MUSIC.1 — native artwork transport (2026-12-02)

Private operation 31 requests artwork by native track ID (including opt-in
album artwork candidate). Native provider owns rendering and cache. Borrowed
PNG copied once on callback, existing 8 MiB/512x512 provider bounds, 64 KiB
ordered chunks over same local socket with nonblocking accept-loop progress;
no enlarged shared frame or retained cache. Agent validates identity, offsets,
size/status and PNG header; only complete images returned. Zero bytes with
accepted status means no usable cover. Tests cover multi-frame binary fidelity,
borrowed lifetime, wrong identities, missing/duplicate frames, empty image and
truncated Agent stream; native image decoding not retested by synthetic fixture.
Prior playback commit f32632c: Suite CI 46802379054 6/6, package CI 46802378941
23/23, actual fast-regression log job 143191934730 passed both transport tests.
New artwork CI pending. No runtime activation or public API.

Artwork cold-render review: native music-replay-artwork.h at 9e84f05 contains
a five-second converter child deadline. Dedicated configurable seven-second
artwork request budget covers conversion plus handoff/transfer; does not
increase other control-plane timeouts. Agent socket regression delays first
cover frame beyond the ordinary fixture budget. Native timing remains to be
measured on real VDR. Explicit mutation deadline replies no longer imply
that a dispatched operation was never executed.

### MUSIC.1 — native library mutation and scan (2026-12-02)

Private operations 32/33 cover native favorite on/off, create/rename/delete
saved playlist, append by name, remove and move track up/down, and incremental/
full/cancel scan. Edit waits for matching native asynchronous completion; scan
returns native admission only. No raw error paths, duplicate database, scanner,
automatic mutation replay or new worker. Readback uses existing library revision,
scan state and music change hints. Independent slots. Tests cover typed argument
matrix, wrong edit callback identity, native failure, independent cancel while
edit pending, and Agent success/busy. Current artwork CI was still incomplete at
start of this slice. No public activation or API wiring yet.

### MUSIC.1 — private local add-on runtime composition (2026-12-02)

`addons/music/include/MusicRuntime.h` owns the internal facade over all existing
Music transport operations and typed schema-1 snapshot readback. The existing
BackendRuntimeContext composes it only for the configured loopback SuiteBridge
backend. No implicit connection, subscription, manifest activation or public
route. Status and HbbTV keep their current event stream instances. Explicit
Music lifecycle stops before owner destruction. Event hints have a separate
local revision; native sequence and revisions remain uint64, no clock invented.
Actual socket regression covers malformed/absent state and reconnect hints.
Remote Agent forwarding, Core authorization/activation integration, public
API/SSE, client playback and real-VDR acceptance remain open. No new grants,
worker or DB. Latest exact-head CI pending.

### MUSIC.2 — backend-scoped read API (2026-12-02)

First development GET routes under /api/v1/addons/music: capabilities and
playback. Same existing recordings.view backend-scoped read admission as
Image Gallery; no added grants. TestHttpServer dispatch and daemon owner
lookup use the selected backend, stored desired intent, existing optional
payload observation and local MusicRuntime. Disabled discovery never calls
provider. No runnable Music package/activation mutation yet. Typed JSON
projection avoids path exposure and JS uint64 loss; no fresh clock invented.
Actual socket facade tests and HTTP/security regression fixtures cover
positive and negative read paths. See API-v1.md. Exact-head CI pending;
audited partial OpenAPI promotion, catalog, artwork, mutations, SSE, remote
Agent and production activation remain open.

### MUSIC.2 — catalog collections and track search (2026-12-02)

Five GET collections through the existing Music read dispatch, strict bounded
parameters and native query/result. Provider capability negotiation enables
artist-filtered albums and opt-in representative artwork track ID. Public
projection includes native counts, MORE/TRUNCATED, track/playlist IDs as
decimal strings, valid UTF-8 display, never source/path. Exact album and
source-group identity resolution remains open; no cover ID-as-album shortcut.
Socket regression uses actual local transport with synthetic provider. Previous
read API package CI 46808087161 passed 23/23, Suite CI 46808087074 5/6:
fast-regression failed in check_recording_cache_failure_recovery.py line 16,
a Recording/Polling static anchor. Main's fix was merged before this slice.
Exact-head catalog CI pending; activation still inactive.

### MUSIC.2 — public native artwork (2026-12-02)

Add a backend-scoped artwork GET to the existing read admission and runtime
facade; use native track IDs and complete bounded PNG transfers only. The
HTTP regression covers binary body preservation and the transport regression
exercises the API against a native socket fixture, including truncated frames
and disabled admission. Exact album identity remains a separate unresolved
catalog contract, not the representative cover track ID. CI pending.

### MUSIC.2 — exact album expansion (2026-12-02)

Native MP3 [ce53b85](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/ce53b85e25c96a37497e807fc854fc183c192d61)
adds source aliases (capability 2048, flag 128) and indexed source-key
resolution in its existing catalog worker. Suite requests the opt-in alias
and returns a stable opaque albumId independently of artworkTrackId. Track
pagination decodes the identity to the exact native tuple, no path or
additional catalog/index. Legacy provider rows still browse; albumId is null.
Socket and bridge regressions cover duplicate title/artist, stable ID when
cover changes, exact source filter and invalid inputs. Playback mutation,
activation, remote forwarding and real-VDR acceptance remain open. CI pending.

### MUSIC.2 — native mutation routes (2026-12-02)

Public control/play/edit/scan POST routes use existing remote.control,
exact backend scope, Browser CSRF and protected mutation audit. Native
control/scan admission, queued play and completed catalog edits are reported
separately. No automatic replay, extra provider preflight or new permission.
MP3 [4b5a42e](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/4b5a42ee37e1f98cabd593209fd486b5509c70cb)
resolves exact album aliases in the existing native play worker. Socket,
HTTP and admission fixtures cover positive/negative paths. SSE, activation,
remote Agent and actual VDR acceptance remain open; CI pending.


### MUSIC.2 — shared SSE and administrator intent (2026-12-02)

Use existing serial change-feed publication for native Music hints and the
existing browser/device SSE channels. Device subscription is backend-scoped
recordings.view; reconnect/resync reads the authoritative state. No additional
provider polling. Music activation GET/POST delegates to existing audited
admin desired-state CAS, without synthetic runtime evidence. Metadata-only
package stays inactive; actual UI/runtime package remains MUSIC.3/6.
CI, remote Agent forwarding, lyrics/queue detail and real-VDR acceptance
remain open.

Socket regression CI #46816697776 identified a legacy newline assertion
applied to the exact binary typed catalog request. The test now compares
all bytes when an expected payload is provided, retaining the line-count
assertion for legacy text requests without an exact fixture. No production
protocol change. Final exact-head CI still required.

### MUSIC.2 — native queue pages (2026-12-02)

MP3 [462158d](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/462158d9529d482f86dc59d5070a4992e7e06284)
adds a caller-owned bounded queue page read from the existing play manager.
Suite uses existing local catalog operation 28, queue kind 6 and the same
main-thread dispatch slot. No new socket, worker, polling or queue store.
HTTP, socket and bridge fixtures cover paging, native revision and selected
position; actual native paused append fixture covers distinct catalog IDs.
Existing catalog wire format is unchanged for kinds 1–5. CI pending.

### MUSIC.2 — current-track lyrics (2026-12-02)

MP3 [bafab98](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/bafab98dacc9f00a926089e2ab8a5113ff1fa267)
adds an explicit current-catalog-track request to the existing native lyrics
Session and completion event. Suite's existing operation 28 kind 7 projects
bounded full lyric lines and pending/ready/current identity. Shared SSE
receives native lyrics event kind 7. No independent worker, file read,
provider lookup or polling. Native synthetic LRC and stale-request fixtures,
bridge and socket/API tests added. CI pending; actual web view and remote
Agent forwarding remain open.

### MUSIC.3 — shared web API client and refresh isolation (2026-12-02)

Exact preceding Suite head [1482efd](https://github.com/hotzenplotz5/vdr-suite/commit/1482efd98eed06f0dfb4485f4406664dc73031c4): [Suite CI 46826654606](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46826654606) 6/6 and [package CI 46826654695](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46826654695) 23/23. Native MP3 [dd8555c](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/dd8555c233c626d44a7a64966e032d4396db71ff) [CI 46826411386](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/46826411386) 15/15, including native queue revision and lyrics without OSD. Main cache changes merged before this slice.

The existing public-v1 JavaScript client now exposes scoped Music capability,
playback, catalog, artwork URL and native mutation calls. Opaque native IDs
remain strings; caller-supplied existing CSRF/correlation headers are preserved;
unknown command outcomes are not replayed. Contract regression is attached to
the existing frontend suite. MusicChanged explicitly produces no VDR snapshot
refresh, including mixed hints. No additional polling, permission, endpoint,
workflow or automatic activation. Shared-client symlink restored by aa147f0;
module-identity regression 108a41b passed with Suite CI 46832866806 (6/6).

### MUSIC.3 — first production navigation and native library view (2026-12-02)

Optional deferred Music module and shell tab use the existing capability read,
backend/session lifecycle, shared public client and shared browser SSE source.
Native album/artist/track/genre/playlist/favorite browsing, search, pagination,
focused cover, replace/enqueue, favorite mutation, native transport, queue and
current lyrics views; serial read owner preserves the last successful page on
transient failures and discards obsolete navigation responses. No client audio,
new permission, timer or replay of uncertain mutations. Display the reported
position anchor explicitly, not a fictional live clock. Initial DOM regression
covers native command dispatch, backend-filtered hints, failure retention,
Stop returns to library, and disposal. The existing administrator settings
card now calls the same Music activation GET/POST with revision/CSRF and
notifies the shell after confirmed intent changes. The explicit optional
stage-music-runtime target copies only the metadata and the Music JS asset;
full and frontend-only base replacements preserve an installed regular Music
asset. Isolated staging/preservation regressions are attached to existing
packaging tests. The shell regression exercises actual selection/mount, native
album expansion, transient capability failure, teardown and backend-change
fencing. Command errors remain visible after independent snapshot readback;
failed catalog reads can recover on the next music hint without polling. Full visual/remote parity, Debian package, PWA cache
integration and physical acceptance remain open. Exact-head CI pending.

### MUSIC.3 — native scan controls (2026-12-02)

The web module now exposes incremental, full and cancel requests when the
existing provider scan capability is advertised. The displayed scan state is
read from the native playback snapshot; the shared Music invalidation drives
readback, without polling, invented progress percentages or a second scanner.
The DOM fixture checks the three actual command bodies, CSRF, SSE state
readback and absence on an unsupported provider. Exact-head CI pending.

### MUSIC.3 — native playlist editing

The web library uses the existing `editMusic` contract for create, rename, delete, append, remove and reorder, retaining opaque IDs and the existing CSRF/refresh path. Catalog edit capability controls availability; no new API or database. DOM action fixture exercised with a V8 shim; full Node/CI acceptance remains to be verified.

### MUSIC.3 — capability-aligned web view

Native capability evidence now selects available catalog, queue, lyrics, artwork and control functions. No unsupported catalog request is sent by the player-only view. Timed lyrics mark the line at the last authoritative reported position, without inventing a continuously updated position. Targeted DOM fixture passed in V8 shim; full CI and UI parity remain open.

### MUSIC.4 B — independent source resolution (in progress)

- Native MP3 `eba6a684ccc6` and `a410618af561` implement opt-in exact indexed track lookup and configured local source evidence without starting native playback.
- SuiteBridge reuses private MusicCatalogQuery operation 28, kind 8, maps to native kind 6 and returns the bounded source/root-relative path only to the internal media owner. Old catalog, queue and lyrics layouts remain unchanged. Internal transport regressions added; CI pending.
- Next: existing MediaSession ownership and file-open/Range delivery, followed by browser playback and independent-session lifecycle tests. No browser audio readiness claim, no new public permission or service.

### MUSIC.4 B — fixed-length audio gateway (in progress)

The existing Media Gateway can deliver an internally registered `music-audio-direct` session with a single HTTP Range or a full GET. Reuse existing grant/route authorization and existing bounded stream writer. The pinned source is opened relative to the configured native root with no symlink traversal, read in bounded chunks and revoked by the owning runtime. The gateway and listener tests cover exact bytes, lengths, ranges, and revocation. No production session creation or UI capability is wired by this slice; next integrate creation, stop/reaping and browser admission with the existing Core owner. CI pending.

The common MediaSession issuer accepts the additive `music-track` resource. Its local runtime owns registered sources and stops/reaps each bundle using the existing repository. Tests cover two independent owners, actor/backend isolation and revoke cleanup. Production dispatch and exact-head CI still pending.

The production Music mutation dispatch now creates and ends `music-track` sessions using the same MediaSession issuer, repository, grant/cookie, gateway and lifecycle tick. Stops are actor/backend scoped and close the opened source without touching the native queue. Existing add-on disable revokes its sessions; actual byte reads sustain the existing grant clock. Tests cover two independent owners, exact source bytes, unauthorized stop, cleanup and invalid requests. CI and real-browser acceptance pending.

The optional Music view now offers explicit **Play here / Queue here** actions alongside unchanged native VDR actions. One browser-local HTMLAudioElement owns seek, play/pause and volume; the local queue expands native album/playlist pages, supports previous/next/stop and repeat. Replacements, disposal and late create responses retire the exact browser MediaSession. The production shell mount and common JS client tests cover real action-to-request flow and native control independence. No gapless, independent lyrics, shuffle, ReplayGain or transcoding acceptance claim. CI and real-browser decode acceptance pending.

The shared Public-v1 reference-client architecture check rejected the initial legacy audio URL. Music now uses the versioned `/api/v1/media/sessions/ID/music/audio` route and matching scoped cookie. The gateway recognizes only a registered Music source with its exact actor/backend owner; existing Device checks are unchanged. No legacy Music media alias. Existing Nginx cookie-path rewriting handles the public base path. Fresh exact-head CI pending.

MUSIC.4 B local player enhancement: separate current-track cover and metadata; local shuffle uses a Fisher-Yates permutation of the unplayed queue, retains current/history, restores insertion order for unplayed entries when disabled and avoids immediate repetition on a shuffled repeat cycle. No native control calls. Tests pending.

Native MP3 TRACK_AUDIO query capability 65536 is consumed through private kind 9 and the existing asynchronous CatalogQuery service. Validated gain/peak values and file byte length are returned with the common Music MediaSession; older provider capability snapshots continue using kind 8. No new authorization, database, scan or native player. CI pending.

ReplayGain local output: Off/Track/Album controls use the Web Audio gain node on the existing local HTMLAudioElement. Gain uses native millidecibel metadata, matching peak limiting, no boost without a valid matching peak and album-to-track fallback. No change to native VDR normalization. Browsers without Web Audio or older providers retain direct playback. Regression covers actual gain-node values; real decoder/output acceptance pending.

MUSIC.4 B optional Gapless transport: bounded full-track decode via Web Audio, two adjacent decoded PCM buffers scheduled on the same AudioContext clock at current.end, no crossfade or ended-event delay. One browser queue and owner; stop/seek/pause, volume, ReplayGain and cover follow the active buffer. Encoded reads are bounded at 48 MiB and per-track PCM at 96 MiB after decode; duration preflight and stereo limit. Unsupported formats, over-budget tracks and late next-buffer preparation fall back to ordinary direct playback or a non-gapless transition. Shuffled repeat wrap is deliberately not pre-scheduled. Physical decoder trimming, output continuity and resource acceptance remain open; no universal gapless guarantee. CI pending.

Gapless regression extends the real Music mount with a deterministic Web Audio clock, exact authorized byte responses, adjacent sample-derived schedule, seek rescheduling, suspend/resume, volume, cover advancement, no duplicate session for the staged successor, cleanup and oversized-source direct fallback. A missed successor uses the direct player for the next track instead of forcing an additional late decode. CI and real-browser audio-device acceptance pending.

### MUSIC.4 B — browser PCM evidence (2026-12-03)

- Direct streaming baseline `270cfc57b23f5878c44dca603693ad0aae2c3a55`: all six exact-head Suite workflows succeeded, including daemon build and package workflow. Real installed host acceptance remained open.
- Browser changes `feb946b6831b` / `5b31abe392d3` / `b93ed21e9b17` / `9ae85a66e7c0` implement local cover, shuffle, ReplayGain and optional two-buffer Gapless transport. Native gain metadata is supplied by MP3 `fde579f2f38d69c74836e77c26f778e2c520c38d` through Suite `5852057ee082` / `69fb122e3945`. The exact-head Suite frontend job [144209286398](https://github.com/hotzenplotz5/vdr-suite/actions/runs/47093743938/job/144209286398) passed, as did architecture/docs/make audit; other workflows were still running when recorded.
- Actual local Chromium 144.0.7559.96 offline audio test: the production helper from `9ae85a66e7c0085e2e9990734ffe86bf9dbf843e` (music.js blob `c3d93c8c9e7d746318409d3cd6c5cdaee512ea3b`, extracted source 5679 characters, FNV-1a `706ec042`) was reproduced and length/checksum verified because the disposable build container could not resolve GitHub DNS. ffmpeg generated two independent 100 ms, 48 kHz mono files per codec. Chromium decoded exactly 4800 + 4800 samples for WAV, FLAC, MP3, Opus and AAC/M4A; both tracks joined at output sample 6480. OfflineAudioContext rendered 20000 samples for each case with zero unexpected frames at 1e-6 tolerance, maximum error 1.82e-8, including applied ReplayGain and master volume. These are browser PCM-render results for the fixtures, not a physical DAC or real VDR/network test. The optional reproducer is `web/frontend/tests/test_music_gapless_pcm.py`; no new required CI gate or runtime dependency.
- Remaining MUSIC.4: real installed VDR + browser direct/gapless/seek and concurrency acceptance, codec/padding variation and optional transcoding; independent lyrics not implemented. Unsupported/oversized or late decoded successors fall back to direct playback. MUSIC.5 and MUSIC.6 remain separate.


## MUSIC.H — Media Home and global music playback (in progress)

- H0: inspected the existing Image Gallery Home composition, native Music catalog and playback lifecycle. Music remains an optional backend-scoped provider. The existing catalog protocol accepts genre filters only for tracks; grouped filters and server-side album sampling need native integration, not client-side full-library filtering. Native and local player commands remain separate.
- H2/H3 initial Home integration: bounded genre, favorite-track and playlist pages, independent failures and library-revision SSE invalidation; exact navigation and existing playback commands. Home placement is before images. Focused frontend regression extended; CI and real-browser acceptance pending.
- H1 random discovery, H2 grouped artist/album queries, H4 persistent local player, H5 real history remain open. No new library or grants.

- H4 implementation slice: extracted the existing local audio owner from the native Music view; app shell retains one owner and element across navigation, with a bottom player, full-view controls and queue toggle. Existing native view SSE closes on navigation; reset disposes local sessions. Production-composition regression extended; CI, cross-player arbitration and real-browser acceptance remain open.

- H1/H2 integration slice: MP3 `da52013c9bb1b2ac6fe8d97f038ef09a53524556` adds native grouped genre and bounded random album samples. Suite uses the existing typed catalog transport/API, capability evidence, session-scoped sample retention, exact album navigation and dynamic genre tabs; existing track-only genre browsing remains available on older providers. Socket/JS regressions extended; CI pending. No duplicate library, transport, permission or scanner.

- H5 persistence foundation: extend existing MediaSession repository in the shared Core database with a bounded confirmed-local-playback activity projection (100 distinct track identities per actor/backend). A session creation is not a listen; only explicit canonical owner observations are admitted, exact session scope is checked, and repeated or pruned observations do not change ordering. No catalog metadata or second database stored. API and frontend wiring pending. Existing media-session persistence regression extended.

- H5 native history metadata projection: MP3 `ce8d1645467b2693fdce91f981fb9d63c382fe27` on master adds exact metadata-only TRACK_HISTORY. Existing SuiteBridge typed catalog maps it without exposing a path or changing legacy requests. Native album identity is reused, not reconstructed from client metadata. Socket regressions extended; CI pending. Public history read/owner evidence wiring pending.

- H5 initial end-to-end local history: bounded existing-session persistence, exact native track/album metadata, authorized API and Home projection, actual direct/Gapless owner evidence; prefetch alone creates no history. Native shared playback is not attributed to an actor. Regression coverage extended; CI pending. Native actor-attributable history and cross-player arbitration remain open.

- MUSIC.H4 playback competition: the existing browser playback shell coordinates local music, explicit recording playback and Live-TV. Background preview and paused recording prewarm never claim music ownership; navigation remains independent. Existing owner cancellation retires pending sessions; automated regression added. Candidate CI and physical browser/device acceptance remain required.

- H5 direct re-entry and catalog contention: start local Home actions on the same persistent owner without navigation; serialize in-flight catalog/history calls across Home, queue expansion and Music view, skipping obsolete queued reads. Local track/album history is implemented, actor/backend scoped and explicitly labeled. Shared native VDR state provides no trustworthy actor-attributed history; no fabricated data or optional frequency ranking. Previous product candidate `84302d45074389b408fd1d09ef22485aeaad1c58` passed regular CI [47198327768](https://github.com/hotzenplotz5/vdr-suite/actions/runs/47198327768); experimental Noble/Resolute package workflow failed on external PPA retrieval. New candidate CI and physical acceptance remain open.

- 2026-12-05 real yaVDR feedback: activation, catalog, genre rails, artwork and native SuiteOSD TV playback confirmed by maintainer. Mobile direct audio failed with browser unsupported-source error; Home loading was slow and TV output briefly stuttered. Candidate addresses public-origin URL construction, optional rail ordering and viewport-deferred catalog work; no server timing or TV continuity proof yet. Physical acceptance remains open.

- 2026-12-05 maintainer requirement: all add-ons must preserve fast Home and uninterrupted TV output (ADR-0068). Real screenshot showed slow partial cover loading after position fix; native artwork has a single admission slot. Candidate limits Home artwork to one visible demand at a time, skips unchanged rail repaint and warm catalog refetch, and replaces repeated playback target buttons with a compact choice. This does not yet prove native throughput or cold cache reuse; real acceptance remains open.

- 2026-12-05 follow-up: real desktop Home showed Image above metrics and Music below metrics, because the dynamically injected Gallery CSS retained order 100. Align Music to 90 and Gallery to 100, test actual runtime styles, retain bounded previously loaded rails in the existing backend-scoped Home state and expose the loading/failure state. Real desktop/mobile visual and TV continuity acceptance still pending.

- 2026-12-05 native catalog transport: host evidence showed HTTP 503 for all Home metadata reads at 09:52–09:53, then 200 for the same reads at 09:56–09:57 with roughly twelve seconds for the sequence. Prefer the nonblocking MP3 read-only service pair from c034a40ea4d178cc34b1d3a8086e7ba334faa8e8 on the existing SuiteBridge socket worker; cancel exact expired reads, retain legacy compatibility and source/queue/lyrics/control paths. No extra worker, DB, periodic browser poll or deadline extension. Build and live evidence pending.

- 2026-12-05: maintainer confirms Music catalog populated but cover loading is still slow and primary Home cover latency regressed. Native Music read/cover waits were still synchronous inside the single HTTP listener. Reuse DeferredProviderRead and existing bounded backend foreground worker after authorization and actor history lookup; recheck current add-on/backend admission on completion. Coalesce read-only metadata snapshots within the native event revision; keep fresh playback/mutation snapshots. No new worker, database, or browser polling. Full CI, cold/warm Home measurements, persistent artwork reuse, and TV continuity remain open.

- 2026-12-05: physical retest still shows missing/incomplete Music covers after one minute despite the compact local-only preview and RAM cache. Remove the three main-thread handoffs on the external artwork path with optional direct services (MP3 f21825c8), advancing the existing query/render workers via the existing socket worker. Keep legacy fallback, bounded single admission and transfer, exact request cancellation. Regression covers PNG completion without a main-thread hook, timeout and next request. No daemon or frontend rebuild; live latency and persistent cache remain open.

- 2026-12-05: restore original native 512px Lanczos cover quality (MP3 3f9bc891); no size/quality reduction. Reuse existing scoped PWA artwork cache and validator on authorized Music capability/artwork responses (including deferred completions); warm hits do not traverse MP3. Disabled provider loses music proof, without changing recording grants or cache policy. Cache admission <=1 MiB, larger valid PNGs delivered unchanged. Cold direct transport, duplicate track aliases and real-host measurements remain to verify; no persistent native cache added.

- 2026-12-05: physical retest improved but still not fast enough; ten visible history cards represented only three album identities. Group identical visible artwork URLs in the existing single native read lane; history uses a common release image by exact native album identity, preferring a known catalog representative and keeping per-track playback/individual artwork fallback. No new HTTP route, cache, worker, reduced image size or native build. Regression exercises same-album coalescing and distinct release IDs with identical titles. Cold/warm host timing pending.

## 2026-12-05 — end-to-end Music load review

Baseline Suite 8d8924a5 / MP3 0fdb6f2d. Maintainer reports only partial improvement after repeated native, cache and dedup fixes. A green build is not real-host latency acceptance.

| Stage | Source-confirmed remaining issue | Disposition |
| --- | --- | --- |
| Home image admission | Browser cache hits wait behind different cold native covers | Remove browser serialization when SW owns Music network ordering; compatibility fallback for older/uncontrolled pages |
| Browser grant proof | Unrelated recording/EPG proof can suppress earlier valid Music proof with identical grants | Accept independent same-partition results; keep same-kind ordering and conflicting-grant fencing |
| Browser cache | Full reload creates a new random sample; unseen URLs are cold. Only canonical scoped <=1 MiB responses can be stored, larger PNGs remain unmodified | Measure actual hit/miss/size distribution; do not lower resolution or change discovery behavior silently |
| Home metadata | Fresh mount reads playback, albums, genres, favorites and playlists sequentially before history; SSE reconnects may force reads | Consolidate/read revisioned prepared discovery metadata; retain per-user history |
| History | readMusicApi resolves up to nine IDs with individual native catalog calls inside one foreground job | Batch exact metadata reads in existing catalog worker/protocol, preserving order and identity |
| SQLite | Random albums GROUP BY and ORDER BY RANDOM over full eligible catalog; representative artwork IDs resolved separately | Profile actual catalog, reuse revisioned prepared sample/album index if needed; no schema migration without review |
| Daemon | Shared foreground provider worker serializes cold native reads with core provider work; capacity four, not bulk artwork lane | Cache/prepare before request where possible; measure foreground queue and core interference |
| Capabilities | 5s snapshot burst cache also invalidated by music hints; unrelated playback events may cause metadata reads | Separate stable catalog revision/capability evidence from playback clock; retain existing lifecycle rules |
| Bridge | Existing accept loop may wait up to 100ms between direct submit/query/render/take phases | Measure and replace unnecessary completion polling using existing owner/wakeup pattern; no added periodic poller |
| MP3 | Cold or native RAM-hit request resolves track ID, reopens SQLite reader, checks paths and reads local/embedded source bytes. Exact-byte LRU only avoids repeat conversion | Prepare canonical full-quality cover identity/bytes once, reuse existing validated source and artwork owners; account for sidecar/embedded changes |
| Render | Separate FFmpeg process per uncached source; 512px Lanczos/lossless PNG fixed by maintainer | Reuse prepared 512px bytes, never reduce quality; prewarm independently of visible Home where feasible |
| Persistence | Native 32 MiB/64-entry render cache RAM-only; existing disk preview owner JPEG-specific | Evaluate extending existing artwork persistence to exact full-quality PNG; do not use JPEG preview conversion for Music |
| Errors | Missing source and transient busy/timeout can both appear as placeholder; no full-duration attribution in prior tests | Distinguish real missing artwork from transport/queue failures and collect cold/warm timing before acceptance |

This change addresses the first two confirmed problems together. Existing artwork diagnostics now include musicNetworkQueue timings. Remaining cold-path items must be addressed with measured evidence and reviewed native changes, not more blind UI fixes or timeout increases. No new auth restriction, no image-size/quality reduction, no production deployment. End-to-end acceptance remains open: first/last visible cover, warm reload, core Home regression, playback/TV continuity, missing-cover vs failure counts. A true cold test must distinguish browser cache from native render cache and prepared server bytes.

- Cold-path implementation: MP3 43e6971652ed18538c5c313cfef8b1b7b8778fef and private kind 11 use one ordered SQL IN query for history, preserving deleted-ID omission and existing actor scope. No new DB or public API. Older bridge/provider rejects only the optional batch and falls back; generic timeouts are not retried nine times. CI and actual cold measurements pending.

- Bridge cold-path correction: active direct catalog/artwork work no longer incurs the idle 100ms readiness cadence per stage (10ms while a direct job exists, unchanged idle and overall deadlines). Existing logs include total/submit/native/transfer ms and bytes. This reduces known handoff delay but does not remove source reads, image conversion or the need for durable prepared full-quality artwork. No new worker/poller; full event-driven readiness remains a possible follow-up if actual measurements justify it.

## MUSIC-PERF.0–12 — structural performance work (2026-12-05)

Continue on existing Suite work/music-addon and native MP3 master. Starting
heads: Suite b784ef6f3e8a0fb9aa869a651f58853cbcaf830b, MP3
43e6971652ed18538c5c313cfef8b1b7b8778fef. The preceding source audit is
an inventory, not evidence that performance is resolved.

| Phase | Objective | State |
| --- | --- | --- |
| MUSIC-PERF.0 | Trace cold/warm/concurrent requests across every layer; measure core Home regression | Source audit started; physical baseline open |
| MUSIC-PERF.1 | Compare native MP3/SuiteOSD, recordings, EPG, Image, existing Home artwork/cache and worker owners | In progress |
| MUSIC-PERF.2 | Canonical native source identity, source precedence, generation validation, no redundant reads/conversion | MP3 6587c097dd1370875d35a23034aa6a7c1c59b1a2 implements validated local-sidecar RAM reuse; embedded extension below; CI pending |
| MUSIC-PERF.3 | Durable prepared 512px Lanczos lossless PNGs, restart reuse, bounded cleanup, source/tag/scan invalidation, existing cache owner and storage | Partial: native local sidecar and embedded prepared PNG disk tier; online/scan/source projections open |
| MUSIC-PERF.4 | SQLite plans, random grouping, representative IDs, repeated prepares and revision-scoped projections; one native catalog | History batch and one prepared representative lookup per album page; remaining open |
| MUSIC-PERF.5 | Existing direct transport and backend workers; separate queue, acquisition, copy and transfer; remove unnecessary waits through existing wakeups | Partial; active cadence improved |
| MUSIC-PERF.6 | Compact revisioned Home discovery data, no repeated capability/catalog chains, independent actor history | Open; reads remain sequential |
| MUSIC-PERF.7 | Existing authorized browser cache, canonical identity, coalescing, no stale grants, browser load/decode/paint measurements | Partial; real measurements open |
| MUSIC-PERF.8 | Distinguish playback-only changes from catalog/scan invalidation; retain reconnect/gap correctness | Open |
| MUSIC-PERF.9 | Native/product visual parity, stable rails, responsive layout, compact controls, nonblocking independent loading | Web UI slices 9.1–9.8 implemented; 9.9 verification open |
| MUSIC-PERF.10 | Existing focused native, bridge, daemon, frontend, packaging and cross-addon regressions, exact-head CI | Open; no additional mandatory gates |
| MUSIC-PERF.11 | Physical cold/warm/concurrent acceptance, timings, TV/recording continuity and missing vs failed covers | Open; no numerical speedup claimed |
| MUSIC-PERF.12 | Both roadmaps/changelogs, compatible exact candidate, existing install/diagnostic contracts, maintainer acceptance | Open; no deployment or merge |

Measure first core Home paint/interaction, first Music rail, first/last visible
cover, hit/miss/duplicate counts and transferred bytes separately. Compare
fresh browser + empty prepared cache, fresh browser + warm prepared cache,
warm browser and native/daemon restart. Repeat with Music disabled/enabled,
playback/recording active and representative library sizes. Keep source
revision, dataset, browser and hardware consistent. Proposed engineering
targets, not new gates: core Home regression <=5%, warm-server covers <=500ms
and all visible <=1s, browser-cache hits <=200ms, Home metadata <=500ms,
zero native conversion on valid prepared hits and zero native requests on
valid browser hits; no TV/recording disruption. Report actual measurements,
failures and distribution, not estimates.

Retain AGENTS and ADR-0068, native ownership, 512px Lanczos lossless PNG,
existing worker and authorization contracts. No arbitrary delay, quality
reduction, extra database/library/daemon by default, new branch, rules,
permission, gate, production installation or merge. Green CI is not runtime
acceptance.

- Native candidate 31f331e01897d1602b16a6f208119f617cc8fb69 (includes 8141e182, ffd45d73, 05bb0d16): reuse representative SQLite statement per album page; persist validated full-quality local sidecar and embedded PNGs through the existing native --icache owner. Existing 512px Lanczos/lossless format; 256 MiB/2048 derived entries, worker-only atomic publication, no database or extra thread. Native restart/tag/source-precedence regressions added; full CI not yet confirmed. Online assignment preparation, scan prewarm and repeated catalog/source resolution remain open.
- MUSIC-PERF.7/9: progressive Home rail insertion now retains the existing DOM rails, image elements and focus instead of detaching all root children for every arriving catalog rail. Existing changed-rail repaint and content order remain. Regression extends the existing Music mount fixture; real browser timing pending.

- MUSIC-PERF.8 native classification: existing bridge MusicSubscribe accepts optional byte `2` to distinguish playback-only events. Initial/reconnect, native gaps, changed library revision and scan/library events remain broad; legacy subscribers receive unchanged generic hints. Native callback retains only coalesced classification. Core transport, metadata cache and Home integration remain open until the next product slice; CI pending.

- MUSIC-PERF.8 integration: native library revision/sequence classification passes through the existing optional subscription/SSE owner. Legacy empty subscription retains its generic hint; explicit protocol-mismatch fallback supports older bridges. Initial/reconnect, gaps and scan/library changes are broad. Existing `music` SSE domain remains with `musicPlayback`/`musicCatalog` marker; Home skips playback-only hints and broad hints force authoritative refresh (catalog wins on coalescing). Metadata burst snapshots survive playback-only hints; playback/mutations remain fresh. Existing native/socket/change-feed/frontend fixtures extended, CI pending. No new worker, polling or authorization.

## MUSIC-PERF.5 — real local playback source deadline (2026-12-09)
- Real yaVDR socket test: normal catalog returned track 4890 in 10.5 ms; TrackSource and TrackAudio returned DeadlineExpired at 1002.0 and 1002.3 ms. Both exact kinds previously required MainThreadHook; normal reads could use the existing direct path. Candidate MP3 `fb81421f5b0bf5ea3309e0cc6c6725266034ab49` offers a separate direct source submit with the configured non-mount root snapshot. SuiteBridge now opts into it, retains existing bounded worker/deadline, exact result identity and legacy fallback. Existing control-plane test includes source, ReplayGain, cancellation and old provider. Main already contains the previous music integration; synchronize the existing work/music-addon branch without merging back. CI and physical playback pending; do not claim the measured timeout is repaired until retested.

- 2026-12-09 real yaVDR acceptance: paired MP3 fb81421 and SuiteBridge e6875ea built/installed against VDR ABI 14, local SuiteBridge control-plane regression passed, VDR and daemon active. Exact track 4890: TrackSource 10.6 ms and TrackAudio 10.5 ms, both Result=0 Reply=900 CatalogStatus=0 Rows=1 LocalSource=True, versus previous DeadlineExpired at 1002.0/1002.3 ms. This confirms the tested native source lookup deadline is resolved, not full browser playback, actual ReplayGain tag presence, concurrent workload or full MUSIC-PERF acceptance. MP3 CI 48280583404 completed success; Suite exact-head hosted CI not observed. Browser playback and native playback continuity remain open.

## MUSIC-PERF.9 — Web Music library and persistent player (2026-12-09)
- Maintainer screenshot confirms actual browser playback after the direct source fix (19 seconds into a 2:43 track). Browser/library presentation remained dated. Responsive album grid, per-card artwork placeholders, album detail header, explicit available local/TV actions, structured tracks, active navigation, page labels and compact persistent player. Existing bounded 12-row catalog and artwork worker lanes retained. No playback engine/API changes. Regression fixture extended; browser/mobile visual verification open.

- MUSIC-PERF.9.2: structured artist cards and dedicated artist discography header with exact native artist/genre filtering, count and active navigation. Retains the 12-item paging, lazy album artwork and exact album expansion; back navigation restores the previous filtered page. Artist initials are a local presentation placeholder, not a new artwork source. No playback/API/native changes. Existing mount regression extends global and genre-specific artist navigation, paging and return; real browser acceptance remains open. Spotify/Plexamp-style artist-to-release browsing is the visual reference; competitor runtime behavior not tested.

- MUSIC-PERF.9.3: album details now expose a continuous numbered track list, separate tabular durations and existing per-track playback/queue/edit actions; responsive layout preserves available controls. Displayed numbers are positions within the native exact-album result, not ID3 track/disc tags (these were not consumed in 9.3; see correction in 9.8). Paging continues the numbering and retains exact album identity. No API, transport or playback-owner changes. Browser visual acceptance remains open.

- MUSIC-PERF.9.4: existing persistent browser playback owner now presents the local queue as a responsive structured drawer (desktop Music view beside the library, narrow layouts and other modules within the player). Current item, title, artist, duration and bounded 12-item local paging; closing the drawer only changes presentation, and selecting a row uses the existing playback action. Native TV queue remains separate. No second queue, player, API, polling, or artwork requests. Production mount regression includes paging, selection, close/focus, continuity across modules, and desktop CSS composition. Spotify/Plexamp-style queue access is the visual reference; competitor behavior and physical browser layout remain unverified.

- MUSIC-PERF.9.5: large local Now Playing presentation uses the exact persistent browser audio/cover/queue and transport controls (no reparent, additional media request, artwork fetch or playback owner). Toggle, Escape and return-to-miniplayer preserve the active local session. TV lyrics retain the native current-track API and event-driven position anchor, now styled alongside larger cover and controls; old lyrics are cleared on observed track change. Local lyrics explicitly remain unavailable under the existing native-only current-track contract, not fabricated from TV state. Responsive CSS and existing production mount regression extended; real browser visual acceptance and independent local lyrics remain open.

- MUSIC-PERF.9.6: visible favorite toggles use confirmed native catalog state; responsive playlist cards and a contextual create/rename/append editor replace the shared name field. Existing playlists are read only on explicit append intent, in bounded 12-row pages using the existing catalog lane; selection fills the existing name-based append contract. Mutation feedback remains visible during library browsing; failed edits retain the editor for explicit user action, navigation cancels stale choice results. Existing playlist move/remove/delete and local/TV playback actions remain. No new API, storage, permissions, polling or playback owner. Existing production mount fixture extended; real browser acceptance open.

- MUSIC-PERF.9.7: compact persistent Music player shows the track title without a repeated device prefix, retains its artwork slot even when no cover is available, and opens Now Playing directly from cover or fallback. Direct native audio controls and existing Gapless controls share the same grid slot in compact/expanded layouts; accessible transport labels remain on the existing owner. Mobile touch targets enlarged. Navigation, queue, options, pause, seek and retirement retain existing paths; no second audio owner, requests or polling. Spotify's documented bottom Now Playing entry, standard play/pause/skip and queue access (https://support.spotify.com/ag/article/now-playing/ and https://support.spotify.com/pg/article/play-queue/) are comparison points; no competitor runtime test. Existing production composition tests extended; real browser visual and physical playback acceptance remain open.

- MUSIC-PERF.9.8: responsive library layout now follows the available container width, including desktop with the queue drawer, rather than only the viewport. Two-column album grid on narrow screens, wrapping long titles and playlist names, larger touch targets, narrow player controls and mobile safe-area padding. Album rows consume the existing native track `number`, `disc` and `year` fields (MusicReadApi.h); absent/zero track numbers use the explicitly labeled list position. No sorting, catalog queries, player or API changes. Existing mount regression covers native tags, missing tags, and CSS wiring; actual tablet/mobile/browser layout remains unverified. Local lyrics remain outside the native-only lyrics contract.

### MUSIC-PERF.9.9 — Web UI acceptance evidence

Product candidate: `b13341f37bd1bd8b70eb9e497b016cc46e1b4ed5`. This is a checklist for the existing acceptance process, not a new gate or a claim of full MUSIC-PERF completion.

| Area | Source/fixture evidence | Actual browser/VDR acceptance still needed |
| --- | --- | --- |
| Album/artist navigation | Native bounded pages, exact album ID, genre/artist filters, back navigation, lazy artwork | Browse large library, long names, missing covers, warm return |
| Album metadata | Native disc/number/year and labeled positional fallback, no reordering | Multi-disc release and untagged tracks |
| Local playback | Existing production shell mount, persistent audio element, queue selection, full/compact view, retirement | Audible direct playback, seek, pause, volume, Gapless transition and fallback |
| Native TV | Existing controls, current-track lyrics and SSE | Confirm TV playback and lyrics; no local lyrics claim |
| Favorites/playlists | Existing edit API, CSRF, readback, failure retention | Edit a disposable playlist, reorder/remove, confirmed favorites |
| Responsive | Injected stylesheet and shell CSS assertions | Desktop with queue, tablet portrait/landscape, 320–420px phone; no horizontal clipping or hidden controls |
| Home / other media | Existing owner and bounded catalog/artwork paths, no new requests from presentation toggles | Cold/warm Home timings, playback continuity, recording/Live TV ownership and concurrent load |

`test_music_mount.js`: 404 assertions executed successfully in V8 with Node/DOM fixture shims on the product candidate. Native Node execution, full frontend regression, hosted CI and real-browser acceptance are **NOT_VERIFIED**. The existing `make test-addon-music-frontend` runs the Music public-v1 client and mount tests; the existing CI frontend job invokes `make test-ci-frontend`. These are existing checks, not added test targets. Regular VDR-Suite CI triggers on pull requests and pushes to main; a branch-only push is not that trigger. No PR transition or merge performed. Independent browser lyrics remain unsupported by the current native-only endpoint. No overall speedup or physical Gapless guarantee is claimed; MUSIC-PERF.10–12 and other open performance items retain their existing scope.

### MUSIC-PERF.9.9 follow-up — actual desktop feedback (2026-12-10)
- Main album overview: square cover frames, ten columns at available width >=1280px, equal-height cards and automatic append using the existing bounded 12-row native catalog lane. Older browsers have a Load more fallback. Alternate album/title, artist and track-count sorting explicitly reads the entire selected metadata collection in bounded pages before displaying globally ordered results, 100 rows per render batch; no eager artwork or Home requests. Default native album order uses the existing MP3 SQL album COLLATE NOCASE ordering. Album year is not in the group projection; year sorting not offered until supported by the native contract. Existing artist/genre navigation remains unchanged in this slice. Physical layout and large-library sorting latency require acceptance; native sorting is preferable for future performance. No daemon/API or playback-owner changes.
- Album grid/list switch changes CSS presentation only, retaining the already mounted cards, sorted data, artwork demand and native playback actions. Compact inline Here/TV/more action row, responsive list with square thumbnails. Mount regression verifies no additional catalog requests when changing view.

- Desktop feedback follow-up: artist view uses a filterable scrollable left list and selected discography to the right; all artist and genre metadata pages and selected artist albums are read through the existing bounded native lane, no explicit page controls. Genre tiles use self-contained locally generated vector motifs (not photographic mockup assets), no external image requests. Global track list uses compact aligned metadata columns and continuous loading; album/playlist order and existing play/edit actions unchanged. Browser layout, artwork style and large-library latency require real acceptance. No native API or player change.

- Actual artist-view feedback: compact list rows with right-aligned native track counts, smaller artist header, actual album count, larger square discography covers (190px minimum card width on desktop), full album titles, no repeated artist subtitle. Changes are scoped to artist view; full library ten-column grid and genre design remain unchanged. Production mount assertions extended; real browser visual validation open.

- Approved artist-discography three-pane refinement: existing artist list, album covers in a dedicated scrollable column, complete selected album track list beside it. First album is previewed automatically; hover/focus previews with a short debounce, click pins until another click or explicit unlock. Exact opaque album identity, native bounded 12-row reads on the existing serialized catalog lane, stale-selection token and bounded view-local eight-album cache. Track playback reuses the existing local/native owner and actions; no extra audio element, API, polling, or external image request. Narrow layouts stack album and track panes. Genre and top-level album views unchanged. Actual browser layout and playback require acceptance; production mount fixture covers selection/pin/unlock, full native pages and action dispatch.

- Follow-up verification: wrapper-aware artist/lyrics CSS selectors, hover over the album card, and delayed-result regression ensure a previous album read cannot replace the currently pinned album. Existing production mount fixture passed in V8 with Node/DOM shims; native Node, CI and browser layout unverified.

</details>
