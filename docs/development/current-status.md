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

No active numbered runtime slice. Phase 70 requires its own accepted runtime ADR. [Phase 69 Closeout](phase-69-closeout.md) · [Strict Roadmap](../planning/roadmap.md) · [Completed phases](completed-phases.md).

## Durable foundation

- **Phase 62 - Identity, RBAC and Accountability Foundation** — persistent identity, backend-scoped authorization, browser-session/CSRF protection and append-only accountability;
- **Phase 63 - Backend Agent and Secure Multi-Site Runtime** — Agent identity, generation/lease fencing, observation/command handling and explicit provider ownership;
- **Phase 64 - Timer Intent and Multi-Backend Orchestration** — `TimerIntent -> TimerAssignment -> NativeTimerBinding`, managed native fulfillment, authoritative reconciliation and controlled failover;
- **Phase 65 - Streaming Gateway and Media Sessions** — authenticated Recording/Live MediaSessions, least-transformation delivery/output policy and normalized persistent playback ownership;
- **Phase 66 - Media Home and Browse Experience** — responsive first-party Home, Live hero/preview, Continue Watching, Recording discovery, history and Golden desktop/mobile acceptance.

- Phase 67: Teletext and HbbTV discovery/session/presentation. [Closeout](phase-67-closeout.md).
- Phase 68: semantic OSD observation, continuity, authorized bounded views, exclusive controller leasing and allowlisted input. [Closeout](phase-68-closeout.md).
- Phase 69: Public API/client compatibility, operation reconciliation and stable reference-client contracts. [Closeout](phase-69-closeout.md).
- Post-Phase-66 Home and Recording presentation: [Home rebuild](post-phase66-home-rebuild-closeout.md) · [Recording detail](post-phase66-recording-detail-closeout.md). Later measured regressions remain separate work.
- Account, grants and security: MU.5 - Administration architecture contract - ADR-0067 [COMPLETED]; MU.7 - Grant-set read + desired-state grant mutation [COMPLETED - REAL YAVDR PASS / PR #413 MERGED]. MU.8A and later Device real-runtime acceptance remain distinct from source integration. [Multiuser workstream](post-phase69-multiuser-workstream.md).

## Historical accepted closeouts

- MU.6C public lifecycle and MU.6D Account CREATE/idempotency; MU.6B Account item/revision.
- [Phase 69.C Closeout](phase-69c-closeout.md) · [Phase 69.D Closeout](phase-69d-closeout.md) · [Phase 69.E Closeout](phase-69e-closeout.md) · [Post-Phase-69 P2 Legacy Basic Retirement Closeout](post-phase69-p2-legacy-basic-retirement-closeout.md).

## Current implementation boundary

Public API v1 F1–F7 source development completed; F8 is remaining acceptance, not a development phase. [API guide](../../api/README.md) · [F8 acceptance](public-v1-final-hardware-acceptance.md). Recording R2/R3 and Device scope remain additive, not a reopening of earlier numbered phases. The live independent workstreams, actual source/CI/runtime status and next tasks belong to [CURRENT](../CURRENT.md).

## Related documents

[New Chat Handoff](../NEW-CHAT-HANDOFF.md) · [Architecture state](current-architecture-state.md) · [ADRs](../adr/index.md) · [Golden User Journeys](../planning/golden-user-journeys.md) · [Complete historical project-status record](https://github.com/hotzenplotz5/vdr-suite/blob/739f5f5664ab06b3b956091c282f8371ccd7ce36/docs/development/current-status.md).

The linked immutable record preserves exact prior scopes, evidence and PR references. This page is not a duplicate operational queue.
