#!/usr/bin/env python3
"""Regression tests for the media transcode calibrator policy contract."""

from __future__ import annotations

import importlib.util
import pathlib

ROOT = pathlib.Path(__file__).resolve().parents[2]
MODULE_PATH = ROOT / "tools" / "vdr_suite_media_calibrate.py"

spec = importlib.util.spec_from_file_location("vdr_suite_media_calibrate", MODULE_PATH)
assert spec is not None and spec.loader is not None
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)

assert module.PROFILE_VERSION == 4
assert module.WIZARD_CONTRACT == "vdr-suite-media-calibrate-wizard=2"
assert module.DEFAULT_REAL_SOURCE_SECONDS == 30
assert module.DEFAULT_REAL_SOURCE_START == 15
assert module.DEFAULT_VAAPI_DEVICE == "/dev/dri/renderD128"
assert module.MINIMUM_REALTIME_SPEED == 1.25

choice, measured = module.policy_choice(
    "deinterlace",
    {
        "superfast": 1.03,
        "veryfast": 0.682,
        "faster": 0.507,
        "fast": 0.376,
    },
)
assert choice == "superfast"
assert not measured

choice, measured = module.uhd_policy_choice(
    {
        "superfast": 0.940,
        "veryfast": 0.861,
        "faster": 0.732,
        "fast": 0.633,
    },
    None,
)
assert choice == "unavailable"
assert not measured

choice, measured = module.uhd_policy_choice(
    {
        "superfast": 0.468,
        "veryfast": 0.281,
        "faster": 0.20,
        "fast": 0.15,
    },
    3.825,
)
assert choice == "vaapi"
assert measured

choice, measured = module.uhd_policy_choice(
    {
        "superfast": 1.41,
        "veryfast": 1.28,
        "faster": 1.10,
        "fast": 0.90,
    },
    1.10,
)
assert choice == "veryfast"
assert measured

choice, measured = module.policy_choice(
    "standard",
    {
        "superfast": 2.27,
        "veryfast": 1.79,
        "faster": 1.14,
        "fast": 0.964,
    },
)
assert choice == "veryfast"
assert measured

choice, measured = module.policy_choice(
    "deinterlace",
    {
        "superfast": 1.54,
        "veryfast": 0.992,
        "faster": 0.80,
        "fast": 0.70,
    },
)
assert choice == "superfast"
assert measured

choice, measured = module.policy_choice(
    "deinterlace",
    {
        "superfast": 2.20,
        "veryfast": 1.85,
        "faster": 1.55,
        "fast": 1.31,
    },
)
assert choice == "fast"
assert measured

device = pathlib.Path("/dev/dri/renderD128")
previous = ["version=4", "standard.veryfast=1.790", "deinterlace.veryfast=1.560",
            "uhd-source.vaapi=4.550", "vaapi.device=/dev/dri/renderD128"]
updated = module.merge_live_vaapi_sample(previous, device, 5.91, 20, 15)
assert all(line in updated for line in previous)
assert "deinterlace.vaapi=5.910" in updated
again = module.merge_live_vaapi_sample(updated, device, 2.5, 30, 0)
assert "deinterlace.vaapi=5.910" not in again
assert "deinterlace.vaapi=2.500" in again
for invalid in (["version=3"], ["version=4", "vaapi.device=/dev/dri/renderD129"]):
    try:
        module.merge_live_vaapi_sample(invalid, device, 5.91, 20, 15)
    except RuntimeError:
        pass
    else:
        raise AssertionError("invalid calibration must not replace existing profile")

video = dict(codec_type="video", codec_name="h264", profile="High",
             pix_fmt="yuv420p", field_order="tt", width=1920, height=1080,
             level=41, color_transfer="bt709")
audio = dict(codec_type="audio", codec_name="ac3")
assert module.live_reference_supported({"streams": [video, audio]})
assert not module.live_reference_supported({"streams": [video]})
for changes in (dict(codec_name="hevc"), dict(field_order="progressive"),
                dict(pix_fmt="yuv420p10le"), dict(width=720),
                dict(color_transfer="smpte2084")):
    assert not module.live_reference_supported({"streams": [dict(video, **changes), audio]})
