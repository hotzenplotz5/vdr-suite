# Bitmap subtitles on the Recording Public-v1 playback contract (draft)

Status: implementation in progress on work/media-bitmap-subtitles. This is a
branch implementation and acceptance record, not a claim of released or
runtime-accepted bitmap playback. Text WebVTT and OFF are the existing production path.

## Scope

DVD/VobSub (dvd_subtitle), Blu-ray PGS (hdmv_pgs_subtitle) and DVB
(dvb_subtitle) embedded in admitted Recording sources. Do not promise
arbitrary MKV/DVD-image import, external IDX/SUB or SUP support until the
corresponding source resolver and playback path are verified. The canonical
subtitle-only Matroska sidecar is a separate branch implementation described
below; automatic MKV import-side creation is now implemented on this branch. No Live TV
changes in this Recording slice. No OCR or video re-encoding for subtitles.

Reuse the canonical RecordingMediaSessionController, the runtime session
workspace and the persistent browser track owner. The FFmpeg bitmap decoder
produces display events (canvas size, ordered rectangles, palette/alpha,
timestamps and forced flags). PGS can end through a later empty display set
rather than a finite duration. The shared RecordingBitmapSubtitle model
retains these events without converting them to text.

## API-v1 design

- Browser: existing POST /api/v1/browser/recording-playback-sessions/control.
- Device: existing POST /api/v1/recording-playback-sessions/{sessionId}/subtitles
  and GET /api/v1/recording-playback-sessions/{sessionId}/tracks.
- Keep existing select-subtitle-track request and canonical subtitle-N IDs.
- Preserve the existing text/vtt result and OFF JSON exactly.
- Add an explicitly typed bitmap delivery format, advertised only when a
  usable decoder and delivery path are connected. Current DVD/PGS inventory
  has selectable=false and deliveryFormat=null; do not flip those prematurely.
- Bitmap selection should return a small typed JSON manifest with session
  binding, selected track, canonical absolute timeline, and a session-owned
  window/asset read contract. Final field names and routes must be documented
  in OpenAPI when implemented. Do not embed an entire feature-length film's
  image data in the selection response: Device currently has a 1 MiB
  response limit. Use time-windowed cue metadata and independently fetched
  transparent PNG rectangles with original canvas coordinates.
- Maintain existing Browser CSRF, actor ownership, backend play grant,
  Device credential/grant/ownership and active media session lifecycle.
  Do not introduce a second authorization service, credential or player.
  Return no native source paths or private media credentials.
- Existing text-only clients must continue to work: use explicit client
  delivery negotiation or conservative per-client projection; never deliver
  bitmap JSON to a client expecting only WebVTT. Update the shared reference
  client and OpenAPI together with the production path.
- Reconcile absolute Recording position with the active transport base.
  Window reads follow user actions and local media time, not new periodic
  server status polling. Existing owner lifecycle/SSE remains authoritative.

## Implemented branch wire format

Select bitmap delivery explicitly with `deliveryFormat: "bitmap-png"`.
The selection response contains `deliveryFormat`, `windowDurationMs` (60000),
`basePath`, and the bound `mediaSession` identity. Inventory advertises
`bitmapSelectionSupported` and per-track `bitmapDeliveryFormat` independently
of the legacy text capability. The existing session-authorized media gateway
serves `GET /api/v1/media/sessions/{sessionId}/recording/subtitles/{trackId}/{artifact}`.
Artifacts are `window-<absolute milliseconds>.json` and `cue-N-M.png`.
Window events carry start/end milliseconds (null for open-ended), canvas
width/height and positioned PNG rectangles with forced flags. Empty rectangle
lists clear the preceding display. Existing text and OFF responses remain unchanged.
The browser source requests bitmap windows and overlays their rectangles on
the existing video element. OpenAPI and the reference client describe and
negotiate this contract. The focused Recording R2 contract job passed on
6222bde64ccb527250632aecf6dd139b1ffc8afa (run 48248808797), including the
native three-codec worker, simulated browser, reference client and OpenAPI
checks. Physical browser/TV and real-recording acceptance remain open.

## Resource ownership and browser prefetch

The bitmap worker cache has a 256 MiB budget for PNG files and indexes
across tracks within one existing playback workspace. The index and each
PNG also fit the existing 16 MiB media-artifact size ceiling. A session
serializes bitmap extraction so concurrent track requests cannot overspend
the budget; a failed extraction is not published. Interrupted worker scratch
is removed after process completion, and the existing MediaSession workspace
lifecycle owns final deletion. These are implementation defaults, not measured
limits from long real recordings. The current worker still scans the selected
recording stream once on first use; the existing extraction timeout applies.

The browser retains current and next time windows. It prefetches the next
window and at most twelve near-future image nodes within ten seconds of media
time; seeking discards irrelevant windows, and track/session disposal releases
the cache. No new status polling or player is introduced. An explicit
Automatisch (erzwungen) choice selects a dedicated forced track matching the
known current audio language, preferring its default flag. Off and manual
selection remain distinct choices. Mixed tracks with only some forced
rectangles do not imply automatic full-track selection.

Budget, prefetch, automatic-selection and indexed two-segment DVB
regressions passed in Recording R2 run 48249644440 at
be41a9e418c0b66d5abb0c67b4bec7977880e657. Binary-search cue lookup and
bounded recent exact-pixel PNG reuse were added subsequently; the focused
native and browser/reference contract job passed in run 48251338891 at
1b5ad225eb530135b0d18cb8f01ef7d5f78ee870. This verifies repeated DVB
images share one asset across segments; it is not a measured full-length
recording speedup.

