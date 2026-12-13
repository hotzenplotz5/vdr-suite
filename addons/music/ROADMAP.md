# Music — optional Add-on Roadmap

**Initial development integrated into main on 06.12.2026** ([PR #569](https://github.com/hotzenplotz5/vdr-suite/pull/569), `de275b5739e4c0281b59b853955dadf220180642`). Existing `work/music-addon` continues independent follow-up work; no automatic merge or installation. Native [VDR MP3](https://github.com/hotzenplotz5/vdr-plugin-mp3) remains catalog/native playback owner.

| Scope | Status / remaining work |
| --- | --- |
| MUSIC.0 | Initial inventory and integration architecture completed. |
| MUSIC.1–3 | Initial native integration, API and web UI source-merged; further UI/behavior improvements on existing branch. |
| MUSIC.4 | Independent browser playback implemented; real local source lookup and observed browser playback confirmed 09.12.; physical gapless/codec/seek/concurrent playback acceptance remains separate. |
| MUSIC.5 | Further native clients/remote integration later; no duplicate MP3 ABI. |
| MUSIC.6 | Complete optional Debian Music package and real distribution acceptance outstanding. |
| MUSIC.H / MUSIC-PERF | Existing Home/global player, library presentation and measured performance follow-up; no new player or scanner. Retain the approved outstanding MUSIC-PERF.10–12 scope. |

[Implementation](README.md) · [Music API](API-v1.md) · [Previous full roadmap](https://github.com/hotzenplotz5/vdr-suite/blob/09250e3060737d0ddbb3ef319ac505b25761a5fa/addons/music/ROADMAP.md). Initial completion does not assert that every later branch candidate is merged, all playback cases pass or the package is published. No new release prerequisite for core API v1.

## MUSIC-PERF.0–12 — structural performance work (2026-12-05)

| Phase | Objective | State |
| --- | --- | --- |
| MUSIC-PERF.0 | Trace cold/warm/concurrent requests across every layer; measure core Home regression | Source audit started; physical baseline open |
| MUSIC-PERF.1 | Compare native MP3/SuiteOSD, recordings, EPG, Image, existing Home artwork/cache and worker owners | In progress |
| MUSIC-PERF.2 | Canonical native source identity, source precedence, generation validation, no redundant reads/conversion | MP3 6587c097dd1370875d35a23034aa6a7c1c59b1a2 implements validated local-sidecar RAM reuse; embedded extension below; CI pending |
| MUSIC-PERF.3 | Durable prepared 512px Lanczos lossless PNGs, restart reuse, bounded cleanup, source/tag/scan invalidation, existing cache owner and storage | Partial: native local sidecar and embedded prepared PNG disk tier; online/scan/source projections open |
| MUSIC-PERF.4 | SQLite plans, random grouping, representative IDs, repeated prepares and revision-scoped projections; one native catalog | History batch and one prepared representative lookup per album page; remaining open |
| MUSIC-PERF.5 | Existing direct transport and backend workers; separate queue, acquisition, copy and transfer; remove unnecessary waits through existing wakeups | Partial; active cadence improved |
| MUSIC-PERF.6 | Compact revisioned Home discovery data, no repeated capability/catalog chains, independent actor history | Open; reads remain sequential |
| MUSIC-PERF.7 | Existing authorized browser cache, canonical identity, coalescing, no stale grants, browser load/decode/paint measurements | Partial; real measurements open |
| MUSIC-PERF.8 | Distinguish playback-only changes from catalog/scan invalidation; retain reconnect/gap correctness | Open |
| MUSIC-PERF.9 | Native/product visual parity, stable rails, responsive layout, compact controls, nonblocking independent loading | Web UI slices 9.1–9.8 implemented; 9.9 verification open |
| MUSIC-PERF.10 | Existing focused native, bridge, daemon, frontend, packaging and cross-addon regressions, exact-head CI | Open; no additional mandatory gates |
| MUSIC-PERF.11 | Physical cold/warm/concurrent acceptance, timings, TV/recording continuity and missing vs failed covers | Open; no numerical speedup claimed |
| MUSIC-PERF.12 | Both roadmaps/changelogs, compatible exact candidate, existing install/diagnostic contracts, maintainer acceptance | Open; no deployment or merge |

## Remaining product acceptance

- MUSIC-PERF.9.9: verify the approved album grid/list, artist three-pane browse (hover/focus preview, click to pin, unlock), genre tiles and track list in the real browser; desktop, tablet and phone, long names and large catalogs. Existing native bounded pages, exact IDs, stale-result fencing, cache and lazy artwork remain the owners. No additional player, polling, scan or catalog path.
- Local playback: audible direct audio, seek, pause, volume, queue, Gapless transition/fallback, supported codecs and persistent playback across navigation; native TV controls and current-track lyrics separately. Local lyrics remain unsupported.
- Playlist/favorite operations: disposable objects only, existing grants/CSRF/readback and error retention.
- Measure cold/warm first Home paint and input response, first Music rail and real visible covers, cache hits/misses/duplicates, bytes, decoding, queue and transfer times; compare Music off/on and concurrent TV/recording playback, fresh browser, warm prepared cache and restart. No unmeasured speedup claim.
- MUSIC-PERF.10–12: run existing focused tests/CI on exact compatible Suite and MP3 candidates; real measurements and documentation/installation acceptance. Optional Debian Music package and distribution acceptance remain separate.

Existing focused check: `make test-addon-music-frontend`. Fixture runs with V8/Node shims are source evidence, not native Node, hosted CI or real browser acceptance.

## Historical implementation and evidence

[Complete original roadmap and dated implementation/acceptance evidence](https://github.com/hotzenplotz5/vdr-suite/blob/739f5f5664ab06b3b956091c282f8371ccd7ce36/addons/music/ROADMAP.md). This immutable snapshot retains the exact approved contracts, phase-by-phase details, test references and branch candidates. It is not a second active plan.