command = module.live_vaapi_command("ffmpeg", pathlib.Path("source.ts"),
    pathlib.Path("out.mp4"), 20, 15, device)
assert module.LIVE_DEINTERLACE_FILTER in command
assert "h264_vaapi" in command and "libx264" not in command
assert "+nobuffer" not in command and "aac" in command
field_command = module.live_vaapi_command("ffmpeg", pathlib.Path("source.ts"),
    pathlib.Path("out.mp4"), 20, 15, device, field_rate=True)
assert module.LIVE_FIELD_DEINTERLACE_FILTER in field_command
assert [i for i,(a,b) in enumerate(zip(command,field_command)) if a!=b] == [command.index(module.LIVE_DEINTERLACE_FILTER)]
assert len(command)==len(field_command)
assert module.live_output_supported({"streams": [
    dict(video, field_order="progressive"), dict(audio, codec_name="aac", channels=2)
], "format": {"duration": "20.01"}}, 20)
assert not module.live_output_supported({"streams": [
    dict(video, field_order="progressive"), dict(audio, codec_name="aac", channels=2)
], "format": {"duration": "1.0"}}, 20)

# Distinct source-specific SD sample must not authorize HD and vice versa.
sd = dict(video, codec_name="mpeg2video", profile="Main", level=8,
          width=720, height=576, sample_aspect_ratio="64:45", display_aspect_ratio="16:9")
assert module.live_reference_supported({"streams": [sd, audio]}, True)
assert not module.live_reference_supported({"streams": [sd, audio]})
assert not module.live_reference_supported({"streams": [video, audio]}, True)
assert not module.live_reference_supported({"streams": [dict(sd, field_order="progressive"), audio]}, True)
sd_profile = module.merge_live_vaapi_sample(updated, device, 13.2, 20, 15, True)
assert all(line in sd_profile for line in updated if line)
assert "live-mpeg2-sd.vaapi=13.200" in sd_profile
assert "deinterlace.vaapi=5.910" in sd_profile
assert "live-mpeg2-sd.vaapi=13.200" in module.merge_live_vaapi_sample(sd_profile, device, 6.0, 20, 15)
sd_output = {"streams": [dict(sd, codec_name="h264", field_order="progressive"), dict(audio, codec_name="aac", channels=2)], "format": {"duration": "20.02"}}
assert module.live_output_supported(sd_output, 20, sd)
sd_output["streams"][0]["display_aspect_ratio"] = "4:3"
assert not module.live_output_supported(sd_output, 20, sd)

# Native format calibration is independent of the previously accepted 1080i
# and MPEG-2 SD samples. Keep SAR/DAR and each format's own measured speed.
h264_sd = dict(video, profile="Main", level=30, width=720, height=576,
               r_frame_rate="25/1", color_transfer="bt470bg",
               sample_aspect_ratio="64:45", display_aspect_ratio="16:9")
key = "live-native.h264.720x576.main.30.25-1.vaapi"
assert module.live_native_calibration_key(h264_sd) == key
assert module.live_reference_supported({"streams": [h264_sd, audio]}, native=True)
for width, height in ((352, 288), (480, 576), (544, 576), (704, 576),
                      (720, 480), (1440, 1080), (1920, 1080)):
    assert module.live_native_calibration_key(dict(h264_sd, width=width, height=height))
for changes in (dict(width=0), dict(height=575), dict(r_frame_rate="0/0"),
                dict(field_order="unknown"), dict(pix_fmt="yuv420p10le"),
                dict(codec_name="hevc"), dict(color_transfer="arib-std-b67")):
    assert not module.live_native_calibration_key(dict(h264_sd, **changes))
native_profile = module.merge_live_vaapi_sample(sd_profile, device, 8.0, 20, 15, native_key=key)
assert all(line in native_profile for line in sd_profile if line)
assert key + "=8.000" in native_profile
assert key + "=8.000" not in module.merge_live_vaapi_sample(native_profile, device, 2.0, 20, 15, native_key=key)
assert module.live_output_supported({"streams": [
    dict(h264_sd, field_order="progressive"), dict(audio, codec_name="aac", channels=2)
], "format": {"duration": "20.02"}}, 20, h264_sd, native=True)
assert not module.live_output_supported({"streams": [
    dict(h264_sd, field_order="progressive", r_frame_rate="50/1"),
    dict(audio, codec_name="aac", channels=2)
], "format": {"duration": "20.02"}}, 20, h264_sd, native=True)

