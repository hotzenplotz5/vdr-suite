# Client API and Frontend Module Boundary Plan

**Scope:** Accepted architecture direction and historical extraction checkpoints, not the current implementation queue. [Current frontend architecture](frontend-architecture.md), [public API guide](../../api/README.md), [client API contract snapshot](web-client-api-contract-snapshot.md) and [CURRENT](../CURRENT.md) take precedence over dated implementation status, candidate endpoint names and legacy path examples below. The established smoke-check section is retained as historical regression reference; use current production composition and applicable checks.

## Navigation

- Development Index: index.md
- Current Project Status: current-status.md
- Frontend Architecture: frontend-architecture.md
- Phase Map: ../planning/phase-map.md

---

## Purpose

This document defines the next architecture boundary before
extracting more code from web/frontend/app.js.

The goal is not to reuse the current browser UI on every
platform.

The goal is to define a stable VDR-Suite Client API.

That API should be usable by:

- Web frontend
- Windows client
- Linux client
- Android and iOS clients
- TV frontend

Each client may have its own user interface.

---

## Core Decision

VDR-Suite should expose a stable client-facing API.

Clients should not directly depend on:

- VDR internals
- VDR restfulapi response quirks
- epgsearch command details
- SVDRP transport details
- plugin-specific JSON shapes

Architecture direction:

- VDR, restfulapi, epgsearch and tvscraper are sources.
- VDR-Suite Backend normalizes those sources.
- VDR-Suite Client API exposes stable HTTP and JSON.
- Web frontend is one client of that API.
- Windows client is another client.
- Linux client is another client.
- Mobile clients are other clients.
- TV frontend is another client.

The web frontend is therefore not the shared architecture.

It is one implementation on top of the shared Client API.

---

## Non-Goal

Do not try to reuse browser DOM code directly in Windows,
Linux or TV clients.

The following must remain platform-specific:

- DOM rendering
- focus handling
- keyboard navigation
- remote-control navigation
- mobile layout behavior
- TV safe-area design
- large-card TV design
- Windows and Linux native widgets
- animations
- interaction details

The reusable part is the API contract.

View-model semantics may also be shared where useful.

---

## Layer Model

### 1. Server API Contract

The server API is the stable HTTP and JSON contract exposed
by VDR-Suite.

It hides:

- VDR plugin differences
- restfulapi JSON shape differences
- epgsearch command and parsing details
- SVDRP transport details
- cache and live fallback decisions
- per-backend permissions

### 2. Client API Wrapper

Each platform may have its own wrapper around the server API.

For the web frontend this should become:

- web/frontend/api/client-api.js

This file must be DOM-free.

Allowed in client-api.js:

- fetch
- URL construction
- JSON parsing
- HTTP error normalization
- backend id propagation
- read-only capability flags
- write capability flags

Not allowed in client-api.js:

- document.createElement
- CSS class decisions
- timer-card rendering
- channel-logo DOM rendering
- module tab manipulation

### 3. UI Modules

UI modules consume the Client API wrapper.

UI modules render platform-specific views.

Target web frontend shape:

- web/frontend/index.html
  - static shell and script order
- web/frontend/style.css
  - shared and module-specific CSS
- web/frontend/app.js
  - bootstrap and module router during migration
- web/frontend/api/client-api.js
  - DOM-free Client API wrapper
- web/frontend/modules/timers.js
  - Timer UI module
- web/frontend/modules/epg.js
  - EPG UI module
- web/frontend/modules/recordings.js
  - Recording UI module
- web/frontend/modules/searchtimers.js
  - SearchTimer UI module
- web/frontend/modules/channels.js
  - Channel UI module
- web/frontend/helpers/dom.js
  - DOM helper functions
- web/frontend/helpers/format.js
  - formatting helper functions
- web/frontend/helpers/channel-logos.js
  - channel logo helper functions

Extraction must be incremental.

The current app.js remains the bootstrap and module router
until modules are migrated.

### Channel Browser Dependency Inventory

Phase 59.11d records the current Channel browser dependency boundary before
additional extraction work.

