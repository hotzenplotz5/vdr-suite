# SuiteBridge independently of the VDR-Suite daemon

The SuiteBridge VDR plugin can be compiled and staged by itself. No VDR-Suite daemon executable, database, or Backend-Agent process is required to **build** this plugin. Its source tree uses a shared C++ header from `../core/agent/include`, so the **full repository source checkout** is still required.

Prerequisites: the target VDR's `vdr-dev`/headers, a working `vdr.pc` pkg-config definition, GNU Make, g++, and the plugin's actual transitive build requirements. Always build against the VDR API of the target machine/distribution. Do not copy one distro's plugin binary to another VDR ABI.

## Direct build (no root)

From the repository root:

```sh
make -C vdr-plugin-suite-bridge
make -C vdr-plugin-suite-bridge check-build
```

Stage without touching the running VDR:

```sh
stage="$(mktemp -d)"
make -C vdr-plugin-suite-bridge install DESTDIR="$stage"
find "$stage" -type f -name 'libvdr-suitebridge.so.*' -print
```

The destination is derived from the installed VDR's `pkg-config --variable=libdir vdr` and `pkg-config --variable=apiversion vdr`. The stage is disposable; don't run `make install` without `DESTDIR` when merely testing.

## Only the plugin Debian binary package (no daemon build)

On a Debian/Ubuntu build environment with the appropriate build dependencies installed, at the repository root:

```sh
dpkg-buildpackage -B -Pplugin-only -us -uc
```

`plugin-only` is a Debian build profile. It excludes the daemon and Backend-Agent binary packages and skips all of their build and install Make targets. The plugin binary package does not depend on the VDR-Suite daemon; it does depend on the compatible VDR ABI.

For a normal combined packaging build, omit `-Pplugin-only`. A Launchpad PPA source upload normally builds the default profile, producing the packages independently installable through APT; a plugin-only PPA source recipe is a separate future option.

## Native VDR video-root discovery

The optional read-only `PLUG suitebridge VPATH 1` command returns
VDR's own `cVideoDirectory::Name()` (SVDRP reply 900, single absolute
normalized path). No startup override, write action or config-file parsing
is performed by this command. Unsupported schemas return 504; an invalid
VDR root returns 451. Older plugin builds simply lack this command.

The daemon probes only its matching SuiteBridge backend when no explicit
per-backend root policy is supplied. A valid response becomes an authoritative
mutation root with cross-root checks. An invalid successful response disables
writes; an old/offline plugin preserves Ubuntu's legacy default. For MLD,
configure `VDR_SUITE_RECORDING_VIDEO_ROOTS` explicitly until the new bridge
is deployed and the native endpoint verified. MLD recipe and real host validation
remain separate.

## Tests and safeguards

### HbbTV presentation batch read

The local SuiteBridge control-plane HBBPRES command supports an optional
`BATCH 2 <session> <revision> <offset> <maximum-bytes>` read. It reuses the
existing vdr-plugin-web Presentation-v2 provider ABI and combines at most two
49,152-byte provider chunks into one binary `HBP1` response. The response
remains below the existing 128 KiB local-control payload limit and avoids
base64 expansion. META/CHUNK remain unchanged for older plugin builds and the
SVDRP compatibility path. The daemon falls back to the existing CHUNK reads
only when the optional BATCH verb is explicitly unsupported.


## Live VDR recording margins (read-only)

The existing private NTCREATE EXEC request optionally accepts a trailing
`aux <hex>` pair for opaque plugin metadata. Empty AUX keeps the original wire
format. The callback appends the existing managed correlation marker and the
Core verifies plugin bytes separately on readback. Older receivers reject the
extended request rather than silently dropping metadata. No second writer.

`PLUG suitebridge NTCREATE MARGINS 1` reads the running VDR's
`Setup.MarginStart` and `Setup.MarginStop` values, which are also
persisted in its `setup.conf`. The typed reply includes the plugin's
provider instance epoch and generation/revision; the daemon validates
these before constructing new native EPG timers or inactive epgsearch
SearchTimers. Unknown, stale or invalid replies are not replaced with
hard-coded margins. This feature requires a rebuilt SuiteBridge plugin
and daemon. No real VDR installation or timer creation was performed
while preparing this source change.