# Real DVB H.264 SD: the nominal timestamp grid can be twice the picture rate.
dvb_sd = dict(h264_sd, r_frame_rate="50/1", avg_frame_rate="25/1",
              sample_aspect_ratio="16:11", display_aspect_ratio="20:11")
dvb_output = {"streams": [
    dict(dvb_sd, field_order="progressive", profile="High", r_frame_rate="25/1",
         avg_frame_rate="3180800/128137"),
    dict(audio, codec_name="aac", channels=2)
], "format": {"duration": "20.021406"}}
assert module.live_native_calibration_key(dvb_sd) == "live-native.h264.720x576.main.30.50-1.vaapi"
assert module.live_output_supported(dvb_output, 20, dvb_sd, native=True)
# Unknown average can use the nominal or half-nominal interlaced cadence.
assert module.live_frame_rate_supported({"r_frame_rate": "25/1"},
                                       dict(dvb_sd, avg_frame_rate="0/0"), 20)
assert module.live_frame_rate_supported({"r_frame_rate": "30000/1001"},
                                       dict(dvb_sd, avg_frame_rate="30000/1001"), 20)
for rate in ("50/1", "12/1", "0/0", "N/A", "garbage"):
    assert not module.live_frame_rate_supported({"r_frame_rate": rate}, dvb_sd, 20)
for changes in (dict(width=704), dict(field_order="tt"),
                dict(sample_aspect_ratio="64:45"), dict(display_aspect_ratio="16:9")):
    bad = dict(dvb_output, streams=[dict(dvb_output["streams"][0], **changes),
                                   dvb_output["streams"][1]])
    assert not module.live_output_supported(bad, 20, dvb_sd, native=True)


# LIVE-PERF.5: generated references retain the exact observed format key and
# never imply that 25/1 synthetic H.264 authorizes 50/1 real DVB material.
import shutil
import tempfile

fixture_cases = {
    "h264-sd": (dict(h264_sd, avg_frame_rate="25/1"), "libx264"),
    "h264-hd": (dict(video, sample_aspect_ratio="1:1",
                     r_frame_rate="25/1", avg_frame_rate="25/1"), "libx264"),
    "mpeg2-sd": (dict(sd, r_frame_rate="25/1", avg_frame_rate="25/1"), "mpeg2video"),
    "h264-sd-704": (dict(h264_sd, width=704, sample_aspect_ratio="16:11",
                         avg_frame_rate="25/1"), "libx264"),
    "h264-sd-544": (dict(h264_sd, width=544, sample_aspect_ratio="32:17",
                         avg_frame_rate="25/1"), "libx264"),
    "h264-hd-1440": (dict(video, width=1440, sample_aspect_ratio="4:3",
                          r_frame_rate="25/1", avg_frame_rate="25/1"), "libx264"),
}
assert set(fixture_cases) == set(module.LIVE_FIXTURES)
for name, (fixture_video, encoder) in fixture_cases.items():
    command = module.live_fixture_command("ffmpeg", name, 15, pathlib.Path("fixture.ts"))
    assert command[command.index("-t") + 1] == "17"
    assert command[command.index("-c:v") + 1] == encoder
    assert command[command.index("-c:a") + 1] == "mp2"
    assert command[-3:] == ["-f", "mpegts", "fixture.ts"]
    assert module.live_fixture_matches(name, fixture_video)
    for changes in (dict(width=352), dict(field_order="progressive"),
                    dict(avg_frame_rate="50/1"), dict(profile="unknown"),
                    dict(sample_aspect_ratio="2:1"), dict(pix_fmt="yuv420p10le")):
        assert not module.live_fixture_matches(name, dict(fixture_video, **changes))