`web/frontend/channel-browser.js` is already separated as its own frontend
asset, but it is not yet an isolated module. It still depends on shared
runtime state and helper functions owned by `web/frontend/app.js`.

Current app.js-owned helper dependencies:

- `frontendChannelId`
- `frontendEventChannelId`
- `parseFrontendEventEpoch`
- `frontendEventEnd`
- `formatEpgClockFromEpoch`
- `formatEpgDuration`
- `epgEventTitle`
- `epgEventSubtitle`
- `epgChannelTitle`
- `createEpgEventDetailCard`
- `fetchCachedOrLiveEpgWindow`
- `fetchCachedEpgWindowForVisibleChannel`
- `selectedEpgBackendId`
- `epgWindowBounds`
- `renderChannelList`

Current app.js-owned runtime state dependencies:

- `currentEvents`
- `selectedModule`
- `detailDataElement`

Current non-app frontend dependency:

- `createChannelLogoElement` from the channel logo frontend helper.

Current Client API dependency:

- `window.VdrSuiteClientApi.fetchClientEpgCacheRefresh`

Boundary rule for upcoming slices:

- Do not move the Channel browser blindly.
- First replace app.js-owned data and DOM dependencies with an explicit
  `configureContext(...)` style boundary similar to the Recording browser.
- Keep HTTP ownership in `web/frontend/api/client-api.js`.
- Keep `channel-browser.js` free of direct `fetch()` calls and direct
  `/api/epg/cache/refresh` literals.

Current Channel browser extraction boundary:

- Phase 59.11e introduced `window.VdrSuiteChannelBrowser.configureContext(...)`.
- Phase 59.11f wired `app.js` to configure the Channel browser context with
  the current detail mount target.
- Phase 59.11g routed Channel browser mount-target access through
  `channelBrowserDetailDataElement()`.
- Phase 59.11h guards the context boundary and prevents direct
  `detailDataElement.replaceChildren(...)` or `detailDataElement.appendChild(...)`
  regressions inside `channel-browser.js`.

Channel browser modularization readiness:

- Phase 59.11j moved `addText` behavior into a local Channel browser DOM text helper.
- Phase 59.11k guards the local DOM text helper so global `addText(...)` does not return.
- Phase 59.11l moved `firstValue` behavior into a local Channel browser response helper.
- Phase 59.11m guards the local first-value helper so global `firstValue(...)` does not return.
- Phase 59.11n moved `listFromResponse` behavior into a local Channel browser response helper.
- Phase 59.11o moved `listEventsFromEpgResponse` behavior into a local Channel browser response helper.
- Phase 59.11p guards local Channel browser response helpers so global list helpers do not return.
- Phase 59.11q marks the Channel browser ready for the first explicit Module API slice.

Current Channel browser module state:

- Phase 59.12a introduced `window.VdrSuiteChannelBrowser.renderList(data)`.
- Phase 59.12a kept the legacy global `renderChannelList(data)` only as a compatibility bridge.
- Phase 59.12b routes `app.js` through `window.VdrSuiteChannelBrowser.renderList(data)` via `renderChannelsThroughModule(data)`.
- Phase 59.12c guards the temporary legacy global `renderChannelList` bridge and prevents app.js from using it directly.
- Phase 59.12d removes the temporary global `renderChannelList(data)` bridge from `channel-browser.js`.
- Phase 59.12e documents the module-path constraint before moving the physical asset.

Frontend module asset contract:

- Channel source-of-truth: `web/frontend/modules/channels.js`.
- Channel runtime-compatible script path: `/frontend/channel-browser.js`.
- Recording source-of-truth: `web/frontend/modules/recordings.js`.
- Recording runtime-compatible script path: `/frontend/recording-browser.js`.
- `mk/install.mk` installs both module source files and their runtime-compatible copies.
- Staging install tests verify that each runtime-compatible copy is byte-identical to its module source.
- `index.html` keeps loading the runtime-compatible script paths until daemon/static serving rollout is safe.
- `check_frontend_ownership_contracts.py` prevents direct `/frontend/modules/channels.js` and `/frontend/modules/recordings.js` script loading before that rollout.
- `/frontend/modules/channels.js` and `/frontend/modules/recordings.js` remain prepared for later direct module-path loading.
- Keep runtime HTTP access routed through `window.VdrSuiteClientApi`.

