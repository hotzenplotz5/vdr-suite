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

## Ordered workstream

| Phase | Deliverable / observable result | Status |
| --- | --- | --- |
| VAAPI.0 | Complete current source inventory, actual dependencies, existing test and calibration inventory, actual output paths and known hardware evidence; identify proven gaps without duplicating working features. | Initial inventory above; detailed decoder, cache, Streamdev/ZapCache and client composition audit open |
| VAAPI.1 | Concrete reuse/owner decisions and comparison/acceptance matrix; identify necessary external interface changes and license implications. | Open |
| VAAPI.2 | Native photo quality and format extensions in existing Image Next path; optional output collaboration evaluated. | Open |
| VAAPI.3 | Fullscreen Web photo quality separately from gallery thumbnail budget; real visual and performance evidence. | Open |
| VAAPI.4 | Existing media pipeline: 50p and profile-aware fallback, timestamp and startup correctness, HDR policy, measured impact. | Open |
| VAAPI.5 | Evaluate network ZapCache viability; integrate only with established provider/receiver ownership. | Open |
| VAAPI.6 | MP3 decoder/precision/resampling improvements without loss of Gapless, ReplayGain or existing catalog. | Open |
| VAAPI.7 | Required client changes in existing Samsung AVPlay, VIDAA and SuiteOSD lifecycles; Web parity. | Open |
| VAAPI.8 | Cumulative focused source, CI/package and real device A/B acceptance, including concurrent recordings, Home navigation, HbbTV and release of resources. | Open |
| VAAPI.9 | Review upstreamable isolated changes and compatibility with #3/#4; maintain small fork. | Open |

Next executable investigation: locate existing fullscreen HEIF response and
helper output limit, production cache/profile routing and tests; then compare
the existing native decoder and current Streamdev/ZapCache interfaces with
immutable upstream sources. Record actual test commands before code changes.
No product change, rebuild, deployment, new runtime restriction or CI wait
is needed for this documentation-only kickoff.
