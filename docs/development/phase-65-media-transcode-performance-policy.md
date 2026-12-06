# Phase 65.C — Media Transcode Backend Policy and Output Settings

Status: **Accepted and closed as the second/final bounded block of Phase-65.C delivery-performance/output-policy work.**

Binding architecture: ADR-0046, ADR-0053 and ADR-0055.

## Purpose

Recording and Live playback must choose a server-side video transformation that
is browser-compatible **and** sustainable in real time. Codec or pixel-format
compatibility alone is not enough: decode cost, deinterlacing, scaling and
high-resolution encode cost can change the server workload substantially.

The server does not infer capability from CPU/GPU model names. Virtualization,
clocking, thermal limits, concurrent work, drivers and encoder/library versions
make that unreliable. VDR-Suite uses typed workloads plus measured throughput.

This Phase-65.C block also owns the backend-scoped operator/output settings that
select the media-transcode backend for **new** MediaSessions. It continues the
same bounded 65.C delivery/performance scope that first introduced the completed-
Recording progressive fast path in PR #206. It does not retarget an active worker
and does not expose arbitrary FFmpeg arguments or raw hardware paths to the
browser.

The old roadmap's separate `65.D - Compatibility escalation` planning block was
not started independently; its demonstrated transcode/hardware-policy work was
absorbed into this accepted 65.C continuation.

## Session-stable decision

The encoder policy is resolved once for every new MediaSession, before its FFmpeg
worker starts. The selected encoder backend, hardware device and software preset
remain stable for the complete session. Changing a backend setting does not
retarget a running Recording or Live worker.

This preserves stream continuity and keeps browser transport independent of
later operator changes.

## Backend-scoped managed selection

The backend-scoped managed encoder setting exposes exactly three values:

- `auto`
- `software`
- `vaapi`

Configuration precedence is deterministic:

```text
backend-scoped managed setting
  -> VDR_SUITE_MEDIA_VIDEO_ENCODER deployment environment
  -> built-in auto
```

The managed setting is persisted in the VDR-Suite SQLite database by `backend_id`.
Clearing it does not write an implicit `auto`; it returns control to the deployment
value. The Web UI therefore also offers a distinct **Deployment default** choice.

The authenticated settings resource is:

```text
GET  /api/backends/<backendId>/settings/media-transcode
POST /api/backends/<backendId>/settings/media-transcode
```

The read model is intentionally sanitized. It exposes the effective mode,
configuration source, calibration presence, real-time threshold and typed VAAPI
eligibility diagnostics. It does not expose a DRM path, process environment,
raw FFmpeg command or arbitrary encoder parameters.

The POST body accepts only the typed managed mode or `clearManagedOverride` plus
the normal backend/operation identifiers. Browser mutations use the existing
CSRF and accountability boundary. Backend scope comes from the route, not from
a caller-controlled body value. Separate permissions own read and modify access:

```text
backend.settings.media-transcode.read
backend.settings.media-transcode.modify
```

A persistence/readback failure is fail-closed. A required transcode must not
silently fall back to a different deployment policy because the managed setting
could not be resolved.

## Workloads

The current policy distinguishes:

- `standard`: ordinary video fallback/transcode at HD-or-lower source size;
- `deinterlace`: interlaced source video transformed to progressive output;
- `uhd-source`: source video larger than 1920x1080 and transformed to the client
  target size.

The presentation selector classifies the workload. The transcode policy chooses
the encoder implementation.

## Encoder mode semantics

### `auto`

`auto` is strict. A required video transcode starts only if an implemented
encoder backend has valid calibration evidence for the requested workload and
reaches at least **1.25x** measured real-time throughput.

Current automatic candidates are:

1. eligible measured VAAPI for a transformation implemented by the VAAPI path;
2. measured x264 preset meeting the same threshold.

If no candidate meets the contract, the presentation is unavailable. Auto never
starts a known-underpowered video worker and hopes browser buffering will hide
it.

### `software`

`software` explicitly selects the existing x264 implementation. The separate
x264 preset policy still applies. This operator mode may therefore use the typed
software-preset fallback when calibration does not select a preset:

- `deinterlace` -> `superfast`
- `standard` -> `veryfast`
- `uhd-source` -> `veryfast`

That preset fallback is **not** evidence that software is eligible for encoder
mode `auto`; it is an explicit forced-software behavior.

### `vaapi`

`vaapi` explicitly requests the implemented hardware path. It may override only
the 1.25x performance threshold. It never overrides a hard capability boundary:
if the render node is unavailable or the requested transformation is not
implemented by the VAAPI command path, the session fails closed. There is no
silent x264 fallback.

## Software x264 presets

Supported software presets are:

- `superfast`
- `veryfast`
- `faster`
- `fast`

The x264 preset mode defaults to `auto`. When trusted measured samples exist it
chooses the slowest/highest-compression preset that still reaches at least
**1.25x** for the workload. The quality-order search is:

1. `fast`
2. `faster`
3. `veryfast`
4. `superfast`

Operator controls remain separate from encoder-backend selection:

```text
VDR_SUITE_MEDIA_X264_PRESET
VDR_SUITE_MEDIA_X264_STANDARD_PRESET
VDR_SUITE_MEDIA_X264_DEINTERLACE_PRESET
VDR_SUITE_MEDIA_X264_UHD_PRESET
```

## VAAPI backend

Phase 65.C implements VAAPI as the first hardware video backend. The current
command implementation is intentionally narrower than the type system: it owns
progressive H.264 output transformations with explicit positive dimensions and
does not claim the current deinterlace path.

A selected VAAPI session uses one trusted DRM render node and carries it as one
argv value. The implementation uses the hardware decode/filter/encode path and
H.264 VAAPI output while preserving the selected delivery profile contract.

The default private device is:

```text
/dev/dri/renderD128
```

An operator may override it with:

```text
VDR_SUITE_MEDIA_VAAPI_DEVICE=/dev/dri/renderD128
```

The settings API/Web UI never accepts or returns that path. Device values remain
an operator/deployment concern and are restricted to `/dev/dri/` by policy.

QSV and NVENC remain represented by the typed backend enum but are not selectable
by this Phase-65 implementation. Calibration entries for them cannot make them
runtime candidates. VDPAU is not introduced.

## Bounded Live-TV VAAPI deinterlacing (LIVE-PERF.2)

The existing one-consumer bounded socket prefix probe can now positively
identify native-size 1920x1080 8-bit SDR interlaced H.264. Only this live
transformation is eligible for the new VAAPI command path. The proven
progressive copy route retains priority; unknown scan types, MPEG-2, HEVC,
unsupported source formats and client size limits do not claim new hardware
eligibility. HbbTV and Recording command paths are unchanged.

The exact hardware path preserves native dimensions, uses
`deinterlace_vaapi=mode=default:rate=frame:auto=1,scale_vaapi=format=nv12`,
`h264_vaapi -qp 22 -bf 0` and the existing AAC stereo/fMP4 contract.
It retains the existing bounded read timeout, one provider connection and
normal worker cleanup. Software auto fallback remains subject to existing
policy and calibration; forced VAAPI still fails closed for unsupported
transformations. A worker failure after consuming a live socket is not a
transparent in-session software retry.

On the J5005 yaVDR reference, a 20-media-second real 1080i H.264/AC3
sample yielded 499 progressive frames at 25 fps plus AAC, 5.91x throughput
(3.38 seconds elapsed). This is offline hardware-path evidence, not yet
continuous live-session or concurrent-output-device acceptance.

Targeted calibration reuses the existing v4 profile and updates only the
`deinterlace.vaapi` sample for the same render device. It performs no video
software encoding or generated fixture work, and verifies progressive H.264
plus stereo AAC output and sample duration before atomically updating the
profile. The existing UHD and software measurements are preserved.

```bash
python3 tools/vdr_suite_media_calibrate.py \
  --live-deinterlace-source /path/to/real-1080i-h264-recording.rec \
  --real-seconds 20 --real-start 15
```

This enables automatic selection only for new eligible live sessions with
measured throughput at least 1.25x and an available calibrated render node.
Do not globally force VAAPI merely to enable this path. Real browser and
Device playback acceptance remains separate.

## Calibration

The installed operator tool is:

```text
vdr-suite-media-calibrate
```

Calibration is an explicit operator action and is never run during daemon startup
or playback. Run it outside active playback in a representative server state.

Measurements include source decode, the selected workload transform and encode.
For a real Recording reference they also include the normal AAC stereo fallback
when an audio stream is present.

