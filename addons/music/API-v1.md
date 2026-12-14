# Music API v1 — development contract (local read slice)

These routes use the existing authenticated backend-scoped add-on read
admission (recordings.view, as Image Gallery). They do not add a permission,
grant, activation repository or independent router. Backend IDs are exact,
single and bounded. The daemon looks up the existing enabled backend and
local MusicRuntime, reads stored add-on intent and observes the optional
runtime UI payload as with Image Gallery. An inactive package must not
query the provider. Audited Music activation now stores desired state only;
the metadata-only package remains inactive until the runtime payload exists.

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
filteredAlbums, albumArtworkId, albumIdentity, albumPlay, queue, lyrics. No independent client audio claim.

playback includes mode, sequence, queueRevision, libraryRevision, trackId,
positionAnchorMs, durationMs, selected, count, repeat, shuffle, stream,
scan, title and artist. Sequence/revisions and positive native track ID
are decimal strings (avoid JavaScript rounding); trackId null means no
catalog identity. Identity is backend-scoped. The position is a last-change
anchor and must not be presented as a fresh clock. Unknown duration retains
the native signed value. No filename or source paths. Reconnect and event
hints require a fresh authoritative read, not assumptions about a monotonic
provider sequence across restart.

Remote Agent forwarding, runtime UI packaging and real-VDR acceptance remain future slices.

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
revision invalidation is delivered via the existing SSE domain.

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
catalog browsing stays available. Exact album playback uses the same opaque ID.

## Native player, library edits and scans (development)

POST under /api/v1/addons/music/{control,play,edit,scan}?backendId=ID uses
existing backend-scoped remote.control (the same native VDR remote access),
Browser CSRF and accountability. No new permission, session/lease, worker,
player, database or replay. The authenticated exact query scope is authoritative;
JSON fields are typed, unique and unordered. Native admission is authoritative,
without an extra provider snapshot preflight. Responses do not claim decoded audio.

| Endpoint | JSON example | Success |
| --- | --- | --- |
| control | {"action":"pause"} | 202 accepted |
| control | {"action":"seekRelative","seconds":-10} | 202 accepted |
| control | {"action":"setShuffle","enabled":true} | 202 accepted |
| play | {"kind":"track","trackId":"17","enqueue":false} | 202 queued, count |
| play | {"kind":"album","albumId":"opaque ID","enqueue":false} | 202 queued, count |
| play | {"kind":"playlist","playlistId":"2","enqueue":true} | 202 queued, count |
| edit | {"action":"setFavorite","trackId":"17","favorite":true} | 200 completed |
| edit | {"action":"createPlaylist","name":"Mix"} | 200 completed |
| edit | {"action":"appendTrack","name":"Mix","trackId":"17"} | 200 completed |
| edit | {"action":"renamePlaylist","playlistId":"2","name":"New"} | 200 completed |
| edit | {"action":"deletePlaylist","playlistId":"2"} | 200 completed |
| edit | {"action":"removeTrack","playlistId":"2","trackId":"17"} | 200 completed |
| edit | {"action":"moveUp","playlistId":"2","trackId":"17"} | 200 completed |
| edit | {"action":"moveDown","playlistId":"2","trackId":"17"} | 200 completed |
| scan | {"action":"incremental"} | 202 accepted |

Control also supports play, stop, next, previous and setRepeat (enabled bool).
Scan also supports full and cancel. Album play uses provider capability 4096
and native play kind 4, not a separate source lookup or cover track.
Native queue admission is not playback confirmation; scan admission is not
scan completion. Edit completion reflects the native result. On uncertain
transport outcome, return 503 music_outcome_unknown; never automatically
replay mutations. Read the authoritative state on the existing SSE notification.
Invalid input is 400, inactive control 409, disabled add-on 404, native busy
or failed/unavailable 503. Effective runtime activation and real-VDR acceptance remain open.


## SSE and administrator intent (development)

The existing Browser /api/vdr/live stream and Device /api/v1/events?backendId=ID&domain=music
carry changedDomains containing music. Device admission uses recordings.view,
as the Music reads do. The native MP3 subscription wakes the serial daemon
owner, which coalesces hints and publishes through the existing change feed.
No new provider polling, event service or timer. On hello/resync/reconnect or
a music hint, read the authoritative state and refresh affected catalog pages.
Only enabled local runtime payloads subscribe; no native requests for the
metadata-only package.

GET /api/v1/addons/music/activation?backendId=ID and POST
/api/v1/addons/music/activation reuse audited administrator/Browser CSRF and
optimistic revision admission. The POST schema is backendId, desiredEnabled,
expectedRevision. Desired state and installationState are separate.
No provider trust is fabricated and no executable module is installed by
activation. The existing music.js payload remains the optional runtime
installation prerequisite; MUSIC.3 supplies the actual UI. No claim of
effective activation or independent client audio from these API fixtures.

## Native queue pages (development)

GET /api/v1/addons/music/queue?backendId=ID&limit=12&offset=0
uses the same read authorization and local catalog transport, kind 6,
calling native MP3-QueuePage-v1 on the main thread. Capability 8192.
Returns queueRevision (decimal string), selected (one-based or zero),
count (total), offset, limit, more and items with position, trackId
(decimal string or null), title, artist, album. Duplicate catalog IDs are
separate queue positions. Order is insertion order, not shuffle order;
classic rows have no path/URL metadata. Re-read after music invalidations;
restart pagination if queueRevision changes. No queue reorder/remove claim.

## Current-track lyrics (development)

