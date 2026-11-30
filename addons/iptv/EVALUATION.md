# IPTV.0 — Source evaluation (30.11.2026)

## Verified source observations

| Source | Evidence and relevance |
| --- | --- |
| [IPTVnator](https://github.com/4gray/iptvnator) | GitHub metadata MIT, README blob `d710b1081e1ae0da7bbe59890c6ec92ce680`; M3U/M3U8, Xtream, Stalker, XMLTV, catch-up. Tree includes dedicated catch-up transfer/recovery tests and Stalker playback-context service. Reference for provider behavior; review exact component license/dependencies before reuse. No Electron/Angular port. |
| [Zabrimus IPTV plugin](https://github.com/Zabrimus/vdr-plugin-iptv) | GitHub metadata GPL-2.0; README blob `9866845b60d58a3a913d25db552b9289fdec6415`; HTTP TS, UDP, external applications and optional FFmpeg/VLC. `protocolstream.cpp` blob `53607b8653ba0fb42650f797dae17c8077a881cf` uses stream handler; `protocolm3us.cpp` blob `84407a911fe2bf2a7c2e2ea590fb4f64ff52e8d1` resolves M3U8 and hands it to the handler. Prefer testing ordinary HTTP TS against packaged plugin first; modern modes only as needed. No fork or compatibility claim. |
| [iptv-org/database](https://github.com/iptv-org/database) | CSV channels/feeds/logos/countries; documented API. README blob `e057959c1533550d5b29212bdf8db20ab085bcf6`. |
| [iptv-org/iptv](https://github.com/iptv-org/iptv) | Publicly listed stream playlists, separate metadata repository and API; README blob `782c58896eeac0c866c373724ba4aee87d72d918`. No guarantee of availability or rights to media. |
| [iptv-org/epg](https://github.com/iptv-org/epg) | Node-based grabber supports custom channel configuration and XMLTV output; README blob `499bce01bd1cbba87ff243b66613ea556efeeb43`. A mapping catalog is not actual EPG events. Optional external acquisition, not mandatory Node runtime in core. |
| [iptvdb](https://github.com/Zabrimus/iptvdb) / [Eismann](https://github.com/Zabrimus/eismann) | Prior source survey found daily rebuilt SQLite with channels/streams/epg_channels, nonstable generated IDs, alias and regional normalization; Eismann reads native channels via SVDRP and exports EPG mappings. No explicit license located in either project. No code/data copied or mandatory dependency. |

GitHub labels all three IPTV-org repositories Unlicense; README badges refer to CC0. Inspect actual LICENSE files and per-file terms before any copied/redistributed material; public data availability is not a media rights grant. Keep provenance. No interaction with external maintainers required.

## VDR-Suite integration points at parent SHA

- `core/daemon/src/LiveMediaSessionRuntime.cpp` (blob `dc07013b6043430fd4b34c00b76603e87c096b34`): existing session runtime, FFmpeg adaptation, workspace and media repository. Live path has VNSI/native assumptions and fixed presentation logic; do not assume arbitrary HTTP source already works. Identify existing provider issuance/lease owner and extend the input boundary, not a second media runtime.
- `api/rest/include/LiveMediaSessionController.h`, `core/media/include/MediaSessionIssuanceService.h`, `core/vdr/include/VdrChannelCacheRepository.h`: existing candidate integration points inventoried in tree, detailed call-chain audit still open. Cache alone does not establish a channel-create executor.
- `addons/media-tools/README.md` (blob `1af1edeff71083c89fd2fdf71c49601071fcccf0`): source-root import, explicit preview, direct import, metadata binding, native verification, persistent operation/SSE. Acquisition staging contract and external-source provenance need concrete source audit; do not assume arbitrary URL import exists.
- `api/openapi.json`, `core/addons/AGENTS.md` and `docs/development/addon-installed-registry-contract.md`: existing contract inventory; no new route names or activation semantics asserted.

## Next concrete source/fixture tasks

1. Read actual current addon platform composition, public v1 live and recording session contracts, source and channel execution owner. Identify the smallest production vertical and file/test targets.
2. Compare available yaVDR and MLD packages, exact VDR ABI, plain HTTP TS versus modern modes and configuration syntax from the actual package. A fork is justified only by an observed gap.
3. Compare IPTV-org API schema, CSV and M3U inputs; choose smallest direct read adapter and synthetic fixtures, stable source-qualified identities, regional matching, last-good refresh. Inspect actual license text. No external scraper runtime until needed.
4. On an isolated VDR fixture, serve generated/test-authorized TS over a local endpoint, verify tune/readback and one native recording; add XMLTV mapping proof. No production install or mutation. Hardware acceptance separately when requested.

**Status:** source survey started; no native playback, package compatibility, live VDR EPG/recording or end-to-end integration executed. No external code imported. The main and API v1 snapshots named in ROADMAP.md have been integrated in the IPTV branch; the parent API PR remains untouched. Runtime/CI acceptance of the combined source is not yet evidenced.