Generated compressed fixtures use the short `--seconds` duration. Real Recording
references use `--real-seconds`, defaulting to **30 media seconds**, and skip
**15 seconds** of Recording pre-roll by default before the timed sample. Playback
itself is unaffected by this calibration-only pre-roll.

Representative sources can be supplied directly:

```bash
sudo vdr-suite-media-calibrate \
  --deinterlace-source '/srv/vdr/video.00/SciFi/Der_Wüstenplanet/2015-12-11.18.41.5-0.rec' \
  --uhd-source '/srv/vdr/video.00/Drama/A_Star_Is_Born/2026-04-21.19.16.1-0.rec'
```

A source argument may be a media file or VDR `.rec` directory; for a Recording
directory the first five-digit `.ts` segment is used.

Relevant controls include:

```text
--standard-source
--deinterlace-source
--uhd-source
--real-seconds 30
--real-start 15
--vaapi-device /dev/dri/renderD128
--no-vaapi
```

When VAAPI is enabled, the selected render node exists and FFmpeg exposes
`h264_vaapi`, the calibrator additionally benchmarks the supported VAAPI path.
A failed hardware probe does not discard completed software measurements.

The profile is written to:

```text
/var/lib/vdr-suite/media-transcode-performance.conf
```

Example version-4 schema:

```text
version=4
# deinterlace.source=real:/path/to/interlaced.rec/00001.ts
deinterlace.superfast=1.600
deinterlace.veryfast=1.300
deinterlace.faster=1.100
deinterlace.fast=0.900
# uhd-source.source=real:/path/to/uhd.rec/00001.ts
uhd-source.superfast=0.700
uhd-source.veryfast=0.600
uhd-source.faster=0.500
uhd-source.fast=0.400
uhd-source.vaapi=2.500
vaapi.device=/dev/dri/renderD128
```

Profile compatibility is:

- **version 3**: sustained software measurements;
- **version 4**: the same software schema plus optional hardware-backend samples
  and `vaapi.device`;
- **versions 1 and 2**: intentionally rejected because their source-cost/startup
  sampling contracts are not trustworthy enough for the current policy.

The deployment profile path can be overridden with:

```text
VDR_SUITE_MEDIA_TRANSCODE_PROFILE
```

Arbitrary FFmpeg arguments are never accepted through any of these settings.

## Deployment encoder default

The deployment-level backend default is:

```text
VDR_SUITE_MEDIA_VIDEO_ENCODER=auto
```

Accepted values are exactly:

```text
auto
software
vaapi
```

A backend-scoped Web/API selection has precedence for new sessions. Clearing it
restores this deployment value. Running sessions are never mutated in place.

## Real yaVDR evidence — interlaced HD

The Phase-65 interlaced Recording acceptance case
`/SciFi/Der_Wüstenplanet/2015-12-11.18.41.5-0.rec` established the sustained
software threshold. Earlier sustained measurements for the required 1080i ->
1080p25 browser transform included:

- x264 `veryfast`: `0.992x`;
- x264 `superfast`: `1.54x`.

The final version-4 profile used during the accepted Phase-65.C runtime gate had
newer measured values in which `veryfast` exceeded the 1.25x threshold. Auto
therefore selected `veryfast` as the highest-quality measured preset meeting the
current threshold, while preserving `bwdif` for the interlaced workload.

## Real yaVDR evidence — UHD HEVC Main10

`/Drama/A_Star_Is_Born/2026-04-21.19.16.1-0.rec` exposed the unsafe UHD software
fallback. Earlier sustained measurements showed that tested x264 variants could
not sustain real time while VAAPI had substantial headroom. The accepted
Phase-65.C output-policy run again selected the real VAAPI path for UHD and
sustained playback far beyond the previous approximately 32-second HTTP cutoff.

The actual worker used hardware VAAPI decode/filter/encode with `h264_vaapi` and
`scale_vaapi`, and no silent x264 fallback was observed. The stream remained
stable without the previous Broken Pipe / mux / trailer / close-file failure.

This evidence is why automatic encoder selection requires measured real-time
headroom and why calibrated VAAPI is permitted only where its hard transformation
contract is implemented.

## Accepted Phase-65.C output-policy closeout evidence

PR #208 completed the second/final bounded block of Phase-65.C on the exact
accepted candidate:

```text
accepted_65c_output_policy_candidate=85478311b9af6c027a25980272a2acde551e5508
source_ci_workflow=VDR-Suite CI
source_ci_run_number=7976
source_ci_run_id=32415860281
source_ci_result=PASS
merge_pr=208
merge_commit=8716bbe9f1ab8ebd4cdf597d620419ef0fcf098a
```

Real yaVDR acceptance established all of the following on the production
VDR/SuiteBridge/media path:

- Auto UHD Recording selected VAAPI and sustained long playback without the prior Broken Pipe cutoff;
- Auto interlaced HD selected `libx264 -preset veryfast` plus `bwdif` from valid calibration evidence;
- backend-scoped Software selection survived page reload and daemon restart;
- forced Software Recording and Live paths used x264 rather than VAAPI;
- changing the backend setting did not retarget an already active worker;
- forced VAAPI UHD used `h264_vaapi` with no x264 fallback;
- forced VAAPI Live failed closed because the current Live deinterlace transform is unsupported by the VAAPI command path;
- the failed Live MediaSession persisted `state=failed` with terminal reason `forced_vaapi_transformation_unsupported` and started no FFmpeg fallback worker;
- switching the same Live path to forced Software restored playback with x264 + `bwdif`;
- returning to Auto restored the calibrated x264 Live path;
- the daemon remained active throughout the acceptance sequence.

With the earlier PR #206 startup/progressive block and this PR #208 output-policy
block both accepted, Phase 65.C is closed for its bounded delivery-performance and
output-settings scope. The next planned Phase-65 vertical is 65.D Client playback
abstraction; Phase 66 is not started by this closeout.

## LIVE-PERF.3 — adaptive startup codec evidence

Real yaVDR sampling on 2026-12-05 showed both Copy and software fallback for
repeated Das Erste HD/ZDF HD sessions. The reason for individual fallback
sessions was not recorded. A local Unix socket experiment with 188-byte writes
and the default sender buffer filled at about 52 KiB, well below the previous
192 KiB early-probe threshold; this is not a measurement of the actual VDR socket.
The Live-only probe now shares the original aggregate 2100 ms budget between
arrival (up to 1400 ms), an early settled prefix and at most two ffprobe runs.
Retry requires growth in the non-consuming TS prefix, including one immediate
re-peek after an inconclusive subprocess; known MPEG-2/HEVC metadata stops
probing. The previous per-process 1500 ms allowance is retained within the
aggregate budget. Positive H.264 copy/1080i VAAPI eligibility, client
limits and the calibrated policy are unchanged. HbbTV retains its original
probe timing. There is no channel cache, second consumer, extra provider open,
new worker thread or encoding test on the target. Existing live runtime tests
exercise delayed PSI/video arrival with the fixed TS fixtures and verify
byte-exact worker delivery and one connection. The daemon logs bounded
`live_codec_probe` evidence, attempts, sample size and elapsed time per session.
Real repeated channel-start acceptance is pending.

## LIVE-PERF.4 — calibrated MPEG-2 SD Live VAAPI

Host reference on 2026-12-06: The Village, native MPEG-2 Main@Main 720x576i,
SAR 64:45 / DAR 16:9, MP2 audio. The explicit 20-second VAAPI transform
returned H.264 progressive 720x576 at 25 fps, unchanged SAR/DAR, stereo AAC,
20.021 s duration, FFmpeg exit 0, speed 13.2x (offline, not concurrent live
capacity). Only the proven Main@Main 8-bit SDR interlaced 720x576 source
class is added. No upscaling or changed aspect ratio, existing native
VAAPI command is reused. Auto requires the independent v4 profile key
`live-mpeg2-sd.vaapi` on the same render device and the existing 1.25x
threshold; missing/slow SD evidence uses existing software selection.
Explicit Software and forced VAAPI behavior are unchanged. H.264 eligibility,
recordings, HbbTV and UHD policy are unchanged. The explicit
`--live-mpeg2-sd-source` calibration preserves existing samples and verifies
native resolution, progressive H.264/AAC, duration and aspect ratio.
Real Live-TV acceptance and CPU/load comparison remain pending.

## LIVE-PERF.4b — native format evidence and calibration

The live socket probe now reads codec, profile, level, geometry, scan type,
pixel format, transfer, frame rate and sample/display aspect ratio independently
from the encoder choice. The existing native H.264 copy path is unchanged.
For the implemented interlaced SDR 8-bit H.264 and MPEG-2 decode/filter/encode
family, native geometry is no longer an exact resolution whitelist. Client size
limits and the existing codec/pixel/scan constraints remain. HEVC/HDR/10-bit
live hardware transforms are not claimed by this slice.

