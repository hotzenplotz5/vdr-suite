#!/usr/bin/env python3
"""Bounded, read-only host measurements for concurrent media acceptance."""
import argparse
import json
import os
from pathlib import Path
import re
import time


ENCODERS = {"copy", "libx264", "libx265", "h264_vaapi", "hevc_vaapi",
            "h264_qsv", "hevc_qsv", "h264_nvenc", "hevc_nvenc"}
ENGINE = re.compile(r"drm-engine-([\w-]+):\s*(\d+)\s+ns\s*\Z")


def read(path):
    try:
        return path.read_text(errors="replace")
    except OSError:
        return None


def cpu_counters(data):
    if not data:
        return None
    try:
        fields = data.splitlines()[0].split()
        if fields[0] != "cpu" or len(fields) < 9:
            return None
        # guest/guest_nice are already included in user/nice.
        values = tuple(map(int, fields[1:9]))
        return values if min(values) >= 0 else None
    except (ValueError, IndexError):
        return None


def cpu_pressure_total(data):
    for line in (data or "").splitlines():
        if line.startswith("some "):
            for field in line.split()[1:]:
                if field.startswith("total=") and field[6:].isdecimal():
                    return int(field[6:])
    return None


def process_stat(data):
    if not data:
        return None
    try:
        # comm can contain spaces and closing parentheses.
        fields = data[data.rindex(")") + 1:].split()
        return int(fields[19]), int(fields[11]) + int(fields[12]), int(fields[1])
    except (ValueError, IndexError):
        return None


def drm_counters(data):
    if not data:
        return None
    fields = dict(line.split(":", 1) for line in data.splitlines() if ":" in line)
    driver = fields.get("drm-driver", "").strip()
    device = fields.get("drm-pdev", "").strip()
    client = fields.get("drm-client-id", "").strip()
    if not driver or not device or not client.isdecimal():
        return None
    engines = {m[1]: int(m[2]) for line in data.splitlines() if (m := ENGINE.fullmatch(line))}
    return ((driver, device, client), engines) if engines else None


def encoder(argv):
    args = (argv or "").split("\0")
    if "-vn" in args:
        return "no-video"
    for i, arg in reversed(list(enumerate(args[:-1]))):
        if arg in ("-c:v", "-codec:v", "-vcodec"):
            return args[i + 1] if args[i + 1] in ENCODERS else "unknown"
    return "unknown"


def snapshot(proc=Path("/proc")):
    begin = time.monotonic()
    stat_data = read(proc / "stat")
    cpu = cpu_counters(stat_data)
    logical_cpus = sum(bool(re.match(r"cpu\d+\s", line)) for line in (stat_data or "").splitlines())
    pressure = cpu_pressure_total(read(proc / "pressure" / "cpu"))
    processes, clients = {}, {}
    inaccessible = drm_fds = unparsed_drm_fds = 0
    for p in proc.iterdir():
        if not p.name.isdecimal():
            continue
        stat = process_stat(read(p / "stat"))
        if stat is None:
            continue
        start, ticks, parent = stat
        identity = (int(p.name), start)
        comm = (read(p / "comm") or "").strip()
        if comm == "ffmpeg":
            kind = "ffmpeg"
        elif comm == "vdr":
            kind = "vdr"
        elif comm.startswith("vdr-suite"):
            kind = "suite"
        else:
            kind = "other"
        if kind != "other":
            processes[identity] = (kind, ticks, parent,
                                   encoder(read(p / "cmdline")) if kind == "ffmpeg" else None)
        try:
            fds = list((p / "fd").iterdir())
        except PermissionError:
            inaccessible += 1
            continue
        except OSError:
            continue
        for fd in fds:
            try:
                target = os.readlink(fd)
            except OSError:
                continue
            if not target.startswith("/dev/dri/"):
                continue
            drm_fds += 1
            data = drm_counters(read(p / "fdinfo" / fd.name))
            if data is None:
                unparsed_drm_fds += 1
                continue
            key, counters = data
            owners, engines = clients.setdefault(key, (set(), {}))
            owners.add(identity)
            for name, value in counters.items():
                # One DRM client may have duplicate descriptors/shared owners.
                engines[name] = max(value, engines.get(name, 0))
    end = time.monotonic()
    return {"at": (begin + end) / 2, "scan_seconds": end - begin,
            "cpu": cpu, "logical_cpus": logical_cpus, "cpu_pressure_total_us": pressure,
            "processes": processes, "clients": clients,
            "drm_descriptors": drm_fds, "drm_unparsed_descriptors": unparsed_drm_fds,
            "inaccessible_fd_directories": inaccessible}


