# IPTV — VDR-Suite IPTV Add-on

**Historical status 17.12.2026:** independent optional add-on on `work/iptv-addon`, [draft PR #568](https://github.com/hotzenplotz5/vdr-suite/pull/568). Main fully integrated at `ce4abf1472b54d5a4fd1655c5dfec7d50fc785dc` through merge `bed083cb3029c3231f9839ff6ebd3b66878e0dde`. IPTV.0 remains partially accepted (native package, tune/TS, timer/recording and visible recording playback; see latest evidence). IPTV.3 now has a tested backend-internal M3U parse/refresh/browse/selection path, not a connected API/MediaSession feature. IPTV package activation remains unverified. This workstream is not numbered Phase 70.

## Current direction and next work — 26.12.2026

Maintainer approved this roadmap update on main. The former work/iptv-addon branch instructions and historical next-work list below are superseded; retain historical evidence. Continue from current main, no new branch without approval.

### Current implementation / acceptance status — 29.12.2026

Maintainer-requested status legend: 🟢 implemented and real acceptance documented; 🔵 implementation complete for the stated scope, real acceptance outstanding (other integration/CI evidence remains separately reported); 🟡 implementation or owner integration still open; 🔴 demonstrated blocking defect; ⚪ not started. A completed slice does not close its entire parent phase.

| Scope | Status | Remaining work / evidence |
| --- | --- | --- |
| IPTV.0 native foundation | 🟡 | Partial native acceptance; remaining package/ABI and transport evidence. |
| IPTV.1 add-on foundation | 🔵 | Existing manifest, API and frontend vertical implemented; installed activation acceptance open. |
| IPTV.2a–e catalog, matching, logos, filters, alternatives and cache | 🔵 | Source-level implementation delivered; full daemon/provider/browser/VDR acceptance and individual logo rights evidence outstanding. |
| IPTV.3 M3U and Xtream live catalog | 🔵 | Implemented live-source scope; installed provider acceptance open. VOD belongs to IPTV.8. |
| IPTV.4 Web live playback/navigation/reconnect | 🔵 | Implemented web scope; real provider/device acceptance open. TV parity belongs to IPTV.12. |
| IPTV.5 selected append-only native import and verified relay | 🔵 | Implemented supported TS scope; packaged native tune/recording acceptance open. |
| IPTV.6a–c ExtEPG handoff, schedule and configured acquisition | 🔵 | Real ExtEPG/VDR round trip and installed schedule acceptance open. |
| IPTV.6d provider configuration and mapping preview | 🔵 | Implemented preview and exact regional feed-ID (`Channel@Feed`) mapping for ExtEPG and epgd; real acceptance outstanding ([contract section 17](EPGD-IMPORT-CONTRACT.md#17-exact-regional-xmltv-feed-ids-iptv6d)). |
| IPTV.6e configured HTTPS/local gzip acquisition | 🔵 | Real provider and installed schedule acceptance open; no claim of automatic provider scraping. |
| IPTV.6f source contract analysis | 🟢 | Source review complete; installed owner evidence tracked in 6j/l. |
| IPTV.6g common guide administration | 🟡 | Shared native EPG readback, DVB XMLTV preview and portable multi-channel mapping list and catalog export in Settings; explicit ExtEPG and epgd DVB publication implemented; explicit local backend switch implemented; direct Settings preview and explicit handoff implemented; owner map application and real acceptance open ([contract section 25](EPGD-IMPORT-CONTRACT.md#25-coordinated-dvb-backend-withdrawal-and-switch-iptv6k)). |
| IPTV.6h alternative backend integration | 🟡 | Explicit DVB ExtEPG and epgd publication implemented against the existing owners; explicit local switch implemented; owner adoption/application, browser handoff and real native readback/acceptance outstanding. |
| IPTV.6i shared publication adapter | 🔵 | Source implementation and fixtures delivered; real acceptance open. |
| IPTV.6j Suite publication and proposed MLD owner hook (source) | 🔵 | Implemented for IPTV and DVB and fixture-tested without a real system; real acceptance outstanding. |
| IPTV.6j MLD owner adoption and epgd integration | 🟡 | MLD has not adopted the hook; installed script, rights, reload/import/readback open ([needed information](EPGD-IMPORT-CONTRACT.md#16-concrete-optional-mld-channelmap-owner-hook-iptv6j)). |
| IPTV.6k backend discovery, selection and explicit browser handoff | 🔵 | Delivered source-level IPTV UI and coordinated local DVB withdrawal/switch and Settings catalog export; authorized DVB helper, source-independent durable worker submission and Core-to-helper process bridge and authenticated DVB HTTP preview/publication routes implemented; Settings preview, explicit publication and SSE status implemented; daemon runtime and real target acceptance open. Parent backend integration remains partial. |
| IPTV.6l recovery and native acceptance | 🟡 | Read-only exact native DVB/IPTV airing comparison, paired before/after observations and interrupted first DVB publication fixture implemented; real owner coordination, installed readback, timer/recording/playback and acceptance outstanding. |
| IPTV.7a/b native EPG timer actions and capacity evidence | 🔵 | Implemented stated UI/diagnostic scope, optional native event identity and position-specific A/V sample check; real timer/searchtimer/recording/playback and capacity acceptance open. |
| IPTV.8a VOD catalog | 🔵 | Source-level catalog model and Xtream/M3U projection with loopback tests; persistence and backend browse added by IPTV.8b. UI and installed-provider acceptance open. |
| IPTV.8b VOD persistence and search | 🔵 | Approved two-table schema, source-scoped hierarchical persistence, last-good generations, existing refresh and backend browse/explicit episode expansion implemented. Focused tests PASS; full daemon, browser and installed provider acceptance open. |
| IPTV.8c TMDB metadata and artwork reuse | 🔵 | Central read-only series-root lookup, shared VOD client and existing authenticated candidate artwork/cache; focused resolver and client tests PASS. Actual VOD view and installed acceptance remain open. |
| IPTV.8d VOD library views | 🔵 | Web module Live-TV/Films/Series navigation, title pages/search, selected metadata/artwork, seasons/episodes, source and SSE lifecycle. Focused mount/client regressions PASS; real rendering, latency and VOD playback remain open. |
| IPTV.8e.1 private VOD playback resolution | 🔵 | Xtream movie/episode locators resolved from current durable catalog and private source definition; focused repository/provider/runtime tests PASS. Generic M3U locator binding, VOD MediaSession and browser playback remain open. |
| IPTV.8e.2 private M3U VOD locator binding | 🔵 | M3U URL/file and Xtream share one backend VOD resolver; generation-scoped private M3U binding, last-good retention and exact lookup tested. Finite VOD MediaSession and browser playback remain open. |
| IPTV.8f.2 durable VOD progress | 🔵 | Existing ContinueWatching owner/table extended with typed VOD and completion state, authorized exact-session CAS, resume/restart and Weiterschauen. Migration, C++ loopback and mounted frontend regressions PASS; full daemon/real provider acceptance open. |
| IPTV.8f.1 next episode | 🔵 | Explicit next-episode action in existing series details and playback owner; page/season transitions and cancelled-read regression PASS. Durable progress/continue developed in 8f.2. |
| IPTV.8e.3b VOD session + browser presentation | 🔵 | Direct MP4 film/episode action, existing authorized IPTV endpoint, common finite source lifetime and browser player facade. Focused loopback and real mount regression PASS; hosted compilation and real browser/provider acceptance open. |
| IPTV.8e.3a finite VOD media transport | 🔵 | Distinct VOD identity/resource/profile, shared byte-source registry and Public-v1 MediaGateway range transport for private finite HTTP MP4. Real loopback source-to-gateway regression PASS; daemon admission/ownership composition and browser playback are in 8e.3b. |
| IPTV.8g direct WebM/Matroska transport | 🔵 | Existing finite byte session also recognizes bounded EBML DocType and returns the correct MIME; loopback gateway, real synthetic media decode and mounted browser lifecycle tests PASS. Native browser codec/container, real provider and adaptation acceptance open. |
| IPTV.8h.1 shared FFmpeg adaptation input (worker proof) | 🟡 | Private finite Matroska/WebM byte reader through the existing typed FFmpeg builder and process runner; real loopback copy, audio-only transcode and video/audio transcode PASS. Runtime selection, seekable presentation/ownership and real browser/VAAPI acceptance remain open. |
| IPTV.8h.2 bounded EBML codec probe and automatic profile planning | 🟡 | Shared FFprobe inventory, MediaPresentationSelector and MediaTranscodePolicy choose direct/remux/transcode from actual private bytes; real loopback worker and bounded-prefix tests PASS. Runtime client evidence, seekable adapted session and real acceptance open. |
| IPTV.8h.3 authenticated random-access FFmpeg input | 🟡 | Existing direct VOD MediaGateway, anonymous worker input and FFconcat inpoint perform real late seeks; exact frame hashes, partial origin transfer, credential containment and stop/revoke PASS. Adapted session output/timeline and browser integration open. |
| IPTV.8h.4a browser VOD compatibility from beginning | 🔵 | Existing MediaSession + progressive-fMP4 browser presentation now wired to the authenticated EBML worker; native decoder fallback, explicit restart with saved progress, actual gateway/frame test and mounted lifecycle PASS. Adapted arbitrary seek/resume, verified worker completion, HLS and real acceptance open. |
| IPTV.8h.4b bounded adapted resume (software video transcode) | 🔵 | Existing source-side seek + exact decoded preroll trim and presentation base, automatic saved-position fallback with explicit start-at-zero option when unavailable. Authenticated real FFmpeg/non-keyframe and mounted progress tests PASS. Remux/VAAPI resume, arbitrary seek and verified end/completion open. |
| IPTV.8h.4c adapted copy/remux resume | 🔵 | Reuse existing authenticated seek worker, preserving original copy PTS/DTS and decoder preroll through fMP4, normalized in shared browser MSE and started at the durable checkpoint. Real H.264/AAC copy video/audio hashes and mounted lifecycle PASS. Real browser, hardware, arbitrary seek and verified end/completion open. |
| IPTV.8h.4d adapted VOD time jumps | 🔵 | Explicit source time and ±30 s via existing replacement-session restart; actual worker seek independent of saved checkpoint, positive STOP acknowledgment before recreation, mounted remux/software timeline and failure tests PASS. Full duration/slider, worker EOF/completion, hardware and real acceptance open. |
| IPTV.8h.4e adapted VOD completion | 🔵 | Complete FFmpeg terminal MP4 index, actual browser ended and successful worker exit on existing progress response together trigger a second CAS to Gesehen. Real worker/fixture and mounted negative/positive tests PASS. Real providers/devices and reliable duration remain open. |
| IPTV.8–13 remaining VOD, downloads, archive, providers, client parity and final packaging | ⚪ | Dedicated remaining phases not closed; earlier package/client groundwork retained. |

This status index supplements, not replaces, the detailed evidence below. Blue is not a claim of full production integration or CI success. No new gate or runtime change.

### IPTV.2 — optional channel catalog (next implementation priority)

- IPTV.2a: inspect existing catalog owner and compare documented IPTV-org JSON with [iptvdb schema](https://github.com/Zabrimus/iptvdb/blob/master/README.md). Select a permitted optional input; first deliver a bounded read-only catalog adapter and fixtures, without mandatory external services or changes to user playlists.
- IPTV.2b: suggest matches using XMLTV ID, country, aliases and regional variants; preserve explicit mappings and unresolved ambiguity. Never infer identity from name alone.
- IPTV.2c: resolve missing logos through existing artwork owner; no bundled third-party logos, verify usage rights and retain user overrides.
- IPTV.2d: browse country/language/category and alternative authorized streams; no silent switching.
- IPTV.2e: incremental refresh, last-good snapshot, stable mappings across upstream ID changes, bounded reads and existing SSE invalidation; persistent on-disk catalog cache (IPTV.2b keeps the catalog in memory only).

**IPTV.2a status 26.12.2026:** IPTV-org JSON selected; bounded read-only adapter `IptvOrgCatalog` with synthetic fixtures implemented (UNIT/CONTRACT only, see [EVALUATION.md](EVALUATION.md)). No daemon, API or frontend caller yet, so PRODUCTION-INTEGRATION and REAL-VDR are NOT_VERIFIED. The opt-in caller (source choice, countries, background refresh) is wired with the first consumer in IPTV.2b.

**IPTV.2b status 27.12.2026:** implementation complete: suggestions, persistent accept/correct/remove through the IPTV view, opt-in IPTV-org switch in the IPTV settings, catalog load on the schedule thread (not the refresh worker). UNIT/CONTRACT, DOM and source-level composition with real SQLite/source owner PASS; full daemon build/link, real HTTPS catalog fetch, CI, browser and REAL-VDR are NOT_VERIFIED, so acceptance is open. See [EVALUATION.md](EVALUATION.md).

**IPTV.2c status 27.12.2026:** missing logos of manually mapped or strongly matched entries are cached on demand in private IPTV state and returned as `logoUrl` by the channels route. V2 decouples logo data from the catalog, needs a separate opt-in (off by default) and removes queue and cache on revocation. UNIT/CONTRACT with real bounded conversion and source-level composition PASS; full daemon build/link, real host downloads, browser and REAL-VDR are NOT_VERIFIED. Logo usage rights are NOT verified per logo: nothing is bundled, the maintainer approved separate opt-in, private cache and authenticated IPTV-channel-read delivery (28.12.2026); individual rights remain unverified. Failed cleanup is retried and revocation immediately denies reads, including re-enable until cleanup succeeds. Integration review: isolated C++ and four focused frontend fixtures PASS; full SQLite-backed and compiled security integration tests remain unverified here. See [EVALUATION.md](EVALUATION.md).

**IPTV.2d status 28.12.2026 (first slice):** the IPTV view can browse the enabled IPTV-org metadata catalog by country, feed language, category and channel name/alias, in pages of 20. The existing authorized channels GET, source/generation scope, in-memory snapshot, background owner and SSE are reused; no provider stream document or URL is fetched or exposed, and browsing never changes a mapping or playback. Isolated C++ catalog/filter/paging/query tests and four focused frontend fixtures PASS, plus C++ source/test syntax; SQLite-backed composition, daemon build, real browser and VDR are NOT_VERIFIED. Explicit selection among alternative streams from already authorized local playlist entries is still open; IPTV.2d is partial, not complete. See [EVALUATION.md](EVALUATION.md).

**IPTV.2d follow-up 28.12.2026:** source-level implementation complete. The player offers manual alternative selection from already authorized, current local playlists via the existing paged channels read and MediaSession. Only unique manual/strong identities with an exact channel and feed ID are presented as matching alternatives; a name-only fallback stays explicitly unconfirmed and within the original playlist. Initial name search is bounded (up to four pages of 50 per action), with explicit continuation or full playlist scan. Both entries are re-read before an explicit switch; stale generation, changed mapping, close and SSE invalidate pending choices. Focused frontend fixtures PASS, no daemon/API/permission changes. Live browser/provider/VDR acceptance remains NOT_VERIFIED; proceed with IPTV.2e. See [EVALUATION.md](EVALUATION.md).

**IPTV.2e status 28.12.2026 (first slice):** validated channel/feed documents are persisted as one bounded, private, atomically replaced last-good file in existing IPTV state. On first authorized use after restart a fresh cache avoids downloading; stale data is restored first and remains usable on failed updates. Settings country filters are applied again; disabling the optional catalog stops reads/fetches without deleting its public metadata cache. Existing matcher is retained on identical metadata; changed content revision triggers the existing IPTV SSE even when state stays ready. Due refresh requests reuse authorized reads and the existing schedule owner, without new polling/services. Isolated C++ cache/matching/logo tests and focused frontend fixtures PASS, full SQLite-backed schedule and daemon integration, real provider/browser/VDR NOT_VERIFIED. Conditional HTTP transfer (ETag/Last-Modified) and upstream replacement-ID handling remain open; IPTV.2e is partial. See [EVALUATION.md](EVALUATION.md).

**IPTV.2e follow-up 28.12.2026:** source-level conditional refresh implemented for channels and feeds independently, with ETag/Last-Modified bound to the exact checksummed cached document pair (existing v1 cache readable). HTTP 304 reuses only its validated cached body; mixed 200/304 must still parse as a complete pair. The existing matcher/revision and last-good file survive failure. Upstream replacement chains resolve only explicit same-country, bounded, non-cyclic links ending at an active unique channel with the same exact feed when specified. Manual stored keys are not rewritten; old hints produce suggestions, never automatic strong matches. Missing/removed upstream records, incompatible feeds and conflicting links require explicit correction; no invented aliases. Existing saved mapping projection retains the user's key. Focused C++ fixtures PASS; standalone real HTTPS, full SQLite/daemon integration, provider/browser/VDR acceptance NOT_VERIFIED. See [EVALUATION.md](EVALUATION.md).

### IPTV.6 — shared EPG direction (26.12.2026, epgd alternative)

- IPTV.6a–c: retain existing Extepg handoff, scheduling and provider acquisition; real VDR round trip remains open.
- IPTV.6d: provider selection and mapping preview inspired by [Eismann](https://github.com/Zabrimus/eismann/tree/1a8856fbfbd49321766b8dd1b6f43be266c481c3); reuse IPTV.2 identity.
- IPTV.6e: evaluate automatic XMLTV acquisition including iptv-org/epg; reuse existing acquisition and scheduling owners where applicable.
- IPTV.6f: SOURCE-CONTRACT-VERIFIED (27.12.2026), [ExtEPG/epgd XMLTV import contract](EPGD-IMPORT-CONTRACT.md). Pinned upstream source, MLD writer, merge/identity, input, hash and restart-free reload reviewed; installed versions/paths, owner integration and end-to-end native EPG acceptance remain NOT_VERIFIED. Eismann is a mapping reference, not an importer. See 6g/6i status below.
- IPTV.6g: design common DVB/IPTV guide administration preserving DVB EIT, native VDR authority, API v1 and existing timer paths. Test timezone/DST, incomplete feeds, duplicates and source conflicts.
- IPTV.6h: support Extepg and epgd as alternative optional backends, without requiring a second EPG server. Preserve the existing Extepg installation and behavior; verify each alternative end to end before claiming support.
- IPTV.6i: extract a small publication adapter from the existing extepg.py workflow; reuse provider download/SSRF protection, verified channel bindings, XMLTV filtering, preview/publish, coverage checks, scheduling and last-good checkpoints. Keep the existing Extepg HTTP adapter compatible.
- IPTV.6j: implement epgd publication using its verified XMLTV input contract: atomic guide file publication (gzip if supported), source-qualified mapping, preserve manual and foreign channelmap entries and merge priorities, use supported import/reload mechanism without unnecessary restarts. Coordinate with existing epgd-channelmap-update ownership; no competing writer. Resolve paths and existing service permissions dynamically on MLD and yaVDR; no hardcoded distribution paths or new privileges without approval.
- IPTV.6k: automatically discover the usable installed backend; preserve existing configured choice, offer explicit selection when both are available, publish to only one backend per source. Reuse existing settings/status and SSE where applicable; distinguish publication from confirmed native EPG readback. No mandatory extra service, no forced migration or new global gate.
- IPTV.6l: focused fixtures for both adapters, unchanged/partial/failed imports, mapping preservation, concurrent updates, backend switching and recovery; verify native EPG readback, timer, recording and playback on MLD and yaVDR, with measured resource use and uninterrupted VDR operation. Report source-level tests separately from real acceptance.

**IPTV.6d status 28.12.2026 (first slice):** existing local-file or private HTTPS provider selection now supports a read-only JSON mapping preview (`--mapping-preview`) of verified current native IPTV bindings. It compares exact provider XMLTV IDs with saved IPTV.2 catalog corrections using the existing backend/source/name/group/kind/hint identity; current guide overrides retain precedence. Unique complete candidates are suggestions only, conflicts, duplicates, missing/invalid programmes and unsupported feed IDs are explicit. No playlist URL exposure, stored rebinding, new publication or service. Focused Python/SQLite/loopback fixtures PASS. Web UI preview/provider selection and exact `@feed` publication contract remain open; real VDR NOT_VERIFIED.

**IPTV.6d status 28.12.2026 (web mapping slice):** the existing guide settings now offer a paginated, source-scoped list of verified current native IPTV live channels. Operators can explicitly edit/remove a mapping or accept a unique strong/manual IPTV.2 catalog suggestion into the existing guide draft; existing mappings are not overwritten automatically. Suggestions are explicitly not verified against actual provider XMLTV. The existing versioned save remains the sole mutation. Provider URL selection and actual XMLTV preview connection to the deployed runtime remain open (the Python helper is not staged by the IPTV runtime payload). Focused JS and isolated SQL checks PASS; full native C++ suite and real VDR NOT_VERIFIED.

**IPTV.6d status 28.12.2026 (runtime helper slice):** optional IPTV runtime staging now includes the existing Python guide helper (standard library only, daemon package already depends on Python). Its read-only mapping-preview CLI accepts the exact expected source revision, generation and guide version plus up to 100 requested native IDs, for a bounded browser page response. It rejects stale scope before acquisition and checks the private provider URL again before returning provider-based evidence or checkpoint/publication. No automatic provider download, activation, new services or publication adapter. Private provider configuration and authorized asynchronous browser-to-helper dispatch remain open; previous web mapping slice is unchanged. Focused Python and isolated optional package stage tests PASS; installed execution NOT_VERIFIED.

**IPTV.6d status 28.12.2026 (private provider configuration):** the existing authenticated administrator source mutation and EPG settings now support explicit saving/replacing/removing the per-source, current-revision HTTPS XMLTV address. The address is write-only in the browser, never returned or put in SQL; only a non-content file-version token is returned for stale-edit detection. Existing source-directory coordination and the existing per-source guide publication lock are reused non-blockingly; checkpoints and pending recovery are preserved. No fetch on save; a different provider still needs explicit initial publication approval. Source revision changes require a new provider definition. Focused JS, C++ parser/syntax and isolated production-file-operation tests PASS. Authorized asynchronous browser preview dispatch, full native SQLite integration and real VDR NOT_VERIFIED.

**IPTV.6d status 28.12.2026 (explicit XMLTV preview dispatch):** the existing authenticated administrator source-selection read accepts an explicit, source/revision/generation/guide/provider-version-scoped preview of up to 100 verified native IDs. It uses the existing single IPTV worker and deferred provider-read completion, the staged Python helper and existing process runner (bounded execution/output, no shell or URL argument). The browser checks the displayed native sender page only on user request, shows actual saved-provider XMLTV mapping evidence, and requires explicit acceptance into the existing draft. Neither the preview nor cancellation publishes EPG, changes settings or records a mutation operation. Stale scope/provider, busy worker and failures do not return verified rows. Strong catalog-only proposals remain unverified until accepted/checked; exact regional feed-ID publication remains open. Focused source/contract tests PASS; full daemon/SQLite runtime and real HTTPS provider/browser/VDR acceptance NOT_VERIFIED.

**IPTV.6d status 29.12.2026 (regional feed-ID slice):** exact, case-sensitive `Channel@Feed` keys now work across provider preview, guide editor, JS client, stored overrides and both publication projections. No fallback to a base channel or sibling feed; changed publication scope requires a fresh approval. Patch/bundle verified and focused tests PASS ([evaluation](EVALUATION.md#iptv6d-exact-regional-feed-ids--29122026)); complete SQLite C++ and native ExtEPG/epgd/VDR acceptance remain open. No new services, gates or permission changes.

**IPTV.6e status 28.12.2026:** [iptv-org/epg evaluation](EPGD-IMPORT-CONTRACT.md#10-provider-selection-and-mapping-preview-iptv6d6e) distinguishes external grabbers and community-hosted guides from IPTV-org metadata. Existing explicit private HTTPS URL and scheduled local XMLTV acquisition remain the supported paths; local gzip files now use the same bounded decoding as HTTPS. No automatic scraping of providers, bundled guide data, new Node/Docker dependency or following playlist hints. Generic configured acquisition works at source/test level; real provider rights/availability and installed schedule acceptance remain open.

**IPTV.6g/6i status 27.12.2026:** common guide design documented in [EPGD-IMPORT-CONTRACT.md, section 6](EPGD-IMPORT-CONTRACT.md#6-common-guide-administration-and-publication-boundary-iptv6g--6i); the existing `extepg.py` workflow now delegates preview projection, backend fingerprints and publication to `ExtEpgPublication`. Five focused Python tests PASS, including original preview/checkpoint compatibility and isolated CLI handoff. No new scheduler or service, no change to ExtEPG configuration, DVB EIT or native timers. DVB administration integration, alternative backend selection, epgd publishing and real VDR acceptance remain open (6h/j/k/l); no epgd support claimed.

**IPTV.6g status 29.12.2026 (common native readback slice):** Settings → VDR & Backend provides a shared native DVB/IPTV channel and now/next cache check independent of the optional IPTV add-on. Exact backend/channel scope, bounded explicit reads, stale response cancellation, separate empty/error evidence; the existing IPTV provider settings remain the only IPTV configuration owner. Focused DOM, i18n and existing settings/guide regression checks PASS. Verified DVB provider mapping input, owner publication and real native acceptance remain open. No new write path, service, polling or permission.

**IPTV.6g status 29.12.2026 (DVB mapping input slice):** explicit local DVB/XMLTV mapping preview reuses the common guide validation with a complete exported Public-v1 native catalog for one backend, optional existing epgd owner rows and local plain/gzip XMLTV. Satellite/cable/terrestrial identities (including RID), exact regional feed IDs, incomplete/duplicate/invalid guide data and external owner-row evidence are covered. No name inference, no IPTV binding fabrication, provider attribution, persistence, approval or publication. Focused Python and common native readback regression tests PASS; browser/owner handoff, current native inventory revalidation, and real acceptance remain open.

**IPTV.6g status 29.12.2026 (browser mapping preview slice):** common VDR & Backend settings now offer browser-local XMLTV/gzip file selection, searchable exact guide keys and explicit DVB mapping preview against a freshly read complete backend-scoped native catalog. No upload, persistent mapping or owner mutation; optional owner-map inspection and time shift remain in the local helper. Focused DOM/logic, gzip/invalid input and existing frontend/Python regression checks PASS; real DOMParser/browser acceptance, durable provider configuration and native owner handoff remain open. No new service, route or permission.

**IPTV.6g status 29.12.2026 (portable mapping slice):** validated, reusable local DVB provider mapping manifest with explicit backend, source identity, target-specific priority and time correction. Revalidate exact native inventory and current feed for each ExtEPG/epgd owner proposal; separate provider namespace and optional existing epgd row evidence. No native writes, automatic backend switching, new runtime state, service or permission. Actual owner application, browser export/import and real DVB/MLD/yaVDR acceptance remain open.

**IPTV.6g status 30.12.2026 (Settings mapping list):** common VDR & Backend settings support explicit adding/removing DVB channel mappings, owner choice, per-channel priority, time correction, browser-local JSON import/export and stable generated provider identity compatible with the local helper. All saved targets are rechecked against a fresh complete native catalog and current local XMLTV; imported draft is not proof of mapping, and owner changes require new priority choices. Focused frontend fixtures and CLI compatibility PASS; no upload, new service/database/permissions, native owner mutation or actual EPG import. Installed browser/native DVB, MLD and yaVDR acceptance remain open.

**IPTV.6g/6k status 30.12.2026 (Settings handoff inputs):** existing DVB mapping list can now separately export the complete, freshly checked native channel catalog in the existing helper input format, retaining only backend/channel IDs and completeness evidence. Both exports retain consistent source identity and revalidate the mapped channels and current XMLTV, without uploading or storing anything on the server. Focused DVB/native Settings DOM and i18n fixtures PASS; direct DVB publication remains open because the existing IPTV API requires a genuine IPTV source and private provider/target configuration. No new API protocol, service, persistent fields or authorization. See contract section 22.

**IPTV.6l status 30.12.2026 (paired native acceptance evidence):** the existing read-only LSTE helper optionally compares two complete native snapshots for the same fixed airing and original XMLTV, distinguishing newly observed exact data from already present, lost, absent or ambiguous observations. The same parser, time correction, channel scope and redacted result contract apply; the paired result includes the original XMLTV SHA-256 so the operator can verify the captured guide. No provider attribution, automatic publication, polling, file mutation, new permission or service. Focused Python tests (22 helper, 29 epgd including one skip (Core bridge executable not supplied), 12 MLD owner, 2 recording checks) and documentation link check PASS. The isolated authenticated frontend bootstrap fixture now exercises actual native guide disposal and operation-reference clearing on logout, correcting the missing fixture dependencies seen in the preceding main CI run. Targeted frontend regressions and complete test-live-remote-frontend PASS. Real owner import/MLD/yaVDR native acceptance and subsequent timer/recording/playback remain NOT_VERIFIED. See [contract section 26](EPGD-IMPORT-CONTRACT.md#26-native-vdr-airing-readback-and-interrupted-first-publication-iptv6l).

**IPTV.6g/6k status 30.12.2026 (DVB Settings handoff):** the existing VDR & Backend mapping list now provides an explicit server preview and a separate confirmed publication with the original XMLTV bytes (including gzip), the existing private profile identity and, for ExtEPG, a current owner export. The preview is discarded on edits; the same approved payload and idempotency key can be explicitly retried after uncertain submission within the view. Existing actor-scoped operation SSE and status reads distinguish handoff from native import. Existing browser-local exports remain available. Focused client binary framing, DOM lifecycle, stale replies, explicit retry, SSE and native Settings regression tests PASS; i18n and documentation link/heading checks PASS. The aggregate test-docs target stops at an unchanged Media Tools installer guard fixture (Debian is rejected before the expected Ubuntu/yaVDR approval check). Installed browser/daemon, reverse-proxy upload limits, real MLD/yaVDR owner adoption and native EPG readback remain NOT_VERIFIED. No new service, grant, persistent browser payload or automatic retry. See [contract section 31](EPGD-IMPORT-CONTRACT.md#31-dvb-settings-preview-and-explicit-handoff-iptv6g6k).

**IPTV.6g/6k status 30.12.2026 (DVB HTTP integration):** the existing browser admin/CSRF gate now routes bounded DVB preview and publication uploads to the Core process bridge. Binary input is framed by a small metadata line and explicit byte lengths; the listener rejects oversized or ambiguous Content-Length before further buffering. The existing serial Core full native channel catalog supplies only complete channel identities at each admission; the immutable snapshot is passed to the existing worker. Publication reserves the existing journal and returns an operation ID; preview is deferred via the existing worker and never publishes. No new grant, service or schema. Focused HTTP parsing, socket ingress/ordinary fragmented request and security gate tests PASS; changed daemon/HTTP routing translation units pass syntax compilation. Full listener suite stopped at the unrelated native OSD Unix-socket fixture in this environment; full daemon runtime and live backend import are NOT_VERIFIED. Settings UI remains open. See [contract section 30](EPGD-IMPORT-CONTRACT.md#30-dvb-http-preview-and-publication-iptv6g6k).

**IPTV.6g/6k status 30.12.2026 (Core process bridge):** the existing worker now has a Core-facing bridge for strict DVB preview and journaled publication. It stages bounded private mapping/guide/owner inputs and fresh caller-owned native inventory, invokes the installed Python helper through the existing process runner, binds source/owner to the reservation, and parses only redacted handoff evidence. No new services, grants or schema. The Core HTTP route and its bounded upload ingestion, native catalog callback and Settings wiring remain open; the bridge is not yet invoked by production HTTP. See [contract section 29](EPGD-IMPORT-CONTRACT.md#29-core-to-helper-process-bridge-iptv6g6k).

**IPTV.6g/6k status 30.12.2026 (durable DVB worker):** the existing worker and mutation journal now reserve a distinct DVB operation without an IPTV source row. Approval and request digests, admin admission and backend generation bind submission/replay; interruption never triggers automatic replay. Shared worker busy handling and existing IPTV lifecycle remain intact. Focused C++ lifecycle regression PASS with actual SQLite 3.46.1, including revocation, conflict, recovery and handoff-only status. No schema, privilege, service or persistent payload added. HTTP upload, native inventory collection, helper invocation from Core and Settings UI remain open. See [contract section 28](EPGD-IMPORT-CONTRACT.md#28-durable-dvb-worker-reservation-iptv6g6k).

**IPTV.6g/6k status 30.12.2026 (authorized DVB worker adapter):** maintainer approved the DVB API/worker extension. Existing helper now provides private-input, redacted preview and explicit publish for both owners, bound to existing private owner-profile bytes, durable admin identity and backend generation; rechecked under existing locks without IPTV activation/source. Restaged inputs, conflicting owner, revocation, altered profile/guide and CLI redaction tested. 61 focused Python tests PASS (guide, publication and MLD owner); documentation check PASS. No new service, state fields, grant, source configuration format or second publisher. At that stage HTTP upload, source-independent durable worker dispatch and Settings connection remained open; see [contract section 27](EPGD-IMPORT-CONTRACT.md#27-authorized-dvb-worker-handoff-adapter-iptv6g6k).

**IPTV.6g/6h status 30.12.2026 (ExtEPG source import):** the portable mapping now feeds a one-shot, explicit, digest-bound import via the existing ExtEPG loopback XMLTV endpoint. An operator export of the native owner's map distinguishes unmapped/partial/complete and conflicting source rows. First import supplies selectable external channels; native map editing stays in ExtEPG. Loopback and regression fixtures PASS, no native write, new state field, service, rights, database write path, automatic scheduling or backend switch. ExtEPG owner UI adoption, live map/EPG readback and DVB epgd publication remain open.

**IPTV.6h status 30.12.2026 (DVB epgd source publication):** portable DVB manifest reuses the existing shared epgd registry, lock, input file and fragment with a DVB-qualified source key and explicit per-channel merge settings. The map owner must adopt the rows before the XML advances; native EIT, IPTV and separately configured foreign feed are retained. Digest-bound read-only preview, explicit publish/withdrawal, duplicate/foreign target conflict evidence, interruption and concurrent source tests PASS. Existing optional MLD owner proposal accepts both generated IPTV and DVB rows with native/manual precedence, not installed or adopted. No separate publisher, database schema, persisted state fields, rights, service or signal changes. Backend switch coordination and real owner/reload/import/VDR acceptance remain open.

**IPTV.6k status 30.12.2026 (DVB backend switch):** explicit source-scoped withdrawal and switch between ExtEPG and epgd through the existing private guide checkpoint fields and per-source lock. Pending or accepted publication blocks the other owner until explicit withdrawal; epgd withdrawal waits for owner-map removal, including previously projected external IDs. ExtEPG withdrawal relies on a current native owner export, not live verification. Existing IPTV, EIT and foreign sources remain unaffected. No new database schema, persisted fields, privilege, signal or service; legacy untracked ExtEPG imports require operator verification. 56 focused ExtEPG, epgd and MLD owner fixture tests PASS; documentation check PASS. Direct Settings handoff and real native acceptance remain open. See [contract section 25](EPGD-IMPORT-CONTRACT.md#25-coordinated-dvb-backend-withdrawal-and-switch-iptv6k).

**IPTV.6l status 30.12.2026 (native readback and first-publication recovery):** shared local XMLTV versus native VDR SVDRP `LSTE` snapshot diagnostic for DVB and IPTV, exact channel/title/UTC airing interval with configured time correction; distinguishes mismatch, empty, ambiguous and malformed evidence without claiming import attribution. First DVB epgd fragment-before-registry interruption tested: existing checkpoint preserves owner coordination, read-only preview and explicit recovery. 59 focused Python tests PASS (guide, publication, MLD owner, recording); documentation check PASS. No provider fetch, signal, state/rights change, new service, timer or EPG mutation. See [contract section 26](EPGD-IMPORT-CONTRACT.md#26-native-vdr-airing-readback-and-interrupted-first-publication-iptv6l). Real host acceptance and resource/timer/recording/playback evidence remain open.

**IPTV.6j status 27.12.2026:** pure XMLTV projection and combined-input preparation implemented in `extepg.py` (see [contract section 7](EPGD-IMPORT-CONTRACT.md#7-epgd-projection-first-slice-iptv6j)). Stable source-qualified IDs fit both documented epgd widths; explicit merge priorities, foreign feed preservation and collision rejection tested. Six focused tests PASS (UNIT/CONTRACT; existing isolated ExtEPG handoff fixture also passes). Not wired to the scheduler or published on a live system. Effective paths/schema, acquisition/map owner coordination (including MLD first-N management), atomic publication, checkpoint/fingerprint integration, reload/import and native acceptance remain open. No competing writer or service changes. IPTV.6j is partial, not complete.

**IPTV.6j follow-up 27.12.2026:** [owner-side change preparation](EPGD-IMPORT-CONTRACT.md#8-conditional-owner-side-change-preparation-iptv6j) now preserves foreign/manual channelmap bytes, accepts replacement only of exact previously owned rows, rejects conflicts, and fingerprints both XML and map snapshots and the desired result. Mapping-only changes explicitly require targeted reimport handling. Eight focused tests PASS. No live writer, reload, hash invalidation or import is enabled; installed owner integration is still required.

**IPTV.6k status 27.12.2026:** read-only local backend discovery in the existing Python helper, `--discover-backends` (see [contract section 9](EPGD-IMPORT-CONTRACT.md#9-read-only-backend-discovery-iptv6k)). ExtEPG XMLTV API/readiness and running epgd/loaded XMLTV plugin evidence distinguished from actual import. Ten focused tests PASS, including isolated CLI, HTTP and procfs fixtures. No automatic switching, new service, privileges or polling. Existing ExtEPG route remains unchanged. Per-source selection, UI/status/SSE connection, installed backend validation and epgd publication remain open; 6k is partial.

**IPTV.6h/j/k/l review 28.12.2026:** Claude candidate patch and bundle verified against main; read-only epgd mapping/publication proposal and DST regression integrated. 13 guide and 2 recording tests PASS (UNIT/CONTRACT and isolated CLI composition). Live owner writer/backend switching deliberately not integrated: reproduced journal replay during unchanged check and deletion of unrelated configured hash; MLD first-N map ownership, effective service permissions, atomic multi-file coordination, scoped recovery and confirmed reload/readback remain unresolved. Existing ExtEPG, IPTV.2, scheduler, services and permissions unchanged. Continue with actual owner integration; no phase closed or real epgd support claimed. See [EPGD-IMPORT-CONTRACT.md](EPGD-IMPORT-CONTRACT.md) section 11 and [EVALUATION.md](EVALUATION.md).

**IPTV.6l recovery preparation 28.12.2026:** [read-only owner snapshot reconciliation](EPGD-IMPORT-CONTRACT.md#12-read-only-owner-snapshot-reconciliation-iptv6l) classifies unchanged, not applied, partial XML/map updates, completely applied bytes, foreign changes and unreadable/missing snapshots against the exact prepared target and fingerprint. 14 guide tests PASS (UNIT/CONTRACT and isolated helper fixtures). No automatic replay, live write, hash deletion or import confirmation. Live owner coordination, native readback and real MLD/yaVDR acceptance remain open; 6j/6l are not complete.

**IPTV.6j owner inventory 28.12.2026:** [read-only local diagnosis](EPGD-IMPORT-CONTRACT.md#13-local-owner-inventory-iptv6j) now inventories an explicitly supplied effective epgd configuration directory, local/remote XMLTV input, configured acquisition hook, configured MLD count, map/input/candidate-hash file metadata and an optional existing updater script fingerprint. No credentials, source URLs, hook commands or paths are returned; no script executed or remote input fetched. 15 guide tests PASS (UNIT/CONTRACT and isolated helper fixtures). Actual MLD/yaVDR operator-selected configuration and updater evidence, effective service permissions and the coordinated owner write/reload/import/readback remain open; no publication is enabled.

**IPTV.6h/j/k corrected V3 source integration 28.12.2026:** several sources per epgd through a private registry beside the existing checkpoints, shared foreign input, source-scoped applied projections and recovery, validation under the target lock, guarded backend switch; the channelmap, hashes and signals are never touched ([contract section 14](EPGD-IMPORT-CONTRACT.md#14-publication-without-a-channelmap-writer-third-candidate-28122026)). 37 focused guide/publication/recording tests PASS (UNIT/CONTRACT); PRODUCTION-INTEGRATION, REAL-VDR and MLD NOT_VERIFIED. Open: applying the MLD owner hook against the real script, effective permissions, verified reload/import/native readback, UI.

**IPTV.6k follow-up 28.12.2026 (web discovery and status):** the existing authenticated administrator source-settings read now dispatches a bounded local backend discovery via the existing IPTV worker and staged helper. Opening IPTV EPG settings checks ExtEPG's default local API and epgd process/XMLTV plugin once, with an explicit recheck and source-scope cancellation. The private last publication checkpoint is displayed as a separate redacted observation; a prepared/interrupted checkpoint or a successful handoff is never called a native import. No automatic backend switch, new permission, provider fetch, polling or configuration mutation. Focused Python, C++ parser/result-schema and public-v1 client/DOM tests PASS. Explicit durable backend selection and publication approval in the UI still need the actual owner-configured epgd target/ExtEPG endpoint and server-job integration; do not save a cosmetic preference that cannot route publication safely. Installed daemon, effective MLD/yaVDR paths/rights and actual reload/import remain NOT_VERIFIED.

**IPTV.6k follow-up (explicit backend selection):** the existing versioned per-source guide settings now accept a fourth optional field (`extepg` or `epgd`; `server` resets to the legacy three-field setting). The web EPG settings save the chosen target for the next expressly approved publication. The actual guide helper selects that adapter for preview/publish; epgd still needs the operator-supplied target paths. The scheduled job follows the already approved checkpoint while a different desired backend awaits approval, not the unapproved preference. Existing source/guide/target fingerprints, coverage, explicit switch and epgd-removal contracts remain intact. Legacy edits preserve an existing stored choice; existing three-field sources and their timer routing remain unchanged. No new table, service, privilege, automatic switch or path discovery claim. Focused Python CLI and browser/client tests PASS; repository persistence regression added (SQLite-backed C++ run NOT_VERIFIED locally, development header missing). Browser-triggered publication approval, actual MLD owner integration, effective service permissions and verified import remain open.

**IPTV.6j follow-up (MLD owner hook, 28.12.2026):** inspected upstream MLD updater at `8b34d35c` and prepared a concrete optional source patch plus staged owner adapter ([contract section 16](EPGD-IMPORT-CONTRACT.md#16-concrete-optional-mld-channelmap-owner-hook-iptv6j)). Native first-N processing runs on a private map after removing old Suite rows; the validated fragment is added afterward, native/manual precedence stays intact. Atomic single-map replacement, metadata preservation, concurrent-edit detection and failure/withdrawal fixtures tested. 44 focused Python tests PASS (UNIT/CONTRACT and isolated updater fixtures). Source patch dry-run against exact upstream context excerpts PASS. The addon contract itself passes; the broader check and test-docs stop at an unrelated Media Tools first-install denial-message test, reproduced on unchanged main on Debian 13. The full MLD package and actual owner coordination, effective rights and native import remain NOT_VERIFIED. No Suite-side map writes, service changes, upstream push or production installation. IPTV.6j is partial.

**IPTV.6k/6h follow-up (explicit browser handoff):** the existing source settings now provide complete-source EPG preview and an explicit publish confirmation, including the ExtEPG-to-epgd switch warning ([contract section 17](EPGD-IMPORT-CONTRACT.md#17-explicit-browser-preview-and-publication-iptv6k6h)). The new operation uses the current private timer target configuration, existing admin/CSRF/write policy, bounded IPTV worker, durable operation journal and SSE; scope, feed, provider file version and target config are rechecked. No automatic switching/replay, channelmap writes, service changes or new permissions. 47 focused Python tests, composed Web DOM and Public-v1 JS client tests, focused C++ mutation/browse parser checks PASS; worker syntax PASS. SQLite-backed worker/security tests and full daemon compile pending hosted CI; real MLD/yaVDR owner adoption, effective rights and native import/readback NOT_VERIFIED. UI handoff source integration is implemented; IPTV.6j/6k/6l remain partial pending real acceptance.

Origin: Pit (P3f), MLD forum post #260, 26.12.2026. The suggested epgd file/channelmap/import mechanism is a candidate to verify, not an already implemented or tested contract. Treat IPTV.6f and 6i–l as high-priority EPG work; independent IPTV.2 work may continue.

Eismann Java/Vaadin and iptvdb are reference projects, not mandatory dependencies. No unlicensed source or data copying; verify upstream data and logo rights before reuse. No new persistent tables, services, permissions or gates without existing required approval. Prioritize IPTV.2a–e, then IPTV.6d–l and IPTV.7 real acceptance, followed by IPTV.8–13 (VOD, acquisition, catch-up, additional providers, clients and packaging). Independent existing verticals remain usable; this order is not a new gate.

## Direction and execution priority (historical)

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
| IPTV.6 | XMLTV/provider guide published through optional Extepg or epgd adapters into native VDR EPG and Suite readback; verify actual backend contracts first. Multi-source/region mapping, timeshift offset, DST/midnight, unchanged-data avoidance, partial/failed refresh preserves valid events, cancellable acquisition if supported by existing owner. Timeline/now-next only visible channels/time window; replay actions only for eligible archive events. |
| IPTV.7 | Native timers/searchtimers/recordings for imported channels using existing intent/assignment/readback, native VDR recording, playback, capacity/conflicts, no second recording scheduler. Real VDR proof distinct. |
| IPTV.8 | Xtream/M3U VOD movies/series, stable source-qualified catalog, provider metadata normalization, existing artwork/TMDB, bounded search/page/season/episode projections, collections, watch progress, next episode across seasons; expose the existing VOD views through a distinct Online-Videothek entry, separate from local Videothek and recordings ([UX roadmap](../../docs/planning/ux-roadmap.md#produktentscheidung-lokale-videothek-und-online-videothek-getrennt)). Alternate authorized sources only with proven content/edition and timeline equivalence. Do not start Phase 70 recommendations. |
| IPTV.9 | Authorized VOD/catch-up acquisition via existing operation/SSE lifecycle, recoverable staging, cancel/restart, explicit partial/failure, no-overwrite finalization and existing Media Tools preview/import, native info/index/readback, metadata preservation and duplicates. UX: eligible Online-Videothek film/episode details offer explicit Importieren with destination and applicable quality, progress and confirmed local result (not a local recording before import); optional later season import with per-episode results. See [UX roadmap](../../docs/planning/ux-roadmap.md#produktentscheidung-lokale-videothek-und-online-videothek-getrennt). No new download service or recording writer without approved evidenced need. |
| IPTV.10 | Provider catch-up/archive: M3U source/shift/other observed modes and Xtream variant resolution; exact UTC/timezone/DST, eligibility window, provider availability, explicit playback or authorized import, expiry/error and resume only where supported. Use tested upstream fixtures as reference; distinguish provider archive from VDR timeshift. |
| IPTV.11 | Stalker/Ministra (MAG), third provider adapter: simple source settings with portal URL and authorized MAC/device identity; supported login/session lifecycle, bounded automatic session recovery and short-lived link refresh; paginated live channels/groups and EPG; movies, series, seasons and episodes in the existing Online-Videothek; provider-supported catch-up/archive using IPTV.10 contracts. Reuse source-qualified IDs, existing catalog, refresh owner, MediaSession, artwork/metadata, favorites and watch progress; no separate player or catalog. Test supported portal/version variants with fixtures, session expiry/recovery, pagination, unavailable capabilities and last-good retention; record real authorized provider and client acceptance separately. No unauthorized access, spoofing or bypass. |
| IPTV.12 | Web/PWA, native VDR OSD, SuiteOSD, Samsung and VIDAA parity through existing API v1. Readable D-pad/focus, restored browse context, current/next/next episode, real client cache/diagnostic contracts, actual device tests, client-specific format limits. No direct provider credential storage or second TV app. |
| IPTV.13 | Separate package lifecycle for yaVDR/Ubuntu and MLD, actual ABI and stage/install/update/remove without disrupting independent Suite functions/native channels; distribution-specific CI and real acceptance separate. |

**First vertical:** M3U source -> parsed catalog -> bounded page -> selected stream -> existing player -> stop/release. **Second:** selected channel -> native tune -> EPG -> timer -> VDR recording -> playback. **Third:** VOD -> authorized acquisition -> Media Tools -> real recording. No artificial all-phase dependency; preserve existing usable verticals during further work.

### Historical next work on the former branch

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

### Bounded HTTP/stream acquisition checkpoint (17.12.2026)

Product source `f21fdd919fb8b3d5cf7f7beeb5ea423f27003ea2`: `M3uHttpSource` connects libcurl or an already opened authorized input stream to the existing parser and per-source refresh lifecycle. The focused real loopback fixture passed; see evaluation for exact scope and provenance. No public URL fetch route or new secret storage. Metadata staging commit `2813833946e9844f295e849cc912ef89fbe00c8d` passed VDR-Suite CI #14224. The source-settings owner, durable source/entry identity, request-specific options, actual file upload, authorized API and shared MediaSession are still open. Existing Image Gallery source settings demonstrate daemon-owned atomic file replacement; the SeriesArtwork backend settings service has protected per-backend token files, and Media Tools has a separate root-owned path inventory. None stores IPTV source definitions or entry bindings; do not repurpose the media-import ledger or store credentials in public identity/metadata. Any new persistent field/storage design needs explicit maintainer approval under the root rules. No new DB table is proposed for the first source configuration.

### SQLite persistence direction (17.12.2026)

Following maintainer agreement with the SQLite direction, supersede the earlier file-only configuration proposal. Reuse the daemon's existing `Database` and transaction lease under ADR-0002/0050; the existing architecture guard already permits `core/addons/src/*Repository.cpp`, so no guard relaxation is required. Product implementation remains in `addons/iptv/`, with Core persistence integration in its existing owner. The following two-table layout is the bounded design candidate, not an installed schema or a completed production repository:

- `iptv_sources`: backend/source opaque identity, name, source kind, configuration revision and active catalog generation; lightweight inventory independent of playlist size.
- `iptv_catalog_entries`: backend/source/generation, stable entry identity, provider order, name, group, content kind, verified non-secret provider identity hint where available; indexed source/group paging. No raw provider URL, authorization header or password in normal catalog rows or public projections. Do not copy IPTVnator's raw credential columns or store a second whole M3U JSON in the central database. Preserve existing Suite favorites, history, metadata and EPG owners; no parallel stores.
- Private acquisition inputs and per-generation stream locators can carry credentials, including URL paths/query strings. Use the existing protected state/secret directory pattern (0700 directory, 0600 files, atomic publication) rather than assuming the central SQLite file is private. Resolve a locator only inside the authorized backend/source/session owner. Actual private input format, crash cleanup, file/SQL commit ordering and runtime composition still need implementation and tests. No changes to existing directory modes or permissions.
- Prepare replacement generations in bounded batches outside the interactive path; only publish a complete generation by revision-fenced short transaction after its private locator material is ready. A failed/stale refresh leaves last-good browse data visible; a changed source configuration must not permit old credentials to open a new stream. Old generations may be reclaimed after existing readers/session bindings no longer need them, with bounded cleanup/recovery. Identity reconciliation uses existing source-scoped candidate hints; never map ambiguity by URL/title/position alone. The paging cursor is generation-scoped, not a durable public identity.

This design is justified by IPTVnator v0.26.0 separating small metadata from large playlist payloads, and by the local indexed SQLite generation prototype in EVALUATION.md. No production table, new service, schema migration, API endpoint, grant or host change was performed in this checkpoint. Continue implementation of this bounded source/catalog owner and the first M3U browse/play vertical; do not add speculative extra tables for Xtream, Stalker, favorites or EPG now.

### SQLite repository implementation (17.12.2026)

Implemented the two-table metadata repository in the existing Core add-on persistence owner: `core/addons/include/IptvCatalogRepository.h` / `src/IptvCatalogRepository.cpp`. Commits `69afbd8c6b7d33a75da5ec71c9aa45fa7772e65f` (source metadata, generation staging, indexed paging) and `f491247db5c1e9fb638c44fd8fe3908b51773fe7` (abandon and bounded inactive-generation pruning). File-backed SQLite focused regression passed with the existing Database implementation; see EVALUATION.md. The previous prototype-only schema statement is superseded at source/test level, not on the host. Repository is not yet instantiated by the daemon. The first M3U vertical remains incomplete: protected configuration/locator publication and cleanup coordination, stable entry ID reconciliation/issuance, actual parser-to-repository refresh, API v1/SSE and shared MediaSession/frontend wiring are next. The repository takes caller-issued entry IDs and verified non-secret hints; it does not yet decide identity matches. No new schema beyond the approved two tables, no new grant, guard, service or host change.

### Approved Webfrontend product concept (17.12.2026)

The maintainer confirmed the proposed integrated IPTV media area. Follow the existing dark Suite styling, responsive navigation and media/player ownership rather than embedding IPTVnator or building a second frontend. The illustrated screens were concepts with sample data, not an installed feature.

| View | Intended interaction | Delivery |
| --- | --- | --- |
| IPTV main navigation | Dedicated optional module beside the existing media areas; visible when the add-on is actually available. Retain the mounted view and last authorized browse context during temporary provider errors. | IPTV.1/3/4 |
| IPTV Live TV | Source and group selection, paged searchable sender list, logos where available, selected channel and existing Suite player. Switch and stop release the previous stream; no duplicate player or silent provider retry. | First M3U vertical |
| Settings > Add-ons > IPTV | Add/edit/remove M3U URL and file sources, display name, refresh and actual source state; optional EPG URL, request options and automatic refresh as supported. Mask private inputs and never expose provider URLs in catalog/player client data. Xtream and Stalker input forms only when their implementations are available. | IPTV.1/3, later provider phases |
| Radio / favorites | Radio filter with shared playback; stable identities for user favorites and collections using existing Suite owners as they become available. | IPTV.3/4, coordinated shared collections work |
| Films / series | Media-Home-style poster grids, detail views, progress/resume, seasons and episodes, using existing artwork, metadata and playback components. | IPTV.8 |
| Home / global search | Optional IPTV rails and bounded search results from the same authorized indexed catalog, not separate catalog caches or provider requests per card. | Incremental after actual browse/play vertical |
| Native VDR integration | Selected IPTV channels imported explicitly after preview; then normal channel sorting, EPG, timers, search timers, native recordings and playback alongside DVB channels. Unimported IPTV catalog items remain separate from native channel inventory. | IPTV.5/6/7 |
| VOD acquisition | Explicit authorized acquisition and existing Media Tools import, never show provider VOD as already recorded. | IPTV.9 |

Use the existing deferred module pattern (`web/frontend/modules/iptv.js` proposed), add-on settings owner, versioned API client and SSE lifecycle. Reuse the Live-TV playback shell and MediaSession owner, with source-qualified selection resolved on the backend. Do not mount a standalone video player for IPTV. No new authorization, status polling, parallel EPG/history/favorites or artwork service. The first acceptance remains add M3U source -> refresh -> select actual catalog entry -> watch via existing MediaSession -> stop/release; do not make a dummy menu entry the deliverable. Only render supported data/actions; do not display fictional guide/codec/status information. VOD and other future sections are not prerequisites for this vertical.

### Persistent M3U acquisition and resolution (17.12.2026)

Product commits `43fc413abbfdeb4f986d28d3c44a07093caff73d` (private immutable locator generation) and `4cc4d01de413d0bd806226a5098eb53a01535ed8` (M3uPersistentCatalog composition). Existing HTTP/stream acquisition now publishes durable SQLite catalog generations only after fsync'd private locator files; resolution uses exact backend/source/entry ID, generation and active configuration revision, with HTTP(S) URL parsing and a second revision check. Same source revision + unique provider hint corroborated by unchanged name/group/kind retains entry identity across changed URLs and reorder; ambiguous/missing hints, changed display evidence or source revision do not silently rebind. Raw stream URLs and tvg-id hints are kept outside the SQL projection. Tests of the exact source passed with file-backed SQLite and a disposable loopback HTTP server; see evaluation. No new schema, permission, service or host change. Next: actual daemon composition and protected source-definition persistence, existing worker cancellation/admission and orphan-generation lifecycle, authorized API v1/SSE and Webfrontend, then real MediaSession. No automatic activation or independent player. Relative URLs, provider-specific stream options and EPG/artwork normalization remain open; only HTTP(S) locator resolution is supported in this slice. No production API or playback is claimed.

### Configured sources and indexed browse projection (17.12.2026)

Product commits `a15db52c6f14fe6db9ce6af11afab14fd3db73ba` and `6d81e057cfca21c2fa792785ff7feb8f8881bf31`: `M3uSourceRuntime` composes private M3U URL/uploaded bytes, SQLite source revision, existing durable refresh and backend-only locator resolution. Source creation prepares durable private bytes before inserting opaque metadata; revision edits prepare next-revision bytes before compare-and-update, never rewrite current bytes. Repository provides bounded indexed group pages with counts and literal ASCII-insensitive name/group search. Tests against exact source and actual disposable SQLite/HTTP server passed. No new table, protocol, permission or service. The runtime remains isolated: actual DaemonRuntime composition, installed payload/activation, canonical backend authorization, operation/worker cancellation and private generation reclamation, public API v1/SSE and MediaSession/JS wiring are still open. No automatic enablement or host changes. See EVALUATION.md.

### Daemon and authorized API v1 browse composition (18.12.2026)

Product commits `3c9719c7c0f157126918b661fcb29abc70fb49c3` and `4063ff0ae9d38b0b5d4b6021f393526c16a81707`: the existing daemon build now includes the IPTV source runtime and SQLite repository. Actual DaemonRuntime initialization owns these objects when the optional `modules/iptv.js` payload is present and the existing protected state directory is usable; shutdown releases them before closing the existing Database. No schema writes for metadata-only/absent IPTV. Core recognizes the IPTV package identity, and the existing audited administrator desired-state owner supplies GET/POST activation. Effective browse admission requires local enabled backend, current desired intent, live runtime and payload. The existing HTTP server and SecurityHttpGate route admin source inventory through global administrator Browser Session authorization, and library/groups/channels through existing per-backend channel/live authorization, exactly one backend. Deferred reads reuse the existing foreground backend read lane and recheck activation revision/runtime on completion. No source mutation, playback, new grants, polling, worker or additional DB instance. The optional executable UI package, protected refresh submission and lifecycle/SSE, source removal, actual Webfrontend/MediaSession and hardware acceptance remain open. The read API source-level composition is not yet a delivered end-to-end feature. See the README for the candidate API contract and EVALUATION.md for evidence. The partial public OpenAPI inventory has not yet been expanded/audited for these routes.

### Administrator source settings and shared client (18.12.2026)

Product `f612c4406c6426e1fba7165e5f6fd54ed9a5f8d0` connects POST sources to the existing administrator browser/CSRF gate and private revisioned M3uSourceRuntime, with bounded URL-only configuration; no implicit network acquisition. `fcafc29fe6ebc1ea8fadc41ccbccebe9c2305c9f` extends the existing shared reference/browser API client, preserving the frontend symlink and shared request transport. Parser and client path/payload helper checks passed; complete daemon/security/client fixture verification remains distinct. The `BackendPollingCoordinator` contract explicitly forbids mutation in foreground read or readback acquisition lanes. Do not execute a durable catalog refresh there. The existing generic MutationOperationRepository and MediaCalibrationOperationRuntime illustrate durable operation state and a bounded host execution worker, to be reused in the IPTV source owner without a parallel journal or service. Actual refresh submission, cancellation and authorization recheck before publication, SSE, optional UI packaging/mount, file upload, playback and production proof remain open. No new table, grant, gate, service or host change.

### Asynchronous refresh and existing SSE composition (18.12.2026)

Product commits `2adcdbcd373fcf3576c032485f85b401e19553aa`, `4bc59f20f78ba9504c49dae7f6c7704904341660` and `29c7204ab19b434b871d5538525b4fd1108e917f` compose the administrator refresh route with one bounded in-process source worker and the existing durable MutationOperation journal. No acquisition on the HTTP owner or mutation on the foreground read lane. Source revision, activation, administrator grant and backend generation fences precede publication; shutdown cancellation reaches the existing libcurl callbacks and staging. Idempotency replay returns the prior operation; interrupted execution is reconciled conservatively, never automatically repeated. Existing operation SSE reports lifecycle; the existing browser change feed now has a narrow backend-scoped `iptv` invalidation after configuration, activation or committed catalog changes. No credentials in event payloads, native channel invalidations or status polling. The shared client supports refresh submission. Local transport regression passes; the full new operation fixture, daemon build, real HTTP/Browser acceptance and CI remain separate evidence (see EVALUATION). The optional executable payload, actual frontend mount, removal/file upload, safe private generation reclamation and MediaSession playback are still open. No host change or automatic activation.

### Optional IPTV Webfrontend and package staging (18.12.2026)

Product `b6d85cbb00401de8939e101151e785b8974fb85e` mounts the real shared API client in the existing shell, lazily loads the IPTV module after authorized library/activation read, and places source administration in Add-ons settings. Bounded group/channel pages, search, source create/edit, refresh and operation status; no secret URL in browser projections, no second player or direct provider access. `6a1a7a3463d23775939810b273f25275bdebd908` adds optional Debian runtime staging using the existing package/registry/collision-check contracts, not base install or plugin-only. `c4ddae4f55bc56c91023b5a74eed6be5100d3e3c` corrects actual SSE composition: prefer existing shared helpers, otherwise use the current authorized browser/operation EventSource endpoints with the existing public URL adapter. The exact predecessor and main share a client-api.js blob without those helpers. Secure idempotency key generation also works in local HTTP where randomUUID is unavailable. Focused DOM fixture PASS; actual production shell/login/package/HTTP import proof is still pending. Native playback remains IPTV.4 through the existing MediaSession/Live-TV player; no dummy action or independent player. Next acceptance remains real configured source → import → browse → shared playback/stop, not CI alone. No host changes.

### IPTV.4 shared live runtime — private HTTP(S) TS input (18.12.2026)

The existing LiveMediaSessionRuntime now accepts a private HTTP(S) MPEG-TS locator through one cancellable libcurl transfer and the existing inherited-descriptor codec probe, policy, FFmpeg fMP4 worker, workspace and session/grant/stop/reap lifecycle. Compatible progressive H.264 is copied; no provider URL is passed to FFmpeg or sent to clients, and no VDR receiver is opened for this input. The existing M3U fetch shares the same TLS/redirect/proxy policy. HLS input is deliberately reported as unavailable: a loopback test showed that FFmpeg's nested HLS HTTPS segment fetch did not enforce the outer input's certificate verification. HLS requires a transport that preserves certificate verification for every nested request; no insecure fallback. Focused compiled fixture in the existing live-runtime test exercised a real HTTP connection, one acquisition, copy, H.264/AAC fMP4 decode, stop/connection cancellation, bundle/workspace release and explicit HLS refusal (PASS); existing M3U HTTP/file test PASS. The local execution environment forbids listening AF_UNIX sockets, so the subsequent pre-existing native socket cases require GitHub CI. This is a runtime slice, not yet a playable browser vertical: connect the authorized source/entry resolver to the existing session controller and browser player, reusing current backend/activation/permission checks and session paths. No new service, grant, gate, package dependency or host changes.

### IPTV.4 shared browser selection and playback (18.12.2026)

Source-level first vertical connected through the existing optional IPTV tab, shared Live TV browser player and MediaSession runtime. The Browser Session/CSRF route `POST /api/v1/addons/iptv/playback-sessions` reuses backend-scoped `media.live.play`, no new grant or independent player. The server verifies source revision and generation, then resolves the opaque selected entry to its private HTTP(S) TS locator. The exact same session issuance, fMP4 media gateway, profile, worker, lease and stop owner apply; a versioned, path-scoped cookie is issued and native receiver usage stays unchanged. Stop remains possible after deactivation; frontend disposal, source changes and generation changes close the active session before a new selection. Explicit VOD/radio and HLS input remain unsupported. The partial public OpenAPI inventory still needs coordinated IPTV coverage.

UNIT/CONTRACT: focused IPTV mount and shared Live TV browser tests PASS, including versioned MSE path and stop. Four changed daemon/HTTP translation units pass local syntax compilation. Security HTTP gate tests PASS; actual shared controller HTTP-TS session creation, ownership rejection, public cookie, stop/release and no native receiver use PASS in the runtime fixture. The full existing native runtime test cannot bind its AF_UNIX listener in this local execution environment; CI and installed/real-VDR source-to-picture acceptance remain outstanding. No production host change, main merge or automatic activation.

### IPTV.4 classic HLS input (18.12.2026)

The existing private HTTP input now handles clear whole-segment MPEG-TS HLS. It follows the first variant, resolves relative references after redirects and refreshes the media playlist according to its target duration. The next media sequence prevents repeated downloads across overlapping windows. Live playback starts up to three segments behind the edge. Finite playlists start at the beginning. All origin requests share the existing verified libcurl policy. The existing worker only receives media bytes. No additional player, service, grant or native receiver is needed. Adaptive switching, separate audio renditions, encryption, byte ranges, low-latency parts and fMP4 input remain open.

Focused runtime evidence includes a redirected master, relative segment resolution, copy and fMP4 decode, a sliding window with changed URLs, cancellation while waiting for refresh, non-HTTP rejection and Basic credentials limited to the expected origin. An untrusted self-signed HTTPS segment with matching IP SAN failed the handshake and delivered no bytes. These cases and direct TS passed locally before the subsequent native AF_UNIX listener assertion. Only the test target adds libssl for its loopback fixture. Full native CI and installed provider playback remain separate acceptance steps.

### IPTV.4 AES-128 HLS input (18.12.2026)

The existing HLS input now decrypts whole MPEG-TS segments using OpenSSL EVP AES-128-CBC with PKCS#7 padding. Identity key declarations use a private 16-byte HTTP(S) response and either the explicit IV or the big-endian media sequence. The key is reused within a declaration in one playlist snapshot, cleared when the declaration changes or the snapshot ends, and fetched again for new segments after a refresh. METHOD=NONE returns to plain TS. No key is passed to FFmpeg, persisted or exposed to the client. SAMPLE-AES and DRM remain unsupported. CBC does not authenticate media. Final padding failures terminate the input and cannot retract bytes already streamed.

Focused loopback coverage checks the decoded bytes across consecutive segments, key rotation, explicit and derived IVs, clear transitions, incorrect key sizes, invalid padding and an untrusted HTTPS key origin. Full native runtime and installed provider acceptance remain separate.

### IPTV.4 fragmented MP4 HLS input (18.12.2026)

The private input fetches a whole clear EXT-X-MAP through the same HTTP transport, validates the initialization box boundaries and supplies one multiplexed fMP4 stream to the existing inherited descriptor. The non-consuming probe preserves unaligned MP4 bytes and the worker selects the MOV demuxer with pipe-only input. The output remains the existing browser fMP4 session. A change of initialization URI ends the input; seamless switching, byte ranges, separate renditions and encrypted initialization sections remain open. The existing bounded probe can miss very late playlists. Installed provider playback is unverified.

Focused loopback evidence uses FFmpeg to generate real H.264/AAC fragments, checks the separate initialization and media requests, video copy, both output tracks and successful decode. The local execution environment still cannot run the subsequent native Unix listener cases.

### IPTV.4 HLS quality at channel start (18.12.2026)

The IPTV catalog offers automatic, 720p preferred and 480p preferred selection. The existing browser session owner carries the preference through reconnects. The backend ranks declared variants against actual client width/height and this preference, selects one URI privately and retains the original capabilities for adaptation. With no fitting declared resolution it uses the smallest declared video. Direct streams and single media playlists stay unchanged. There is no bandwidth measurement or mid-stream adaptation.

Local tests cover the mounted catalog button through shared MSE playback and stop, and the actual browser controller through a loopback master with audio-only, UHD, HD, SD and duplicate-resolution choices. Only the selected playlist and segment were fetched. Nested TLS tests now require libcurl peer verification failure and zero HTTP bytes at the untrusted segment/key server. The native Unix listener portion still needs hosted CI. Installed playback and device UX remain unverified.

### IPTV.3 Xtream Codes via M3U Plus (18.12.2026)

Settings can compose a private M3U URL from an HTTP(S) server (optional port and path prefix), username, password and TS or HLS output. Saving uses the existing versioned source mutation. Only an explicit refresh fetches the provider export. The normal catalog classification and playback restrictions apply to mixed lists. Editing requires re-entering the connection details. No credentials are read back, and the input mode is not persisted. Prefer HTTPS because the export URL contains credentials.

This covers providers with get.php playlist export. Native player_api.php account status, connection limits, supported format discovery and category queries remain open.

### IPTV.3 Native Xtream account and category client (18.12.2026)

The backend adapter can inspect a private Xtream export via player_api.php, preserving the path prefix and encoded parameters. It reads authentication, account state, expiry, current and maximum connections and TS/HLS capabilities. Active accounts can return up to 4096 live categories. A failed category query leaves account data usable and is distinct from an empty category list. No redirects, raw JSON, passwords or provider messages in the result. The existing IPTV tests exercise a loopback provider.

This client is tested independently. The current saved source is still an M3U URL without explicit provider identity. Next, preserve the explicit Xtream selection and invoke inspection on the authorized worker, then project status to settings. Do not probe arbitrary M3U sources. Installed provider acceptance remains open.

### IPTV.3 Xtream source and settings integration (18.12.2026)

Explicit Xtream saves now use kind xtream with the private M3U Plus export. Earlier m3u-url definitions remain unchanged. To opt in, edit the existing source, choose Xtream, re-enter connection details, save and refresh. Only the authorized refresh worker inspects the account. A missing player API does not prevent playlist refresh. Provider status is descriptive, not a local playback grant.

Enabled administrative source inventory includes a timestamped account snapshot with state, expiry, reported connections, format flags and live category count. Library clients receive no account object. Snapshots are runtime-only, bounded to 256 and keyed by backend, source and configuration revision. Refresh after restart or edit. No category names or credentials enter this projection. Tests cover identical URLs in both modes, revision changes, admin-only inventory and settings rendering. Real provider acceptance and native category browsing remain open.

### IPTV.3 Playlist selection (18.12.2026)

Refresh an existing M3U or Xtream export once to populate the new classification column. Earlier entries remain visible as unassigned. Settings opens Senderauswahl anpassen after successful refresh. Each source starts with all languages, countries and categories. Explicit selections match any listed language and intersect with the country and category choices. Unknowns can be selected independently. Counts overlap for multilingual entries, but the total counts each entry once. An exact provider group can override language until reset to automatic.

Derived codes use tvg-language and tvg-country plus conservative group and name conventions. These are estimates, not verified audio tracks. The current Xtream path uses M3U Plus. No EPG lookup or stream probing. Admin GET sources with sourceId and generation returns grouped counts and current choices (up to 8192 combinations and 1 MiB of labels). The existing admin source write stores selection changes with generation, source revision and preference version checks. Preferences apply across clients for that backend/source, before search paging and group counts. Internal identity reconciliation retains the complete catalog. This is a browse preference, not access control or a VDR channel import.

### IPTV.3 Native Xtream live catalog (18.12.2026)

Choose Xtream Codes (Live-API) to request account, live categories and get_live_streams on explicit refresh. Existing Xtream M3U Plus definitions keep their original import path. Native mode requires an active account and a valid category response. No get.php export is fetched in native mode. The same private connection definition supplies the origin, path prefix, encoded credentials and TS/HLS extension. Provider direct_source values are ignored.

Native entries use stream IDs for private identity hints within a source revision, plus the same generation checks, language, country, category and group overrides as M3U. Missing category matches remain ungrouped. Duplicate live IDs, malformed or empty responses fail without replacing the last good catalog. The loopback test covers both formats, filtering, correction retention, stable IDs and duplicate rejection. Installed provider playback and native VOD remain open.

### IPTV.4 Live navigation and reconnect (18.12.2026)

The browser can page backwards through filtered groups and channel results. Browsing alone leaves playback untouched. Previous/next sender selects playable live or unclassified entries, including the adjoining page. A page without playable entries requires explicit further paging. Search and group changes reset channel history. A late page response cannot start a new session after stop or another tune.

Reconnect reopens the same channel using the selected quality preference after the shared Live TV owner releases the old session. The displayed pixel dimensions come from browser video metadata and resize events. Local tests cover the mounted catalog, rapid switches, stop during a page request, shared MSE start/stop order and video size changes. Physical TV and installed provider acceptance remain open.

### IPTV.5 Read-only VDR import preview (18.12.2026)

In source settings, open VDR-Import vorbereiten on a current, enabled playlist. Select up to 100 filtered candidates across searches/pages. Radio and VOD are excluded. Unclassified entries, duplicates and equal normalized names are flagged for review. Read all public channel pages for this backend (up to 50,000 rows). Reject partial results, duplicate IDs, foreign rows and cyclic cursors. Recheck source generation and selection version. Subsequent comparisons in this view report changes by backend-scoped channel ID, including number/name changes. This compares Suite snapshots and cannot confirm fresh native VDR state. Nothing is written and no name match establishes a binding.

**Execution design for approval.** Public v1 provides channel reads and move. SvdrpChannelMoveExecutor only issues MOVC. Neither the tested manual NEWC nor the plugin ADDS command is a Suite execution contract. Unlike a bouquet rewrite/reload, propose append-only creation through a typed, backend-authorized NEWC operation with LSTC and plugin LIPT readback. Revalidate source, generation, channel identity, native inventory and collisions before dispatch. Store source/entry to native ID bindings only after verification. Reconcile uncertain outcomes before retry. Never move, replace or delete existing channels in this step. A credential-free local TS locator with an explicit lifetime and access boundary is required before provider streams can be used. No generic SVDRP command endpoint, direct channels.conf edits or automatic write on playlist refresh. Native creation, binding, tune and rollback validation remain open.

### IPTV.5 Authorized append and verified local TS route (19.12.2026)

The maintainer approved the append-only NEWC design. In IPTV settings, compare the selected candidates and explicitly confirm one unambiguous Live entry. No bulk write, channel replacement, move, automatic deletion or channels.conf write. POST /api/v1/addons/iptv/import accepts only backend, source, expected revision, generation, entry and saved selection version. It uses the administrator browser session, CSRF, backend write policy and durable actor/activation/generation checks. The existing worker serializes import and refresh under separate idempotency scopes. Dispatch is never replayed on startup.

The worker probes the private input and uses the configured local SuiteBridge SVDRP port. Both LSTC :ids and PLUG iptv LIPT must agree before allocating a free IPTV transport ID (10000 through 65535). The SQLite iptv_native_binding reservation survives process loss. Only an exact native definition and matching plugin number, ID, name and CURL protocol mark it verified. An uncertain dispatch is reconciled by reading only. A pending row with no native counterpart needs operator investigation. The native VDR state is authoritative. A successful operation does not guarantee immediate REST cache invalidation or a successful tune.

The daemon owns an IPv4 loopback-only relay on 127.0.0.1:18992, started on demand or restored for verified bindings. Linux /proc/net/tcp must identify the connecting socket as the local vdr user. No external service or provider secret in the VDR channel. Up to four simultaneous relay connections. The relay resolves the current private locator by backend, source, source revision and stable entry ID. Changing a source definition or losing its stable entry identity requires manual review. Disabling the add-on stops forwarding. Port conflicts, missing local VDR identity, non-local SuiteBridge or missing activation prevent use.

First supported inputs are clear single-program MPEG-TS with complete single-packet PAT/PMT and recognized video and audio PIDs. No fMP4 conversion. Unknown, radio, VOD, ambiguous, unsafe or duplicate channel names are excluded or rejected. A changed PID layout requires review. Automated tests use simulated VDR replies and synthetic TS tables, including lost acknowledgment, missing LIPT, mismatched readback, duplicate submission, restart and uid denial. Actual packaged plugin tune, timers and recording acceptance remain open.

### IPTV.6a — verified channel readback and local Extepg handoff

The IPTV channels page optionally includes nativeChannelId for a verified current
live binding. The web module asks public v1 epg/now-next only on demand for
that backend/channel. Existing EPG authorization, VDR and cache remain owners.
A stored binding does not guarantee that the channel still exists in VDR.

For a local operator running as the daemon user, with a trusted plain UTF-8
XMLTV file (64 MiB maximum, no DTD, full timestamps with UTC offsets):

```sh
python3 addons/iptv/extepg.py "$SUITE_DB" "$BACKEND_ID" "$SOURCE_ID" "$XMLTV"
```

Use the source ID from the admin sources response. Preview reads the SQLite
catalog and private locator index beside it, and prints a **fragment** for
review. Check VDR IDs against the current channel list. Never replace
channelmap.conf with this fragment. Use --map I-1-10001-1=One.de for a manual
override (repeatable), --minutes for an optional uniform correction and
--port for the local Extepg HTTP port. The M3U header hint is informational
for stored files or an explicit --playlist file. Network playlists require a
local copy for this hint. The operator supplies XMLTV separately.

After reviewing completeness, repeat with the printed --publish digest.
This sends the selected schedule to the loopback Extepg insertxmltvepg
endpoint under a dedicated iptv-<sourceId> source. Reimport can replace
existing data for that source. Review coverage before each publish, as a
shortened schedule can still be valid XMLTV. No retries on uncertain results.
Configure the proposed mappings in Extepg's web interface after ingestion.
A changed channelmap.conf can overwrite GUI mappings at server restart.
See [Extepg server](https://github.com/Zabrimus/extepg-server#etcextepgchannelmapconf).

Pending: production Extepg/VDR round trip, integrated administration,
automatic acquisition, unchanged/partial schedule detection across imports,
and archive eligibility. No service activation or second guide database.

### IPTV.6b — source administration and scheduled local XMLTV updates

Under IPTV settings select a current source and open **Fernsehprogramm
(XMLTV)**. Configure Off (default), 6, 12 or 24 hours, a signed minute offset
and optional one-per-line overrides such as I-1-10001-1=One.de. Only verified
imports from this source are accepted. Source replacement resets the settings.
The existing admin sources endpoint exposes guide and guideVersion on the
source detail only. The guide mutation pins revision, generation and its own
settings version. The wire format is hours|minutes|id=key,id=key.

An operator must supply a trusted, atomically replaced XMLTV file and run
the 6a preview and initial publish **after** enabling the interval. Use the
saved settings without --minutes or --map. Confirm the mappings in Extepg.
Run this command periodically as the daemon user (e.g. hourly from the
existing grabber job, using the same port as the preview):

```sh
python3 addons/iptv/extepg.py "$SUITE_DB" "$BACKEND_ID" "$SOURCE_ID" "$XMLTV" --scheduled
```

The scheduler is external. No new daemon or timer is installed. It can run
while the Suite process is stopped and checks durable IPTV activation, not
live backend availability. Disable the job before backend maintenance.
A per-source lock serializes publishers. A private checkpoint records the
approved scope, content digest, last check and merged time intervals.
Unchanged input skips the POST. Missing channels, lost future coverage,
expired schedules, changed mappings, offset, port, source or activation
revision and uncertain HTTP outcomes require investigation. For a changed
scope or pending outcome check Extepg first, then preview and explicitly
publish again. Schedule coverage cannot verify editorial correctness.
Still pending are provider acquisition, server job status in the UI and
validation with an installed Extepg and VDR.

### IPTV.6c — HTTPS provider, optional user timer and last result

The local XMLTV file path remains supported. For provider mode, select an
interval in the web settings. As the account owning the private IPTV files,
store a single trusted HTTPS URL in the database sibling directory
`secrets/iptv/<sourceId>.<revision>.guide-url` (0600, directory 0700).
Use the source ID and revision shown in IPTV settings. Never put a provider
URL in a unit, command line or log. Playlist suggestions are not followed.
Only public IP addresses on HTTPS port 443 are accepted. No redirects.
Plain or gzip XMLTV, max 64 MiB each before and after decompression.

Set GUIDE_SCRIPT to the absolute path of extepg.py, SUITE_DB to the absolute
database path, BACKEND_ID to the local backend and EXTEPG_PORT to the
loopback HTTP port (typically 8080). With SOURCE_ID set, run:

```sh
python3 -I -B "$GUIDE_SCRIPT" "$SUITE_DB" "$BACKEND_ID" "$SOURCE_ID" --provider --port "$EXTEPG_PORT"
```

Review the mapping and repeat with the printed --publish digest. A changed
feed requires a new preview. Check Extepg mappings as in 6a. A provider URL
change requires fresh approval. To automate with a running systemd user
manager for the same account, create a private environment file
`~/.config/vdr-suite/iptv-guide-<sourceId>.env` containing the four literal
assignments above (one per line). From the repository root:

```sh
install -Dm644 -t "$HOME/.config/systemd/user" addons/iptv/vdr-suite-iptv-guide@.{service,timer}
systemctl --user daemon-reload
systemctl --user enable --now "vdr-suite-iptv-guide@${SOURCE_ID}.timer"
```

The optional timer checks hourly with jitter. Only due updates fetch data.
For unattended operation the account needs an active user manager after
logout. Do not run both cron and the timer. Reload sources in the web UI
to see the last recorded result and time for this revision. This indicates
Extepg HTTP acceptance, unchanged data, failure or uncertain delivery.
Check the service journal for errors before a source snapshot is available
or when the timer is inactive. No live timer health or VDR readback is implied.

### IPTV.3 — scheduled playlist reconciliation

In IPTV settings select a current source and save a playlist interval
(Off by default, 6, 12 or 24 hours). This schedule is independent of the
XMLTV timer. The daemon checks one due local source per minute and submits
through the existing single refresh worker and operation journal. The first
attempt is due one interval after saving. Overdue work is checked on startup
after the first minute. Admission failures postpone the attempt five minutes.
Accepted attempts advance the due time even if the provider subsequently fails.
The setting shows the due time, not evidence of successful publication.

Admin sources detail includes refreshHours, refreshVersion and refreshDue
(Unix seconds). Save with kind schedule, input as a decimal interval string,
current generation, source revision and schedule version. Replacing the
source resets the schedule. Re-save after reactivation or changing the
responsible admin. Dispatch and publication check actor, grant, activation
revision, schedule version and backend generation. The timer never edits
the VDR channel list. Stable identities pick up rotated locators. A scheduled
candidate missing a verified native binding is rejected in full. Check
provider changes before a manual refresh, which retains its existing policy.
No disappearance protection is provided for unbound catalog entries.
Ordinary retired generations and abandoned candidates are cleaned up in
bounded SQL batches. Crash-orphan recovery remains separate work.

IPTV.7 remains reserved for native timer and recording integration.

### IPTV.7a — native EPG recording actions

For a verified IPTV channel choose **Aufnahme planen**. The browser requests
a single public v1 EPG window (12 hours, up to 192 entries) on demand.
Select a programme to open the existing EPG detail and search timer editor.
Opening the panel never submits a timer. The direct timer action requires
an eventId from the native cache. Before the existing ETag-protected intent
POST the client checks the selected backend, channel, event ID, title,
start and end against the fresh event and checks that the selection is
still live. No fallback to a provider ID, title match or manual timer.
Timer readback, conflicts, search timers, recordings and playback remain
in their existing modules. Navigation opens the respective module without
assuming that a matching recording exists.

Still pending: installed VDR proof of timer assignment, IPTV device capacity
and conflicts, search timer execution, actual recording and playback.

### IPTV.7b — recording status and capacity evidence

In an imported channel's programme detail, use **Aufnahmestatus und Konflikte
prüfen**. The two existing backend-scoped live reads run only on request.
Timer recording status requires matching native channel and event IDs and an
overlapping interval. The estimate counts concurrent distinct IPTV channel IDs
during the selected programme, excluding disabled timers and treating touching
intervals as disjoint. HHMM assumes browser and backend share local time.
Weekly timers and unsupported times are counted as unresolved. This excludes
live viewing, provider limits and future padding for a proposed recording.
The VDR conflict count is for existing timers across the backend. It does
not simulate a new timer or establish that a device is free.

Local read-only check, run as an account with journal and recording access:

```sh
python3 -B addons/iptv/check_recording.py
python3 -B addons/iptv/check_recording.py --channel "$VDR_CHANNEL_ID" --recording "$VDR_RECORDING_DIR"
```

The first command counts unique IPTV CardIndex startup messages for the
current vdr.service invocation. Missing journal data means unknown. The
second also checks the recording info channel and uses ffmpeg to decode a
short video and audio sample from 00001.ts. It cannot certify full duration,
end-to-end playback or tuner availability. No timer or service changes.
Real VDR acceptance and provider-specific concurrency limits remain open.

**IPTV.7b follow-up 30.12.2026 (native recording evidence):** the same
operator-only diagnostic optionally checks the exact native EPG event ID,
Unix start and duration in the recording's `info` E record (take these
values from the selected native EPG event, not the recording's own metadata
or the XMLTV/provider ID). It also supports a user-selected numbered
native TS segment and an offset *within that segment*. The old default
still checks the first segment without requiring an E record; the new
checks are not an application or recording availability gate.

```sh
python3 -B addons/iptv/check_recording.py \
  --channel "$VDR_CHANNEL_ID" --recording "$VDR_RECORDING_DIR" \
  --event-id "$NATIVE_EVENT_ID" --event-start "$NATIVE_EVENT_START" \
  --event-duration "$NATIVE_EVENT_DURATION" --sample-segment 1 --seek-seconds 10
```

Choose an offset known to be within the selected completed segment.
A successful result confirms the expected channel and recorded EPG
metadata plus decoded video/audio frames in the short local sample
following FFmpeg's seek. It does not assert exact frame placement,
full recording integrity, VDR index correctness, timer causation,
search timer fulfillment, browser playback or free devices. Missing
metadata, mismatching events, unavailable/short segments or a failed
decoder are diagnostic observations, not reasons to mutate or reschedule
anything. The 17.12.2026 native recording can be checked without repeating
the recording (omit event arguments if the original native event was not
captured). Unit/contract and real FFmpeg synthetic MPEG-TS audio/video
and offset tests PASS; installed VDR, real EPG event-recording correlation
and actual playback/seek remain NOT_VERIFIED. No new services, gates,
permissions, packages or runtime dependencies.


### IPTV browser update (21.12.2026)

The channel endpoint accepts an optional `entries` list of 1–100 comma-separated
lowercase hex entry identifiers (32 digits each, without the `iptv_` prefix).
The server intersects this list with the existing authorized backend, active
source generation, saved selection, group and search. The initial channel
page includes `total` for that intersection. Later pages use the existing
position cursor. Group names in requests retain the provider spelling.

The star stores only opaque entry identifiers in this browser, scoped by backend
and source. Accounts sharing the same browser profile share the list. A changed
entry identity requires marking that station again. Storage failures are shown
and keep the selection in memory. Refresh the playlist to regenerate language
estimates. Explicit language tags take precedence over title hints.

Empty HLS startup windows may be refreshed three times before reporting
`iptv_hls_no_segments`. An ended empty window or zero target duration with no
segments returns the same reason immediately. This behavior was tested with
local synthetic playlists. Real-provider availability is still unverified.

### IPTV.3/4 · Browser navigation and ordered favorites

The browser remembers list or grid mode per backend. In the favorites view,
move buttons exchange adjacent visible stations in the saved order for that
backend and playlist. Home and the browser resolve up to 100 opaque IDs in
batches of 50 through authorized catalog reads and apply the order after
filtering. This does not reorder native VDR channels.

Recent viewing keeps up to 20 distinct IDs per playlist in the mounted view.
Only the active video playing event counts. Clearing history, revocation or
leaving the module removes the corresponding history. No history is persisted.
The mock DOM regression includes 51 favorites, Home order and playback events.
Real-device keyboard, touch and playback acceptance remain open.

## IPTV.8a — VOD catalog (30.12.2026)

Implemented at source level:

- `IptvVodCatalog.h`: movies, series, seasons and episodes; title, year, language and quality normalization; bounded search and offset pages (at most 100).
- M3U: only entries already classified as VOD by existing explicit hints. `SxxEyy` / `1x02` names form series. `tvg-type=series` without a marker is counted as skipped.
- Xtream: movie and series lists all-or-nothing; episodes per series on demand. No stream URL is built, `direct_source` is ignored.
- IDs are source-scoped. Provider numbers are used for Xtream and numeric `/movie/` or `/series/` M3U files; otherwise a title key. Equal M3U titles are kept apart by path, so their IDs change when a twin appears or the path changes.

Test: `make test-addon-iptv-vod` (loopback fixtures only).

Open for the next slice:

- Persisting hierarchy, IDs and metadata needs an approved schema decision; the current table holds flat rows only and M3U entry IDs there are unchanged.
- Refresh wiring, backend route, UI, artwork/TMDB (provider image URLs are not taken over), collections, progress, next episode and playback.
- Search folds ASCII case only; offsets are valid for one catalog snapshot.
- Real Xtream panel and M3U acceptance: NOT_VERIFIED.

## IPTV.8b — VOD persistence and search (30.12.2026)

Implemented: `IptvSearchFold.h` folds ASCII, Latin-1, Latin Extended-A, Greek and Cyrillic for entry, group and VOD search. No accent stripping, `ss`/`ß` equivalence or Unicode normalization. 100,000 rows, one-hit search: 74 ms against 72 ms before (one local run reported by the patch author). Focused VOD and SQLite catalog repository tests PASS on the imported candidate; full daemon, real provider and browser acceptance remain NOT_VERIFIED.

Already durable without change: M3U VOD entries as flat `kind=vod` rows with search, groups, paging and last-good generations.

Implemented after explicit maintainer approval on 30.12.2026: persistent movies, series, seasons (derived from episodes), episodes and normalized metadata in the two approved tables and their associated indexes in the existing SQLite database. No unrelated schema changes, new services, gates or permissions.

Approved design (two tables, no new service or database):

```sql
CREATE TABLE iptv_vod_state (
  backend_id TEXT NOT NULL, source_id TEXT NOT NULL,
  revision INTEGER NOT NULL, generation TEXT NOT NULL,
  PRIMARY KEY (backend_id, source_id));
CREATE TABLE iptv_vod_entries (
  backend_id TEXT NOT NULL, source_id TEXT NOT NULL, generation TEXT NOT NULL,
  vod_id TEXT NOT NULL, type TEXT NOT NULL, series_id TEXT NOT NULL,
  season INTEGER NOT NULL, episode INTEGER NOT NULL, title TEXT NOT NULL,
  search_title TEXT NOT NULL, category TEXT NOT NULL, year INTEGER NOT NULL,
  rating INTEGER NOT NULL, language TEXT NOT NULL, quality TEXT NOT NULL,
  plot TEXT NOT NULL, container TEXT NOT NULL, provider_id INTEGER NOT NULL,
  PRIMARY KEY (backend_id, source_id, generation, vod_id));
CREATE INDEX iptv_vod_browse ON iptv_vod_entries
  (backend_id, source_id, generation, type, search_title, vod_id);
CREATE INDEX iptv_vod_episodes ON iptv_vod_entries
  (backend_id, source_id, generation, series_id, season, episode, vod_id);
```

- A separate VOD generation keeps a VOD failure from blocking or replacing the live catalog. Publication is revision-fenced; a failed refresh keeps the previous generation.
- The existing source refresh operation and schedule drive it. No second scheduler.
- Xtream episodes are loaded per series on demand, written into the active generation and carried into the next one for series that still exist.
- No URL or credential column; stream locators stay in the existing private files.

Delivery evidence (30.12.2026):

- M3U file/URL derives VOD from the already acquired playlist; Xtream fetches its own VOD lists on the existing refresh owner. Xtream playlist-only input without a working player API retains the flat catalog and any last-good hierarchy.
- Per-source VOD generations are independent of live catalog generations. Failed and cancelled publications leave last-good visible; stale revision/generation writes are rejected. Initialization removes incomplete staging rows. Persisted Xtream episodes carry forward only for matching series in the same revision. Provider numeric IDs are stable for unambiguous rows; nonnumeric M3U duplicates use a private-locator-derived opaque discriminator, so adding another title variant does not change an existing ID. Changing a nonnumeric URL path/host or ambiguous numeric provider IDs can change identity; no inferred cross-provider identity.
- Existing authorized browse routes: library/inventory exposes `vodGeneration` and `vodCurrent`. Channels accepts that generation with `vod=movie|series|seasons|episode`, `seriesId` for seasons/episodes, `season` for episodes, bounded `limit`, `offset`, `search` and `group`. Only explicit `loadEpisodes=1` expands an Xtream series through the existing worker; normal browsing remains local. Stale fetches are fenced; failed episode fetch keeps the cached result with `episodeRefreshFailed`. Existing SSE catalog invalidation reused. No provider URLs, usernames/passwords or provider IDs in browse output.
- Focused C++17 tests with warnings as errors: SQLite repository (including reconnect, interrupted staging, revision fence, source isolation and episode rollback/carry), M3U/Xtream configured-runtime loopback, M3U persistent catalog, VOD projection loopback, browse API, refresh operation lifecycle; unchanged add-on access policy (22 checks) and activation intent (28 checks) PASS.
- No full daemon build or installation; actual HTTP integration, browser/client VOD UI, real provider acceptance, artwork/TMDB, shared playback and watch progress remain NOT_VERIFIED or not implemented. Next: existing artwork/metadata owner and VOD browser views, then existing playback/MediaSession and progress owners; no parallel services.


## IPTV.8c — existing TMDB metadata and artwork owner (30.12.2026)

- Reuse the canonical Public-v1 metadata resolver for movies, series and exact episodes. Optional `seriesOnly=1` resolves a series root using existing title/year evidence, without fetching a fictitious episode. Ambiguous results never select a provider ID; unknown results and provider outages leave the VOD catalog unchanged.
- Reuse the existing bounded title-match cache keyed by backend, credential digest, language, title, year and now media kind. No separate cache, credential configuration, service, schema, permission or polling.
- Shared reference/browser client supports the IPTV.8b VOD browse parameters (including explicit Xtream episode expansion), maps a selected VOD projection to the existing resolver, and retrieves the selected candidate image through the existing authenticated metadata artwork route. No external provider URL, IPTV locator or credentials in the client request. Existing metadata `recordings.view` scope applies independently of IPTV access; there is no newly granted permission.
- No automatic bulk provider matching, background full-library artwork fetch or recording metadata assignment. The next view must use visible/selected demand, cancellation on navigation, existing artwork rendering and retain the original catalog metadata when no confirmed candidate is available. Series artwork can be used for season-zero specials; exact episode resolution retains the existing positive-coordinate contract.
- Verification: actual focused C++ manual-recording metadata API runtime test (including prior film/episode/title/year cases and new series-root, cache isolation, ambiguous/no-match and invalid coordinates) PASS; existing TMDB poster materializer test and shared JS central metadata resolver and IPTV Public-v1 client tests PASS, including browse -> selected VOD resolve -> Suite artwork image and cross-source parent rejection. Full daemon build, real browser/TV rendering, live TMDB acceptance and production latency NOT_VERIFIED. No installation.
- Next: IPTV.8d VOD library views with source selection, movie/series pages, season/episode navigation and progressive existing artwork loading. No separate media player or metadata owner.

API contract: [Public-v1 metadata resolve and candidate artwork](../../api/public-v1-metadata-resolve.md).


## IPTV.8d — VOD library views (30.12.2026)

- Existing optional web IPTV module gains Live-TV, Films and Series modes using the same playlist picker. Film/series title cards show available normalized metadata immediately; search and paging use the independent persisted VOD generation (24 titles per page). No live catalog query or TMDB lookup is triggered by normal VOD browsing.
- Selecting a movie or series displays its detail and optionally resolves one candidate through the existing Metadata Core and authenticated artwork route. No external provider URL, second artwork cache, fictitious cover or per-card network fan-out. This slice deliberately shows artwork for the selected title rather than automatically matching every card; browsing a dense poster grid with a shared batch/cache contract remains a follow-up optimization.
- Series selection reads cached seasons first; an explicit series selection with no cached episodes may expand the current Xtream series once using the existing worker. Cached seasons are never expanded automatically if present; “Folgen aktualisieren” is an explicit refresh. Episodes use bounded pages (50), with season zero specials and exact parent identity. Specials retain the available series poster and native metadata. Provider errors retain last-good episodes and original metadata.
- Opening VOD does not start or stop existing Live-TV playback. Switching playlists preserves the existing playback-release behavior. No VOD playback or download button until the respective MediaSession/Media Tools contract is implemented.
- Source/generation changes cancel prior local reads, metadata and artwork; object URLs are released when the selection closes. Unchanged SSE updates do not reopen the view or repeat provider work. SSE resync reads the active cached hierarchy and current episode page without another provider expansion; unchanged episode buttons and artwork are retained. Revoked catalog access clears the displayed VOD data. No polling, new routes, storage, permissions, service or install changes.
- Focused validation: actual IPTV mount/settings fixture (existing Live-TV, EPG, favorites, alternatives and settings plus new VOD navigation), catalog logo, backend-scoped Public-v1 client and centralized metadata/artwork client tests PASS. New fixture asserts zero TMDB lookups during initial title page, one lookup for a selected title, no repeat for the same selection, no provider work on unchanged SSE/readback, explicit expansion only, source cancellation and object URL release, live playback continuity and revocation. Syntax check PASS. Real browser/TV appearance, deployed daemon, real provider, cold/warm timing and live host acceptance NOT_VERIFIED; no installation.
- Next: IPTV.8e VOD playback through the existing MediaSession owner (inspect supported input/container, seek and release contracts first), then IPTV.8f watch progress/resume and next episode. No standalone player.

## IPTV.8e.1 — private VOD playback resolution (31.12.2026)

- Existing Core catalog repository resolves one exact movie or episode by backend, source, current VOD generation, stored type and ID. Last-good browse rows remain visible but cannot resolve a stream against an edited source definition. No schema change.
- Existing source runtime resolves Xtream movie/episode locators from its protected revisioned export and the stored numeric provider ID and container. No client-supplied URL, direct_source, additional HTTP acquisition, live identity fallback, credential projection or new grant. Recheck the item after the private read. Unknown or absent extensions and ambiguous credential path segments are unsupported; the locator does not advertise container playback capability.
- Focused validation: file-backed SQLite catalog repository, Xtream provider loopback fixture, configured source runtime loopback fixture (including fresh runtime instance, exact request sequence, invalid scope/type/generation and revision changes) PASS; strict compiler warnings enabled. No stream was opened. No full daemon build, deployed daemon or real playback test.
- Remaining IPTV.8e: M3U VOD needs a durable opaque ID-to-private-locator binding scoped to the independently published VOD generation (existing live position alone is not safe after refresh/reorder). Reuse the existing private locator owner; obtain maintainer approval before extending its persistent format. The existing LiveMediaSessionController and MediaPlaybackContract explicitly model live/recording, not finite VOD; extend the shared MediaSession owner and playback contract for finite VOD, preserving current live/recording behavior and actual duration/seek/stop semantics. No standalone player, false live/recording identity or nonfunctional play button. Browser acceptance and IPTV.8f remain open.

## IPTV.8e.2 — private M3U VOD locator binding (31.12.2026)

- Maintainer explicitly approved the existing private locator format extension. The same owner and immutable file encoding now store generation-specific sorted opaque VOD ID bindings in 0600 `<source>.<vod-generation>.vod-locators` files in the existing 0700 directory. Raw URLs and credentials never enter the metadata database or public response. Lookup is binary search over the on-disk index, not playlist reparsing, network fetching or a full catalog scan.
- Private files are prepared and fsync'd before the independent VOD metadata generation is published. A rejected staged generation is retired; a successfully superseded VOD generation is retired independently of Live-TV; empty VOD generations require no file. Failed VOD publication preserves last-good metadata and locators even when Live-TV has already advanced. A subsequent Xtream publication also retires a superseded M3U VOD file. Crash-orphan reclamation remains the existing separate private-generation maintenance concern.
- Unified backend-only `M3uSourceRuntime::resolveVod` selects the actual stored source kind and exact current source revision and VOD generation. Only a selected movie/episode with an HTTP(S) M3U locator or supported Xtream locator resolves. Lookup rechecks the catalog after reading private data. Existing M3U projections created before this change need a normal successful playlist refresh to populate bindings; no guessed fallback or re-fetch on play.
- Focused validation with strict compiler warnings: private locator, SQLite catalog repository, persistent M3U stream and real loopback HTTP publication, configured source runtime (including Xtream) PASS. Covered reordered playlist with updated token, rejected stage after private preparation, last-good VOD despite independent live generation, exact source/type/revision, missing/symlink/invalid-mode/truncated files, restart, empty VOD and unsupported scheme. No actual provider media fetched, full daemon build, installation or real player acceptance.
- Next IPTV.8e.3: finite VOD MediaSession and existing playback owner integration; no parallel player or fabricated live/recording identity. IPTV.8f continues after playback.

## IPTV.8e.3a — finite VOD MediaSession transport (31.12.2026)

- Direct finite MP4 is the first implemented transport slice, not a relabelled Live-TV or recording session. Opaque source/VOD-generation/type/title identity, resource kind `iptv-vod`, profile `vod-progressive-direct`, contract mode `vod`, and protected Public-v1 `/api/v1/media/sessions/<id>/vod/video` use the existing issuance, grant, route lease and gateway. No new fields, tables, grants or service. The finite contract uses native in-session seek and pause/resume; actual duration and position remain unknown to Core.
- Extend the existing MediaFileSourceRegistry to accept a finite byte source, preserving the local music fd adapter and shared Range parsing. The private IPTV HTTP adapter verifies a small MP4 prefix and finite 206 range, validates exact upstream Content-Range and size on each browser range, and compares an ETag when the provider supplies one. One curl transfer per browser range with bounded 64 KiB pull/backpressure; no URL in public response, no whole-file cache, extra service/thread or per-chunk origin request. Revoke stops subsequent reads. This is container/transport evidence, not proof of codec decoding or real provider stability without a validator.
- Focused strict-build regressions PASS: actual loopback source to existing issuer/grant/route/registry/gateway (full/suffix/partial ranges, malformed/unsatisfiable ranges, wrong format, changed ETag, absent Range, revocation, exact origin request count), existing Music/Live/Recording MediaGateway test, existing issuance test and PlaybackContract test. New fixture integrated into existing test-addon-iptv-vod. Synthetic bytes only; no real media playback, daemon build or installation.
- **Not yet user-visible:** daemon IPTV create/stop admission and shared source lifetime composition are not wired to the adapter; the existing Browser IPTV playback route still creates Live-TV only. Next 8e.3b connects the authorized VOD source resolver to issuance/registration/stop/reap and the existing player lifecycle, with actual production entry-point regression. Browser MP4 codec compatibility, non-MP4/non-range sources and adaptation remain separate; no nonfunctional playback button or false Live fallback. IPTV.8f follows real playback.


## IPTV.8e.3b — authorized finite VOD presentation (31.12.2026)

- Existing Browser IPTV create/stop route admits opaque film/episode identities, checks exact authorized backend/current VOD generation and resolves only server-private locators. Bounded HTTP probe uses the existing foreground read lane when available; completion rechecks Browser permission and source identity. The same Public-v1 session cookie and protected MediaGateway carry byte ranges. Existing finite-byte registry/issuance/stop/reap owner serves music and VOD, without a new service, table, permission or credential. Deactivating IPTV closes active VOD sessions.
- Film and episode detail actions use the existing IPTV mount playback slot and common browser playback facade; selecting VOD does not start playback, explicit Play releases previous playback, and stop/source change/revocation/dispose release the session. Late CREATE is released instead of starting stale playback. Native direct MP4 controls; no live fallback, invented timing or second player slot.
- Focused strict C++ fixture PASS (actual create/stop API helper, cookie, issuer, gateway, synthetic loopback range origin, foreign actor/cross-kind denial, in-flight revoke); existing actual IPTV mount regression extended with common VOD facade PASS (movie/episode identity, release live, late CREATE stop). Full daemon compilation/hosted CI and productive provider/browser codec playback remain unverified. Only finite range-capable MP4 is supported in this slice.
- Next: real playback acceptance; then IPTV.8f progress/continue using established owners. Non-MP4/adaptation remains separate.


## IPTV.8f.1 — next episode (31.12.2026)

- Existing series detail offers “Nächste Folge abspielen” only when the current bounded catalog read shows a possible successor. Uses the same catalog identity, ordered page and published season list; skips duplicate episode numbers, crosses pages and existing seasons (including gaps), and uses the existing IPTV playback slot/session replacement. No autoplay on browse, refresh, SSE or season selection; no second player, polling, cross-source fallback, new API or persistence.
- Actual mounted IPTV frontend and shared finite VOD presentation regression PASS: explicit next action, duplicate number, page transition, within-page step, missing season number, end of series, previous session stop, and delayed next-page cancellation after leaving series. No browser/provider hardware acceptance or daemon build for this frontend-only slice.
- Remaining 8f: durable per-actor VOD progress, resume and completed status. Existing ContinueWatching owner and table currently model Recording truth (recording_id, backend_native_id, recording resolver and permission), with a position-zero tombstone. A resource-kind-aware extension must distinguish source-qualified VOD from VDR Recording without a second history, and preserve existing recording rows and API behavior. Explicit maintainer decision needed before changing persistent fields/protocol. Real direct MP4 acceptance remains open; 8e.3b hosted frontend failure is the existing disposeNativeGuideSettings missing-symbol regression; the focused gallery live-runtime job additionally lacks curl development headers. No claim of full green CI.


## IPTV.8f.2 — durable VOD progress, resume and completion (31.12.2026)

- Maintainer approved the existing ContinueWatching table/API extension. Add only resource_kind (default recording) and completed (default false) to continue_watching_state, preserving old rows, revision fences and native Recording identity/read/clear behavior. VOD uses its own typed source/movie-or-episode key in the legacy physical key column; never passes a VOD key to a Recording resolver. Exact actor/backend scope, existing shared CAS/idempotency and separate bounded VOD projection. No new table, provider credential field, service, grant or parallel history. Catalog refresh generation is not part of the durable item key; current catalog identity is revalidated for display/create.
- Existing authorized Browser IPTV endpoint supports per-item progress read, a current-source Weiterschauen projection, and active owned VOD session progress/atomic final progress-stop. Reuse existing ContinueWatching SSE invalidation. Old/missing/current-source-mismatched items are not exposed; progress conflict cannot overwrite a more recent checkpoint or keep a stopped session alive. No client-reported actor/native path/provider URL accepted.
- Native MP4 player resumes when metadata is ready, with explicit Von Anfang, saves positive positions on meaningful 30-second advances and pause/stop, and auto-completes only on actual native ended (no invented near-end threshold). Weiterschauen displays available unfinished titles (up to 50 recent current-source entries); Gesehen is shown in detail; no cross-provider resume, no automatic next playback, no polling. Pagehide issues one best-effort keepalive progress-stop; a competing write can win CAS.
- Focused validation PASS: existing Recording ContinueWatching suite plus old-schema migration and VOD independent actor/backend/source, CAS/replay/completion/recording cleanup isolation. Strict C++ disposable HTTP range fixture with real issuer/gateway, exact session scope/progress, projected available titles, expired cookie and release on conflicting final write. Exact ContinueWatchingApiRuntime translation unit syntax PASS. Actual mounted IPTV browser facade regression PASS (native metadata resume, restart, throttled progress, pause, final stop, completion, history, conflict, pagehide and existing next-episode flow). No full daemon build, productive installation, or real playback/codec acceptance. Older pre-migration daemon binaries do not understand typed VOD rows and may prune those rows if run again; existing Recording rows remain compatible with added defaulted columns.
- Next: real provider/browser acceptance, then remaining IPTV VOD transport/compatibility work according to the existing roadmap. No claim of full green CI.

## CI maintenance after IPTV.8f.2 (31.12.2026)

- Existing Gallery live-session runtime job failed at missing curl headers. Add the same libcurl development package as canonical CI and explicitly compile/link the existing Phase 65 runtime test with libcurl and libcrypto (the actual private IPTV input uses both). Exact IPTV HTTP input strict local compile/link smoke and workflow dependency/YAML verification PASS; full hosted live-runtime result still required.
- Existing Home Continue Watching VM fixture lacked the native Guide cleanup function called by the actual backend selection owner. Include the real cleanup helper and assert disposal of the prior backend's owner. Exact failing test reproduced and then passed locally; no frontend product change.
- Independent Media Tools pinned Worker fixture expected generic failure for exit 107 despite the established diagnostic contract. Assert the exact subtitle inventory diagnostic while retaining the unknown outcome assertion. Synthetic Worker exit and production classification smoke PASS; complete root-only isolated job not run locally.
- Resolute optional ZapCache/SuiteBridge package job still cannot download the exact historical ZapCache template version. Build of SuiteBridge and ZapCache library had succeeded before that download failed. Do not silently substitute an unverified package template or remove ABI/version checks. Resolve the package-source issue separately. No installation, full daemon rebuild, or claim of all-green CI.


## IPTV.8g — direct WebM/Matroska VOD compatibility (01.01.2027)

- Reuse the finite `vod-progressive-direct` MediaSession, private HTTP(S) range source, authenticated byte gateway and existing browser playback/progress owner. The single startup probe is now at most 512 bytes (formerly 32); MP4 signature support is unchanged. For EBML, parse the complete bounded header and exact DocType `webm` or `matroska` (not a filename, origin MIME, or byte substring). Return `video/webm` or `video/x-matroska` through the existing contentType field and HTTP Content-Type. No new public fields/routes, grants, persistent state, worker, polling or dependencies. Existing range/size/ETag, TLS, authorization, stop/revoke and 64 KiB backpressure remain unchanged. Preserve the legacy 422 reason `iptv_vod_direct_mp4_unavailable` for existing consumers; browser text no longer implies MP4 is the only supported source.
- Acceptance scope: finite HTTP range-capable files with a supported container header; actual client demuxer, audio/video codecs and seekability of the media timeline remain browser-dependent. A decoder error reports the compatibility problem and releases the same session, without a silent fallback. No claim that every MKV is browser-playable. Large/unrecognized/malformed EBML headers and HLS are outside this direct-byte scope. The existing Live HLS input is a linear private segment feed, not the finite seek/resume contract; Media Tools remux/import is a durable local recording operation, not a second VOD player. Finite adaptation/remux (including MKV codecs unsupported by the browser) and seekable HLS remain follow-ups.
- UNIT/CONTRACT and focused PRODUCTION-INTEGRATION: `make test-addon-iptv-vod` PASS (strict C++17 catalog and actual session/issuer/grant/gateway HTTP loopback, MP4 regression, WebM/MKV MIME, prefix/suffix requests, exact origin request counts, invalid EBML, unauthenticated access, revoke/stop). Additional local FFmpeg-generated VP8/WebM and H.264/Matroska fixtures traveled through the actual private HTTP source byte-exact and decoded with FFmpeg (PASS; not browser decoding). `node web/frontend/tests/test_iptv_mount.js` PASS (real mounted owner, MP4/WebM/Matroska response, resume/restart/progress, decoder-error release, no parallel player). Existing Webfrontend baseline: unchanged identities, browse/catalog, permissions, native player controls and timeline owner. IPTVnator’s pinned [README](https://github.com/4gray/iptvnator/blob/dfc2ddc7eeeb3c19d8e2b0033658e770168e3bce/README.md) lists built-in Web players and external MPV/VLC/IINA (experimental embedded MPV on desktop); Suite keeps its existing browser and server ownership rather than adding a desktop player. Exact competitor MKV/HLS codec and seek behavior is NOT_VERIFIED.
- Full daemon build, hosted CI, installed real provider/browser/device playback, native audio/subtitle codec coverage and real navigation/playback latency are NOT_VERIFIED. No installation. Earlier CI maintenance and IPTV.6/7 native acceptance remain open independently.


## IPTV.8h.1 — private Matroska/WebM FFmpeg adaptation input (01.01.2027)

- Compatibility-mode worker foundation: extend the existing common `FfmpegLiveStreamCommandBuilder` with a fixed, inherited-descriptor Matroska demuxer (also WebM). The same typed track maps, copy/transcode decisions supplied by the profile, software/VAAPI encoder options and fMP4 muxer are reused; no provider URL in FFmpeg argv, no second network reader, and no new service, persistence, route, grant or UI. Strip source metadata/chapters and restrict nested input protocols to pipe only. Preserve startup packets instead of applying the live MPEG-TS low-latency discard behavior. Native TS, native socket and fragmented MP4 command semantics remain unchanged.
- UNIT/CONTRACT: existing `make test-phase65-live-media-adaptation` PASS, including unchanged native/live policy and new EBML copy, audio-only transcode, software video/audio transcode and VAAPI command shape. Focused worker evidence: `make test-addon-iptv-vod-ffmpeg` PASS with generated two-second HTTP range fixtures, actual private source, shared process runner, real FFmpeg fMP4 output, FFprobe codec/frame count, full decode and exact origin request counts (one bounded probe plus one complete range). H.264/AAC Matroska is copied; H.264/AC3 Matroska copies video and converts audio to AAC; VP8/Opus WebM converts both to H.264/AAC. Both video-copy cases preserve all 20 decoded frame hashes; all three preserve the expected frame count. The test supplies explicit profiles; no runtime automatic codec decision is claimed. VAAPI command selection is covered, actual hardware encoding is NOT_VERIFIED.
- This is a linear worker-input slice, NOT a connected VOD compatibility presentation. The existing finite byte gateway requires a known output length and exact Range semantics; FFmpeg fMP4 output from a pipe has no such length/seek contract while it is produced. Do not fake it as a LiveChannel, Recording or direct byte source, discard resume, buffer entire feature films in the foreground-read lane, or expose provider credentials. Direct VOD (8g) stays unchanged. Next: prove an authorized seekable source input and codec/profile selection using the existing probe/MediaTranscodePolicy, then compose a finite adaptation/seek/lifecycle contract with the existing MediaSession and browser progress owner. A new cross-cutting session protocol or persistent state needs explicit maintainer approval before implementation; this worker slice introduces neither. Finite HLS remains separate.
- Full daemon build, hosted CI, production session integration, real provider/browser/device playback, subtitles, seek/resume and real hardware acceleration remain NOT_VERIFIED for the adapted mode. No installation. Earlier CI/native acceptance points remain independently open.

## IPTV.8h.2 — bounded EBML codec inventory and automatic compatibility planning (01.01.2027)

- Reuse the private finite HTTP range source for one exact-validator metadata range (at most 1 MiB, five-second acquisition budget); never update playback activity or use the provider URL as a subprocess argument. Supply only those bytes through an anonymous inherited descriptor to the existing shared bounded FFprobe process runner (five seconds, 64 KiB stdout); no named cache, public route, new service, grant or persistent state. Unknown/failed/revoked/unsupported input yields no compatibility evidence. Existing direct MP4/EBML issuance and browser behavior are unchanged.
- Extend the shared recording FFprobe inventory parser with a separate typed VOD EBML entry point and internal Matroska/WebM, VP8/VP9/AV1 and Opus/Vorbis descriptions without extending existing Recording/Live API codecs. Reuse MediaPresentationSelector for direct only with explicit matching client progressive/container/codec/range capabilities and unambiguous single-video/at-most-one-audio inventory. Restrict adaptation to the existing worker's H.264/AAC progressive fMP4 outputs; use MediaTranscodePolicy without changing its existing calibration or forced encoder behavior. No HLS fallback or new client capability evidence is invented.
- Focused validation PASS: `make test-addon-iptv-vod-ffmpeg` automatically identifies actual H.264/AAC MKV (remux), H.264/AC3 MKV (copy video, AAC audio), VP8/Opus WebM (transcode both using explicitly selected software mode); same full output decode, 20 frames and exact video-copy hashes. Positive direct selection from explicit matching fixture capabilities, rejection without supported output codecs/protocol or valid probe, existing uncalibrated automatic encoder rejection, exact origin range sequence and a >1 MiB probe-only fixture with revoked-source refusal PASS. Existing recording FFprobe parser, process runner (including inherited stdin), Live FFmpeg adaptation and media capability negotiation/fMP4 evidence tests PASS. Existing initializer warnings remain in shared tests.
- This is worker/decision evidence, not a productive automatic fallback; client capabilities in the fixture are explicit synthetic inputs, not measured browser capabilities. The byte prefix is not a seekable FFmpeg input, and adapted playback still has no finite output length/timeline contract. Next: prove bounded random-access private FFmpeg input without whole-film buffering, then integrate adapted playback with the existing MediaSession/ContinueWatching ownership and actual client evidence. Full daemon build, hosted CI, real provider/browser/device playback, subtitles, seek/resume and VAAPI encoding remain NOT_VERIFIED. No installation. Earlier CI/native acceptance points remain independently open.

## IPTV.8h.3 — authenticated random-access FFmpeg input (01.01.2027)

- Reuse the existing finite VOD byte source, session issuer/registry, MediaGateway range route, SimpleHttpListener, shared FFmpeg command builder and process runner. FFmpeg 7.1 does not accept the tested `-/headers` option-file syntax; a single owner-generated FFconcat entry with `inpoint` successfully performs real demuxer HTTP seeks (unlike outer concat `-ss`). The fixed loopback URL references an already-issued direct VOD session; the existing Suite media-authorization header is passed only through a small anonymous inherited stdin pipe, not argv, environment or a named script. Restrict nested inputs to Matroska/WebM and HTTP/TCP, disable proxy selection and redirects, and use the existing bounded read timeout. Only this worker invocation suppresses inherited FFREPORT so a protocol debug report cannot expose the grant; ordinary process behavior stays unchanged. FFmpeg never receives the private provider URL or credentials. Direct and recording/live paths remain unchanged; no new public route, service, grant, persistent state or permission check.
- `startVodSeekWorker` composes the existing typed profile, trusted script and shared worker spawn; the caller owns process/output lifetime. It is not connected to the public VOD issuer yet. The concat script's `inpoint` is a source-side restart position with demuxer/keyframe preroll, not an exact arbitrary-frame presentation promise. The present output is linear fMP4 from the seek point; do not pretend its incomplete output has a fixed length or existing seekable timeline.
- Focused validation on FFmpeg 7.1.6 PASS: `make test-addon-iptv-vod-seek` uses real in-memory session/grant persistence, authenticated production gateway, production TCP listener, private range origin, shared process runner and real H.264 Matroska. Seek to 30 s of a 40 s fixture at a keyframe. All 150 decoded output frame hashes equal local reference. Latest run transferred 3,044,977 of 6,249,916 origin bytes including the bounded codec probe; nonzero ranges reach the cue index and late source region. Early HTTP connections closed by FFmpeg during seeking are expected; no whole-file cache/download. Existing stop revokes input and prevents another worker from opening it. Invalid port and script-breaking credential rejected; no session credential or provider locator in FFmpeg argv/log, no provider-side forwarding of the Suite header, no report with FFREPORT set, and no use of a deliberately invalid HTTP proxy. Existing 8h.2 real FFmpeg fixture, process runner regression, and shared Live FFmpeg adaptation test PASS.
- Next: connect the worker to the existing MediaSession and ContinueWatching presentation owner with an honest finite/seekable output timeline, source-side restart and keyframe/preroll accounting; reuse an existing HLS or other established playback contract, not a second player or a mislabeled direct/Live route. The current gateway source route requires `vod-progressive-direct`; an adapted session must retain exact authorization without inventing a second grant or pretending its output is that source. Any genuinely new session protocol/persistence or permission changes require maintainer approval. Real provider/browser/device playback, subtitles, seek/resume in the actual browser, VAAPI, full daemon build and other FFmpeg versions are NOT_VERIFIED. No installation.
- Previous 8h.2 hosted runs: canonical CI and isolated add-on frontend graph failed the existing navigation-order assertion ("optional IPTV follows SearchTimers; Music still immediately precedes Image Gallery"); Gallery/package workflow failed the Resolute ZapCache/SuiteBridge package-template step. VIDAA and both Recording R2 focused workflows passed. Neither 8h.2 nor this worker slice changes frontend navigation or package templates. Current-head CI remains independently open.


## IPTV.8h.4a — shared browser VOD compatibility from beginning (01.01.2027)

- The existing authorized IPTV VOD create operation optionally requests the already established `progressive-fmp4` presentation profile. Direct MP4/WebM/Matroska remains the first choice. The existing provider foreground acquisition, bounded private EBML probe, common selector and backend Media Tools transcode policy select remux or transcode for H.264/AAC fMP4. The finite source registry owns the authenticated source, private workspace FIFO and shared worker; stop, rollback, revoke, idle reap and daemon teardown release them. The canonical MediaGateway exposes a distinct `/vod/stream.mp4` output for the same grant and session, while the worker reads the existing authorized `/vod/video` route. No additional permission, persistent store or player. The linear output has no promised byte length or full seek/restart support.
- Actual mounted IPTV player requests fallback once after native EBML decode/unsupported-format errors (3/4) only with existing MSE capability evidence. Starting from the beginning or having no saved position allows automatic fallback. Resume with saved progress instead offers an explicit compatibility restart, preserving the old position until the user chooses it. Same video owner, common MSE transport, cancellation and progress store; adapted EOF never automatically marks the title completed. Empty adapted initialization reports failure.
- Focused validation: real authenticated TCP gateway + private range origin + shared worker, full 40 s synthetic Matroska remux yielding identical decoded reference frames (600), prior late-seek regression (150 frames), missing credentials denied and revoked session/workspace cleanup; existing direct VOD HTTP/catalog, shared MediaGateway, workspace and playback contract tests PASS. Mounted IPTV fallback/restart/cancellation/empty-stream and shared frontend session synchronization PASS. Changed DaemonRuntimeInitialization.cpp syntax-only compile PASS; not linked or installed. Earlier 8h.1/.2 synthetic transcode coverage remains worker-level, not a claim of browser hardware support.
- Next bounded step: source-side adapted restart at the saved position using 8h.3, explicit source-to-presentation timestamp/keyframe accounting and verified worker EOF/completion, then HLS and further codec/container/device coverage. Arbitrary adapted seek/resume, real provider/browser/device playback, subtitles, VAAPI, full daemon build/link and hosted current-head CI remain NOT_VERIFIED. No installation.

## IPTV.8h.4b — bounded source-side adapted resume (01.01.2027)

- When the user selects Fortsetzen and native EBML decode fails, the same browser owner now requests compatibility with optional `resume:true` on the existing VOD create operation. Core reads the current actor/backend/source-qualified durable ContinueWatching position; callers cannot supply a source locator or restart timestamp in this request. The bounded existing private FFprobe inventory additionally reports container start time. The existing FFconcat inpoint is the saved position plus source start timestamp; the shared FFmpeg plan preserves concat-relative timestamps and discards decoded preroll with output-side `-ss 0`. This slice applies to an already selected software H.264 video transcode profile, not to copy/remux or unverified hardware paths. Policy and existing start-at-zero behavior remain unchanged; no forced reencode, change of permission, new route, service or persistent store.
- The adapted response carries the existing `presentationBasePositionSeconds` value from the saved checkpoint; the same browser player adds it to actual media-element playback time for periodic and final CAS progress. Direct/native resume remains unchanged. If this new resume mode is unavailable (copy-only video, hardware encoder, missing start evidence or checkpoint), the browser offers the existing explicit restart from zero; no silent rewind or overwrite. Adapted EOF still cannot mark a title complete. No advertised arbitrary seek or output length. Product comparison: this closes a bounded portion of the one-click resume behavior already present in native Suite playback; Kodi/Plex/ IPTVnator behavior for these exact adapted streams is NOT_VERIFIED.
- Focused validation PASS: existing real authenticated Matroska late-seek/remux tests (150/600 exact frame hashes, partial origin transfer, stop/revoke, credential containment); new private VP8/Opus Matroska fixture with nonzero source start (about 5 s) and 3 s keyframe spacing, resume at 7 s, actual software H.264/AAC fMP4 via same TCP MediaGateway and FIFO. 75 decoded frames (5 s), first-frame raw YUV MAE 0.393 versus local reference; both output tracks start at zero. Mounted test confirms automatic resume, failed-resume explicit restart, unchanged checkpoint, progress base+12, cancellation and empty stream error. Shared playback contract, FFprobe, Live adaptation, VOD FFmpeg and frontend synchronization tests PASS; changed daemon translation unit syntax-only PASS. Chromium executable was unavailable locally, so actual MSE decoding/timing, provider, VAAPI, full daemon build/link and final-head CI remain NOT_VERIFIED.
- Next: actual copy/remux restart/keyframe-to-presentation mapping without forced encoding, arbitrary replacement-session seek, confirmed worker EOF before marking completion, HLS and final real device acceptance. Previous 8h.4a isolated frontend graph failed the existing navigation-order assertion and gallery workflow failed the Resolute package-build step; no navigation/packaging change in this slice. No installation.

## IPTV.8h.4c — source-timed copy/remux resume (01.01.2027)

- Reuse the same durable checkpoint, private source, session/grant, FFconcat inpoint and selected copy-video profile. No forced video transcode, additional source probe, service, permission, persistent store or API route. The shared FFmpeg plan for resume with copied video uses `-copyts`, a known output timestamp offset, `frag_discont`, no edit list and no implicit negative-timestamp shifting. FFmpeg preserves initial absolute decode timestamps in `tfdt`; the fixed positive timestamp bias avoids wrapping initial negative B-frame DTS, including a restart near the film beginning. The prior keyframe remains in the output, not falsely rebased to the checkpoint. Existing decoded-video/software trim and start-at-zero paths are unchanged.
- The existing MediaPlaybackContract's `playback` object reports canonical `positionSeconds` (target), zero `presentationBasePositionSeconds` and an optional signed `presentationTimestampOffsetSeconds` (correction of the encoded media timestamps, only for this copy-resume path). The shared MSE SourceBuffer consumes this correction so native player time and CAS progress refer to source time; initial autoplay waits for the checkpoint to be buffered, decoder preroll does not trigger a history update, and cancellation before reaching it preserves the checkpoint. Arbitrary seek and completion remain unsupported/unconfirmed. Fixed a discovered 8h.4b integration error: the VOD owner previously read a flat playback base although the actual Core response nests it in `playback`; mounted fixtures now mirror the real JSON structure. No contract field changes for other resource modes. Direct VOD remains unchanged.
- Focused validation PASS (FFmpeg 7.1.6): existing authenticated TCP MediaGateway and private HTTP range origin, real H.264 (B-frames, 3 s GOP)/AAC Matroska with nonzero source start. Resume at 7 s retains keyframe 6.021 s (90 unchanged decoded frame hashes, 288 byte-identical AAC packets); 1 s retains 0.021 s keyframe (180 unchanged decoded frame hashes, 564 byte-identical AAC packets); video/audio source-relative PTS agree within 2 ms. Prior 150 late-seek and 600 full-film frame hashes, software resume, credential/revoke/cleanup and synthetic shared worker tests PASS. Mounted production owner tests confirm offset application, no autoplay before target, stop during preroll, same owner and normalized CAS progress. Shared playback contract, frontend synchronization, recording forward buffering, Live/HbbTV buffering and Live EOF regressions PASS. Actual MSE decoding/time behavior on a real browser, unusual GOP/discontinuities, audio-only conversion on resumed streams, actual providers/devices/VAAPI, full daemon build/link and final-head CI remain NOT_VERIFIED. Kodi/Plex/IPTVnator behavior for these exact adapted streams remains unverified; Suite's established direct resume is the behavioral reference.
- Next: arbitrary adapted seek via existing replacement-session restart semantics, confirmed worker EOF before marking completion, HLS, final device/provider acceptance. Previous 8h.4b canonical and isolated frontend CI failed the existing navigation-order assertion; separate gallery workflow failed the Resolute package-build step. No changes to those surfaces, no install.


## IPTV.8h.4d — explicit adapted VOD seek via replacement session (01.01.2027)

- The established VOD create operation now accepts an exact nonnegative integer `positionSeconds` only with the existing `progressive-fmp4` profile, mutually exclusive with `resume:true`. The current authorized source, bounded private probe, existing worker and source-relative keyframe/decoded-preroll paths are reused. Only the already supported copy-video or selected software H.264 transcode profiles with a known source start advertise `replacement-session-restart`; direct byte playback stays unchanged. No new route, grant, persistent state, gate, service or forced video transcode.
- The canonical browser owner exposes current source time, ±30 s and a typed target (HH:MM:SS or seconds). On a jump, save the actual played position with existing CAS, cancel the old transport and await the existing STOP response confirming the same session ended, then create the replacement in the same video element. A missing/failed STOP acknowledgment cannot issue a second worker; the user can explicitly retry or close. Copy playback waits for the target to be buffered; software uses the absolute presentation base. The requested position alone never changes durable progress. No invented full duration/seek window or slider: the bounded FFprobe container duration can include a nonzero start offset and is not sufficient evidence for a reliable end time. Seeking outside real content can fail; adapted EOF still does not imply completion.
- Focused validation PASS: actual authenticated TCP gateway/private range origin explicit jump to 7 s while durable history remains at 2 s (90 unchanged decoded frame hashes, 288 byte-identical AAC packets); retained copy resume at 1 s (180 unchanged frames, 564 identical AAC packets), software resume (75 frames), earlier late seek (150 exact frames), credential and cleanup fixtures. Parser rejects combined resume/seek, negative/fractional values and direct seek create; accepts explicit zero. Mount coverage: source-relative ±30 s on software, failed STOP prevents creation, retry and remux checkpoint preroll, same owner/transport cleanup and actual-position progress. Shared playback contract, frontend synchronization, recording playback and common/Live fMP4 buffering tests PASS. Actual software explicit seek media output is not separately fixture-decoded (shared resume path exercised); actual Chromium/MSE, VAAPI, real provider/device acceptance, full daemon build/link and final-head CI NOT_VERIFIED.
- Next: confirmed worker EOF before marking completion, HLS support through the common MediaSession/Media Tools architecture, reliable duration/full seek window if separately established, and end-to-end provider/device acceptance. Previous 8h.4c hosted CI failed the existing navigation-order assertion and separate Resolute package-build step; no changes to those surfaces here. No installation.


## IPTV.8h.4e — confirmed adapted VOD end and watched progress (01.01.2027)

- The established session source owner retains the exact FFmpeg exit outcome when its child is reaped (zero exit status only; failure, cancellation, missing child or revoked source do not confirm completion). Existing authorized VOD progress responses can additionally report `presentationCompleted:true` for that same active adapted worker. This is informational; the existing actor/backend/resource authorization, operation IDs, CAS and direct VOD progress semantics are unchanged. No new request format, route, grant, persistent state, service, polling or restriction on previous operations.
- The common MSE transport recognizes the complete finite FFmpeg `mfra` trailer including the final `mfro` size, after at least one appended media fragment and successful MSE end-of-stream. The existing VOD owner requires an actual playing/metadata-ready browser `ended` event after this transport evidence. It first saves the actual source position with the existing CAS; only the confirmed progress response with successful worker exit triggers the normal completed state mutation with the new revision. Worker termination alone, bare/truncated HTTP EOF, close/seek before playing the end, failed worker or conflicting progress cannot falsely mark the title watched. An unconfirmed worker keeps the actual saved position; no retry loop. Existing STOP/cleanup and direct native completion are unchanged, and an acknowledged completed state is not overwritten by final STOP. This does not claim that a provider-supplied, internally valid but shorter alternate asset is the intended full edition or establish a full source duration.
- Focused validation PASS (FFmpeg 7.1.6): actual authenticated TCP gateway and source worker success before/after response, failure via refused input connection, cancellation/revocation, wrong actor and unchanged ordinary progress semantics. Actual complete terminal `mfra/mfro` structures on all four full/remux/software adapted fixture outputs; previous 600 full-film, 150 late-seek, 270 copy-resume frame hashes and 852 byte-identical AAC packets, 75 software resume frames remain PASS. Mounted production owner tests: abort after transport EOF before playback end, truncated trailer, complete trailer without worker confirmation, confirmed completion via consecutive CAS and repeated ended/STOP preservation. Direct VOD catalog/HTTP/SQLite progress, common frontend synchronization, recording playback and Live/HbbTV buffering tests PASS. Real Chromium/MSE, actual devices/VAAPI/providers, end-of-film variants across FFmpeg versions, full daemon build/link and final-head CI remain NOT_VERIFIED.
- Next: bounded HLS-VOD compatibility via existing MediaSession/Media Tools (actual playlist/segment ownership and finite timeline evidence first), reliable duration/full seek window if separately established, and real provider/device acceptance. Previous 8h.4d Gallery workflow failed unchanged Resolute ZapCache/SuiteBridge package build; actual current-head CI is tracked independently. No installation.
