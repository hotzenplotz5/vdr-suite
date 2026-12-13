# PWA — Local-first, cache-backed Webfrontend

## Decision and scope (2026-11-19)

Maintainer direction: prioritize the PWA/local-cache modernization of the
existing VDR-Suite Webfrontend as the next frontend development workstream.
**Current status: performance experiments paused by maintainer decision 2026-11-21; see the retained freeze below.** Ordinary browser use is the primary beneficiary; installation as a PWA is
optional. This is a non-numbered cross-cutting workstream, not Phase 70,
a separate Android application, a framework migration, or permission to
change unrelated MLD, HbbTV, playback or Media Tools behavior.

IPTVnator is the motivating comparison: a locally available web UI and
persistent client data are useful patterns. This is not a claim of identical
transport, backend architecture, workload or measured performance. Do not
copy its code or switch VDR-Suite to Angular. Recheck its current upstream
architecture if a concrete design choice depends on it.

## Evidence and existing architecture

The existing Home-performance work remains unaccepted in the real browser.
On 2026-11-19 the operator installed HOME.P7.1
(`7086e3e04e218a9676dea6a09325d2cde194e050`), passed
`test_phase66_home_inline_discovery.js` and the installed-file comparison,
but reported visible Series artwork missing even after minutes.

The subsequent initial-home diagnostic (75,526.9 ms observation interval,
mixed/warm cache) recorded 255 total observed Resource Timing entries,
15 Recording metadata reads, 178 image elements, 135 complete image elements,
123 lazy image elements, 4,374,719 image transfer bytes, three metadata-image
HTTP 404 entries and zero observed long tasks. The previous capture observed
8,774,871 image transfer bytes and 250 total resource entries; the earlier
baseline observed 640 entries including 384 metadata reads. These are
different samples, not controlled timing benchmarks. img.complete alone is
not proof of successful decode or visibility; lazily deferred offscreen
images need not load. The latest preview rows all request variant=home;
that parameter alone does not prove resized dimensions. Neither the browser
nor a server bottleneck has been isolated by these aggregate data.
A persistent cache cannot fix missing artwork, 404s or slow first delivery.

Reuse the existing server-owned SQLite/read models, canonical Recording and
backend identities, Home projection/render owners, server artwork preview
cache (core/media/ArtworkPreviewCache), existing Client API and shared SSE
change feed. Preserve [ADR-0019](../adr/ADR-0019-sse-event-stream-transport-strategy.md)
and [ADR-0067](../adr/ADR-0067-human-account-backend-access-administration.md).
The inspected Home branch has no manifest/service-worker registration in
index.html and no IndexedDB-based Home persistence in the inspected app.js
and Home paths; confirm the current tree before implementation. Never
introduce another domain authority or a parallel SSE stream.

## Target client architecture

- One existing UI for normal browsers and optional installed PWA; preserve
  layout, navigation, focus, prefix-aware URLs, localization and playback.
- Versioned app shell: manifest and a narrowly scoped Service Worker;
  existing deferred assets and server-composed bundles must remain coherent
  across updates. Authenticated HTML/credentials and arbitrary API responses
  must not be cached as public static assets. Verify actual serving, MIME,
  scope, HTTPS, proxy/subpath and package installation paths.
- IndexedDB: bounded, versioned, asynchronous, disposable client read-model
  snapshots (initially Home). Store only necessary successful projections,
  stable IDs, scope, schema and server revision/cursor. The server remains
  authoritative. Show valid cached data promptly while revalidating; never
  block normal online behavior on unavailable storage, migration or quota.
- Artwork: reuse existing HTTP caching and revision semantics; explicitly
  manage bounded Cache Storage or an equivalent browser-local image cache
  only for eligible successful authorized preview responses. Keep Home
  previews separate from detail originals. Do not persist errors, arbitrary
  URLs, streaming segments or unversioned images indefinitely; handle changed
  images/removals and eviction without destroying unrelated site storage.
- Loading priority: immediately render shell and known visible cards, prefer
  visible posters over offscreen work, keep incremental rendering and bounded
  requests. Missing images use genuine fallback; diagnose source/404/latency
  independently of cached-start performance.
- SSE: reuse canonical change events and cursor/reconnect semantics.
  Invalidate/re-fetch only affected domain/backend/IDs where the existing
  contracts permit; reconcile gaps once using authoritative snapshots.
  No new polling, duplicate stream, blind full reload, or blind write replay.