```sh
python3 -m unittest discover -s tools -p 'test_packaging_*.py'
python3 tools/check_packaging_tracked_artifacts.py
```

`debian/rules` must be executable (mode 100755). Build artifacts are ignored by Git, but previously tracked artifacts remain tracked: the audit checks this and never removes any files. Do not run a package build, upload, or installation on production yaVDR until clean-root build and upgrade tests have passed.

## Private transport directories in the plugin package

Debian packaging of the independent plugin now additionally contains `/usr/lib/tmpfiles.d/vdr-suite-live.conf`. Its purpose is to provision VDR-owned, mode 0700 transport subdirectories under `/run/vdr` for Live-TV/HbbTV. The plugin-only Debian build profile stages this file from `packaging/systemd/vdr-suite-live.conf` without building the daemon; the plain `make -C vdr-plugin-suite-bridge install DESTDIR=...` path still stages the plugin library only. Do not run `systemd-tmpfiles --create` or change the live VDR service during package acceptance. Fresh-install execution of the tmpfiles lifecycle remains unvalidated pending isolated installation tests.

## Native status change hints (PERF-E2E.3)

The native Recording handler state is observed in the existing MainThreadHook
using VDR's recording read-lock ordering and bounded one-millisecond read-lock
acquisition. A changed serial increments the independent optional
`handler_change` SNAP counter and uses the existing StatusSubscribe hint.
Schema-4 `total` keeps its legacy sum so older parsers remain compatible.
The counter signals queue/lifecycle changes, not successful cut completion.
The Core must confirm any result using its existing exact native readback.

Private local control operation 25 (StatusSubscribe) has no request payload.
Acknowledgement and change hints use reply 900 with `status-changed-v1`.
It shares the existing event dispatcher, not the HbbTV presentation contract.
Native callbacks increment their existing counters and set one atomic dirty bit.
MainThreadHook transfers it with try-lock; a contended dispatcher retains the
bit for the next native main-thread hook. Socket writes remain in the control
plane, never in callbacks or the hook. The full SNAP is still authoritative;
subscription/reconnect triggers a readback, and old/remote plugins retain the
existing health cadence and backoff. No native mutation operation changed.


## Public API v1 F5 – live Timer DELETE with recording stop

SuiteBridge reuses the VDR 2.8.x `cRecordControls::Stop(timer)` path before
removing a fingerprint-matched actively recording Timer under the existing
native timer write lock, following VDR's own DELT behavior. The normal
native DELETE operation remains responsible for actor/Backend/Agent fences,
idempotency, no blind retry and authoritative absence readback. Pending
Timers and unrelated native flag changes remain excluded. The real VDR
stop/readback requires a separate operator-authorized test with a disposable
recording; no such live write is implied by a successful build.


### Private native editing ledger readback

The existing private NCUT and NMARKS SVDRP families support LOOKUP with the
same typed request fields as EXEC. The verb itself is not part of the canonical
request identity. LOOKUP returns only an exact terminal entry in the existing
in-memory provider-epoch ledger. Missing, stale, conflicting and in-progress
entries report outcome_unknown, not rejection. LOOKUP never reserves a ledger
slot or calls the VDR mutation callback. The public SVDRP help and the existing
CAP/EXEC contracts are unchanged. Independent plugin tests exercise these
boundaries. A VDR restart loses the in-memory ledger; no result is inferred.

## Optional MP3 provider snapshot (MUSIC.1)

The private typed local control plane supports MusicSnapshot (operation 26,
empty request). Only native MP3 capability discovery and in-memory playback
state are read; absence is provider-unavailable. State and library availability
are distinct; filename/stream URL never leaves the adapter. No provider
link dependency, new socket, catalog I/O or public route is introduced.
The existing control-plane plugin/Agent tests exercise the adapter and wire
operation. Full runtime and SSE integration remain pending.

