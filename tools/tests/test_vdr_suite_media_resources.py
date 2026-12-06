#!/usr/bin/env python3
import sys
import tempfile
from pathlib import Path
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import vdr_suite_media_resources as resources


def sample(at, cpu=None, processes=None, clients=None):
    return {"at": at, "scan_seconds": 0.01, "cpu": cpu, "processes": processes or {},
            "clients": clients or {}, "inaccessible_fd_directories": 0,
            "logical_cpus": 4, "cpu_pressure_total_us": None,
            "drm_descriptors": 0, "drm_unparsed_descriptors": 0}


class ResourceTests(unittest.TestCase):
    def test_cpu_and_process_deltas(self):
        a = resources.cpu_counters("cpu 10 0 20 60 10 0 0 0 3 0\n")
        b = resources.cpu_counters("cpu 20 0 30 130 20 0 0 0 6 0\n")
        result = resources.interval(sample(1, a, {(1, 2): ("ffmpeg", 20, 3, "copy")}),
                                    sample(3, b, {(1, 2): ("ffmpeg", 70, 3, "copy")}), 100)
        self.assertEqual(result["cpu_busy_percent"], 20)
        self.assertEqual(result["cpu_iowait_percent"], 10)
        self.assertEqual(result["processes"][0]["cpu_one_core_percent"], 25)

    def test_cpu_pressure(self):
        a, b = sample(1), sample(3)
        a["cpu_pressure_total_us"] = resources.cpu_pressure_total("some avg10=0.0 total=100000\n")
        b["cpu_pressure_total_us"] = 600000
        self.assertEqual(resources.interval(a, b, 100)["cpu_pressure_some_percent"], 25)
        b["cpu_pressure_total_us"] = None
        self.assertIsNone(resources.interval(a, b, 100)["cpu_pressure_some_percent"])

    def test_snapshot_deduplicates_descriptors(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            p = root / "10"
            (p / "fd").mkdir(parents=True)
            (p / "fdinfo").mkdir()
            fields = ["S", "2"] + ["0"] * 17 + ["99"]
            (p / "stat").write_text("10 (ffmpeg) " + " ".join(fields))
            (p / "comm").write_text("ffmpeg\n")
            (p / "cmdline").write_text("ffmpeg\0-c:v\0copy\0")
            for fd, value in [("3", 100), ("4", 101), ("5", None)]:
                (p / "fd" / fd).symlink_to("/dev/dri/renderD128")
                if value is not None:
                    (p / "fdinfo" / fd).write_text(
                        "drm-driver: i915\ndrm-pdev: device\ndrm-client-id: 7\n"
                        f"drm-engine-video: {value} ns\n")
            result = resources.snapshot(root)
            self.assertEqual(result["clients"], {("i915", "device", "7"): ({(10, 99)}, {"video": 101})})
            self.assertEqual(result["drm_descriptors"], 3)
            self.assertEqual(result["drm_unparsed_descriptors"], 1)

    def test_pid_reuse_and_cpu_reset(self):
        result = resources.interval(sample(1, (20,) * 8, {(1, 2): ("vdr", 90, 0, None)}),
                                    sample(2, (10,) * 8, {(1, 3): ("vdr", 99, 0, None)}), 100)
        self.assertIsNone(result["cpu_busy_percent"])
        self.assertIsNone(result["processes"][0]["cpu_one_core_percent"])

    def test_drm_counter_and_disappearing_clients(self):
        key, engines = resources.drm_counters("drm-driver: i915\ndrm-pdev: 0000:00:02.0\n"
                                             "drm-client-id: 7\ndrm-engine-video: 1000000000 ns\n")
        a = sample(1, clients={key: ({(1, 2)}, engines), ("i915", "other", "7"): ({(2, 3)}, engines)})
        b = sample(3, clients={key: ({(1, 2), (3, 4)}, {"video": 2000000000, "new": 10})})
        result = resources.interval(a, b, 100)
        self.assertEqual(result["drm_clients"][0]["engine_seconds_per_second"], {"video": 0.5})
        self.assertEqual(result["drm_clients"][0]["pids"], [1, 3])
        self.assertEqual(result["drm_unmatched_clients"], 1)
        self.assertIsNone(resources.drm_counters("drm-engine-video: 1 ns"))

    def test_reused_drm_id_and_reset(self):
        key = ("i915", "device", "1")
        a = sample(1, clients={key: ({(1, 1)}, {"video": 200})})
        b = sample(2, clients={key: ({(1, 2)}, {"video": 300})})
        self.assertEqual(resources.interval(a, b, 100)["drm_clients"], [])
        b["clients"][key] = ({(1, 1)}, {"video": 100})
        self.assertEqual(resources.interval(a, b, 100)["drm_clients"][0]["engine_seconds_per_second"], {})

    def test_stat_and_redacted_encoder(self):
        fields = ["S", "2"] + ["0"] * 8 + ["3", "4", "5"] + ["0"] * 6 + ["99"]
        # utime and stime are the 12th/13th tokens after comm.
        self.assertEqual(resources.process_stat("1 (a ) b) " + " ".join(fields)), (99, 9, 2))
        self.assertEqual(resources.encoder("ffmpeg\0-c:v\0copy\0secret\0"), "copy")
        self.assertEqual(resources.encoder("ffmpeg\0-c:v\0private\0"), "unknown")
        self.assertEqual(resources.encoder("ffmpeg\0-vn\0"), "no-video")


if __name__ == "__main__":
    unittest.main()