Automatic VAAPI for a newly supported format requires its own measured
codec/profile/level/geometry/frame-rate sample on the same render node, e.g.:

```text
live-native.h264.720x576.main.30.25-1.vaapi=8.000
```

The number above is an illustrative schema example, not measured host evidence.
The existing 1080i H.264 and 720x576i MPEG-2 calibration entries keep their
previous scope. A matching exact sample takes precedence. Without matching
evidence, Auto retains its existing measured software fallback. Forced modes
retain their existing semantics. No new playback admission or configuration gate.

Use an actual representative recording from the source family:

```bash
python3 tools/vdr_suite_media_calibrate.py --live-native-source /path/to/recording.rec --real-seconds 20 --real-start 15
```

The tool identifies the format itself, measures the same native VAAPI transform,
checks progressive H.264/AAC output, duration, dimensions and known aspect
ratios, and preserves existing profile values. The one-consumer bounded socket
probe and worker command remain unchanged. The production provisioning
regression includes a generated interlaced H.264 SD TS with and without matching
calibration, in addition to the existing fixtures. Hardware throughput and
actual RTL/ProSieben/TELE5 playback remain separate real-VDR acceptance.

### LIVE-PERF.4b — real H.264 SD reference and cadence correction

2026-12-06 host evidence: Ein Weihnachtsprinz in Queens, H.264 Main level 30,
720x576i, SDR BT.470 BG, SAR 16:11 / DAR 20:11, MP2 audio. FFprobe reported
r_frame_rate=50/1 and avg_frame_rate=25/1. The unchanged native VAAPI transform
produced progressive H.264 High level 30, 720x576, r_frame_rate=25/1, 497
decoded pictures, 20.021406 seconds, identical aspect ratios and stereo AAC.
FFmpeg exited 0 at 14.3x (offline measurement; not live concurrency evidence).
Input reference-picture/PES warnings were present. The old validation rejected
the correct cadence and left the profile unchanged. The corrected validator
uses positive source avg_frame_rate as picture-rate evidence, allowing one
frame of estimation error over the measurement interval; if unavailable,
the interlaced nominal rate or its half are accepted. Resolution, scan,
pixel format, aspect ratios, audio and duration checks remain. The existing
nominal-rate calibration key is intentionally unchanged to match the live
probe (`live-native.h264.720x576.main.30.50-1.vaapi`). The 14.3x observation is diagnostic evidence only.

### LIVE-PERF.4b — official calibration and real Live selection (2026-12-06)

The corrected calibrator completed successfully on the real yaVDR host with
`LIVE_NATIVE_VAAPI=13.300x PASS` and `CALIBRATION_RC=0`. The installed
profile contains `live-native.h264.720x576.main.30.50-1.vaapi=13.300`
and retains UHD 4.550x, HD deinterlace 6.850x and MPEG-2 SD 11.200x.
The sealed daemon for
`638eeb9e7f01d7ca9f6bb4e1daae0d192f7f611d` was reused and installed
successfully (running SHA-256
`4ea62074f89d2ecc86f988dce68f9a3d493dc8ba083b21d41d1cdeb03ab28e55`).
The service was active before and after the six-channel test at 09:17–09:19
local time.

| Channel | Detected source | Actual video worker | Probe ms | FFmpeg CPU (second top sample) |
| --- | --- | --- | ---: | ---: |
| RTL SD | H.264 720x576i | h264_vaapi | 1028 | 12.9% |
| ProSieben SD | H.264 720x576i | h264_vaapi | 1574 | 11.0% |
| TELE5 SD | H.264 720x576i | h264_vaapi | 1444 | 12.0% |
| kabel eins SD | H.264 720x576i | h264_vaapi | 1578 | 11.0% |
| Das Erste HD | H.264 1280x720p | copy | 1571 | 5.0% |
| ZDF HD | H.264 1280x720p | copy | 230 | 5.0% |

All six matched their expected video path with one probe attempt each.
Each SD probe reported the exact calibrated H.264 key, and its session ID
matched the active worker output path. Each SD worker used VAAPI decode,
`deinterlace_vaapi`, NV12 and `h264_vaapi` without explicit geometry
scaling; nonzero DRM video and video-enhance engine counters were observed.
Both HD workers used `-c:v copy`. All six normalized audio to AAC stereo.
No sampled worker used libx264. An additional progressive copy probe appeared
in the RTL test window; the RTL result uses the session matching the active
720x576i worker, not that earlier probe.

REAL-VDR encoder selection: PASS (four SD VAAPI, two HD Copy). These are
short single-worker observations, not concurrent capacity evidence.
The second top sample is per-process CPU as a percentage of one logical CPU;
DRM fdinfo values are cumulative engine time, not utilization percentages.
Probe duration is not end-to-end startup latency. The operator's subjective
picture/audio/aspect-ratio/start-time fields were empty, so those observations
remain unrecorded; exact output cadence and aspect ratio were verified by the
offline calibration, not measured separately for each live channel. Real
1080i H.264 and MPEG-2 SD live acceptance remain separate from this H.264 SD
and progressive HD test.

No new compilation, installation or calibration is required for this
documentation-only evidence update.


## LIVE-PERF.5 — standardized synthetic Live calibration references (first slice)

The existing calibrator can generate versioned DVB-like MPEG-TS references
locally using FFmpeg lavfi, rather than requiring an operator to locate a
Recording. No downloaded media, tuner reservation or persistent fixture cache
is required. The initial catalog covers the implemented 8-bit SDR interlaced
Live VAAPI family:

| Fixture | Source format | Picture cadence | SAR |
| --- | --- | --- | --- |
| h264-sd | H.264 Main level 3.0, 720x576i | 25 fps | 64:45 |
| h264-hd | H.264 High level 4.1, 1920x1080i | 25 fps | 1:1 |
| mpeg2-sd | MPEG-2 Main@Main, 720x576i | 25 fps | 64:45 |

All three contain moving test patterns and stereo MP2 audio; the same native
hardware decode/deinterlace/encode and AAC normalization command as the
existing real-reference calibrator is benchmarked. Generation is outside the
timed benchmark. Generated source and output are temporary and automatically
removed. No production playback, client or daemon code changes.

For example, after the ordinary performance calibration has created a
version-4 profile, explicitly benchmark a generated reference:

```bash
python3 tools/vdr_suite_media_calibrate.py --live-fixture h264-sd --real-seconds 30
```

The generated mode starts at zero and creates two extra media seconds.
The existing source probe validates the generated format, and the existing
output validation checks geometry, aspect ratios, cadence, audio and duration.
The exact observed nominal-rate key is printed as `LIVE_FIXTURE_KEY`.
Only that key is updated, with `generated-live-fixture-v1:<name>` source
provenance; all other profile samples are preserved. An explicitly selected
fixture recalibrates its matching key, including any previous real-reference
sample at that exact key. Use `--output` with a copy of the current profile
for an isolated comparison.

In particular, local FFmpeg 7.1.5 generation produced H.264 SD at nominal
25/1 and average 25/1. This is not the previously measured real DVB
50/1-nominal, 25/1-average format, so its native key must not authorize or
overwrite the 50/1 entry. No key alias, model-based speed assumption, change
to the existing 1.25x threshold or new codec/format permission is introduced.
Synthetic patterns are repeatable in format and recipe, not guaranteed
bit-identical across encoder versions, nor a proven worst-case broadcast
workload. Measured real sources remain available through the existing options.

Focused regression covers generated command construction, source validation,
exact-key/provenance preservation and actual generation/probe when the
software encoders are available. Real hardware execution of the generated
mode and comparison against real-source throughput remain pending. The
calibration wizard, additional source variants and dynamic resources are
subsequent work; TV clients remain deferred until after the server phases.


### LIVE-PERF.5 — first real hardware acceptance (2026-12-06)

The host checkout at `66f6f536339c52aa3c373414399c5171b8de62df`
passed the existing calibration regression, including actual generation and
probe of all three initial references. A 15-second native VAAPI benchmark
per generated reference on `/dev/dri/renderD128` yielded:

| Fixture | Observed exact key (without .vaapi suffix) | Speed |
| --- | --- | ---: |
| h264-sd | live-native.h264.720x576.main.30.25-1 | 15.500x |
| h264-hd | live-native.h264.1920x1080.high.41.25-1 | 6.190x |
| mpeg2-sd | live-native.mpeg2video.720x576.main.8.25-1 | 15.600x |

