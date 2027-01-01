"""Loopback private byte source -> shared FFmpeg runner -> real fMP4 decode.

No external provider, live host, installed daemon or actual browser involved.
"""
import http.server
import json
import pathlib
import subprocess
import sys
import tempfile
import threading

FFMPEG = "/usr/bin/ffmpeg"
FFPROBE = "/usr/bin/ffprobe"


def run(*args, **kwargs):
    return subprocess.run(args, check=True, timeout=30, **kwargs)


def inspect(path):
    result = run(FFPROBE, "-v", "error", "-count_frames", "-show_entries",
                 "stream=codec_type,codec_name,nb_read_frames", "-of", "json",
                 str(path), capture_output=True, text=True)
    return {s["codec_type"]: s for s in json.loads(result.stdout)["streams"]}


def frame_hashes(path):
    result = run(FFMPEG, "-hide_banner", "-loglevel", "error", "-i", str(path),
                 "-map", "0:v:0", "-f", "framemd5", "-", capture_output=True, text=True)
    return [line.rsplit(",", 1)[-1].strip()
            for line in result.stdout.splitlines() if not line.startswith("#")]


def main(binary):
    binary = str(pathlib.Path(binary).resolve())
    with tempfile.TemporaryDirectory(prefix="iptv-vod-ffmpeg-") as tmp:
        root = pathlib.Path(tmp)
        media = {}
        requests = []
        for mode, video, audio, ext in (
            ("copy", "libx264", "aac", "mkv"),
            ("audio", "libx264", "ac3", "mkv"),
            ("both", "libvpx", "libopus", "webm"),
        ):
            target = root / f"{mode}.{ext}"
            run(FFMPEG, "-hide_banner", "-loglevel", "error", "-nostdin",
                "-f", "lavfi", "-i", "testsrc2=size=128x96:rate=10",
                "-f", "lavfi", "-i", "sine=frequency=440:sample_rate=48000",
                "-t", "2", "-c:v", video, "-c:a", audio, "-ac", "1",
                "-pix_fmt", "yuv420p", str(target))
            media["/" + mode] = target

        # A separate bounded probe-only fixture with a valid EBML Void element.
        prefix = root / "prefix.mkv"
        padding_size = 1048576
        prefix.write_bytes(media["/copy"].read_bytes() + b"\xec" +
                           (0x200000 | padding_size).to_bytes(3, "big") + bytes(padding_size))
        media["/prefix"] = prefix

        class Handler(http.server.BaseHTTPRequestHandler):
            def log_message(self, *_):
                pass

            def do_GET(self):
                data = media[self.path].read_bytes()
                value = self.headers["Range"]
                requests.append((self.path, value))
                first, last = map(int, value.removeprefix("bytes=").split("-"))
                last = min(last, len(data) - 1)
                self.send_response(206)
                self.send_header("Content-Range", f"bytes {first}-{last}/{len(data)}")
                self.send_header("Content-Length", str(last - first + 1))
                self.send_header("ETag", '"test-fixture"')
                self.end_headers()
                self.wfile.write(data[first:last + 1])

        with http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler) as server:
            thread = threading.Thread(target=server.serve_forever)
            thread.start()
            try:
                for path, target in media.items():
                    mode = path[1:]
                    directory = root / mode
                    directory.mkdir()
                    run(binary, f"http://127.0.0.1:{server.server_port}{path}",
                        str(directory), mode)
                    if mode == "prefix":
                        assert [r for p, r in requests if p == path] == [
                            "bytes=0-511", "bytes=0-1048575"]
                        print("bounded probe and revoked source: PASS", flush=True)
                        continue
                    output = directory / "output.mp4"
                    streams = inspect(output)
                    assert streams["video"]["codec_name"] == "h264", streams
                    assert streams["audio"]["codec_name"] == "aac", streams
                    assert int(streams["video"]["nb_read_frames"]) == 20, streams
                    if mode != "both":
                        assert frame_hashes(output) == frame_hashes(target), mode
                    run(FFMPEG, "-hide_banner", "-loglevel", "error", "-xerror",
                        "-i", str(output), "-f", "null", "-")
                    assert [r for p, r in requests if p == path] == [
                        "bytes=0-511", f"bytes=0-{min(1048576, target.stat().st_size) - 1}",
                        f"bytes=0-{target.stat().st_size - 1}"]
                    print(f"{mode}: fMP4 codec/frame/HTTP evidence PASS", flush=True)
            finally:
                server.shutdown()
                thread.join()


if __name__ == "__main__":
    main(sys.argv[1])