MusicSubscribe (operation 27) adds a private, coalesced Music change hint to
the existing control-plane event worker. The MP3-Event-v1 callback retains
only an atomic pending flag; MainThreadHook hands it off without waiting.
Initial/reconnect hints instruct consumers to read the authoritative snapshot.
No polling, public SSE route or new listener is introduced. Existing status
and HbbTV event domains remain isolated.

MusicCatalogQuery (operation 28) keeps a single pending private socket request
until the native MP3 result arrives. MainThreadHook submits on the required
VDR thread; the result callback copies at most 12 borrowed rows into the
slot. The existing accept worker returns the correlated page, handles the
request deadline and closes the socket; no service lane waits for native SQL.
The private binary page uses length-prefixed exact source/album identities
and omits the native path and error text. Twelve rows guarantee that even
maximum-length projected fields fit the existing 128 KiB frame; callers page
using the native MORE flag. No public API or runtime activation is added.

MusicPlaybackControl (29) uses its own single pending native main-thread slot,
independent of an outstanding catalog query. Supports play/resume, pause,
stop, next/previous, relative seek and explicit loop/shuffle. Native result
is not decoder confirmation. No fallback/replay on timeout. Existing music
change hints and snapshot remain the authoritative playback observations.

MusicCatalogPlay (30) passes a positive track/playlist ID or exact native
source/album/albumArtist tuple (album ID zero), replace or enqueue. Native
query admission is not completion; the socket response waits for the matching
MP3-CatalogPlayResult-v1 callback, independently of catalog and playback
control slots. Returns native status and admitted track count, not decoder
success. Timeout after dispatch is uncertain; no automatic replay. Observe
actual playback via existing music hints/snapshot. No native paths in errors.

MusicCatalogArtwork (31) takes a native positive track ID, copies the native
borrowed PNG on the main-thread completion callback (native 512x512 and
8 MiB bound), and streams it over the original request socket in ordered
64 KiB binary chunks with total length/offset/identity/status. The existing
accept poll loop makes nonblocking one-frame progress alongside other
requests. At most one native request and one transfer are live; no persistent
cover cache, transcoder, path input or larger shared frame. Empty successful
image is distinct from failure; partial/mismatched transfers never publish a
partial result. The separate configurable artwork operation deadline defaults
to seven seconds (native converter child deadline is five seconds plus query,
main-thread handoff and transfer). Other operation deadlines are unchanged.

MusicCatalogEdit (32) mirrors native favorite and named/saved playlist edits
with a separate asynchronous result slot. No SQL or copied database, raw
provider error, automatic replay or early success. Completion is native
edit status; existing library revision/events provide readback. MusicCatalogScan
(33) submits incremental/full/cancel through the native scan service on
MainThreadHook; accepted means request admission, not scan completion.
The existing scan snapshot/events report progress/state. Slots are independent
of pending catalog reads, artwork, play and each other; no new worker thread.

MusicCatalogQuery also carries the opt-in native album source alias flag
(128, capability 2048) in the existing v1 fields. Album rows may expose
an opaque source alias; exact track expansion sends it with the original
album and effective artist. The bridge preserves native flags and identity
without exposing the private cover path or changing any frame/ABI layout.

MusicCatalogPlay supports optional native AlbumAlias kind 4 (capability
4096), with the provider's source alias and exact album/artist instead of
a source path. Existing queue worker and ABI layout remain unchanged.

MusicCatalogQuery kind 6 delegates bounded queue-page reads to native
MP3-QueuePage-v1 (MP3 462158d). Existing main-thread catalog slot and
socket are reused. Only this kind adds queueRevision, selected and total
to the page header; native row position is encoded as number. No paths.

MusicCatalogQuery kind 7 delegates current-track lyrics to native
MP3-LyricsPage-v1 (MP3 bafab98); same catalog slot and socket. It carries
full bounded lines, current track ID, worker revision/state and lyric kind.
Native event kind 7 is accepted by the existing Music hint path.