Phase 59.15 closeout:

- Channel and Recording browser source files now live under `web/frontend/modules/`.
- Runtime-compatible script paths remain authoritative for the deployed daemon:
  - `/frontend/channel-browser.js`
  - `/frontend/recording-browser.js`
- Install rules keep runtime-compatible copies byte-identical to their module sources.
- Ownership guards protect script order, runtime paths, module sources, install copies and smoke-check documentation.
- The next architectural step is Phase 60 frontend platform work: shared bootstrap, module registry, shared UI helpers and continued Client API consolidation.

Phase 60 Frontend Platform roadmap anchor:

- Phase 60 must not start by moving another large browser file.
- First target: a small `web/frontend/platform/` foundation with explicit runtime-safe loading.
- Phase 60.1b prepares `/frontend/platform/bootstrap.js` static serving and install contracts before creating or loading the bootstrap asset.
- Phase 60.1c creates `web/frontend/platform/bootstrap.js` as a DOM-free namespace anchor.
- Phase 60.1d loads `/frontend/platform/bootstrap.js` before `/frontend/api/client-api.js` and guards the load order.
- Phase 60.1e extends the runtime smoke check with `window.VdrSuitePlatform.isLoaded()`.
- Phase 60.1f closes the minimal bootstrap contract: `/frontend/platform/bootstrap.js` is served, installed, loaded first, DOM-free and smoke-checked.
- Planned platform pieces:
  - frontend bootstrap boundary
  - module registry
  - shared DOM/UI helper namespace
  - shared formatting helper namespace
  - continued `window.VdrSuiteClientApi` consolidation

Phase 60.2 module registry roadmap:

- Do not connect existing Channel or Recording browser modules to the registry yet.
- Phase 60.2b extends `web/frontend/platform/bootstrap.js` with a private DOM-free module registry.
- Planned registry API:
  - `registerModule(name, moduleApi)`
  - `getModule(name)`
  - `hasModule(name)`
  - `listModules()`
- Registry names must be stable strings such as `channels` and `recordings`.
- Registry storage must remain private inside `platform/bootstrap.js`.
- Registry methods must avoid DOM access, HTTP access and dynamic script loading.
- Phase 60.2b provides the registry API but does not register Channel or Recording browser modules yet.
- Phase 60.2c guards the smoke-check expectation that the registry starts empty before module registration slices.
- Phase 60.2d prepares Channel browser registration by guarding the existing `window.VdrSuiteChannelBrowser` API and preventing early `channels` registry registration.
- Phase 60.2e registers the Channel browser API as `channels` in `window.VdrSuitePlatform` while keeping `window.VdrSuiteChannelBrowser` authoritative for existing callers.
- Phase 60.2f guards the runtime smoke-check expectations for Channel registry lookup.
- Phase 60.2g prepares Recording browser registration by guarding the existing `window.VdrSuiteRecordingBrowser` API and preventing early `recordings` registry registration.
- Phase 60.2h registers the Recording browser API as `recordings` in `window.VdrSuitePlatform` while keeping `window.VdrSuiteRecordingBrowser` authoritative for existing callers.
- Phase 60.2i guards the runtime smoke-check expectations for combined Channel and Recording registry lookup.
- Existing globals remain authoritative until dedicated migration slices:
  - `window.VdrSuiteChannelBrowser`
  - `window.VdrSuiteRecordingBrowser`
- Existing browser modules remain on their runtime-compatible script paths until daemon/static rollout is deliberately changed.
- Every platform slice must preserve the Phase 59 smoke-check expectations for `Kanäle` and `Aufnahmen`.

Phase 60.2 closeout:

- `window.VdrSuitePlatform` owns the private module registry.
- Registry API is stable:
  - `registerModule(name, moduleApi)`
  - `getModule(name)`
  - `hasModule(name)`
  - `listModules()`
- Registered modules:
  - `channels`
  - `recordings`