## Scope and account isolation from PWA.1

The current authenticated identity, authorized backend scope and grants are
authoritative. Design scope/cache boundaries before persisting private data.
Separate origin/installation, account, backend and where appropriate
permission scope; prevent cross-account leakage from Cache Storage, IndexedDB,
service-worker responses, concurrent tabs, login/logout, backend switching
and changed or revoked grants. Do not expose private cached content before
current authorization is established. Do not assume an offline device can
verify revocation; baseline offline behavior is a public shell and a clear
offline indicator, not unverified private data access. A private offline
policy requires an explicit separate decision. No cached login tokens,
passwords, CSRF credentials or generic mutation responses; no new
server-side grants, gates or permissions. Live operations, timer changes,
recording edits and playback retain their existing online contracts; no
offline write queue. Unavailable persistent storage must fall back to the
existing authenticated network path.

## Ordered implementation slices

| Slice | Scope and completion evidence |
| --- | --- |
| PWA.1 | Implement manifest and minimal versioned app-shell Service Worker with normal-browser progressive enhancement, scope/auth separation, update lifecycle, supported deployment wiring, and safe fallback. Test installed asset routing, subpath, stale bundle updates, no protected-response leakage, and absence of SW support. |
| PWA.2 | Introduce one small IndexedDB client persistence owner for scoped Home read models; test migration, storage failure, corrupt/partial snapshots, logout, account/backend changes, and concurrent tabs from the start. |
| PWA.3 | Bounded persistent Artwork cache and visible-first image delivery; reuse canonical preview URLs/revisions and server cache. Diagnose 404/missing posters and cold-cache delivery separately; test image version changes, failures, quota/eviction, logout and isolation. |
| PWA.4 | Wire cached Home projections into existing production lifecycles: Newly Recorded, Series, Genres, folders, Recent Movies, Continue Watching, then suitable EPG/Live Home data. Preserve current UI and live playback; stale EPG/current programme must be identifiable or refreshed. |
| PWA.5 | Wire existing SSE events, scoped invalidation and reconnect/cursor gap reconciliation into persistent snapshots. Test rapid events, duplicates, gaps, stale in-flight fetches, and changes across sessions without full Home reload. |
| PWA.6 | Offline/reconnect behavior: visible connection state, public shell when authorization unavailable, verified recovery, no offline write replay. Do not broaden private offline access without approval. |
| PWA.7 | End-to-end account/backend/grant isolation audit and cleanup regressions (not a deferral of security from earlier slices). |
| PWA.8 | Normal browser and optional installed PWA parity on Android and desktop; validate proxy/base-path, app updates and installability where supported. No separate native APK in this workstream. |
| PWA.9 | Controlled real-browser acceptance and regression closure; verify cold/warm/return, visibility, correctness, storage degradation, account switching, package/install and existing playback/SSE behavior. |

Account isolation and regression evidence apply throughout. Deliver coherent
incremental slices, not nine independent cache frameworks. No new branch
without the maintainer's explicit permission. New standalone work normally
starts from verified main under the existing branch lifecycle; the active
Home branch contains the unmerged optimization dependency, so explicitly
resolve integration rather than rebase, force-push or discard it. The
maintainer's kickoff is for PWA.1; no speculative feature expansion.

## PWA.15 — vorlaeufiger Performance-Freeze (Maintainerentscheidung 2026-11-21)

**Status: PAUSIERT, nicht abgeschlossen; kein Rollback und kein neuer
Implementierungs-Slice.** Der vorherige Performance-Chat wurde versehentlich
geloescht. Die nachfolgenden Angaben erhalten den aus Git-Historie,
bestehendem Entwicklungsplan und vorliegenden realen Rueckmeldungen
belegbaren technischen Stand; sie sind kein Ersatz fuer nicht mehr
vorliegende Messdaten.

- **Bewaehrte Basis:** PWA.15.17 wurde auf dem realen yaVDR nach
  PWA.15.18 als deutlich schneller bestaetigt. Beibehalten werden die
  kompatiblen Teiluebernahmen aus PWA.15.19/.20/.21/.23 und der
  rein visuelle schwarze `No Artwork`-Fallback aus PWA.15.25
  fuer vier Home-Poster-Renderer. Fehlende URLs verursachen dabei
  keinen Bildrequest; Image-Fehler werden nicht dauerhaft negativ
  gespeichert. Der zuletzt gesondert dokumentierte
  PWA.15.25-Renderer-/Installationsstand wurde mit
  `PWA1525_INSTALLATION=PASS` gemeldet. Das allein beweist keine
  allgemeine Browser-Performanceabnahme.