MusicCatalogQuery private kind 8 maps to native TRACK_BY_ID kind 6 (MP3 a410618). It returns only exact configured-source evidence for the requested ID; ordinary catalog responses retain their previous layout and omit native paths. The local socket tests cover native dispatch, reply identity and malformed paths. No public media capability is activated.


Development MUSIC.H: the existing MP3 catalog ABI and SuiteBridge transport pass optional genre filters for grouped artist/album queries and the request-only random album sample flag without changing struct or wire layout. Capability bits originate from the native provider; the control-plane and Core socket regressions cover the additive query path.

MUSIC.H5 metadata-only TrackHistory maps private kind 10 to native kind 8, preserves exact native album alias, and rejects raw paths. Existing control-plane regression covers the real request and callback path; provider commit ce8d1645467b2693fdce91f981fb9d63c382fe27.

MUSIC history batch: private kind 11 carries up to 12 ordered exact track IDs; the optional MP3-CatalogHistoryReadSubmit-v1 service shares direct take/cancel and the existing catalog slot. Native kind 9 returns metadata-only rows in order, deleted IDs omitted. No public API shape change; older bridge/provider combinations retain individual history reads. Native MP3 prerequisite 43e6971652ed18538c5c313cfef8b1b7b8778fef. Socket regression covers order, missing identity and no duplicate request IDs. CI and host latency acceptance pending.

Direct Music catalog/artwork requests use the existing accept-loop readiness interval of 10ms while an actual direct job is pending (100ms idle unchanged); no additional worker or poll loop. Direct artwork transfer logs now include total, submit, native, transfer milliseconds and byte count in the existing request log. No source path, title or credentials are logged. This is a bounded readiness optimization, not a fully event-driven native completion mechanism. Physical latency acceptance pending.

## MUSIC-PERF.8 — opt-in typed music hints

MusicSubscribe still accepts an empty request and emits the same generic v1 hint to legacy consumers. An opt-in single byte `2` permits a distinct playback-only hint; first/reconnect, native sequence gaps, scan/library events and changed library revisions remain broad. No borrowed state, new socket, worker or poll. Existing control-plane regression extended; daemon opt-in and SSE propagation are subsequent integration work.

The daemon now opts into detailed music hints, with empty-subscription fallback after an explicit legacy frame rejection. Existing `music` SSE domain remains; playback-only and broad catalog markers are carried separately. CI pending.

## Independent Live-TV private request contract (MLD.8.1)

Existing NLIVE OPEN schema 1 and the three-field local-control LiveOpen
keep local-view semantics. Schema 2 adds an explicit independent request
(`OPEN 2 <lease> <channel> <epoch> independent`); the existing local-control
operation carries a fourth field, `independent`. Old plugins reject these
shapes. There is no downgrade to schema 1.

## Background receiver (MLD.8.2)

Independent OPEN and STATUS report `mode=independent`. The same lease
cannot change modes. The receiver runs at TRANSFERPRIORITY minus one.
First share a compatible tuned multiplex without switching. Only then try
an idle non-primary, non-actual device with VDR's MaySwitchTransponder
permission, no replay, receiver, occupation or detach requirement.
This implementation covers clear channels without assigned CAMs.
Unavailable requests use the existing receiver-unavailable response.
The writer releases its receiver on terminal exit. CLOSE joins the writer
and cleans up the socket. Failed startup also releases any attachment.

Run `make test-phase65-live-ts-transport-buffer` from the repository root.
The fake devices cover selection and attachment failures. VDR exposes no
atomic reservation between the last check and background tuning. Verify
concurrent local zaps, recording starts and actual TS output on hardware.
Web and Device clients still use local mode pending their activation steps.

## Live receiver orphan cleanup (LIVE-PERF.2 follow-up)

