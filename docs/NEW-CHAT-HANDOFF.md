# VDR-Suite New Chat Handoff

**Start with the task actually authorized by the maintainer.** Read [AGENTS.md](../AGENTS.md), [CURRENT](CURRENT.md), the [strict roadmap](planning/roadmap.md) and the applicable workstream. Older API/Multiuser checkpoints below preserve evidence; they do not choose the next task or require an old branch, hardware test or installation. Current root rules override superseded operational examples.

## API-v1 – abgeschlossener Entwicklungsumfang / Restabnahme seit 04.12.2026

Bei API-v1-Arbeit zuerst [CURRENT](CURRENT.md), den [Feature-Freeze](planning/public-v1-coverage-roadmap.md) und die [zentrale F8-Matrix](development/public-v1-final-hardware-acceptance.md) lesen. PR #563 ist integriert; der ehemalige Finalisierungsbranch wurde gelöscht. Nur noch auf `main` weiterarbeiten, keine neue Phase, keine flächendeckende Legacy-Migration. Marks/Cut ist als Public-v1-Source integriert; reguläres epgsearch ohne Patch-/native CAS-Pflicht ist der akzeptierte Vertrag (17.11.2026). Bestehende PASS nicht wiederholen. Keine neue Hardware-Mutation ohne separate Freigabe. Die [API-Referenz](../api/README.md) ist der aktuelle Entwickler-Einstieg. Die folgenden älteren Checkpoints sind historische Evidenz und keine neuen Aufträge.

## Current implementation boundary

Treat Phase 69 - Public API and Client Compatibility Hardening as completed; none - Phase 70 - Recommendation and Content Knowledge Graph not started. Phase 70 - Recommendation and Content Knowledge Graph requires an accepted runtime ADR and explicit kickoff. [Phase 69 Closeout](development/phase-69-closeout.md) · [Phase 62 Closeout](development/phase-62-closeout.md) · [69.C](development/phase-69c-closeout.md) · [69.D](development/phase-69d-closeout.md) · [69.E](development/phase-69e-closeout.md). Repository evidence: docs/development/phase-69d-closeout.md and docs/development/phase-69e-closeout.md.

MU.6C and MU.6D merged; MU.7 REAL YAVDR PASS / PR #413; MU.8 and subsequent Device boundaries: see [Multiuser](development/post-phase69-multiuser-workstream.md). Legacy Basic runtime compatibility is removed. [Post-Phase-69 P2 Legacy Basic Retirement Closeout](development/post-phase69-p2-legacy-basic-retirement-closeout.md).

## Mandatory reading order

[AGENTS.md](../AGENTS.md), [CURRENT](CURRENT.md), [strict roadmap](planning/roadmap.md), [phase map](planning/phase-map.md), [Golden User Journeys](planning/golden-user-journeys.md), [ADRs](adr/index.md), [completed phases](development/completed-phases.md), and applicable contracts. [Media Tools](../addons/media-tools/ROADMAP.md) · [MLD](../packaging/mld66/README-first-run.md). Verify live ref and actual CI; distinguish source, install, runtime and hardware.

Root-level `AGENTS.md` is binding. Status reports are progress updates, not stopping points. Surface-scoped validation: unrelated queued/running CI does not block already-approved progress. A genuinely external dependency is a blocked wait state, not project completion; re-read relevant repository/CI state before reporting it. If the result matters to the next authorized gate, re-read that run before ending the working response. Continue the authorized workstream to its requested end state. Never end with an executable next step still available through the current tools; execute it instead.

## Command presentation contract

Every shell command intended for the user to copy or execute must be presented inside a normal fenced Markdown code block. Never place executable commands in prose, inline-code fragments, writing blocks, generated UI controls or custom code-block formats. For requested test/install/diagnosis, the final answer must contain those commands in ordinary copyable Markdown code blocks. Enter and verify the actual checkout; no invented paths, fail-fast, permissions changes or unnecessary builds.

## Binding daemon build and installation manifest

The answer must use the heading `## Lokaler Bau, Test und Installation` where the applicable daemon install flow is requested, with exactly one ordinary fenced Markdown `bash` block without IDs, attributes or metadata. For the established yaVDR checkout, the mandatory daemon flow has this shape: existing verified checkout, exact authorized branch/ref, existing build/cache and install contract. `git pull --ff-only origin <exact-branch>` is mandatory for the established checkout. Do not add package-manager commands, dependency bootstrapping, a second clone, backups, rollback scripts, HTTP checks, browser checks or unrelated diagnostics unless explicitly requested or proven necessary by an observed failure. Keep the answer branch-/PR-specific and as short as the complete safe flow permits. [Full exact manifest and conditions](https://github.com/hotzenplotz5/vdr-suite/blob/739f5f5664ab06b3b956091c282f8371ccd7ce36/docs/NEW-CHAT-HANDOFF.md#binding-daemon-build-and-installation-manifest); current AGENTS takes precedence.

## Binding branch- and PR-specific installed-result acceptance manifest

## Prüfung des installierten Ergebnisses

A successful build, file installation and `active (running)` service state prove only that deployment completed. Never describe an acceptance item as passed merely because the daemon started or automated CI is green. [Original acceptance manifest](https://github.com/hotzenplotz5/vdr-suite/blob/739f5f5664ab06b3b956091c282f8371ccd7ce36/docs/NEW-CHAT-HANDOFF.md#binding-branch--and-pr-specific-installed-result-acceptance-manifest).

[Complete original handoff](https://github.com/hotzenplotz5/vdr-suite/blob/739f5f5664ab06b3b956091c282f8371ccd7ce36/docs/NEW-CHAT-HANDOFF.md) — retained historical evidence, not a second current task list.
