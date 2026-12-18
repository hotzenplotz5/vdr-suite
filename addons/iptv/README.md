# IPTV add-on

Optional IPTV domain implementation for VDR-Suite. See [roadmap](ROADMAP.md), [evaluation](EVALUATION.md) and [Suite improvement candidates](SUITE-IDEAS.md). The M3U parser and source catalog are currently backend-internal; `make test-addon-iptv-m3u` exercises them without network or VDR access. The bounded HTTP/authorized stream refresh path is tested against a disposable loopback HTTP fixture through the same focused target. The Core SQLite repository persists source metadata and staged catalog generations with indexed paging. The internal M3U composition now joins acquisition, protected stream locators, durable publication and backend-only resolution; focused stream and loopback HTTP tests pass. The internal source runtime persists private URL/uploaded file definitions and refreshes the durable catalog after database reopen. Indexed group counts and literal search pages are available internally. The daemon build and runtime lifetime now include the optional IPTV owner, and authorized read API v1/activation callbacks are wired in source. Actual optional payload packaging, source mutations, SSE, public HTTP acceptance and shared MediaSession remain in development.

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

Every page includes the requested source and generation plus `nextAfter` (null when fewer than the requested limit; a full terminal page can yield a final empty continuation). Pass the generation returned by the library; stale generation returns 409 and the client should reread the library. Source revision changes may leave last-good display metadata with `catalogCurrent=false`; this never authorizes old stream admission. No raw stream URLs or provider hints in public responses. Source create/edit/remove/refresh submission and actual playback routes are still pending. This is a source-level contract, not live API or OpenAPI/SDK acceptance.

### Source settings mutation

`POST /api/v1/addons/iptv/sources` uses the existing administrator Browser Session and CSRF authorization, requires a writable local backend and available IPTV runtime/payload. Exact body field order: `backendId`, `sourceId`, `expectedRevision`, `name`, `kind`, `input`. Empty sourceId and revision 0 create (201); existing opaque sourceId and positive exact revision update (200; stale revision 409). This slice accepts `kind: m3u-url` only and a private URL input; body limit 128 KiB, URL input limit 64 KiB. Response includes source metadata and current revision/generation only. A successful save does not fetch or refresh the playlist; file upload and refresh dispatch remain unimplemented publicly. `getIptvLibrary`, `getIptvSources`, `getIptvGroups`, `getIptvChannels`, `saveIptvSource` use the shared Public-v1 JS client, not a second transport. Full client and daemon integration evidence remains pending.
