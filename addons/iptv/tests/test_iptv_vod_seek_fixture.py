"""Real FFmpeg late seek via the existing Suite listener and MediaGateway."""
import http.server
import os
import pathlib
import re
import socket
import subprocess
import sys
import tempfile
import threading
import time


def run(*args, **kwargs):
    return subprocess.run(args, check=True, timeout=60, **kwargs)


def hashes(path, seek=False):
    args = ["/usr/bin/ffmpeg", "-v", "error"]
    if seek:
        args += ["-ss", "30"]
    args += ["-i", str(path), "-map", "0:v:0", "-f", "framemd5", "-"]
    result = run(*args, capture_output=True, text=True)
    return [line.rsplit(",", 1)[-1].strip()
            for line in result.stdout.splitlines() if not line.startswith("#")]


def main(binary):
    binary = str(pathlib.Path(binary).resolve())
    with tempfile.TemporaryDirectory(prefix="iptv-vod-seek-") as tmp:
        root = pathlib.Path(tmp)
        media = root / "film.mkv"
        run("/usr/bin/ffmpeg", "-v", "error", "-f", "lavfi", "-i",
            "testsrc2=size=640x360:rate=15", "-t", "40", "-c:v", "libx264",
            "-preset", "ultrafast", "-g", "15", "-keyint_min", "15",
            "-sc_threshold", "0", "-bf", "0", str(media))
        resume_media = root / "resume-source.mkv"
        run("/usr/bin/ffmpeg", "-v", "error", "-f", "lavfi", "-i",
            "testsrc2=size=320x180:rate=15", "-f", "lavfi", "-i",
            "sine=frequency=550:sample_rate=48000", "-t", "12",
            "-c:v", "libvpx", "-g", "45", "-b:v", "500k",
            "-c:a", "libopus", "-output_ts_offset", "5", str(resume_media))
        fixture = media.read_bytes()
        resume_data = resume_media.read_bytes()
        data = fixture
        ranges = []
        sent = []
        lock = threading.Lock()

        class Handler(http.server.BaseHTTPRequestHandler):
            def log_message(self, *_):
                pass

            def do_GET(self):
                assert self.path in ("/movie?token=private-fixture", "/movie?token=private-fixture-compat", "/movie?token=private-fixture-resume")
                data = resume_data if self.path.endswith("-resume") else fixture
                seek_request = self.path.endswith("private-fixture")
                assert not self.headers.get("X-VDR-Suite-Media-Authorization")
                assert not self.headers.get("Authorization")
                match = re.fullmatch(r"bytes=(\d+)-(\d+)", self.headers["Range"])
                assert match
                first, last = map(int, match.groups())
                last = min(last, len(data) - 1)
                with lock:
                    if seek_request: ranges.append((first, last))
                self.send_response(206)
                self.send_header("Content-Range", f"bytes {first}-{last}/{len(data)}")
                self.send_header("Content-Length", str(last - first + 1))
                self.send_header("ETag", '"seek-fixture"')
                self.end_headers()
                count = 0
                try:
                    for offset in range(first, last + 1, 16384):
                        chunk = data[offset:min(offset + 16384, last + 1)]
                        self.wfile.write(chunk)
                        count += len(chunk)
                        time.sleep(0.001)
                except (BrokenPipeError, ConnectionResetError):
                    pass
                finally:
                    with lock:
                        if seek_request: sent.append(count)

        with socket.socket() as reserved:
            reserved.bind(("127.0.0.1", 0))
            gateway_port = reserved.getsockname()[1]
        with http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler) as server:
            thread = threading.Thread(target=server.serve_forever)
            thread.start()
            try:
                env={**os.environ, "http_proxy": "http://127.0.0.1:1", "no_proxy": ""}
                env.pop("FFREPORT", None)
                run(binary, f"http://127.0.0.1:{server.server_port}/movie?token=private-fixture",
                    str(gateway_port), tmp, env=env)
            finally:
                server.shutdown()
                thread.join()

        assert not (root / "private-report.log").exists()
        expected = hashes(media, seek=True)
        actual = hashes(root / "seek.mp4")
        assert hashes(root / "compat.mp4") == hashes(media), "actual compatibility gateway stream differs"
        assert len(expected) == 150 and actual == expected, (len(expected), len(actual))
        resumed = root / "resume.mp4"
        reference = run("/usr/bin/ffmpeg", "-v", "error", "-ss", "7", "-i", str(resume_media),
                        "-map", "0:v:0", "-frames:v", "1", "-f", "rawvideo", "-pix_fmt", "yuv420p", "-",
                        capture_output=True).stdout
        first = run("/usr/bin/ffmpeg", "-v", "error", "-i", str(resumed),
                    "-map", "0:v:0", "-frames:v", "1", "-f", "rawvideo", "-pix_fmt", "yuv420p", "-",
                    capture_output=True).stdout
        assert len(first) == len(reference) > 0
        mae = sum(abs(a-b) for a,b in zip(first, reference)) / len(first)
        frames = len(hashes(resumed))
        assert mae < 4 and 74 <= frames <= 76, (mae,frames)
        streams = run("/usr/bin/ffprobe", "-v", "error", "-show_entries",
                      "stream=codec_name,start_time,duration", "-of", "csv=p=0", str(resumed),
                      capture_output=True,text=True).stdout
        assert "h264,0.000000," in streams and "aac,0.000000," in streams, streams
        print(f"Non-keyframe resume: first-frame MAE={mae:.3f}, {frames} frames; H264/AAC start at zero")

        assert ranges[:2] == [(0, 511), (0, min(len(data), 1048576)-1)], ranges
        assert any(first > len(data) // 2 for first, _ in ranges[2:]), ranges
        assert len(sent) == len(ranges), (sent, ranges)
        assert sum(sent) < len(data), (sum(sent), len(data), ranges)
        print(f"150 late-seek frame hashes match; origin transferred {sum(sent)}/{len(data)} bytes; ranges={ranges}")


if __name__ == "__main__":
    main(sys.argv[1])