- **Ausdruecklich nicht wieder einfuehren:** Die auf dem echten yaVDR
  als langsam gemeldete PWA.15.18-Vorlauf-/Observer-Aenderung;
  ebenso die spaeter verworfene PWA.15.22-Aenderung. PWA.15.24
  (Controllerwechsel-/Proof-Recovery) wurde nach fehlgeschlagener
  subjektiver Performanceabnahme mit
  `8be6119bba7d9935b29e260f26d141742ef92123` revertiert.
  Ein gruenes Unit-Testergebnis ersetzt diese realen Beobachtungen nicht.
- **Offen, nicht als PASS deklarieren:** Vergleichbare Messungen fuer
  Home-Kaltstart, Warmstart und Rueckkehr zur Home-Seite;
  Zeit bis zum sichtbaren ersten Artwork der initial sichtbaren
  Rails, nach Scroll-/Swipe-Bewegung sowie unter echten Cache-/
  Service-Worker-Lebenszyklen; Nachweis fuer Series-, Movies-,
  Genre- und Folder-Cover. Noch sichtbare HTTP-404 oder fehlende
  Metadaten sind separat ursachenbezogen zu behandeln.
- **Wiederaufnahme spaeter:** Exakten dann aktuellen `main`-
  und installierten Browser-Stand feststellen, bereits bestehende
  opt-in Performance-Diagnostik und kontrollierte Cold-/Warm-/
  Return-Messungen wiederverwenden, Unterschiede nach Request-
  Start/Netzwerk/Service Worker/Decode/Rendering trennen, nur
  belegte Engpaesse mit kleinen kompatiblen Slices beheben und
  jeden Kandidaten mit der schnellen Ausgangsbasis im realen
  yaVDR vergleichen. Keine neue allgemeine Queue, keine
  zusaetzlichen Wartegates, keine Polling-Schleifen und keine
  pauschale Cache- oder Berechtigungsumstellung.
- **Abgrenzung:** Der Freeze betrifft nur weitere Performance-
  Experimente. Er beendet weder das PWA-Projekt noch blockiert er
  funktionale Fehlerkorrekturen (insbesondere allgemeine
  Artwork-URL-/HTTP-404-Ursachen), MLD, API, Paketierung oder
  sonstige bereits genehmigte VDR-Suite-Arbeit.

Wiederaufnahme nur nach neuer Maintainer-Priorisierung; bis dahin
keine weiteren PWA.15.x-Optimierungs-Commits allein wegen dieser
offenen Messpunkte. Der aktuelle Stand wird bewusst konserviert.

## Measurable acceptance (provisional targets, not guarantees)

Compare baseline and candidate with the same authenticated account, backend,
inventory, browser/version, viewport and network. Record if authentication
time is included; use navigation time zero and separately measure shell
interactive, first meaningful rail, first visible successful poster and all
eligible visible posters (excluding genuinely missing images). Record network
TTFB/download, request count/bytes, cache source/hits, decode success, input
latency and errors. Compare cold cache, warm reload/new tab/browser restart,
warm Home return, direct normal browser vs diagnostic frame, Android
Chrome/Edge and desktop, home LAN vs remote if feasible. Do not force the
entire offscreen inventory to load as a performance target.

Warm authenticated target: shell usable in about 0.5–1 s; meaningful Home
with cached visible posters about 1–2 s (aim at no more than 2–3 s for eligible
visible images under agreed test conditions). Cold start target: progressive
usable UI without global artwork/metadata barriers and materially faster
visible poster completion than baseline; establish numerical cold targets
from a controlled baseline. No additional new polling. No reported
speedup until measured; no merge or accepted status based on docs or
synthetic tests alone.

Record UNIT/CONTRACT, production integration, relevant CI and real-browser
evidence separately. Preserve existing AGENTS.md rules; no CI wait after
each tiny commit, no main merge/Ready transition without explicit approval,
no unnecessary daemon rebuild or runtime restart for frontend-only code.


## Historical implementation evidence

[Complete original implementation timeline](../history/pwa-local-first-development-timeline-20261119-20261121.md). Former section anchors remain below; dated source candidates are not a new task list.

<details>
<summary>Historical section links</summary>

## PWA.1 — implementation checkpoint (2026-11-19)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa1--implementation-checkpoint-2026-11-19).

