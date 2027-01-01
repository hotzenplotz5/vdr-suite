# Playback Quality & Streaming Performance — VAAPI

Kickoff: 2026-12-15, maintainer-approved common workstream `work/playback-quality`.
This is the single coordination roadmap for Core/Web, native Image Next/MP3/SuiteOSD,
vaapivideo, Samsung and VIDAA. Separate Git repositories cannot share a ref;
when a concrete change requires another repository, use the same branch name
and record its source dependency here. No speculative branches, no changes
to existing upstream PR branches, no merge to main, no new permissions, services,
database, parallel player or runtime gates. Existing owner roadmaps retain
their existing scope and acceptance evidence. Phase 70 and PERF, PERM, Music,
Weather, IPTV and HbbTV workstreams are not reopened or replaced.

## VAAPI.0 — verified initial inventory (in progress)

Immutable baselines inspected on 15 December:

| Repository | Reference |
| --- | --- |
| [Core/Web](https://github.com/hotzenplotz5/vdr-suite/tree/2a2cbc62dd01f60aed9cb5135e142a0ecd4110ea) | main at kickoff |
| [Image Next](https://github.com/hotzenplotz5/vdr-plugin-image-nex/tree/920af810e93025d51812b5968f0a336087abba19) | master |
| [MP3](https://github.com/hotzenplotz5/vdr-plugin-mp3/tree/4059a2666ed3fb987862bd28a109b779ab4c2185) | master |
| [SuiteOSD](https://github.com/hotzenplotz5/vdr-plugin-suiteosd/tree/a3f305ce2b325b56ff20a9d94db1dc5b9f7208f1) | main |
| [Samsung](https://github.com/hotzenplotz5/vdr-suite-samsung/tree/f1ef6e5ed99316473bbfd84643ed8389fa3ca8f4) | main |
| [VIDAA](https://github.com/hotzenplotz5/vdr-suite-vidaa/tree/e45e6595b4244e0b6352e711857ba635e6dad240) | main |
| [vaapivideo fork](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/tree/504957a2d6007788743b40e7687e93aa9b32f2cd) | existing work/zapcache-support, installed package 1.11.0+git20261213-504957a-0yavdr0~resolute+zapcache1 |
| [vaapivideo upstream](https://github.com/dnehring7/vdr-plugin-vaapivideo/commit/5201520841b16481ac3c17c911e63ea3e24e1089) | latest observed 14 December: debanding and SDR 10-bit output, not included in installed fork |

The operator reported package installation PASS, VDR and daemon active and
unchanged VDR groups. [Build run 49153051655](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/actions/runs/49153051655)
passed 3/3 including both ABI builds and contract test. Real post-update
playback/preview/recording regression is not confirmed by installation alone.
Upstream PRs #3/#4 remain independent; do not overwrite or rebase them.

### Evidence and integration decisions to evaluate

| Area | Existing implementation / gap | Candidate and acceptance |
| --- | --- | --- |
| Web image quality | [Gallery README](../../addons/image-gallery/README.md) already documents HEIC/HEIF tiled decode via libheif/libjpeg, orientation, original API and 896px JPEG fullscreen preview. [ArtworkPreviewCache](../../core/media/src/ArtworkPreviewCache.cpp) uses gallery-896-jpeg-v1 cache key and bounds. | Separate actual display-resolution request from thumbnail within the existing gallery/cache owner. Keep small rails unchanged; validate 1080p/UHD detail, rotation, tiled HEIF, memory, cancellation and old browser fallback. Do not equate JPEG conversion with HDR. |
| Native image | [Image Next README](https://github.com/hotzenplotz5/vdr-plugin-image-nex/blob/920af810e93025d51812b5968f0a336087abba19/README): FFmpeg/swscale, worker, 32-bit OSD and MPEG-2 fallback, mirrored EXIF already supported. [SuiteOSD ABI](https://github.com/hotzenplotz5/vdr-plugin-suiteosd/blob/a3f305ce2b325b56ff20a9d94db1dc5b9f7208f1/docs/image-next-integration.md) delegates browse/thumbnail/play. | Evaluate current decoder/file patterns, libheif reuse, color management, AVIF/JXL, high-bit-depth and zoom. Optional native still-output interface only if existing VDR interfaces cannot deliver the desired quality; retain gallery and one cControl owner, normal OSD fallback. |
| Live quality | [Command builder](../../core/media/include/FfmpegLiveStreamCommandBuilder.h) uses VAAPI rate=frame with auto=1 and H264/NV12 for supported deinterlace transcode; existing policy/calibration [MediaTranscodePolicy](../../core/media/src/MediaTranscodePolicy.cpp). | Evaluate rate=field (50p from 25i), compare motion/cadence, GPU load, bitrate, latency, A/V sync and concurrent streams. Preserve direct/copy path and progressive content. Calibrate matching production workload, not just encoder throughput. |
| Start & timeline | Existing single live input consumer, probe budget, keyframe preservation, 250 ms fMP4 fragmentation. [Prior playback experiments](../development/playback-consolidation-and-deferred-experiments-2026-10-14.md) document deferred HEVC/copy and fast start issues. | Review PTS wrap, discontinuities, random access, audio/video origin, seek and stale generation handling against FFmpeg's existing behavior before adding logic. Measure first packet, first usable keyframe, mux/HTTP, actual client first picture/audio; do not equate DRM commit or HTTP ready with visible playback. |
| Profile/fallback | Existing MediaTranscodePolicy and supported profile selection; completeness of source chroma/bit-depth detection not yet established. | Evaluate MPEG-2 4:2:2 software decode with compatible output; profile-aware FFmpeg decode/encode selection and bounded fallback without changing grants or session authority. Test unusual sources; no speculative blanket transcoding. |
| ZapCache for network | Current native splice hooks primary live transfer via cDevice::PlayTs; Streamdev is a separate private provider, no automatic network benefit proven. | Inspect ZapCache API/tuner/cache ownership and Streamdev receiver lifecycle before choosing integration. Preserve PAT/PMT, continuity counters, PCR/PTS, receiver release, independent clients and recording priority; measure hit/miss and added live offset separately. No global retune assumption. |
| Samsung | [Compatibility notes](https://github.com/hotzenplotz5/vdr-suite-samsung/blob/f1ef6e5ed99316473bbfd84643ed8389fa3ca8f4/docs/samsung-playback-compatibility.md) distinguish browser probes and AVPlay network stack; existing explicit HTML5 recording test is not a native playback solution. | Native AVPlay, actual device media transport and capabilities first. Preserve existing auth/session semantics; no new HTML5 live fallback. Compare start, seek, track change and STOP/release with Web baseline. |
| VIDAA | [Playback controller](https://github.com/hotzenplotz5/vdr-suite-vidaa/blob/e45e6595b4244e0b6352e711857ba635e6dad240/app/src/playback-controller.js) already owns adapter lifecycle. Earlier HEVC hardware acceptance remains incomplete. | Verify actual device transport/codec support, Main10/HDR and timeline behavior; only extend existing adapter. [Device contract](../../api/device-live-tv-playback.md) retains Gateway/MediaSession ownership. |
| MP3 | [Music README](../../addons/music/README.md) already owns native catalog and independent Web player, ReplayGain/Gapless; [native player](https://github.com/hotzenplotz5/vdr-plugin-mp3/blob/4059a2666ed3fb987862bd28a109b779ab4c2185/player-mp3.c) has legacy PCM/LPCM output and 96/48/44.1/32 kHz selection. | Verify current decoder/PCM precision and supported codecs, add FFmpeg only for demonstrated gaps, improve resampling as needed. Preserve native queue, lyrics, artwork, library, ReplayGain, sample-exact Gapless and browser independence. Actual HDMI resolution and audible continuity are separate measurements. |
| Latest upstream | [a448fc9](https://github.com/dnehring7/vdr-plugin-vaapivideo/commit/a448fc9df4eada7f8dcb0d2b6a69cd04db430ab6): tiled HEIF/AVIF, raw H265 timestamp handling, MPEG-2 4:2:2 software fallback. [5201520](https://github.com/dnehring7/vdr-plugin-vaapivideo/commit/5201520841b16481ac3c17c911e63ea3e24e1089): software gradfun debanding, SDR P010/10 bpc where sink/link allow, OSD bandwidth handling. | Evaluate debanding cost and color precision as server transcode options only when actual output profile warrants it. Local DRM/EDID/link logic belongs to vaapivideo, never network clients. 10-bit output alone cannot restore source precision or eliminate banding. No new package update in this planning slice. |

### Ownership and evidence

Reuse [frontend playback integration contract](../development/frontend-playback-integration-contract.md),
existing API v1, MediaSession, Gateway, provider, worker, cache and SSE lifecycles.
No client exposure of native provider credentials/paths. Native image/MP3
services are not remote players. The local vaapivideo player and Image Next/MP3
must not compete for cControl. vaapivideo AGPL-3.0-or-later and Image Next
GPL-2.0-or-later require explicit license compatibility analysis before source
reuse; prefer existing FFmpeg/libheif APIs and independently implemented concepts.
Competitor (Kodi/Plex) parity and source/hardware comparison are still unverified;
compare relevant user-facing playback and quality behavior before implementing
a client-facing change. Do not claim a quality or speed improvement from source
inspection alone.

### VAAPI.0 — verified first implementation paths

**Web photo rendering:** `web/frontend/modules/image-gallery.js` lines 307–311
selects the same `previewUrl` for HEIC/HEIF in fullscreen that the gallery
uses for thumbnails. `clients/reference-js/public-v1-client.js` constructs
the existing preview/photo URLs; `addons/image-gallery/src/ImageGalleryApi.cpp`
lines 170–180 reads the original once per request and invokes the existing
preview callback for the preview route. The original response stays unchanged.
`core/media/src/ArtworkPreviewCache.cpp` uses the 896px profile in cache key,
cache validation, FFmpeg scale and result validation; `HeifPreviewMain.cpp`
has a fixed 896px side and RGB/JPEG output. Enlarging only the frontend or
only the helper is therefore insufficient. Evaluate one additional bounded
display-quality variant of the existing preview path, with distinct cache
identity and demand on fullscreen only; avoid changing the small thumbnail
contract or blocking Home/other artwork. Existing API/route grants stay
unchanged. Exact query/profile contract and size/byte budgets still to be
designed within existing owners; no new endpoint proposed as a prerequisite.
Existing Makefile targets in `mk/addons.mk`:
`test-addon-image-heif`, `test-addon-image-api`, `test-addon-image-gallery-frontend`,
`test-addon-image-local-browse`. Real generated HEIF fixtures already exercise
single image, grid, rotation, invalid input and staged decoder identity.
Extend with a >896px source and distinct thumbnail/fullscreen results;
actual frontend fullscreen and return to gallery must be exercised, not just
a helper test. No test executed for this docs-only inventory.

**Network ZapCache:** upstream [ZapCache d0cc5c4](https://github.com/rellla/vdr-plugin-zapcache/tree/d0cc5c49cb0e8da105b639601e062788ca3f54c7)
`zapcache_service.h` exposes global SpliceArmed/Splice for the live transfer,
a global selected-channel hint and global output availability. In
[`zapcache.cpp`](https://github.com/rellla/vdr-plugin-zapcache/blob/d0cc5c49cb0e8da105b639601e062788ca3f54c7/zapcache.cpp#L1158)
Splice compares the cached receiver's device with
`cTransferControl::ReceiverDevice()`; its state and completion belong to the
local channel switch. It is not a per-network-session cache API. In
[Streamdev f1e0353](https://github.com/vdr-projects/vdr-plugin-streamdev/tree/f1e0353267fa519a13a148b895b8612194b0b020),
`server/livestreamer.c` forwards `cStreamdevLiveReceiver::Receive` to its
streamer, uses its own receive buffer/PID handling/receiver lifecycle, and
`server/streamer.c` drains received blocks to its remuxer. Thus calling
the current global splice or selected-channel callback directly for every
network client would not provide safe independent cache hits and may interfere
with native TV. A candidate network-aware cache/receiver contract requires
an explicit design and upstream coordination; first check existing provider
startup, available tuners and actual Streamdev build used on yaVDR. A separate
fork or second TS-cache implementation is not assumed. Preserve direct playback
and tuner/recording priority. No new service is authorized by this inventory.

**Additional existing source branches (not merged or replaced):** Image Next
`fix/skindesigner-grid-20261125` at
[ab2af71](https://github.com/hotzenplotz5/vdr-plugin-image-nex/tree/ab2af716995fdbd862769403c7b239aecef136e4)
has the same README blob as the default-branch snapshot; code differences and
installed source still require inspection. Samsung `work/s6-tv-api-v1` at
[b74b753](https://github.com/hotzenplotz5/vdr-suite-samsung/tree/b74b75362677423685e9bc7489cce84212275707)
documents audible HLS-TS/AAC recording on Tizen 5.5, not a general native AVPlay
or Live-TV PASS. Other existing Samsung fixes must be compared before choosing
an integration baseline. VIDAA `work/vidaa-hardware-acceptance-v6-after-logos-20261017` at
[99ee4f8](https://github.com/hotzenplotz5/vdr-suite-vidaa/tree/99ee4f8ad716f2e71d80fed0552fea45962e887c)
documents the real Hisense 43A6K/VIDAA 9 shell and remote acceptance, but not
accepted general video/audio decoding. Do not equate any source branch with the
currently installed TV app without version evidence.

**Native image and audio source checks:** at the pinned Image Next fix branch,
`player-image.c::DecodeNative` opens/decodes the source through libavcodec,
handles original-dimension crop/zoom and publishes worker results; the
legacy `liboutput/encode.c` encodes MPEG-2 YUV420P after RGB conversion.
Do not replace either established display fallback or native player lifecycle.
On the pinned MP3 master, `decoder.c::FindDecoder` uses cached decoder IDs
and existing MP3/stream, sndfile and Vorbis/stream implementations, with
validity probing. A new FFmpeg decoder must preserve decoder identity/cache
semantics and current gapless prefetch, not simply reorder old probes.
`player-mp3.c::cOutputDvb::SampleRate` already selects 96/48/44.1/32 kHz
where supported; do not describe 96 kHz as universally absent. Actual
end-to-end precision remains unverified.

**Existing media metadata:** `core/media/include/MediaCapabilities.h`
already has source HDR/interlace flags, color primaries/transfer/space,
pixel format, codec profile, bit depth and codec level. `DeviceMediaCapabilityProfile.h`
already has a device-specific selector and documents why combining unrelated
capability paths is incorrect. Reuse these contracts and inspect the existing
probe/negotiation coverage before adding fields or new detection logic.
Source HDR evidence is explicitly not client HDR capability evidence.

### 2026-12-15 — further source audit and first bounded native slice

- `FfprobeRecordingSource.cpp` already probes profile, level, raw sample
  depth, pixel format, field order and color transfer/space/primaries;
  it distinguishes PQ/HLG and does not infer unknown HDR. Live probe reuses
  the recording parser. `DeviceMediaCapabilityProfile.cpp` already checks
  HEVC profile/depth and observed HDR output/transfer. Do not duplicate these
  fields or treat the source as device capability. Focus further analysis
  on the actual decoder/encoder combination, e.g. MPEG-2 4:2:2, and the
  supported presentation combinations. The HLS builder currently rejects
  VAAPI deinterlacing; the live progressive builder has its own existing
  hardware deinterlace path. A change to one is not evidence for the other.
- Image Next master `920af81` contains the older fix branch `ab2af71`
  (three additional commits). Use master as the native baseline; no
  stacking or modification of upstream PR branches.
- Native source audit: `player-image.c::DecodeNative` decodes the first
  video frame through FFmpeg, converts to RGB24, applies rotation, mirror,
  crop and scaling, then publishes to existing OSD/MPEG-2 output.
  `menu-image.c` separately decodes thumbnails into BGRA with existing
  bounded async cache and JPEG EXIF fast path. Selecting a HEIF file based
  on the first video stream is not proof of correct primary-item/tiled
  decode. Native HEIF requires actual primary image support in *both*
  decode paths, respecting orientation once and preserving existing workers,
  crop, zoom, source filtering and OSD ownership. Evaluate libheif primary
  image decode using the proven Core helper's approach without coupling
  Image Next to Core installation or adding a second player. Preserve
  high depth until the final SDR/HDR conversion; the current RGB24 buffer
  cannot represent HDR. No AGPL source copied. Need real tiled, rotated,
  10-bit and invalid file fixtures; memory/latency tests and package
  dependencies on both target distributions.
- Confirmed smaller gap: FFmpeg supports still WebP but native default
  scanner and SuiteOSD Browse/Thumbnail/Play extension admission excluded
  it. Kodi already lists WebP as supported ([official picture wiki](https://kodi.wiki/view/Pictures)),
  and Core Web Gallery already lists WebP. This is format parity, not a new
  decoder. The first independent VAAPI.2 source slice is
  [Image Next a6f1804](https://github.com/hotzenplotz5/vdr-plugin-image-nex/commit/a6f1804ea956350cd6940d45addbac4a48942178)
  on the identical branch name `work/playback-quality` from master.
  Existing explicit source filename filters remain unchanged; supplied
  default and example patterns include WebP. All three native service
  actions use the existing extension predicate. Existing thumbnail and
  playback decode paths remain unchanged. No promise of animated WebP,
  HDR, AVIF/JXL or HEIF acceptance. Test: source contract for scanner and
  service agreement plus existing native/Skindesigner/ABI builds.
  [CI run 49537945228](https://github.com/hotzenplotz5/vdr-plugin-image-nex/actions/runs/49537945228)
  is assigned; build/runtime outcomes are separate. No installation or
  version/release change. Native TV test must include a configured WebP
  source, thumbnail, selected full-picture output, slideshow and Back.

### VAAPI.2 — native WebP and HEIF SDR candidate (2026-12-15)

- WebP admission [a6f1804](https://github.com/hotzenplotz5/vdr-plugin-image-nex/commit/a6f1804ea956350cd6940d45addbac4a48942178):
  [CI 49537945228](https://github.com/hotzenplotz5/vdr-plugin-image-nex/actions/runs/49537945228)
  **4/4 jobs PASS**, including the exact Resolute VDR 2.8.4 ABI package.
  Physical TV acceptance remains NOT_VERIFIED.
- Native HEIF SDR: [ed058d0](https://github.com/hotzenplotz5/vdr-plugin-image-nex/commit/ed058d05aa112a42148d4f4974af54209ed91231)
  independently implements the primary-image adapter using libheif's public
  APIs. Both the existing thumbnail worker and full-picture worker consume
  its RGB24 AVFrame; no second player, OSD, cache, database or API. libheif
  applies grid and container transforms; do not apply EXIF again to HEIF
  slideshow data. Default and package/example filename filters admit HEIC/HEIF,
  explicit operator source filters are retained. The new decoder uses per-decode
  contexts, one shared library lifetime and a 64 MP/16384-side image budget,
  not a new limit on existing FFmpeg formats. Source read-only behavior and
  existing authorization/source boundaries stay unchanged.
- Follow-up [5e90f42](https://github.com/hotzenplotz5/vdr-plugin-image-nex/commit/5e90f42d470d8463c9a8d51c20884e586c617fc4)
  is the current native candidate. Debian adds libheif-dev >=1.15 and recommends
  the separate libde265 decoder plugin. Non-Debian source builds without the
  optional libheif library retain existing formats and do not advertise HEIF
  through default scanning or SuiteOSD services. No mandatory MLD dependency
  or package recipe change without verifying the actual target. MLD runtime
  and packaging remain NOT_VERIFIED.
- Test `python3 tests/heif-fixtures.py` compiles the production adapter and
  uses generated HEVC primary-item images (single, two-colour grid, irot,
  mixed-case extensions and corrupt file); checks dimensions and distinct
  pixel samples, not merely a successful decode. The current candidate also
  compiles and exercises the no-libheif adapter. On intermediate
  [CI 49545215979](https://github.com/hotzenplotz5/vdr-plugin-image-nex/actions/runs/49545215979)
  HEIF fixture step and both VDR 2.8.4/Skindesigner compile jobs passed;
  full final-head build evidence belongs to
  [CI 49545445816](https://github.com/hotzenplotz5/vdr-plugin-image-nex/actions/runs/49545445816).
  This is offline adapter evidence plus source/compile checks, not full
  VDR menu/OSD/TV acceptance.
- High-bit-depth/HDR/ICC/PQ/HLG colour conversion and output are deliberately
  unresolved: this candidate converts to RGB24 for the existing SDR renderer.
  It does not claim HDR fidelity, AVIF or JPEG XL support. Full-size memory
  use, cancellation during a large HEIF decode, native carousel/zoom, slideshow
  and Back, existing JPEG/WebP regression and real TV output require further
  tests. No installation, version release, main merge or upstream PR mutation.

### VAAPI.2 — AVIF and native HDR ownership follow-up

[Image Next 47989e5](https://github.com/hotzenplotz5/vdr-plugin-image-nex/commit/47989e5a77f3fb7f98f6875dfe5a517bdb40538a)
extends the same optional libheif primary-image adapter to AVIF stills, not
another decoder or player. Source filter/default, Browse/Thumbnail/Play and
native container transforms use the same path. Debian recommends an AV1
decoder plugin (dav1d or aomdec) alongside libde265; Ubuntu Noble/Resolute
package availability checked. Explicit installed source patterns remain
operator-owned. Generated AV1 still, two-tile grid and rotated grid fixtures
join the HEVC fixtures and verify actual pixel positions using the same
production adapter. [Final CI 49545999275](https://github.com/hotzenplotz5/vdr-plugin-image-nex/actions/runs/49545999275)
is assigned. Earlier full HEIF build at ed058d0 passed 4/4; the optional
library variant at 5e90f42 passed the HEIF fixture step and both upstream
VDR 2.8.4/Skindesigner compile jobs as of the check. These earlier results
do not establish AVIF or final-candidate package/TV acceptance.

**HDR output comparison:** installed vaapivideo source
[`src/image.h`](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/blob/504957a2d6007788743b40e7687e93aa9b32f2cd/src/image.h)
holds a high-depth BT.2020 still master with PQ/HLG and static metadata;
[`src/image.cpp`](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/blob/504957a2d6007788743b40e7687e93aa9b32f2cd/src/image.cpp)
has source-colour resolution, zscale gamut conversion and measured peak.
[`src/device.h`](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/blob/504957a2d6007788743b40e7687e93aa9b32f2cd/src/device.h)
has internal PresentStill and SubmitSoftwareFrame, with HDR sink policy.
The built-in media player invokes PresentStill. The existing public plugin
Service has the local frame-state hook; no still-master contract was found
in the inspected service implementation. Do not expose private C++ objects
or start its standalone player from Image Next. A native optional output
collaboration must keep Image Next's control/zoom/slideshow owner and
vaapivideo's sink/DRM/HDR policy, and is a design task, not implemented.
SDR colour correctness and HDR transfer are separate from mere 10-bit
decoding. Preserve the existing OSD/MPEG-2 paths on other output plugins.
No copied AGPL implementation.

### VAAPI.2 — high-depth native still geometry (2026-12-15)

- The previous exact HEIC/HEIF/AVIF SDR candidate `47989e5` passed
  [CI 49545999275](https://github.com/hotzenplotz5/vdr-plugin-image-nex/actions/runs/49545999275)
  **4/4 jobs**, including exact VDR 2.8.4 Resolute ABI package, native decoder
  fixture, and Skindesigner compile. No actual TV acceptance.
- [5a20af9](https://github.com/hotzenplotz5/vdr-plugin-image-nex/commit/5a20af9d453a105d4ab3aec547ec4dfa255c49b8)
  now uses libheif high-depth interleaved RGB for >8-bit HEIF/AVIF.
  The original sample range is normalized to RGB48LE without truncating to
  eight bits; available NCLX primaries/transfer are recorded on the source
  AVFrame. Native rotation, mirror, crop and scale use the matching packed
  pixel width, then reduce to the existing RGB24 display canvas. Thumbnails
  keep the existing BGRA cache and scale the decoded frame directly.
- [aef5a88](https://github.com/hotzenplotz5/vdr-plugin-image-nex/commit/aef5a88088955665ab723e1f0c488ef138e96a15)
  avoids a redundant full-size RGB allocation, bounds crop origins and
  checks complete scaler output. Its real AVIF 10-bit fixture checks >256
  distinct component levels and sample placement in single, tiled and
  rotated primary images; [CI 49547659636](https://github.com/hotzenplotz5/vdr-plugin-image-nex/actions/runs/49547659636)
  confirmed the fixtures, native Debian and VDR/Skindesigner compile
  checks. The final ABI job was still in progress at inspection.
- Current native head [7c14255](https://github.com/hotzenplotz5/vdr-plugin-image-nex/commit/7c14255470a9403e1ffc03af152229a5807404b7)
  restricts zero-copy reuse to owned writable, correctly packed HEIF
  adapter frames; other decoders retain their previous conversion.
  [Exact-head CI 49548053985](https://github.com/hotzenplotz5/vdr-plugin-image-nex/actions/runs/49548053985) has been assigned.
  Do not attribute earlier build passes to this head until confirmed.
  No version/release change or installation.
- Colour/HDR separation: RGB48 retains precision but does not itself
  perform NCLX gamut/transfer conversion or HDR rendering. The current
  display buffer is RGB24 SDR. The adapter tests exercise 10-bit AVIF,
  not every HEIF high-depth codec, actual native OSD geometry or HDMI
  output. Independent FFmpeg 7.1.5 CLI experiment on generated PQ/HLG
  ramps confirmed that explicit RGB matrix/primaries/transfer through
  zscale, linear RGB and mobius tonemap can produce SDR output. Missing
  explicit matrix parameters failed in the initial experiment; the
  corrected chain used `min=0:m=0`. The fixed-peak experiment clipped
  brighter PQ samples and is NOT accepted as production tone mapping.
  Next: bounded target-size color transform with measured/source peak,
  HDR/SDR numerical fixtures and accurate ICC/NCLX handling; avoid large
  full-resolution float buffers. Preserve existing fallback if filter
  support is missing. Native HDR video-plane service and output policy
  remain separate work; do not copy private vaapivideo code.

### VAAPI.2 — tagged-photo SDR color path (2026-12-15)

- Exact previous high-depth candidate `7c14255` passed
  [CI 49548053985](https://github.com/hotzenplotz5/vdr-plugin-image-nex/actions/runs/49548053985)
  **4/4 jobs**, including exact VDR 2.8.4 Resolute package.
- [Image Next e204a19](https://github.com/hotzenplotz5/vdr-plugin-image-nex/commit/e204a19cb5feb1125d364676175802419a5b3bf7)
  adds the shared native SDR color transform in `photo-color.c/.h` and
  calls it from the existing fullscreen crop/scale and asynchronous
  thumbnail workers. It processes explicitly tagged HEIF/AVIF RGB
  frames with BT.709, BT.2020 or Display P3 D65 primaries and supported
  NCLX transfer; it does not guess profiles for untagged sources or
  change the older JPEG/PNG path. When the handle lacks NCLX, the decoded
  image profile is consulted. Existing source selection, players,
  service ABI, cache ownership, output settings and permissions unchanged.
- The HDR conversion uses ST 2084 EOTF or HLG inverse OETF plus OOTF
  (nominal 1000-nit HLG display, system gamma 1.2), 203-nit reference
  white, full-image maximum-channel luminance bound and a continuous
  shoulder. It converts linear RGB primaries to BT.709, compresses
  out-of-gamut channels toward equal-luminance neutral and encodes sRGB
  into the existing RGB24 or BGRA canvas. The same full-source peak
  is used for thumbnail and zoom/crop. This is a practical deterministic
  SDR transform, not reference-grade BT.2390 or a native HDR output.
  Scaling precedes the linear conversion; linear-light resizing and
  ICC/embedded gain maps remain open. No external decoder, new
  dependency, or upstream AGPL code imported.
- Intermediate buffer is RGB48 at target dimensions (max 16,777,216
  pixels), no full-resolution float frame. The source-peak scan is
  linear in original image pixels; full real-device latency and peak
  memory are not measured. Unsupported profiles use the previous
  path; actual render failure returns failure, not silently incorrect
  HDR output.
- `tests/photo-color-test.cxx`, executed by the existing HEIF fixture
  script, checks known PQ and HLG numerical ramps, neutral Display P3,
  preserved highlight differences, crop peak stability, BGRA alpha and
  row stride, and no conversion for unspecified and already-sRGB frames.
  [CI 49549579995](https://github.com/hotzenplotz5/vdr-plugin-image-nex/actions/runs/49549579995)
  confirmed the fixtures and both VDR/Skindesigner builds; Debian and
  exact-ABI package jobs were still in progress at inspection.
- [Current native head 02a446a](https://github.com/hotzenplotz5/vdr-plugin-image-nex/commit/02a446a267c1678b1e4cd617398bd96ce0fdf432)
  extends the fixture to actual 10-bit PQ/HLG AVIF files, checking
  that decoder NCLX reaches the same SDR transform and the output
  contains ordered brightness bars. [Exact-head CI 49549799293](https://github.com/hotzenplotz5/vdr-plugin-image-nex/actions/runs/49549799293) assigned.
  Do not attribute intermediate CI success to the exact head until
  confirmed. Real TV color, zoom, Back, slideshow and MLD acceptance,
  ICC and native HDR collaboration remain open. No installation or release.

### VAAPI.2 — Resolute HDR fixture fix and native still-master preparation

- On Image Next `02a446a`, [CI 49549799293](https://github.com/hotzenplotz5/vdr-plugin-image-nex/actions/runs/49549799293)
  had three successful jobs, but the non-gating exact-ABI Resolute job failed:
  FFmpeg 8.0.1/libheif 1.21.2, actual PQ AVIF probe returned code 3
  (expected NCLX profile not received). Numerical SDR conversion and 10-bit
  grid tests had passed. A green overall workflow status does not establish
  success of a continue-on-error ABI job.
- [Image Next 6bf6c91](https://github.com/hotzenplotz5/vdr-plugin-image-nex/commit/6bf6c910539415cfbe6912bc339c2a82416ffbed)
  sets explicit color parameters on the input frames before AV1 encoding and
  verifies the generated AVIF container's NCLX primaries/transfer/matrix
  (9/16 or 18/9) before running the production adapter. The test reports
  actual received profile on mismatch. The same original PQ/HLG rendering
  assertions remain active. [CI 49552365584](https://github.com/hotzenplotz5/vdr-plugin-image-nex/actions/runs/49552365584)
  **4/4 jobs PASS**, including exact VDR 2.8.4 Resolute package.
  Only fixture generation/diagnostics changed; no proven production
  decoder bug or claim that all AVIF writers are compatible.

**Native output ownership audit:** the VDR 2.8.4
[`device.c::AttachPlayer/Detach`](https://github.com/vdr-projects/vdr/blob/2.8.4/device.c)
calls SetPlayMode before Activate(true); on detach it calls Activate(false)
before SetPlayMode(pmNone). Image Next's derived destructor explicitly
detaches before destroying the slideshow and its existing worker. The
existing direct OSD output is a foreground cControl responsibility; its
worker owns DecodeNative and the SDR/MPEG-2 or pending OSD picture.
vaapivideo's `PresentStill` holds the master and may retry/repaint after
display mode generation changes. `ClearStill` clears the retained master,
but ordinary `Clear` / SetPlayMode(pmNone) is not by itself a demonstrated
external-still release contract: the built-in player calls ClearForMediaPlayer
during teardown. A failed PresentStill can leave a retained retry candidate.
Therefore a bare global PresentStill service would be unsafe. VDR 2.8.4
does not expose a general public GetPlayer identity getter; do not cast
private VDR data or assume Replaying() identifies Image Next.

**First implementation:** in the vaapivideo fork the common
[work/playback-quality](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/tree/work/playback-quality)
ref starts from the installed combined ZapCache/Fresh-Frame commit
`504957a`, preserving existing upstream PR and CI refs.
[Provider c1e5217](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/commit/c1e52178bd1ce2d8de41b93276d8ae4174e0c2be)
adds CPU-only internal `PrepareStillFromRgb48` in src/image.h/.cpp. Accepts
already oriented/cropped full-range packed RGB48LE with explicit
BT.2020 or P3-D65 PQ/HLG tags, bounded to 3840 per axis and 8,294,400 pixels,
validates byte length/stride, copies into its own frame and calls the
existing BuildMaster/zscale path. It prepares the existing YUV444P10
StillImage master and peak metadata, not a second file decoder, control,
DRM path or service. No Image Next or SuiteOSD linking against AGPL private
symbols. Unsupported inputs return unavailable. The exact-head test-only
Makefile correction
[046fce1](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/commit/046fce13b004fbc63edfb3a3e78243c04983f0ea)
preserves shell variable escaping. New `make DEV_WARNINGS=1 test-still-master`
links the actual image.cpp/filter.cpp CPU path with only VDR logging stubbed;
checks PQ/HLG HDR kind, >256 distinct luma levels, source immutability and
invalid raster/profile rejection. Existing ZapCache contract reused.
[CI 49553411681](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/actions/runs/49553411681):
ZapCache contract PASS; strict builds and offline master tests with both
2.8.3/2.8.4 ABI headers still in progress at inspection. No package,
installation or new public plugin service in this slice.

**Next native integration decisions:** keep Image Next as sole cControl
and navigation/geometry owner; keep vaapivideo as sole owner of
display geometry, P010/NV12, EDID, HDR signal and held-picture repaint.
Prepare raster/master away from foreground; do not send a pathname for
re-decoding or export a private C++/FFmpeg object across repositories.
Design an optional versioned borrowed-raster protocol (size, stride,
CICP tags, request generation and result, ownership/retirement explicitly
defined). Establish a playback-lifetime identifier from the attached
player and provider playback generation without new VDR core patches;
only allow the current attached gallery to publish. Preparation may
finish after stop or slide advance; reject stale generations, retire
external held state before fallback or live transfer, and serialize
publication against hardware detach and mode changes. Keep normal
OSD/MPEG-2 fallback when no service, unsupported profile, HDR off,
failed conversion or unavailable hardware; no retained external retry
after fallback. Do not reuse Replaying() alone as owner proof. Native
jump grid/caption overlay and live-audio modes need separate examination
before enabling video-plane output. Real TV tests: HDR/SDR switch,
next/prev, zoom/crop/rotation, jump grid, fast Back during decode,
channel zap after Back, recording replay, HbbTV, resolution change,
no stuck image or audio, source and peak memory/latency. These are
acceptance tasks, not newly introduced runtime permissions or user setup.

### VAAPI.2 — native HDR provider/consumer connection

- The CPU master candidate `046fce1` passed
  [CI 49553411681](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/actions/runs/49553411681)
  **3/3 jobs**, including production RGB48-to-YUV444P10 PQ/HLG master
  tests under both VDR 2.8.3 and 2.8.4 headers and the ZapCache contract.
- Provider [229aa84](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/commit/229aa8421b1fcb67d1a6ed83ee53ea6fd6fb7c72)
  implements the optional in-process `VaapiVideo-Still-v1.0` service.
  The independent MIT header exposes borrowed RGB48LE bytes, CICP
  primaries/transfer, dimensions, stride, session token, request sequence
  and operation result, not a private StillImage or FFmpeg object.
  Acquire is limited to the main thread's current cControl in video-only,
  primary, ready, non-transfer playback. This uses VDR's public Control
  accessor, not a fabricated public player getter. This is trusted
  native plugin coordination, not a permission/security layer.
  The current attached Image Next control is the consumer.
  Begin advances a strictly increasing request sequence; Present checks
  both the token and sequence before CPU preparation and again under
  stillMutex before display submission. SetPlayMode, demotion and hardware
  detach retire the external lease/held picture before the old pipeline is
  destroyed or replaced. No VDR core patch. The ordinary built-in media
  player's held still is not removed by external-only retirement.
- [Provider c4f96b7](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/commit/c4f96b78ec67fbb22bfc243aa015026aca989e0e)
  adds sequence-bound Fallback for mixed HDR/SDR slides. Fallback retires
  the external held still and requests SDR black when a native frame
  may remain on scanout; stale fallback cannot remove a newer request.
  Release retires the session; successful submit means queued, not
  DRM commit or optical output. Failure does not retain an external
  retry candidate. The same source methods are exercised with fake
  VDR/display in tests/still-device-contract.py (wrong control/thread,
  transfer, stale prepare and fallback, failed paint/black, mode and
  release, native player isolation). The actual master converter is
  tested separately, not replaced by a fake algorithm.
  [CI 49554978480](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/actions/runs/49554978480)
  **3/3 PASS** including both strict builds. Current provider
  [253f464](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/commit/253f4647e533b4a6f98b5bb0041f8f3946690911)
  additionally rejects acquisition if neither PQ nor HLG is allowed
  by the existing output HDR policy, avoiding the extra high-depth
  canvas on SDR-only setups. [CI 49555851166](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/actions/runs/49555851166):
  contract PASS; two strict jobs running at inspection.
- [Image Next 33dcf25](https://github.com/hotzenplotz5/vdr-plugin-image-nex/commit/33dcf251bf4615a28ef923badfb82f53203a9f65)
  consumes the identical MIT header without linking to vaapivideo.
  Existing Automatic output can acquire the service after the foreground
  OSD is opened and the existing player is attached. Explicit TrueColor
  and MPEG-2 choices, Live Audio, SDR sources, unsupported HDR profiles,
  non-square-pixel geometry and jump grids retain existing output paths.
  The existing decode, rotation/mirror/crop/zoom and border geometry
  produce an optional bounded RGB48 raster directly from source samples,
  without a second file decode. The existing SDR canvas is also retained
  for fallback. The provider owns actual HDR/SDR policy, P010/NV12
  submission and display-mode repaint. Foreground OSD draws a transparent
  background only when a matching native result was queued; its
  existing replay banner is retained. Worker result publication and
  fallback are bound to the current picture group; jump grid tiles
  share a generation. The player releases after stopping its existing
  worker or closing the OSD. No SuiteOSD API/ownership changes or
  extra player. Current
  [Image Next d0ae808](https://github.com/hotzenplotz5/vdr-plugin-image-nex/commit/d0ae808a6a55c9454b3d580175885cbf5fa6846b)
  also prevents a superseded OSD conversion failure from disabling
  newer output or releasing the newer lease.
  [Intermediate CI 49555521548](https://github.com/hotzenplotz5/vdr-plugin-image-nex/actions/runs/49555521548)
  confirmed the two VDR/Skindesigner builds; the current exact-head
  [CI 49555907030](https://github.com/hotzenplotz5/vdr-plugin-image-nex/actions/runs/49555907030)
  is running. Consumer source contract and existing decoder tests
  are included; not an actual paired runtime acceptance.
- Outstanding: exact-head builds, paired yaVDR package preparation
  (provider raw builds must not replace yaVDR maintainer scripts),
  real native HDR/SDR picture and overlay/alpha verification on
  output hardware, mixed slides, zoom, jump grid, command menu,
  quick Back during decode, mode change, channel zap, HbbTV and
  recording replay. A queued SDR black frame is not proof of actual
  HDMI HDR-state restoration. The current native raster + retained SDR
  canvas adds conversion/memory work; measure first picture latency,
  frame allocations and 4K memory before optimizing the copy path.
  No installation or release; installed ZapCache branch and upstream
  PR refs unchanged. ICC, JPEG XL, Web fullscreen quality, streaming,
  network ZapCache, MP3 and client integration phases remain open.

### VAAPI.2 — paired yaVDR candidate packaging

- Exact native provider `253f464` [CI 49555851166](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/actions/runs/49555851166)
  **3/3 PASS** and Image Next `d0ae808`
  [CI 49555907030](https://github.com/hotzenplotz5/vdr-plugin-image-nex/actions/runs/49555907030)
  **4/4 PASS**, including exact VDR 2.8.4 ABI package. These are build,
  fixture and contract results, not joint hardware acceptance.
- [vaapivideo 09dd017](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/commit/09dd017219dde53ce44773abf51f80d1b6b2f4d4)
  extends the existing branch CI to produce uniquely identified raw Debian
  candidates, checksum and source/ABI manifest. It includes the unchanged
  previously validated `tests/yavdr-ab-package.py` from `2bfb694`.
  [CI 49559693070](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/actions/runs/49559693070):
  raw 2.8.4 package and contract PASS at inspection, 2.8.3 still running.
  The raw package is NOT a directly installable replacement for yaVDR's
  package. Preserve exact original template
  `1.10.1+git20261207-10-0cfec47-0yavdr0~resolute`, scripts,
  conffiles, permissions and dependency union. The operator previously
  confirmed a successful fakeroot repack from this original template.
  Current repack remains a local test-only library replacement, not a
  distributable production package. Prior installed candidate and original
  .deb must remain available for rollback. No host files touched.
- [Image Next cd4e56e](https://github.com/hotzenplotz5/vdr-plugin-image-nex/commit/cd4e56e58287363ac9cb08fa053be8f0a0bdc063)
  adds a branch-only Debian package suffix (not a release/version change)
  and exact source/ABI/checksum identity. [CI 49559779223](https://github.com/hotzenplotz5/vdr-plugin-image-nex/actions/runs/49559779223)
  **4/4 PASS** with package artifact. Real paired install and HDR/SDR
  transitions are not yet tested.

### VAAPI.3 — high-resolution Web HEIF preview

- [164d9bb](https://github.com/hotzenplotz5/vdr-suite/commit/164d9bb5caf0889e0f2a400eb9fda3c82ede3ed0)
  adds an optional 3840px-longest-side/2 MiB display derivative to the existing
  ArtworkPreviewCache and libheif/libjpeg helper. Default gallery remains
  896px/256 KiB; Home 400x600 profile and previous cache identities remain
  unchanged. Separate content keys, same gallery cache owner and total
  64 MiB disk budget. No upscaling or original byte substitution.
  Existing input pixel/byte and address-space budgets remain; only the
  on-demand fullscreen converter gets a larger output/time allowance.
  Higher-resolution SDR JPEG is not Web HDR color management.
- [d6d8f0b](https://github.com/hotzenplotz5/vdr-suite/commit/d6d8f0bbcc850f2c1702b836c5d3f120c9231f3f)
  wires optional `variant=fullscreen` on the existing authenticated
  Public-v1 preview route, OpenAPI and reference client. The daemon keeps
  one existing local gallery/source/cache owner. Web HEIF fullscreen
  requests the new derivative only for the selected image; on error it
  retries the old thumbnail once. Home/grid and HEIF next-photo preload
  retain existing small previews; other browser-supported full images
  retain their original route. Existing grants/source confinement,
  activation, original endpoint and source files unchanged.
- Tests extend existing HEIF fixture generation with a real 1920x1080
  image and expected 896x504 and 1920x1080 results, independent cache
  hits, unchanged original and invalid input. Existing API/HTTP/client
  and mount checks cover optional variant, same grants and fallback.
  The branch-only focused CI runs the existing Make targets, not a new
  test framework or mandatory release gate. Exact CI results pending.
  Browser/CEF/TV visual and latency/resource evidence remain open.

### VAAPI.4 — cadence comparison before production change

- Previous exact paired package builds now PASS (vaapivideo 3/3,
  Image Next 4/4); Web gallery [CI 49561673499](https://github.com/hotzenplotz5/vdr-suite/actions/runs/49561673499) PASS.
- Current production live hardware filter and v4 calibration both use
  rate=frame (25i to 25p); the accepted existing calibration values
  do not measure doubled output cadence. Do not silently substitute
  rate=field under the same evidence key.
- Existing calibrator gains an explicit read-only `--live-cadence-source`
  comparison against the same supported 25i source segment. Frame and
  field modes use the same hardware decode/encode, QP, geometry, audio
  and fMP4 arguments, changing only the filter cadence. Reports measured
  packet presentation intervals, picture count proxy, irregular gaps,
  audio/video start/end PTS difference, codec level, bitrate, throughput
  and elapsed time. It does not measure optical display latency or
  subjective quality, and does not change any profile or live session.
  No runtime setting or automatic activation. Real GPU run and client
  decoding evidence remain necessary to choose the production path.
- Existing tests cover command parity, measured cadence vs nominal rate,
  missing fields and A/V timestamp offsets. A local FFmpeg 7.1.5
  software-only 720x576i fixture produced 100 and 200 packets over four
  seconds respectively. The fMP4/AAC start interval was 61.406 ms in
  both cases; steady intervals were 40 and 20 ms. Separate first-gap
  reporting from steady cadence and check total packet count. The
  same real software fixture is added to the existing test. This is
  not VAAPI or physical TV evidence.
- Current ClientMediaCapabilities advertises width/height and codecs,
  not verified decode frame rate or H.264 level. 1080p50 may require
  higher codec level than 1080p25. Do not infer universal compatibility
  from resolution alone. Existing direct/copy, HbbTV and TV client paths
  remain unchanged pending actual evidence.
- Codec fallback audit: MediaLiveVideoFormat and MediaTranscodePolicy already
  exclude unsupported 4:2:2/10-bit input from native VAAPI and select the
  existing calibrated x264 software path in Auto. Local FFmpeg 7.1.5
  confirmed a real interlaced MPEG-2 4:2:2 fixture converts with the existing
  bwdif/x264 filter to progressive 25p H.264 yuv420p. Add regression coverage
  for both actual codec conversion and existing policy, not another decoder
  or a new runtime gate. No claim of live source or client acceptance.

### VAAPI.4 — Live startup timing

- Exact codec/cadence regression [49579798171](https://github.com/hotzenplotz5/vdr-suite/actions/runs/49579798171) passed.
- Extend existing non-consuming socket-prefix evidence: time to first
  188 bytes (not necessarily a valid packet), first probe launch and
  cumulative prefix-probe work. Retain the same 2100 ms aggregate budget,
  same socket and actual ffprobe decisions; no extra receiver or probe.
- Existing runtime emits one correlated live_startup summary per
  successful provision: workspace, provider open, preparation, socket
  connect, codec probe, policy/plan, worker start and total provision
  durations. Existing HTTP FIFO writer reports queue/header/FIFO wait and
  first successful write of live.fmp4 bytes, correlated by workspace.
  No new network/API fields or credentials; first HTTP bytes may be
  only the initialization segment, not a video frame or sound.
- Existing real TS runtime fixture verifies diagnostic correlation and
  unchanged byte-for-byte handoff, one socket, fallback and delayed source.
  No added startup waiting or client changes. CI pending. Actual
  first video/audio and device decoder timing still open.
- Browser existing Live-TV owner reports one `live playback first-media`
  event per accepted broadcast transport on its first playing event.
  Separates session request from media startup; resets on release,
  recovery or replacement, and excludes HbbTV external streams.
  Uses the existing monotonic browser clock and session correlation,
  no new public API or client-side probing. A playing event is not
  physical display/audio acceptance. Existing browser regression
  verifies exactly one event even after repeated playing notifications.

- Exact source/runtime/browser candidate [55effe8](https://github.com/hotzenplotz5/vdr-suite/commit/55effe853fe1d842b21f5ec864263a20c75fbea9)
  passed [CI 49590511457](https://github.com/hotzenplotz5/vdr-suite/actions/runs/49590511457).
  The previous focused CI did not compile the HTTP listener. Add the
  existing listener regression target and a real FIFO transfer case
  checking unchanged bytes and one first-write log; CI 49591345872 PASS.

### VAAPI.5 — initial existing network receiver / ZapCache audit

- SuiteBridge already owns a bounded TS replay buffer per live source
  (`suitebridge_live_replay_buffer.h`); its source uses VDR's
  cFrameDetector IndependentFrame to locate a clean start, emits PAT/PMT
  from cPatPmtGenerator and preserves exact subsequent TS order.
  Independent browser receiver attachment differs from physical
  LocalView channel switching. This is not a shared pre-tuned channel
  cache and must not be duplicated.
- SuiteOSD vendors the original MIT ZapCache 0.4.0 service header at
  [upstream d0cc5c4](https://github.com/rellla/vdr-plugin-zapcache/tree/d0cc5c49cb0e8da105b639601e062788ca3f54c7).
  `ZapCache-Select-v1.0` is global selection, not per network client.
  `ZapCache-v1.0` Splice has no channel or receiver session argument:
  upstream zapcache.cpp uses cDevice::CurrentChannel(), checks
  cTransferControl::ReceiverDevice(), clears global m_spliceArmed and
  calls receiver->Take. It is an output-transfer operation, not a
  non-consuming snapshot. Calling it from independent SuiteBridge
  receivers would risk interfering with the native output switch.
- Do not call existing Splice from network receivers, or global Select
  on every remote navigation. Reuse SuiteBridge's existing replay
  boundary and evaluate an optional channel/device-scoped read-only
  prebuffer snapshot with exact packet-overlap validation, continuous
  PCR/PTS, tuner/recording priority and multi-client isolation. The
  existing native vaapivideo integration remains untouched.
  No upstream API addition, network cache or speedup implemented yet.
  Audit of upstream buffer overlap and lifetime must precede code
  changes; no new VDR core dependency or duplicate tuner owner.


### VAAPI.5 — snapshot and receiver overlap findings

- Exact Core candidate [b44a2b8](https://github.com/hotzenplotz5/vdr-suite/commit/b44a2b8ba34ad246031a7a429bee72686d73226b)
  passed [CI 49591345872](https://github.com/hotzenplotz5/vdr-suite/actions/runs/49591345872),
  including the existing HTTP listener/media FIFO, live runtime, calibration
  and browser playback regression steps. Real first-picture/audio timing
  remains unverified.
- Upstream d0cc5c4 `zapcache.cpp` confirms that `cZapReceiver::Take`
  sets `m_taken`, drains the frame-detector pending packets into the buffer
  and clears the pending queue. `cZapBuffer::Take` chooses an independent
  PES start, optionally removes one matching final TS packet, then resets
  the buffer. This last-packet comparison relies on the native transfer
  receiver and cache receiver callbacks running on the same device thread.
  It is not a general overlap algorithm for independently queued consumers.
- A candidate non-consuming snapshot must include the already analyzed
  window and relevant pending tail without modifying the receiver's frame
  detector, queue, native splice arm, statistics or buffer. The existing
  cache/receiver mutex hierarchy protects lookup and copying; never retain
  a borrowed receiver pointer beyond its protected lifetime or call VDR
  detach while holding the cache lock. Do not copy AGPL implementation
  into SuiteBridge; keep an independently implemented consumer and evaluate
  a separately licensed native service header.
- Existing cache receiver identity is the channel number and device; it
  registers video, PCR, audio, Dolby and subtitle PIDs. SuiteBridge uses
  `cReceiver(channel, priority)`, resolves the native channel ID and
  attaches via its existing independent receiver path. It generates its
  own PAT/PMT and analyzes the queued TS in the existing writer thread.
  Therefore channel identity, actual attached device, current PID/program
  mapping and receiver lifetime must agree before any cached prefix is
  considered. A channel number or continuity counter alone is insufficient.
- Candidate integration point: before the existing writer exposes a replay
  start, establish an unambiguous exact ordered packet overlap between the
  immutable cached window and the already queued live packets. Establish
  equivalence of the packet/PID view rather than assuming it. Feed only the
  proven prefix plus the live continuation into the existing frame detector
  and replay owner, with one existing PAT/PMT prefix. Missing/ambiguous
  overlap, unavailable cache, incompatible PID view, changed device/channel,
  scrambled data or insufficient capacity simply use the unchanged live
  path, without extra tune/receiver, cache waiting or session denial.
  The native synchronous single-packet comparison is not sufficient here.
- Acceptance cases: two independent readers of the same cache, local native
  splice still available, simultaneous different-channel sessions, recording
  preemption and receiver detachment, channel/PID change, cache absence,
  duplicate or ambiguous packet overlap, discontinuity, pending-tail overlap,
  radio and video, and normal fallback. Verify byte order/no duplication,
  PAT/PMT and decoder startup, PCR/PTS continuity, cache-hit rate, first
  picture/audio and added live offset separately. Client-specific native
  AVPlay/Streamdev/VIDAA paths must be traced before claiming a benefit.
- The maintainer reports an existing ZapCache fork; its exact ref is still
  unverified. Direct connector lookup of `hotzenplotz5/vdr-plugin-zapcache`
  returns HTTP 404. No duplicate fork or branch created. The provider-side
  implementation needs the actual existing fork/ref; the upstream source
  audit above does not establish that the fork has the same implementation.
  No product-code or installation change in this slice.

### VAAPI.5 — optional provider and SuiteBridge source integration

- Existing fork [hotzenplotz5/vdr-plugin-zapcache](https://github.com/hotzenplotz5/vdr-plugin-zapcache/tree/work/playback-quality)
  now available. Branch starts at unchanged upstream 0.4.0 `d0cc5c4`.
  [d39f925](https://github.com/hotzenplotz5/vdr-plugin-zapcache/commit/d39f925c81ce035a3e3ff088c4fa893123b493c6)
  and [fed290a](https://github.com/hotzenplotz5/vdr-plugin-zapcache/commit/fed290a511172c7538f86e5e4077758520ec1b2d)
  add the optional non-consuming snapshot and three buffer regressions,
  matching exact channel ID, device and PID set. Provider copies the newest
  independent PES window plus pending detector tail without native Take,
  tuning, splice-arm or statistics changes. Fork CI has not yet run.
- SuiteBridge vendors the exact MIT service header. Existing independent
  live writer attempts a snapshot once at its already-required initial
  frame-analysis threshold, not in the receive callback. Unique overlap
  of at least eight whole TS packets and the full available common range,
  TS header/continuity validation and existing capacity bound precede use.
  Only the cached prefix strictly before the live input is prepended.
  Trial reuses the writer/replay path; when no clean start is found or
  analysis fails, the untouched detector/input are restored before the
  ordinary path. No new tuner, worker, native control or public API.
  Existing transport tests cover hit, miss, ambiguity, discontinuity,
  mismatch and replay reset. Eight packets is a conservative optional
  cache heuristic, not a new stream-admission requirement.
- Focused branch CI extends the existing transport check and includes an
  isolated paired VDR 2.8.4 provider/SuiteBridge build and provider unit
  tests. CI and real VDR multi-client, tuner/preemption, A/V continuity,
  startup latency and actual device transport tests are not yet verified.
  Existing native local playback and Streamdev routes are not changed.

- CI [49620589420](https://github.com/hotzenplotz5/vdr-suite/actions/runs/49620589420): gallery/runtime/browser/TS transport PASS, exact provider compiled against VDR 2.8.4. One new radio test failed because it expected the native Take policy (which intentionally retains older audio) to equal the newest-PES snapshot. [Provider 007500b](https://github.com/hotzenplotz5/vdr-plugin-zapcache/commit/007500b2326782576e9aac6f392ca5a2ab3d1bee) corrects that test to assert both distinct policies and native buffer preservation; product code and service header unchanged. Paired consumer build and corrected provider test pending.

- Corrected exact candidate [1878ef8](https://github.com/hotzenplotz5/vdr-suite/commit/1878ef8efa3385e5b5dde5d6d29d903b7311a99b): [CI 49621280162](https://github.com/hotzenplotz5/vdr-suite/actions/runs/49621280162) **2/2 PASS**. Provider and SuiteBridge compiled against VDR 2.8.4; provider unit tests 17/17, 124 assertions. Existing gallery, calibration, runtime, HTTP FIFO, browser Live-TV and SuiteBridge transport steps passed. The snapshot is source-integrated only; real multi-client/preemption, picture/audio, cache-hit rate, native splice and live-offset tests remain open. No package installation or deployment. The existing Device API uses the same LiveMediaSessionController/BackendAgentLiveProviderRuntime and fMP4 delivery; the separate legacy Streamdev path is not accelerated by this change. LocalView is not a consumer of the optional snapshot.

### VAAPI.6 — native audio resampling quality baseline

- Exact MP3 master [4059a26](https://github.com/hotzenplotz5/vdr-plugin-mp3/tree/4059a2666ed3fb987862bd28a109b779ab4c2185): existing decoder selection and sndfile/Vorbis/MAD paths, rational-phase `music-resample.h` with block-invariant counts and EOF completion, ReplayGain/normalization before resampling, and native player/queue lifecycle. Prior resampler count/seek/EOF regressions remain authoritative. The DVB output already supports 96/48/44.1/32 kHz; `OUT_BITS=16` is the actual LPCM output precision. Do not equate wider decoder samples with a 24-bit HDMI result. No new decoder justified solely by the existing quality finding.
- Local numerical experiment with 2-second, 0.5-amplitude mono sine fixtures, reproducing the current rational-phase fixed-point interpolation arithmetic (Q28, end-sample extension) in NumPy versus FFmpeg 7.1.5 default aresample. Measure the central one second at the specified output frequency, dB relative to the input amplitude; all cases output 96,000 samples. 96-to-48 kHz, 30 kHz input aliases to 18 kHz at 0.00 dB with linear interpolation versus -106.39 dB with aresample. 44.1-to-48 kHz, 18 kHz input gives -5.05 dB versus 0.00 dB. 1 kHz controls: -0.01/0.00 dB (44.1-to-48) and 0.00/0.00 dB (96-to-48). These are synthetic mathematical/CLI results, not compiled MP3/VDR or audible acceptance. The 96-to-48 case is relevant when Only48kHz is enabled.
- Next bounded implementation: evaluate an optional band-limited libswresample path inside the existing native resampler owner, preserving equal-rate bypass, no-dependency fallback, fixed-point PCM conversion, exact sample counts across block sizes including short streams, EOF drain, seek/rate reset, stereo and native Gapless/ReplayGain. Existing `music-resample-test.c`, catalog CI and native output/gapless fixtures are the acceptance baseline. Development headers for libswresample unavailable in the local analysis container; no MP3 code, new dependency or release changed in this audit. Actual compiled comparison and native integration pending.

- MP3 [work/playback-quality](https://github.com/hotzenplotz5/vdr-plugin-mp3/tree/work/playback-quality) implements the optional libswresample S32 path in [d27e7d1](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/d27e7d1c9a34612f24bc8eda585ce63aced87fd2), existing player and tests in [8bc63eb](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/8bc63ebc86891bca5b8b5a668619e0f8be82da18), optional build detection and docs/CI in [fefded0](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/fefded0f07c80d1e2192b6ce25583c3f989195cf). Exact output sample duration via bounded EOF edge padding; same-rate bypass; initialization fallback and explicit midstream error instead of losing filter history. Existing 16-bit output, decoder choice, ReplayGain/queue/transport unchanged. Local direct libswresample.so.5 probe confirmed identical output values/counts across five block sizes for 10 input rates and seven lengths (1–10007 samples); not compiled C++ or native VDR evidence. Existing CI [49623520588](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/49623520588) queued for both library variants and existing native Gapless/ReplayGain fixtures. No package dependency, install or release changes. 24-bit output and additional format decoding remain separate evaluations.

- Direct local S32 library experiment with the implementation's explicit edge padding: 96-to-48 kHz 30 kHz input aliases at 18 kHz at -106.35 dB relative to input; 44.1-to-48 kHz 18 kHz and 1 kHz are both within 0.001 dB. This reproduces the earlier CLI comparison without depending on ordinary null-input flush; still not compiled native evidence. The first ten of 15 MP3 baseline CI jobs were green when checked; remaining catalog, native PCM and build jobs not yet complete.
- Precision audit: exact vaapivideo playback-quality head [09dd017](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/tree/09dd017219dde53ce44773abf51f80d1b6b2f4d4), src/audio.cpp lines 96–97, 1951, 1975, 2014, 2037–2067, 2106 and 2460–2478. The ALSA sink is explicitly SND_PCM_FORMAT_S16_LE; swresample targets AV_SAMPLE_FMT_S16, converted buffer sizing/channel permutation and software volume assume int16_t. PCM_DVD decoder code already recognizes 20/24-bit sample grouping on flush; that alone does not make the actual HDMI path 24-bit. MP3 currently packs 16-bit LPCM, so merely widening that output would be truncated by vaapivideo. A future paired high-precision path must negotiate actual PCM capability and preserve a separate 16-bit IEC61937 carrier/passthrough, correct physical sample widths, frame counts, channel mapping, volume, ALSA reopen/recovery and PTS clock, with unchanged S16 fallback. Evaluate DVD LPCM grouping and other VDR output plugins before changing the producer. No new output mode or unsupported 24-bit claim in this slice.

- MP3 compiled [CI 49623520588](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/49623520588) catalog job PASS: filtered resampling alias suppression -106.35 dB, treble and 1 kHz 0.00 dB, exact counts/block invariance/reset and linear fallback PASS. 14/15 jobs green at last inspection, including both VDR ABI build matrices. Native VDR 2.8.4 loading, playback and ReplayGain amplitude steps PASS; final gapless/control/native workload job still running, not yet accepted. [ad391fa](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/ad391fa57eb57bc0073e04101d36edb683ca5641) adds both Debian build templates' libswresample/libavutil dependencies and checks binary linkage/runtime dependencies (MP3 only, MPlayer unchanged). Existing six-variant package CI [49624368885](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/49624368885) running; no PPA publication or install.
- vaapivideo [88f954e](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/commit/88f954e45f13b27cec4ed79782c84e40a1fcf9ee) retains exact per-SAD PCM channel count/rate/depth masks in the existing HDMI ELD capability owner. Query requires 24-bit bit, rate and sufficient channels in the same SAD; unknown/truncated ELD or 16/20-only modes cannot claim 24-bit. Logs masks and tests actual parser against mixed stereo/multichannel/AC3 descriptors, unsupported rates and truncation. No ALSA format change yet. Existing strict 2.8.3/2.8.4 build/package workflow [49624731126](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/actions/runs/49624731126) running. Next precision change must use negotiated S32 container with at least 24 significant bits, preserve exact IEC61937 S16 carrier, and validate geometry at write boundary/reopen and volume scaling before changing producer LPCM packing. No hardware precision claim.

- MP3 baseline [49623520588](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/49623520588) and package-candidate baseline [49624368862](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/49624368862): both 15/15 PASS including native mixed-rate, sample-exact FLAC, dedicated MP3, ReplayGain and lifecycle/controls. Ubuntu package workflow [49624368885](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/49624368885) 6/6 PASS (Noble/Resolute, distribution and Seahawk ABI variants), exact MP3 package dependency checks and disposable-container install/native tests. No production deployment or PPA publication.
- vaapivideo ELD candidate 88f954e [49624731126](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/actions/runs/49624731126) built both packages but failed the added standalone parser test's Makefile shell-variable escaping (output path mp/pcm-precision-caps). [081d801](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/commit/081d80187ae28b5ff81b21d11c224eba477037ae) corrects the actual escaping; preceding 2f8c24c was a content-identical attempt. [fb73f86](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/commit/fb73f8645b9d7b1641292f609a5abf0cf4844b1b) implements wide decoded PCM: exact LPCM SAD, non-converting S32_LE handle and at least 24 significant bits required, fresh S16 fallback; IEC61937 S16 carrier unchanged. Natural decoder sample format, swr output geometry and EOF sizing, channel permutation and 64-bit volume math use actual width. Write boundary rejects incompatible old PCM geometry under the ALSA mutex; existing sample-clock owner retained. Offline production helper test PCM_SAMPLE_WIDTH_VOLUME_GEOMETRY=PASS in [49628801950](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/actions/runs/49628801950). [a35d35a](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/commit/a35d35a78a848250fdf1aa27a23d830ce18187aa) also requires exact hardware rate on wide PCM; S16 retains existing rate-near path. Latest strict dual-ABI package/ELD/offline CI [49628884321](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/actions/runs/49628884321) not yet fully verified. Real HDMI, fallback/reopen, passthrough and A/V sync acceptance outstanding. MP3 producer remains 16-bit; evaluate standards-compliant 24-bit DVD LPCM packing and compatible output-device negotiation next. No new runtime config or production installation.

- Wide ALSA candidate a35d35a: [49628884321](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/actions/runs/49628884321) 3/3 PASS, including both strict Resolute 2.8.3/2.8.4 packages, offline ELD/caps, PCM width/geometry/volume and existing still contracts. Not installed or physically tested.
- Producer [a4cf3cf](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/a4cf3cf0b95d8abcc115cd06c0745dae45d9df6b): versioned read-only MIT `VDR-Lpcm24-v1.0` query bound to the active primary replay device, legacy S16/BROKEN_PCM fallback. Native Q28 decoder samples use existing round/dither math at 24 bits; complete two-stereo-frame DVD LPCM groups retain all 24 bits. Odd remainder is one ordinary S16 packet (may lose its low eight bits, never pads or drops a frame). Exact PES size, unchanged 16-bit path, same decoder/queue/ReplayGain ownership. [49630702215](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/49630702215) compiled catalog/FFmpeg actual pcm_dvd decode round-trip PASS (all four existing rate codes and alternating 24/16-bit packets). One unrelated MPlayer-only build job failed before compilation because runner's Microsoft apt repository returned HTTP 403; native job still running at last inspection. No trust-policy changes. [77fc620](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/77fc620a6ce84962892075344189cf758ecf32ee) adds native VDR fixture with real nonzero-low-byte 24-bit FLAC and independently unpacked PES hash/exact sample count across odd-length split tracks; latest baseline [49631021714](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/49631021714) pending.
- Consumer [1cc95a8](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/commit/1cc95a86f6fa6ade52366e5813585d6342919c5c) implements exact ready-primary device query (decode compatibility, not physical sink promise). Packed stereo DVD S16 promoted exactly to S32 before existing swr context to preserve filter history across alternating widths. CI [49630828070](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/actions/runs/49630828070) CPU contract PASS, strict builds pending. Remaining: native wide PCM hash, latest paired builds and package verification, actual HDMI S32/24-bit negotiation and audio continuity. The existing DVD PES sample-rate negotiation is not widened here; high source rate does not guarantee same hardware rate. Optimize odd-frame carry if required by real acceptance; no extra buffer, duplicate player, public HTTP contract or production install. Decoder format inventory and VAAPI.7+ remain open.

- Paired vaapivideo consumer 1cc95a8: [CI 49630828070](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/actions/runs/49630828070) 3/3 PASS, including both strict Resolute package variants. MP3 precision candidate 77fc620: [49631021714](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/49631021714) 14/15 PASS at last inspection; native split-track step (legacy FLAC, 24-bit fixture, mixed-rate and ReplayGain) completed successfully, final combined workload still running. In-progress job log unavailable (404 BlobNotFound), so individual wide-test marker not yet independently retrieved. No physical HDMI evidence.
- Format inventory: existing libsndfile/libmad/Vorbis paths already cover MP3, WAV, FLAC, Vorbis, Opus, AIFF/AU depending on build. Catalog whitelist omitted M4A/AAC/ALAC; no decoder for those in current tree. [MP3 8152412](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/815241246a02077f82926765188580eca3dcc11b) adds optional local AAC/ALAC fallback with existing decoder precedence, dedicated AVF cache ID, catalog extension/probe fingerprint, local regular-file custom AVIO (secondary opens refused, mov/aac demux and AAC/ALAC codec allowlist), mono/stereo native Q28 PCM, bounded one-block reader, existing player/prefetch/ReplayGain/output contract, candidate-handle seek so failure does not consume current playback. [e21bf58](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/e21bf58c2b0411c3cc9c8ef9dd8884c346deb585) preserves exact-file same-decoder cache metadata/normalization and adds native lossless ALAC split-track fixture. Initial [49633163075](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/49633163075) failed compile on FFmpeg const input-plane signature; [d5f4333](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/d5f4333f7dd64863cd1db30c93e6ca15aa72dc2f) fixes this with typed local input array. Latest baseline [49633429212](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/49633429212) queued. Tests added for real FFmpeg PCM parity, ALAC exact seek and native catalog playback; no success claim before CI. Optional source build only: new decoder package dependencies not yet added, package tests without them do not validate new decoder. Raw AAC seek/gapless, APE/WMA and additional format acceptance remain open. No production install, merge or release.

- LPCM precision candidate [49631021714](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/49631021714) **15/15 PASS**, native VDR job log confirms `NATIVE_LPCM24_SAMPLE_EXACT=PASS`, 1,153,038 canonical PCM bytes, 5,205 us synthetic packet interval at track boundary. This verifies the actual MP3 producer on the test-only VDR sink; the physical HDMI path and non-S16 odd-remainder low-byte preservation remain separate.
- Optional AV decoder [d5f4333](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/d5f4333f7dd64863cd1db30c93e6ca15aa72dc2f): [49633429212](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/49633429212) AAC/ALAC M4A exact reference PCM and ALAC timestamp seek PASS. 13/15 jobs passed at inspection; unrelated Microsoft apt HTTP 403 before build in one variant, native job running. [5bb8d74](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/5bb8d74b19fe58ba7ef594308ba5215877f678f4) adds local WMA/APE codec/demux/extension admission through the same AVF owner and generated raw AAC ADTS/WMA fixtures. [49635592325](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/49635592325) compiled catalog/reader job **PASS**: `LOCAL_AV_DECODE=PASS` for ALAC including exact seek remainder (27,689 frames), AAC/M4A (101,376), raw AAC/ADTS (102,400), WMA v1 and v2 (100,352 each). No native test for WMA/ADTS, no independent APE or WMA Pro/Lossless fixture; those codecs remain unverified. 13/15 baseline jobs passed at inspection, remaining jobs active. [4edd8d6](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/4edd8d68c31de815a9d56f9897468cdce14a2f52) updates both Ubuntu Debian templates, exact ELF/runtime dependencies for MP3 only, optional minimal fallback. Latest exact-head [baseline 49635690718](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/49635690718) and [package matrix 49635690524](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/49635690524) running/queued. No publication or installation.

### VAAPI.7 — existing client baseline recheck

- Samsung main still f1ef6e5; existing `work/s6-tv-api-v1` is [b74b753](https://github.com/hotzenplotz5/vdr-suite-samsung/tree/b74b75362677423685e9bc7489cce84212275707). Its S8.3 direct local Streamdev TS path already uses the native AVPlay adapter, STOP/BACK close, generation-fenced callbacks, no auto HTML5 fallback and remains hardware-open; retain the branch's newer Home/navigation/diagnostic changes. The independent SuiteBridge network snapshot cannot accelerate this raw Streamdev path. Existing S6.17 user hardware report confirms audible AAC on the separate recording HLS-TS experiment, not all media and not Live-TV. Do not equate browser probes or native PLAYING state with actual picture/audio.
- VIDAA main e45e659; existing `work/vidaa-hardware-acceptance-v6-after-logos-20261017` now [99ee4f8](https://github.com/hotzenplotz5/vdr-suite-vidaa/tree/99ee4f8ad716f2e71d80fed0552fea45962e887c) has direct-TS trial/hardware-acceptance contract work. Main playback-controller already owns adapter open/play/stop/close. Trace the existing branch transport before choosing a change; Main10/HDR and actual decoder output still require the real device.
- SuiteOSD main remains [a3f305c](https://github.com/hotzenplotz5/vdr-plugin-suiteosd/tree/a3f305ce2b325b56ff20a9d94db1dc5b9f7208f1), existing Image Next browse/thumbnail/play service contract delegates native images and owns no second decoder. The new MP3 precision service is a native output-device query, not a TV client API. Do not add a competing SuiteOSD player or new public API for these backend changes. No client branch or code change made in this initial recheck. Next: compare actual direct/session source, existing telemetry, capability advertisements, and STOP/release tests against current backend before bounded client changes.

- Final MP3 package candidate 4edd8d6: [49635690718](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/49635690718) **15/15 PASS**, [49635690524](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/49635690524) **6/6 PASS**. Exact native job markers: `NATIVE_LPCM24_SAMPLE_EXACT=PASS`, `NATIVE_ALAC_SAMPLE_EXACT=PASS` (768,692 reconstructed bytes), `NATIVE_MIXED_SOAK=PASS` six cycles, 314.3 s, 7→7 threads, 5→5 FDs. RSS 39,408→40,724 KiB in test fixture. No APE or WMA Pro/Lossless independent fixture; do not extend decoder scope further without evidence. Actual HDMI precision still open.

### VAAPI.7.1 — Samsung direct AVPlay and Streamdev receiver boundaries

- Samsung [003f4b6](https://github.com/hotzenplotz5/vdr-suite-samsung/commit/003f4b6636aa615c7dc37d21419aca61cec1f4df) on the already authorized common work/playback-quality, branched from existing b74b753 (S8.3, not main or new implementation). Prior PR #33 remains intact. Root/app AGENTS and existing WITs/Windows workflow inspected; no TV actions. Existing native direct-TS adapter measures monotonic elapsed prepare callback, play return, first advancing native clock and buffering interval, without polling, extra GETs or guessed buffer settings. Synchronous prepare and duplicate/stale callbacks guarded; error details allowlisted and no URL/secret. UI distinguishes local close return/exception from actual TCP/tuner release. Existing direct LAN URL, device catalog, STOP/BACK and no fallback retained. Deterministic bundle identity 870556358ac1, [49640715575](https://github.com/hotzenplotz5/vdr-suite-samsung/actions/runs/49640715575) **245/245 PASS**, synchronized bundle and XML manifest PASS. Real TV picture/audio, first-picture timings, server receiver release and buffer optimization remain open.
- Streamdev source inspected at [Seahawk 53765ad](https://github.com/seahawk1986/vdr-plugin-streamdev/tree/53765ad469d0eb7148b840e2bb23f0fcefee6b2f) (accessible candidate, exact installed source not established). HTTP /TS creates a separate cStreamdevLiveStreamer, existing cDevice::GetDevice/SwitchDevice/priority, receiver input cStreamdevBuffer 20,000 TS packets, Action optional LiveBufferMs then GetFromReceiver→Put→writer; no SuiteBridge interception. stTS starts with channel A/V/PCR/subtitle PIDs, cStreamdevPatFilter then dynamically replaces receiver PIDs with PMT/SDT/TDT/EIT and selected stream descriptors, and generates PAT independently before normal data in Put. Start/Attach, receiver replacement and retune must invalidate startup snapshot candidates. A cached A/V PID view cannot be blindly joined to expanded/replaced Streamdev PID view. Current non-consuming provider requires exact device/channel/PID identity; safe future insertion is in existing TS startup consumer before first publication, only after an exact continuous overlap for a stable common view, with streamdev's own valid PSI preceding that prefix. No cache access inside tuner Receive lock, no additional receiver/tuner, no rewriting PCR/PTS, no effect on PES/ES/EXT/IGMP/VTP/recordings, fallback unchanged. Need prove receiver generation and PSI ordering, first-byte vs keyframe/AVPlay clocks, recording preemption/multi-client behavior. No product Streamdev change made: hotzenplotz5/vdr-plugin-streamdev returns 404, Seahawk and vdr-projects repos read-only. Source audit does not establish a safe splice or measured speedup. Prefer a small patch against verified installed yaVDR source in an authorized fork rather than another proxy. Do not fork automatically; compare upstream/Seahawk ancestry and installed package provenance before selecting it. Samsung and VIDAA can continue independent native lifecycle work meanwhile.


### VAAPI.7.2 — VIDAA live transport lifecycle and startup measurements

- [VIDAA 48b6ee6](https://github.com/hotzenplotz5/vdr-suite-vidaa/commit/48b6ee647ec5bcb2f3fd30dc6cc6aa1d927b0994), common work/playback-quality from existing DP.3 baseline 99ee4f8, build b20261215.1. Existing protected original TS DP.3 trial is for finished recordings only; VIDAA Live-TV remains the existing authenticated live-progressive-fmp4/continuous MSE path. No new direct Streamdev URL, provider or capability advertisement. Source comparison to Web session-frontend-sync.js, existing Device Live contract and common frontend lifecycle: keep one MediaSession and existing video/controller, no duplicate network request.
- Concrete source defect: the live HTTP reader previously became owned only after sourceopen and fetch jointly settled, leaving an already received reader outside disposal before sourceopen. New code owns or cancels the reader at fetch completion; STOP/failure settles pending sourceopen and SourceBuffer operations, cancels reader once, removes listeners, clears pending bytes. Existing init timeout stays armed until actual successful init append, not merely queued bytes. Startup snapshot now exposes monotonic elapsed HTTP, first byte, init append, first media append, playing and advancing clock observations in the existing RED panel. No new polling loop or buffer tuning. These are transport-local milestones, not first physical picture/audio or full tune latency. Regression cases cover early STOP, late HTTP, stalled init append and exact synthetic timings. VIDAA playbook and roadmap updated; [CI 49642926488](https://github.com/hotzenplotz5/vdr-suite-vidaa/actions/runs/49642926488) 615/619 PASS; all four new live transport tests passed, four unrelated UI tests pinned the historical build string. [de2a776](https://github.com/hotzenplotz5/vdr-suite-vidaa/commit/de2a7769c373e33337a58847de6228c18e71bd32) compares asset revisions to the current visible build marker while retaining functional assertions. [Final CI 49643207904](https://github.com/hotzenplotz5/vdr-suite-vidaa/actions/runs/49643207904) 619/619 PASS, zero failures. PLAYBOOK=UPDATED. No deployment, no merge. Main10/HDR and hardware performance remain unverified. Next: SuiteOSD/Web parity and focused review of real client acceptance; Streamdev integration remains a separate fork/provenance issue.


### VAAPI.7.3 — native SuiteOSD contract parity and shared Web transport

- SuiteOSD main a3f305ce2b325b56ff20a9d94db1dc5b9f7208f1: inspected native owner calls and contract headers. Exact Git blob equality: SuiteOSD image-next-service-v1.h and ImageNext cd4e56e header ad822a41b30344d1d067ca38e6c14044da0d481c; SuiteOSD vendor/mp3/service.h and MP3 4edd8d6 service.h 67b41aa918d7abf6a31924164ebd74ba9bcd85c3. Existing ImageNext Browse/Thumbnail/Play and MP3 CatalogPlay still own local playback; new high-resolution still and PCM output are provider-internal, not a new SuiteOSD ABI. Native hero ZapCache selection and fresh-frame readback are distinct from network snapshots. No new SuiteOSD source change/branch justified by these ABI findings. Real remote-control, picture/HDMI and return-to-TV acceptance remains open.
- Web session-frontend-sync.js uses one continuous MSE helper for Live, Recording and HbbTV. Same concrete reader lifetime gap as VIDAA: Promise.all delayed ownership until sourceopen, so STOP or sourceopen failure could strand a fetch reader. Candidate immediately owns/cancels incoming reader, settles sourceopen and SourceBuffer listeners on destroy, prevents late append/EOF work and releases pending bytes. Failure disposes the transport before the existing owner handles recovery/STOP. No new stream, session, API, polling, buffer policy or fallback. Regression through the actual Live/HbbTV panel covers early STOP, late HTTP, pending init append and existing paced producer behavior; existing Recording backpressure and Live EOF recovery also run in focused CI. Hardware/browser playback separate. No install or merge.


- SuiteOSD exact main baseline [49466141506](https://github.com/hotzenplotz5/vdr-plugin-suiteosd/actions/runs/49466141506) **14/14 PASS**, native VDR 2.8.4 log confirms NATIVE_MUSIC_HOME PASS (album alias, genre-filtered track, favorite, playlist and VDR menu close), NATIVE_MUSIC_ALBUM_ARTWORK PASS (busy retry and decoded native cover), real composited native 4K screenshots and genre art; MP3 is the test fixture owner for this evidence, not the new physical decoder/sink. Photo-gallery/carousel targets and both ABI builds PASS. ImageNext cd4e56e [49559779223](https://github.com/hotzenplotz5/vdr-plugin-image-nex/actions/runs/49559779223) **4/4 PASS** including Resolute VDR 2.8.4 package. Exact headers unchanged, no unnecessary SuiteOSD rebuild or new branch.

### VAAPI.8 — cumulative candidate inventory (2026-12-15)

The following existing artifacts were confirmed by Actions metadata. These are
candidate artifacts, not installation instructions or proof of the user's installed
VDR ABI, host package provenance or physical device result. Archive digests are
GitHub metadata, not independently recomputed package hashes. Retain the existing
yaVDR package/template behavior; do not install raw vaapivideo output.

| Component | Exact source / CI | Existing artifact / remaining package work |
| --- | --- | --- |
| ImageNext | [cd4e56e](https://github.com/hotzenplotz5/vdr-plugin-image-nex/commit/cd4e56e58287363ac9cb08fa053be8f0a0bdc063), [49559779223](https://github.com/hotzenplotz5/vdr-plugin-image-nex/actions/runs/49559779223) 4/4 | Resolute 2.8.4 artifact 16888616740, package 0.7.0~rc1-1+playback.118, disposable install PASS; expires Dec 22 |
| vaapivideo | [1cc95a8](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/commit/1cc95a86f6fa6ade52366e5813585d6342919c5c), [49630828070](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/actions/runs/49630828070) 3/3 | Raw Resolute 2.8.3 artifact 16922911503 / 2.8.4 artifact 16921069916, expire Dec 22; existing yaVDR template repacker required |
| MP3 | [4edd8d6](https://github.com/hotzenplotz5/vdr-plugin-mp3/commit/4edd8d68c31de815a9d56f9897468cdce14a2f52), [baseline](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/49635690718) 15/15, [packages](https://github.com/hotzenplotz5/vdr-plugin-mp3/actions/runs/49635690524) 6/6 | Resolute Seahawk default artifact 16926501028 / explicit 2.8.4 artifact 16925227149; other four distro/ABI variants retained, expire Mar 15 2027 |
| SuiteOSD | [a3f305c](https://github.com/hotzenplotz5/vdr-plugin-suiteosd/commit/a3f305ce2b325b56ff20a9d94db1dc5b9f7208f1), [49466141506](https://github.com/hotzenplotz5/vdr-plugin-suiteosd/actions/runs/49466141506) 14/14 | Existing experimental Resolute 2.8.3 artifact 16844794422 / 2.8.4 artifact 16844774438; expire Dec 22. Reuse unchanged installed equivalent if already present. |
| ZapCache / SuiteBridge | [007500b](https://github.com/hotzenplotz5/vdr-plugin-zapcache/commit/007500b2326782576e9aac6f392ca5a2ab3d1bee), [49644267522](https://github.com/hotzenplotz5/vdr-suite/actions/runs/49644267522) paired build PASS | Source pair tested VDR 2.8.4, no new installable ZapCache package from this CI. Existing installed package source/template provenance still needed. |
| Web / Core | [91d794d](https://github.com/hotzenplotz5/vdr-suite/commit/91d794dae18d40357687655738de33dec9de80c8), [49644267522](https://github.com/hotzenplotz5/vdr-suite/actions/runs/49644267522) 2/2 PASS | No daemon package or deployment generated by the focused tests; reuse previously built unchanged binaries where applicable. |
| Samsung | [003f4b6](https://github.com/hotzenplotz5/vdr-suite-samsung/commit/003f4b6636aa615c7dc37d21419aca61cec1f4df), [49640715575](https://github.com/hotzenplotz5/vdr-suite-samsung/actions/runs/49640715575) 245/245 | Existing isolated DEV WITs path; TV build 870556358ac1, no push yet. |
| VIDAA | [de2a776](https://github.com/hotzenplotz5/vdr-suite-vidaa/commit/de2a7769c373e33337a58847de6228c18e71bd32), [49643207904](https://github.com/hotzenplotz5/vdr-suite-vidaa/actions/runs/49643207904) 619/619 | Existing static update procedure; b20261215.1, no deployment yet. |

Remaining real acceptance: establish installed ABI, source and baseline
without mutating the host; compare native photo quality and return to TV,
PCM/HDMI actual rate/width and legacy fallback, 25p/50p motion/GPU,
independent ZapCache cache hit/miss and live offset, concurrent recordings,
native Samsung direct TS and VIDAA MSE start/STOP, Web and HbbTV
switch/restore. Streamdev fork and actual installed source not established.
No arbitrary buffer tuning or new user-side tests before the relevant
existing candidates are selected. No package install, no merge.


### VAAPI.8 — actual yaVDR host baseline (2026-12-16)

Operator readback at 04:43 CET: Ubuntu 26.04.1 Resolute, amd64, kernel
7.0.0-48-generic; VDR and vdr-dev 2.8.4-0yavdr1~resolute,
Provides vdr-abi-2.8.4-0yavdr. VDR PID 28463 and Core PID 1928 active.
The running daemon reports git-1c76ced42289. All relevant native plugins
are mapped from /usr/lib/vdr/plugins. Installed package versions:
vaapivideo 1.11.0+git20261213-504957a-0yavdr0~resolute+zapcache1;
Image Next 0.7.0~rc1-1; MP3 and MPlayer 0.10.5+snapshot;
ZapCache 0.0.1+git20261207-13-d0cc5c4-0yavdr0~resolute;
SuiteBridge 0.14.1-1~exp2; SuiteOSD 0.9.70~dev;
Streamdev 0.6.5+git20260909-8-f1e0353-0yavdr1~resolute.
The original vaapivideo 1.10.1+git20261207-10-0cfec47-0yavdr0~resolute
and exact installed ZapCache original .deb are both retained in the APT
cache. Keep VDR, SuiteOSD, MPlayer, Streamdev and HbbTV unchanged.
The SuiteOSD installed ELF SHA-256
dcde4faef9870377edc051a8583bcf5a98114a5b5142bb51d538afd6e7b188dd
is byte-identical to the inspected artifact 16844774438; no rebuild or
reinstallation warranted. All seven candidate archive digests were
independently recomputed and matched Actions metadata; selected 2.8.4
vaapivideo raw/Image Next/MP3 ELF hashes differ from the installed ones.
The current Streamdev package identifies f1e0353, not the previously
audited Seahawk 53765ad candidate; no Streamdev code or fork change.

[Packaging workflow commit 2dff246](https://github.com/hotzenplotz5/vdr-suite/commit/2dff2464473b61e6e1f941097119bdd1187c95c8)
adds a disposable Resolute container job with the exact installed VDR
development package, using the existing SuiteBridge plugin-only profile
and original yaVDR ZapCache package template. Exact product snapshots:
Core 91d794d and ZapCache 007500b. Compiles only the two missing plugin
packages, without a daemon build or production service contact; new
ZapCache library dependencies are computed via dpkg-shlibdeps and
combined with the original package dependencies. Candidate package
metadata and checksums are generated. [Run 49712702739](https://github.com/hotzenplotz5/vdr-suite/actions/runs/49712702739)
**3/3 jobs PASS**, including the exact Resolute package job. Artifact
16960836824 (expires Dec 23) contains both Debian packages. Archive SHA-256
0ba62d8a1092bf6e75c3756e1d4f53ac6ab327704152f42fe71fd5cc0241cab5
was independently recomputed; both .deb hashes match the manifest and
both depend on vdr-abi-2.8.4-0yavdr. Versions:
ZapCache 0.0.1+git20261215-007500b-0yavdr0~resolute+playback1;
SuiteBridge 0.14.1-1~exp2+playback.91d794d. Build and artifact verification
PASS. Operator host preparation on 16 December: all five input SHA-256
checks PASS; original vaapivideo template repack YAVDR_AB_PACKAGE=PASS,
result 1.11.0+git20261215-1cc95a8-0yavdr0~resolute+playback1+template1.
All five prepared amd64 packages require vdr-abi-2.8.4-0yavdr. Combined
host APT simulation PASS: exactly five upgrades (Image Next, MP3,
SuiteBridge, vaapivideo, ZapCache), zero new packages, zero removals,
29 unrelated updates untouched. Prepared stage /var/tmp/vaapi8.oVQyVU;
VAAPI8_PACKAGE_PREPARATION=PASS, INSTALLATION=NOT_PERFORMED.
Operator reported installation startup logs on 16 December at 04:56 CET,
new VDR PID 42190. vaapivideo 1.11.0 initialized 1920x1080@50 Hz on
/dev/dri/card1, primary device and OSD provider registered, optional ZapCache
service detected. ZapCache 0.4.0 pre-tunes ONE HD on device 2; Image Next and
MP3 started. SuiteBridge 0.14.1 control plane started and status/music/HbbTV
subscriptions accepted, CAPS/SNAP returned 900. H.264 hardware decode first
frame 1280x720, VAAPI HQ scaling to 1080p NV12 SDR, first sync sample reports
38 ms latency, zero miss/drop/skip; av=+1028 ms at that sample is not a
verified steady-state A/V sync result. HDMI LPCM SAD reports depthMask=0x07,
2 channels, 32/44.1/48 kHz; actual 24-bit music output unverified.
Empty dpkg audit. Startup evidence PASS. Subsequent operator dpkg-query
confirms all five exact prepared package versions and unchanged SuiteOSD.
VDR, daemon and backend agent active. Five post-update samples from 04:56:36
through 04:58:36 report lat=38–40 ms, d=-7.9 to -8.1 ms, and zero
miss/drop/skip. Six preceding samples lat=39 ms, d=-4.1 to -4.2 ms,
zero miss/drop/skip. No observed drop/skip regression in this short window;
physical output and long-running acceptance remain open. Local checkout main
243fef3 is an ancestor of Core candidate 91d794d (current remote main
2a2cbc6 also included). Existing .build/obj retained; no sealed daemon
candidate for 91d794d listed. The installed daemon remains 1c76ced.

Additional native recovery candidate [ad3d9d6](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/commit/ad3d9d675f9bf3e279df96ec250967967e5675ed)
is exactly one commit ahead of installed 1cc95a8: detects actual DRM CRTC
mode drift, blank initial claimed planes and reattach after verified recovery.
[CI 49652105853](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/actions/runs/49652105853)
3/3 PASS. Existing raw Resolute 2.8.4 artifact 16933930068 downloaded and
verified: ZIP f144a525b075f27e3ce82d5e7e77587de44107bd96ae7cf211918dba39e658db;
DEB 2b0438a7db87442066e0318bc8d76e0dda0644d215a37589e07a3c116b7efe87;
ELF 0796f3b4f6e3d5112b836f7f6858e58b1581d90b303f71773e67d8abd945393d.
Existing template repacker unchanged. Operator installation readback confirms
vaapivideo 1.11.0+git20261215-ad3d9d6-0yavdr0~resolute+playback1+template1,
installed ELF checksum OK, VDR active, VAAPI_RECOVERY_INSTALL=PASS.
The preceding 1cc95a8 package remains available as previous candidate.
No reinstall of the other plugins.

Core runtime preparation and startup (operator readback 16 December):
existing checkout switched to exact product SHA 91d794dae18d40357687655738de33dec9de80c8;
installer check PASS_NO_CHANGES, DB_BACKUP_DECISION=NOT_REQUIRED,
BUILD=NOT_SEALED before the incremental runtime build. SSH disconnected
while the command was executing; subsequent readback proves the build
completed, PWA_STATIC_SHELL_RELEASE=PASS, and base stage
/var/tmp/vaapi8-core.pejjsV/runtime sealed at 05:15 with 30 dirs/206 files.
No build errors reported. Staged daemon (17357328 bytes) and agent
(3988200 bytes) present. VDR PID 43774, daemon PID 45113, backend agent
PID 45121 all active; running daemon marker git-91d794dae18d confirmed.
Final operator readback: RUNTIME_DEPLOYMENT_MATCH=YES against the existing
sealed stage. Running, installed and staged daemon SHA-256 all match
c192e163b3e21c63fd7939abeaac9f01c2d8934bfaa66c6543b50f6434b297a8;
agent SHA-256 all match
42a3d7599aa9062c06436f1b47fb40f3595f8f96cdcfdddff6dd08ec43a4caa8.
Installed/staged optional gallery JS and HEIF helper hashes also match:
272dc73d29bbe7070cd6cee06f2f7d8cc7b3498bbd33d51922055318dc5ed293 and
1ce92a25960b3b23645cf2e2deed2eb8a673265f201510068cb0814c7ba7112c.
DRM live CRTC 1920x1080@50 Hz, allocated by vaapivideo/disp. Twenty
samples 05:21:51–05:31:22 from PID 43774 show 38–40 ms decoder latency,
d=-14.5 ms, aq/miss/drop/skip=0; no atomic failure or mode recovery
messages in the supplied interval. Core/agent error journal empty in
that interval. Server installation and runtime identity PASS; no rebuild
or redeploy indicated. Actual visible output, photo/music, zapping,
concurrent recordings, DRM recovery under real mode drift, and longer
performance acceptance still open. Samsung and VIDAA deployment open.
Unrelated live TLS, pulsecontrol, RESTfulAPI inotify and missing subtitle
messages observed; causal relationship with this update not established.


### VAAPI.8 — VIDAA deployment and remote host measurements, 2026-12-16

- VIDAA static deployment [00f16fe](https://github.com/hotzenplotz5/vdr-suite-vidaa/commit/00f16febe9388ba692efb19133dd24d071b0224c) from b20261017.18 to b20261215.1: standalone updater CI/self-test, ancestry, backend c192e163b3e21c63fd7939abeaac9f01c2d8934bfaa66c6543b50f6434b297a8, local and six HTTPS asset checks PASS; no additions. Exact retained backup /home/yavdr/vdr-suite-vidaa-deploy-backups/vidaa-b20261215.1-jh6rv0i1. DEPLOY=PASS, TV_ACCEPTANCE=PENDING. [VIDAA deployment evidence](https://github.com/hotzenplotz5/vdr-suite-vidaa/commit/eca669c89ed3a01a1dfebedc201ca7cae4b66a5d). Samsung hardware temporarily unavailable; no new branch or main merge authorized.
- Native playback PID 63686, 20 samples 11:11:57–11:21:28: lat=38–39 ms, d=-12.8 to -12.9 ms, aq/miss/drop/skip=0. VDR restarted at 06:20, 08:15 and 09:41; causes not established by supplied excerpt. No regression in these steady-state samples, not physical picture/audio acceptance.
- Native ZapCache logs from earlier PID 43774 confirm successful buffered starts: arte HD 2 frames/671 packets/0 ms behind live, no synchronous audio; NDR FS HH HD 49 frames/6829 packets/960 ms behind live, synchronous audio; ZDFinfo HD 81 frames/5324 packets/1660 ms behind live, synchronous audio. Current STAT: enabled, next-channel mode, zero switches since current process start, no timing sample. Offset is not switching latency; no hit-rate denominator or controlled hit/miss comparison. Independent SuiteBridge network snapshot benefit not established.
- Seven correlated live_startup/live_first_http_bytes pairs (05:52–06:33, Core PID 45113) show six copy sessions: total_provision_ms 1281–1738, codec_probe_ms 1096–1600, total_writer_ms 325–709. One x264 session: provision 1483 ms, codec probe 1408 ms, writer 2769 ms. Across all seven, codec probe accounts for ~86–99% of provision; first HTTP output is 28–1279 bytes, not a decoded picture. Sum of two measured phases 1632–4252 ms excludes unmeasured gaps and client decoding; do not label it end-to-end startup. Investigate existing probe budgets and policy evidence before modifying them; reason for x264 not established by this excerpt.
- Operator reports CADENCE_RESULT=0 and three active services after offline 25p/50p test, but JSON results and GPU observations were not included in the pasted output. Await existing output, do not repeat workload unnecessarily. No performance-profile or production playback setting changed. Local temporary cleanup completion remains unconfirmed.


### VAAPI.4 / VAAPI.5 / VAAPI.8 — startup-path and sync evidence review (2026-12-16)

- Exact Core branch baseline 140936188d245471ec12cdc254bc9a0e9984ae2e;
  comparison against the deployed product 91d794dae18d40357687655738de33dec9de80c8
  lists only the focused Actions workflow and this roadmap. Existing runtime
  evidence and sealed stage remain applicable. Root AGENTS.md blob
  6f39da2b41d21391c628125ae62874736f70477d and SuiteBridge AGENTS.md blob
  07c7bb40d910b9f528ecbdb0974cc7cc43c99faa reviewed. No new branch,
  product deployment, build, service restart or runtime setting change.
- Native vaapivideo ad3d9d675f9bf3e279df96ec250967967e5675ed:
  [NoteAudioPts](https://github.com/hotzenplotz5/vdr-plugin-vaapivideo/blob/ad3d9d675f9bf3e279df96ec250967967e5675ed/src/decoder.cpp#L1069-L1078)
  stores last enqueued video ingress PTS minus incoming audio ingress PTS.
  The periodic log's av is multiplex interleave, not screen/speaker
  lip-sync; d is the interval mean of videoPTS minus audio clock minus
  sync latency; avg is its EMA; lat is estimated scanout plus configured
  PCM/passthrough correction, not pure decoder execution time.
  The reported -12.8 to -12.9 ms residual with zero miss/drop/skip is
  consistent with stable native sync; physical output remains unverified.
- Core LiveMediaSessionRuntime::provision and HbbtvMediaSocketProbe.h:
  one provider socket, non-consuming aligned MSG_PEEK prefix, same
  descriptor inherited by FFmpeg. Existing Live aggregate limit 2100 ms,
  collection limit 1400 ms, first-wait marker 600 ms, 80 ms settled test,
  early 192 KiB threshold or settled 16 KiB, at most two ffprobe runs
  on growing input. Each probe writes a bounded private TS copy, uses
  analyzeduration=1000000/probesize=262144, and removes that copy.
  Positive copy or eligible native evidence ends probing early.
  The existing SuiteBridge writer sends PAT/PMT followed by the clean
  independent-frame replay cursor; already available media packets are
  sent in batches of up to 64 without waiting to fill a batch. Do not
  repeat the earlier single-packet socket batching optimization.
  FFmpeg subsequently analyzes the same input (analyzeduration=1000000,
  probesize=1048576), with the established 250 ms fMP4 fragmentation
  target; neither budget is a measured fixed delay.
- Existing live_codec_probe fields already separate first TS bytes,
  first probe launch, cumulative subprocess/prefix work, attempts,
  sample size and typed source evidence. Correlate by session_id with
  live_startup and by workspace with live_first_http_bytes, then use
  the existing browser first-media playing event for client-side
  timing. A large first_packet_bytes_ms points upstream of ffprobe;
  a large first_probe_ms minus first_packet_bytes_ms points to prefix
  collection; a large probe_work_ms points to the actual probe work.
  Remaining elapsed time includes retry waits. Previous six-channel
  acceptance included a 230 ms probe on ZDF HD, so no universal fixed
  one-second ffprobe delay has been demonstrated.
- Copy requires positive compatible progressive H.264 evidence.
  Auto VAAPI requires an implemented compatible transformation, available
  device and matching sufficient calibration; otherwise measured x264
  can be selected. Explicit Software also selects x264 for transcode.
  Inspect the actual correlated source evidence for the single x264
  session before changing the established policy. PMT codec/PID alone
  cannot establish profile, chroma, scan type, geometry, HDR or client
  compatibility; do not cache or infer these solely from channel ID.
- Network ZapCache optional snapshot is attempted once before initial
  frame analysis. It requires the existing independent attached receiver,
  matching device/channel/PID view and unique exact TS overlap; otherwise
  the unchanged live path continues. SuiteBridge logs event=zapcache-prefix
  only on accepted use, with lease and bytes; event=open identifies
  lease and channel. No hit/miss denominator or same-session A/B has
  yet been established. Native splice counts are separate. Do not equate
  absence of a log with proof that a cache candidate was available.
- Next bounded decision: read retained live_codec_probe lines for the
  seven existing startup sessions (05:52–06:33 CET), especially the
  x264 case, plus SuiteBridge open/prefix/close records. Select an
  optimization only for the measured dominant subphase: clean-frame
  arrival/cache if upstream, existing adaptive prefix readiness if
  collection, or actual ffprobe work if subprocess-dominated. Retain
  one socket, exact byte handoff, client/policy evidence and existing
  fallback. Use the existing live runtime fixture and HTTP/browser
  regressions for a changed candidate. No arbitrary timeout reduction,
  second receiver, channel-wide codec cache, or speculative rebuild.
  Offline 25p/50p JSON already generated by the operator remains pending
  review; do not repeat it or change the production cadence.


### VAAPI.4 / VAAPI.5 — measured upstream startup and late evidence candidate (2026-12-16)

- Nine correlated sessions from 05:50–06:33 CET: seven H.264 1280x720p
  copy sessions, two x264 fallbacks. Copy sessions: first TS bytes
  623–1205 ms (mean 827), additional prefix collection 202–483 ms
  (mean 288), probe work 170–217 ms (mean 191), aggregate probe
  1036–1600 ms (mean 1306). Approximately 85% of this interval occurs
  before ffprobe; primary remaining bottleneck is upstream first clean
  frame and prefix availability, not FFmpeg subprocess execution.
- 05:50:00: first bytes 1406 ms, first probe at 1406 ms, 6768 bytes,
  timeout, 2120 ms elapsed, x264. Provision + HTTP writer 2855 ms.
  05:52:17: no bytes or attempts, no_sample after 1408 ms, x264;
  provision + HTTP writer 4252 ms. Both have unknown source evidence;
  neither proves inadequate VAAPI hardware or calibration. The latter
  exits at the normal 1400 ms collection deadline without using the
  remainder of the existing 2100 ms aggregate budget.
- Bounded candidate: retain the normal 1400 ms collection trigger for
  useful prefixes, existing early settled/192 KiB readiness and aggregate
  2100 ms limit. Only when no probe has run, permit late empty/tiny
  prefix collection until 1800 ms, leaving approximately 300 ms for
  a final first probe; do not extend the aggregate budget or HbbTV.
  A late small prefix can grow or settle instead of being probed
  immediately at 1400 ms. No second socket, cache of codec guesses,
  policy or worker changes. Trade-off: a genuinely silent source can
  take up to about 400 ms longer before unchanged fallback; a valid
  late source may avoid software transcode. Actual benefit unverified.
  Existing real TS production-runtime fixtures now include delayed
  1500 ms H.264 progressive Copy and interlaced VAAPI cases, verifying
  existing one-socket byte-exact handoff and worker selection. CI pending.
- SuiteBridge journal excerpt contains eleven open events and no accepted
  zapcache-prefix event. No network hit proven; no reliable eligibility
  denominator because existing open logs omit independent mode/device
  and absence of an accepted prefix is not an explicit provider miss.
  Current native STAT counters are zero, channels empty. Provider source
  007500b confirms inactivity-based receiver release and nonblocking
  cache/receiver lock attempts; these can yield no snapshot without an
  actual provider defect. Inspect existing pre-tune and release logs
  before changing cache behavior. Do not change
  tuner ownership or claim measured cache acceleration. Existing
  successful native samples and live offset remain separate.
- Keep production at the installed 91d794d until exact candidate tests
  and a separately authorized deployment. Further upstream/cache and
  prefix optimisation needs measured real clean-frame/cache eligibility
  evidence; existing 25p/50p JSON still pending.


### VAAPI.5 / VAAPI.8 — native cache release and actual consumer-mode distinction (2026-12-16)

- Operator journal establishes receiver release after 50 s of inactivity:
  04:57:23, 05:10:19, 05:53:18, 06:21:05, 08:16:53 and 09:42:18.
  Native pre-tune and three buffered native starts occurred at
  05:52:16 (arte HD), 05:52:22 (NDR FS HH HD) and 05:52:28 (ZDFinfo HD),
  overlapping the measured network session sequence. These are native
  splice events, not network snapshot hits. No evidence that the
  configured 50 s release is a defect; it intentionally frees DVB
  capacity for EPG scan. Do not silently disable or extend it.
- Exact deployed Core controller selects Independent for browser
  handleRequest CREATE and replacement; Device createDeviceSession
  deliberately retains LocalView (MLD.8.3, commit 6c26360).
  Existing provider request transports that mode; SuiteBridge OPEN 1
  is LocalView and OPEN 2 independent. TrySnapshotPrefix is intentionally
  limited to independent receivers. LocalView uses Channels->SwitchTo
  and ActualDevice; native ZapCache Take may therefore run during a
  Device session without the network snapshot being attempted.
  Journal OPEN records omit mode and cannot establish the route;
  overlapping native splice is suggestive, not proof of client identity.
  Do not switch all Device clients to Independent as a performance fix.
- Existing MediaSessionRepository tables retain resource ID, route/lease,
  actor and lifecycle; security_actors identifies actor type and
  security_credentials can indicate a paired device-app actor.
  A bounded read-only correlation of the nine exact session IDs can
  distinguish typical browser-user sessions from Device service actors
  without outputting identity names, credentials or grants. Registry
  Device binding is runtime-only; historical actor type is indicative,
  not conclusive proof of the route. If needed, a controlled browser
  Independent test with a confirmed ready matching native buffer and
  unchanged local channel is the next real A/B, not another native zap.
- Existing late-start candidate 07266cf: [CI 49792480108](https://github.com/hotzenplotz5/vdr-suite/actions/runs/49792480108)
  3/3 jobs PASS, including real TS live runtime regression, HTTP/browser and paired VDR 2.8.4 / Resolute packages.
  The deployed daemon remains 91d794d; no new local build or service restart.
  Product-code candidate is 07266cf, later documentation commits are not
  independent build candidates. Actual late-start improvement and
  independent cache hit remain REAL-VDR NOT_VERIFIED.


### VAAPI.5 / VAAPI.8 — historical media-session correlation (2026-12-16)

- Read-only SQLite correlation by exact provider lease IDs returned ten
  ended live sessions in the selected window: eight service actors
  with device-app credentials (seven with the correlated codec logs,
  one earlier OPEN at 05:49:45 without a matching probe in this window),
  two user actors without device-app credentials. Combined with the
  actual controller mode routing, this strongly identifies the first
  group as Device/LocalView and the last two as browser/Independent.
  All leases are ended; the lookup exposed no credential contents.
- Both browser starts occurred after documented native cache release:
  C-1-1051-10301 at 05:53:55, 37 s after 05:53:18 release;
  C-61441-10018-10378 at 06:33:07, 12 min 2 s after 06:21:05 release.
  No intervening pre-tune is present in the supplied journal. The three
  native buffered starts and both x264 fallback measurements belong
  to the Device actor period. The current STAT has no listed receivers.
  No successful independent cache hit, or eligible warmed-cache miss,
  can be inferred from these measurements.
- Next acceptance is a real controlled browser independent request for
  the explicitly ready pre-tuned channel while preserving local view:
  record STAT and local channel before opening the browser stream,
  obtain the existing zapcache-prefix event if accepted, compare
  first packet/probe/HTTP timings, stop browser playback and verify
  lease release plus unchanged local channel. Match the actual channel
  and DVB device; a failed overlap remains a safe cache bypass.
  Do not disable 50 s release, add pre-tune owners, or change Device
  routing based on these logs. If a local remote action is necessary
  to warm the cache, do it only with operator-controlled viewing.
  No new product change/build/deployment authorized by this evidence.


### VAAPI.5 / VAAPI.8 — real independent browser and cache arbitration (2026-12-16)

- 13:23:11 local switch to channel 4 NDR FS HH HD; 13:23:13 native
  ZapCache started channel 3 arte HD on device 2; 13:23:17 STAT
  reported 132 ready frames. The pre-tune follows actual zap direction
  (5 to 4, then 3), not always increasing channel number.
- 13:24:01 browser ZDFinfo HD C-1-1079-11170 rejected at
  SuiteBridge attach-failed step=background-receiver; screenshot
  shows live_source_receiver_unavailable. 13:24:02 ZapCache released
  devices after 50 s. 13:25:25 browser arte HD C-61441-10014-10302
  successfully opened lease pl_d29178d3a086942a39b600469e8e9a38;
  screenshot shows real picture, local CHAN remains 4 at 13:26:09.
  Independent browser picture/local channel preservation PASS for this
  pair; audible sound and STOP/lease release not yet observed.
  This was a cold-cache start, not a network snapshot hit.
- Installed baseline 91d794d: first TS 281 ms, first probe 503 ms,
  work 222 ms, sample 193452 bytes, one attempt, 725 ms codec probe,
  744 ms provision, 449 ms HTTP writer (28 initial bytes), phase sum
  1193 ms versus mean 1906 ms of prior seven Copy sessions (~37% lower).
  Not first-picture timing or proof of the uninstalled 07266cf fix.
- Source mechanism: SuiteBridge AttachBackground rejects detach=true,
  Receiving() and !MaySwitchTransponder() on retune path. VDR 2.8.4
  device.c Receiving includes every receiver (even MINPRIORITY);
  MaySwitchTransponder requires no receivers. dvbdevice.c ProvidesChannel
  reports needsDetach for an occupied different mux. ZapCache 007500b
  attaches its own free-to-air receiver at MINPRIORITY. Thus a pre-tune
  can exclude an otherwise available tuner from independent selection,
  consistent with the observed failure just before cache release.
  Confirm the same requested ZDFinfo HD after stopping the arte session,
  with STAT empty and local NDR unchanged, before labeling the hardware
  cause proven. Do not equate the different-channel success with A/B.
- Design follow-up if confirmed: narrowly scoped optional provider-owned
  yield of its own speculative receiver(s) only, preserving matching-mux
  reuse first, existing protected-receiver and native tune checks,
  no generic DetachAllReceivers, no change to priority rules, no global
  disable or longer timeout, no new tuner owner. ZapCache prepares and
  destroys receiver objects on its main thread; audit lifecycle, lock
  ordering, bounded handoff and concurrent re-prepare before introducing
  such a service. Missing provider must retain existing safe behavior.
  Real warmed snapshot hit remains open; use exact channel from STAT
  within the existing activity window.


### VAAPI.5 / VAAPI.8 — same-channel A/B and receiver lifecycle PASS (2026-12-16)

- User screenshot and exact VDR lease journal confirm cold-cache
  ZDFinfo HD C-1-1079-11170 successful after the prior warm-cache
  attach rejection. Same local NDR HD channel 4 before and after.
  Arte lease pl_d29178d3a086942a39b600469e8e9a38 closed 13:29:24;
  ZDFinfo lease pl_0267b479ccdf940077ecfe4cb9d368fb opened 13:29:36,
  closed 13:31:01. CHAN at 13:57:49 still 4. Both explicit close
  events prove receiver lifecycle for these two independent streams;
  screenshots prove picture, not audible sound or general concurrency.
- ZDFinfo successful baseline: first bytes 1026 ms, first probe
  1390 ms, probe work 160 ms, sample 183676 bytes, one attempt,
  codec probe 1550 ms, provision 1568 ms, HTTP writer 598 ms
  (28 bytes), phase sum 2166 ms. H.264 720p progressive copy.
  No new daemon deployed. Together with the earlier source audit
  and the failed request one second before cache release, the
  same-station A/B establishes the speculative-tuner conflict as
  the actionable VAAPI.5 problem; no need to repeat this A/B.
- Required behavior: preserve same-multiplex sharing and existing
  free-device selection first; if a speculative receiver blocks a
  compatible nonlocal device, a narrow provider-owned yield may
  release only that provider's speculative receiver, followed by
  a fresh native selection/attach check. No priority escalation,
  no DetachAllReceivers, no change to physical TV or recording owners.
  No global disable or change to the 50 s release setting.
- Design constraint confirmed in ZapCache 007500b zapcache.h:
  receiver creation and destruction are main-thread-owned. SuiteBridge
  LiveOpen runs on its control worker and Session::Attach holds
  LOCK_CHANNELS_READ; a blocking main-thread handoff while this lock
  is held can deadlock. A safe optional versioned yield needs a
  bounded request/lifetime and stop contract outside the channel lock,
  main-thread-only receiver ownership, no re-prepare during handoff,
  and revalidation after the release; no pointer escapes or arbitrary
  receiver detachment. Existing background receiver tests explicitly
  reject occupied/receiving/replaying/CAM and detach-needed devices;
  retain all of those tests. Add focused provider/consumer contract
  tests and paired exact-revision build before any deployment.
  Do not implement an unverified direct delete from the control worker.
- Independent warmed snapshot hit still NOT_VERIFIED: the successful
  arte request at 13:25:25 was after 13:24:02 cache release. This is
  separate from the conflict A/B. Match channel 3 (arte) to the
  ready STAT buffer immediately after local 5 -> 4, not channel 5.
  No additional product code or build in this evidence update.


### VAAPI.5 / VAAPI.8 — clean STOP and bounded speculative handoff candidate (2026-12-16)

- Final host report: no remaining live sockets or matching FFmpeg workers;
  VDR, daemon and Backend-Agent all active. Two-browser-session STOP and
  cleanup PASS; no need to repeat the old same-channel A/B.
- Provider candidate [8ed20f0](https://github.com/hotzenplotz5/vdr-plugin-zapcache/commit/8ed20f0455631e58a9cb21bef1f2c6a5e4d18367):
  optional versioned ZapCache-Yield-v1.0; one bounded 500 ms request from
  a non-main thread, provider-owned main-thread removal of speculative
  neighbour receiver(s) only, outside its cache lock. Skip local/primary,
  replay/CAM/occupied device, different priority, armed splice and live/
  entered receiver. A 700 ms prepare hold prevents immediate reacquisition
  during handoff; no global disable or inactivity-setting change. No caller
  pointer retained; expired pending requests canceled, in-flight release
  may finish after timeout but affects only speculative provider ownership.
- Consumer attempts existing normal sharing/free-device selection first.
  On failure nominate at most one compatible different-mux nonlocal device
  held at MINPRIORITY. The optional provider call is outside LOCK_CHANNELS_READ;
  on acknowledged release resolve channel and repeat full native attach
  checks once; never force-detach or increase priority. Do not retry if
  any native AttachReceiver was already attempted, to avoid stale TS or
  retry after preemption. Missing/declining
  provider/timeout remains safe failure. Native LocalView unchanged.
- Existing provider Catch2 tests extended for request expiry, dispatch,
  refusal and stop; existing SuiteBridge background receiver test extended
  for protected devices, no-op nomination, missing provider and revalidation.
  Existing paired workflow pins the exact provider candidate, compares
  header, builds both plugins; package job now uses exact checked-out Suite
  source and unique playback2 versions with source manifest, not old packages.
  Exact final consumer 9b9809309b52d53d38cc255b068ccfb3a538bffa +
  provider 8ed20f0455631e58a9cb21bef1f2c6a5e4d18367: CI run
  [49803469508](https://github.com/hotzenplotz5/vdr-suite/actions/runs/49803469508)
  completed 3/3 PASS (core regressions, paired VDR 2.8.4 build/tests,
  Resolute plugin-only Debian packages). Package artifact 17004357084,
  playback-network-resolute-vdr-284, available at inspection. No runtime
  installation/restart yet. Existing 25p/50p run exited successfully,
  but bounded search for cadence-named JSON/log files returned no matches;
  inspect original shell history/redirection before considering another run.
  Remaining real tests: warm matching snapshot and incompatible-mux
  yield, local channel/recording protection, release after STOP.


### VAAPI.5 / VAAPI.8 — installed speculative tuner yield hardware PASS (2026-12-16)

- Exact installed versions confirmed at 16:14:
  SuiteBridge 0.14.1-1~exp2+playback.91d794d.2.9b98093 and
  ZapCache 0.0.1+git20261215-007500b-0yavdr0~resolute+playback2.8ed20f0.
  Staging /var/tmp/vaapi8-yield.Rx83Tm, checksums and source manifest PASS,
  prior rollback packages retained in /var/tmp/vaapi8.oVQyVU/network.
  APT simulation two upgrades only. VDR PID 6728; all three services active.
  Installed daemon SHA256 remains
  c192e163b3e21c63fd7939abeaac9f01c2d8934bfaa66c6543b50f6434b297a8
  (91d794d), no new core deployment or build.
- 16:14:53 local channel 5, 16:14:55 channel 4 NDR HD; 16:14:56
  ZapCache channel 3 arte HD on device 1, STAT 16:15:00 135 frames.
  16:15:11 provider log yielded speculative receiver on device 1,
  SuiteBridge event=zapcache-yield lease=pl_9094610d56afdf83f77d7d6715dbf1fa,
  then event=open for C-1-1051-10301 in same second. Explicit close
  16:15:14. Positive real hardware proof of automatic provider-owned
  handoff on a different mux, before the existing idle timeout.
  First TS 100 ms, first probe 565 ms, probe work 287 ms, total probe
  853 ms, provider open 477 ms, provision 1464 ms, HTTP writer 28 ms,
  phase sum 1492 ms, H.264 720p progressive copy.
- Subsequent ZDFinfo HD C-1-1079-11170 opened 16:15:25, first TS
  341 ms, probe 775 ms, provider open 93 ms, provision 879 ms,
  HTTP writer 666 ms, phase sum 1545 ms, copy. No yield required
  for this second lease (cache had already yielded). Compared with
  baseline ZDFinfo phase sum 2166 ms, one sample ~29% lower, not
  a statistical performance claim or first visible picture timing.
  Local CHAN at 16:15:30 remained 4 NDR HD. First lease closed;
  second lease pl_3e3fd253b8d503eafd6f39d63e32afa4 still LISTEN/ESTAB
  at readback, not a leak or STOP evidence for that lease.
- Hardware acceptance: speculative-yield path PASS for observed
  different-mux request, local channel unchanged, first lease closed.
  Warm matching network snapshot acceptance remains open, as does
  real simultaneous recording protection and second lease cleanup.
  No need to reinstall these plugins or repeat the yield test.
  Native 50 s release unchanged. Do not equate yield with snapshot hit.


### VAAPI.5 / VAAPI.8 — real warm network snapshot PASS (2026-12-16)

- Local NDR HD channel 4, ZapCache arte HD channel 3 on device 1
  at 16:17:12, STAT 16:17:16 with 129 frames. Independent browser
  lease pl_4407a614c0c81b006815830aa054725f opened 16:17:31 for
  C-61441-10014-10302. Same-second event=zapcache-prefix bytes=276172
  (1469 whole 188-byte TS packets) is the explicit accepted snapshot
  splice evidence, not merely a pre-tuned device or native splice.
  No yield for matching mux. Close 16:17:39; local CHAN at 16:17:41
  still 4; no remaining live sockets. Warm network snapshot and
  matching-mux sharing, local channel preservation and STOP PASS.
- Session ms_96f022cb83370e1f4382a70e8e8e6fd8: first TS 40 ms,
  first probe 40 ms, probe work 185 ms, sample 204920 bytes, one
  attempt, codec probe 226 ms, provider open 3 ms, provision 238 ms,
  first HTTP writer 695 ms (28 bytes), phase sum 933 ms; H.264
  720p progressive copy. Compare cold arte HD 13:25:25: first TS
  281 ms, probe 725 ms, provision 744 ms, writer 449 ms, sum 1193 ms.
  Single same-channel comparison: first TS ~86%, probe ~69%,
  provision ~68%, combined phase sum ~22% lower. Different
  broadcaster GOP/arrival and runtime conditions; no statistical
  or optical first-picture claim. Installed core unchanged 91d794d.
- Both optional network paths now have positive real hardware evidence:
  matching-mux snapshot and different-mux speculative yield. Do not
  repeat these just to confirm the log again. No builds/restarts needed.
  Remaining VAAPI.5/8 acceptance: concurrent active recording protection,
  multiple streams where tuner/mux permits, client playback timing and
  broader hardware/format tests. Late codec-probe candidate 07266cf
  still not deployed; cadence comparison output still missing.


### VAAPI.5 / VAAPI.8 — recording protection hardware PASS and readable Web error (2026-12-16)

- Ten native sync samples 16:16:28–16:20:45 after the paired plugin
  update: d=-3.8..-4.0 ms, latency estimate 38–39 ms, zero miss/drop/
  skip/aq, all three services active. Two DVB frontends, initially
  no timers. No observed native playback regression in this sample.
- Controlled local NDR HD / arte HD test recording:
  timer 1 VAAPI8_TEST_20261216_162138 started 16:21:38–39, recording
  flag 9 at 16:21:40 and 16:22:22. ZDFinfo HD independent OPEN was
  rejected at 16:22:00 (background-receiver) with both muxes occupied;
  arte HD shared the recording mux, lease opened 16:22:11, closed
  16:22:19. Local CHAN 4 preserved, zero remaining live sockets.
  Positive real protection/share/STOP evidence while recording active.
  Final operator readback: 16:25:00 timer 1 finished with 0 errors,
  normal stop, .timer removed, after hook executed and timer deleted.
  00001.ts 170405080 bytes, index 80032 bytes, info 984 bytes.
  LSTT at 16:28:01 returned 550 No timers defined. Native recording
  completion and VDR error count PASS; no full TS decode validation
  or physical picture/audio claim. Markad stop reported not found
  in recording list; separate plugin issue, no recording error reported.
  Keep the named test recording; do not delete user media or unrelated timers.
  Separate tvscraper database-locked errors (four, 16:21:41–44)
  during recording metadata update, recovered on next update; not
  a Live OPEN failure and not part of this Web patch.
- User requested readable tuner-unavailable feedback. Existing
  live-tv-view.js synchronous error mapping was bypassed by the
  asynchronous createLivePanel terminal error path in session-frontend-sync.
  Translate receiver-unavailable and independent-unsupported there;
  retain explicit encrypted-channel distinction. On a tuner rejection,
  immediate neutral message plus optional existing authorized
  fetchClientTimers live read scoped to the same backend. A positive
  recording flag may confirm at least one active recording, not assert
  which tuner is occupied or name a recording. Missing/denied/failed
  read leaves neutral advice. No extra session, timer mutation, retry,
  polling or new backend route; late status cannot overwrite a retry
  or destroyed player. Diagnostic reason retained in browser console.
  Existing test_live_tv_playback.js covers the actual asynchronous
  error, same-backend read, flag, permission failure, encryption,
  unsupported mode and stale hint. Exact CI run 49832849046 on
  548cc16f4e7362f509d52526bad249804673889c completed 3/3 PASS.
  Operator deployment readback: baseline bundle reproduced byte for byte
  from 91d794d; candidate composed using existing Makefile targets in
  /var/tmp/vaapi8-web.cnmPLP/new-runtime, only playback bundle and
  service-worker.js differed in staging. PWA_STATIC_SHELL_RELEASE=PASS
  before and after deployment; WEBFRONTEND_INSTALL=PASS. Core SHA256
  c192e163b3e21c63fd7939abeaac9f01c2d8934bfaa66c6543b50f6434b297a8
  unchanged; all three services active; no core build or restart.
  Rollback files retained in /var/tmp/vaapi8-web.cnmPLP/rollback.
  Existing production permissions must not be changed without explicit
  prior operator approval. Makefile modes applied only to new staging
  artifacts; production replacement prepared via metadata-preserving
  copies. Operator read-only comparison confirmed UID=0 GID=0 mode=644
  and identical ACLs on both files against rollback (all PASS).
  Browser screenshots confirmed neutral tuner-unavailable text in Home
  and channel player, no raw reason code. Recording-specific hint has
  automated coverage; physical browser recording hint not yet confirmed.
  No daemon or plugin change required. Existing cadence result exit 0
  is known, but measurement JSON has not been recovered.

### VAAPI.8 — concurrent independent streams hardware PASS (2026-12-16)

- Operator confirmed simultaneous arte HD and NDR FS HH HD browser
  playback; local channel 4 NDR preserved. NDR lease
  pl_4c798f31573b5671bdc1b641fc990790 open 17:14:11, arte lease
  pl_30e9bdce953b1f51146b4720696cbc23 open 17:15:54. Two LISTEN
  and two ESTAB sockets and two ffmpeg processes (15.8/15.9 percent
  CPU, 0.8 percent memory each). Arte closed 17:16:12; NDR
  socket remained connected, then closed 17:16:22. At 17:16:30 local
  CHAN 4, zero live sockets, three services active. VDR PID 10920
  differs from earlier 6728; cause not established, do not claim
  uninterrupted service since earlier acceptance.
- All five observed live sessions selected H264 720p progressive
  video copy. Latest NDR/arte provision 812/1140 ms; first HTTP
  writer 761/424 ms, 28 byte header, not first rendered frame.
  Earlier 17:07:50/56 policy_plan_ms 1966/1558 vs later 2/2/39 ms.
  Source review confirms this interval spans applyLive, diagnostic
  logging, providerRuntime.current (repository reads, provider
  capability discovery and ownership/fence verification) and command
  construction. Copy returns early in MediaTranscodePolicy::applyImpl;
  no evidence that GPU or policy computation caused the delays.
  Historical logs: agent lease renewal 4774840 us, health observation
  533141 us, heartbeat total 5458172 us at 17:07:56–57; concurrent EPG
  metadata and successful live capability operations. No
  BACKEND_AGENT_RENEW_LEASE_SLOW today (diagnostic present in deployed
  91d794d source), so a database transaction lock is not established.
  Add request-local numeric subphase telemetry to the existing
  live_startup line: policy application, probe logging, provider fence,
  agent lookup, observation cursor, channel facts, capability discovery,
  ownership, authority and final command construction. Retain the old
  aggregate field and all authority checks; no changes to encoder,
  transport or database semantics. Regression injects discovery delay,
  checks failure remains rejected and verifies all successful log fields.
  Include in next Core candidate with already integrated late-probe fix;
  focused CI 49845490641 for 131ac2f PASS (all three jobs); runtime deployment pending. No new baseline rebuild
  or production permission changes.


### VAAPI.9 — ZapCache upstream preparation (2026-12-16)

- Upstream rellla/vdr-plugin-zapcache main remains d0cc5c4, no open PRs at review. Existing work/playback-quality now 49ee524e4adde0daf84cce4887f795f5593c9356, five commits ahead, zero behind, ten changed files versus upstream. Runtime/test source identical to hardware-accepted 8ed20f0; only README and restoration of three upstream workflow files differ from that tested commit. No new branch or force push. Combined review covers optional non-consuming snapshot and bounded speculative tuner handoff. Paired VDR 2.8.4 CI 49803469508 PASS and hardware evidence above; no Streamdev integration claimed. Upstream PR submission attempted after operator approval, GitHub integration returned HTTP 403 (Resource not accessible by integration). Operator subsequently submitted [upstream PR #6](https://github.com/rellla/vdr-plugin-zapcache/pull/6); GitHub confirms open, non-draft, target main, exact head 49ee524e. Await upstream review; no changes to the PR branch without operator approval. Installed package and pinned paired test source remain 8ed20f0.


### VAAPI.9 — isolated DRM recovery upstream candidate (2026-12-16)

- Operator authorized new branch upstream/drm-recovery in hotzenplotz5/vdr-plugin-vaapivideo only. Head 029c03c4c84dea1f285c0a2526fb10f66f76707d is one commit directly on dnehring7 main 5201520841b16481ac3c17c911e63ea3e24e1089, exactly src/display.cpp, src/display.h and tests/display-recovery-contract.py. All original recovery hunks applied with unique exact context. PR #3 has no file overlap; all recovery hunks also apply with exact context to PR #4's head, without changing either PR. Original ad3d9d6 CI 49652105853 PASS and installed hardware baseline stable; isolated head static contract checks PASS, separate compile/runtime drift recovery NOT_VERIFIED. Upstream workflow only builds/releases tags; not triggered or modified. Local isolated test retrieval unavailable (DNS failure in execution environment). Attempted upstream PR creation; integration HTTP 403. Operator subsequently opened [upstream PR #5](https://github.com/dnehring7/vdr-plugin-vaapivideo/pull/5); verified open, non-draft, target main and exact head 029c03c4c84dea1f285c0a2526fb10f66f76707d. PRs #3/#4 remain open at their unchanged heads. Await maintainer review. Existing fork main, work/playback-quality and upstream PR branches remain unchanged.


## Ordered workstream

| Phase | Deliverable / observable result | Status |
| --- | --- | --- |
| VAAPI.0 | Complete current source inventory, actual dependencies, existing test and calibration inventory, actual output paths and known hardware evidence; identify proven gaps without duplicating working features. | Initial inventory above; detailed decoder, cache, Streamdev/ZapCache and client composition audit open |
| VAAPI.1 | Concrete reuse/owner decisions and comparison/acceptance matrix; identify necessary external interface changes and license implications. | Open |
| VAAPI.2 | Native photo quality and format extensions in existing Image Next path; optional output collaboration evaluated. | Native provider and consumer exact-head CI PASS; paired ABI 2.8.4 raw/template package preparation and Image Next package PASS; local paired install/TV, ICC/JXL open |
| VAAPI.3 | Fullscreen Web photo quality separately from gallery thumbnail budget; real visual and performance evidence. | HEIF display derivative and API/UI wired; targeted CI and visual/performance acceptance open |
| VAAPI.4 | Existing media pipeline: 50p and profile-aware fallback, timestamp and startup correctness, HDR policy, measured impact. | Read-only 25p/50p comparison implemented; CI and GPU evidence open |
| VAAPI.5 | Evaluate network ZapCache viability; integrate only with established provider/receiver ownership. | Source integrated; paired speculative-yield CI and Resolute packages PASS; baseline tuner conflict A/B and STOP PASS; installed speculative yield, warm matching snapshot and concurrent recording protection hardware PASS; recording completed with 0 VDR errors; two independent browser streams and separate STOP hardware PASS; broader format/client acceptance open |
| VAAPI.6 | MP3 decoder/precision/resampling improvements without loss of Gapless, ReplayGain or existing catalog. | Current source and package CI PASS; APE/WMA Pro/Lossless fixture and physical HDMI open |
| VAAPI.7 | Required client changes in existing Samsung AVPlay, VIDAA and SuiteOSD lifecycles; Web parity. | Samsung direct AVPlay 245/245 PASS; VIDAA MSE cleanup/timing 619/619 PASS; SuiteOSD ABI unchanged (14/14 baseline PASS); Web transport fix committed; Streamdev server patch and real hardware open |
| VAAPI.8 | Cumulative focused source, CI/package and real device A/B acceptance, including concurrent recordings, Home navigation, HbbTV and release of resources. | Native packages, DRM recovery install and Core/Web/Agent/gallery/HEIF deployment identity PASS; native decode samples PASS; VIDAA deployment PASS; Samsung update and real functional A/B open |
| VAAPI.9 | Review upstreamable isolated changes and compatibility with #3/#4; maintain small fork. | ZapCache upstream PR #6 and vaapivideo DRM recovery PR #5 open; existing vaapivideo PRs #3/#4 unchanged |

Next executable investigation: correlate retained network startup diagnostics,
then choose the measured smallest startup-path change and compare against the
installed baseline. Review the already generated cadence JSON, measure real
network ZapCache and native switching independently, and continue the remaining
hardware acceptance. Reuse existing profiles, owners and test commands; the
already verified native packages and Core runtime do not require reinstallation.
No product change or runtime restriction in this documentation-only review.

### PIP.2 — Native TV picture-in-picture remote control (01.01.2027)

- Native VAAPIVideo 1.14.0 on yaVDR: the operator's SVDRP log showed
  `h264 1280x720 hardware` on DVB device 2, first frame after 490 ms,
  480x270 window and a clean close. Visual acceptance remains open.
  SuiteOSD PIP.1 source: [320c15f](https://github.com/hotzenplotz5/vdr-plugin-suiteosd/commit/320c15f4d88a463dc9296c7b32606ef21d807787).
- Existing Web remote dialog, separate from browser-local Picture-in-Picture:
  native PiP status, on/off, next/previous, corner, swap, show (may end replay),
  and selected native channel ID or number. Existing browser session/CSRF,
  backend-scoped remote.control grant, RemoteAction owner and configured
  backend's existing SVDRP transport; only typed VAAPIVideo PIP commands.
  No generic command interface, new grant, tuner, player, daemon service,
  persistence or periodic polling. Without a configured native transport or
  plugin, only the PiP operation reports unavailable; independent remote
  controls stay unchanged. Native status is authoritative at command response,
  explicit status, opening and SSE reconnect/resync; no invented event for a
  spontaneous tuner-driven PiP close. Show the last confirmed status, including
  "none yet" before the first decoded frame.
- Browser-local PiP already exists in the common player and remains independent.
  Kodi/Plex/native remote competitor PiP behavior not verified; no second player
  or speculative client capability. Native TV display and browser video remain
  separate targets.
- Acceptance: Web dialog -> exact selected backend remote API -> native SVDRP
  command -> 900 state or reported failure (550/unavailable/timeout);
  no free tuner, invalid channel, older plugin, disconnected/readonly backend,
  close/reopen and backend switch. No automatic retry of mutations. Focused
  production route, fake-SVDRP socket and Web DOM regression PASS locally.
  yaVDR operator evidence (01.01.2027): sealed daemon f08f30890 installed
  with verified SQLite backup and matching staged frontend, no rebuild or
  VDR restart. Authenticated mobile screenshots confirmed status, enable,
  independent next-channel selection (arte -> NDR), swap (NDR main / arte
  PiP) and disable. Corner change, previous, show, direct channel selection
  and TV visual acceptance not yet proven on the real host.
  PIP.3 (controls during native video/recordings from SuiteOSD) remains open.

- PIP.2 mobile UX follow-up: collapsed-by-default native PiP disclosure,
  single on/off action reflecting confirmed state, full German status
  (channel, corner, decode information), four-corner indicator driven by
  native readback and existing cycle action. Channel picker lazily reuses
  the selected backend's existing compact catalog; manual ID/number remains
  available, including catalog failure. No new transport, polling, API,
  permission, daemon build or service restart. Targeted remote DOM contract
  exercises disclosure, lazy catalog, selected channel, on/off, corner
  rendering, pending decoder and manual fallback. New layout's actual
  mobile/TV visual acceptance remains open.