def interval(a, b, hz):
    seconds = b["at"] - a["at"]
    result = {"seconds": round(seconds, 3), "scan_seconds": round(b["scan_seconds"], 3),
              "logical_cpus": b["logical_cpus"], "cpu_busy_percent": None,
              "cpu_iowait_percent": None, "cpu_pressure_some_percent": None, "processes": [],
              "drm_descriptors": b["drm_descriptors"],
              "drm_unparsed_descriptors": b["drm_unparsed_descriptors"],
              "drm_clients": [], "drm_unmatched_clients": 0,
              "inaccessible_fd_directories": max(a["inaccessible_fd_directories"],
                                                 b["inaccessible_fd_directories"])}
    if seconds <= 0 or hz <= 0:
        return result
    if a["cpu"] is not None and b["cpu"] is not None:
        delta = [y - x for x, y in zip(a["cpu"], b["cpu"])]
        total = sum(delta)
        if min(delta) >= 0 and total > 0:
            result["cpu_busy_percent"] = round(100 * (total - delta[3] - delta[4]) / total, 2)
            result["cpu_iowait_percent"] = round(100 * delta[4] / total, 2)
    x, y = a["cpu_pressure_total_us"], b["cpu_pressure_total_us"]
    if x is not None and y is not None and y >= x:
        result["cpu_pressure_some_percent"] = round(100 * (y - x) / 1e6 / seconds, 2)
    for identity, (kind, ticks, parent, codec) in sorted(b["processes"].items()):
        old = a["processes"].get(identity)
        cpu = None if old is None or ticks < old[1] else round(100 * (ticks - old[1]) / hz / seconds, 2)
        result["processes"].append({"pid": identity[0], "parent_pid": parent, "kind": kind,
                                    "video_encoder": codec, "cpu_one_core_percent": cpu})
    # Report observed engine time per DRM client, NOT whole-GPU utilization.
    # No model assumptions, no division by a presumed engine count.
    for key in sorted(a["clients"].keys() | b["clients"].keys()):
        old, new = a["clients"].get(key), b["clients"].get(key)
        if old is None or new is None or not old[0].intersection(new[0]):
            result["drm_unmatched_clients"] += 1
            continue
        owners, engines = new
        values = {name: round((value - old[1][name]) / 1e9 / seconds, 4)
                  for name, value in sorted(engines.items())
                  if name in old[1] and value >= old[1][name]}
        result["drm_clients"].append({"driver": key[0], "device": key[1],
                                      "client": key[2], "pids": sorted(p[0] for p in owners),
                                      "engine_seconds_per_second": values})
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--samples", type=int, default=5)
    parser.add_argument("--interval", type=float, default=2.0)
    args = parser.parse_args()
    if args.samples < 1 or not 0.1 <= args.interval <= 60:
        parser.error("positive samples and interval 0.1..60 seconds required")
    previous = snapshot()
    for _ in range(args.samples):
        time.sleep(args.interval)
        current = snapshot()
        print(json.dumps(interval(previous, current, os.sysconf("SC_CLK_TCK"))), flush=True)
        previous = current


if __name__ == "__main__":
    main()