- Compatibility globals remain authoritative for existing callers:
  - `window.VdrSuiteChannelBrowser`
  - `window.VdrSuiteRecordingBrowser`
- Runtime-compatible script paths remain authoritative until daemon/static rollout is deliberately changed.
- The next frontend platform block is Phase 60.3 Shared UI Foundation.

Frontend module runtime smoke check:

- After installing frontend assets, hard-reload the browser.
- Verify `window.VdrSuitePlatform.isLoaded()` returns `true` after hard reload.
- Verify `window.VdrSuitePlatform.listModules()` returns `['channels', 'recordings', 'timers', 'searchtimers']` after Channel, Recording, Timer and SearchTimer module registration.
- Verify `window.VdrSuitePlatform.hasModule('channels')` returns `true`.
- Verify `window.VdrSuitePlatform.hasModule('recordings')` returns `true`.
- Verify `window.VdrSuitePlatform.hasModule('timers')` returns `true`.
- Verify `window.VdrSuitePlatform.hasModule('searchtimers')` returns `true`.
- Verify `window.VdrSuitePlatform.getModule('channels') === window.VdrSuiteChannelBrowser` returns `true`.
- Verify `window.VdrSuitePlatform.getModule('recordings') === window.VdrSuiteRecordingBrowser` returns `true`.
- Verify `window.VdrSuitePlatform.getModule('timers') === window.VdrSuiteTimerBrowser` returns `true` with the active `web/frontend/modules/timers.js` Timer module.
- Verify `window.VdrSuitePlatform.getModule('searchtimers') === window.VdrSuiteSearchTimerBrowser` returns `true` with the active `web/frontend/modules/searchtimers.js` SearchTimer module.
- `web/frontend/modules/timers.js` owns Timer list rendering; `app.js` still owns Timer loading and conflict fetching in this slice.
- `app.js` no longer owns `renderTimerList(...)`; its Timer browser fallback fails clearly if `modules/timers.js` is unavailable.
- Timer conflict panel rendering is owned by `modules/timers.js` via `renderConflicts(...)`; the former app-owned conflict renderer fallback has been removed.
- Timer ownership contracts now verify target architecture only: app-owned Timer loading/bridges in `app.js`, Timer list and conflict rendering in `modules/timers.js`.
- `web/frontend/modules/searchtimers.js` now owns SearchTimer list rendering and displays Live-parity slots for VPS, blacklist, filters, preview and write actions.
- `app.js` no longer owns `renderSearchTimerList(...)`; SearchTimer list rendering is now module-owned.
- SearchTimer list cards group Live-parity fields into Basis, Aufnahmeoptionen, Kanal/Zeit/Dauer, Wiederholungen/Blacklist and remaining advanced Live fields.
- SearchTimer shows a disabled editor shell with fields for search text, active state, VPS/PDC, channel/time filters, blacklist IDs and prepared Preview/Save/Cancel actions.
- Timer list rendering is routed through `renderTimersThroughModule(...)`, which resolves `timers` via `VdrSuitePlatform.getModule('timers')` with legacy fallback.
- Timer browser context is configured through `configureTimerBrowserContextBoundary()`, including the platform-resolved `timers` mount target and `VdrSuiteFrontendHelpers`.
- App-owned Timer rendering consumes the Timer context through `configureContext(...)` and renders into the context-provided mount target with `detailDataElement` fallback.
- Timer conflict rendering also consumes the Timer context mount target, so list and conflict panel share one module-owned render surface.
- Shared helper source `web/frontend/platform/helpers.js` is loaded after `platform/bootstrap.js` and before `api/client-api.js`.
- Verify the `Kanäle` module renders channel groups and selected-channel programmes.
- Verify the `Aufnahmen` module renders the recording tree and opens recording details.
- Verify the browser console has no missing script errors for:
  - `/frontend/channel-browser.js`
  - `/frontend/recording-browser.js`
- Verify the browser console has no accidental direct module path load errors for:
  - `/frontend/modules/channels.js`
  - `/frontend/modules/recordings.js`
