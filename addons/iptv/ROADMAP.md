# IPTV — VDR-Suite IPTV Add-on

**Status 17.12.2026:** independent optional add-on on `work/iptv-addon`, [draft PR #568](https://github.com/hotzenplotz5/vdr-suite/pull/568). Main fully integrated at `ce4abf1472b54d5a4fd1655c5dfec7d50fc785dc` through merge `bed083cb3029c3231f9839ff6ebd3b66878e0dde`. IPTV.0 remains partially accepted (native package, tune/TS, timer/recording and visible recording playback; see latest evidence). IPTV.3 now has a tested backend-internal M3U parse/refresh/browse/selection path, not a connected API/MediaSession feature. IPTV package activation remains unverified. This workstream is not numbered Phase 70.

## Direction and execution priority

Maintainer direction 17.12: develop independently on the existing IPTV branch, regularly merge **complete main** (not just selected fixes), preserve IPTV changes and adopt current AGENTS and owner contracts. Recheck exact refs and three-way diff; no new branch, force push, PR-state change or write to main without explicit authorization. A completed full-main merge does not prove CI or runtime. Continue independent authorized work without waiting for unrelated workstreams or intermediate CI.

**First, identify and prioritize transferable Suite improvements** from IPTVnator and Dreaminator: see [SUITE-IDEAS.md](SUITE-IDEAS.md) for ordered, independently handoff-ready candidates, known existing owners, source links, acceptance and overlap with current workstreams. Prefer already authorized, evidence-backed fixes in those owners; a separate chat can implement an approved bounded candidate in its existing authorized branch. Do not mix unrelated Core changes into IPTV PR #568, start Phase 70, open another branch or change main merely because an idea is listed. Do not delay the IPTV vertical on completion of independent Suite candidates. Roadmap order expresses preference, not new runtime or CI gates.

### Reference strategy

- [IPTVnator v0.24](https://github.com/4gray/iptvnator/releases/tag/v0.24.0), [v0.25](https://github.com/4gray/iptvnator/releases/tag/v0.25.0), [v0.26](https://github.com/4gray/iptvnator/releases/tag/v0.26.0) (10.12.2026): provider compatibility, performant catalog/EPG refresh, collections, player UX, archive and download recovery, TV clients. Source audit pinned to [master dfc2ddc7](https://github.com/4gray/iptvnator/tree/dfc2ddc7eeeb3c19d8e2b0033658e770168e3bce).
- [Dreaminator f3b72ff9](https://github.com/4gray/dreaminator/tree/f3b72ff92ae9f82246c36bfb467bd66f2d4ec999): native Enigma2 channel/EPG integration, compact Go providers, browser selection and native TV playback. Reference, not VDR compatibility evidence.
- Both projects are MIT licensed; prefer reviewed algorithms, fixtures and narrowly ported code into existing C++/JS owners when beneficial; preserve copyright/license notices for copied substantial portions and check individual dependencies/assets. No whole-project fork, Electron/Angular/Go service, parallel TV client or MPV replacement. IPTV-org documented JSON remains optional public catalog; iptvdb/Eismann reference only, no unlicensed code/data reuse. User sources independent of public catalog. See [EVALUATION.md](EVALUATION.md) for source evidence and limitations.

## Product and ownership

- VDR-Suite owns public identities, API v1, user/backend scope, existing authorization, durable operations, SSE and source/worker lifecycle. Follow [ADR-0069](../../docs/adr/ADR-0069-optional-addons-and-source-packaging.md) (formerly add-on ADR-0068), actual current add-on composition including weather as a candidate precedent, and existing manifest/registry/handler pattern. No new gates/grants, new tables/services or broad abstractions without the approvals and evidence required by AGENTS. A new module-specific AGENTS file needs explicit approval; no creation or change of AGENTS in this planning update.
- Performance is a design constraint from the first vertical: fast actual contents, visible/focused cards first, bounded paging/prefetch, coalescing, last-good authorized data, context-safe cancellation, event invalidation. No VDR main-thread network/SQL/decoding, whole-library rail loading, N+1, second cache or status polling. Compare real cold/warm navigation, actual first data/artwork, concurrent native playback and recording; use existing measurement infrastructure.
- Native VDR remains authoritative for channels, EPG, timers and recording outcomes. Stable Suite/source-qualified IDs distinct from VDR IDs, provider keys and volatile URLs; no credentials in public payloads/logs/channels.conf. Preview explicit selected channel import, preserve native IDs and DVB channels. Do not use stream URL, title alone or duplicate order as durable identity; retain unresolved/ambiguous variants.
- Use existing MediaSession/owner and playback integration contract; direct stream/pass-through/remux before transcoding where supported. No second player or fallback request engine. Direct/native plugin input proven separately. Account connection limits respected; explicit alternate authorized source first, automatic retry/failover only where separately agreed, no silent session substitution or duplicate connections.
- Reuse existing EPG/native cache/timer path; evaluate actual Extepg integration/owner before choosing external XMLTV acquisition. Preserve DVB EIT default and source-qualified mapping, no independent public event store. Timezone/DST/partial update tests. Keep guide acquisition distinct from frontend status.
- VOD/catch-up acquisition uses completed authorized backend-local staging and existing Media Tools preview/import/reconciliation. No second native recording writer, no implicit source deletion/overwrite, no DRM bypass. Provider archive is not live timeshift, and VOD catalog entries are not native recordings.
- TV clients use API v1, current native players and pairing; no client provider secrets or mandatory separate server. IPTV plugin optional and distribution-aware; first verify packaged VDR ABI and native TS proof; fork only with demonstrated gap and explicit consent.

## Updated IPTV execution sequence

Phase IDs are retained so existing evidence and chats remain traceable. Start with a useful end-to-end vertical; advance independent source work while hardware proof is unavailable. The first implementation focus after the transfer review is user M3U (IPTV.1 + IPTV.3 + IPTV.4), not a large public catalog or horizontal scaffold. IPTV.2 can proceed independently, without being a prerequisite for user sources. Nothing here declares new activation, CI or permission gates.

| Phase | Coherent deliverable and observable acceptance |
| --- | --- |
| IPTV.0 | Complete source/rights and actual owner inventory, including current API/add-on/Extepg, standard VDR plugin package ABI and isolated TS/HLS native tune/record/EPG evidence. Reference review and synthetic FFmpeg transport done historically; real native proof open. No fork on speculation. |
| IPTV.1 | Add-on foundation using current manifest/registry/handler and versioned API/frontend composition. Reuse existing authorization and lifecycle; no dummy executable capability. Deliver one source browse/play vertical with IPTV.3/4, no scaffold-only finish. |
| IPTV.2 | Optional IPTV-org JSON channels/feeds/logos/streams/guides; browse country/language/category, regional disambiguation and alternative source links. Last-good source snapshot, bounded incremental reads; distinguish EPG mapping from events; no bulk VDR mutation. |
| IPTV.3 | Finish independent M3U parser and source management, then Xtream adapter: URL/file, guide hints, groups, request options, source-qualified identity, provider status/output/concurrency, connection changes, favorites preserved across URL/token refresh, slow/malformed/duplicate/large lists, live vs VOD classification, cancellation and last-good catalog. Explicit source error and retry; test stale refresh cannot overwrite newer configuration. Do not fetch provider URL in parser. |
| IPTV.4 | Actual shared MediaSession live browser path, pass-through/remux where supported, tune/switch/stop/release, current/next and truthful stream info, actionable error/reconnect, no silent fallback or duplicate session. Keep direct stream first on TV. Reuse transferable playback improvements where independently delivered. |
| IPTV.5 | Native selected channel import, preview/diff and stable readback; existing native execution owner if present, otherwise document exact gap and obtain needed design approval. Compare Dreaminator bouquet edit/reload pattern without copying Enigma2 format. Preserve DVB ordering and manual edits, no direct live channels.conf writes. Prove native IPTV tune via SuiteBridge and compatible packaged plugin. |
| IPTV.6 | XMLTV/provider guide mapped into existing Extepg/native VDR EPG and Suite readback; inspect actual Extepg contract first. Multi-source/region mapping, timeshift offset, DST/midnight, unchanged-data avoidance, partial/failed refresh preserves valid events, cancellable acquisition if supported by existing owner. Timeline/now-next only visible channels/time window; replay actions only for eligible archive events. |
| IPTV.7 | Native timers/searchtimers/recordings for imported channels using existing intent/assignment/readback, native VDR recording, playback, capacity/conflicts, no second recording scheduler. Real VDR proof distinct. |
| IPTV.8 | Xtream/M3U VOD movies/series, stable source-qualified catalog, provider metadata normalization, existing artwork/TMDB, bounded search/page/season/episode projections, collections, watch progress, next episode across seasons; alternate authorized sources only with proven content/edition and timeline equivalence. Do not start Phase 70 recommendations. |
| IPTV.9 | Authorized VOD/catch-up acquisition via existing operation/SSE lifecycle, recoverable staging, cancel/restart, explicit partial/failure, no-overwrite finalization and existing Media Tools preview/import, native info/index/readback, metadata preservation and duplicates. No new download service or recording writer without approved evidenced need. |
| IPTV.10 | Provider catch-up/archive: M3U source/shift/other observed modes and Xtream variant resolution; exact UTC/timezone/DST, eligibility window, provider availability, explicit playback or authorized import, expiry/error and resume only where supported. Use tested upstream fixtures as reference; distinguish provider archive from VDR timeshift. |
| IPTV.11 | Stalker/Ministra: actual supported login/session and short-lived link refresh, pagination/normalization, source-qualified content IDs incl. mode; same catalog/player/EPG, no unauthorized access, spoofing or bypass. |
| IPTV.12 | Web/PWA, native VDR OSD, SuiteOSD, Samsung and VIDAA parity through existing API v1. Readable D-pad/focus, restored browse context, current/next/next episode, real client cache/diagnostic contracts, actual device tests, client-specific format limits. No direct provider credential storage or second TV app. |
| IPTV.13 | Separate package lifecycle for yaVDR/Ubuntu and MLD, actual ABI and stage/install/update/remove without disrupting independent Suite functions/native channels; distribution-specific CI and real acceptance separate. |

**First vertical:** M3U source -> parsed catalog -> bounded page -> selected stream -> existing player -> stop/release. **Second:** selected channel -> native tune -> EPG -> timer -> VDR recording -> playback. **Third:** VOD -> authorized acquisition -> Media Tools -> real recording. No artificial all-phase dependency; preserve existing usable verticals during further work.

### Next work on this branch

1. Read current `AGENTS.md` and applicable owner rules after each relevant ref change; use complete main sync. Current root blob `6f39da2b41d21391c628125ae62874736f70477d`. Read ADR-0069 and playback contract for runtime work.
2. Check [SUITE-IDEAS.md](SUITE-IDEAS.md) for independent high-value handoff candidates, especially existing PERF-FINAL and playback work; only implement approved scope in the respective owners. IPTV need not wait.
3. Inspect current actual add-on, public API and MediaSession composition against integrated main. Extend isolated M3U parser toward the first real vertical: source-qualified identity, validated catalog vs media manifests, tests for changed token/duplicates/malformed inputs and bounded acquisition. Existing `make test-addon-iptv-m3u` is a focused target; no new general CI gate. No new storage or module AGENTS without required approval.
4. Verify package/ABI and native channel proof on authorized disposable fixture when available; do not install on productive VDR from this roadmap.

## Acceptance and exclusions

Record UNIT/CONTRACT, PRODUCTION-INTEGRATION, CI, REAL-VDR separately. For client features compare IPTVnator/Dreaminator behavior and existing Webfrontend parity (identity, ordering, totals, metadata, pagination, errors, grants, real owner/session). Actual Home cold/warm performance and uninterrupted native playback are requirements, not additional CI gates. No real credentials in repository/fixtures, public playback rights assumed, automatic channel-list replacement, second player, duplicated EPG/search/catalog owner, mandatory external service or forced fork. Preserve prior evidence; no product change is claimed by this documentation update.

## Main integration checkpoint — 04.12.2026

API-v1 parent PR #563 is merged into `main` at `e298a7059cc60dd53af0a04e78db0460ec9a8a28`; PR #568 already targets `main`. This integration preserves the existing IPTV branch history (previous head `c8c02a617358debd9d8c6cd78a9fc6732544cd31`) and the complete current main product tree, with the two IPTV-specific documentation files retained. The nine branch-exclusive commits consist of five historical integration merges, two IPTV documentation commits and two integration-test adjustments; no IPTV runtime implementation exists yet. The earlier Timer/SSE and Gallery test adjustments were checked against current main: main owns its current recording refresh implementation and matching guard, the scoped live Timer reader, relocated Gallery path, and retired recording owner assertion. No historical variant of shared product code or guards is reintroduced. Main VDR-Suite CI [47268274357](https://github.com/hotzenplotz5/vdr-suite/actions/runs/47268274357) passed all six jobs on the stated main SHA. This is baseline evidence, not CI or real VDR acceptance of the new merge. No production installation, new branch, permission, polling fallback or rule change.

## Independent development checkpoint — 17.12.2026

Maintainer direction: continue on the existing `work/iptv-addon` branch, independently of concurrent main work. Review relevant main changes before shared integration slices; no continuous merge churn, no main writes. Main observed at `ce4abf1472b54d5a4fd1655c5dfec7d50fc785dc` (596 commits ahead of the common baseline). The independent M3U parser is the first source-level component of IPTV.3, usable before native hardware acceptance and without claiming IPTV.0 or IPTV.1 complete. Keep catalog identities, transport, EPG and publication in their existing owners when integrated. Extepg integration must be checked before choosing an EPG path. IPTVnator and Dreaminator are reference implementations, not new runtime dependencies. No new AGENTS file or permission rules.

## Full main integration and reprioritization — 17.12.2026

Complete main merge `bed083cb3029c3231f9839ff6ebd3b66878e0dde` incorporates `ce4abf1472b54d5a4fd1655c5dfec7d50fc785dc`, formerly 596 commits behind; verified 0 behind and five unchanged IPTV files plus the appended IPTV make target against main. New AGENTS fully retrieved (1029 lines) with current performance and CI policy; canonical ADR-0069 consulted. Previous selective synchronization wording above is historical and superseded by complete-main merge direction. Current integrated runtime/CI not verified by this planning change.

## Additional IPTV reference decision — 17.12.2026

Use Zabrimus's maintained IPTV plugin as preferred upstream **if the packaged baseline lacks needed behavior**; no fork at present. Kodi IPTV Simple is the additional C++ format/catch-up reference, Dispatcharr and Threadfin are proxy/source-management references, TSDuck optional TS diagnostic aid. See [evaluation](EVALUATION.md#native-plugin-and-further-reference-checkpoint--17122026). No mandatory new services. Continue IPTV.3 first vertical with M3U metadata interoperability; KODIPROP retained as inert per-entry metadata, actual source-aware identity, publication and playback still open. Keep native plugin input tests and package/ABI proof independent.

## IPTV.0 package candidate checkpoint — 17.12.2026

Actual yaVDR host evidence confirms the seahawk VDR 2.8.4 PPA offers `vdr-plugin-iptv=2.6.13+git20261212-12-3080fd9-0yavdr0~resolute`, advertising the reviewed Zabrimus revision prefix and matching VDR ABI dependency. Prefer this existing package; no fork or own Launchpad recipe now. See [evaluation](EVALUATION.md#iptv0--actual-yavdr-package-candidate-evidence-17122026). Plugin not installed; simulated dependency resolution, separately authorized installation, native TS receiver/tune/record/EPG and MLD proof remain open. Continue independent IPTV source work without treating hardware acceptance as a general development gate.

### Packaged installation checkpoint (17.12.2026)

yaVDR install PASS with existing seahawk package; library ABI suffix .14 and enabled conf.d symlink observed, VDR active with unchanged PID. Native plugin loading and all tune/record/EPG acceptance remain open. No own fork or recipe necessary at this point. See [evaluation](EVALUATION.md#iptv0--packaged-yavdr-installation-17122026).

### Native initialization checkpoint (17.12.2026, 13:01 CET)

REAL-YAVDR plugin load/start and IPTV device creation PASS on existing package, VDR 2.8.4 PID 22575, IPTV 2.6.13/API 14, one IPTV device CardIndex=2. Native SVDRP IPTV command inventory found in upstream source (LIPT/LXML/INFO and mutating helpers); actual channel tune, TS receipt, recording, EPG, SuiteBridge and MLD not verified. See evaluation. No fork required on evidence so far.

### Native TS receive checkpoint (17.12.2026, 13:12 CET)

REAL-YAVDR PASS: temporary native CURL channel I-1-9900-1 created via NEWC, verified through LSTC/LIPT; Streamdev returned 3,953,076 bytes of synthetic H.264/AAC TS in 15 s, FFprobe identified both streams. Channel 11 WELT remained selected, VDR active, test channel removed with verified LIPT empty. Streamdev thread priority errors recorded separately; no blanket service privilege change. Native timer recording, existing SuiteBridge/MediaSession playback and EPG/MLD remain open. No own plugin fork needed on current evidence. See [evaluation](EVALUATION.md#iptv0--actual-native-curl-ts-receive-and-streamdev-readback-17122026-1312-cet).

### Native recording playback observation (17.12.2026, 13:19 CET)

Maintainer screenshot shows actual synthetic test picture in existing VDR-Suite recording player, 36 s duration, compatibility mode, 18.9 s buffer and five segments. Visual browser playback evidenced; native timer/recording/index readback, audio/seek/stop and native live SuiteBridge path not yet independently verified. Obtain read-only evidence for retained test recording; no repeat recording needed. See evaluation.

### Native timer recording acceptance (17.12.2026)

REAL-YAVDR PASS: native IPTV timer on I-1-9900-1, 36 s recording, VDR stopped timer with 0 errors, recording ID 1129, TS 9,240,012 bytes, nonempty native info/index, SuiteBridge recording lookup and visible existing browser recording playback. Test timer/channel removed, retained test recording available, VDR active. Actual audio/seek, native live SuiteBridge MediaSession and EPG/Extepg/MLD still open; see evaluation for observed ancillary log messages. No plugin fork justified. Independent IPTV source development continues.

### Channel visibility finding (17.12.2026)

Native VDR and RESTfulAPI return 345 including I-1-9900-1; persistent Suite channel cache still 344, prior browser 344. Investigate existing change-state/SSE and in-memory public-v1 snapshot before attributing cause to persistence or UI. Temporary test channel retained for diagnosis. No new polling/cache and no restart workaround. See evaluation; general channel publication may need a narrowly scoped fix in existing owner, not IPTV plugin.

### RESTfulAPI native channel notification investigation (17.12.2026)

Existing SSE socket connected; last recorded channel hints precede controlled native list changes. Reviewed RESTfulAPI 1962a93 and VDR 2.8.4 source: ChannelChange/LiveView ChannelSwitch callbacks are not a complete list-revision signal for NEWC/DELC. Candidate upstream notification gap; verify exact installed package through counter before/after controlled fixture mutation. Prefer existing native revision/state-key and RESTfulAPI tracker/SSE, no new polling, cache or restart workaround. Existing RESTfulAPI fork can be used if correction is needed and scope authorized. See evaluation. Native live and EPG still open; IPTV source development independent.

### Confirmed RESTfulAPI notification defect (17.12.2026, 15:06 CET)

REAL-YAVDR FAIL: controlled DELC and NEWC succeeded but channelsUpdate remained 25297618783740 before/after each. Existing RESTfulAPI/package owner must repair native list-level change detection while preserving fix15.1 and prior patches. See evaluation for exact evidence and acceptance path. No new cache/polling, no IPTV fork. Native live proof remains open; IPTV source work independent. Test channel retained without running source. No further reproduction required.

### M3U catalog vertical source checkpoint (17.12.2026)

Code commits: `17aa25020153da790808e622baa2b5b6ec440066` bounded parsing and failure cleanup; `02ebcf43c398c75c39a27a35ab90b2e2777bbc5d` cooperative cancellation and source-scoped identity hints; `4f9b7214e6f44793b01914a7e4fb25787b104229` last-good immutable source snapshot and stale/foreign refresh fencing; `86ecd41ebedc58326b6669883fae47767a823978` bounded browse, group counts, content hints and backend-internal selection. UNIT PASS on the exact source blobs using the existing Make recipe in an isolated source extraction. See evaluation for provenance and the synthetic large-catalog measurement. The catalog does not fetch or persist sources or issue MediaSessions yet; its view position is not a public ID, and a unique tvg-id is only a reconciliation hint. An empty or invalid refresh retains the last valid snapshot; explicit source removal is a separate owner action.

Next production work within IPTV.1/3/4: connect the source owner and credential-safe bounded HTTP/file acquisition, durable source/entry identity binding, authorized paged API v1 and existing SSE invalidation. The live runtime currently requires a native SuiteBridge preparation/socket, so unimported M3U streams need an explicit input-provider adaptation in the existing MediaSession owner, with common session/grant/route/workspace and stop/reap lifecycle. Do not send the raw provider URL to clients or native channel configuration, weaken the artwork transport, or create a second player. Module metadata requires the existing modules/AGENTS.md contract, including explicit maintainer approval before creating modules/iptv/AGENTS.md. Existing native acceptance evidence is unchanged; RESTfulAPI native change detection and SUITE-IDEAS implementations remain separate workstreams.

### Extepg host inventory (17.12.2026)

Both Extepg packages are installed and the server is running, but its unit is disabled for automatic startup; no extepg entry under `/etc/vdr/conf.d` and no `/etc/extepg/channelmap.conf` were found. Actual plugin loading, mapping path and end-to-end EPG transfer remain unverified. Keep the current host state unchanged during independent IPTV.1/3/4 development; see EVALUATION.md. No second EPG infrastructure.

### IPTV source layout (17.12.2026)

Maintainer explicitly approved the new `modules/iptv/AGENTS.md` after requesting verification of the existing layout. ADR-0069 source layout clarification places implementation in `addons/iptv/`, while `modules/iptv/` contains only the disabled manifest and documentation/rules for package `vdr-suite-addon-iptv`. The existing source validator, staging and scaffold package tests include IPTV. Installed/runtime catalog, activation, grants, routes and base install are unchanged. This source metadata is not the first playable vertical; continue the existing source-owner and playback work independently.
