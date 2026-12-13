# VDR-Suite Strict Roadmap

## Purpose

This roadmap owns strict implementation order, dependencies and completion gates. [CURRENT](../CURRENT.md) owns live status; [ADRs](../adr/index.md) own architecture; closeouts own historical evidence. The [full previous roadmap](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md) preserves every earlier detailed contract, phase order and checkpoint; this consolidation changes no approved scope or acceptance boundary. Later explicit decisions take precedence over dated interim plans.

## Execution governance

Work on a proven gap in existing code and deliver the smallest coherent product change. No new runtime phase without explicit kickoff and accepted architecture. No new restrictions, processes, Agent, database, worktree or approval procedure without authorization. Reuse existing owners. No artificial stops for documentation; applicable runtime acceptance remains unchanged. See [AGENTS.md](../../AGENTS.md) and [Golden User Journeys](golden-user-journeys.md).

## Active independent workstreams

| Workstream | Next actual development task / owner |
| --- | --- |
| Core performance | Measure and fix confirmed remaining stalls in existing Core/Agent/SuiteBridge/browser owners. [CURRENT](../CURRENT.md). |
| MLD / media rights / Media Tools | **MLD import first:** tester reports successful publication, playback and jump marks; resolve remaining `outcome_unknown` and verify completion. Then shared media paths. [Media Tools](../../addons/media-tools/ROADMAP.md) · [PERM](media-path-permissions.md) · [MLD](mld-6.6-integration.md). |
| Music | Follow-up playback/UI/performance and optional packaging after initial merge #569. [Music roadmap](../../addons/music/ROADMAP.md). |
| IPTV | IPTV.0 evaluation on existing branch; native VDR tune/EPG/recording proof and IPTV-only integration review remain. [Draft PR #568](https://github.com/hotzenplotz5/vdr-suite/pull/568) · [IPTV roadmap](https://github.com/hotzenplotz5/vdr-suite/blob/work/iptv-addon/addons/iptv/ROADMAP.md). |
| HbbTV | Correct existing integration, upstream alignment and packaging; no separate extraction. [Decision](hbbtv-addon-extraction-roadmap.md). |
| Packaging / Launchpad | Maintain existing five-binary Debian source package; publication, installation/update and remaining distribution gaps. [Packaging](../../packaging/README.md) · [PPA](packaging-launchpad-ppa.md). |

## Remaining acceptance

| Implemented scope | Remaining verification owner |
| --- | --- |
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

Maintain the approved sequence: Core publication/wakeup, Agent command path, SuiteBridge native observations, browser demand/SSE, bounded Core provider acquisition and measured final acceptance. Fix 6 generation lookup is the current recorded source candidate; [CURRENT](../CURRENT.md) owns its volatile status. No extra polling, global timer shortening, new queues, speculative handler parallelism or provider-authority changes. Remaining native Timer/Agent-handler/change-feed stalls and actual authenticated/hardware/browser latency require measured evidence, not a speculative rewrite. [Detailed PERF checkpoints and constraints](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#perf-e2e--event-driven-end-to-end-latency-active-29112026) · [Browser measurement protocol](../development/browser-performance-hardening-acceptance.md).

## Completed Public API v1 development

The agreed F1–F7 implementation is complete and merged into `main` since 2026-12-04. The [completed scope record](public-v1-coverage-roadmap.md) is not an active roadmap. Remaining F8 verification and release decision belong exclusively to the [acceptance matrix](../development/public-v1-final-hardware-acceptance.md); F8 is not a development phase. Ordinary defect fixes do not reopen F1–F7.

## Current phase position

Phases 61–69 are completed in their accepted scopes. Phase 70 is next, **not started**. [Phase Map](phase-map.md) · [CURRENT](../CURRENT.md). Independent workstreams do not reopen earlier numbered phases.

<details>
<summary>Completed foundations 61–68 (reference)</summary>

## Phase 61 - Suite Metadata and Genre Platform

Status: **Completed.**

Established persistent backend-scoped Recording/EPG metadata, people relations, canonical Genre assignments, indexed query-only browse paths and frontend integration.

## Phase 62 — Identity, RBAC and Accountability Foundation

Status: **Completed.**

Established persistent identities, exact backend-scoped authorization, browser-session/CSRF protection and append-only accountability for protected mutations.

Important post-Phase-62 boundary:

- Legacy Basic retirement is completed; the transitional runtime compatibility authority is removed. Historical Phase-62 closeout text remains historical evidence only.
- Generic account/role/backend administration product surfaces were not required for Phase 62 closeout and remain a cross-cutting product milestone.

## Phase 63 — Backend Agent and Secure Multi-Site Runtime

Status: **Completed.**

Established secure Agent enrollment and identity, backend/Agent generation and lease fencing, observation ingestion, durable command/result handling, fenced native execution, explicit local-provider ownership/selection and the generic protected-write safety contract.

Historical exact foundation marker retained for traceability: `Phase 63 - Backend Agent and Secure Multi-Site Runtime`.

## Phase 64 — Timer Intent and Multi-Backend Orchestration

Status: **Completed.**

Binding architecture: [ADR-0044: Timer Intent, Assignment and Native Timer Model](../adr/ADR-0044-timer-intent-assignment-native-timer-model.md).

Phase 64 established the durable separation:

```text
TimerIntent
  -> TimerAssignment
  -> NativeTimerBinding
```

and completed deterministic scheduling, managed native Timer fulfillment, authoritative readback, reconciliation and controlled reassignment/failover.

### Completed capability boundary

The accepted engine provides:

- durable backend-neutral TimerIntent identity and optimistic concurrency;
- TimerAssignment persistence, primary/replica roles and deterministic eligible-backend selection;
- NativeTimerBinding persistence and canonical observed-state evidence;
- managed native Timer create/update/toggle/delete execution through Control Plane -> Agent -> SuiteBridge;
- durable mutation-operation state, dispatch fencing and no-blind-retry semantics;
- authoritative PRESENT and complete-inventory ABSENCE verification;
- fail-closed handling of stale generations, providers, revisions, assignments, bindings, fingerprints and operation evidence;
- controlled replacement only before native dispatch or after exact verified absence;
- atomic old-owner supersession, replacement creation and durable reassignment evidence;
- exact replay without duplicate exclusive owners;
- real yaVDR acceptance on the exact final candidate.

### Phase-64 completion gate — satisfied

The engine gate required coherent proof of ADR-0044 lifecycle semantics, safe managed native mutation, durable unknown-outcome handling, authoritative readback, reconciliation, controlled reassignment and real-system acceptance. That gate is closed.

### Historical Slice 1-3 traceability anchors

The following strings describe historical Phase-64 intermediate boundaries only. They remain because early guards protect the original slice contracts; they are not current implementation authority:

- `Phase 64 Slice 1 — TimerIntent Domain Contract`
- `Phase 64 Slice 2 — TimerIntent Persistence and Repository Semantics`
- `Phase 64 Slice 3 — TimerAssignment Domain Contract`
- `Status: **Active; Slice 3 is the TimerAssignment domain contract.**`
- `No TimerAssignment persistence; no NativeTimerBinding; no scheduler or failover execution`
- `Account/backend access management is a hard prerequisite before broad Timer UI wiring`

Later accepted Phase-64 work superseded those implementation limitations without rewriting historical slice documents.

---

# Forward numbered runtime roadmap

## Phase 65 — Streaming Gateway and Media Sessions

Status: **Completed.** Accepted Recording/Live MediaSession/Gateway ownership, provider privacy, least-transformation selection, truthful seek and deterministic cleanup. [Closeout](../development/phase-65-closeout.md) · [Detailed accepted verticals](completed-roadmap-implementation-verticals.md) · [ADR-0046](../adr/ADR-0046-streaming-gateway-media-session-boundary.md).

## Phase 66 — Media Home and Browse Experience

Status: **Completed.** Browse first, playback second; responsive Home and deferred previews under the existing media owner. [Closeout](../development/phase-66-closeout.md) · [Contract](../development/phase-66-media-home-browse-experience.md).

## Phase 67 — Broadcast Companion Services: Teletext and HbbTV

Status: **Completed.** Domain-first Teletext and HbbTV discovery/session/presentation; no raw provider command tunnel. [Closeout](../development/phase-67-closeout.md) · [ADR-0054](../adr/ADR-0054-broadcast-companion-teletext-hbbtv.md).

## Phase 68 — Legacy OSD Compatibility Bridge

Status: **Completed.** Bounded semantic observation, authorized view/control, exclusive controller lease and fenced input; not the native SuiteOSD plugin. [Closeout](../development/phase-68-closeout.md) · [ADR-0047](../adr/ADR-0047-legacy-osd-compatibility-bridge.md).

</details>

## Phase 69 — Public API and Client Compatibility Hardening

Status: **Completed.** Durable evidence: [Phase 69 Closeout](../development/phase-69-closeout.md).

Phase 69 is completed through 69.A-F. The completed boundary stabilizes the deliberately declared public-v1 set, preserves pre-v1/private separation, hardens first-party fallback behavior and provides an executable independent reference-client seam without promoting unrelated domains by analogy.

Binding architecture: [ADR-0048: Public API Versioning, Error and Compatibility Contract](../adr/ADR-0048-public-api-versioning-error-compatibility-contract.md).

Planning note: ADR-0048 architecture remains accepted. Phase 69 now consumes the mature Streaming, Broadcast Companion and Legacy OSD implementations without freezing their private transport shapes into the public API. The kickoff inventory is documented in [Phase 69.A Public API Route Inventory Kickoff](../development/phase-69-public-api-kickoff.md).

<details>
<summary>Accepted Phase 69.A–F contracts and gate</summary>

### Phase goal

Stabilize an independent-client platform contract below:

```text
/api/v1
```

without confusing it with:

- Agent protocol versions;
- Media Plane connections;
- Legacy OSD frame/input transport;
- plugin-local schemas;
- internal C++ services.

### Coherent implementation verticals

#### 69.A — Public resource and route inventory

Status: **Completed.**

- classify existing routes as public v1, internal/transition, deprecated alias or private;
- define stable Suite identities for every public representation;
- prevent backend/provider implementation details from leaking into public contracts.

#### 69.B — Common request/response metadata and errors

Status: **Completed.** Durable evidence: [Phase 69.B Closeout](../development/phase-69b-closeout.md).

- request/correlation IDs;
- stable problem/error codes;
- correct HTTP status mapping;
- retry/deprecation metadata;
- no machine logic based on human error strings.

#### 69.C — Revision/precondition/idempotency exposure

Status: **Completed.** Durable evidence: [Phase 69.C Closeout](../development/phase-69c-closeout.md).

- resource-specific revisions;
- ETag/conditional requests where appropriate;
- explicit idempotency for mutation submission;
- no unsafe client fallback after ambiguous mutation errors.

#### 69.D — Collections, pagination and partial results

Status: **Completed.** Durable evidence: [Phase 69.D Closeout](../development/phase-69d-closeout.md).

- stable ordering;
- pagination/cursors;
- bounded limits;
- multi-backend partial-result semantics;
- source failure is explicit rather than silently omitted.

#### 69.E — Compatibility and deprecation policy

Status: **Completed.** Durable evidence: [Phase 69.E Closeout](../development/phase-69e-closeout.md).

Accepted slices:
[Phase 69.E Compatibility Policy Foundation](../development/phase-69e-compatibility-policy-foundation.md)
and
[Phase 69.E Retained Legacy Route Classification](../development/phase-69e-legacy-route-classification.md).

- additive versus breaking schema rules;
- versioned capability negotiation;
- alias retirement policy;
- deprecation headers/metadata;
- compatibility matrix and contract tests.

#### 69.F — First-party and third-party client hardening

Status: **Completed.** Durable evidence: [Phase 69 Closeout](../development/phase-69-closeout.md).

- common client error representation;
- no fallback probing after arbitrary errors;
- client wrappers consume stable v1 contracts;
- browser, TV, mobile, desktop and Kodi integrations receive a documented stable boundary for supported domains.

### Phase-69 acceptance gate

- `/api/v1` exists for the declared stable domain set;
- stable error and HTTP semantics are verified;
- revisions/preconditions/idempotency behave correctly across restart and concurrency cases;
- collection/pagination/partial-result contracts are deterministic;
- deprecation policy is testable;
- clients do not depend on private Agent/provider/plugin shapes;
- schema/compatibility tests prevent accidental breaking changes;
- migration from supported aliases is documented and rollback-safe;
- media/OSD/broadcast data planes remain separately versioned where appropriate.

**Gate status: satisfied.** 69.A-F collectively satisfy the declared Phase-69
gate. The accepted independent reference client covers all eight stable
public-v1 method/resource contracts exactly; retained pre-v1/private domains
remain explicitly non-public; the productive Timer CREATE native-effect path
retains its exact-head real-yaVDR acceptance from 69.C. See
[Phase 69 Closeout](../development/phase-69-closeout.md).

---

---

</details>

## Phase 70 — Recommendation and Content Knowledge Graph

Status: **Next; not started.**

A dedicated accepted ADR is required before implementation.

### Prerequisites

- stable Recording/ProgramEvent/MetadataEntity identity and provenance;
- mature people/genre/metadata graph foundations;
- actor privacy/preferences and authorization;
- accountability boundaries;
- stable public resource semantics from Phase 69;
- explicit correction and explainability behavior.

### Direction

Potential domain flow:

```text
stable content identities
  -> provenance-aware facts and relations
  -> actor-scoped preferences/history
  -> deterministic baseline ranking
  -> explainable recommendation
  -> optional provider-neutral AI enrichment
  -> user correction / feedback
```

### Hard boundary

Recommendation logic never becomes hidden authority for:

- Timer creation;
- metadata relationship changes;
- access policy;
- provider selection;
- destructive Recording actions.

Any later automation using recommendation evidence must enter the owning domain contract explicitly.

---

# Cross-cutting product milestones

These milestones are intentionally **not inserted as numbered runtime phases**. They may progress when their prerequisites are satisfied without blocking unrelated numbered work.

<details>
<summary>Binding cross-cutting milestone contracts and common invariants</summary>

## Milestone A — Account and Backend Access Administration

Status: **Foundation and administration source scope established; actual remaining acceptance is tracked in the Multiuser workstream and CURRENT.**

Durable workstream authority:
[Post-Phase-69 Multiuser Productization Workstream](../development/post-phase69-multiuser-workstream.md).

Binding accepted architecture:

- [ADR-0061](../adr/ADR-0061-actor-permissions-federation-client-access.md) — normalized server-owned permissions and resource scopes;
- [ADR-0065](../adr/ADR-0065-human-account-profile-device-identity-boundary.md) — Human Account / Profile / Device identity separation;
- [ADR-0066](../adr/ADR-0066-unclaimed-server-first-admin-bootstrap-recovery.md) — First Admin, bootstrap, Human Account login and local recovery.

Current architecture gate:

- [ADR-0067](../adr/ADR-0067-human-account-backend-access-administration.md) — **Accepted architecture; MU.5 completed.**

Completed Multiuser slices:

```text
MU.0 Identity authority audit + ADR-0065                         [DONE]
MU.1 Human Account persistence/read foundation                  [DONE]
MU.2 Public-v1 read-only Account collection                     [DONE]
MU.3 First Admin/bootstrap/browser login/local recovery         [DONE]
MU.4 Legacy Basic guarded migration + runtime retirement        [DONE]
```

Implemented progression and deferred successors:

```text
MU.5 Administration architecture contract / ADR-0067            [DONE]
MU.6 Human Account lifecycle administration                     [DONE — MU.6A-D COMPLETED]
MU.7 Backend access / permission grant administration           [COMPLETED — REAL YAVDR PASS / PR #413 MERGED]
MU.8A Safe credential/session metadata                          [IMPLEMENTATION MERGED — PR #415 / RUNTIME ACCEPTANCE PENDING]
MU.8B Session Revoke                                            [IMPLEMENTATION MERGED - PR #416 / FOCUSED YAVDR PASS / HOSTED CI GREEN]
MU.8C Human-password Credential Revoke                           [IMPLEMENTATION MERGED - PR #417 / FOCUSED YAVDR PASS / HOSTED CI GREEN]
MU.9 Account and access administration UI                       [COMPLETED - MU.9A-F / PR #430]
MU.10 Device/app pairing                                        [ACTIVE - MU.10C1-E3 SOURCE MERGED; LIVE ACCEPTANCE DISTINCT]
MU.11 Profiles / household personalization                      [LATER]
```

Required product capability:

- list and manage explicit Human Accounts without synthesizing generic User Actors;
- inspect backend-scoped access grants;
- grant/revoke supported backend permissions according to server-owned policy;
- protect against accidental removal of the final usable administrator authority;
- expose only safe credential/session metadata and bounded lifecycle actions;
- preserve CSRF, accountability, revision/concurrency and backend scope;
- never return password verifiers, bootstrap material, browser secrets or reusable credentials;
- keep local operator recovery separate from ordinary Public-v1 Account CRUD.

This milestone remains cross-cutting and independent of numbered Phase 70. Completed Human Account/grant administration and Device pairing/credential source milestones must not be conflated with a live Device deployment: MU.10A/B have separately documented real acceptance; MU.10C1-E3 are source-merged with exact-head CI but require their own runtime evidence. The canonical implementation and acceptance details are linked from [Current State](../CURRENT.md) and the [Multiuser workstream](../development/post-phase69-multiuser-workstream.md).

## Milestone B — Broad Timer Product UI

Status: **Existing Timer/EPG UI implemented in the accepted API-v1 scope; broader intent/assignment/failover presentation remains a separate future extension.** The former general access-administration prerequisite is implemented in its accepted scope; actual Device acceptance remains separate. Do not reopen F1–F7.

Prerequisites:

```text
Phase 62 identity/RBAC foundation [DONE]
+ Phase 64 Timer engine [DONE]
+ required account/backend access administration [IMPLEMENTED IN ACCEPTED SCOPE]
```

The broad Timer UI must be intent-first, not a return to native VDR Timer ownership.

### Product surface

- TimerIntent list and detail;
- create one-off TimerIntent from EPG and explicit manual form;
- edit desired schedule/recording options through intent revision semantics;
- enable/disable/cancel/delete according to the TimerIntent lifecycle contract;
- show current primary assignment and deliberate replicas;
- explain selected backend and relevant eligibility/conflict evidence in user-appropriate form;
- show fulfillment state separately from intent state;
- display reconciliation/failover state without collapsing `outcome_unknown` into generic failure;
- expose read-only/permission denial clearly;
- preserve backend-neutral default behavior while allowing only policy-level backend preferences that the Timer model explicitly supports;
- provide advanced diagnostics for NativeTimerBinding/operation evidence only to appropriately authorized users.

### UI safety rules

- browser code never directly calls private SuiteBridge/SVDRP Timer commands;
- UI optimistic updates never invent verified native success;
- stale revisions produce conflict/reload behavior rather than overwrite;
- an ambiguous dispatch does not present a safe Retry button that can duplicate mutation;
- replicas are explicit user/policy intent, not duplicate detection heuristics;
- failover status reflects actual durable handover evidence.

### Product acceptance

The user-facing portion of Golden Journey 3 must pass from real EPG interaction through TimerIntent, assignment, native readback and visible final state. Permission/read-only/conflict and at least one reconciliation/failover presentation path must also be demonstrated.

The milestone is independent of the current numbered runtime status and does not silently advance it.

## Milestone C — Audit, Security and Operations Product Surfaces

Status: **Deferred product layer over completed accountability foundation.**

Phase 62/ADR-0049 established accountability foundations. Remaining product work may include:

- protected audit reader;
- filtering and backend/actor/resource correlation;
- redaction and retention policy;
- export/integration;
- security-event presentation;
- operation/job/reconciliation diagnostics.

Do not reopen Phase 62 to implement these surfaces.

## Milestone D — Legacy Basic Retirement

Status: **Completed — Real-deployment migration gate accepted; transitional Legacy Basic runtime implementation removed.**

Durable closeout: [Post-Phase-69 P2 Legacy Basic Retirement Closeout](../development/post-phase69-p2-legacy-basic-retirement-closeout.md).

The supported real yaVDR deployment completed the guarded
`legacy-basic -> enforced -> legacy-basic -> enforced` acceptance on
2026-10-01 before deletion. The retained evidence proves Human Account browser
login across every transition, the expected Legacy Basic denial/restoration
behavior during the migration test and an unchanged persistent Human Account
identity. The accepted deployment was left on the enforced identity model.

The subsequent bounded retirement slice removes the runtime compatibility
implementation itself:

- no Legacy Basic deployment mode or authenticator remains;
- stale `VDR_SUITE_SECURITY_MODE`, `VDR_SUITE_BASIC_AUTH` and
  `VDR_SUITE_LEGACY_BASIC_*` values are ignored;
- no compatibility identity is provisioned at startup;
- HTTP/browser-session gates and HbbTV grants have no Legacy Basic fallback;
- fresh package defaults no longer publish a security-mode setting;
- package installation still preserves an existing defaults file, so old
  operator lines may remain without becoming authentication authority.

Human Account browser sessions and optional Managed Basic remain the supported
authentication paths. Older unclaimed installations use the local trusted
bootstrap/First Admin claim contract rather than a compatibility credential.

The retained real-runtime acceptance and its rollback sequence are historical
migration evidence. They are not a current rollback procedure after removal.

This remains a deployment compatibility milestone, not a prerequisite for
Streaming unless a concrete security requirement later makes it one.

## Milestone E — First-party client family rollout

Status: **Progressive.**

- Browser is the first Phase-65 playback validator.
- Browser/TV surfaces should reuse the same Suite media and broadcast companion semantics.
- Android/Android TV should use a mature platform engine such as Media3/ExoPlayer behind the Suite playback abstraction.
- Kodi integration should obtain authorized Suite resources and delegate playback to Kodi's own player; Kodi VideoPlayer is not vendored as the Suite player core.
- Desktop/Apple/native clients select mature platform-appropriate engines.
- Independent/third-party client compatibility is an accepted Phase-69 contract.

---

# Cross-cutting completion gates

Every numbered phase and milestone applies the relevant subset of these gates.

## Identity and ownership

- stable Suite identity exists;
- native/provider identity is an explicit binding, never the Suite resource itself;
- actor/backend/site/provider identities remain distinct.

## Authorization and policy

- authentication does not imply permission;
- exact backend/resource scope is enforced server-side;
- read-only policy remains independent and authoritative;
- UI visibility is never the enforcement boundary.

## Provider and generation fencing

- provider facts carry provenance and version/generation evidence;
- reachability does not grant authority;
- active work never silently switches provider;
- stale backend/Agent/provider generation fails closed.

## Mutation and side effects

Where side effects exist:

- expected revision/preconditions;
- idempotency scope;
- durable pre-dispatch/starting evidence where required;
- exact dispatch boundary;
- no blind retry after possible dispatch;
- authoritative readback/verification;
- bounded reconciliation;
- accountability evidence.

## Native VDR boundary

- no raw VDR pointer, lock guard or native iterator crosses async/network/database work;
- callbacks remain bounded;
- expensive serialization, media processing and client waits occur outside VDR locks;
- shutdown/rollback removes callbacks, listeners, receivers, leases and temporary resources deterministically.

## Client boundary

- clients consume Suite-owned resources/sessions;
- provider URLs, credentials, local paths and plugin command channels remain private;
- client capabilities are negotiation facts, not authority to select private providers;
- first-party playback consumes normalized ADR-0056 semantics rather than deriving new capability only from provider/profile/DOM implementation details.

## Acceptance

As applicable:

```text
domain/value tests
  -> repository/migration tests
  -> service/controller tests
  -> architecture/static guards
  -> frontend/client contract tests
  -> aggregate regression
  -> production build
  -> packaging/install validation
  -> real yaVDR/native acceptance
  -> Golden User Journey acceptance
  -> rollback verification
```

A user-visible milestone is not complete from component CI alone.

---

# Revised forward sequence

```text
Phase 64 - Timer Intent and Multi-Backend Orchestration [COMPLETED]
  -> Phase 65 - Streaming Gateway and Media Sessions [COMPLETED]
  -> Phase 66 - Media Home and Browse Experience [COMPLETED]
  -> Phase 67 - Broadcast Companion Services: Teletext and HbbTV [COMPLETED]
  -> Phase 68 - Legacy OSD Compatibility Bridge [COMPLETED]
  -> Phase 69 - Public API and Client Compatibility Hardening
  -> Phase 70 - Recommendation and Content Knowledge Graph
```

Cross-cutting, non-numbered product milestones:

```text
Account / Backend Access Administration
  -> enables Broad Timer Product UI

Audit / Security / Operations product surfaces
Legacy Basic retirement [COMPLETED]
First-party client family rollout
```

This ordering intentionally places Teletext/HbbTV **before** Legacy OSD because they are ordinary television-domain capabilities and should be modeled domain-first. Legacy OSD remains the compatibility fallback for functions that still lack a proper Suite domain.

---

</details>

## Next authorization boundary

Phase 70 remains not started pending its own accepted ADR. MLD, performance, optional add-ons and Multiuser remain independent authorized workstreams. Public API v1 development is completed; F8 is separate acceptance work. [CURRENT](../CURRENT.md) determines the live task/evidence state. No new runtime phase, deployment or native mutation follows from documentation alone.

## Federated MultiBackend sharing

Future autonomous Suite-to-Suite trust and directional grants under [ADR-0060](../adr/ADR-0060-federated-vdr-suite-sharing-reciprocal-site-trust.md) and [ADR-0061](../adr/ADR-0061-actor-permissions-federation-client-access.md). Distinct from managed Backend Agents; owner site retains final authority.

## First-party VDR output / living-room client

[ADR-0062](../adr/ADR-0062-first-party-living-room-output-client.md) remains the integration architecture. Native [SuiteOSD](https://github.com/hotzenplotz5/vdr-plugin-suiteosd) is a local VDR interface, not a second media/control plane. Samsung and VIDAA keep their own platform playback and acceptance.

## Debian/Ubuntu package productization

[ADR-0037](../adr/ADR-0037-packaging-install-api-boundary.md) governs packaging. Current Debian metadata and source-built package contracts exist; publication, installed-host proof and supported migrations remain separate. [Packaging](../../packaging/README.md) · [Debian guide](../../debian/README.md) · [Distribution first run](distribution-first-run-setup.md).

## Related documents

[Planning index](index.md) · [Architecture](../architecture/index.md) · [Completed phase evidence](../development/completed-phases.md) · [Documentation history](../history/index.md).

<details>
<summary>Historical section references (42)</summary>

<a name="perm--common-media-paths-and-native-rights-11122026"></a>[PERM — common media paths and native rights (11.12.2026)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#perm--common-media-paths-and-native-rights-11122026) ·
<a name="music--optional-add-on-workstream"></a>[Music — optional add-on workstream](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#music--optional-add-on-workstream) ·
<a name="hbbtv--discovery-addon-extraktion-zurückgestellt-entscheidung-2026-11-23"></a>[HbbTV — Discovery-/Addon-Extraktion ZURÜCKGESTELLT (Entscheidung 2026-11-23)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#hbbtv--discovery-addon-extraktion-zurückgestellt-entscheidung-2026-11-23) ·
<a name="pwa--local-first-webfrontend-modernization-decision-2026-11-19"></a>[PWA — Local-first Webfrontend modernization (decision 2026-11-19)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#pwa--local-first-webfrontend-modernization-decision-2026-11-19) ·
<a name="sseh--live-update-transport-hardening-funktionale-yavdr-abnahme-pass-06112026"></a>[SSE.H — Live-Update transport hardening (funktionale yaVDR-Abnahme PASS; 06.11.2026)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#sseh--live-update-transport-hardening-funktionale-yavdr-abnahme-pass-06112026) ·
<a name="completed-maintenancerefactoring-workstream-bas--backend-agent-simplification"></a>[Completed maintenance/refactoring workstream: BAS — Backend-Agent Simplification](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#completed-maintenancerefactoring-workstream-bas--backend-agent-simplification) ·
<a name="post-69-public-api-v1-recording-and-router-modularization-order-decision-2026-10-21"></a>[Post-69 Public API v1 Recording and router modularization order (decision 2026-10-21)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#post-69-public-api-v1-recording-and-router-modularization-order-decision-2026-10-21) ·
<a name="binding-architecture"></a>[Binding architecture](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#binding-architecture) ·
<a name="hard-invariants"></a>[Hard invariants](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#hard-invariants) ·
<a name="65a--recording-playback-vertical--closed"></a>[65.A — Recording playback vertical — CLOSED](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#65a--recording-playback-vertical--closed) ·
<a name="65b--live-tv-playback-vertical--closed"></a>[65.B — Live-TV playback vertical — CLOSED](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#65b--live-tv-playback-vertical--closed) ·
<a name="65c--recording-delivery-performance-and-media-outputtranscode-settings--closed"></a>[65.C — Recording delivery performance and media output/transcode settings — CLOSED](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#65c--recording-delivery-performance-and-media-outputtranscode-settings--closed) ·
<a name="retained-seekgrowing-recording-truthfulness-boundary"></a>[Retained seek/growing-recording truthfulness boundary](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#retained-seekgrowing-recording-truthfulness-boundary) ·
<a name="65d--client-playback-abstraction--closed"></a>[65.D — Client playback abstraction — CLOSED](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#65d--client-playback-abstraction--closed) ·
<a name="phase-65-acceptance-gate"></a>[Phase-65 acceptance gate](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#phase-65-acceptance-gate) ·
<a name="explicitly-deferred--not-required-to-close-phase-65"></a>[Explicitly deferred / not required to close Phase 65](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#explicitly-deferred--not-required-to-close-phase-65) ·
<a name="phase-goal-1"></a>[Phase goal](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#phase-goal-1) ·
<a name="coherent-implementation-sequence"></a>[Coherent implementation sequence](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#coherent-implementation-sequence) ·
<a name="hard-invariants-1"></a>[Hard invariants](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#hard-invariants-1) ·
<a name="phase-66-acceptance-gate--satisfied"></a>[Phase-66 acceptance gate — satisfied](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#phase-66-acceptance-gate--satisfied) ·
<a name="why-this-phase-exists-before-legacy-osd"></a>[Why this phase exists before Legacy OSD](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#why-this-phase-exists-before-legacy-osd) ·
<a name="phase-goal-2"></a>[Phase goal](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#phase-goal-2) ·
<a name="67a--teletext-data-plane"></a>[67.A — Teletext data plane](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#67a--teletext-data-plane) ·
<a name="67b--hbbtv-application-discovery"></a>[67.B — HbbTV application discovery](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#67b--hbbtv-application-discovery) ·
<a name="67c--hbbtv-clientapplication-runtime"></a>[67.C — HbbTV client/application runtime](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#67c--hbbtv-clientapplication-runtime) ·
<a name="phase-67-safety-invariants"></a>[Phase-67 safety invariants](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#phase-67-safety-invariants) ·
<a name="phase-67-acceptance-gate"></a>[Phase-67 acceptance gate](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#phase-67-acceptance-gate) ·
<a name="explicitly-deferred--not-required-to-close-phase-67"></a>[Explicitly deferred / not required to close Phase 67](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#explicitly-deferred--not-required-to-close-phase-67) ·
<a name="phase-goal-3"></a>[Phase goal](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#phase-goal-3) ·
<a name="coherent-implementation-verticals-1"></a>[Coherent implementation verticals](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#coherent-implementation-verticals-1) ·
<a name="68a--read-only-osd-observation"></a>[68.A — Read-only OSD observation](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#68a--read-only-osd-observation) ·
<a name="68b--sequence-delta-and-resynchronization"></a>[68.B — Sequence, delta and resynchronization](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#68b--sequence-delta-and-resynchronization) ·
<a name="68c--authenticated-agent-transport"></a>[68.C — Authenticated Agent transport](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#68c--authenticated-agent-transport) ·
<a name="68d--authorized-view-session-admission"></a>[68.D — Authorized view-session admission](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#68d--authorized-view-session-admission) ·
<a name="68e--viewer-bindings-and-bounded-multi-viewer-delivery"></a>[68.E — Viewer bindings and bounded multi-viewer delivery](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#68e--viewer-bindings-and-bounded-multi-viewer-delivery) ·
<a name="68f--controller-lease"></a>[68.F — Controller lease](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#68f--controller-lease) ·
<a name="68g--allowlisted-input"></a>[68.G — Allowlisted input](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#68g--allowlisted-input) ·
<a name="phase-68-acceptance-gate"></a>[Phase-68 acceptance gate](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#phase-68-acceptance-gate) ·
<a name="phase-goal-4"></a>[Phase goal](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#phase-goal-4) ·
<a name="coherent-implementation-verticals-2"></a>[Coherent implementation verticals](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#coherent-implementation-verticals-2) ·
<a name="cross-cutting-platform-productization-roadmap"></a>[Cross-cutting platform productization roadmap](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#cross-cutting-platform-productization-roadmap) ·
<a name="media-tools-mtenc32--software-encoding-einstellungen-14112026"></a>[Media Tools MT.ENC3.2 – Software-Encoding-Einstellungen (14.11.2026)](https://github.com/hotzenplotz5/vdr-suite/blob/f373c40a3568ae9c5945a0e3118656cab9269a4a/docs/planning/roadmap.md#media-tools-mtenc32--software-encoding-einstellungen-14112026)

</details>