## Subtitle-only Matroska sidecar

The existing Media Tools importer explicitly maps video/audio and uses
`-sn`; a previously imported MKV therefore cannot be assumed to have kept
its embedded PGS/DVD tracks. Preserve these in a subtitle-only Matroska
container named `subtitles.bitmap.mks` inside the trusted VDR recording
directory, without converting to DVB or OCR. Keep recording-relative
timestamps, original codec, language, title and disposition; do not subtract
the first subtitle packet's PTS when decoding a subtitle-only container.

The branch now contains canonical sidecar discovery, subtitle-only FFprobe
inventory, per-track external stream ordinal, native Matroska decoding and
session worker invocation through the existing owned API. The worker opens
only the resolved canonical regular sidecar with O_NOFOLLOW. Its public
track ID remains independent of the sidecar's internal ordinal. Synthetic
tests cover a first cue at 5000 ms, discovery and external ordinal mapping.
The native decoder/worker and recording contract job passed in run
48252494926 at 926b632edad5f566082baaca1ba3d15352d7b770, including the
5 s PTS and external ordinal regressions; the daemon build passed too.

Media Tools now stages embedded MKV PGS/DVD tracks in the canonical
sidecar using FFmpeg stream copy. It retains the existing TS video/audio
mapping, uses the remaining existing import output budget, validates
nonempty output, codec/count/language/disposition and packet presence,
and promotes the complete recording only after the existing index check.
Text SRT sidecar behavior is unchanged. The importer does not yet extract
embedded text tracks or bitmap tracks from other input container types.
A local real FFmpeg/FFprobe experiment with both PGS and DVD in an audio/video
MKV verified identical packet SHA-256 hashes, PTS and duration after copying.
The exact importer regression (including failure cleanup) and focused real
media fixture are committed but their latest CI results are pending.

The existing non-destructive HEVC review/publish path now includes the
canonical bitmap sidecar in its inspected source identity and copies it
without altering the original. It uses the inspected bitmap file size as the
copy bound rather than the smaller SRT limit. Its new regression checks
preservation, stale candidate refresh and rejection of missing/changed
sidecars; CI evidence remains pending.

**Still open:** full-length real MKV and VDR playback acceptance, package
installation and native TV clients. This does not restore subtitles from
already imported recordings that discarded them. No original media is
modified by this work.
The embedded recording path still scans the selected recording stream
on first use; real long-recording extraction latency remains unmeasured.

## Implementation and evidence

1. Source inventory: DVD and PGS format recognition and regressions committed.
2. Shared indexed-palette RGBA conversion, display set, clear/expiry and
   absolute window carry-in model: source and focused C++ regression
   verified locally against the exact committed blobs.
3. Native FFmpeg/libavcodec selected-subtitle demux/decode and per-rectangle
   PNG encoding: source committed. The real-codec regression builds from
   synthetic SUP plus generated DVD/DVB fixtures in existing Recording R2 CI.
   The fixture generation was exercised with FFmpeg locally; native decoder
   compilation/runtime evidence is not yet available in the local environment
   (Libav development headers absent). Verify segment boundaries,
   demuxer start-time normalization and forced/clear semantics.
   Native three-codec regression passed in Recording R2 run 48240148957
   on the earlier decoder-only commit. Worker invocation, session cache,
   cancellation, media-gateway delivery and full Debian package staging
   are now connected in source; final integration tests remain outstanding.
4. Production API selection, manifest/window/asset delivery and reference
   client compatibility; session teardown/expiry and cross-owner tests.
5. Existing browser track owner: positioned transparent overlay, native
   fullscreen/resize/letterboxing, pause, seek/replacement, OFF, rapid track
   change, and removal on session teardown. No additional video element or
   video restart for subtitle-only selection.
6. Browser runtime acceptance; Device API parity and separate real TV
   acceptance; packaging and documentation. No installation or merge is
   implied by this draft.

## Acceptance matrix

| Input/action | Expected result |
| --- | --- |
| DVD, PGS, DVB with multiple rectangles and alpha | Original graphic placement and transparency, no additional video encoding |
| PGS explicit clear or a newer expired display set | No stale subtitle, including after seek backwards/forwards |
| SRT/WebVTT/ASS/MovText and OFF | Existing behavior and MIME unchanged |
| Source without bitmap or missing decoder | Truthful per-track availability, independent playback remains available |
| Track switch / progressive to HLS / seek / teardown | Correct session and canonical position, no stale overlay or asset |
| Device vs Browser | Shared decoder and cue semantics; old text-only clients retain prior behavior |
| Different actor/backend or ended session | Existing ownership/authorization behavior, no bitmap asset leak |

Kodi documents VobSub and PGS support and preserves image subtitle styling
rather than applying text styling to it:
https://kodi.wiki/view/Subtitles and
https://kodi.wiki/view/Settings/Player/Subtitles. This is a usability reference,
not a new Kodi runtime test. FFmpeg AVSubtitle and PGS decoder documentation:
https://ffmpeg.org/doxygen/8.0/structAVSubtitle.html and
https://www.ffmpeg.org/doxygen/trunk/pgssubdec_8c_source.html.