GET /api/v1/addons/music/lyrics?backendId=ID&trackId=ID&limit=12&offset=0
uses the same read authorization and local catalog transport, kind 7,
calling native MP3-LyricsPage-v1 (capability 16384). This is an on-demand
read of the active catalog track only; it uses the native lyrics worker,
local/online preferences and cancellation on track change. Returns state
(notCurrent, pending, ready), kind (missing, plain, timed, invalid,
instrumental), origin, trackId, revision, count, more and lines with
text and timeMs (null for plain). Complete lines up to 8192 UTF-8 bytes
are carried, not truncated to catalog title size. Read again on the shared
music SSE hint, not a periodic timer. On track or revision change restart
pagination; no paths or online credentials leave the provider.

## Independent local audio (MUSIC.4 B, development)

`POST /api/v1/addons/music/session?backendId=ID` uses existing backend-scoped Music mutation authorization and CSRF. Create: `{"action":"create","trackId":"17"}`. Stop: `{"action":"stop","sessionId":"ms_…"}`. Creation returns 201 with `mediaSession.id`, `backendId`, `trackId`, `state`, `presentationProfileId`, `streamUrl`, `contentType`, `expiresAt`; credentials are issued only through the existing HttpOnly Browser MediaSession cookie. The returned browser media URL uses the existing `/api/v1/media/sessions/ID/music/audio` namespace. GET without Range returns 200, valid single Range returns 206 and unsatisfiable range 416. Native root and path never enter public DTOs. Stop is actor/backend scoped and does not change the native queue. `providerFeatures.independentAudio` indicates exact native source lookup; individual files may be unavailable. Browser player integration is implemented; codec decode/transcoding and real runtime acceptance remain open. No remote Agent byte delivery is claimed.

The shared JS client exposes `createMusicSession(options,trackId)`, `stopMusicSession(options,sessionId)` and `musicAudioUrl(mediaSession)`. The Music browser owns a separate HTMLAudioElement and local queue. No filesystem path, provider URL or credentials are passed in JavaScript. Independent audio does not alter native play/control calls.

Music session creation also returns `byteLength` as a decimal string and `replayGain` with nullable integer `trackGainMilliDb`, `trackPeakMillionths`, `albumGainMilliDb`, `albumPeakMillionths`. `providerFeatures.replayGain` indicates the opt-in native audio query. Older native providers still resolve and stream exact sources with null gains. No extra scan or public path.


## MUSIC.H catalog discovery (development)

When `providerFeatures.groupGenre` is true, `artists` and `albums` accept the existing exact `genre` filter. Album grouping preserves complete release counts and exact album identity, including compilation and source distinctions; optional `artist` selects matching tracks within the requested genre. Exact album expansion remains a full release. When `providerFeatures.randomAlbums` is true, `albums?backendId=ID&sample=1&limit=9` returns one random sample of distinct native album groups, offset zero only, `more=false`. The existing catalog limit and authorization are unchanged. Older providers report the unsupported optional query as 409 without disabling ordinary browsing. No source path or new public identifier is exposed. Native sample selection runs on the existing cancellable MP3 catalog worker; no full-library transfer.

Development H5 internal metadata projection uses optional native TRACK_HISTORY (private transport kind 10) to resolve existing track and album identities without source/file paths. This is not a public catalog endpoint or another content authority.


### Local listening history (MUSIC.H5, development)

`GET /api/v1/addons/music/history?backendId=ID&limit=12` uses the existing Music read admission and trusted actor. Up to 12 recent distinct confirmed local track IDs are resolved through the native catalog. `items` contain `trackId`, `title`, `artist`, `album`, `albumArtist` and optional exact `albumId`; `playbackMode` is `local`. Older exact-track providers can return track metadata without album identity. Missing native tracks are omitted; provider failure is explicit. No paths, caller-selectable actor, cached catalog or guessed native VDR history.

`POST /api/v1/addons/music/session?backendId=ID` with `{"action":"heard","sessionId":"ms_…"}` observes actual canonical local playback; it is not a play command. The existing remote.control/CSRF admission and exact session actor/backend/resource identity remain authoritative. Ready or normally retired buffered sessions can be reported; session issuance and prefetch are not observations. Observations are idempotent and the shared media persistence retains at most 100 distinct local tracks per actor/backend. A successful response is `200 {"status":"recorded","playbackMode":"local"}`. Shared native VDR playback is deliberately not attributed to an actor merely from a global playback snapshot. Frontend evidence integration is implemented; physical runtime acceptance remains open.

Frontend H5 observes a successfully playing direct element or the actual running buffered interval/natural end; scheduled successor and session creation do not report listening. Home refreshes after a successful local observation and on entry/reconnect, without polling or transmitting another actor's data. Local history is explicitly labeled, not merged with native VDR playback.

Local Home re-entry uses the existing browser player and this unchanged history contract. The frontend serializes Music catalog/history requests per backend with other Music views and queue expansion, avoiding self-contention at the native single-request worker. There is no client-side history authority or additional endpoint.

Native OSD history selection may pass `nativeMatchTrackId=ID` on the existing authenticated history GET. Only the matching item in the actor/backend history receives an optional `nativeMatchProof` from one exact private `TrackSource` lookup. The deterministic native source/metadata identity uses the same shared `MusicNativeMatch.h` on Core and native OSD. No raw source paths, actor parameter, new grant, playback command or additional lookup for ordinary browser history. The proof is a local catalog match hint, not a content hash or authorization. Missing proof does not suppress the readable history item.