real_key = module.live_native_calibration_key(dvb_sd)
real_profile = module.merge_live_vaapi_sample(sd_profile, device, 13.3, 20, 15,
                                               native_key=real_key)
fixture_profile = module.merge_live_vaapi_sample(
    real_profile, device, 8.0, 15, 0, native_key=key,
    source_kind="generated-live-fixture-v1:h264-sd")
assert real_key + "=13.300" in fixture_profile
assert key + "=8.000" in fixture_profile
assert "# " + key + ".source=generated-live-fixture-v1:h264-sd" in fixture_profile
assert all(line in fixture_profile for line in real_profile if line)

# Exercise actual generator and ffprobe where the optional software encoders
# exist. No GPU or installed performance profile is needed for this test.
ffmpeg = shutil.which("ffmpeg")
ffprobe = shutil.which("ffprobe")
if ffmpeg and ffprobe:
    with tempfile.TemporaryDirectory(prefix="vdr-suite-live-fixture-test-") as temp:
        for name, (_, encoder) in fixture_cases.items():
            if not module.ffmpeg_has_encoder(ffmpeg, encoder):
                print(f"live fixture {name}: skipped (encoder unavailable)")
                continue
            source = module.generate_live_fixture(ffmpeg, name, 1, pathlib.Path(temp))
            probe = module.probe_live_reference(ffprobe, source)
            assert module.live_reference_supported(probe, native=True), probe
            observed = next(s for s in probe["streams"] if s["codec_type"] == "video")
            assert module.live_fixture_matches(name, observed), observed
            assert module.live_native_calibration_key(observed)
            print(f"live fixture {name}: PASS")
else:
    print("live fixture integration: skipped (ffmpeg/ffprobe unavailable)")


# Batch selection is ordered, deduplicated and continues after one format
# fails. Use actual profile merge/write with a simulated measurement here;
# real hardware validation is a separate operator run.
from unittest.mock import patch
import contextlib
import io

with tempfile.TemporaryDirectory(prefix="vdr-suite-batch-test-") as temp:
    root = pathlib.Path(temp)
    profile = root / "profile.conf"
    module.write_profile_lines(profile, real_profile)
    generated_paths = []
    calls = []

    def fake_generate(ffmpeg, name, seconds, directory):
        assert seconds == 15
        generated_paths.append(directory)
        if name == "h264-sd-704":
            raise RuntimeError("fixture unavailable")
        return directory / (name + ".ts")

    def fake_measure(ffmpeg, ffprobe, source, output_profile, seconds, start,
                     render_device, *, native, fixture_name):
        assert native and start == 0 and render_device == device
        assert output_profile == profile
        calls.append(fixture_name)
        observed, _ = fixture_cases[fixture_name]
        observed_key = module.live_native_calibration_key(observed)
        module.write_profile_lines(output_profile, module.merge_live_vaapi_sample(
            output_profile.read_text().splitlines(), device, 2.5, seconds, start,
            native_key=observed_key,
            source_kind="generated-live-fixture-v1:" + fixture_name))
        return 2.5

    stdout, stderr = io.StringIO(), io.StringIO()
    with patch.object(module, "generate_live_fixture", fake_generate), \
         patch.object(module, "calibrate_live_deinterlace", fake_measure), \
         contextlib.redirect_stdout(stdout), contextlib.redirect_stderr(stderr):
        rc = module.calibrate_live_fixtures(
            "ffmpeg", "ffprobe",
            ["h264-sd-544", "h264-sd-704", "h264-sd-544", "h264-hd-1440"],
            profile, 15, device)
    assert rc == 3
    assert calls == ["h264-sd-544", "h264-hd-1440"]
    assert "measured=2 failed=1 total=3" in stdout.getvalue()
    assert "h264-sd-704 FAILED" in stderr.getvalue()
    assert all(not directory.exists() for directory in generated_paths)
    lines = profile.read_text().splitlines()
    assert all(line in lines for line in real_profile if line)
    for name in calls:
        observed_key = module.live_native_calibration_key(fixture_cases[name][0])
        assert observed_key + "=2.500" in lines
    failed_key = module.live_native_calibration_key(fixture_cases["h264-sd-704"][0])
    assert not any(line.startswith(failed_key + "=") for line in lines)
    print("live fixture batch: PASS")


