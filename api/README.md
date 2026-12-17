# VDR-Suite Public API v1 — developer guide

## Status and scope

**Development of the agreed F1–F7 feature scope is complete.** It is integrated on
`main` (PR [#563](https://github.com/hotzenplotz5/vdr-suite/pull/563),
merge 2026-12-04). The feature freeze of 2026-11-30 still applies.
This is **not a final API-v1 release or a claim that every route is hardware
accepted**. The [OpenAPI 3.1 reference](openapi.json) documents **151 HTTP
method/resource contracts across 127 path templates** at this documentation
checkpoint, including explicitly first-party-private versioned routes.
Coverage remains **partial**: counts are not proof of complete method,
schema, error, grant or SDK equivalence.

- [CURRENT](../docs/CURRENT.md) — current operational status.
- [Completed F1–F7 scope record](../docs/planning/public-v1-coverage-roadmap.md)
  — completed development, not an active roadmap.
- [Central F8 acceptance matrix](../docs/development/public-v1-final-hardware-acceptance.md)
  — sole operative hardware acceptance plan, including accepted results.
- [ADR-0048](../docs/adr/ADR-0048-public-api-versioning-error-compatibility-contract.md)
  — compatibility and error policy.

The stable external client surface is distinct from first-party browser
operations, pre-v1 compatibility aliases and internal provider interfaces.
A versioned URL alone does not establish a public guarantee. Private browser
cache/identity/EPG/operations and legacy provider adapters may remain; migrating
them solely to change their URLs is not part of this release. Optional add-ons,
platform packaging and TV applications have their own acceptance states.

## Contract coverage and compatibility

At the 13.12.2026 source checkpoint the OpenAPI document contains 151 method/path pairs across 127 templates. Seven operations explicitly carry `x-vdr-suite-contract-visibility: first-party-private`; the other 144 do not thereby establish unrestricted external compatibility. Device pairing POST is explicitly marked as a partial path. The [updated F1 inventory](../docs/development/api-v1-f1-parity-report.md) classifies all documented pairs and explains its historical browser wrapper limits. The existing [source guard](../tools/check_public_v1_openapi.py) checks audited handler and authorization anchors, headers and response descriptions; it is not full schema validation or runtime acceptance.

Optional [Music development API](../addons/music/API-v1.md) is source-integrated and has reference-client helpers but intentionally does not yet appear in the audited partial OpenAPI. Its native provider, actor and browser-media boundaries remain as documented. Do not treat this as a missing F1–F7 release requirement or automatically promote it. Image Gallery/Media Tools and media transport are represented only in their documented audited scope.

Use the [JavaScript reference client](../clients/reference-js/README.md) for supported method families, not as proof of one-to-one SDK coverage. A full future method/schema/error/grant/SDK comparison needs production route and security evidence per operation; no new API, mandatory release gate or compatibility claim follows from this inventory.

## Getting started

Use the origin and reverse-proxy base path of your own VDR-Suite installation.
The base is the externally reachable prefix immediately before `/api/v1`.

```bash
SUITE_BASE='https://suite.example/vdr-suite'
curl --fail-with-body -sS "${SUITE_BASE}/api/v1"
curl --fail-with-body -sS "${SUITE_BASE}/api/v1/capabilities"
```

Discovery may be anonymous at the application layer; a reverse proxy may
apply its own authentication. Advertised capabilities describe availability,
not permissions. For protected requests use an authenticated identity with
explicit grants for the selected backend. A Device credential is **not** an
ordinary Bearer token. Obtain it via the documented pairing workflow and store
it in the client platform's protected credential store.

```bash
# DEVICE_CREDENTIAL is an already issued credentialId.secret, supplied securely.
curl --fail-with-body -sS \
  -H "Authorization: VDR-Suite-Device ${DEVICE_CREDENTIAL}" \
  "${SUITE_BASE}/api/v1/backends"

# Replace BACKEND_ID with a backend returned for this actor.
curl --fail-with-body -sS -G \
  -H "Authorization: VDR-Suite-Device ${DEVICE_CREDENTIAL}" \
  --data-urlencode "backendId=${BACKEND_ID}" \
  --data-urlencode 'limit=20' \
  "${SUITE_BASE}/api/v1/channels"
```

These examples are read-only and use placeholders, not actual credentials.
Do not place credentials in URLs, logs or source control. Use HTTPS for
external clients; never disable TLS verification.

## Authentication and authorization

| Transport | Intended use | Contract |
| --- | --- | --- |
| Browser session cookie | First-party Human Account; protected writes also require `X-CSRF-Token` | [Account grants](accounts-and-grants.md), [credential/session administration](account-security-administration.md) |
| Device credential | Paired TV or other Device Service Actor, exact route and backend grants | [Pairing](device-pairing.md), [Device lifecycle](device-lifecycle.md) |
| Pairing token | Bounded pairing status and one-time credential issuance; not an actor credential | [Pairing](device-pairing.md), [approval and grants](device-administration.md) |
| Managed Basic | Deployment-conditional; only routes and actors admitted by the existing server policy | [F2 authentication parity](../docs/development/api-v1-f2-security-parity.md) |
| Media session cookie / media authorization | Only active authorized media-session byte delivery, separate from control-plane credentials | [Recording playback](device-recording-playback.md), [Live TV](device-live-tv-playback.md) |

Pairing grants no automatic content access. Discover backends with the same
actor that will read or mutate a resource; preserve the exact backend and
opaque public IDs in subsequent requests. Administrator approval and backend
grants are separate operations. Never use a browser administrator as a
substitute for a Device test, and never retry a denied request through a
private provider route.

The OpenAPI security alternatives describe supported transport shapes, not a
grant catalogue or a new security authority. The existing
[SecurityHttpGate](../core/security/include/SecurityHttpGate.h) and domain
owners enforce authentication, scoped grants, CSRF, ownership and current
availability.

## Contract catalogue

Use the linked domain guide together with the exact method/path and schema in
[OpenAPI](openapi.json). The domain guides explain semantics that cannot be
inferred from DTOs alone.

| Domain | Public-v1 contract / developer reference |
| --- | --- |
| Discovery and backends | [Backend discovery](backend-discovery.md), `GET /api/v1`, `/capabilities`, `/backends` |
| Channels | [Channel collection](channel-collection.md): scoped lists, native-number ordering, adjacent-channel and complete catalogue modes |
| EPG, search, genres | [EPG window](public-epg-window-pagination.md), [recording/EPG browse](recording-browse-epg.md), [EPG genres](epg-genres-public-v1.md), [generic search](public-v1-generic-search.md) |
| Recording browse and metadata | [Browse and folders](recording-browse-epg.md), [metadata detail](public-recording-metadata-detail.md), [artwork](public-recording-artwork.md), [metadata resolve](public-v1-metadata-resolve.md) |
| Recording actions | [Validate/execute rename, move, delete](recording-actions.md), [Marks/Cut and recordings.edit](../docs/development/api-v1-f6-recording-marks-cut-scope.md) |
| Timers and assignments | [TimerAssignments](timer-assignments.md), [EPG TimerIntent](epg-timer-intents.md), [native/manual timer REST and JS contracts](../clients/reference-js/README.md); see OpenAPI for AUX, native live list, direct editor actions and conflicts |
| SearchTimers | [SearchTimer contract](search-timers.md): list/detail, stored and draft preview, create, revision and mutations |
| Durable operations | [Operation status](operation-status.md) — admission, ETag, idempotency, reconciliation |
| Human Accounts | [Accounts/grants](accounts-and-grants.md), [mutations](account-mutations.md), [credentials and sessions](account-security-administration.md) |
| Device identity | [Pairing](device-pairing.md), [administration](device-administration.md), [lifecycle](device-lifecycle.md) |
| Live TV and media | [Device Live TV](device-live-tv-playback.md), [Recording playback, tracks, subtitles, trickplay, progress and shared resume](device-recording-playback.md) |
| Events | [Device SSE](device-live-events.md), [Operation status/events](operation-status.md); browser event routes are first-party |
| Optional add-ons | [Media Tools](../addons/media-tools/README.md), [Image Gallery](../addons/image-gallery/README.md), and the matching OpenAPI operations; availability and grants remain runtime-specific |
| Music (independent development scope) | [Music development API](../addons/music/API-v1.md) — not part of the frozen F1–F7 contract or the audited OpenAPI count |

## Common client semantics

**Identity and pagination.** IDs are opaque and backend-scoped where specified.
Do not decode `rec_`, native binding IDs, `op_` or cursors to derive a
filesystem path or provider resource. Follow the documented next cursor with
identical scope/filter/sort; restart the list on a stale cursor according to its
contract. Flat Recording and Channel collections use keyset pagination; folder,
genre and some search views use offset pagination. A partial response, cached
snapshot, unavailable source or unknown inventory is not an authoritative empty
result.

**Reads and revisions.** Conditional item reads may return 304 with no body;
reuse only the matching previously authorized representation. Do not invent
ETags on unrevisioned items or collections. Use the exact returned opaque
`ETag`/revision for the operation that defines it.

**Writes and failures.** Where specified, send `If-Match` and an
`Idempotency-Key` for one logical operation. HTTP 202 acknowledges admission,
not native execution. Observe its returned Operation through the documented
read/SSE contract and reconcile using the native readback. A timeout or
`outcome_unknown` is not proof of no effect; do not blindly redispatch.
Use the endpoint's exact error representation: Public Problem Details is the
common contract, while some existing runtime/add-on paths have JSON error
envelopes. Handle 401 (authentication), 403 (authorization/CSRF), 404
(not found or hidden), 409 (conflict), 412 (revision), 422 (invalid semantic
request) and 503 (unavailable) where specified. Do not treat every 200 as
success for every source.

**Events.** Subscribe to the existing Device or Operation SSE contract
with the correct actor and backend; treat updates as invalidation hints and
read the authoritative snapshot. On reconnect, epoch change, gap or resync,
reconcile from the documented snapshot; do not manufacture replay events or
introduce periodic data polling. The client owns stream lifecycle and backoff.
See [Device SSE](device-live-events.md).

**Playback.** Discover actual player capabilities; create the appropriate
owned MediaSession, use its returned media transport, and stop it explicitly.
A successful session response does not prove picture, sound, seeking or
subtitle decoding. Progress is a measured playback position, not elapsed
wall time. Shared history requires explicit administrator-approved playback
account binding and current grants; unlinked Devices are independent actors.
See [Device recording playback](device-recording-playback.md).

**Native VDR authority.** Native tuner, timer, recording, marks and cut
execution stays in VDR through existing service/Agent/SuiteBridge adapters.
Standard epgsearch is the supported SearchTimer basis; CREATE/LIST use
RESTfulAPI and version/update/toggle/delete use existing SVDRP internally.
Native lock-atomic CAS and persistent native generation guarantees are not
promised. The [central matrix](../docs/development/public-v1-final-hardware-acceptance.md)
records the operator's 2026-11-17 decision and remaining evidence.

## JavaScript reference client

The [reference client](../clients/reference-js/README.md) is source code, not
a published npm package or a TV player. Use its exported
`VdrSuitePublicV1Client.createClient({baseUrl, fetch, headers, credentials})`
with the caller's existing transport. It does not create credentials, acquire
grants, automatically poll operations, retry uncertain mutations or fall back
to legacy endpoints. Browser-only helpers are not external Device contracts.
See the client guide for concrete call signatures and the
[implementation](../clients/reference-js/public-v1-client.js).

Samsung Tizen and Hisense VIDAA use the public server contract and supply their own credential storage, player and lifecycle. Kodi and other prospective external clients can use the same supported contracts; this does not assert an implemented Kodi add-on. [SuiteOSD](https://github.com/hotzenplotz5/vdr-plugin-suiteosd) is a native local-VDR interface: it uses the public API for Suite-owned functions, not as a replacement for native VDR playback, timers or plugin services.
Historical Samsung channel-read evidence does not prove current TV playback
or update persistence. Browser playback, seek, track change, resume and SRT
were separately accepted on real yaVDR on 2026-12-03. Device-specific playback
and shared resume remain F8 acceptance items, not missing server endpoints.

## Verification and maintenance

The [REST implementation guide](rest/README.md) explains the owner boundary.
The existing [OpenAPI checker](../tools/check_public_v1_openapi.py) and
[regression tests](../tools/tests/test_public_v1_openapi.py) run under
`make test-docs`; the [route inventory guard](../tools/check_phase69_public_api_inventory.py)
covers its explicit source inventory. Neither proves all dynamic paths,
methods, schema equivalence or real deployed behavior. The
[acceptance runner](../tools/api-v1-acceptance/README.md) has its own bounded
coverage. Do not promote private endpoints, infer grants, or declare complete
OpenAPI coverage just because a route literal or client helper exists.
Review the exact runtime owner, authorization, method, response/error,
documentation and existing tests for any remaining public contract gap.

The one F8 acceptance plan remains the
[central matrix](../docs/development/public-v1-final-hardware-acceptance.md).
Previously accepted tests are retained. The final installed candidate,
remaining new/special-case tests and final release decision are separate from
source documentation. No installation or live mutation is authorized by this
guide.

[Project README](../README.md) · [Documentation home](../docs/index.md)
