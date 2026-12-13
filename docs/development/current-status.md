# VDR-Suite Current Project Status

## Status ownership

Exact operational phase state is maintained only in [Current State](../CURRENT.md). This file provides stable narrative context and must not become a second copy of active PR tips or transient CI state.

### Preferred edit path for new chats

Prefer direct GitHub repository updates for existing files when the connector can perform the complete bounded edit safely. Read the complete file content required for the change, write a coherent commit on the intended branch and inspect the resulting diff before treating the update as correct.

Use local edits first only when the change requires:

- local build/test execution that cannot be represented by the connector;
- multi-file transformations that are materially safer in a checked-out worktree;
- binary/generated-file handling unavailable through the connector; or
- a workaround because the GitHub connector blocks a file operation.

GitHub-first does not weaken review safety: keep updates fast-forward-only, do not replace a complete file from a truncated fetch, and do not mark Draft PRs Ready or merge them without explicit approval.

## Platform position

Latest completed numbered runtime phase: **Phase 69 - Public API and Client Compatibility Hardening**.

Current active numbered runtime phase: **none - Phase 70 - Recommendation and Content Knowledge Graph not started**.

Next strict numbered runtime phase: **Phase 70 - Recommendation and Content Knowledge Graph**.

Current active numbered runtime slice: **none - Phase 70 - Recommendation and Content Knowledge Graph not started**.

Historical cross-cutting productization workstream documented below: **Multiuser / Account and Backend Access Administration**. For current independent workstreams and their acceptance boundaries see [CURRENT](../CURRENT.md).

Current Multiuser architecture slice: **MU.5 - Administration architecture contract - ADR-0067 [COMPLETED]**.

Multiuser source/runtime status: **see [Current State](../CURRENT.md); MU.10C1-E3 source merges follow real-accepted MU.10B, without proving live Device acceptance**.

Latest completed Multiuser runtime slice: **see [Current State](../CURRENT.md) for the exact acceptance checkpoint**.