# The installed wizard handshake does not need FFmpeg, a GPU or a profile.
import sys
with patch.object(sys, "argv", ["vdr-suite-media-calibrate", "--wizard-contract"]), \
     patch.object(module.shutil, "which", side_effect=AssertionError("unexpected tool probe")), \
     contextlib.redirect_stdout(io.StringIO()) as handshake:
    assert module.main() == 0
assert handshake.getvalue() == "vdr-suite-media-calibrate-wizard=2\n"
print("wizard contract: PASS")


# Wizard preview exercises the real staging/merge contract with simulated
# benchmark output; do not require a render node or repeat hardware measurements.
with tempfile.TemporaryDirectory(prefix="vdr-suite-wizard-test-") as temp:
    root = pathlib.Path(temp)
    active = root / "active.conf"
    candidate = root / "candidate.conf"
    module.write_profile_lines(active, real_profile)
    before = active.read_bytes()
    with contextlib.redirect_stdout(io.StringIO()) as preview_log:
        assert module.wizard_preview(active, candidate, 6, 15, device, True) == 0
    assert active.read_bytes() == before
    assert candidate.read_text().splitlines() == active.read_text().splitlines()
    assert '"liveStatus": "skipped"' in preview_log.getvalue()
    assert '"sourceChanged": false' in preview_log.getvalue()
    try:
        module.wizard_preview(active, active, 6, 15, device, True)
    except RuntimeError:
        pass
    else:
        raise AssertionError("preview must not alias active profile")
    legacy = root / "legacy.conf"
    legacy.write_text("version=3\nstandard.veryfast=2.000\n" + key + "=90.000\n")
    with contextlib.redirect_stdout(io.StringIO()):
        assert module.wizard_preview(legacy, candidate, 6, 15, device, True) == 0
    assert legacy.read_text().startswith("version=3\n")
    assert candidate.read_text().splitlines() == ["version=4", "standard.veryfast=2.000"]
    assert key + "=90.000" in legacy.read_text()
    prepared, bound = module.wizard_profile_lines(["version=4", key + "=90.000", "deinterlace.vaapi=9.000", "standard.fast=2.000"])
    assert bound is None and prepared == ["version=4", "standard.fast=2.000"]
    prepared, bound = module.wizard_profile_lines(["version=4", "vaapi.device=/dev/dri/renderD129", key + "=8.000"])
    assert bound == "/dev/dri/renderD129" and key + "=8.000" in prepared

    def fake_base(args):
        assert "--no-vaapi" in args
        module.write_profile_lines(pathlib.Path(args[args.index("--output") + 1]),
                                   ["version=4", "standard.veryfast=2.000", ""])
        return 0

    missing = root / "missing.conf"
    with patch.object(module, "main", fake_base), contextlib.redirect_stdout(io.StringIO()):
        assert module.wizard_preview(missing, candidate, 6, 15, device, True) == 0
    assert not missing.exists()
    assert "standard.veryfast=2.000" in candidate.read_text()
    # Existing exact measured key is preserved before any VAAPI benchmark.
    observed = fixture_cases["h264-sd"][0]
    module.write_profile_lines(candidate, fixture_profile)
    with patch.object(module, "probe_live_reference",
                      return_value={"streams": [observed, audio]}), \
         patch.object(module.subprocess, "run", side_effect=AssertionError("unexpected benchmark")), \
         contextlib.redirect_stdout(io.StringIO()):
        assert module.calibrate_live_deinterlace(
            "ffmpeg", "ffprobe", root / "unused.ts", candidate, 15, 0, device,
            native=True, fixture_name="h264-sd", preserve_existing=True) is None
    assert key + "=8.000" in candidate.read_text()
    assert real_key + "=13.300" in candidate.read_text()
print("wizard preview: PASS")


