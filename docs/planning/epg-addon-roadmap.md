# EPG add-on — optional ExtEPG integration

**Maintainer-approved direction, 2026-12-16.** Settings-only add-on, no Home rail or new main navigation category. The existing EPG, search, timer and artwork surfaces stay authoritative. Initial working base: `work/playback-quality` at `c82485d965ebcd1b8c1cbac2b6bda25edc03a4e1`. No change to VAAPI, ZapCache, Image Next, MP3, SuiteBridge, SuiteOSD or tvscraper performance patches. No merge or new branch in this slice.

## EPG.0 — ownership and acceptance

Follow [ADR-0069](../adr/ADR-0069-optional-addons-and-source-packaging.md) and the existing [add-on platform](addon-platform-roadmap.md). Intended optional package identity: `vdr-suite-addon-epg`. Product code will live in `addons/epg/`; manifest in `modules/epg/` only when the existing manifest contract and its AGENTS.md requirement are met. This documentation does not register an executable module.

- ExtEPG owns PostgreSQL, EPG merge, native grabbers, episode enrichment, channel mappings and its own search timers. Suite owns authenticated backend-scoped configuration, UI, existing operations/status and readback. The existing Backend Agent is the local adapter for host configuration; no new service, parallel EPG cache, DB writer, generic shell endpoint or browser access to the unauthenticated ExtEPG API.
- Settings in the existing add-on area: provider status, enable/disable, source selection, per-source intervals, XMLTV source management, import result and mapping. No automatic browser-driven package installation. Distinguish installed, configured, running and effective EPG enrichment; use existing permissions, no additional gates.
- Existing VDR EPG and Suite API remain the client-facing authority. No separate data fetch from Samsung, VIDAA or SuiteOSD; no additional Home work, periodic browser polling or network/SQL calls in playback/rendering. Use existing SSE and operation readback where applicable.
- Initial timer owner remains epgsearch; ExtEPG plugin runs with channel/EPG sync only. Preserve existing timers, DVB event IDs and VPS; TVScraper retains artwork and metadata but episode writes are coordinated when ExtEPG enrichment is active. No automatic deletion of mappings, EPG, DB or timers when disabled.

## EPG.1 — upstream interface evidence