Host logs on 2026-12-05 showed competing channel switches on the VDR main
thread and live-control thread, a native "Kanal nicht verfügbar!" response,
and a remaining live socket without an FFmpeg process. The socket alone does
not prove an attached receiver or the cause of the native switch failure.
The existing writer now recognizes a disconnected consumer without waiting
for another TS packet, retains a bounded 30-second reconnect/start window,
and marks prolonged consumer absence terminal. Before OPEN, the existing
session owner stops and erases terminal/preempted sessions; active consumers
are not evicted. CLOSE serializes receiver detachment with OPEN. The native
channel-switch path, live priority, public error code and daemon remain
unchanged. Attach failures log the precise failed step. The existing live TS
transport regression covers peer disconnect and the reconnect/expiry window.
Real VDR receiver/channel-switch acceptance remains pending.

## LIVE-PERF.4 follow-up — bounded TS socket batching

Real SD sessions on 2026-12-06 all stopped growing their non-consuming
probe prefix at exactly 13160 bytes (70 TS packets), despite waiting 1.4 s.
An isolated Linux socketpair with the default 212992-byte SO_SNDBUF and
POLLOUT before each 188-byte send reproduced precisely 70 packets. This
is a transport bottleneck, not proof of which codec parameter was missing.
The existing writer now sends already available replay packets in bounded
64-packet batches (no wait to fill a batch), tries nonblocking send first,
and polls only on EAGAIN. Cursor advances only after successful full batch
transfer. PAT/PMT, reconnect start, existing 512-packet work cap, 5 MiB
buffers, backpressure/terminal handling and one consumer are unchanged.
Regression covers ring wrap, incomplete batch, overrun, byte-exact peek and
subsequent read of 512 packets without prior consuming reads, plus existing
backpressure/disconnect tests. No daemon or Music changes. Real SD VAAPI
eligibility after this fix remains to be verified.

OSD.16 native replay evidence: private control operation 34 consumes an exact
one-shot sample previously copied through the local native VDR Service
`SuiteBridge-NativeReplayEvidence-v1`. The control caller cannot publish it.
The sample binds Device, backend, public and native Recording identities,
operation, observed position/duration and both history/account revisions.
The socket returns a fixed result only, not private paths or credentials.
The same sample cannot be consumed twice. Short-lived pending samples are
retained independently (bounded to 32, expiring individually after 15 seconds)
so a second native replay cannot erase the earlier asynchronous HTTP write's
proof. Stop clears pending evidence.
The existing streaming POST and history stores are unchanged. Core authorization,
backend ownership selection, activity/position writes and SuiteOSD publishing
are not activated by this transport-only slice. The existing control-plane test
exercises the actual socket, mismatches and one-shot behavior.

### Music exact source reads (development)

The existing socket worker opts into `MP3-CatalogSourceReadSubmit-v1` for private TrackSource/TrackAudio requests (native kinds 6/7). The MP3 provider owns the configured local-source snapshot, catalog and exact result; Take/Cancel and the existing deadline remain unchanged. A provider without the new service retains MainThreadHook dispatch. Public wire format, metadata-only reads and media admission are unchanged. Existing control-plane regression exercises both direct kinds, timeout/cancellation and legacy fallback; CI pending.

## Background HbbTV (MLD.8.4.1–4)

The optional in-process VDR service `VdrWeb::HbbtvReceiver-v1` binds a
background filter to the actual receiver device after attachment. Use the
matching integrated vdr-plugin-web (vdrsuite8 or later). The mirrored
vdrsuite_hbbtv_receiver.h contains an opaque identity valid only for the
lifetime of the binding in this VDR process. No network protocol carries
that address. The writer releases the binding before detaching its receiver.
Stop joins first and covers failed thread creation. Missing web support
leaves ordinary Live TV available.

Run `make test-phase65-live-ts-transport-buffer` for the optional service,
device index, channel, duplicate release and missing-provider cases. Compare
the header with service/vdrsuite_hbbtv_receiver.h in the web checkout.

### WEATHER.3 — native weather snapshot (development)