# First-run uses the real staged initialization path with simulated
# benchmark output. Existing files (including invalid/old profiles) are
# never changed, and failure/partial results are handled independently.
with tempfile.TemporaryDirectory(prefix="vdr-suite-first-run-test-") as temp:
    root = pathlib.Path(temp)
    active = root / "state" / "active.conf"
    def base_measure(args):
        assert "--no-vaapi" in args
        module.write_profile_lines(pathlib.Path(args[args.index("--output") + 1]),
                                   ["version=4", "standard.veryfast=2.000", ""])
        return 0
    with patch.object(module, "main", base_measure), contextlib.redirect_stdout(io.StringIO()) as log:
        assert module.first_run_calibrate(active, 6, 15, None, True) == 0
    assert "MEDIA_FIRST_RUN=CREATED" in log.getvalue()
    assert active.read_text() == "version=4\nstandard.veryfast=2.000\n"
    before = active.read_bytes()
    with patch.object(module, "wizard_preview", side_effect=AssertionError("unexpected benchmark")), \
         contextlib.redirect_stdout(io.StringIO()) as log, \
         patch.dict(module.os.environ, {"VDR_SUITE_MEDIA_TRANSCODE_PROFILE": str(active)}):
        assert module.main(["--first-run"]) == 0
    assert "MEDIA_FIRST_RUN=PROFILE_PRESENT" in log.getvalue()
    assert active.read_bytes() == before
    missing = root / "missing.conf"
    with patch.object(module, "wizard_preview", return_value=3), \
         contextlib.redirect_stderr(io.StringIO()):
        assert module.first_run_calibrate(missing, 6, 15, None, True) == 3
    assert not missing.exists()
    def partial(source, candidate, *args):
        module.write_profile_lines(candidate, ["version=4", "standard.veryfast=2.000", ""])
        return 3
    with patch.object(module, "wizard_preview", partial), contextlib.redirect_stdout(io.StringIO()) as log:
        assert module.first_run_calibrate(missing, 6, 15, None, False) == 0
    assert "MEDIA_FIRST_RUN=PARTIAL" in log.getvalue()
    assert missing.is_file()
    concurrent = root / "concurrent.conf"
    def appeared(source, candidate, *args):
        source.write_text("operator-owned profile\n")
        module.write_profile_lines(candidate, ["version=4", "standard.veryfast=2.000", ""])
        return 0
    with patch.object(module, "wizard_preview", appeared), contextlib.redirect_stdout(io.StringIO()):
        assert module.first_run_calibrate(concurrent, 6, 15, None, True) == 0
    assert concurrent.read_text() == "operator-owned profile\n"
    assert not list(root.rglob(".media-first-run-*"))
print("first-run calibration: PASS")


# Verify actual packet timestamps rather than trusting a nominal FPS tag.
def cadence_probe(fps, missing=False):
    v = [dict(stream_index=0, pts_time=str(i/fps), duration_time=str(1/fps))
         for i in range(fps*15) if not (missing and i==fps)]
    a = [dict(stream_index=1, pts_time=str(.02+i*.02), duration_time=".02")
         for i in range(750)]
    return dict(streams=[dict(index=0,codec_type="video",r_frame_rate="50/1",level=42),
                         dict(index=1,codec_type="audio")],packets=v+a)
for fps in (25,50):
    m = module.live_cadence_metrics(cadence_probe(fps), fps, 15)
    assert m["cadence_matches"] and m["video_packets"] == fps*15
    assert m["measured_fps"] == fps and m["audio_minus_video_start_ms"] == 20
    assert not module.live_cadence_metrics(cadence_probe(fps,True),fps,15)["cadence_matches"]
assert not module.live_cadence_metrics(cadence_probe(25),50,15)["cadence_matches"]
# Real fMP4 AAC priming can alter the first video interval. Interior
# timing and total count remain independent of that start offset.
primed = cadence_probe(50)
for packet in primed["packets"]:
    if packet["stream_index"] == 0 and float(packet["pts_time"]) > 0:
        packet["pts_time"] = str(float(packet["pts_time"]) + .041406)
p = module.live_cadence_metrics(primed,50,15)
assert p["cadence_matches"] and p["first_video_gap_ms"] == 61.406
assert p["max_steady_video_gap_ms"] == 20
print("live cadence packet metrics: PASS")

