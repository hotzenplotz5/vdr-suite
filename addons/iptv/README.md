# IPTV add-on

Optional IPTV domain implementation for VDR-Suite. See [roadmap](ROADMAP.md), [evaluation](EVALUATION.md) and [Suite improvement candidates](SUITE-IDEAS.md). The M3U parser and source catalog are currently backend-internal; `make test-addon-iptv-m3u` exercises them without network or VDR access. The bounded HTTP/authorized stream refresh path is tested against a disposable loopback HTTP fixture through the same focused target. The Core SQLite repository persists source metadata and staged catalog generations with indexed paging. The internal M3U composition now joins acquisition, protected stream locators, durable publication and backend-only resolution; focused stream and loopback HTTP tests pass. The internal source runtime persists private URL/uploaded file definitions and refreshes the durable catalog after database reopen. Indexed group counts and literal search pages are available internally. The daemon build and runtime lifetime now include the optional IPTV owner, and authorized read API v1/activation callbacks are wired in source. Administrator URL source mutations, asynchronous refresh operations and SSE change notifications are wired in source. Actual optional payload packaging, frontend mount, public HTTP acceptance and shared MediaSession remain in development.

Package metadata is maintained separately in [modules/iptv](../../modules/iptv/README.md), as for existing optional add-ons. The native `vdr-plugin-iptv` is a separate optional VDR provider, not the Suite add-on. No new player or native recording/EPG owner is intended.

## Candidate API v1 read contract (18.12.2026)

All routes below require an authenticated existing Suite actor; they are not an anonymous provider proxy. Only the local configured backend is supported in this slice. The optional payload is not yet shipped and no IPTV feature is claimed active from the metadata scaffold.

| Method and path (under `/api/v1/addons/iptv/`) | Existing authorization | Result |
| --- | --- | --- |
| GET `activation?backendId=...` | Administrator Browser Session (`role.admin@*`) | Desired state, revision, payload observation; not effective playback capability. |
| POST `activation` | Same administrator session and existing CSRF | Existing activation body `backendId`, `desiredEnabled`, `expectedRevision` in canonical field order; enable requires available local runtime/payload and writable backend. |
| GET `sources?backendId=...` | Administrator Browser Session | Metadata-only source inventory, including revision; no original URL, uploaded bytes or private locator. |
| GET `library?backendId=...` | `channels.view` or `media.live.play` on exact backend | `enabled` and source metadata with opaque `sourceId`, name, kind, current `generation`, `catalogCurrent`; disabled is empty. |
| GET `groups?backendId=...&sourceId=...&generation=...` | Same channel/live rights | `items` of group name and count; optional `search`, `limit` (1–100, default 50), `after` (exact previous group name including empty). |
| GET `channels?backendId=...&sourceId=...&generation=...` | Same channel/live rights | `items` of entryId/name/group/kind/position; optional `search`, `group`, `limit`, `after` (nonnegative prior position; omit for first page). |
| GET `catalog-logo?backendId=...&name=...` | Same channel/live rights, exact backend, active IPTV and persisted logo consent | Opaque numeric PNG name from the channel list; private/no-store PNG, or 404 for an unavailable logo. No provider URL or public static file. |

Every page includes the requested source and generation plus `nextAfter` (null when fewer than the requested limit; a full terminal page can yield a final empty continuation). Pass the generation returned by the library; stale generation returns 409 and the client should reread the library. Source revision changes may leave last-good display metadata with `catalogCurrent=false`; this never authorizes old stream admission. No raw stream URLs or provider hints in public responses. Source create/edit and refresh submission are implemented in source; removal, file upload and actual playback routes are still pending. This is a source-level contract, not live API or OpenAPI/SDK acceptance.

### Source settings mutation

`POST /api/v1/addons/iptv/sources` uses the existing administrator Browser Session and CSRF authorization, requires a writable local backend and available IPTV runtime/payload. Exact body field order: `backendId`, `sourceId`, `expectedRevision`, `name`, `kind`, `input`. Empty sourceId and revision 0 create (201); existing opaque sourceId and positive exact revision update (200; stale revision 409). This slice accepts `kind: m3u-url` only and a private URL input; body limit 128 KiB, URL input limit 64 KiB. Response includes source metadata and current revision/generation only. A successful save does not fetch or refresh the playlist; file upload remains unimplemented publicly; use the explicit refresh route below. `getIptvLibrary`, `getIptvSources`, `getIptvGroups`, `getIptvChannels`, `saveIptvSource` use the shared Public-v1 JS client, not a second transport. Full client and daemon integration evidence remains pending.