Private control operation 35 uses the existing background provider lane for
one bounded in-memory forecast copy. It works with merged weatherforecast
0.3.2 even without the optional GetConfig service. When available, read
configuration before/after forecast and reject a detected concurrent change;
never return a key value. Existing music JSON text serialization is reused
through a shared helper. No extra socket, provider polling or network call.
The existing test-control-plane target includes adapter and real socket fixture
coverage. Core/Public v1, settings writes, native event forwarding and real
VDR acceptance remain open. No runtime deployment.

Private operation 36 dispatches explicit configuration updates through the
existing socket admission/completion loop and a nonwaiting native main-thread
handoff, following the Music control pattern. VDR owns Setup.Save; no key is
returned or logged by the bridge. No automatic replay on timeout. Existing
control-plane tests cover typed encoding, unchanged-key omission and actual
socket/main-thread fixture dispatch. Full plugin/Core/UI verification pending.

### VAAPI.5 optional independent live snapshot

The existing writer may attempt `ZapCache-Snapshot-v1.0` once before its first
frame analysis, only for an already attached independent receiver. The MIT
header is copied from the provider at `fed290a511172c7538f86e5e4077758520ec1b2d`.
The provider compares the exact channel, device and PID view. SuiteBridge
requires unique ordered packet overlap, rejects TS discontinuities, and feeds
only the preceding cached bytes into its existing detector/replay pipeline.
A trial without a valid clean start restores the untouched live detector and
input. Missing provider, cache miss or mismatch keeps ordinary startup. Native
LocalView, VDR tuner selection, PAT/PMT, permissions and transport remain unchanged.
The existing transport test target includes packet overlap and trial reset cases.
This is source integration; paired build and real VDR/client evidence are separate.


### VAAPI.5 speculative tuner handoff

After normal same-multiplex/free-device selection fails, an independent
OPEN may nominate one compatible nonlocal device at exactly MINPRIORITY.
The optional `ZapCache-Yield-v1.0` provider (8ed20f0455631e58a9cb21bef1f2c6a5e4d18367)
may release its own speculative neighbour receiver on the VDR main thread.
The worker waits at most 500 ms outside the VDR channel lock; the provider
briefly pauses speculative re-prepare for 700 ms after a release. No local
or entered receiver, active splice, CAM, replay, recording or other stream
is deliberately detached. A successful response is not a tuner reservation:
SuiteBridge resolves the channel again and repeats all normal native checks.
No yield retry is allowed if the first selection has already attempted
native AttachReceiver (including preemption or a failed attach); the
receiver may already hold TS bytes. Missing/declining provider, timeout
or failed retry retains the ordinary receiver-unavailable response. Existing 50 s release and native LocalView
are unchanged. The transport target covers nomination and native recheck;
provider queue tests cover bounded request/dispatch. Hardware A/B pending.


## P0 shutdown regression (29.12.2026)

`make -C vdr-plugin-suite-bridge test-control-plane` includes a queued ETYPES
request during shutdown: the active request may finish, queued work is rejected
without calling the provider, all threads are joined, and the listener path is
removed. The VDR plugin destructor also joins the control plane before its
callback dependencies are destroyed. This standalone Unix-socket test is not
a substitute for real VDR shutdown/backtrace acceptance.

### TVScraper artwork absence (2027-01-02)

The MLD 6.6 runtime report contains 503 `invalid-artwork-file` entries with
`tNone`, an empty path and zero dimensions. TVScraper's public `getImage`
contract permits fallback EPG images even with `tNone` (upstream
`services.c`, `cScraperVideoImp::getImage`). The adapter keeps that lookup
and its existing orientation preferences, but logs `result=no-artwork`
for an empty returned path. A nonempty unavailable/invalid reference still
logs `invalid-artwork-file`, and valid images still use actual file dimensions.
`make test-epg-artwork-contract` now exercises the real adapter with a mock
provider (empty, missing, valid fallback, movie and series). This is not a
native TVScraper crash fix: the report's repeated native faults in the
TVScraper thread require a symbolized backtrace and the exact installed ABI.
Neither the TVScraper database nor its provider-owned lifecycle is modified.
