# WEATHER — optional weather integration

Kickoff: 2026-12-14. Branch: `work/weather-addon`, based directly on main `0314d31cb02ce1956a231de8b623c63f90f45e03`. [Scope and provider evidence](README.md). Independent workstream; existing numbered phases and performance/MLD workstreams remain unchanged.

| Phase | Deliverable | State |
| --- | --- | --- |
| WEATHER.0 | Native provider evaluation and upstream forecast service | Upstream forecast service merged; real Web and native TV forecast consumption confirmed |
| WEATHER.1 | Weatherforecast Debian package and installed cache | yaVDR provider 0.3.2+suite1 and 0.3.2+suite2 build/install/cache confirmed; no PPA/MLD claim |
| WEATHER.2 | Native configuration contract; city, key, coordinates, interval; existing persistence and live refresh; upstream PR | Upstream [PR #2](https://github.com/horchi/vdr-plugin-weatherforecast/pull/2) open; candidate built/installed as suite2; settings mutation and persisted readback acceptance open |
| WEATHER.3 | Existing optional-addon registry/package metadata and Suitebridge/Core/Public v1 integration, backend-scoped data and configuration, focused route/transport/authorization tests | Source implemented; exact product CI PASS; real forecast consumption confirmed; configuration mutations, SSE and failure-path runtime acceptance open |
| WEATHER.4 | Web settings (key entry/replacement, status, location, interval, display preferences), header, bottom five-day rail, detail view | Web forecast/header/rail/details visually confirmed by maintainer screenshots; exact CI PASS; complete preference/settings/error/runtime acceptance open |
| WEATHER.5 | Native SuiteOSD sidebar, bottom five-day rail, detail view, remote navigation and optional settings | [SuiteOSD 0.9.70~dev / 5b7df95](https://github.com/hotzenplotz5/vdr-plugin-suiteosd/commit/5b7df958a81cd19efae6ccacf4a13061be83217c) installed and revised weather rail visually accepted; all 14 CI jobs PASS; detailed remote/settings and weather performance acceptance open |
| WEATHER.6 | Optional package staging/install/update/remove, yaVDR and MLD contracts; no forced install of optional provider | Noble/Resolute artifact composition CI PASS; provider, SuiteBridge, SuiteOSD Debian install and source-mode Web staging confirmed; weather add-on actual dpkg lifecycle, MLD and publication open |
| WEATHER.7 | Exact-head focused tests, composed UI/native integration and measured real-VDR acceptance | Partial real acceptance recorded below; existing 720p Home diagnostic failure and weather-specific measurements open; Core PR #575 conflicts with current main |
| WEATHER.8 | Samsung/VIDAA reuse of public contract | Next client follow-up after local scope; not started |

## WEATHER.2 — native configuration candidate (2026-12-14)

[Weatherforecast branch](https://github.com/hotzenplotz5/vdr-plugin-weatherforecast/tree/feature/weather-config-service), candidate [45a41f8](https://github.com/hotzenplotz5/vdr-plugin-weatherforecast/commit/45a41f86045787a93ec5cb0786c3439f82ce5ca7), based on upstream 2976a4b. Existing forecast service structures unchanged.

- `Weatherforecast-GetConfig-v1.0`: city, latitude, longitude, interval, apiKeyConfigured, refreshPending.
- `Weatherforecast-SetConfig-v1.0`: explicitly selected location/interval/key updates, key input only, result and non-secret readback. VDR main-thread write ownership; SetupStore/Setup.Save. A blank unchanged key is not a replacement. No new Suite permission system.
- The existing weather worker uses one copied configuration for both provider calls and rejects obsolete responses. Failed refreshes retain valid same-location data; mismatched location caches are not exposed as fresh data for another city. Automatic startup IP discovery is unchanged; explicit on-demand automatic discovery is not implemented.
- UNIT/CONTRACT: standalone C++11 input-validation test compiled and passed with warnings-as-errors; the three source blob hashes match the exact candidate (services.h 2d3d32f, configservice.h 8b774cf, tests/configservice_test.c 77fc8ad). Static review confirms the existing service ABI is unchanged. This test does not exercise VDR persistence, worker concurrency or real HTTP.
- BUILD / REAL-VDR: superseded by the suite2 build and installed native forecast evidence below. Full configuration mutation, persistence and concurrent refresh acceptance remain NOT_VERIFIED.
- Upstream submission: initial connector PR creation failed with HTTP 403; maintainer subsequently opened [upstream PR #2](https://github.com/horchi/vdr-plugin-weatherforecast/pull/2). Verified open and mergeable on 15.12.2026; no upstream merge claimed.

SuiteBridge source audit: `vdr-plugin-suite-bridge/suitebridge.cpp` already dispatches native provider control via `MainThreadHook` and the existing control plane. Reuse that ownership for the rare setup write, not a blocking VDR input/read path; read-only weather snapshots can use the native provider's copy/lock contract through the established backend-scoped transport. Native service result, actual persisted readback and subsequent fetch outcome must remain distinct. No bridge or public route is implemented by this commit.

## Acceptance matrix

| Scenario | Expected result |
| --- | --- |
| Existing configured provider | Key remains unchanged; settings show configured status without revealing key; real forecast shown in both clients |
| First setup / replace key | Existing administrator flow dispatches to selected native backend, persists via provider, confirms actual readback and subsequent fetch outcome separately |
| Location/interval change | Native owner applies confirmed values; location label matches provider; refreshed data not misrepresented as fresh before actual refresh |
| Forecast | Numeric metric values, Unix timestamps, current/fallback distinction, up to 16 three-hour steps and five displayed local-day entries from available data; no fabricated missing values |
| Missing provider, unavailable/401, transient transport failure | Independent media functions remain available; show relevant local status, preserve still-authorized last successful data, no additional global restrictions |
| Home/header/sidebar | Current weather and bottom rail are nonblocking; five cards or fewer if provider has fewer; details via click/remote; preserve existing media rail order and navigation |
| Performance | Compare cold/warm initial content, focus latency, service/API calls, cache hits, concurrent rails and playback against baseline; report actual evidence separately |
| Upgrade/removal | Existing config/key, unrelated packages and media data preserved; optional UI and package lifecycle follow existing owners |

Suite runtime and UI source candidates are implemented. Exact product CI and real deployment evidence below supersede the kickoff status; only unverified acceptance cases remain. Preserve existing owners and do not modify AGENTS.md or create unrelated branches.

## WEATHER.7 — real deployment and review preparation (15.12.2026)

### Exact product evidence

| Component | Candidate / evidence | Result |
| --- | --- | --- |
| Native provider | [297861a](https://github.com/hotzenplotz5/vdr-plugin-weatherforecast/commit/297861acbf361347223d2fd87360fb66b2ef0393), 0.3.2+suite2 | Real package build/install; 17 KiB cache owned by vdr:vdr 14.12. 16:59; provider starts. Upstream config PR #2 remains open. |
| Suite core / Web | [1c76ced](https://github.com/hotzenplotz5/vdr-suite/commit/1c76ced42289d41445a5b637dc8bbf4fc9886a85) | Installed source SHA equals target, CHECK=PASS_NO_CHANGES, FRONTEND_DEPLOYMENT_MATCH=YES; daemon active. Maintainer screenshots confirm actual weather data, rail and detail display. |
| SuiteBridge | 0.14.1-1~exp2 | Real package installed; Web forecast readback is visible. |
| SuiteOSD | [5b7df95](https://github.com/hotzenplotz5/vdr-plugin-suiteosd/commit/5b7df958a81cd19efae6ccacf4a13061be83217c), 0.9.70~dev | Real VDR 2.8.4 install log 14.12. 22:32; VDR/daemon active; suiteosd skin selected. Maintainer “Sehr viel besser” confirms new native weather visual improvement. |
| Core exact CI | [CI #14188](https://github.com/hotzenplotz5/vdr-suite/actions/runs/49277750934), [package #1967](https://github.com/hotzenplotz5/vdr-suite/actions/runs/49277751133), [R2 #3749](https://github.com/hotzenplotz5/vdr-suite/actions/runs/49277750942), [recordings #3708](https://github.com/hotzenplotz5/vdr-suite/actions/runs/49277750978), [VIDAA #3730](https://github.com/hotzenplotz5/vdr-suite/actions/runs/49277751005), [VDR headers #965](https://github.com/hotzenplotz5/vdr-suite/actions/runs/49277750897) | Six workflows SUCCESS on 1c76ced. Noble/Resolute package composition verified, no actual weather-specific dpkg install/remove/purge claim. |
| SuiteOSD exact CI | [#478](https://github.com/hotzenplotz5/vdr-plugin-suiteosd/actions/runs/49395729679) on 5b7df95 | 14/14 jobs SUCCESS; actual Resolute package load API 14 on VDR 2.8.3 and 2.8.4; SVG and navigation tests PASS. Non-gating timing diagnostic exception below. |

### Performance and remaining acceptance

General native fast D-pad diagnostic p95 at 720p/1080p/2160p: old 0.9.69 #476 6.679/18.020/73.770 ms; new #478 7.365/17.888/74.249 ms (24/18/18 samples in each run). These are general CI samples, not weather-active or physical-TV measurements. Both [#476](https://github.com/hotzenplotz5/vdr-plugin-suiteosd/actions/runs/49276783971) and #478 fail a non-gating 720p check_epg_schedule assertion waiting for initial_home_resolved; this precedes the icon redesign, and cannot be attributed to it on this evidence. Real weather cold/warm, focus, complete content, service/API calls with concurrent rails and failed provider remain NOT_VERIFIED. No new gate is introduced. Existing settings key replacement/location/interval persistence, SSE refresh, provider failure recovery, optional toggles and detailed remote actions remain unverified in live use. Do not rerun already accepted installation just to repeat evidence.

Real Web installation was source-mode daemon and staged optional module, not an installed vdr-suite-addon-weather Debian package. Actual weather-package lifecycle on disposable matching distributions and MLD recipe/provider installation remain open; no Launchpad publication claim.

### Review preparation / current main

- [Core draft PR #575](https://github.com/hotzenplotz5/vdr-suite/pull/575) is open and not mergeable as of 15.12.2026. Product head 1c76ced is 16 commits ahead and 13 behind main 7e7f3e9 (common base 0314d31). Main independently changed media-import, first-run packaging and native Core initialization. Both branches modify core/daemon/src/DaemonRuntimeInitialization.cpp, debian/rules, mk/addons.mk, packaging/mld66/README-first-run.md, tools/test_packaging_profiles.py and web/frontend/settings-addons.js; these are overlap candidates, not an asserted list of actual conflict hunks. Preserve main's media rights/MLD changes, compose independent weather staging and settings, then run combined product CI on the actual reconciled SHA. No merge/rebase/PR state change without maintainer authorization.
- SuiteOSD product branch 5b7df95 was four commits ahead, zero behind main ec3698e; its visual acceptance documentation [cbb6865](https://github.com/hotzenplotz5/vdr-plugin-suiteosd/commit/cbb6865edc547c3d78976ab143fba72e15d753b7) changes no runtime source. No main merge or rebuild for documentation.
- Provider packaging/debian 297861a is five ahead of fork master 2976a4b, zero behind. Keep packaged candidate and independent upstream config review separate; don't wait for upstream just to use the verified local package.
- WEATHER.8: reuse the existing backend-scoped Public v1 forecast and weather change hints for Samsung and VIDAA; native provider retains all external requests, admin settings ownership and secrets. Client UI, cache and navigation follow each client's own current roadmap; no client implementation or branch creation by this documentation update.
