# WEATHER — optional weather integration

Kickoff: 2026-12-14. Branch: `work/weather-addon`, based directly on main `0314d31cb02ce1956a231de8b623c63f90f45e03`. [Scope and provider evidence](README.md). Independent workstream; existing numbered phases and performance/MLD workstreams remain unchanged.

| Phase | Deliverable | State |
| --- | --- | --- |
| WEATHER.0 | Native provider evaluation and upstream forecast service | Upstream merged; service ABI consumption/runtime readback not yet tested |
| WEATHER.1 | Weatherforecast Debian package and installed cache | yaVDR maintainer build/install/cache confirmed for 0.3.2+suite1; no PPA/MLD claim |
| WEATHER.2 | Native configuration contract; city, key, coordinates, interval; existing persistence and live refresh; upstream PR | Open — first development task |
| WEATHER.3 | Existing optional-addon registry/package metadata and Suitebridge/Core/Public v1 integration, backend-scoped data and configuration, focused route/transport/authorization tests | Open |
| WEATHER.4 | Web settings (key entry/replacement, status, location, interval, display preferences), header, bottom five-day rail, detail view | Open |
| WEATHER.5 | Native SuiteOSD sidebar, bottom five-day rail, detail view, remote navigation and optional settings | Open; companion repository owns implementation |
| WEATHER.6 | Optional package staging/install/update/remove, yaVDR and MLD contracts; no forced install of optional provider | Open |
| WEATHER.7 | Exact-head focused tests, composed UI/native integration and measured real-VDR acceptance | Open |
| WEATHER.8 | Samsung/VIDAA reuse of public contract | Later |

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

No runtime implementation, CI pass, publication or deployment claimed at kickoff. Before product code, inspect actual owners, native configuration synchronization, grants, existing add-on composition and tests. Do not modify AGENTS.md or create unrelated branches.
