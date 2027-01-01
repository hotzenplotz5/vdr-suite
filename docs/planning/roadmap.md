# VDR-Suite Strict Roadmap

## Purpose

This roadmap owns strict implementation order, dependencies and completion gates. [CURRENT](../CURRENT.md) owns live status; [ADRs](../adr/index.md) own architecture; closeouts own historical evidence. The [full previous roadmap](https://github.com/hotzenplotz5/vdr-suite/blob/739f5f5664ab06b3b956091c282f8371ccd7ce36/docs/planning/roadmap.md) preserves every earlier detailed contract, phase order and checkpoint; this consolidation changes no approved scope or acceptance boundary. Later explicit decisions take precedence over dated interim plans.

## Execution governance

Work on a proven gap in existing code and deliver the smallest coherent product change. No new runtime phase without explicit kickoff and accepted architecture. No new restrictions, processes, Agent, database, worktree or approval procedure without authorization. Reuse existing owners. No artificial stops for documentation; applicable runtime acceptance remains unchanged. See [AGENTS.md](../../AGENTS.md) and [Golden User Journeys](golden-user-journeys.md).

## Active independent workstreams

| Workstream | Next actual development task / owner |
| --- | --- |
| Playback quality | VAAPI.0 initial source inventory and repo-wide evaluation on the shared `work/playback-quality` workstream; preserve current player ownership. [Playback quality roadmap](playback-quality.md). |
| Native TV PiP | PIP.1 SuiteOSD and PIP.2 Web remote source implementation; targeted route, SVDRP and browser regression PASS. yaVDR daemon/frontend installation and authenticated status/on/next/swap/off confirmed; compact mobile UX follow-up (frontend only). Real-TV visual acceptance and PIP.3 native replay controls remain open. [Playback quality roadmap](playback-quality.md#pip2--native-tv-picture-in-picture-remote-control-01012027). |
| **P0 – MLD VDR stability (P3f, 29.12.2026)** | P0 source fixes approved for main (30.12.): SVDRP 550/ETYPES backoff and shutdown ordering, focused regression and prior SuiteBridge package CI PASS. Real MLD verification of retry rate, EPG warmup, RESTfulAPI HTTP 500 / watchdog and shutdown segfault still open. [Current evidence and remaining acceptance](../CURRENT.md#p0--mld-vdr-stability-p3f-29122026). |
| Core performance | Measure and fix confirmed remaining stalls in existing Core/Agent/SuiteBridge/browser owners. [CURRENT](../CURRENT.md). |
| MLD / media rights / Media Tools | **MLD:** skippy confirmed MP4 import and source deletion on 27.12.2026 (`0.14.1+git-14960-341c6d7b7`); P1.1–P1.3 source candidate validated for evidenced lock failures, historical Agent results and origin labels; P1.4 simplified import UX implemented and focused frontend regression passed; real MLD/yaVDR acceptance (including mobile/desktop UX) and outstanding native permission cases remain open. [Media Tools](../../addons/media-tools/ROADMAP.md) · [PERM](media-path-permissions.md) · [MLD](mld-6.6-integration.md). |
| MLD / SearchTimer and remote status | Source fixes for CREATE `outcome_unknown` (provider roundtrip) and missing remote live channel via exact native fallback; focused regression PASS, real MLD/yaVDR verification open. Alternative epgd SearchTimer provider remains a deferred roadmap item for Claude (maintainer decision 28.12.). [Existing MLD/SearchTimer roadmap](mld-searchtimer-public-v1-roadmap.md#mld-rückmeldung-skippy--27122026-offene-fehler-und-erweiterung). |
| Music | Follow-up playback/UI/performance and optional packaging after initial merge #569. [Music roadmap](../../addons/music/ROADMAP.md). |
| IPTV | IPTV.8e.3b direct finite MP4 session and browser integration; focused regression PASS, real provider/browser and hosted CI open. IPTV.8f.1/.2 next episode, durable typed VOD progress, resume/completion and Weiterschauen through existing ContinueWatching owner; focused migration, session and mount regressions PASS, full daemon/real playback acceptance open. [IPTV roadmap](../../addons/iptv/ROADMAP.md). |
| Weather | Real Web/native weather display accepted; resolve Core #575 integration conflicts without losing main's independent changes; remaining settings, weather performance and optional package lifecycle acceptance; then Samsung/VIDAA reuse. [Weather roadmap](../../addons/weather/ROADMAP.md). |
| HbbTV | Correct existing integration, upstream alignment and packaging; no separate extraction. [Decision](hbbtv-addon-extraction-roadmap.md). |
| Packaging / Launchpad | Maintain existing five-binary Debian source package; publication, installation/update and remaining distribution gaps. [Packaging](../../packaging/README.md) · [PPA](packaging-launchpad-ppa.md). |

## Remaining acceptance

| Implemented scope | Remaining verification owner |
| --- | --- |
| MP.10b (native Serienbibliothek) | Optionaler Staffel-Kandidat im bestehenden lesenden Serien-/Episodenresolver; keine neuen Grants, keine Schemaänderung. SuiteOSD nutzt Titel, Episoden- und Staffelkoordinaten, bestehende private Artwork-Caches und lokalen Fallback. Native yaVDR-/TV-Abnahme bleibt MP.13. [Vertrag](../../api/public-v1-metadata-resolve.md). |
| MP.9 (native Videothek) | Optional film facets on the existing metadata resolver, no schema migration in MP.9 changes; provider and API runtime regression targets passed on yaVDR. Candidate `3e47a8b00eda3a5487861ea587c3ec7090035f08` built and installed, SQLite backup verified (27.12.2026). SuiteOSD `1ccf6f37f3ea` package and smoke test passed; actual genre/collection and subtree/TV performance acceptance deferred by maintainer to MP.13 (insufficient test data/no subdirectories). No merge or rebuild implied. [Contract](../../api/public-v1-metadata-resolve.md) · [SuiteOSD roadmap](https://github.com/hotzenplotz5/vdr-plugin-suiteosd/blob/work/mediaplayer-library/docs/roadmap.md). |
| Public API v1 | [F8 delta acceptance](../development/public-v1-final-hardware-acceptance.md), not a development phase. |
| Multiuser / Device | MU.8A and MU.10C1–E3 actual runtime verification. [Workstream](../development/post-phase69-multiuser-workstream.md). |
| Image Gallery | Local source merged; remaining browser/CEF/device and package acceptance. [Gallery](../../addons/image-gallery/ROADMAP.md). |
| Media Tools | Only changed or unverified import, metadata, UI, encoding and distribution cases. [MT plan](../../addons/media-tools/ROADMAP.md). |

## Completed development

Phases 1–69 in their accepted scopes; Public API v1 F1–F7; BAS.1–10 source integration; initial Music and Image Gallery source integration; platform and Account foundations. Separate incomplete acceptance is listed above, not a reopened implementation phase.

## Paused / deferred

PWA performance experiments ([freeze](../development/pwa-local-first-frontend-plan.md)); HbbTV discovery/add-on extraction ([decision](hbbtv-addon-extraction-roadmap.md)); live manual-to-dpkg migration and deferred Media Tools visual acceptance remain subject to existing decisions.

## Future development

Phase 70 (recommendation/content knowledge graph; not started), autonomous Suite-to-Suite federation, MU.11 profiles/personalization and later client/remote add-on extensions. Existing [cross-cutting product contracts](platform-productization-roadmap.md) apply. No new kickoff or ordering of unrelated workstreams.

## Product family

[Samsung TV](https://github.com/hotzenplotz5/vdr-suite-samsung), [Hisense VIDAA](https://github.com/hotzenplotz5/vdr-suite-vidaa), [native SuiteOSD](https://github.com/hotzenplotz5/vdr-plugin-suiteosd) and [Suite OS](https://github.com/hotzenplotz5/vdr-suite-os) own their respective plans, versions and acceptance. No duplicate task lists.

## PERF-E2E — Event-driven end-to-end latency (active, 29.11.2026)

Maintain the approved sequence: Core publication/wakeup, Agent command path, SuiteBridge native observations, browser demand/SSE, bounded Core provider acquisition and measured final acceptance. Fix 6 generation lookup has real yaVDR measurement evidence; Fix 7 targets the measured passive Timer selection wait with the existing non-waiting lease. [CURRENT](../CURRENT.md) owns volatile status and acceptance. No extra polling, global timer shortening, new queues, speculative handler parallelism or provider-authority changes. Remaining native Timer/Agent-handler/change-feed stalls and actual authenticated/hardware/browser latency require measured evidence, not a speculative rewrite. [Detailed PERF checkpoints and constraints](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#perf-e2e--event-driven-end-to-end-latency-active-29112026) · [Browser measurement protocol](../development/browser-performance-hardening-acceptance.md).

## Completed Public API v1 development

The agreed F1–F7 implementation is complete and merged into `main` since 2026-12-04. The [completed scope record](public-v1-coverage-roadmap.md) is not an active roadmap. Remaining F8 verification and release decision belong exclusively to the [acceptance matrix](../development/public-v1-final-hardware-acceptance.md); F8 is not a development phase. Ordinary defect fixes do not reopen F1–F7.

## Current phase position

Phases 61–69 are completed in their accepted scopes. Phase 70 is next, **not started**. [Phase Map](phase-map.md) · [CURRENT](../CURRENT.md). Independent workstreams do not reopen earlier numbered phases.

## Phase 61 - Suite Metadata and Genre Platform

Status: **Completed.** [Phase 61 Closeout](../development/phase-61-metadata-genre-performance-closeout.md).

## Phase 62 — Identity, RBAC and Accountability Foundation

Status: **Completed.** [Phase 62 Closeout](../development/phase-62-closeout.md).

## Phase 63 — Backend Agent and Secure Multi-Site Runtime

Status: **Completed.** Secure Agent identity, fenced native execution and provider ownership.

## Phase 64 — Timer Intent and Multi-Backend Orchestration

Status: **Completed.** [Phase 64 Closeout](../development/phase-64-closeout.md).

Historical slice boundary (not a current restriction): TimerIntentType, TimerIntentState and TimerIntentSpec; No TimerAssignment persistence; no NativeTimerBinding; no scheduler or failover execution. Account/backend access management is a hard prerequisite before broad Timer UI wiring (accepted historical ordering).

## Phase 65 — Streaming Gateway and Media Sessions

Status: **Completed.** [Phase 65 Closeout](../development/phase-65-closeout.md).

## Phase 66 — Media Home and Browse Experience

Status: **Completed.** [Phase 66 Closeout](../development/phase-66-closeout.md).

## Phase 67 — Broadcast Companion Services: Teletext and HbbTV

Status: **Completed.** [Phase 67 Closeout](../development/phase-67-closeout.md).

## Phase 68 — Legacy OSD Compatibility Bridge

Status: **Completed.** [Phase 68 Closeout](../development/phase-68-closeout.md).

## Phase 69 — Public API and Client Compatibility Hardening

Status: **Completed.** [Phase 69 Closeout](../development/phase-69-closeout.md).

#### 69.A — Public resource and route inventory

Status: **Completed.**

#### 69.B — Common request/response metadata and errors

Status: **Completed.** Durable evidence: [Phase 69.B Closeout](../development/phase-69b-closeout.md).

#### 69.C — Revision/precondition/idempotency exposure

Status: **Completed.** Durable evidence: [Phase 69.C Closeout](../development/phase-69c-closeout.md).

#### 69.D — Collections, pagination and partial results

Status: **Completed.** Durable evidence: [Phase 69.D Closeout](../development/phase-69d-closeout.md).

#### 69.E — Compatibility and deprecation policy

Status: **Completed.** Durable evidence: [Phase 69.E Closeout](../development/phase-69e-closeout.md).

#### 69.F — First-party and third-party client hardening

Status: **Completed.** Durable evidence: [Phase 69 Closeout](../development/phase-69-closeout.md).

[Phase 69.E Compatibility Policy Foundation](../development/phase-69e-compatibility-policy-foundation.md) · [Phase 69.E Retained Legacy Route Classification](../development/phase-69e-legacy-route-classification.md).

The client wrappers consume stable v1 contracts; browser, TV, mobile, desktop and Kodi integrations receive a documented stable boundary for supported domains.

**Gate status: satisfied.** The accepted 69.A–F scope remains closed.

## Phase 70 — Recommendation and Content Knowledge Graph

Status: **Next; not started.** Separate accepted runtime ADR and explicit kickoff required.

## Cross-cutting milestones

- Milestone A: accepted Account/Backend administration. MU.5 Administration architecture contract / ADR-0067            [DONE]; MU.6B Public Account item and revision/ETag, MU.6C public lifecycle, MU.6D Account CREATE, MU.7 REAL YAVDR PASS / PR #413, MU.8A–C and MU.9. [Multiuser](../development/post-phase69-multiuser-workstream.md).
- Milestone B: existing Timer/EPG UI accepted in its API-v1 scope; broader Timer intent/assignment/failover UI later.
- Milestone C: Audit, Security and Operations product surfaces deferred.
- Milestone D: Legacy Basic retirement [COMPLETED]. Real-deployment migration gate accepted; supported real yaVDR deployment completed; transitional Legacy Basic runtime implementation removed; no Legacy Basic deployment mode or authenticator remains. Existing stale `VDR_SUITE_SECURITY_MODE` and other retired package settings are inert. The retained historical
migration evidence is not a current rollback procedure. [Closeout](../development/post-phase69-p2-legacy-basic-retirement-closeout.md).
- Milestone E: progressive client family rollout.

[Completed implementation verticals](completed-roadmap-implementation-verticals.md) · [Complete immutable roadmap](https://github.com/hotzenplotz5/vdr-suite/blob/739f5f5664ab06b3b956091c282f8371ccd7ce36/docs/planning/roadmap.md) (all earlier detailed dependencies, acceptance contracts and historical implementation slices retain their original scope; not new tasks).
