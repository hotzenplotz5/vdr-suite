#!/usr/bin/env python3
"""Calibrate VDR-Suite video-transcode workloads for auto policy."""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import time
from fractions import Fraction
from typing import Dict, Optional

PRESETS = ("superfast", "veryfast", "faster", "fast")
QUALITY_ORDER = ("fast", "faster", "veryfast", "superfast")
MINIMUM_REALTIME_SPEED = 1.25
PROFILE_VERSION = 4
WIZARD_CONTRACT = "vdr-suite-media-calibrate-wizard=2"
DEFAULT_REAL_SOURCE_SECONDS = 30
DEFAULT_REAL_SOURCE_START = 15
DEFAULT_VAAPI_DEVICE = "/dev/dri/renderD128"
SPEED_RE = re.compile(r"speed=\s*([0-9]+(?:\.[0-9]+)?)x")

WORKLOADS = {
    "standard": {"filter": "scale=1920:1080", "fallback": "veryfast"},
    "deinterlace": {
        "filter": (
            "bwdif=mode=send_frame:parity=auto:deint=all,"
            "scale=1920:1080"
        ),
        "fallback": "superfast",
    },
    "uhd-source": {"filter": "scale=1920:1080", "fallback": "veryfast"},
}


def run_checked(command: list[str], timeout: int, description: str) -> None:
    completed = subprocess.run(
        command,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.PIPE,
        text=True,
        timeout=timeout,
        check=False,
    )
    if completed.returncode != 0:
        tail = "\n".join(completed.stderr.splitlines()[-12:])
        raise RuntimeError(f"{description} failed:\n{tail}")


def ffmpeg_has_encoder(ffmpeg: str, encoder: str) -> bool:
    completed = subprocess.run(
        [ffmpeg, "-hide_banner", "-encoders"],
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        timeout=30,
        check=False,
    )
    if completed.returncode != 0:
        return False
    return any(
        line.split()[1:2] == [encoder]
        for line in completed.stdout.splitlines()
        if line.strip()
    )


def resolve_reference(path_text: Optional[str]) -> Optional[pathlib.Path]:
    if not path_text:
        return None
    path = pathlib.Path(path_text)
    if path.is_dir():
        segments = sorted(path.glob("[0-9][0-9][0-9][0-9][0-9].ts"))
        if not segments:
            raise RuntimeError(f"no VDR TS segment found below {path}")
        path = segments[0]
    if not path.is_file():
        raise RuntimeError(f"reference source is not a regular file: {path}")
    return path.resolve()


def generate_fixture(
    ffmpeg: str,
    workload: str,
    seconds: int,
    root: pathlib.Path,
    has_libx265: bool,
) -> Optional[pathlib.Path]:
    duration = seconds + 2
    output = root / f"{workload}.mkv"
    base = [ffmpeg, "-hide_banner", "-v", "error", "-y", "-f", "lavfi"]

    if workload == "standard":
        command = base + [
            "-i", "testsrc2=size=1920x1080:rate=25",
            "-t", str(duration), "-an",
            "-c:v", "libx264", "-preset", "ultrafast", "-crf", "18",
            "-pix_fmt", "yuv420p", str(output),
        ]
    elif workload == "deinterlace":
        command = base + [
            "-i", "testsrc2=size=1920x1080:rate=50",
            "-t", str(duration), "-an",
            "-vf", "tinterlace=mode=interleave_top",
            "-c:v", "libx264", "-preset", "ultrafast", "-crf", "18",
            "-flags", "+ilme+ildct", "-x264-params", "tff=1",
            "-pix_fmt", "yuv420p", str(output),
        ]
    elif workload == "uhd-source":
        if not has_libx265:
            return None
        command = base + [
            "-i", "testsrc2=size=3840x2160:rate=25",
            "-t", str(duration), "-an",
            "-c:v", "libx265", "-preset", "ultrafast", "-crf", "20",
            "-x265-params", "log-level=error", "-pix_fmt", "yuv420p",
            str(output),
        ]
    else:
        raise RuntimeError(f"unknown workload: {workload}")

    run_checked(
        command,
        timeout=max(120, duration * 30),
        description=f"fixture generation for {workload}",
    )
    return output


# Versioned synthetic DVB-like references. The actual probe, not the
# fixture name, determines the exact native calibration key.
LIVE_FIXTURES = {
    "h264-sd": ("720x576", "libx264", "main", "3.0", "64/45"),
    "h264-hd": ("1920x1080", "libx264", "high", "4.1", "1/1"),
    "mpeg2-sd": ("720x576", "mpeg2video", "main", "main", "64/45"),
    "h264-sd-704": ("704x576", "libx264", "main", "3.0", "16/11"),
    "h264-sd-544": ("544x576", "libx264", "main", "3.0", "32/17"),
    "h264-hd-1440": ("1440x1080", "libx264", "high", "4.1", "4/3"),
}


def live_fixture_command(ffmpeg: str, name: str, seconds: int,
                         output: pathlib.Path) -> list[str]:
    size, encoder, profile, level, sar = LIVE_FIXTURES[name]
    codec_options = (
        ["-preset", "veryfast", "-crf", "18", "-x264-params", "tff=1"]
        if encoder == "libx264" else
        ["-b:v", "6M", "-maxrate", "8M", "-bufsize", "1835008", "-top", "1"]
    )
    return [
        ffmpeg, "-nostdin", "-hide_banner", "-v", "error", "-y",
        "-f", "lavfi", "-i", f"testsrc2=size={size}:rate=50",
        "-f", "lavfi", "-i", "sine=frequency=1000:sample_rate=48000",
        "-t", str(seconds + 2),
        "-vf", f"tinterlace=mode=interleave_top,setsar={sar}",
        "-c:v", encoder, "-profile:v", profile, "-level:v", level,
        "-flags", "+ilme+ildct", *codec_options,
        "-pix_fmt", "yuv420p", "-c:a", "mp2", "-b:a", "192k", "-ac", "2",
        "-f", "mpegts", str(output),
    ]


def generate_live_fixture(ffmpeg: str, name: str, seconds: int,
                          root: pathlib.Path) -> pathlib.Path:
    output = root / f"{name}.ts"
    run_checked(live_fixture_command(ffmpeg, name, seconds, output),
                timeout=max(120, (seconds + 2) * 30),
                description=f"live fixture generation for {name}")
    return output