Reviewed upstream server [0a5dc2d](https://github.com/Zabrimus/extepg-server/tree/0a5dc2d05e2322a2d3c21f58ccb4f01b09203182), [README](https://github.com/Zabrimus/extepg-server/blob/0a5dc2d05e2322a2d3c21f58ccb4f01b09203182/README_de.md), [REST contract](https://github.com/Zabrimus/extepg-server/blob/0a5dc2d05e2322a2d3c21f58ccb4f01b09203182/docs/rest-api.md), ExtEpgConfigSourceFactory, Grabber, InsertXmltvEpg, ChannelMappingGridView, EditChannelMappingDialog and GuiDao.

| Requirement | Existing provider interface | Implementation decision |
| --- | --- | --- |
| Server health | /q/health; /q/openapi | Backend-scoped read via existing adapter; no new full-catalog read. |
| Native sources | /etc/extepg/extepg.properties: grabber.web.magentatv.de, grabber.sample1 (enabled/disabled) | Read and write only relevant keys through local configuration owner; preserve DB password/other settings. |
| Native intervals | grabber.*.waittime in hours, minimum 6, default 24 | Separate source settings, not a single misleading universal interval. |
| Episode lists | eplist.waittime in days, minimum 3, default 7 | Automatic provider enrichment. No supported on/off key verified; do not present a nonfunctional switch. |
| Apply config | ExtEpgConfigSourceFactory reads file into PropertiesConfigSource; Grabber injected config | Hot reload not demonstrated. Show pending restart if needed, restart only ExtEPG when requested, not VDR for server settings. |
| XMLTV | POST /extepg/insertxmltvepg?src=NAME (XML document) | Existing import operation. Unique stable source names. Scheduled fetch/URL handling is not native REST functionality; design reuse of existing backend scheduling, verify before implementation. |
| Mapping | Native GUI uses GuiDao.saveNewChannelMapping -> update_channel_mapping; no mapping CRUD in current REST inventory | Reuse native mapping UI initially; for fully integrated Suite UI propose small provider-owned versioned REST read/write contract, using existing Dao/procedures, not direct PostgreSQL writes. Auto-match is a proposal, not existing proven API. |
| Mapping persistence | channelmap.conf read at startup only if changed; GUI updates immediately | Do not overwrite GUI mappings with stale file. Preserve ordering, source and VDR channel identity. |
| Suchtimer | getsearchtimers/updatesearchtimer and timer sync | Later independent opt-in; avoid duplicate scheduling. |
| EPG projection | getepgcache/getallepg (full snapshots), VDR callback | Retain normal VDR -> Suite EPG flow; no extra full snapshot for frontend. |

Provider REST has no authentication; keep local service boundary, do not expose raw REST to clients. Existing Suite authorization applies without creating a new rights system. Native grabbers start disabled in the current package; upstream flags legal concerns. XMLTV imported as a source replaces missing events from that same source; avoid mixing feeds under one name. Source order 1 supplies the programme grid; subsequent sources enrich descriptions/details, subject to provider merge logic. Source disabling must account for native cleanup behavior; do not confuse a UI toggle with preserving every external event.

### Evidence and gaps

Fork server `ad0a74463f0d4c3470def44339f829667d42c810` passed native integration run [49891838531](https://github.com/hotzenplotz5/extepg-server/actions/runs/49891838531), including synthetic XMLTV merge, DVB identity, existing VPS and co-loaded distro epgsearch/tvscraper. Plugin candidate `737218a4f9850e0179c286b5d5a5bf0afa6a9d86`. Production PostgreSQL 18 is online; ExtEPG package activation and exact patched playback/tvscraper hardware coexistence remain NOT_VERIFIED. No Suite EPG-configuration product integration is implemented yet.

## Execution

| Milestone | Observable acceptance |
| --- | --- |
| EPG.0 | Documented optional ownership and scope (this document). |
| EPG.1 | Source-level interface evaluation recorded (above); actual configuration mutation/reload test still open. |
| EPG.2 | Existing Suite settings can read and apply real provider settings, retaining unknown keys and credentials, report actual status/error and effective readback. Existing authorization, backend scope, SSE; no rail. |
| EPG.3 | Independent native source intervals and external XMLTV import; prove actual import outcome, scheduling and safe handling of unavailable/invalid feeds; no duplicate jobs. |
| EPG.4 | Native mapping navigation first, then integrated source/channel ordering and optional reviewed auto-match preview; persist through provider-owned API. |
| EPG.5 | Source-specific last success, failure and import/mapping counts using provider evidence; no frontend polling. |
| EPG.6 | Optional Suchtimer ownership switch after duplicate, VPS, dry-run and rollback tests; epgsearch remains default. |
| EPG.7 | Optional yaVDR/MLD packaging, upgrade/disable/remove, real VDR and regression/performance acceptance. |

### Parity and usability

Existing Suite Web EPG is the baseline: channel order, current/next events, details, search, event identity, timer actions, permissions and error handling must remain unchanged except richer provider text. Verify the same VDR events in Web and Public v1, no duplicate search results or changed ordering solely from the adapter. Compare cold/warm navigation and live playback with and without ExtEPG, and while source imports run. Real VPS recording and epgsearch episode-variable resolution remain separate acceptance cases. Kodi's PVR/EPG settings are a relevant usability comparator; exact current Kodi implementation has not been evaluated. No feature or parity claim is inferred from that comparison.

No runtime, package or permission changes in EPG.0/1. Before new product code, inspect the existing Weather settings and Agent configuration owners and relevant nested rules; implement the smallest real vertical settings flow, with production composition tests. No new AGENTS.md without maintainer's explicit permission.