All three passed output validation and exceeded 1.25x; every return code was
zero. Compared with earlier real-source speeds (13.300x, 6.850x, 11.200x,
respectively), the generated samples differ by approximately +16.5%, -9.6%
and +39.3%. These are individual runs with different source content, duration
and potentially different exact formats, not a statistically controlled
comparison or evidence for a universal correction factor.
The temporary profile diff added only the three measured entries and their
provenance. The production profile hash was unchanged; daemon
`git-638eeb9e7f01` remained active. No build or installation took place.

### LIVE-PERF.5 — expanded geometries and sequential calibration

The catalog additionally includes H.264 Main level 3.0 at 704x576i
(`h264-sd-704`, SAR 16:11) and 544x576i (`h264-sd-544`, SAR 32:17),
and H.264 High level 4.1 at 1440x1080i (`h264-hd-1440`, SAR 4:3).
Each uses 25 pictures/s, stereo MP2 audio and the existing exact probe and
output validation; these are representative formats, not a new whitelist.

After initial standard calibration establishes the v4 profile, a new system
can measure the entire generated catalog in one invocation:

```bash
python3 tools/vdr_suite_media_calibrate.py --live-fixtures --real-seconds 30
```

Alternatively repeat `--live-fixture NAME` to select only desired references.
Duplicates are measured once; selection order is preserved. Each fixture
uses the existing independent profile merge and temporary-file lifecycle.
A failed generation or benchmark is reported for that fixture and does not
discard other successful measurements. The batch reports measured/failed/total
and exits 3 if any fixture failed; a measured speed below 1.25x is reported as
slow, not a hardware admission success. The existing policy decides whether
a measured sample meets its threshold. A selected fixture replaces only its
exact observed key, so existing real-source evidence at other keys is retained.
Use a temporary profile copy for comparisons on an already calibrated host.

The expanded catalog and batch behavior require focused regression and real
hardware acceptance. No automatic calibration at daemon startup, new playback
gate, client change or new daemon build is introduced.


### LIVE-PERF.5 — expanded catalog hardware acceptance (2026-12-06)

Real yaVDR checkout `ba32ffb59c6eb4cd75e093c9c70ea1e885a5e890`:
all six generation/probe regressions and the batch regression passed
(`REGRESSION_RC=0`). The three additional 15-second VAAPI measurements
on `/dev/dri/renderD128` completed in a single selected batch:

| Fixture | Observed exact key (without .vaapi suffix) | Speed |
| --- | --- | ---: |
| h264-sd-704 | live-native.h264.704x576.main.30.25-1 | 16.000x |
| h264-sd-544 | live-native.h264.544x576.main.30.25-1 | 16.500x |
| h264-hd-1440 | live-native.h264.1440x1080.high.41.25-1 | 7.990x |

`LIVE_FIXTURE_SUMMARY measured=3 failed=0 total=3`, `BATCH_RC=0`.
The temporary profile added exactly the three new measurements and their
provenance; the previous real DVB H.264 SD 50/1 measurement was retained.
`PRODUCTION_PROFILE_UNCHANGED=YES`; daemon active at `git-638eeb9e7f01`;
build and apply skipped. Together with the preceding accepted measurements,
all six catalog entries have real hardware evidence. No repeat benchmark
is necessary for these unchanged references. The full catalog is not a
claim to cover every DVB format or concurrent stream capacity.