- If the running daemon is not rebuilt/restarted, the runtime-compatible script paths remain authoritative.
- `check_frontend_ownership_contracts.py` guards this smoke-check section so it does not disappear during later module work.

Recording browser module-path preparation:

- The logical Recording browser module API already exists as `window.VdrSuiteRecordingBrowser`.
- The current runtime script remains `/frontend/recording-browser.js`.
- The source-of-truth file is now `web/frontend/modules/recordings.js`.
- Phase 59.14b prepares install and static serving contracts for `web/frontend/modules/recordings.js` before the physical asset move.
- Phase 59.14c applies the Channel browser compatibility-copy pattern to Recording browser: `recording-browser.js` remains the runtime path and is verified against `modules/recordings.js` when the module source exists.
- Phase 59.14d moves the physical Recording browser source to `web/frontend/modules/recordings.js`.
- Phase 59.14e aligns frontend ownership guards with `web/frontend/modules/recordings.js` as the source of truth.
- Phase 59.14f makes `modules/recordings.js` installation mandatory and verifies the runtime `/frontend/recording-browser.js` compatibility copy.

Next phase direction:

- Move formatting helpers only after the Module API bridge is stable.
- Plan a separate backend-aware static asset path slice before any physical file move into `web/frontend/modules/`.

---

## Candidate Client API Endpoints

The exact route names may evolve.

The client contract should cover these read-only endpoints:

- GET /api/client/backends
  - list available backends
- GET /api/client/dashboard
  - dashboard summary
- GET /api/client/timers
  - timer list
- GET /api/client/timer-conflicts
  - timer conflict report
- GET /api/client/epg/now-next
  - now and next EPG summary
- GET /api/client/epg/window
  - EPG time window
- GET /api/client/channels
  - channel list
- GET /api/client/recordings
  - recording list
- GET /api/client/searchtimers
  - SearchTimer list
- GET /api/client/capabilities
  - client capability report

The client contract should cover these mutation endpoints:

- POST /api/client/timers
  - create timer
- PUT /api/client/timers/{id}
  - update timer
- DELETE /api/client/timers/{id}
  - delete timer
- POST /api/client/searchtimers
  - create SearchTimer
- PUT /api/client/searchtimers/{id}
  - update SearchTimer
- DELETE /api/client/searchtimers/{id}
  - delete SearchTimer
- POST /api/client/recordings/actions/validate
  - validate recording action
- POST /api/client/recordings/actions/execute
  - execute recording action

The existing /api/vdr routes can continue to exist.

The future /api/client layer should become the stable
multi-client contract.

---

## Client ViewModel Direction

Raw backend objects are not ideal for every client.

Future client responses should provide frontend-friendly
view-model fields where useful.

Useful fields include:

- backendId
  - stable backend identifier
- backendName
  - display name
- readonly
  - whether the selected backend is read-only
- source
  - live, cache, fallback or similar source marker
- items
  - client-friendly rows or cards
- items.id
  - stable item id
- items.title
  - display title
- items.channelName
  - human-readable channel name
- items.startText
  - formatted start text where useful
- items.endText
  - formatted end text where useful
- items.status
  - client-facing status
- items.hasConflict
  - conflict marker for Timer views
- conflicts.count
  - number of conflicts
- conflicts.severity
  - none, warning, critical or similar severity

This avoids duplicating formatting and conflict interpretation
in every client.

---

## Multi-Backend and Permission Requirements

The Client API must always be ready for multiple backends.

Required fields:

- backendId
- backendName
- readonly
- capabilities
- source
- lastUpdated
- permissions

The second-site read-only requirement must be explicit.

A client should not infer read-only behavior from UI state.

Every mutation response must be backend-scoped.

Every mutation response must be permission-aware.

---

## TV Frontend Requirements

A TV frontend is not just a scaled web page.

TV-specific requirements:

- remote-control focus navigation
- predictable focus order
- large target cards
- reduced text density
- visible loading states
- visible error states
- no hover-only interactions
- no dependency on precise pointer movement
- minimal DOM complexity for weaker embedded browsers

The Client API should provide clean enough data for TV views.

A TV UI should not need backend-specific logic.

---

## Web Frontend Migration Order

