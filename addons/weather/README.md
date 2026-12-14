# Weather — optional VDR-Suite add-on

**Development kickoff, 2026-12-14.** The maintainer approved the weather workstream, placement in both Home views, and central configuration of the native provider from Suite settings. Suite runtime and Web/SuiteOSD source candidates now exist; full runtime, package and TV acceptance remain pending. See [ROADMAP](ROADMAP.md).

## Native provider

[weatherforecast](https://github.com/horchi/vdr-plugin-weatherforecast) is the authoritative owner of the OpenWeatherMap key, location, interval, online requests and forecast cache. [Upstream PR #1](https://github.com/horchi/vdr-plugin-weatherforecast/pull/1) and upstream commit [2976a4b](https://github.com/horchi/vdr-plugin-weatherforecast/commit/2976a4b99fef8f577127f08e82e05dde1383917f) provide the versioned `Weatherforecast-GetForecast-v1.0` service including sunrise/sunset. Use the actual merged header, not the pre-merge fork. The provider's existing build dependency on libSkindesignerAPI is distinct from client consumption; the Skindesigner plugin need not be active.

The [fork's Debian package commit b16f773](https://github.com/hotzenplotz5/vdr-plugin-weatherforecast/commit/b16f7730ce77c53715d5a6de20566987f8d18389) was built and installed by the maintainer on yaVDR as version 0.3.2+suite1. Logs on 2026-12-14 show VDR loading and starting it, reusing weather.json (17 KiB, vdr:vdr, 08:14). This is provider installation/cache evidence, not acceptance of service readback or Suite integration.

## Product scope and ownership

- Suitebridge calls the native service and copies typed data using the existing backend-scoped transport. Core exposes versioned Public API v1 through the existing optional-add-on, backend and permission owners. No independent weather server, database, external API client or persistent forecast cache.
- SuiteOSD consumes the native VDR service directly, retaining the local VDR product boundary. Its optional display settings follow existing native/Suite configuration ownership.
- Suite settings provide the OpenWeatherMap key, location (city, latitude, longitude and existing location discovery behavior) and update interval. Native weatherforecast remains configuration owner. Existing credentials remain valid and are not copied into a second store. Return only whether a key is configured; never echo it in reads, logs, audit payloads or client caches. A blank unchanged field must not replace the stored key. Use existing authorization for administrative mutations, not a new rights system.
- Native configuration read/write services are implemented in a provider candidate; upstream PR submission and full build/runtime verification remain open. See the [WEATHER.2 evidence](ROADMAP.md#weather2--native-configuration-candidate-2026-12-14). Location metadata is not exposed by the existing forecast service. Verify native locking, persistence and cache invalidation; a successful settings write is not evidence that OpenWeatherMap accepts a new key. Reuse the provider's refresh behavior, without VDR restart, if demonstrated by the resulting implementation.
- Web: compact current conditions in top header; five-day compact rail at the very bottom of Media Home; selecting weather opens details with up to 48 hours, daily summaries and available sunrise/sunset. SuiteOSD: weather icon and temperature at top of left sidebar, five-day rail at bottom, detail view accessible with remote/OK. Expanded sidebar shows location/description where available. Do not redesign existing shell.
- Optional independent display toggles for header/sidebar and Home rails use existing preferences; no new activation barriers or duplicate grants. Missing provider does not block unrelated functionality. Preserve authorized last successful data on transient errors, marked stale when appropriate.
- Follow [ADR-0069](../../docs/adr/ADR-0069-optional-addons-and-source-packaging.md) and existing package, backend and Home owners. Product code belongs in this directory; declarative package metadata belongs under modules/weather only after the actual source/manifest contract is extended. Do not invent a runtime loader or install from the browser.

## Performance

Use one bounded snapshot per relevant backend demand, independent of initial Home/media loading. Coalesce identical requests, reuse existing cache and change-feed ownership, and avoid network/SQL/file work in VDR drawing or input handling. No repeated service calls on every redraw, focus move or Home return; no new periodic frontend polling. Validate the existing Home cold/warm, rail and playback baseline, with the add-on active, absent and temporarily failing. Actual event integration, refresh semantics and measurements remain open.

Samsung and VIDAA are follow-up consumers of the same stable Public v1 contract, not part of the initial local Web/SuiteOSD delivery.