def live_fixture_matches(name: str, video: dict) -> bool:
    size, encoder, profile, level, sar = LIVE_FIXTURES[name]
    width, height = (int(value) for value in size.split("x"))
    return (
        video.get("codec_name") == ("h264" if encoder == "libx264" else encoder)
        and video.get("profile") == profile.capitalize()
        and video.get("level") == (int(level.replace(".", "")) if encoder == "libx264" else 8)
        and (video.get("width"), video.get("height")) == (width, height)
        and video.get("sample_aspect_ratio") == sar.replace("/", ":")
        and positive_frame_rate(video.get("avg_frame_rate")) == Fraction(25)
        and bool(live_native_calibration_key(video))
    )


def speed_from_completed(
    completed: subprocess.CompletedProcess[str], description: str
) -> float:
    speeds = [float(match.group(1)) for match in SPEED_RE.finditer(completed.stderr)]
    if not speeds:
        raise RuntimeError(f"ffmpeg produced no speed metric for {description}")
    return speeds[-1]


def benchmark(
    ffmpeg: str,
    workload: str,
    preset: str,
    seconds: int,
    source: pathlib.Path,
    include_audio: bool,
    start_seconds: int,
) -> float:
    command = [
        ffmpeg, "-hide_banner", "-stats", "-stats_period", "0.5",
        "-v", "warning",
    ]
    if start_seconds > 0:
        command += ["-ss", str(start_seconds)]
    command += ["-i", str(source), "-map", "0:v:0"]
    if include_audio:
        command += ["-map", "0:a:0?"]
    command += [
        "-t", str(seconds), "-sn",
        "-c:v", "libx264", "-preset", preset, "-crf", "20",
        "-vf", WORKLOADS[workload]["filter"], "-pix_fmt", "yuv420p",
    ]
    if include_audio:
        command += ["-c:a", "aac", "-b:a", "192k", "-ac", "2"]
    else:
        command += ["-an"]
    command += ["-f", "null", "-"]

    completed = subprocess.run(
        command,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.PIPE,
        text=True,
        timeout=max(60, seconds * 20),
        check=False,
    )
    if completed.returncode != 0:
        tail = "\n".join(completed.stderr.splitlines()[-12:])
        raise RuntimeError(
            f"ffmpeg benchmark failed for {workload}/{preset}:\n{tail}"
        )
    return speed_from_completed(completed, f"{workload}/{preset}")


def benchmark_vaapi_uhd(
    ffmpeg: str,
    seconds: int,
    source: pathlib.Path,
    include_audio: bool,
    start_seconds: int,
    device: pathlib.Path,
) -> float:
    command = [
        ffmpeg, "-hide_banner", "-stats", "-stats_period", "0.5",
        "-v", "warning",
        "-init_hw_device", f"vaapi=va:{device}",
        "-filter_hw_device", "va",
        "-hwaccel", "vaapi",
        "-hwaccel_device", "va",
        "-hwaccel_output_format", "vaapi",
    ]
    if start_seconds > 0:
        command += ["-ss", str(start_seconds)]
    command += ["-i", str(source), "-map", "0:v:0"]
    if include_audio:
        command += ["-map", "0:a:0?"]
    command += [
        "-t", str(seconds), "-sn",
        "-c:v", "h264_vaapi", "-qp", "22",
        "-vf", "scale_vaapi=w=1920:h=1080:format=nv12",
    ]
    if include_audio:
        command += ["-c:a", "aac", "-b:a", "192k", "-ac", "2"]
    else:
        command += ["-an"]
    command += ["-f", "null", "-"]

    completed = subprocess.run(
        command,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.PIPE,
        text=True,
        timeout=max(60, seconds * 20),
        check=False,
    )
    if completed.returncode != 0:
        tail = "\n".join(completed.stderr.splitlines()[-12:])
        raise RuntimeError(f"ffmpeg benchmark failed for uhd-source/vaapi:\n{tail}")
    return speed_from_completed(completed, "uhd-source/vaapi")


def policy_choice(workload: str, samples: Dict[str, float]) -> tuple[str, bool]:
    for preset in QUALITY_ORDER:
        if samples.get(preset, 0.0) >= MINIMUM_REALTIME_SPEED:
            return preset, True
    return str(WORKLOADS[workload]["fallback"]), False


def uhd_policy_choice(
    samples: Dict[str, float], vaapi_speed: Optional[float]
) -> tuple[str, bool]:
    if vaapi_speed is not None and vaapi_speed >= MINIMUM_REALTIME_SPEED:
        return "vaapi", True
    for preset in QUALITY_ORDER:
        if samples.get(preset, 0.0) >= MINIMUM_REALTIME_SPEED:
            return preset, True
    return "unavailable", False


def write_profile(
    path: pathlib.Path,
    results: Dict[str, Dict[str, float]],
    hardware_results: Dict[str, Dict[str, float]],
    source_kinds: Dict[str, str],
    durations: Dict[str, int],
    starts: Dict[str, int],
    vaapi_device: pathlib.Path,
) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    lines = [
        "# Generated by vdr-suite-media-calibrate.",
        "# Measurements include source decode plus workload transform and encode.",
        f"version={PROFILE_VERSION}",
    ]
    for workload in WORKLOADS:
        if workload not in results:
            continue
        lines.append(f"# {workload}.source={source_kinds[workload]}")
        lines.append(f"# {workload}.start={starts[workload]}")
        lines.append(f"# {workload}.seconds={durations[workload]}")
        for preset in PRESETS:
            lines.append(f"{workload}.{preset}={results[workload][preset]:.3f}")
        for backend, speed in hardware_results.get(workload, {}).items():
            lines.append(f"{workload}.{backend}={speed:.3f}")
    if any(hardware_results.values()):
        lines.append(f"vaapi.device={vaapi_device}")
    lines.append("")

    write_profile_lines(path, lines)


