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
filteredAlbums, albumArtworkId. No independent client audio claim.

playback includes mode, sequence, queueRevision, libraryRevision, trackId,
positionAnchorMs, durationMs, selected, count, repeat, shuffle, stream,
scan, title and artist. Sequence/revisions and positive native track ID
are decimal strings (avoid JavaScript rounding); trackId null means no
catalog identity. Identity is backend-scoped. The position is a last-change
anchor and must not be presented as a fresh clock. Unknown duration retains
the native signed value. No filename or source paths. Reconnect and event
hints require a fresh authoritative read, not assumptions about a monotonic
provider sequence across restart.

Catalog identity, artwork endpoints, mutations, SSE, remote Agent forwarding,
package activation and real-VDR acceptance remain future slices.