### Asynchronous refresh

`POST /api/v1/addons/iptv/refresh` requires the existing administrator Browser Session/CSRF, writable enabled local backend, effective IPTV activation and available backend generation. Exact body fields in order: `backendId`, `sourceId`, `expectedRevision`. Required `Idempotency-Key` (1–160 visible ASCII characters). A 202 returns `operationId` and `state`; a replay with the same scope/key/revision returns the existing operation. Busy worker, stale revision or changed admission can reject with 409. No synchronous provider request on HTTP dispatch. Read the actor-scoped existing `GET /api/v1/operations/{operationId}` and subscribe to its existing `/events` stream; do not introduce a polling API. Browser backend change feed emits `iptv` on committed catalog/configuration or activation change, carrying only invalidation metadata. Re-read authorized library and generation-scoped pages. `refreshIptvSource(options, body)` uses the shared Public-v1 client. No automatic replay after crash and no second worker service/journal. Transport fixture PASS; actual daemon refresh/operation and UI/player acceptance pending.

### Optional Webfrontend and Debian payload

The optional module is reached from the existing shell's IPTV tab only after the backend's authorized library reports enabled. Administrator settings live under Settings → Add-ons → IPTV. Save requires explicit URL input; previously stored URLs are not returned or displayed. Refresh is a separate user action with an idempotency key and operation SSE status. The catalog view reads generation-scoped groups and channel pages (50 per page), with explicit search/group selection, backend-scoped invalidation and disposed-view request fencing. Current-generation live and unclassified channel rows use the shared browser Live TV panel; explicit VOD and radio entries remain non-playable. Provider URLs never reach the browser. Shared browser event adapters are preferred where available; the optional module falls back to native EventSource on the existing authenticated /api/v1/browser/events and actor-scoped operation events URLs. No new server endpoint or polling. The optional Debian runtime payload is staged by `stage-iptv-runtime` outside the base-install tree; plugin-only does not stage it. Package install and desired activation remain separate. Browser navigation/settings integration is in source; actual installed login, import, rendering and shared MediaSession playback must still be verified. No automatic resend of a refresh on navigation or restart. Source deletion, upload, durable operation reattachment after leaving the view, VOD, radio, extended HLS profiles and installed playback acceptance remain open.

### Browser live playback

`POST /api/v1/addons/iptv/playback-sessions` accepts the existing live-channel MediaSession create/stop body. Creation uses the opaque channelId `iptv:<sourceId>:<generation>:<entryId>` (32 lowercase hex characters for sourceId and generation, `iptv_` plus 32 lowercase hex characters for entryId). A verified Browser Session, CSRF, existing `media.live.play` permission and matching backend scope are required. The server verifies effective IPTV activation, source revision/current generation and entry kind before resolving the private locator. Supported inputs are direct HTTP(S) MPEG-TS and clear or AES-128 HLS with whole MPEG-TS segments. Multiplexed fragmented MP4 HLS accepts one stable, unencrypted EXT-X-MAP initialization URI with complete ftyp and moov boxes (up to 2 MiB) and whole media fragments. A changed initialization URI requires a fresh session. Master playlists use the highest declared video resolution within the client dimensions and optional hlsQuality preference ("720p" or "480p"). Omitted or unknown preferences use client dimensions alone. When all declared resolutions exceed the preference, the smallest declared video is used. Higher declared bandwidth breaks resolution ties. If resolution information is absent, provider order is preserved among equivalent candidates. Recognized audio-only variants rank behind video. The setting applies at channel start and is retained for reconnects of that player. It does not change the supplied client capabilities, switch a running stream or provide adaptive bitrate control. Relative URLs resolve against the effective playlist URL after redirects. Live playback begins with up to the last three segments and follows the media sequence. Each request uses the same private libcurl transport with TLS verification. AES-128 uses identity keys fetched privately through the same HTTP(S) transport. Explicit IVs and media-sequence IVs are supported. Key bytes stay in the backend. SAMPLE-AES, DRM, encrypted initialization sections, byte ranges, separate audio renditions, adaptive switching and low-latency partial segments remain unsupported. The existing LiveMediaSession worker, issuance, lease, profile, fMP4 gateway and shared browser player handle playback. The response exposes only the authorized same-origin `/api/v1/media/sessions/{id}/live/stream.mp4` and a path-scoped HttpOnly credential cookie. Stop verifies actor and backend ownership even after source or activation changes. No provider URL or provider credentials leave the backend. Installed acceptance still requires testing with a real provider.