def write_profile_lines(path: pathlib.Path, lines: list[str]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    handle = tempfile.NamedTemporaryFile(
        mode="w", encoding="utf-8", dir=str(path.parent),
        prefix=f".{path.name}.", delete=False,
    )
    temporary = pathlib.Path(handle.name)
    try:
        with handle:
            handle.write("\n".join(lines))
            handle.flush()
            os.fsync(handle.fileno())
        os.chmod(temporary, 0o644)
        os.replace(temporary, path)
    finally:
        if temporary.exists():
            temporary.unlink()


# Native live calibration uses the same filter as production and does not
# activate recording deinterlacing.
LIVE_DEINTERLACE_FILTER = (
    "deinterlace_vaapi=mode=default:rate=frame:auto=1,scale_vaapi=format=nv12"
)
LIVE_FIELD_DEINTERLACE_FILTER = LIVE_DEINTERLACE_FILTER.replace("rate=frame", "rate=field")


def probe_live_reference(ffprobe: str, source: pathlib.Path) -> dict:
    completed = subprocess.run(
        [ffprobe, "-v", "error", "-f", "mpegts", "-show_entries",
         "stream=codec_type,codec_name,profile,pix_fmt,field_order,width,height,level,color_transfer,r_frame_rate,avg_frame_rate,sample_aspect_ratio,display_aspect_ratio",
         "-of", "json", str(source)],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
        timeout=30, check=False,
    )
    if completed.returncode != 0:
        raise RuntimeError("live deinterlace reference probe failed")
    return json.loads(completed.stdout)


def live_native_calibration_key(video: dict) -> str:
    codec = video.get("codec_name")
    profile = video.get("profile")
    level = video.get("level")
    width, height = video.get("width"), video.get("height")
    profiles = {"High": "high", "Main": "main", "Baseline": "baseline",
                "Constrained Baseline": "constrained-baseline"}
    if not (isinstance(level, int) and (
            (codec == "h264" and profile in profiles and 0 < level <= 42)
            or (codec == "mpeg2video" and profile == "Main" and level == 8))):
        return ""
    if not all(isinstance(n, int) and n > 0 and n % 2 == 0 for n in (width, height)):
        return ""
    if (video.get("pix_fmt") != "yuv420p"
            or video.get("field_order") not in ("tt", "bb", "tb", "bt")
            or video.get("color_transfer", "unknown") not in (
                "", "unknown", "unspecified", "bt709", "smpte170m", "bt470m",
                "bt470bg", "iec61966-2-1")):
        return ""
    rate = video.get("r_frame_rate", "").split("/")
    if len(rate) != 2 or not all(n.isascii() and n.isdecimal() and
                                0 < int(n) <= 2147483647 for n in rate):
        return ""
    return f"live-native.{codec}.{width}x{height}.{profiles[profile]}.{level}.{rate[0]}-{rate[1]}.vaapi"


def live_reference_supported(probe: dict, mpeg2_sd: bool = False, native: bool = False) -> bool:
    streams = probe.get("streams", [])
    video = next((s for s in streams if s.get("codec_type") == "video"), {})
    if native:
        return bool(live_native_calibration_key(video)) and any(s.get("codec_type") == "audio" for s in streams)
    codec_supported = (
        video.get("codec_name") == "mpeg2video"
        and video.get("profile") == "Main"
        and video.get("level") == 8
        and video.get("width") == 720
        and video.get("height") == 576
        and video.get("display_aspect_ratio") in ("4:3", "16:9")
    ) if mpeg2_sd else (
        video.get("codec_name") == "h264"
        and video.get("profile") in ("High", "Main", "Baseline", "Constrained Baseline")
        and video.get("width") == 1920
        and video.get("height") == 1080
        and 0 < video.get("level", 0) <= 42
    )
    return (
        codec_supported
        and video.get("pix_fmt") == "yuv420p"
        and video.get("field_order") in ("tt", "bb", "tb", "bt")
        and video.get("color_transfer", "unknown") in (
            "", "unknown", "unspecified", "bt709", "smpte170m",
            "bt470m", "bt470bg", "iec61966-2-1",
        )
        and any(s.get("codec_type") == "audio" for s in streams)
    )


def live_vaapi_command(
    ffmpeg: str, source: pathlib.Path, output: pathlib.Path, seconds: int,
    start_seconds: int, device: pathlib.Path, *, field_rate: bool = False,
) -> list[str]:
    command = [
        ffmpeg, "-nostdin", "-hide_banner", "-y", "-stats", "-stats_period", "0.5",
        "-v", "warning", "-init_hw_device", f"vaapi=va:{device}",
        "-filter_hw_device", "va", "-hwaccel", "vaapi", "-hwaccel_device", "va",
        "-hwaccel_output_format", "vaapi",
    ]
    if start_seconds > 0:
        command += ["-ss", str(start_seconds)]
    return command + [
        "-analyzeduration", "1000000", "-probesize", "1048576",
        "-f", "mpegts", "-i", str(source), "-t", str(seconds),
        "-map", "0:v:0?", "-map", "0:a:0?", "-sn",
        "-c:v", "h264_vaapi", "-qp", "22", "-bf", "0",
        "-vf", LIVE_FIELD_DEINTERLACE_FILTER if field_rate else LIVE_DEINTERLACE_FILTER,
        "-c:a", "aac", "-b:a", "192k", "-ac", "2",
        "-f", "mp4", "-movflags", "+empty_moov+default_base_moof+frag_keyframe+omit_tfhd_offset",
        "-frag_duration", "250000", "-min_frag_duration", "100000",
        "-flush_packets", "1", str(output),
    ]


def positive_frame_rate(value: object) -> Fraction | None:
    try:
        rate = Fraction(value) if isinstance(value, str) else None
    except (ValueError, ZeroDivisionError):
        return None
    return rate if rate is not None and rate > 0 else None


def live_frame_rate_supported(video: dict, reference: dict, seconds: int) -> bool:
    # r_frame_rate is a nominal timestamp grid, not necessarily the actual
    # picture cadence. Interlaced DVB can report r=50/1, avg=25/1.
    # rate=frame produces one progressive picture per decoded source frame.
    output = positive_frame_rate(video.get("r_frame_rate"))
    average = positive_frame_rate(reference.get("avg_frame_rate"))
    if output is None:
        return False
    if average is not None:
        # Allow one frame of estimation error over the measured interval.
        return abs(output - average) * seconds <= 1
    nominal = positive_frame_rate(reference.get("r_frame_rate"))
    return nominal is not None and (output == nominal or (
        reference.get("field_order") in ("tt", "bb", "tb", "bt")
        and output == nominal / 2))


def live_output_supported(probe: dict, seconds: int, reference: dict | None = None, native: bool = False) -> bool:
    streams = probe.get("streams", [])
    video = next((s for s in streams if s.get("codec_type") == "video"), {})
    audio = next((s for s in streams if s.get("codec_type") == "audio"), {})
    duration = float(probe.get("format", {}).get("duration", 0))
    return (
        video.get("codec_name") == "h264"
        and video.get("field_order") == "progressive"
        and video.get("pix_fmt") == "yuv420p"
        and video.get("width") == (reference["width"] if reference else 1920)
        and video.get("height") == (reference["height"] if reference else 1080)
        and (not reference or (
            all(reference.get(key) in (None, "", "N/A", "0:1") or
                video.get(key) == reference.get(key)
                for key in ("display_aspect_ratio", "sample_aspect_ratio"))
        ))
        and (not native or (reference is not None and
             live_frame_rate_supported(video, reference, seconds)))
        and audio.get("codec_name") == "aac" and audio.get("channels") == 2
        and math.isfinite(duration) and duration >= seconds - 0.5
    )



def live_cadence_metrics(probe: dict, expected_fps: int, seconds: int) -> dict:
    """Measure packet presentation cadence, not merely the nominal rate tag."""
    streams = probe.get("streams", [])
    video = next(s for s in streams if s.get("codec_type") == "video")
    audio = next(s for s in streams if s.get("codec_type") == "audio")
    def timeline(stream):
        packets = [p for p in probe.get("packets", [])
                   if p.get("stream_index") == stream["index"]]
        values = sorted((float(p["pts_time"]), float(p["duration_time"])) for p in packets)
        if len(values) < 2 or not all(math.isfinite(t) and math.isfinite(d) and d > 0
                                      for t, d in values):
            raise RuntimeError("invalid or missing packet timestamps")
        return values
    v, a = timeline(video), timeline(audio)
    gaps = [right[0] - left[0] for left, right in zip(v, v[1:])]
    duration = max(t + d for t, d in v) - v[0][0]
    # The empty-moov fMP4 muxer can offset the first video interval when
    # accommodating AAC priming. Report it separately, not as steady-state
    # loss. Still require the expected picture count over the whole sample.
    steady = gaps[1:]
    fps = len(steady) / sum(steady) if steady and sum(steady) > 0 else 0
    expected_gap = 1 / expected_fps
    irregular = sum(abs(g - expected_gap) > .001 for g in steady)
    return {
        "video_packets": len(v), "measured_fps": round(fps, 3),
        "nominal_fps": video.get("r_frame_rate"), "h264_level": video.get("level"),
        "duration_seconds": round(duration, 3),
        "irregular_video_intervals": irregular,
        "first_video_gap_ms": round(gaps[0] * 1000, 3),
        "max_video_gap_ms": round(max(gaps) * 1000, 3),
        "max_steady_video_gap_ms": round(max(steady, default=0) * 1000, 3),
        "audio_minus_video_start_ms": round((a[0][0] - v[0][0]) * 1000, 3),
        "audio_minus_video_end_ms": round((max(t+d for t,d in a) -
                                          max(t+d for t,d in v)) * 1000, 3),
        "cadence_matches": (abs(fps-expected_fps) <= .1 and irregular == 0
                            and gaps[0] > 0 and abs(len(v)-expected_fps*seconds) <= 2
                            and abs(duration-seconds) <= .5),
    }


def compare_live_cadence(ffmpeg: str, ffprobe: str, source: pathlib.Path,
                         seconds: int, start_seconds: int, device: pathlib.Path) -> dict:
    """Offline A/B only: no performance profile read, write or activation."""
    reference = probe_live_reference(ffprobe, source)
    video = next((s for s in reference.get("streams", []) if s.get("codec_type") == "video"), {})
    if not live_reference_supported(reference, native=True) or positive_frame_rate(
            video.get("avg_frame_rate")) != Fraction(25):
        raise RuntimeError("cadence comparison needs a supported 25i SDR reference with audio")
    results = {}
    with tempfile.TemporaryDirectory(prefix="vdr-suite-live-cadence-") as temp:
        for mode, fps in (("frame", 25), ("field", 50)):
            output = pathlib.Path(temp) / (mode + ".mp4")
            start = time.monotonic()
            completed = subprocess.run(
                live_vaapi_command(ffmpeg, source, output, seconds, start_seconds, device,
                                   field_rate=(mode == "field")),
                stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True,
                timeout=max(60, seconds * 20), check=False)
            elapsed = time.monotonic() - start
            if completed.returncode != 0:
                raise RuntimeError(f"{mode} benchmark failed:\n" +
                                   "\n".join(completed.stderr.splitlines()[-12:]))
            checked = subprocess.run(
                [ffprobe, "-v", "error", "-show_packets", "-show_entries",
                 "stream=index,codec_type,codec_name,width,height,field_order,pix_fmt,channels,level,r_frame_rate,sample_aspect_ratio,display_aspect_ratio:format=duration:packet=stream_index,pts_time,duration_time",
                 "-of", "json", str(output)],
                stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
                timeout=60, check=False)
            if checked.returncode != 0:
                raise RuntimeError(f"{mode} output probe failed: {checked.stderr}")
            probe = json.loads(checked.stdout)
            metrics = live_cadence_metrics(probe, fps, seconds)
            metrics["format_matches"] = live_output_supported(probe, seconds, video)
            metrics["speed_x"] = speed_from_completed(completed, "live-cadence/" + mode)
            metrics["elapsed_seconds"] = round(elapsed, 3)
            metrics["output_bytes"] = output.stat().st_size
            metrics["average_kbit_s"] = round(output.stat().st_size * 8 /
                                              (1000 * metrics["duration_seconds"]), 1)
            results[mode] = metrics
    return {"source_format": live_native_calibration_key(video), "seconds": seconds,
            "start_seconds": start_seconds, "device": str(device), "modes": results,
            "profile_updated": False}


def merge_live_vaapi_sample(
    lines: list[str], device: pathlib.Path, speed: float, seconds: int,
    start_seconds: int, mpeg2_sd: bool = False, native_key: str = "",
    source_kind: str = "",
) -> list[str]:
    # Preserve all existing calibration values; do not generate or remeasure
    # software/UHD workloads merely to update one live transformation.
    versions = [l.strip() for l in lines if l.strip().startswith("version=")]
    devices = [l.strip().split("=", 1)[1] for l in lines
               if l.strip().startswith("vaapi.device=")]
    if versions != ["version=4"]:
        raise RuntimeError("existing version-4 calibration profile required")
    if len(devices) > 1 or (devices and devices[0] != str(device)):
        raise RuntimeError("existing calibration uses a different VAAPI device")
    if not math.isfinite(speed) or not 0 < speed <= 100:
        raise RuntimeError("invalid measured VAAPI speed")
    key = native_key or ("live-mpeg2-sd.vaapi" if mpeg2_sd else "deinterlace.vaapi")
    comment = native_key or ("live-mpeg2-sd.vaapi" if mpeg2_sd else "live-deinterlace.vaapi")
    source_kind = source_kind or ("real-native-interlaced-sdr-with-audio" if native_key else ("real-576i-mpeg2-sdr-with-audio" if mpeg2_sd else "real-1080i-h264-sdr-with-audio"))
    updated = [
        l for l in lines if not l.strip().startswith(
            (f"{key}=", f"# {comment}.")
        )
    ]
    updated += [
        f"# {comment}.source={source_kind}",
        f"# {comment}.start={start_seconds}",
        f"# {comment}.seconds={seconds}",
        f"{key}={speed:.3f}",
    ]
    if not devices:
        updated.append(f"vaapi.device={device}")
    return updated + [""]


def calibrate_live_deinterlace(
    ffmpeg: str, ffprobe: str, source: pathlib.Path, profile: pathlib.Path,
    seconds: int, start_seconds: int, device: pathlib.Path,
    mpeg2_sd: bool = False, native: bool = False, fixture_name: str = "",
    preserve_existing: bool = False,
) -> Optional[float]:
    original = profile.read_text(encoding="utf-8")
    # Validate that the requested update can preserve existing calibration
    # evidence before starting the explicit hardware benchmark.
    reference = probe_live_reference(ffprobe, source)
    if not live_reference_supported(reference, mpeg2_sd, native):
        raise RuntimeError("reference must be a supported interlaced SDR H.264/MPEG-2 source with audio" if native else
                           "reference must be 8-bit SDR 720x576i MPEG-2 with audio" if mpeg2_sd else
                           "reference must be 8-bit SDR 1080i H.264 with audio")
    video = next(s for s in reference["streams"] if s.get("codec_type") == "video")
    if fixture_name and not live_fixture_matches(fixture_name, video):
        raise RuntimeError("generated live fixture format mismatch: " +
                           json.dumps(video, sort_keys=True))
    native_key = live_native_calibration_key(video) if native else ""
    source_kind = f"generated-live-fixture-v1:{fixture_name}" if fixture_name else ""
    if fixture_name:
        print(f"LIVE_FIXTURE_KEY={native_key}")
    sd_video = video if mpeg2_sd or native else None
    merge_live_vaapi_sample(original.splitlines(), device, 1.0, seconds, start_seconds, mpeg2_sd, native_key)
    if preserve_existing and native_key:
        for line in original.splitlines():
            key, _, value = line.strip().partition("=")
            if key == native_key:
                try:
                    existing = float(value)
                except ValueError:
                    continue
                if math.isfinite(existing) and 0 < existing <= 100:
                    return None  # retained, not a new measurement
    with tempfile.TemporaryDirectory(prefix="vdr-suite-live-vaapi-") as temp:
        output = pathlib.Path(temp) / "live.fmp4"
        completed = subprocess.run(
            live_vaapi_command(ffmpeg, source, output, seconds, start_seconds, device),
            stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True,
            timeout=max(60, seconds * 20), check=False,
        )
        if completed.returncode != 0:
            raise RuntimeError("live VAAPI benchmark failed:\n" +
                               "\n".join(completed.stderr.splitlines()[-12:]))
        speed = speed_from_completed(completed, "live-deinterlace/vaapi")
        checked = subprocess.run(
            [ffprobe, "-v", "error", "-show_entries",
             "stream=codec_type,codec_name,width,height,field_order,pix_fmt,channels,r_frame_rate,sample_aspect_ratio,display_aspect_ratio:format=duration",
             "-of", "json", str(output)],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
            timeout=30, check=False,
        )
        if checked.returncode != 0 or not live_output_supported(json.loads(checked.stdout), seconds, sd_video, native):
            raise RuntimeError("live VAAPI output validation failed; source=" +
                               json.dumps(sd_video, sort_keys=True) +
                               "; output=" + checked.stdout.strip() +
                               "; probe stderr=" + checked.stderr.strip())
    if profile.read_text(encoding="utf-8") != original:
        raise RuntimeError("calibration profile changed during measurement")
    write_profile_lines(profile, merge_live_vaapi_sample(
        original.splitlines(), device, speed, seconds, start_seconds, mpeg2_sd, native_key, source_kind))
    return speed


def calibrate_live_fixtures(
    ffmpeg: str, ffprobe: str, names: list[str], profile: pathlib.Path,
    seconds: int, device: pathlib.Path, *, preserve_existing: bool = False,
) -> int:
    """Measure each requested fixture independently; keep successful samples."""
    failed = 0
    retained = 0
    for name in dict.fromkeys(names):
        print(f"LIVE_FIXTURE={name}", flush=True)
        try:
            with tempfile.TemporaryDirectory(prefix="vdr-suite-live-fixture-") as temp:
                source = generate_live_fixture(ffmpeg, name, seconds, pathlib.Path(temp))
                options = {"preserve_existing": True} if preserve_existing else {}
                speed = calibrate_live_deinterlace(
                    ffmpeg, ffprobe, source, profile, seconds, 0, device,
                    native=True, fixture_name=name, **options)
        except (RuntimeError, OSError, ValueError, TypeError, subprocess.TimeoutExpired) as error:
            failed += 1
            print(f"LIVE_FIXTURE_RESULT={name} FAILED: {error}", file=sys.stderr, flush=True)
            print(f"LIVE_FIXTURE_RESULT={name} FAILED", flush=True)
            continue
        if speed is None:
            retained += 1
            print(f"LIVE_FIXTURE_RESULT={name} retained", flush=True)
            continue
        verdict = "PASS" if speed >= MINIMUM_REALTIME_SPEED else "slow"
        print(f"LIVE_NATIVE_VAAPI={speed:.3f}x {verdict}")
        print(f"LIVE_FIXTURE_RESULT={name} {verdict}", flush=True)
    total = len(set(names))
    print(f"LIVE_FIXTURE_SUMMARY measured={total - failed - retained} failed={failed} total={total}"
          + (f" retained={retained}" if preserve_existing else ""))
    return 3 if failed else 0


def wizard_profile_lines(lines: list[str]) -> tuple[list[str], Optional[str]]:
    versions = [line.strip() for line in lines if line.strip().startswith("version=")]
    if versions not in (["version=3"], ["version=4"]):
        raise RuntimeError("existing profile has an unsupported version")
    devices = [line.strip().split("=", 1)[1] for line in lines
               if line.strip().startswith("vaapi.device=")]
    bound = devices[0] if len(devices) == 1 and devices[0].startswith("/dev/dri/") else None
    prepared = []
    for line in lines:
        key = line.strip().partition("=")[0]
        if versions == ["version=3"] and (
                key.startswith(("live-native.", "# live-native.", "live-mpeg2-sd.vaapi",
                                "# live-mpeg2-sd.vaapi"))):
            # V3 never admitted these keys. Do not authorize them by migration.
            continue
        if not bound and (key.startswith(("live-native.", "# live-native.",
                                         "live-mpeg2-sd.vaapi", "# live-mpeg2-sd.vaapi",
                                         "# live-deinterlace.vaapi.")) or key == "deinterlace.vaapi"):
            # Existing policy did not admit unbound Live hardware evidence.
            continue
        prepared.append("version=4" if key == "version" else line)
    return prepared, bound


def wizard_preview(source: pathlib.Path, output: pathlib.Path, seconds: int,
                   real_seconds: int, device: Optional[pathlib.Path], no_vaapi: bool) -> int:
    """Prepare a separate candidate using the existing calibration paths."""
    if source.resolve() == output.resolve():
        raise RuntimeError("wizard preview requires a separate output profile")
    if output.exists() and source.exists() and source.samefile(output):
        raise RuntimeError("wizard preview output aliases the source profile")
    original = source.read_bytes() if source.exists() else None
    fingerprint = hashlib.sha256(original).hexdigest() if original is not None else None
    lines, bound = wizard_profile_lines(original.decode("utf-8").splitlines()) if original is not None else ([], None)
    if device is None:
        device = pathlib.Path(bound or DEFAULT_VAAPI_DEVICE)
    with tempfile.TemporaryDirectory(prefix="vdr-suite-wizard-preview-") as temp:
        candidate = pathlib.Path(temp) / "profile.conf"
        if original is None:
            # First-run systems need the standard software measurements too.
            base_args = ["--output", str(candidate), "--seconds", str(seconds),
                         "--vaapi-device", str(device)]
            if no_vaapi:
                base_args.append("--no-vaapi")
            rc = main(base_args)
            if rc:
                return rc
        else:
            write_profile_lines(candidate, lines + [""])
        rc = 0
        live_status = "skipped"
        if not no_vaapi:
            ffmpeg = shutil.which("ffmpeg")
            ffprobe = shutil.which("ffprobe")
            if (ffmpeg and ffprobe and str(device).startswith("/dev/dri/")
                    and device.exists() and ffmpeg_has_encoder(ffmpeg, "h264_vaapi")):
                rc = calibrate_live_fixtures(
                    ffmpeg, ffprobe, list(LIVE_FIXTURES), candidate,
                    real_seconds, device, preserve_existing=True)
                live_status = "partial" if rc else "complete"
            else:
                live_status = "unavailable"
        current = source.read_bytes() if source.exists() else None
        # The candidate is useful for review even if an independent operator
        # updated the active profile in the meantime. It is never activated here.
        write_profile_lines(output, candidate.read_text(encoding="utf-8").splitlines() + [""])
        print("WIZARD_PREVIEW=" + json.dumps({
            "sourceSha256": fingerprint,
            "sourceChanged": current != original,
            "liveStatus": live_status,
            "candidateWritten": True,
        }, sort_keys=True), flush=True)
        return rc


def first_run_calibrate(profile: pathlib.Path, seconds: int, real_seconds: int,
                        device: Optional[pathlib.Path], no_vaapi: bool) -> int:
    """Initialize an absent profile once; never replace any existing file."""
    if os.path.lexists(profile):
        print("MEDIA_FIRST_RUN=PROFILE_PRESENT", flush=True)
        return 0
    profile.parent.mkdir(parents=True, exist_ok=True)
    # Stage beside the configured profile so publishing is atomic, even when
    # /tmp and the persistent state directory are on different filesystems.
    with tempfile.TemporaryDirectory(prefix=".media-first-run-", dir=profile.parent) as temp:
        candidate = pathlib.Path(temp) / "profile.conf"
        rc = wizard_preview(profile, candidate, seconds, real_seconds, device, no_vaapi)
        if rc not in (0, 3) or not candidate.is_file():
            print("MEDIA_FIRST_RUN=FAILED", file=sys.stderr, flush=True)
            return rc or 3
        try:
            # Unlike rename/replace, link fails if another writer has created
            # the profile during measurement. Never overwrite operator data.
            os.link(candidate, profile)
        except FileExistsError:
            print("MEDIA_FIRST_RUN=PROFILE_PRESENT", flush=True)
            return 0
        directory = os.open(profile.parent, os.O_RDONLY | os.O_DIRECTORY)
        try:
            os.fsync(directory)
        finally:
            os.close(directory)
        print("MEDIA_FIRST_RUN=" + ("PARTIAL" if rc else "CREATED"), flush=True)
        return 0


def main(argv: Optional[list[str]] = None) -> int:
    parser = argparse.ArgumentParser(
        description=(
            "Benchmark representative decoded VDR-Suite transcode workloads and "
            "write the server performance profile used by auto policy."
        )
    )
    parser.add_argument(
        "--wizard-contract", action="store_true",
        help="print the supported calibration wizard protocol and exit without measuring",
    )
    parser.add_argument(
        "--first-run", action="store_true",
        help="initialize the configured performance profile only if absent",
    )
    parser.add_argument(
        "--wizard-preview", action="store_true",
        help="prepare a separate calibration candidate without activating it",
    )
    parser.add_argument(
        "--profile-source",
        help="existing profile to preserve in wizard preview (default: configured active profile)",
    )
    parser.add_argument(
        "--output",
        default=None,
        help="performance profile path",
    )
    parser.add_argument(
        "--seconds", type=int, default=6,
        help="media seconds per generated-fixture benchmark (default: 6)",
    )
    parser.add_argument(
        "--real-seconds", type=int, default=DEFAULT_REAL_SOURCE_SECONDS,
        help="media seconds per real-reference benchmark (default: 30)",
    )
    parser.add_argument(
        "--real-start", type=int, default=DEFAULT_REAL_SOURCE_START,
        help=(
            "seconds to skip at the beginning of real references before measuring "
            "(default: 15; use 0 to include recording pre-roll)"
        ),
    )
    parser.add_argument(
        "--standard-source",
        help="optional real file or .rec directory for the standard workload",
    )
    parser.add_argument(
        "--deinterlace-source",
        help="optional real interlaced file or .rec directory for deinterlace",
    )
    parser.add_argument(
        "--live-deinterlace-source",
        help="benchmark only live 1080i H.264 VAAPI with a real TS or .rec and preserve the existing profile",
    )
    parser.add_argument(
        "--live-mpeg2-sd-source",
        help="benchmark only live 720x576i MPEG-2 VAAPI and preserve all other samples",
    )
    parser.add_argument(
        "--live-native-source",
        help="benchmark a detected native interlaced H.264/MPEG-2 format and preserve all other samples",
    )
    parser.add_argument(
        "--live-cadence-source",
        help="compare 25p and 50p VAAPI from the same real 25i TS or .rec without writing a profile",
    )
    parser.add_argument(
        "--live-fixture", choices=tuple(LIVE_FIXTURES), action="append",
        help="benchmark a generated native VAAPI reference; repeat for multiple formats; use --real-seconds for duration",
    )
    parser.add_argument(
        "--live-fixtures", action="store_true",
        help="benchmark all generated Live references sequentially",
    )
    parser.add_argument(
        "--uhd-source",
        help="optional real UHD file or .rec directory for the UHD workload",
    )
    parser.add_argument(
        "--vaapi-device",
        default=os.environ.get("VDR_SUITE_MEDIA_VAAPI_DEVICE") or None,
        help=(
            "VAAPI render node to benchmark for UHD transcodes "
            f"(default: {DEFAULT_VAAPI_DEVICE})"
        ),
    )
    parser.add_argument(
        "--no-vaapi", action="store_true",
        help="skip optional VAAPI UHD calibration",
    )
    args = parser.parse_args(argv)
    if args.wizard_contract:
        print(WIZARD_CONTRACT)
        return 0

    if args.seconds < 3 or args.seconds > 30:
        parser.error("--seconds must be between 3 and 30")
    if args.real_seconds < 15 or args.real_seconds > 60:
        parser.error("--real-seconds must be between 15 and 60")
    if args.real_start < 0 or args.real_start > 3600:
        parser.error("--real-start must be between 0 and 3600")

    if args.live_cadence_source:
        if any((args.first_run, args.wizard_preview, args.profile_source, args.output,
                args.standard_source, args.deinterlace_source, args.uhd_source,
                args.live_deinterlace_source, args.live_mpeg2_sd_source, args.live_native_source,
                args.live_fixture, args.live_fixtures, args.no_vaapi)):
            parser.error("--live-cadence-source is an independent read-only comparison")
        ffmpeg, ffprobe = shutil.which("ffmpeg"), shutil.which("ffprobe")
        device = pathlib.Path(args.vaapi_device or DEFAULT_VAAPI_DEVICE)
        if not ffmpeg or not ffprobe or not device.exists():
            print("live cadence: ffmpeg, ffprobe or render device unavailable", file=sys.stderr)
            return 2
        try:
            source = resolve_reference(args.live_cadence_source)
            assert source is not None
            report = compare_live_cadence(ffmpeg, ffprobe, source,
                                          args.real_seconds, args.real_start, device)
        except (RuntimeError, OSError, ValueError, TypeError, KeyError, StopIteration, subprocess.TimeoutExpired) as error:
            print(f"live cadence: {error}", file=sys.stderr)
            return 3
        print(json.dumps(report, indent=2, sort_keys=True))
        return 0
    if args.first_run:
        if any((args.wizard_preview, args.profile_source, args.standard_source,
                args.deinterlace_source, args.uhd_source, args.live_deinterlace_source,
                args.live_mpeg2_sd_source, args.live_native_source,
                args.live_fixture, args.live_fixtures)):
            parser.error("--first-run uses the existing generated catalog")
        try:
            return first_run_calibrate(
                pathlib.Path(args.output or os.environ.get(
                    "VDR_SUITE_MEDIA_TRANSCODE_PROFILE") or
                    "/var/lib/vdr-suite/media-transcode-performance.conf"),
                args.seconds, args.real_seconds,
                pathlib.Path(args.vaapi_device) if args.vaapi_device else None,
                args.no_vaapi)
        except (RuntimeError, OSError, ValueError, subprocess.TimeoutExpired) as error:
            print(f"MEDIA_FIRST_RUN=FAILED: {error}", file=sys.stderr, flush=True)
            return 3
    if args.wizard_preview:
        if not args.output:
            parser.error("--wizard-preview requires explicit --output")
        if any((args.standard_source, args.deinterlace_source, args.uhd_source,
                args.live_deinterlace_source, args.live_mpeg2_sd_source,
                args.live_native_source, args.live_fixture, args.live_fixtures)):
            parser.error("wizard preview uses the existing generated catalog")
        try:
            return wizard_preview(
                pathlib.Path(args.profile_source or os.environ.get(
                    "VDR_SUITE_MEDIA_TRANSCODE_PROFILE") or
                    "/var/lib/vdr-suite/media-transcode-performance.conf"),
                pathlib.Path(args.output), args.seconds, args.real_seconds,
                pathlib.Path(args.vaapi_device) if args.vaapi_device else None, args.no_vaapi)
        except (RuntimeError, OSError, ValueError, subprocess.TimeoutExpired) as error:
            print(f"wizard preview: {error}", file=sys.stderr)
            return 3
    if args.profile_source:
        parser.error("--profile-source requires --wizard-preview")
    args.output = args.output or "/var/lib/vdr-suite/media-transcode-performance.conf"
    args.vaapi_device = args.vaapi_device or DEFAULT_VAAPI_DEVICE

    ffmpeg = shutil.which("ffmpeg")
    if not ffmpeg:
        print("vdr-suite-media-calibrate: ffmpeg not found", file=sys.stderr)
        return 2
    live_sources = [source for source in (args.live_deinterlace_source, args.live_mpeg2_sd_source,
                                          args.live_native_source) if source]
    fixture_names = list(LIVE_FIXTURES) if args.live_fixtures else (args.live_fixture or [])
    if live_sources or fixture_names:
        if (len(live_sources) + bool(fixture_names) != 1 or
                (args.live_fixtures and args.live_fixture) or args.no_vaapi or
                args.standard_source or args.deinterlace_source or args.uhd_source):
            parser.error("select exactly one live hardware-only calibration")
        mpeg2_sd = bool(args.live_mpeg2_sd_source)
        ffprobe = shutil.which("ffprobe")
        device = pathlib.Path(args.vaapi_device)
        if not ffprobe or not str(device).startswith("/dev/dri/") or not device.exists():
            print("live VAAPI: ffprobe or render device unavailable", file=sys.stderr)
            return 2
        if fixture_names:
            return calibrate_live_fixtures(
                ffmpeg, ffprobe, fixture_names, pathlib.Path(args.output),
                args.real_seconds, device)
        try:
            source = resolve_reference(live_sources[0])
            assert source is not None
            speed = calibrate_live_deinterlace(
                ffmpeg, ffprobe, source, pathlib.Path(args.output),
                args.real_seconds, args.real_start, device, mpeg2_sd, bool(args.live_native_source))
        except (RuntimeError, OSError, ValueError, TypeError, subprocess.TimeoutExpired) as error:
            print(f"live VAAPI: {error}", file=sys.stderr)
            return 3
        verdict = "PASS" if speed >= MINIMUM_REALTIME_SPEED else "slow"
        label = "LIVE_NATIVE_VAAPI" if args.live_native_source else ("LIVE_SD_VAAPI" if mpeg2_sd else "LIVE_VAAPI")
        print(f"{label}={speed:.3f}x {verdict}")
        print(f"Updated {args.output}; existing software/UHD samples preserved.")
        return 0
    if not ffmpeg_has_encoder(ffmpeg, "libx264"):
        print("vdr-suite-media-calibrate: libx264 encoder not available", file=sys.stderr)
        return 2

    vaapi_device = pathlib.Path(args.vaapi_device)
    vaapi_available = (
        not args.no_vaapi
        and vaapi_device.exists()
        and ffmpeg_has_encoder(ffmpeg, "h264_vaapi")
    )

    references = {
        "standard": args.standard_source,
        "deinterlace": args.deinterlace_source,
        "uhd-source": args.uhd_source,
    }
    has_libx265 = ffmpeg_has_encoder(ffmpeg, "libx265")
    results: Dict[str, Dict[str, float]] = {}
    hardware_results: Dict[str, Dict[str, float]] = {}
    source_kinds: Dict[str, str] = {}
    durations: Dict[str, int] = {}
    starts: Dict[str, int] = {}

    try:
        with tempfile.TemporaryDirectory(prefix="vdr-suite-media-calibrate-") as temp:
            root = pathlib.Path(temp)
            for workload in WORKLOADS:
                reference = resolve_reference(references[workload])
                real_reference = reference is not None
                if real_reference:
                    source = reference
                    source_kinds[workload] = f"real:{reference}"
                    durations[workload] = args.real_seconds
                    starts[workload] = args.real_start
                else:
                    source = generate_fixture(
                        ffmpeg, workload, args.seconds, root, has_libx265
                    )
                    if source is None:
                        print(
                            f"[{workload}] skipped: no representative fixture encoder available"
                        )
                        continue
                    source_kinds[workload] = "generated-compressed-fixture"
                    durations[workload] = args.seconds
                    starts[workload] = 0

                results[workload] = {}
                print(
                    f"[{workload}] source={source_kinds[workload]} "
                    f"start={starts[workload]} seconds={durations[workload]}"
                )
                for preset in PRESETS:
                    speed = benchmark(
                        ffmpeg, workload, preset, durations[workload], source,
                        include_audio=real_reference,
                        start_seconds=starts[workload],
                    )
                    results[workload][preset] = speed
                    verdict = "PASS" if speed >= MINIMUM_REALTIME_SPEED else "slow"
                    print(f"  {preset:9s} {speed:5.3f}x  {verdict}")

                if workload == "uhd-source" and vaapi_available:
                    try:
                        speed = benchmark_vaapi_uhd(
                            ffmpeg, durations[workload], source,
                            include_audio=real_reference,
                            start_seconds=starts[workload], device=vaapi_device,
                        )
                    except (RuntimeError, subprocess.TimeoutExpired) as error:
                        print(f"  vaapi     unavailable ({error})")
                    else:
                        hardware_results.setdefault(workload, {})["vaapi"] = speed
                        verdict = "PASS" if speed >= MINIMUM_REALTIME_SPEED else "slow"
                        print(f"  {'vaapi':9s} {speed:5.3f}x  {verdict}")

                if workload == "uhd-source":
                    choice, measured = uhd_policy_choice(
                        results[workload],
                        hardware_results.get(workload, {}).get("vaapi"),
                    )
                else:
                    choice, measured = policy_choice(workload, results[workload])
                if measured:
                    print(
                        f"  auto -> {choice} "
                        f"(minimum {MINIMUM_REALTIME_SPEED:.2f}x)"
                    )
                elif workload == "uhd-source":
                    print(
                        "  auto -> unavailable "
                        f"(no measured backend reaches {MINIMUM_REALTIME_SPEED:.2f}x)"
                    )
                else:
                    print(
                        f"  auto -> fallback {choice} "
                        f"(no measured preset reaches {MINIMUM_REALTIME_SPEED:.2f}x)"
                    )
    except (RuntimeError, subprocess.TimeoutExpired) as error:
        print(f"vdr-suite-media-calibrate: {error}", file=sys.stderr)
        return 3

    if not results:
        print("vdr-suite-media-calibrate: no workload could be measured", file=sys.stderr)
        return 3

    output = pathlib.Path(args.output)
    try:
        write_profile(
            output, results, hardware_results, source_kinds,
            durations, starts, vaapi_device,
        )
    except OSError as error:
        print(
            f"vdr-suite-media-calibrate: cannot write {output}: {error}",
            file=sys.stderr,
        )
        if str(output).startswith("/var/lib/"):
            print("Run the calibrator with sudo for the default system path.", file=sys.stderr)
        return 4

    print(f"Wrote {output}")
    print("Restart vdr-suite-daemon to load the new auto policy.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