All four CI workflows passed for the tested source checkpoint:
[VDR-Suite CI](https://github.com/hotzenplotz5/vdr-suite/actions/runs/47628955671),
[Recording R2](https://github.com/hotzenplotz5/vdr-suite/actions/runs/47628955613),
[Public-v1](https://github.com/hotzenplotz5/vdr-suite/actions/runs/47628955601),
[VIDAA focused](https://github.com/hotzenplotz5/vdr-suite/actions/runs/47628955611).
The catalog and batch hardware acceptance is complete; production profile
activation was intentionally not performed. LIVE-PERF.6 is the operator
calibration wizard based on these existing calibration commands, with
LIVE-PERF.7 resources and LIVE-PERF.8 clients following.


## LIVE-PERF.6 — calibration wizard, existing evidence view (first slice)

Extend the existing authorized backend media-transcode settings snapshot
and Web settings card with individual Live VAAPI measurements, rather than
introducing a new settings surface. The data are obtained from the same
resolved policy and selected render-node profile as playback. Include the
legacy measured HD and MPEG-2 SD entries and exact native keys; omit samples
not bound to the selected device. No device paths, source recording paths or
unparsed profile comments are returned. The UI distinguishes measured
speeds, below-threshold measurements and unavailable hardware, and does not
infer concurrent capacity. The existing encoder settings remain unchanged.

This is the read-only evidence step of the wizard, not the execution step.
A later slice must bind an explicit operator calibration operation to the
execution host, stage and review measured results, and apply them without
overwriting unrelated existing evidence. No benchmark is started by a
settings GET or by opening the card. Do not expose shell commands or arbitrary
FFmpeg arguments via the browser. The current CLI and its temporary-profile
workflow remain supported. No client changes or deployment in this slice.


### LIVE-PERF.6 — system install layout and calibrator protocol

The shared source installation defaults to `PREFIX=/usr`, matching the
already established managed-runtime and Debian package staging layout.
Explicit prefix and directory overrides remain supported for distribution
adapters. The helper is installed through the existing
`install-media-transcode-calibrator` target; no separate helper or
distribution-specific calibration implementation is introduced.

The tool now implements the read-only `--wizard-contract` handshake
(`vdr-suite-media-calibrate-wizard=1`), which exits before FFmpeg probing,
benchmarking, or profile access. This distinguishes a current helper from
the older installed script that cannot perform Live fixture calibration.
The daemon-only installer does not update the helper; operators must use
the existing helper install target or matching runtime package. An existing
legacy executable is not automatically deleted by this source change.
MLD recipe inclusion and runtime remain separate verification items.


The existing settings API and card also report the result of the helper
protocol probe as `calibratorStatus`: ready, missing or incompatible.
The execution host's default path is `/usr/bin/vdr-suite-media-calibrate`;
an explicit absolute `VDR_SUITE_MEDIA_CALIBRATOR` in the daemon deployment
environment supports other native layouts. The fixed read-only command
uses MediaProcessRunner (not a shell or PATH search); an old helper's
unsupported argument cannot trigger calibration. No file path is returned
to the browser. The probe is independent of the playback encoder decision
and is not a new playback admission condition. It establishes helper
compatibility only, not hardware throughput. Benchmark execution, progress
and result activation are not yet exposed to the browser.


### LIVE-PERF.6 — staged calibration preview engine

The same installed helper can now prepare a candidate with
`--wizard-preview --output CANDIDATE`, optionally selecting an existing
profile with `--profile-source`. Without that option the configured active
profile path is read from the deployment environment or the standard default.
The source is never written. Existing v4 evidence is retained, including exact
native keys already measured; a v3 source is copied into v4 for review without
promoting previously ignored Live keys. Unbound Live hardware samples are not
promoted by adding a device; the original source is unchanged. The configured
render node takes precedence, otherwise the measured profile device is used
before the default. A missing source invokes the existing standard calibration before the generated
Live catalog. No model-specific assumptions are used. With `--no-vaapi`
only the base/profile preparation is performed. A missing hardware path or
encoder reports unavailable; an individual failed fixture does not discard
successful results. Explicit existing CLI recalibration remains unchanged.

The preview result includes a source SHA-256, source-change indication and
Live status; the output is a separate candidate, not an activation. The
existing exact-key format probe is used before retaining a previously
measured native format. Tests exercise staging and no-source initialization
with simulated measurements and prove that the source is unchanged; no
duplicate hardware calibration is needed to validate those behaviors.
Browser execution still needs the existing durable operation and SSE
lifecycle, host-scoped authority and candidate activation integration.


### LIVE-PERF.6 — host execution and candidate readback

The installed helper protocol is now version 2: version 1 only advertised
fixture support, not the wizard preview command. Older helpers are reported
as incompatible with the new wizard, without changing ordinary playback.
The actual yaVDR preview test at `d5d70a40b8b36e9e76f7193a978dc684b627aa3a`
returned zero with `candidateWritten=true`, `liveStatus=skipped`,
`sourceChanged=false`; the diff was empty and production SHA-256 unchanged
(`b23d2fd6d26a4b2b953280dee2d9943a70ef85c0dfb449d3bd27478547bf4cd6`).
Daemon active, no build, install or hardware benchmark.

The core settings service now exposes an internal worker entry point for
preparing a candidate with the same configured executable, active profile
and selected render node as the existing policy. It releases the settings
lock before execution, uses MediaProcessRunner, parses only the versioned
final report and reads candidate diagnostics with the same production
profile parser, without changing the environment or activating the profile.
Partial results remain available for review. The operation owner must
supply a private candidate path and own the existing durable operation
lifecycle and SSE publication. This entry point is not called by HTTP GET,
settings POST, playback or startup. A fake-helper regression covers the
argument contract, old protocol detection and partial candidate readback.
Browser admission and activation are still to be wired; no new playback rule,
device permission or queue is added.


### LIVE-PERF.6 — durable host preview operation

The settings API now admits a preview through the existing ADR-0042
MutationOperation journal, with the selected registered backend/generation
as correlation context. Host-wide calibration uses the existing global
settings grant scope, not a new permission, and leaves ordinary backend
encoder settings and playback authorization unchanged. The fixed command
runs in a single host worker; independent measurements do not overlap.
The operation owner can reconnect and read the last candidate, and
existing Operation SSE receives each committed transition. The candidate
lives beside the configured profile in a private directory. No active
profile change occurs; interrupted work is recorded without replay. The
worker is joined and its process group cancelled on daemon shutdown.
The API returns only diagnostics and opaque operation identity; neither
helper logs, paths nor the source fingerprint are exposed. A missing
backend generation is reported rather than invented. The test composes
the real settings route, durable operation repository and worker using a
fast stand-in for the calibrated helper. The browser card starts a preview explicitly, reads the latest actor-owned
operation on mount and uses the existing Client API Operation SSE on
hello, operation and resync to read current state. Closing the card only
closes its SSE subscription; it does not cancel the host operation. The
candidate is displayed separately from the active profile.


### LIVE-PERF.6 — explicit candidate activation

The existing settings route accepts a second explicit action containing the
actor-owned preview operation ID. It reserves a separate canonical
`media.calibration.apply` operation; it does not rewrite a completed
preview's lifecycle. The worker's immutable result reference binds the source
SHA-256 and SHA-256 of the completed private candidate. Before adoption the
Core verifies candidate bytes, checks that the current source still matches
the preview (or already equals the candidate), then writes and fsyncs a
same-directory temporary file and atomically renames it over the configured
profile. It reads back the installed digest before reporting success.
A changed profile yields a conflict without replacing newer evidence.
As with the existing CLI writer, independent non-cooperating external file
writers must not race the final rename. No hardware run or service restart
is performed during activation. New media sessions read the new profile
through the existing policy; existing sessions retain their chosen encoder.

The apply button is part of the preview card; the active profile and
candidate are independently displayed. No additional confirmation dialog,
new permission vocabulary, database table, scheduler, polling fallback or
client change is introduced. Recovery checks exact readback for interrupted
activation and never repeats it automatically. Contract tests exercise
preview admission, duplicate identity, actor ownership, state notification,
source conflict, successful explicit activation, and reopened readback with
a fake helper. Actual browser/daemon installation acceptance is still open.


Progress uses the existing operation revision and SSE invalidation: each
actual `LIVE_FIXTURE_RESULT` updates the dispatching operation's internal
progress reference. The card reports processed reference formats (including
retained and failed ones), not a fabricated percentage or concurrent stream
count. For first-run base calibration, the running state remains visible
until the first Live fixture result. The host can keep executing after the
browser disconnects.


Browser settings route (private first-party surface, not a new public-v1
resource): GET `/api/backends/{backendId}/settings/media-transcode/calibration`
reads the latest actor-owned preview for that context. POST with
`{"backendId":"..."}` reserves a preview; POST with the additional
`previewOperationId` selects adoption of that exact result. Both use the
existing browser CSRF protection and an Idempotency-Key. The existing
`/api/v1/operations/{operationId}/events` carries only change hints.
The frontend integration test exercises actual start, progress, reconnect,
unmount/remount, and adoption with the shared event interface. The active
profile rename is followed by directory fsync and exact readback.


### LIVE-PERF.6 — automatic initial calibration

Maintainer approved automatic initial calibration when no profile exists.
The same installed helper supports `--first-run`: it skips any existing
profile before probing tools or hardware, uses the existing wizard preview
engine on an absent profile and publishes its completed candidate with
atomic create-only semantics. It never replaces existing operator evidence,
even if another writer creates a profile during measurement. Software-only
and partial valid base results remain usable; failure produces no new
profile and leaves the daemon available. A subsequent first-run trigger can
retry only if a profile is still absent. No new service, table, playback
admission rule or synchronous daemon-start benchmark is introduced.

The existing `vdr-suite-first-run.service` now reads the daemon defaults and
runs the installed calibration helper before the independent Agent
onboarding step. The former Agent-specific path conditions apply only to
the Agent step, so missing Agent files do not skip calibration. The
calibrator's failure is non-fatal to the existing onboarding. The unit
remains ordered after the daemon and is requested through its existing
Wants relationship; the package staging process does not run benchmarks.
The longer oneshot timeout accommodates the existing measurement budget.
Native installations with nonstandard helper directories can override
the calibration ExecStart through the existing systemd deployment
configuration. Debian package ownership already includes the helper and unit.
The MLD native recipe must ship the same current unit and helper; its
actual package installation remains unverified.

Focused tests cover absent and existing profiles, software-only initial
results, partial/failure handling, and a concurrently created profile without
real GPU measurement. The existing first-run packaging test verifies the
common unit wiring. Also corrected the proven four-line lifecycle size
regression from the preceding wizard commit by passing the existing event
hub to RecordingMediaHttpRuntime; the existing architecture limit remains
unchanged. No productive installation or recalibration was performed.


Actual yaVDR acceptance of the existing-profile branch (2026-12-06):
checkout `99e6f3b6220237cf646cb55d1b6e5c583e00925a`, source CLI
`--first-run --output /var/lib/vdr-suite/media-transcode-performance.conf`
reported `MEDIA_FIRST_RUN=PROFILE_PRESENT`, `FIRST_RUN_RC=0` and
`PRODUCTION_PROFILE_UNCHANGED=YES`; daemon active, build and install
skipped. No repeat benchmark is required for this branch. This verifies
the non-mutating helper behavior on the existing host, not a real package
first-start, an absent-profile hardware run, or browser wizard acceptance.


### LIVE-PERF.6 — deployed yaVDR and browser preview evidence (2026-12-06)

Product-code pin `99e6f3b6220237cf646cb55d1b6e5c583e00925a`.
The four regular workflows at documentation HEAD
`372cd6b5727235ecae8a701958cbd0b200455e8c` passed (VDR-Suite CI
13927, Recording R2 3447, Public-v1 3488, VIDAA 3469).
The existing installer flagged the new runtime's ensureSchema call;
review established that MutationOperationRepository.cpp is byte-identical
to the previously deployed source and the old daemon already initialized
that schema. The operator applied the sealed daemon with the reviewed
no-backup decision, then deployed the sealed full runtime (106 files,
33 directories) and verified RUNTIME_DEPLOYMENT_MATCH=YES.
Candidate, installed executable and running /proc/62212/exe all reported
SHA-256 `10026a95051925758a1162c921b88029d3c4aba644f9435c2a8be5013af00b0e`.
Existing daemon/agent configuration and optional Music/Image Gallery
frontend files were preserved. Installed helper reported wizard protocol 2.
Actual systemd first-run invocation at 13:54:27 reported
MEDIA_FIRST_RUN=PROFILE_PRESENT, LOCAL_BACKEND_SETUP=ALREADY_CONFIGURED
and Result=success. Production profile remained unchanged.

Actual mobile browser screenshots at 14:01–14:02 show no initial
calibration request, running request, progress 5/6 and completed candidate
with the explicit apply action. The active profile was reported unchanged.
All six generated reference samples are displayed as realtime-capable:

| Generated native format (nominal 25/1 key) | VAAPI speed |
|---|---:|
| H.264 Main L3.0 544x576 interlaced | 15.900x |
| H.264 Main L3.0 704x576 interlaced | 15.300x |
| H.264 Main L3.0 720x576 interlaced | 14.300x |
| H.264 High L4.1 1440x1080 interlaced | 7.910x |
| H.264 High L4.1 1920x1080 interlaced | 6.150x |
| MPEG-2 Main@Main 720x576 interlaced | 16.200x |

Existing deinterlace.vaapi=6.850, live-mpeg2-sd.vaapi=11.200 and
live-native.h264.720x576.main.30.50-1.vaapi=13.300 are retained in the
candidate. These are isolated reference measurements, not concurrent
stream capacity. Browser preview acceptance passes. The screenshots do
not independently establish SSE reconnect after navigation or a successful
profile adoption; the apply action is still visible and the candidate is
explicitly not active. No repeat calibration or build is needed for
adoption acceptance. Actual absent-profile first installation and MLD
package delivery remain separate open acceptance items.


Final operator acceptance, 2026-12-06: the operator explicitly confirmed
PASS after selecting "Profil übernehmen" and observing "Kandidatenprofil
ist aktiv" in the installed mobile browser. This completes the real
yaVDR wizard start/progress/preview/adoption path. The six measured
reference values and three retained samples above constitute the accepted
candidate. The confirmation is operator UI evidence, not an independent
post-apply file hash or subsequent media-session trace. Actual SSE
reconnection after navigation, absent-profile first installation and MLD
package delivery were not separately demonstrated on hardware; automated
coverage and the existing-profile systemd acceptance remain as recorded.
LIVE-PERF.7 may proceed on this accepted baseline without another build
or calibration. Client-specific optimization remains deferred to
LIVE-PERF.8.


## LIVE-PERF.7 — host-wide resource evidence and dynamic policy plan

Status: implementation started; diagnostic first slice, no resource-dependent
production encoder decision or concurrent-capacity claim yet.

Existing ownership and constraints:

- Live resolves the backend policy before its single worker, after the bounded
  source probe. Compatible progressive H.264 keeps video-copy priority.
- Recording has direct delivery, continuous stream and HLS paths, including
  existing seek/track replacement. HbbTV has its own existing media runtime.
  Inspect the production policy resolution for each path before altering it;
  a resolved presentation and forced modes retain their existing contract.
- The common MediaTranscodePolicy owns calibrated eligibility and the 1.25x
  single-workload threshold. No conversion of a calibration speed to a
  session count or universal correction factor.
- Media Tools HEVC shrink uses its existing Agent execution and separate
  process runner, including software fallback. Source/backend identity is
  not execution-host identity. Native VDR output and external processes may
  also use the same GPU. No new scheduler or queue.

Implementation sequence:

1. Measure real overlapping playback using kernel counters and exact observed
   FFmpeg video paths, including native VDR output. Record missing observations
   as unknown. Collect CPU pressure, CPU time, DRM engine time and playback
   continuity, not inferred theoretical capacity.
2. Trace the actual new-session policy call sites and shared worker lifecycle.
   Use the existing policy as the single decision owner. Integrate current
   execution-host resource observations with matching calibration, first
   preserving copy and forced modes. No in-session encoder switch or global
   admission limit. Unknown telemetry preserves existing calibrated behavior.
3. Coordinate competing batch work through its existing execution path only
   when overlap evidence demonstrates a need; preserve its operation identity,
   review and result semantics. Do not pause, kill or retry active jobs blindly.
4. Regression-test selection, missing/stale evidence, simultaneous provisioning,
   cleanup, playback continuity and background competition. Then validate real
   parallel workloads on yaVDR. Report only demonstrated combinations, not
   an extrapolated maximum stream count. Existing SSE remains the frontend
   status channel if a UI observation is needed.

First implementation: tools/vdr_suite_media_resources.py is a bounded,
read-only operator measurement for the installed host (not a daemon service,
new production scheduler or frontend polling mechanism). Linux /proc/stat
deltas report host non-idle/non-iowait CPU time, per-process stat deltas report
percent of one logical CPU and optional CPU PSI reports the fraction of time
at least one runnable task waited. DRM fdinfo engine nanosecond deltas are
reported per device and client as engine seconds per wall second, deduplicating
shared/duplicate descriptors. Missing data, changed process identity and
counter resets are not zero-load evidence. Descriptor coverage and unmatched
clients are reported; this is not total GPU utilization or proof of engine
capacity. Only allowlisted encoder names and numeric process identifiers are
printed, not full command lines, credentials or recording paths.

Seven focused regression tests passed on the exact diagnostic/test blobs in a
local isolated Python environment, plus a one-interval /proc smoke run without
real GPU access. The existing calibration-policy test target also runs the
new diagnostic regression. No daemon, package, profile or playback behavior
change, compilation, restart, installation or benchmark required.

Real measurement: with existing installed product code, keep native VDR
output unchanged and collect an idle reference, then one SD VAAPI stream
plus one progressive HD Copy stream, then add a second SD VAAPI stream if
the existing provider/tuner and independent client owners allow it. Separately
add Recording playback to a demonstrated combination, and observe an already
authorized background transcode if available. Use real client playback, record
actual encoder and observed picture/audio continuity for each combination;
an unavailable tuner/client is not a GPU capacity result. Do not repeat
accepted isolated calibration. The operator can run
python3 tools/vdr_suite_media_resources.py --samples 5 --interval 2
from the repository, using the existing root shell. These short intervals
establish baseline observations, not long-duration playback acceptance.

### LIVE-PERF.7a — first real host evidence (2026-12-06)

Operator output at 14:36:59 and 14:42:38 CET confirms that the actual
measurement host is the Intel Pentium Silver J5005 (four online logical
CPUs, daemon allowed CPUs 0-3, i915 device 0000:00:02.0), not the planned
i5-14500 host. Do not mix capacity conclusions across these systems.
The operator fetched diagnostic commit 99ead466d678d146df2ec61a355ae4c8f800da75
and reported the running daemon active; no new product installation was
performed. Each observation contains five approximately 2.084-second
intervals. Arithmetic means of the reported interval values:

| Metric | A: native VDR reference | B: one observed Copy worker |
| --- | ---: | ---: |
| Host CPU busy percent | 22.15 | 23.41 |
| CPU PSI some percent | 0.23 | 0.70 |
| Suite process 62212 CPU percent of one logical CPU | 71.62 | 65.33 |
| VDR CPU percent of one logical CPU | 8.83 | 11.70 |
| FFmpeg CPU percent of one logical CPU | none observed | 7.87 |
| VDR DRM client 18 render engine-s/s | 0.075 | 0.077 |
| VDR DRM client 18 video engine-s/s | 0.108 | 0.110 |

All ten intervals reported three DRM descriptors, zero unparsed
descriptors, zero unmatched clients and zero inaccessible fd directories.
VDR client 18 supplied the nonzero GPU engine deltas. B showed one
FFmpeg child (68088, parent 62212) using video Copy throughout, with no
additional FFmpeg VAAPI process or DRM client. Therefore B is a useful
single-Copy reference, not the intended simultaneous SD VAAPI plus HD
Copy observation. No reason for the absent second worker or independent
playback continuity was established by this output. A separate check
of both client sessions and existing live diagnostics is necessary before
drawing any parallel-transcoding conclusion.

The Suite process already consumes a substantial fraction of one logical
CPU in both observations; its exact work and thread distribution are not
established. Do not attribute this baseline to FFmpeg or assume resource
saturation, or use these short observations to define production CPU/GPU
thresholds or maximum session counts. No production policy or admission
change follows from these two samples alone.

### LIVE-PERF.7a — observed Copy plus VAAPI (2026-12-06)

At 14:46:23 CET five intervals showed simultaneous native VDR, FFmpeg
video Copy (68569) and H.264 VAAPI (68630), both workers parented by
the active Suite daemon (62212). Source probes at 14:45:34 and 14:46:12
reported progressive H.264 1280x720, Copy eligible, and interlaced
H.264 720x576, native deinterlacing eligible, respectively. Exact key:
live-native.h264.720x576.main.30.50-1.vaapi. No worker terminal event
was present in the supplied journal excerpt. Concurrent workers are
demonstrated, not continuous client-side picture/audio acceptance.

Mean host CPU busy 39.16%, iowait 2.20%, CPU PSI some 3.29%;
daemon 119.60%, native VDR 10.25%, Copy 5.07% and VAAPI 12.07%
of one logical CPU. The workers together consume approximately
4.29% of this four-logical-CPU host; daemon approximately 29.90%.
CPU busy ranges from 33.25% to 47.06%; CPU PSI some from 1.43% to
6.54%. Daemon activity is the major observed contributor; its hot
threads and workload remain unidentified.

All intervals report four DRM descriptors and no missing, unparsed
or unmatched clients. VDR client 18 mean render/video/video-enhance
engine-s/s: 0.077/0.023/0.065; FFmpeg client 42: 0.085/0.093/0.044.
Native VDR GPU workload differs from A; not every delta is attributable
to the extra stream. No saturation threshold, maximum capacity or
software fallback preference follows from this short observation.
Continue with another independent SD stream where available and
read-only daemon thread diagnostics; no repeated calibration or install.

### LIVE-PERF.7b — preserve resolved video during audio-only replacement

The existing Recording audio-track controller and runtime previously
reapplied the new-session video encoder policy before checking that
video had not changed. This could reject a legitimate audio-only change
after encoder settings or future resource observations changed.
The controller now passes its selected, unresolved presentation to the
existing runtime, which retains the active session encoder, preset and
device for an unresolved transcode request under the existing session
lock. Workload normalization and existing video compatibility checks
remain; no new rejection, session scheduler or capacity limit.
The existing runtime regression covers both software and VAAPI encoder
retention with no current calibration, unchanged-audio no-op and
rejection of a genuinely different video geometry. CI validation is
pending at the time of this change. This is a prerequisite for dynamic
new-session selection, not the dynamic selection implementation itself.

### LIVE-PERF.7 — measured Core CPU overhead (2026-12-06)

Operator CPU profiles identify the installed executable as SHA256
10026a95051925758a1162c921b88029d3c4aba644f9435c2a8be5013af00b0e,
product source 99e6f3b6220237cf646cb55d1b6e5c583e00925a. At 14:57
one daemon thread consumed 93–99.9% of one logical CPU and the
main thread 40–48.8%. The flat profile contained 577 cycle samples.
The 14:59 DWARF call-graph profile (796 cycle samples, no lost
samples, host uptime four minutes) attributes 77.87% inclusive to
refreshRecordingCacheForAllBackends, including 47.51% to
assignFrozenMetadataAfterImport, 28.03% to recordingPathEvidence,
11.80% to canonical path resolution, 13.40% to provider inventory
read/enrichment, and 10.45% to Recording genre-index refresh.
The EPG warmup worker has a separate 16.24% inclusive stack.
These are overlapping inclusive sample weights, not additive
wall-clock percentages or evidence of steady-state idle cost.

The retained installer build log has no -O flag. The daemon recipe
now defaults to -O2 only when CXXFLAGS has no explicit optimization
option. Caller optimization (including -O0) is respected; no native
CPU target, NDEBUG, extra admission rule, or blanket test flag change.
The cache regression covers recompilation when optimization changes
and subsequent reuse. One unavoidable build with the new flags is
required; subsequent unchanged optimized objects remain cacheable.

The measured import path loop recalculated a deterministic path digest
for each recording and each eligible historical import. Reuse the
digest of the exact string for the current inventory pass only; keep
canonical filesystem resolution fresh and the existing ambiguity,
proof, native writer and retry contracts. The two measured genre
signature/folder helpers reuse immutable function-local registries
rather than reconstructing the same alias tables for every input.
No persistent cache or background scheduler added. Full native
compile/test and equivalent warm-host before/after profiling remain
pending. Do not infer a speedup or maximum stream count before the
real measurement, or conflate startup warmup with sustained idle load.

The first yaVDR GCC 15 optimized compile excerpt for 85850bb19667
reported eight -Wfree-nonheap-object diagnostics at temporary
vector<string> initializer-list call sites (SearchTimer dispatch
and native timer-delete payload exact-key validation), plus two
-Wswitch diagnostics for narrow HbbTV and Music playback events.
Avoid the temporary initializer-list vector construction while
retaining all diagnostic text, parser key and validation semantics.
Explicitly handle the two existing narrow events as no snapshot work;
extend the existing planner regression for both alone and mixed with
a timer event. Keep -O2 and warning flags; no warning suppression or
new warning-as-error gate. GCC 15 warning resolution and complete
optimized build output require confirmation on the actual toolchain.

A subsequent excerpt of the same 85850bb19667 GCC 15 build reported
two additional warnings: deprecated wstring_convert in Series card
grouping and ignored nice() result in MediaProcessRunner. Convert UTF-8
with the existing C.UTF-8 locale using standard multibyte conversion,
restore the calling thread locale on every path, preserve Unicode lower
case (including dotted capital I), and use ASCII fallback for malformed
legacy bytes. Extend the existing Genre card projection regression.
Explicitly consume the nice return value without making best-effort
priority adjustment an admission failure. The extracted conversion and
nice code compiled without warnings with GCC 14.2 -O2 -Wall -Wextra
-D_FORTIFY_SOURCE=2 in a local fixture; Unicode, malformed bytes,
embedded NUL and locale restoration checks passed. Full GCC 15 build
and integrated tests remain pending. No warning flags disabled.

### LIVE-PERF.7 — optimized GCC 15 deployment evidence (2026-12-06)

The operator successfully staged and deployed 85850bb19667594cfdf1056c0c8346047927048e
using the canonical stage-install-runtime, deploy-install-runtime and
check-install-runtime-deployment targets. The daemon-only installer
had rejected the previous live binary with LIVE_BINARY_HARDLINK;
no hardlink, owner or permission repair was performed. The canonical
stage G2HUAPLs contained 100 files and 28 directories; deployment match
was YES, daemon active PID 11056. Candidate, installed and running
binary SHA256 were all
2d730082d95cf7996c61691b3733c349198a7d19d7d0ba5ad1fdb81fc4d5a3f4.

The following incremental product-code pin
e7315df8e4377094c0daac5edbd8b3761314a615 combines the GCC warning
corrections d8a15e3fc, 932ddc740, e94878381 and e7315df8.
The actual operator GCC 15 incremental build log reports
WARNING_COUNT=0 and BUILD_RC=0. This verifies the incremental
compile, not a clean rebuild of every cached object or unrelated
plugin/package targets. No warning suppression was added.
Canonical stage runtime-stage.7x1v0ajH (100 files, 28 directories)
was sealed and deployed; RUNTIME_DEPLOYMENT_MATCH=YES and service
active PID 11851. Candidate, installed and running binary SHA256:
ba8e3a03fb3c52195df24b71d8f16a8c404dce3e8b197734ceec8b721a556ea9.
Existing backend-agent.conf and optional Music/Image Gallery modules
were preserved by the canonical deployment. No repeat installation,
recalibration or rebuild for this documentation-only record.
At recording time VIDAA workflow 47660977341 passed; full CI
47660977470, Recording R2 47660977423, Public-v1 47660977438 and
add-on checks 47660977484 were still in progress.
Post-optimization CPU/GPU measurements, warm-state comparison,
parallel playback acceptance and dynamic resource policy remain open.

### LIVE-PERF.7 — verified EPG worker hotspot and deadline-driven continuation

On optimized product e7315df8, host native playback (no FFmpeg worker)
at 15:34:49 measured five intervals: host CPU busy mean 19.56%,
daemon 62.60% of one logical CPU, native VDR 9.44%. The original
native-only observation was 22.15% host and 71.62% daemon; different
background workload/uptime prevents isolating the compiler effect.
Thread 11865 was running at 49.3% of one core. Its later targeted
profile after 5:26 daemon runtime contained 490 cycle samples, zero
lost; 97.33% inclusive under runEpgCacheWarmupWorker ->
continueEpgEnrichment -> enrichEpgIndex -> epgRefreshCandidates ->
sqlite3_step. Journal shows 13,656 events and 344 channels,
1,126 recordings, consecutive recording dirty refreshes and many
~1.85 s artwork prewarm operations. EPG refresh reported
genreIndexed=false: neither success of all metadata writes nor
exhaustion can be inferred from that observation.

The existing one-second continuation is now a rate limit only for
actual due work. Successful EPG cache persistence (including explicit
API refresh) wakes the existing metadata queue for that backend.
Dirty stream hints wake the same condition variable with the existing
120-second debounce. On exhaustion calculate the earliest real
eligibility from the exact provider freshness predicate, event
expiry and moving window entry. A missing resolver/no future eligible
events has no continuation deadline. Pending ETYPES pages retain
one-second pacing and completed snapshots retain 15-minute refresh.
Demand and shutdown retain their existing notification paths.
Differentiate SQLite failure from an empty successful selection;
do not immediately rescan failed persistence in the same drain.
Failure uses the existing 60-second transport retry duration.
No new service, scheduler, schema, admission gate or frontend polling.
Existing fast-path and queue tests cover deadline/expiry, malformed
epochs, successful empty vs SQL failure, backend storage wake and
dirty debounce. Full native compile/CI and repeated real profiling
pending. Recording refresh duplication and artwork prewarm are
separate measured follow-ups; this patch does not change them.

The operator's incremental GCC 15 build of product pin
1fdb866a20d66431532f0da5f0aba371fd5ae8e6 (including the EPG deadline
change 38bac4ec and follow-up regressions) reports WARNING_COUNT=0
and BUILD_RC=0. Canonical runtime-stage.wY4g5EYN sealed 100 files
and 28 directories, deployed with RUNTIME_DEPLOYMENT_MATCH=YES;
service active, PID 15887. Candidate, installed and running SHA256:
463bc6d03dead39bef5c9e52ed05a035f02ad8f7751e4172f189a75dfc74cf59.
Existing backend-agent configuration and optional Music/Image
frontend modules were preserved. Exact product pin workflows all
completed successfully: VDR-Suite CI 47663322154, Recording R2
47663322207, Public-v1 Recording + Genre 47663322152 and VIDAA
47663322246. This confirms build, deployment and CI, not warm-host
CPU reduction or real metadata freshness/parallel playback acceptance.
No repeat installation for the documentation record.

### LIVE-PERF.7 — domain-aware RESTfulAPI change hints

On installed 1fdb866a, 2026-12-06 16:13:34 native playback plus
one Copy FFmpeg worker, ten intervals: host CPU 25.92%, daemon
77.08%, VDR 10.83%, Copy 8.04% of one logical CPU; CPU PSI some
0.716%. Unlike the prior native-only sample this overlaps an
EPG and recording cache refresh; it is not an idle comparison.
PID 15887 at 5:11 runtime, SHA256 matches deployment. TID 15901
50% in top, actual call graph not captured in this run.
The EPG startup refresh succeeded with 13,620 events at 16:09:19;
one Genre continuation failure at 16:09:26. At 16:13:06 a
RESTfulAPI SSE hint preceded simultaneous EPG and recording
refresh; recording provider timed out, retry succeeded at 16:13:39.
Artwork warmup mostly milliseconds in this run, with occasional
~1 s outliers; not proof of complete prewarm optimization.

RESTfulAPI fork master 79b37d60255f74d26500e2136761f446fd383c1c
eventsstreamthread.cpp sends a vdr-change JSON domains array
(channels, recordings, timers, events). Previously the consumer
discarded those domains and requested both heavy refreshes for
every change. Parse the actual payload; events/channels wake EPG,
recordings wake recording cache, timers retain the general change
hint only. Unknown/malformed change hints retain conservative
invalidation, hello and heartbeat do not invalidate. The existing
authoritative change-state recovery remains intact. No plugin
changes, new service or polling. Existing backend runtime test
covers single/mixed/unknown domains and malformed payload.
The actual event domains of the measured incident are unknown;
new bounded boolean diagnostics expose them on future events.

### LIVE-PERF.7 — first observed quiescent EPG worker and write contention

On the still-installed 1fdb866a runtime PID 15887 at 16:19:34,
top reports 95.6% system CPU idle, all 33 daemon threads sleeping,
and the formerly hot thread 15901 at 0.0% CPU. A subsequent
15-second targeted perf recording had no samples. This is the first
observed quiescent state after the deadline-driven EPG change,
not a sustained-load average or full parallel playback acceptance.
The earlier journal confirms eight "SQLite error: database is locked"
messages at 16:09:26 followed by one failed Genre continuation.
The existing candidate loop still resolved and attempted persistence
for all eight candidates after the first failed write. End that drain
on the first persistence failure; leave uncommitted candidates
eligible for the existing 60-second retry. No global SQLite timeout,
transaction ownership, schema or lock policy changes. Regression
uses a competing SQLite writer on the same test database, verifies
one attempted candidate before failure and both candidates processed
after release. The exact competing production connection is not
identified by the generic SQLite log. Full CI and host installation
of this follow-up remain pending.

### LIVE-PERF.7 — eliminate recording metadata detail reads during scheduling

Source inspection confirms the existing 60-second recording metadata
maintenance reconciles inventory and calls full repository.find for
each valid unique recording, even when no enrichment is due. Each
successful full read additionally loads genre/country/network lists,
people and images, which the scheduling predicate never consumes.
At the observed 1,126 recordings this means up to 1,126 full reads per
maintenance pass before child queries, not a measured daily count.
Use one backend-scoped lightweight refresh-state query, preserving
the existing shouldQueue predicate, inventory identities, retry,
positive/negative TTL and queue limits. Missing states are eligible;
failed bulk reads do not masquerade as missing metadata. Skip the
empty write transaction when no metadata identities need deletion;
retain actual stale deletion and report failed inventory scans.
No new cache authority, schema, TTL or background worker.
Existing enrichment regression traces the fresh-inventory path:
two SELECT statements and no detail or empty write transaction.
Native CI and host performance measurements pending.

### LIVE-PERF.7 — reuse artwork-only lookup for Web covers

The existing Web recording metadata image endpoint and recording artwork
prewarm both called VdrRecordingFolderController::getMetadataImage.
Its native branch loaded full detail records, including genres, countries,
networks and cast even for a poster. The device artwork path already uses
DaemonRuntime::readNativeRecordingArtwork and the repository's existing
findArtworkByBackendNativeId projection. Wire that same read owner into
the Web controller at initialization. Only person requests need people.
Keep manual relationship precedence, native gallery ordinal and portrait
selection, validated local file access, and all public/auth scope checks.
Unconfigured standalone controllers retain the original reader.
Regression exercises poster/preferred/gallery without full detail or cast,
person image with cast, unchanged detail, and compatibility fallback.
This removes redundant detail reads, not the original byte validation or
decoder policy; no measured browser speedup is claimed. Native CI pending.

### LIVE-PERF.7 — skip manual cast/profile reads for non-person artwork

The Web binary metadata image route still called the full manual selection
reader before the narrow native artwork lookup. The full reader loads cast
and stored profile facts even for a poster, preferred artwork or gallery.
Pass an explicit includePeople projection through the existing manual
selection owner, retaining the original identity lookup, selected
relationship, schema/active-binding semantics of each read path, and
full detail/portrait defaults. Use it for Web non-person images and
the historical import's existing assignment comparison, which also does
not consume people. No image authorization, cache or metadata mutation
policy change. The existing repository regression traces zero cast/profile
SELECTs for the narrow reads and verifies the full read retains persisted
profiles. The existing Web controller regression checks manual precedence,
native fallback, portrait requests, detail and compatibility fallback.
Full candidate compilation, CI and real browser timing remain to be verified.

### LIVE-PERF.7 — scope manual metadata profile reads to actual consumers

The historical native-info repair batch only uses selected TMDb identity and
title/overview/episode fields. Reuse its existing backend-scoped manual
assignment reader without the cast join, ordering or global profile read.
Active bindings, aliases, selected-assignment semantics and default full
batch behavior remain identical. Individual full Web detail and portrait
reads reuse the assignment-scoped profile projection already used by
Public-v1; there is no longer a global profile scan on individual reads.
Regression traces cover the narrow batch, single detail and stored portraits.

The architecture job on 2433974d reported two unregistered direct SQLite
contract tests, not a production boundary failure. Register exactly the
existing disposable contention and inventory trace fixtures under ADR-0050,
including positive and look-alike negative checks. No production exemption
or disabled guard. Native CI and host measurements remain pending.

### LIVE-PERF.7 — native-only follow-up and failed EPG evidence reads

Operator report: checkout 2433974d, installed and running binary SHA256
bfe7c0093356711c77cde5e764a74b24392a1201bc598623afb05b4f222193d5
match, PID 20247 at 1:36:35 uptime. Checkout plus binary equality alone
are not a complete build provenance proof. Ten ~2.074 s native-only
intervals, four logical CPUs: host CPU mean 7.17%, daemon 4.63%,
native VDR 16.87% of one logical CPU; daemon lifetime mean 4.4%.
No additional FFmpeg worker observed. The earlier baseline was host
22.15% and daemon 71.62% of one core; workloads and durations are not
identical. One generic SQLite lock error from PID 20247 at 16:48:31;
earlier processes also reported nested BEGIN and rollback without a
transaction. The exact competing writer is not identified.
All four push workflows at fc6d4495 completed successfully; this does
not establish that those newer changes were installed on the host.

Source inspection identifies two independent EPG Genre error paths:
a failed persisted evidence read was treated as changed evidence, and
an interrupted source SELECT could be treated as a complete snapshot.
Distinguish current, changed and failed evidence; abort on read failure,
rolling back only an active transaction opened by this batch. Require
successful source completion before any reconciliation or retirement.
Retain normal changed evidence, atomic event batches and existing retry
behavior. Regression injects denied evidence reads and interrupted
source SELECTs, asserts no write transaction and unchanged browse data,
and verifies retry. No SQLite timeout or schema change. Candidate CI
and host validation pending; this is not attribution of the host error.