## Optional channel catalog

Off by default. Enable **IPTV-org verwenden** in the IPTV add-on settings (optionally with country codes such as `DE,AT,CH`). In the IPTV view, **Senderzuordnung** shows suggestions; an administrator can accept, search for another channel or remove the mapping. Mappings are stored by VDR-Suite and never change playlist entries or VDR channels.

**Fehlende Senderlogos herunterladen** is a separate opt-in, off by default: missing logos of mapped or strongly matched channels are then cached and shown at the next list load. Third-party logo rights are not verified. New catalog logos are stored in private IPTV state and delivered only through the authorized IPTV channel-read API; switching it off denies reads, clears the queue and removes cached files (failed cleanup is retried and prevents access even on re-enable until it succeeds). Own logo files keep precedence.


**Senderkatalog** in the IPTV view browses the optional loaded metadata by country, declared feed language, category or name/alias. Pages contain at most 20 channels. It requires an imported playlist as the existing authorized context, but does not add channels or start playback. The same channels GET supports `catalogBrowse=1` with optional `catalogCountry=DE`, `catalogLanguage=deu`, `catalogCategory=news`, `catalogQuery`, and `catalogOffset` (use returned `catalogNextOffset`). Results are metadata only: no stream URLs or automatic mapping. The metadata browser itself does not play catalog streams.


**Alternative Streams** in the player checks existing authorized playlists for matching, uniquely manual/strong channel and feed identities, never starts a stream automatically, and labels the playlist of each choice. Use **Weitere Treffer suchen** or **Alle Playlist-Einträge prüfen** for further pages/aliases. A selection rechecks both entries before the existing playback path starts. If no reliable identity is available, same-playlist name matches are labeled as unconfirmed similar senders. No external catalog stream URLs are imported.


The optional sender catalog keeps a private, bounded last-good channels/feed metadata cache across restarts. On first authorized use a fresh cache avoids a new download; older data is available while an authorized read requests the existing background refresh. Invalid cache falls back to live acquisition. Disabling the catalog stops its reads/fetches; public cached metadata may remain for later re-enable. Separate logo consent/removal is unchanged. Due checks use optional per-document ETag/Last-Modified validators; a 304 reuses only its own cached document and the complete pair must still validate. Explicit same-country replacement chains can provide a read-only successor or suggestion without rewriting saved mappings. Missing records or incompatible feeds require manual correction.

### Read-only epgd proposal

The guide helper accepts `--epgd-preview` alongside the existing local
XMLTV or private HTTPS provider input. It returns a scoped, validated epgd
channelmap proposal (merge priority 1 is only a suggestion) and projected
XML digest. It does not publish, select a backend, edit channelmap, create
state or signal epgd; no publication approval is emitted. Actual epgd
owner integration and MLD/yaVDR acceptance remain open. See
[EPGD-IMPORT-CONTRACT.md](EPGD-IMPORT-CONTRACT.md), section 11.

### DVB provider mapping preview (local operator)