# Exercise the exact packet probe and metrics on real muxed DVB-style
# material without requiring a VAAPI device in hosted CI. This is a
# software reference only, not hardware throughput evidence.
if shutil.which("ffmpeg") and shutil.which("ffprobe"):
    with tempfile.TemporaryDirectory(prefix="vdr-suite-cadence-test-") as temp:
        root = pathlib.Path(temp)
        source = root / "input.ts"
        module.run_checked(["ffmpeg","-v","error","-f","lavfi","-i",
            "testsrc2=size=720x576:rate=50","-f","lavfi","-i",
            "sine=frequency=440:sample_rate=48000","-t","4","-vf",
            "tinterlace=mode=interleave_top,setfield=tff","-c:v","mpeg2video",
            "-flags","+ilme+ildct","-top","1","-c:a","mp2","-f","mpegts",str(source)],
            60,"cadence source fixture")
        for mode, fps in (("send_frame",25),("send_field",50)):
            output = root / (mode + ".mp4")
            module.run_checked(["ffmpeg","-v","error","-i",str(source),
                "-map","0:v:0","-map","0:a:0","-vf",
                "bwdif=mode="+mode+":parity=auto:deint=interlaced",
                "-c:v","libx264","-preset","superfast","-tune","zerolatency",
                "-crf","20","-c:a","aac","-b:a","192k","-ac","2",
                "-f","mp4","-movflags","+empty_moov+default_base_moof+frag_keyframe+omit_tfhd_offset",
                "-frag_duration","250000","-min_frag_duration","100000",
                "-flush_packets","1",str(output)],60,"cadence software fixture")
            probe = module.subprocess.check_output(["ffprobe","-v","error","-show_packets",
                "-show_entries","stream=index,codec_type,codec_name,width,height,field_order,pix_fmt,channels,level,r_frame_rate,sample_aspect_ratio,display_aspect_ratio:format=duration:packet=stream_index,pts_time,duration_time",
                "-of","json",str(output)],text=True,timeout=30)
            metrics = module.live_cadence_metrics(module.json.loads(probe),fps,4)
            assert metrics["cadence_matches"], metrics
            # FFmpeg releases may differ by one decoded frame at the clip edge.
            # The production metric still requires correct steady intervals.
            assert abs(metrics["video_packets"] - fps*4) <= 2, metrics
            print(f"software {mode}: {metrics}", flush=True)
        print("live cadence real software fMP4: PASS")
        source422 = root / "422.ts"
        module.run_checked(["ffmpeg","-v","error","-f","lavfi","-i",
            "testsrc2=size=720x576:rate=50","-t","2","-vf",
            "format=yuv422p,tinterlace=mode=interleave_top,setfield=tff",
            "-c:v","mpeg2video","-pix_fmt","yuv422p","-profile:v","0",
            "-flags","+ilme+ildct","-top","1","-f","mpegts",str(source422)],
            60,"MPEG-2 4:2:2 source")
        output420 = root / "420.mp4"
        module.run_checked(["ffmpeg","-v","error","-i",str(source422),
            "-vf","bwdif=mode=send_frame:parity=auto:deint=interlaced",
            "-c:v","libx264","-preset","superfast","-tune","zerolatency",
            "-crf","20","-pix_fmt","yuv420p","-f","mp4",str(output420)],
            60,"existing software 4:2:2 fallback")
        probe422 = module.probe_live_reference("ffprobe",source422)
        v422 = next(s for s in probe422["streams"] if s["codec_type"]=="video")
        assert v422["codec_name"]=="mpeg2video" and v422["pix_fmt"]=="yuv422p"
        assert not module.live_native_calibration_key(v422)
        checked = module.subprocess.check_output(["ffprobe","-v","error",
            "-select_streams","v:0","-show_entries",
            "stream=codec_name,pix_fmt,field_order,r_frame_rate","-of","json",
            str(output420)],text=True,timeout=30)
        v420 = module.json.loads(checked)["streams"][0]
        assert v420 == dict(codec_name="h264",pix_fmt="yuv420p",
                            field_order="progressive",r_frame_rate="25/1"), v420
        print("live MPEG-2 4:2:2 software fallback: PASS")