## PWA.2 — IndexedDB owner checkpoint (2026-11-19)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa2--indexeddb-owner-checkpoint-2026-11-19).

## PWA.3 — persistent artwork checkpoint (2026-11-19)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa3--persistent-artwork-checkpoint-2026-11-19).

## PWA.4 — scoped Home previews and authoritative readback (2026-11-19)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa4--scoped-home-previews-and-authoritative-readback-2026-11-19).

## PWA.5 — persistent SSE synchronization (2026-11-19)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa5--persistent-sse-synchronization-2026-11-19).

## PWA.6 — offline and verified recovery (2026-11-19)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa6--offline-and-verified-recovery-2026-11-19).

## PWA.7 — multiuser/cache isolation audit (2026-11-19)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa7--multiusercache-isolation-audit-2026-11-19).

## PWA.8 — optional installed Android and desktop frontend (2026-11-19)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa8--optional-installed-android-and-desktop-frontend-2026-11-19).

### Installation and device acceptance

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#installation-and-device-acceptance).

## PWA.9 — controlled acceptance run sheet (2026-11-19)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa9--controlled-acceptance-run-sheet-2026-11-19).

## PWA.9 — operator runtime evidence and remaining performance deficit

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa9--operator-runtime-evidence-and-remaining-performance-deficit).

## PWA.10 — versioned, cache-first public app shell (2026-11-19)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa10--versioned-cache-first-public-app-shell-2026-11-19).

## PWA.10.1 — Random Folder Rail artwork correction (2026-11-19)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa101--random-folder-rail-artwork-correction-2026-11-19).

## PWA.11 — locally served recording artwork after existing Home authorization

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa11--locally-served-recording-artwork-after-existing-home-authorization).

## PWA.11.1 — artwork capacity and observable cache behavior (2026-11-19)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa111--artwork-capacity-and-observable-cache-behavior-2026-11-19).

## PWA.11.2 — measured artwork proof expiry (2026-11-19)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa112--measured-artwork-proof-expiry-2026-11-19).

## PWA.11.3 — direct recording artwork preview cache (2026-11-19)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa113--direct-recording-artwork-preview-cache-2026-11-19).

## PWA.12 — persistent selected TMDB Series covers (2026-11-19)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa12--persistent-selected-tmdb-series-covers-2026-11-19).

## PWA.13 — authorized Local-first startup (2026-11-19)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa13--authorized-local-first-startup-2026-11-19).

## PWA.13.1 — persistent public logo resources (2026-11-19)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa131--persistent-public-logo-resources-2026-11-19).

## PWA.13.2 — persistent scoped EPG artwork (2026-11-19)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa132--persistent-scoped-epg-artwork-2026-11-19).

## PWA.13.3 — critical startup path and measured landmarks (2026-11-19)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa133--critical-startup-path-and-measured-landmarks-2026-11-19).

## PWA.13.4 — independent startup navigation and snapshot timing (2026-11-19)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa134--independent-startup-navigation-and-snapshot-timing-2026-11-19).

## PWA.13.5 — ordered Recent Movies pages (2026-11-19)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa135--ordered-recent-movies-pages-2026-11-19).

## PWA.13.6 — intelligent rail loading (2026-11-19)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa136--intelligent-rail-loading-2026-11-19).

## PWA.13.7 — random folder performance (2026-11-19)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa137--random-folder-performance-2026-11-19).

## PWA.14.1–14.3 — inline folder artwork and layout (2026-11-19)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa141143--inline-folder-artwork-and-layout-2026-11-19).

### PWA.14.4 — bounded server-side recording artwork preparation

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa144--bounded-server-side-recording-artwork-preparation).

### PWA.14.5 — all Home folder opens use combined pages and scoped previews

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa145--all-home-folder-opens-use-combined-pages-and-scoped-previews).

### PWA.14.6 — Home subfolder cover projection

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa146--home-subfolder-cover-projection).

### PWA.14.7 — reuse the canonical Series presentation in recording folders

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa147--reuse-the-canonical-series-presentation-in-recording-folders).

### PWA.14.7 correction — do not discard the shared Series rail on count mismatch

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa147-correction--do-not-discard-the-shared-series-rail-on-count-mismatch).

## PWA.15.1 — Cold-start artwork diagnosis (2026-11-20)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa151--cold-start-artwork-diagnosis-2026-11-20).