Recommended next phases:

- Phase 58.98
  - Web Client API Wrapper
- Phase 58.99
  - Extract Timer Web Module
- Phase 59.00
  - Extract Channel Web Module
- Phase 59.01
  - Extract EPG Web Module
- Phase 59.02
  - Extract Recording Web Module
- Phase 59.03
  - Extract SearchTimer Web Module

Do not extract all modules at once.

The first implementation step should be:

- web/frontend/api/client-api.js

This creates the seam between HTTP access and DOM rendering.

---

## First Implementation Slice

The first code slice should be intentionally small.

Target file:

- web/frontend/api/client-api.js

Initial functions:

- fetchClientTimers
- fetchClientTimerConflicts
- fetchClientChannels
- fetchClientEpgWindow
- fetchClientRecordings
- fetchClientSearchTimers

At first these functions may wrap existing /api/vdr routes.

They do not require a new backend route immediately.

This allows web modularization before the final /api/client
route layer is introduced.

---

## Guard Rules

The existing frontend ownership guard remains valid.

Additional future guard rules should be added when
client-api.js exists.

Future guard rules:

- client-api.js must not use document.createElement
- client-api.js must not access detailDataElement
- client-api.js must not assign CSS classes
- modules/*.js may render DOM
- modules/*.js should call client-api.js for data
- helpers/*.js must stay domain-specific
- helpers/*.js must not become bootstraps

---

## Acceptance Criteria

Phase 58.97 is complete when:

- this plan exists
- it is linked from the development index
- current status references this plan
- no production code is moved yet
- make test-frontend-contracts still passes
- make test-phase-map-coverage still passes

---


## Historical implementation checkpoints

All older Phase 58/59 implementation records are preserved in the [original document](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md). The original headings remain as navigation aliases; these are not new development tasks.

## Phase 58.98 Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L614-L629).

## Phase 58.99 Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L630-L646).

## Phase 59.00 Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L647-L662).

## Phase 59.01 Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L663-L681).

## Phase 59.02a Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L682-L701).

## Phase 59.02b Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L702-L719).

## Phase 59.03 Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L720-L739).

## Back

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L740-L745).

## Phase 59.07a Web Client API Parity Refresh

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L746-L824).

## Phase 59.08a Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L825-L849).

## Phase 59.11b Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L850-L872).

## Phase 59.11a1 Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L873-L895).

## Phase 59.11a Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L896-L919).

## Phase 59.10r Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L920-L945).

## Phase 59.10q Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L946-L972).

## Phase 59.10p Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L973-L999).

## Phase 59.10o Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1000-L1024).

## Phase 59.10n Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1025-L1051).

## Phase 59.10m Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1052-L1077).

## Phase 59.10l Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1078-L1102).

## Phase 59.10k Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1103-L1135).

## Phase 59.10j Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1136-L1162).

## Phase 59.10i Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1163-L1198).

## Phase 59.10h Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1199-L1228).

## Phase 59.10g Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1229-L1255).

## Phase 59.10f Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1256-L1281).

## Phase 59.10e Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1282-L1309).

## Phase 59.10d Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1310-L1336).

## Phase 59.10c Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1337-L1362).

## Phase 59.10b Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1363-L1385).

## Phase 59.10a Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1386-L1409).

## Phase 59.09f Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1410-L1431).

## Phase 59.09e Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1432-L1458).

## Phase 59.09d Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1459-L1487).

## Phase 59.09c Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1488-L1515).

## Phase 59.09b Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1516-L1544).

## Phase 59.09a Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1545-L1567).

## Phase 59.08j Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1568-L1597).

## Phase 59.08i Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1598-L1619).

## Phase 59.08h Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1620-L1644).

## Phase 59.08g Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1645-L1674).

## Phase 59.08f Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1675-L1696).

## Phase 59.08e Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1697-L1718).

## Phase 59.08d Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1719-L1740).

## Phase 59.08c Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1741-L1764).

## Phase 59.08b Implementation Status

[Original evidence](https://github.com/hotzenplotz5/vdr-suite/blob/1d5f9ecae82ade42c85e3267ebd35dc911225f7a/docs/development/client-api-frontend-module-boundary-plan.md#L1765-L1787).
