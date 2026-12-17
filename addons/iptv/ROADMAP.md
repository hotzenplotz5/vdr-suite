# IPTV — VDR-Suite IPTV Add-on

**Status 30.11.2026:** IPTV.0 source evaluation started; no runtime feature, activation, packaging or real VDR acceptance claimed. IPTV is an independent optional add-on, not numbered Phase 70.

## Branch and integration

Maintainer direction: develop IPTV on the Public API v1 basis, independently of external developers. Branch `work/iptv-addon` starts at `73f5b4d84f724dbec3d49a355a49ce339ce99aee` from `work/api-v1-finalisierung-f2-f8`, parent [PR #563](https://github.com/hotzenplotz5/vdr-suite/pull/563). The current main at kickoff is `9d6a3840640425c546573c7d6bc469a27c8612fe` (common ancestor `ba7def12ec9528802866991000c7173c45127014`; API branch 440 ahead/13 behind). BAS and Media Tools are already inherited. **Integration 30.11.2026:** main snapshot `eff6d44ed8f27a5af01ddad4bb0cf262abc09ed9` and API v1 snapshot `fc20a7983996c74853cbf8f781fce54771e29464` are merged into the IPTV branch. The earlier main-only changes are included; the active parent branches can continue to advance. The merges preserve the Public API v1 backend scope and event-driven frontend lifecycle without periodic status polling. Image Gallery source relocation is included. Source integration is not an executed test or runtime acceptance; exact-head CI and real tests remain to be verified. Use a real conflict-aware merge on the IPTV branch, never substitute an API tree as the combined result. Synchronize relevant API fixes and main changes; after the API parent merges, verify ancestry and actual IPTV-only diff before returning the PR base to main. No force push, changes to parent PR or main, or productive installation in this kickoff.

## Product and ownership

- Optional source catalog: IPTV-org public listings, user M3U/M3U8, Xtream and later Stalker. User sources work without the public catalog. No upstream developer participation required.
- Directly consume the documented IPTV-org data interfaces. Use an optional, locally retained public snapshot, not a mandatory remote service or a second control plane. iptvdb/Eismann are functional references only; do not copy/redistribute unlicensed code or generated data.
- VDR-Suite owns public identity, API v1, user/backend scope, authorization, durable operations and SSE. Reuse existing add-on registration, canonical catalog/cache, media session, Agent, EPG/Timer and recording ownership. No new gates, grants or security framework without the maintainer's explicit consent. Do not duplicate player, import, transcoding or job engine. Any new storage/service or cross-cutting abstraction needs concrete evidence and maintainer approval per root AGENTS.md.
- Native VDR remains authoritative for channels, EPG, timer and recording outcomes. Keep public logical source/channel IDs separate from VDR channel IDs and volatile external catalog keys. Provider URL and credentials stay on the server, not in public payloads/logs or channels.conf. Preview before user-selected channel import; preserve channel IDs across updates and do not overwrite independent DVB channels.
- Reuse the existing Media Tools verified native recording import for VOD/catch-up when authorized; an external acquisition/staging step must feed the existing import contract, not a new recording writer. No DRM bypass or assumptions of streaming/recording rights.
- Frontend status via SSE; scheduled upstream catalog/EPG refresh is a background data acquisition activity, not a frontend polling fallback. No separate player or frontend app. Existing independent functions remain usable during upstream outages.
- External plugin is a distro-aware optional native dependency. First test standard packaged plugin and modern Zabrimus interfaces; fork only for a demonstrated gap and explicit approval. No wait for upstream cooperation.

## Execution sequence

| Phase | Coherent deliverable and observable acceptance |
| --- | --- |
| IPTV.0 | Inventory and source/rights evaluation; exact distro/plugin availability, safe synthetic local MPEG-TS/HLS tune/record/EPG proof, map real API/Agent ownership. Source survey in [EVALUATION.md](EVALUATION.md); runtime proof remains open. |
| IPTV.1 | Add-on foundation using existing manifest/registry/handler lifecycle; API v1 schema and actual frontend composition. No self-activation, dummy handlers or new authority. |
| IPTV.2 | Optional IPTV-org catalog import; browse/search by language/country/category, logos and stream alternatives; deterministic identity and ambiguous matching; incremental or bounded snapshot replacement, last good data retained, no mutation of VDR channels. |
| IPTV.3 | User M3U/M3U8 and Xtream sources; groups, favorites, stream request parameters, account concurrency limits, source refresh and error handling. Test malformed/duplicate entries and large catalogs. |
| IPTV.4 | Existing MediaSession/player integration for live streams; pass-through/remux before transcoding when supported. Verify actual browser playback, channel switching, stop and release, connection-limit behavior. |
| IPTV.5 | Selected native IPTV channels via the existing VDR channel execution owner if supported; otherwise first document the precise gap. Stable VDR binding and local stream endpoint, no credentials in channels.conf; verify tune and readback. |
| IPTV.6 | XMLTV/EPG mapping for IPTV and existing DVB channels; keep DVB EIT default, allow chosen external provider; select regional variants explicitly when ambiguous. Evaluate standard xmltv2vdr/epgd and optional external grabber, no second EPG authority. |
| IPTV.7 | Native VDR timers, search timers and recordings for bound channels. Existing TimerIntent/assignment/readback; real VDR recording proof and playback, capacity and conflicts. |
| IPTV.8 | Xtream/M3U VOD movies and series when supported; pagination, search, metadata, artwork, existing playback sessions, resume. Catalog items are not native recordings. |
| IPTV.9 | Authorized VOD acquisition into backend-local staging then existing Media Tools preview/import operation; preserve metadata, duplicate behavior, native info/index/recording-cache readback; cancellation/recovery via existing operations and SSE. |
| IPTV.10 | Provider-supported catch-up/archive tied to EPG event, timezone and availability; watch or authorized import through IPTV.9. Distinguish live timeshift from provider archive. |
| IPTV.11 | Stalker/Ministra provider adapter, session/URL handling, capabilities and errors; no spoofing/bypass of provider access. Reuse existing common catalog/stream/EPG path. |
| IPTV.12 | Web/PWA parity, native OSD, SuiteOSD, Samsung and VIDAA via Public API v1; actual device tests and supported format limitations documented. |
| IPTV.13 | Separate packages, yaVDR/Ubuntu and MLD, install/update/remove without disturbing unrelated Suite functions or native channels; distribution-specific CI and real acceptance recorded separately. |

First usable vertical: one source → catalog → stream → existing web player → stop. Second: selected channel → native tune → EPG → timer → VDR recording → playback. Third: VOD → media import → real recording. Avoid horizontal scaffold-only work.

## Acceptance and exclusions

Synthetic fixtures first; prove actual production composition, focused tests, exact-head CI and real VDR separately. Existing evidence retained. No real provider credentials in repository/fixtures. No blind import of all public channels, no automatic replacement of existing channel lists, no direct provider dependency in TV clients, no new external application, no forced fork. No product change is claimed by this document.

## Main integration checkpoint — 04.12.2026

API-v1 parent PR #563 is merged into `main` at `e298a7059cc60dd53af0a04e78db0460ec9a8a28`; PR #568 already targets `main`. This integration preserves the existing IPTV branch history (previous head `c8c02a617358debd9d8c6cd78a9fc6732544cd31`) and the complete current main product tree, with the two IPTV-specific documentation files retained. The nine branch-exclusive commits consist of five historical integration merges, two IPTV documentation commits and two integration-test adjustments; no IPTV runtime implementation exists yet. The earlier Timer/SSE and Gallery test adjustments were checked against current main: main owns its current recording refresh implementation and matching guard, the scoped live Timer reader, relocated Gallery path, and retired recording owner assertion. No historical variant of shared product code or guards is reintroduced. Main VDR-Suite CI [47268274357](https://github.com/hotzenplotz5/vdr-suite/actions/runs/47268274357) passed all six jobs on the stated main SHA. This is baseline evidence, not CI or real VDR acceptance of the new merge. No production installation, new branch, permission, polling fallback or rule change.

## Independent development checkpoint — 17.12.2026

Maintainer direction: continue on the existing `work/iptv-addon` branch, independently of concurrent main work. Review relevant main changes before shared integration slices; no continuous merge churn, no main writes. Main observed at `ce4abf1472b54d5a4fd1655c5dfec7d50fc785dc` (596 commits ahead of the common baseline). The independent M3U parser is the first source-level component of IPTV.3, usable before native hardware acceptance and without claiming IPTV.0 or IPTV.1 complete. Keep catalog identities, transport, EPG and publication in their existing owners when integrated. Extepg integration must be checked before choosing an EPG path. IPTVnator and Dreaminator are reference implementations, not new runtime dependencies. No new AGENTS file or permission rules.