## PWA.15.4.1 — concurrent exact-artwork reuse (2026-11-20)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa1541--concurrent-exact-artwork-reuse-2026-11-20).

## PWA.15.4.2 — no unrelated validator scan on a scoped miss (2026-11-20)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa1542--no-unrelated-validator-scan-on-a-scoped-miss-2026-11-20).

## PWA.15.4.3 — stable Recent Movies rail DOM during Home refresh (2026-11-20)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa1543--stable-recent-movies-rail-dom-during-home-refresh-2026-11-20).

## PWA.15.5 — cold Home: delay clipped poster requests until demand (2026-11-20)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa155--cold-home-delay-clipped-poster-requests-until-demand-2026-11-20).

## PWA.15.7 — Recording-folder DOM reuse without poster flicker (2026-11-20)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa157--recording-folder-dom-reuse-without-poster-flicker-2026-11-20).

## PWA.15.8 — cold Home visible artwork request priority (2026-11-20)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa158--cold-home-visible-artwork-request-priority-2026-11-20).

## Browser diagnostics — reproducible PWA artwork-cache preparation (2026-11-20)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#browser-diagnostics--reproducible-pwa-artwork-cache-preparation-2026-11-20).

### Browser diagnostics: stale controlling worker and missing clear acknowledgment (2026-11-20)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#browser-diagnostics-stale-controlling-worker-and-missing-clear-acknowledgment-2026-11-20).

## PWA.15.9 — first-viewport artwork cohort in diagnostics (2026-11-20)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa159--first-viewport-artwork-cohort-in-diagnostics-2026-11-20).

## PWA.15.10 — visible-first cold Artwork demand and backend queue evidence (2026-11-20)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa1510--visible-first-cold-artwork-demand-and-backend-queue-evidence-2026-11-20).

## PWA.15.10.1 — restore bounded offscreen rail warmup (2026-11-20)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa15101--restore-bounded-offscreen-rail-warmup-2026-11-20).

## PWA.15.11 — scroll-direction prefetch and oversized Home previews (2026-11-21)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa1511--scroll-direction-prefetch-and-oversized-home-previews-2026-11-21).

## PWA.15.12 — Einfacher Artwork-Cache ohne Kurzzeit-Freigabe (2026-11-21)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa1512--einfacher-artwork-cache-ohne-kurzzeit-freigabe-2026-11-21).

## PWA.15.14 — Lookahead-Slots bei sichtbarem Artwork freigeben (2026-11-21)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa1514--lookahead-slots-bei-sichtbarem-artwork-freigeben-2026-11-21).

## PWA.15.15 — Scrollgeschwindigkeit und gestuftes Lookahead (2026-11-21)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa1515--scrollgeschwindigkeit-und-gestuftes-lookahead-2026-11-21).

## PWA.15.16 — Messung der Service-Worker-Artwork-Wartephasen (2026-11-21)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa1516--messung-der-service-worker-artwork-wartephasen-2026-11-21).

## PWA.15.17 — Niedrig priorisierte, begrenzte Artwork-Revalidierung (2026-11-21)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa1517--niedrig-priorisierte-begrenzte-artwork-revalidierung-2026-11-21).

## PWA.15.19 (kompatibler Teil) — HTTP-Prioritaetszaehler auf PWA.15.17 (2026-11-21)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa1519-kompatibler-teil--http-prioritaetszaehler-auf-pwa1517-2026-11-21).

## PWA.15.25 No-Artwork-Fallback, kompatibel mit schnellem PWA.15.17 (2026-11-21)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa1525-no-artwork-fallback-kompatibel-mit-schnellem-pwa1517-2026-11-21).

## PWA.15.20 (kompatibel) — Opt-in Ursachenmessung bei schneller Home-Basis (2026-11-21)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa1520-kompatibel--opt-in-ursachenmessung-bei-schneller-home-basis-2026-11-21).

## PWA.15.21 (kompatibel) — Nahes Artwork zuerst, Fast-Swipe-Vorlauf beenden (2026-11-21)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa1521-kompatibel--nahes-artwork-zuerst-fast-swipe-vorlauf-beenden-2026-11-21).

## PWA.15.23 kompatibel — optionale SW-/Proof-Lebenszyklusdiagnose (2026-11-21)

[Historischer Nachweis](../history/pwa-local-first-development-timeline-20261119-20261121.md#pwa1523-kompatibel--optionale-sw-proof-lebenszyklusdiagnose-2026-11-21).

</details>