The common XMLTV guide helper also supports explicit DVB channel IDs from a
saved full authorized Public-v1 native channel catalog. Use
`--dvb-mapping-preview` with a local XMLTV file and exact `--map` inputs;
optionally inspect existing epgd channelmap rows. It is read-only, does not
create an IPTV binding or change DVB EIT, and is not a native import or a
live inventory verification. See [contract section 19](EPGD-IMPORT-CONTRACT.md#19-explicit-dvb-provider-key-mapping-preview-iptv6g) for the operator invocation and evidence semantics.

A validated mapping may also be exported as a portable operator-owned JSON
file via `--dvb-mapping-export`. Reuse it with `--dvb-owner-preview` and
the current catalog and guide to obtain the backend-specific XMLTV and map
proposal without writing either native owner configuration. See
[section 21](EPGD-IMPORT-CONTRACT.md#21-portable-dvb-mapping-and-owner-proposal-iptv6g).

The common VDR & Backend Settings also support collecting multiple DVB
mappings and reopening/saving the same portable file locally, with explicit
owner-specific priorities and revalidation on save. See
[section 22](EPGD-IMPORT-CONTRACT.md#22-dvb-mapping-list-in-settings-iptv6g).
Save both the mapping list and **Senderbestand für EPG-Übergabe speichern**
to obtain the two existing JSON inputs for the local owner helper. Use
the original XMLTV file alongside them. No upload or native EPG import
occurs in this browser step.

For ExtEPG, include a current native mapping export (`--extepg-map`)
and the existing Suite database location (`--database`) in the owner
preview and explicitly use the returned digest with
`--dvb-extepg-publish`. This uses the existing loopback XMLTV endpoint
for the isolated DVB source, not a second map writer. Configure mapping
in ExtEPG's native UI; HTTP acceptance is not native VDR readback. See
[section 23](EPGD-IMPORT-CONTRACT.md#23-explicit-dvb-extepg-source-import-iptv6g).

For epgd, use `--dvb-epgd-preview`, `--dvb-epgd-publish` with the
returned digest, and `--dvb-epgd-remove` for explicit withdrawal. Supply
the existing Suite database location and the same administrator-owned
epgd paths as the IPTV publisher. The shared fragment must be adopted by
the existing native map owner before XMLTV changes become publishable.
See [section 24](EPGD-IMPORT-CONTRACT.md#24-explicit-dvb-epgd-publication-iptv6h).
To switch either DVB backend, retain the original manifest and withdraw
through its native owner first. Both publication commands use the same
existing private checkpoint directory; an interrupted handoff blocks the
other backend. See [section 25](EPGD-IMPORT-CONTRACT.md#25-coordinated-dvb-backend-withdrawal-and-switch-iptv6k).
The worker-facing DVB preview/publish adapter reuses these paths and the
existing private owner profile with a durable admin/generation check.
See [section 27](EPGD-IMPORT-CONTRACT.md#27-authorized-dvb-worker-handoff-adapter-iptv6g6k).
The existing C++ worker can now reserve a DVB-scoped operation without an IPTV
source row ([section 28](EPGD-IMPORT-CONTRACT.md#28-durable-dvb-worker-reservation-iptv6g6k)).
The Core process bridge supports private staging, scoped preview and journaled
publication ([section 29](EPGD-IMPORT-CONTRACT.md#29-core-to-helper-process-bridge-iptv6g6k)).
Authenticated HTTP upload routes now use the native Core inventory and existing
worker ([section 30](EPGD-IMPORT-CONTRACT.md#30-dvb-http-preview-and-publication-iptv6g6k)).
Settings now connects these routes through an explicit server preview, separate publication confirmation and existing actor-scoped operation SSE. Browser-local exports remain available. Actual installed daemon/browser, owner adoption and native import acceptance remain open ([section 31](EPGD-IMPORT-CONTRACT.md#31-dvb-settings-preview-and-explicit-handoff-iptv6g6k)).
No MLD owner adoption or epgd runtime import is claimed.

For native EPG acceptance on either DVB or IPTV, compare a fresh
`svdrpsend LSTE` reply against the exact XMLTV airing using the read-only
`--native-readback` helper; optional `--before-svdrp-output` compares the same fixed airing before and after handoff without claiming source attribution. See [section 26](EPGD-IMPORT-CONTRACT.md#26-native-vdr-airing-readback-and-interrupted-first-publication-iptv6l).

An exact match confirms the supplied native event snapshot, not EPG
provider attribution or a newly completed import.

For read-only recording acceptance, the existing `check_recording.py` optionally compares native EPG identity, start and duration with the recording metadata and samples the audio/video at a selected native TS segment offset. See [IPTV.7b](ROADMAP.md#iptv7b--recording-status-and-capacity-evidence); this does not certify playback, timer causation or full recording integrity.

### Scoped XMLTV mapping preview

The optional IPTV runtime stages the existing guide helper under
`share/vdr-suite/iptv/extepg.py` (relative to the install prefix).
The local owner may invoke it via Python 3 with `--provider --mapping-preview`
and the existing private per-revision HTTPS provider definition. A future
authorized browser dispatch can pass `--expected-revision`,
`--expected-generation`, `--expected-guide-version` together with up to 100
repeated `--preview-native-id` values. Stale scope or unknown native IDs fail
before acquisition; output contains only requested rows when IDs are supplied.
This is read-only and does not publish or schedule updates. The browser
provider configuration and dispatch remain open; the helper does not expose
private provider URLs to the browser.

**Private provider configuration:** in Settings → Add-ons → IPTV →
Fernsehprogramm (XMLTV), an administrator can save or remove an explicit HTTPS
provider address. Existing playlist guide hints are not followed automatically.
The existing source mutation accepts kind `guide-provider` with the usual
source identity and expected revision, current `generation`, and the opaque
`providerVersion` from the selection response's `guideProviderVersion` field.
The input is a private HTTPS address (maximum 8192 ASCII bytes, default port
443, no userinfo, fragment or double-slash path) or `off` for explicit removal.
Only the resulting non-content version is returned, never the address. It uses
the existing revision-specific private file; a new playlist source revision
needs its own provider definition. Saving does not contact the provider or
publish EPG. Existing scheduled publication still checks its approved provider
identity, and pending recovery state is never removed by configuration.
Actual XMLTV preview dispatch from the browser remains open.

**Explicit XMLTV check:** load the imported sender page and select
"XMLTV-Angebot prüfen". The administrator selection GET accepts
`guidePreview=1`, `expectedRevision`, `guideVersion`, the current
`providerVersion` and 1–100 distinct comma-separated `nativeIds` together
with the existing source and generation. Only this explicit read starts
acquisition on the existing IPTV worker; ordinary list reads do not.
The existing deferred response is returned after a bounded subprocess
(`--provider --mapping-preview`, max 45 seconds, 64 KiB result), with
source/activation/administrator/backend generation and provider scope
rechecked. No provider URL, child diagnostic, publication or operation
journal entry is exposed. Busy worker or changed scope requires a fresh
explicit request. Browser evidence is for **saved** guide settings and
accepted catalog corrections, not unsaved drafts or unverified strong
catalog proposals. Source change/disposal discards browser evidence;
an already running read is bounded and is cancelled on daemon stop.
No installed browser/provider/VDR acceptance claimed.

## epgd publication (experimental, unverified on a real epgd)

`--epgd-xml`, `--epgd-fragment` and `--epgd-map` select experimental epgd file publication instead of ExtEPG (timer: `GUIDE_EXTRA_ARGS`). The channelmap owner must explicitly incorporate the fragment; the MLD hook is a proposal only. Sources sharing the same target also share an optional administrator-defined foreign XML input. File publication does not prove epgd reload or imports. Rules and limits: [EPGD-IMPORT-CONTRACT.md, section 14](EPGD-IMPORT-CONTRACT.md#14-publication-without-a-channelmap-writer-third-candidate-28122026).

In source settings, **EPG-Übergabe prüfen** previews the saved mappings and
configured target; **EPG übergeben** explicitly dispatches a version-bound
approval via the existing admin operation/SSE flow. The daemon reads the same
account's existing private `iptv-guide-<sourceId>.env` timer configuration
(not a browser-provided path). See [contract section 17](EPGD-IMPORT-CONTRACT.md#17-explicit-browser-preview-and-publication-iptv6k6h).
No automatic backend change or native-import confirmation.



The IPTV web settings show local ExtEPG/epgd discovery and the selected source's
last private publication checkpoint when the EPG section opens. Detection,
handoff and native import are separate; an observed service does not switch
the existing server job. The explicit recheck is read-only. The desired backend can be saved per source for the next approved handoff.
The scheduler retains the last explicitly approved backend while the change
is pending. For epgd the owner must still supply the target paths; switching
requires the existing explicit CLI publication approval and, when leaving epgd,
withdrawal. Server default restores the original CLI routing.


### Finite VOD direct playback (IPTV.8g)

Film and episode playback reuses the authorized IPTV MediaSession and existing
browser playback owner. Range-capable HTTP(S) MP4, WebM and Matroska files are
recognized from the bounded media prefix, not their URL or provider MIME.
The same protected `/api/v1/media/sessions/{id}/vod/video` route returns the
detected content type. Progress, resume, stop and existing authorization are
unchanged; provider URLs remain private. Container recognition does not
guarantee browser codec support or a usable seek timeline. Browser-incompatible
codecs, finite HLS, and origins without byte ranges require separate adaptation
work; no automatic fallback or new importer is introduced here. Focused
transport and mount tests pass; real provider/browser/device acceptance remains
open. See [IPTV.8g](ROADMAP.md#iptv8g--direct-webmmatroska-vod-compatibility-01012027).
