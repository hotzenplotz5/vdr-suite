# Music API v1 — development contract (local read slice)

These routes use the existing authenticated backend-scoped add-on read
admission (recordings.view, as Image Gallery). They do not add a permission,
grant, activation repository or independent router. Backend IDs are exact,
single and bounded. The daemon looks up the existing enabled backend and
local MusicRuntime, reads stored add-on intent and observes the optional
runtime UI payload as with Image Gallery. An inactive package must not
query the provider. The Music package/activation mutation remains inert in
this slice; positive API fixtures do not prove active deployment.

| Method | Route | Response |
| --- | --- | --- |
| GET | /api/v1/addons/music/capabilities?backendId=ID | backendId, enabled, providerAvailable, providerFeatures |
| GET | /api/v1/addons/music/playback?backendId=ID | backendId, enabled, playback |

Both return application/json, Cache-Control: no-store. No provider features
are disclosed when disabled (capabilities returns 200 with enabled false,
providerAvailable false, and empty providerFeatures). Playback returns 404
music_disabled. Unknown/disabled backend returns 404. Missing or malformed
scope/extra query arguments return 400; authentication/authorization uses
the existing 401/403 gate. Enabled but unavailable/invalid native state is
503, never stale success. These are development routes; the audited partial
OpenAPI inventory is not promoted until activation/production acceptance.

providerFeatures lists native capability evidence, not permissions or
availability of unimplemented public routes: playbackState, nativeControl,
changeHints, library, catalog, catalogPlay, catalogEdit, artwork, scan,
filteredAlbums, albumArtworkId, albumIdentity. No independent client audio claim.

playback includes mode, sequence, queueRevision, libraryRevision, trackId,
positionAnchorMs, durationMs, selected, count, repeat, shuffle, stream,
scan, title and artist. Sequence/revisions and positive native track ID
are decimal strings (avoid JavaScript rounding); trackId null means no
catalog identity. Identity is backend-scoped. The position is a last-change
anchor and must not be presented as a fresh clock. Unknown duration retains
the native signed value. No filename or source paths. Reconnect and event
hints require a fresh authoritative read, not assumptions about a monotonic
provider sequence across restart.

Mutations, SSE, remote Agent forwarding,
package activation and real-VDR acceptance remain future slices.

## Catalog collections (development)

GET /api/v1/addons/music/{artists,albums,tracks,genres,playlists}?backendId=ID
uses the same existing read admission. Optional limit (1–12, default 12),
offset (default 0, bounded by native signed offset), artist (albums/tracks),
genre, search, favorites=1 and playlistId (tracks only). Text is percent
decoded as UTF-8. Duplicate, unknown, malformed or unsupported parameters
are rejected. Search uses the native track query, not another index.
A successful response contains backendId, limit, offset, more, truncated,
items. Pages are native current-state queries, not a transaction spanning
multiple requests; restart pagination after library change. Native busy
and unavailable map to 503, invalid to 400. Artist-filtered albums require
provider capability 512; otherwise 409. Album artwork candidates use
capability 1024 and are returned as artworkTrackId, not album IDs.
Group trackCount is native; positive trackId/playlistId/artworkTrackId
are decimal strings. Raw native source/path never appears in request or
response. Album rows include albumId (or null for older providers or
truncated identity), independent of artworkTrackId. Artist/genre group
names may repeat across sources; no source-specific expansion or identity
is claimed for those groups. Native scan/library
revision invalidation and public SSE remain separate work.

## Artwork (development)

GET /api/v1/addons/music/artwork?backendId=ID&trackId=ID uses the same
existing read admission and native artwork service. Use a trackId or the
album row's artworkTrackId, never a path or an album identity. Positive
int64 IDs are decimal strings. Returns image/png with Cache-Control:
no-store and nosniff; native success without artwork is 404, unavailable,
busy, failed or incomplete transfer is 503. Disabled add-on is 404 without
a provider request. No separate cache or renderer. Activation, remote
forwarding and real-VDR acceptance remain open.

## Exact album expansion (development)

GET /api/v1/addons/music/tracks?backendId=ID&albumId=ID&limit=12&offset=0
uses the same native query worker and exact source/album/effective artist
filter as the native library. Capability 2048 enables opt-in source aliases;
IDs are backend-scoped, stable while the native group identity is unchanged,
and independent of artwork candidate selection. Treat albumId as opaque;
it contains a native source alias and lossless album metadata, no path or
credential. Native source resolution uses existing indexed source keys, not
a full track walk or second database. Missing source/group returns an empty
page; unsupported old provider returns 409 only for album expansion. Ordinary
catalog browsing stays available. Exact album playback remains a later slice.