Completed MU.7 sub-slice: **MU.7 - Grant-set read + desired-state grant mutation [COMPLETED - REAL YAVDR PASS / PR #413 MERGED]**.

Next product slice: **not determined by this narrative document; consult [Current State](../CURRENT.md) and the active Multiuser workstream**.

The accepted historical Account lifecycle contracts remain discoverable via [MU.6B Public Account item / revision](post-phase69-mu6b-public-account-item.md), [MU.6C Public Account lifecycle mutation](post-phase69-mu6c-public-account-lifecycle-mutation.md) and [MU.6D Account CREATE / idempotency](post-phase69-mu6d-account-create-idempotency.md); these pointers are not a second active status record.

MU.0–MU.9 administration work and MU.10A/B pairing have accepted bounded evidence, while the later MU.10C1/D1/E1-E3 code is also merged without that merge proving live runtime acceptance. MU.8A retains a separately documented real-runtime acceptance gap. Consult [Current State](../CURRENT.md) for volatile gates, [Multiuser Productization Workstream](post-phase69-multiuser-workstream.md) for dependencies, and the original slice documents for exact PR-specific evidence.

69.D is completed; durable evidence is in
[Phase 69.D Closeout](phase-69d-closeout.md). PR #363 accepted the backend-scoped
TimerAssignment collection and its standard envelope/keyset contract. PR #364
accepted the federated Channel collection with explicit per-source status and
safe partial multi-backend semantics. Both preserve existing authorities and do
not promote legacy collection shapes by analogy.

69.E is completed; durable evidence is in
[Phase 69.E Closeout](phase-69e-closeout.md). PR #366 established the
machine-readable compatibility/deprecation policy and PR #367 classified the
complete retained unversioned route surface without inventing a successor or
deprecation.

69.F and Phase 69 are completed; durable evidence is in
[Phase 69 Closeout](phase-69-closeout.md). The accepted browser hardening
eliminates arbitrary-error route fallback probing, and the independent
public-v1 JavaScript reference client exactly covers all eight stable
method/resource contracts without promoting private or pre-v1 domains.
Phase 70 is not started and requires its own accepted runtime ADR.

Phase 69.C remains completed; durable evidence is in
[Phase 69.C Closeout](phase-69c-closeout.md). The accepted 69.D collection
contracts remain documented in
[Phase 69.D TimerAssignment Collection](phase-69d-timer-assignment-collection.md)
and [Phase 69.D Federated Public Channel Collection](phase-69d-public-channel-federation.md).

Accepted Phase-68 slices include **68.A semantic observation, 68.B Agent-local continuity/resynchronization, 68.C authenticated Agent transport, 68.D authorized bounded view sessions, 68.E bounded viewer bindings/multi-viewer delivery, 68.F exclusive controller leasing and 68.G allowlisted native OSD input**.

Phase 68 is completed for this accepted scope. Durable evidence: [Phase 68 Closeout](phase-68-closeout.md), [Phase 68 Kickoff](phase-68-legacy-osd-kickoff.md), [Phase 68.D View-Session Closeout](phase-68d-view-session-authorization-closeout.md) and [Phase 68.E Viewer-Binding Closeout](phase-68e-viewer-bindings-closeout.md).

Phase 67 completed both Broadcast Companion verticals: **Teletext** and **HbbTV discovery/application-session/presentation-media runtime**.

Phase 66 is completed. Later Home/Recording/Live performance and correctness work is non-numbered post-phase hardening and is also completed for the merged accepted scopes. The consolidated Home evidence is in [Post-Phase-66 Home Rebuild Closeout](post-phase66-home-rebuild-closeout.md); the accepted current Recording-detail presentation is captured in [Post-Phase-66 Recording Detail Closeout](post-phase66-recording-detail-closeout.md).

## Durable foundation

The current platform builds on these completed numbered foundations:

- **Phase 62 - Identity, RBAC and Accountability Foundation** — persistent identity, backend-scoped authorization, browser-session/CSRF protection and append-only accountability;
- **Phase 63 - Backend Agent and Secure Multi-Site Runtime** — Agent identity, generation/lease fencing, observation/command handling and explicit provider ownership;
- **Phase 64 - Timer Intent and Multi-Backend Orchestration** — `TimerIntent -> TimerAssignment -> NativeTimerBinding`, managed native fulfillment, authoritative reconciliation and controlled failover;
- **Phase 65 - Streaming Gateway and Media Sessions** — authenticated Recording/Live MediaSessions, least-transformation delivery/output policy and normalized persistent playback ownership;
- **Phase 66 - Media Home and Browse Experience** — responsive first-party Home, Live hero/preview, Continue Watching, Recording discovery, history and Golden desktop/mobile acceptance.

## Post-Phase-66 delivered state

The post-phase work did not create a new numbered phase. It hardened and completed product behavior on top of the accepted Phase-66 ownership model.

### Home performance and lifecycle

Merged work preserves immediate browse behavior while reducing unnecessary rebuilds and duplicated work:

- Hero browsing does not rebuild programme rails;
- same-backend warm Home return reuses complete projections where valid;
- Recording Discovery/Series work is progressively fenced and avoids global metadata fan-out;
- recent movie expansion preserves the mounted rail and position;
- EPG cache timeout recovery and preview-cache fast paths prevent avoidable stale/fallback presentation;
- the public EPG artwork/metadata cache routes required by the Home/metadata readers are restored and guarded after the H2/H2.1 rewrite regression.

### Home rebuild / current presentation

The merged post-Phase-66 Home rebuild establishes a coherent current presentation across:

- Home shell and responsive navigation;
- `Was läuft jetzt` / `Was läuft danach`;
- newly recorded content;
- Movies / recent movies / Genres;
- Series -> seasons -> episodes;
- canonical TVScraper/native artwork priority;
- manual Series hierarchy and artwork overrides;
- pilot/miniseries, TV-film and special handling;
- reset-to-automatic hierarchy semantics;
- canonical folder-card metadata/artwork without per-Recording browser metadata reads.

The final folder-poster regression was accepted on the real yaVDR/browser path: `The Exorcist` again shows the canonical red TVScraper portrait in Home -> Aufnahmeordner -> Horror instead of a Recording still.

### Series metadata/artwork follow-up

The Phase-66 closeout historically recorded an unresolved Series metadata/artwork projection symptom. That item is no longer current. Subsequent merged work added explicit unsettled/settled metadata semantics, bounded retries, progressive/scoped completion, hierarchy repair and retained canonical Series ownership. The later Home rebuild completed manual hierarchy/artwork behavior and protected the accepted no-fan-out performance boundary.

### Recording detail / cinematic Hero

The current Recordings 2 detail surface is no longer just the older technical detail layout. The accepted post-Phase-66 detail work provides:

- a cinematic/full-page Hero composition for the selected Recording;
- compact factual metadata and prominent playback entry;
- restored Recording actions through the existing action owner;
- selected-Recording metadata/artwork fallback from the existing Recording cache when richer TVScraper metadata is unavailable;
- clickable cast/person presentation backed by the canonical local person-search owner;
- related Recording cards using normal Recordings 2 navigation;
- retained metadata, marks and playback modes inside the canonical Recordings 2 detail owner;
- Metadata-mode bottom navigation for `Aufnahme | Scraper | Schauspieler | Bilder`, including a usable 2 x 2 mobile layout;
- canonical-owner playback prewarm so explicit Play can start immediately while `autoPlay:false` is preserved through fallback/restart-seek decorators and prewarm itself never advances playback;
- corrected related-Genre poster selection where locked manual posters remain authoritative and native portrait metadata wins before weaker preferred-artwork fallback;
- explicit on-demand server-side TMDB Trailer lookup through the Web Client API owner;
- privacy-enhanced `youtube-nocookie.com` playback with autoplay disabled, rendered inline below related Recording cards instead of in a modal overlay;
- real yaVDR/browser/mobile validation including Hero rendering, local cast search, metadata navigation, paused prewarm and inline Trailer playback.

See [Post-Phase-66 Recording Detail Closeout](post-phase66-recording-detail-closeout.md) for the accepted PR/runtime identity and boundaries through PR #298 / merge `2b0d0990974244eac90e9be711843678c77e301d`.

### Native Recording editing

Post-Phase-66 native Recording marks/cutting is also merged and documented separately in [Post-Phase-66 Native Recording Editing Closeout](post-phase66-recording-editing-closeout.md). VDR remains the canonical marks/cutter authority. Later marks-control hardening must be treated separately until it has its own accepted merged evidence.

### Live-TV lifecycle stabilization

The completed Phase-65 persistent playback architecture remains authoritative. A later browser regression showed that continuous Live/MSE playback could emit `HTMLMediaElement.ended`; the persistent shell incorrectly translated that into a hard stop and destroyed the still-owned MediaSession, producing the observed backend `client_closed` terminal reason.

The accepted stabilization removes `ended` as an implicit Live-TV STOP boundary while retaining the real boundaries: explicit stop, backend change, browser-session loss, replacement handoff and fatal player error. The focused lifecycle regression passed and the corrected frontend ran on the real yaVDR/browser path beyond the previous failure window without dropping.

The durable evidence lives in [Phase 65.D.1 Persistent Browser Playback Shell Closeout](phase-65d1-persistent-browser-playback-shell-closeout.md).

## Phase 67 completed state

**Phase 67 is completed.** Teletext merged through PR #293 and HbbTV discovery/session/presentation-media runtime merged through PR #300 / `5fe2b73abaeb85f2b5c2cecf7c0c86753aef3d30`.

The accepted Broadcast Companion runtime provides normalized Teletext reads/rendering plus fenced HbbTV discovery, Suite-owned application sessions, normalized input, session-owned presentation/media integration and stale-context cleanup while preserving Phase-65 media ownership.

See [Phase 67 Closeout](phase-67-closeout.md) and [Phase 67 Teletext Closeout](phase-67-teletext-closeout.md).

## Forward ordering

```text
Phase 64 reliable Timer orchestration engine [COMPLETED]
  -> Phase 65 Streaming Gateway and Media Sessions [COMPLETED]
  -> Phase 66 Media Home and Browse Experience [COMPLETED]
  -> Phase 67 Broadcast Companion Services: Teletext and HbbTV [COMPLETED]
  -> Phase 68 Legacy OSD Compatibility Bridge [COMPLETED]
  -> Phase 69 Public API and Client Compatibility Hardening [COMPLETED]
  -> Phase 70 Recommendation and Content Knowledge Graph [NOT STARTED]
```

ADR-0054 remains the binding completed Broadcast Companion architecture. ADR-0047 owns the completed Phase-68 Legacy OSD boundary, and ADR-0048 owns the completed Phase-69 public API/client compatibility boundary.

## Retained deferred boundaries

Legacy OSD (Phase 68), the stable public `/api/v1` client boundary (Phase 69) and Legacy Basic retirement are completed and are not deferred work.

The following remain explicit open/deferred boundaries rather than unfinished Phase 65/66 work:

- user-visible growing-Recording seek where unsupported capability remains truthful;
- Live-TV timeshift;
- recommendation/content graph runtime (Phase 70), which still requires its dedicated accepted ADR;
- remaining Multiuser/Device product and real-runtime acceptance boundaries: MU.9 is completed; Device credential/source functions through MU.10E3 are merged, but cannot be called installed or end-to-end accepted without separate live evidence in [Current State](../CURRENT.md);
- broad Timer Product UI, which remains gated on completion of the required Multiuser Account/backend access administration surface.

## Additive Recording R2 and Device integration (source merged)

The 2026-10-11 `main` code includes bounded Public-v1 Recording/EPG browse additions, owned Device Recording MediaSessions, index-backed duration/preparing projections, Device-only track inventory and canonical WebVTT/SRT subtitle selection. The Phase-69.F accepted baseline is **not expanded by inference**. Real installed-daemon identity and Hisense audio/subtitle acceptance require separate evidence; see [Current State](../CURRENT.md) and [Device Recording playback](public-v1-device-recording-playback.md).
## Related documents

- [Current State](../CURRENT.md)
- [Post-Phase-69 Multiuser Productization Workstream](post-phase69-multiuser-workstream.md)
- [ADR-0067 Human Account and Backend Access Administration](../adr/ADR-0067-human-account-backend-access-administration.md)
- [MU.5 Administration Architecture Acceptance](post-phase69-mu5-administration-architecture-acceptance.md)
- [MU.6A Human Account Lifecycle Authority Foundation](post-phase69-mu6-account-lifecycle-foundation.md)
- [MU.6B Public Account Item + Revision/ETag](post-phase69-mu6b-public-account-item.md)
- [MU.6C Public Account Lifecycle Mutation](post-phase69-mu6c-public-account-lifecycle-mutation.md)
- [P2 Legacy Basic Retirement Closeout](post-phase69-p2-legacy-basic-retirement-closeout.md)
- [Phase 68.E Viewer-Binding Closeout](phase-68e-viewer-bindings-closeout.md)
- [Phase 67 Teletext Closeout](phase-67-teletext-closeout.md)
- [Post-Phase-66 Home Rebuild Closeout](post-phase66-home-rebuild-closeout.md)
- [Post-Phase-66 Recording Detail Closeout](post-phase66-recording-detail-closeout.md)
- [Post-Phase-66 Native Recording Editing Closeout](post-phase66-recording-editing-closeout.md)
- [Phase 65.D.1 Persistent Browser Playback Shell Closeout](phase-65d1-persistent-browser-playback-shell-closeout.md)
- [Phase 66 Closeout](phase-66-closeout.md)
- [Phase 65 Closeout](phase-65-closeout.md)
- [Phase 64 Closeout](phase-64-closeout.md)
- [Phase 62 Closeout](phase-62-closeout.md)
- [Strict Roadmap](../planning/roadmap.md)
- [Phase Map](../planning/phase-map.md)
