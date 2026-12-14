# WEATHER — optional weather integration

Kickoff: 2026-12-14. Branch: `work/weather-addon`, based directly on main `0314d31cb02ce1956a231de8b623c63f90f45e03`. [Scope and provider evidence](README.md). Independent workstream; existing numbered phases and performance/MLD workstreams remain unchanged.

| Phase | Deliverable | State |
| --- | --- | --- |
| WEATHER.0 | Native provider evaluation and upstream forecast service | Upstream merged; service ABI consumption/runtime readback not yet tested |
| WEATHER.1 | Weatherforecast Debian package and installed cache | yaVDR maintainer build/install/cache confirmed for 0.3.2+suite1; no PPA/MLD claim |
| WEATHER.2 | Native configuration contract; city, key, coordinates, interval; existing persistence and live refresh; upstream PR | Candidate pushed; focused C++ validation PASS; upstream PR creation HTTP 403, full build and runtime pending |
| WEATHER.3 | Existing optional-addon registry/package metadata and Suitebridge/Core/Public v1 integration, backend-scoped data and configuration, focused route/transport/authorization tests | In progress — private read/write transport and backend-scoped Core runtime source implemented; reviewed metadata/intent and public forecast/settings/activation routes implemented; focused API and HTTP admission regression tests added; backend-scoped SSE hint and passive readback source implemented; UI payload and runtime acceptance open |
| WEATHER.4 | Web settings (key entry/replacement, status, location, interval, display preferences), header, bottom five-day rail, detail view | In progress — optional module and shell integration implemented, focused frontend/client/stage tests added, browser-local header/rail display preferences implemented; CI and browser acceptance pending |
| WEATHER.5 | Native SuiteOSD sidebar, bottom five-day rail, detail view, remote navigation and optional settings | Source implemented in [SuiteOSD work/weather-addon](https://github.com/hotzenplotz5/vdr-plugin-suiteosd/tree/work/weather-addon), candidate [9ab278d](https://github.com/hotzenplotz5/vdr-plugin-suiteosd/commit/9ab278dfe2097352f3f5c1830cb6cfd85669b163); exact-head build, UI and real TV acceptance pending |
| WEATHER.6 | Optional package staging/install/update/remove, yaVDR and MLD contracts; no forced install of optional provider | Separate Debian runtime package composition, plugin-only exclusion, shared ownership regression and Noble/Resolute artifact checks implemented; MLD staging contract documented; package CI and real install/update/remove pending |
| WEATHER.7 | Exact-head focused tests, composed UI/native integration and measured real-VDR acceptance | Open |
| WEATHER.8 | Samsung/VIDAA reuse of public contract | Later |

## WEATHER.2 — native configuration candidate (2026-12-14)

[Weatherforecast branch](https://github.com/hotzenplotz5/vdr-plugin-weatherforecast/tree/feature/weather-config-service), candidate [45a41f8](https://github.com/hotzenplotz5/vdr-plugin-weatherforecast/commit/45a41f86045787a93ec5cb0786c3439f82ce5ca7), based on upstream 2976a4b. Existing forecast service structures unchanged.

- `Weatherforecast-GetConfig-v1.0`: city, latitude, longitude, interval, apiKeyConfigured, refreshPending.
- `Weatherforecast-SetConfig-v1.0`: explicitly selected location/interval/key updates, key input only, result and non-secret readback. VDR main-thread write ownership; SetupStore/Setup.Save. A blank unchanged key is not a replacement. No new Suite permission system.
- The existing weather worker uses one copied configuration for both provider calls and rejects obsolete responses. Failed refreshes retain valid same-location data; mismatched location caches are not exposed as fresh data for another city. Automatic startup IP discovery is unchanged; explicit on-demand automatic discovery is not implemented.
- UNIT/CONTRACT: standalone C++11 input-validation test compiled and passed with warnings-as-errors; the three source blob hashes match the exact candidate (services.h 2d3d32f, configservice.h 8b774cf, tests/configservice_test.c 77fc8ad). Static review confirms the existing service ABI is unchanged. This test does not exercise VDR persistence, worker concurrency or real HTTP.
- BUILD / REAL-VDR: NOT_VERIFIED for this candidate; the environment lacks VDR, jansson and libSkindesignerAPI development dependencies. The previously accepted 0.3.2+suite1 installation remains unchanged.
- Upstream submission: GitHub connector rejected PR creation with HTTP 403 (Resource not accessible by integration). [Prepared upstream comparison / create PR](https://github.com/horchi/vdr-plugin-weatherforecast/compare/master...hotzenplotz5:feature/weather-config-service?expand=1). No upstream merge claimed.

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

Suite runtime and UI source candidates are implemented; exact-head CI and real deployment acceptance remain separate. Native provider candidate evidence is recorded above. Before product code, inspect actual owners, native configuration synchronization, grants, existing add-on composition and tests. Do not modify AGENTS.md or create unrelated branches.
