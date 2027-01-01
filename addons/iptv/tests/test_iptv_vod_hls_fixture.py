"""Private finite HLS playlists and real FFmpeg worker regression."""
import array
import base64
import math
import collections
import http.server
import os
import pathlib
import subprocess
import sys
import tempfile
import threading
import time
import urllib.parse


def run(*args, **kwargs):
    return subprocess.run(args, check=True, timeout=60, **kwargs)


def hashes(path):
    result = run("/usr/bin/ffmpeg", "-v", "error", "-i", str(path),
                 "-map", "0:v:0", "-f", "framemd5", "-", capture_output=True, text=True)
    return [line.rsplit(",", 1)[-1].strip()
            for line in result.stdout.splitlines() if not line.startswith("#")]


def main(binary):
    binary = str(pathlib.Path(binary).resolve())
    with tempfile.TemporaryDirectory(prefix="iptv-vod-hls-") as tmp:
        root = pathlib.Path(tmp)
        media = root / "reference.mp4"
        run("/usr/bin/ffmpeg", "-v", "error", "-f", "lavfi", "-i",
            "testsrc2=size=320x180:rate=15", "-f", "lavfi", "-i",
            "sine=frequency=550:sample_rate=48000", "-t", "10",
            "-c:v", "libx264", "-preset", "ultrafast", "-g", "30",
            "-keyint_min", "30", "-sc_threshold", "0", "-bf", "0",
            "-c:a", "aac", str(media))
        assets = {}
        for folder, start, extension in (("ts", 11, "ts"), ("fmp4", 21, "m4s")):
            directory = root / folder
            directory.mkdir()
            args = ["/usr/bin/ffmpeg", "-v", "error", "-i", str(media), "-map", "0", "-c", "copy",
                    "-f", "hls", "-hls_time", "2", "-hls_playlist_type", "vod",
                    "-hls_flags", "independent_segments", "-start_number", str(start),
                    "-hls_segment_filename", str(directory / f"part%02d.{extension}")]
            if folder == "fmp4":
                args += ["-hls_segment_type", "fmp4", "-hls_fmp4_init_filename", "init.mp4"]
            args.append(str(directory / "index.m3u8"))
            run(*args)
            for path in directory.iterdir():
                assets[f"/{folder}/{path.name}"] = path.read_bytes()
        for name, payload in list(assets.items()):
            assets["/session-" + name.lstrip("/")] = payload
        for name, payload in list(assets.items()):
            if name.startswith(("/ts/", "/fmp4/")):
                assets["/seek-" + name.lstrip("/")] = payload
            if name.startswith("/ts/"):
                bad = payload.replace(b"#EXTINF:2.000000,", b"#EXTINF:2.500000,", 1) if name.endswith(".m3u8") else payload
                assets[name.replace("/ts/", "/seek-bad/")] = bad
                ordinary = payload.replace(b"#EXT-X-INDEPENDENT-SEGMENTS\n", b"") if name.endswith(".m3u8") else payload
                assets[name.replace("/ts/", "/seek-no-independent/")] = ordinary
                unknown = payload.replace(b"#EXTINF:2.000000,", b"#EXTINF:2.0000001,", 1) if name.endswith(".m3u8") else payload
                assets[name.replace("/ts/", "/seek-unknown/")] = unknown
        assets["/master.m3u8"] = (
            b"#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=2000000,RESOLUTION=640x360\n/incorrect-variant\n"
            b"#EXT-X-STREAM-INF:BANDWIDTH=500000,RESOLUTION=320x180\nts/index.m3u8?private=manifest\n")
        prefix = b"#EXTM3U\n#EXT-X-TARGETDURATION:2\n#EXT-X-MEDIA-SEQUENCE:11\n"
        segment = b"#EXTINF:2.000000,\nts/part11.ts\n"
        end = b"#EXT-X-ENDLIST\n"
        assets["/rolling.m3u8"] = prefix + segment
        assets["/delta.m3u8"] = prefix + b"#EXT-X-SKIP:SKIPPED-SEGMENTS=3\n" + segment + end
        assets["/discontinuity.m3u8"] = prefix + b"#EXT-X-DISCONTINUITY\n" + segment + end
        assets["/external-audio.m3u8"] = (
            b'#EXTM3U\n#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID="a",URI="external.m3u8"\n'
            b'#EXT-X-STREAM-INF:BANDWIDTH=500000,AUDIO="a"\nts/index.m3u8\n')
        assets["/session-cancel.m3u8"] = prefix + segment.replace(b"ts/", b"session-ts/") + end
        assets["/unknown.m3u8"] = prefix + segment.replace(b"2.000000", b"2.0000001") + end
        assets["/missing.m3u8"] = prefix + segment + b"#EXTINF:2,\nmissing.ts\n" + end
        assets["/partial.m3u8"] = prefix + b"#EXTINF:2,\npartial.ts\n" + end
        assets["/partial.ts"] = assets["/ts/part11.ts"]
        key = bytes(range(16))
        assets["/key.bin"] = key
        encrypted = root / "encrypted.ts"
        run("/usr/bin/openssl", "enc", "-aes-128-cbc", "-K", key.hex(), "-iv", (11).to_bytes(16, "big").hex(),
            "-in", str(root / "ts/part11.ts"), "-out", str(encrypted))
        assets["/encrypted.ts"] = encrypted.read_bytes()
        assets["/encrypted.m3u8"] = prefix + b'#EXT-X-KEY:METHOD=AES-128,URI="key.bin"\n#EXTINF:2,\nencrypted.ts\n' + end
        assets["/seek-aes/key.bin"] = key
        aes_manifest = assets["/ts/index.m3u8"].replace(b"#EXTINF:", b'#EXT-X-KEY:METHOD=AES-128,URI="key.bin"\n#EXTINF:', 1)
        assets["/seek-aes/index.m3u8"] = aes_manifest
        for seq in range(11, 16):
            encrypted_part = root / f"aes{seq}.ts"
            run("/usr/bin/openssl", "enc", "-aes-128-cbc", "-K", key.hex(), "-iv", seq.to_bytes(16, "big").hex(),
                "-in", str(root / "ts" / f"part{seq}.ts"), "-out", str(encrypted_part))
            assets[f"/seek-aes/part{seq}.ts"] = encrypted_part.read_bytes()

        assets["/live-rolling.m3u8"] = prefix + b"".join(
            f"#EXTINF:2,\nliveparts/part{i}.ts\n".encode() for i in range(11, 16))
        for i in range(11, 16):
            assets[f"/liveparts/part{i}.ts"] = assets[f"/ts/part{i}.ts"]
        assets["/cancel.m3u8"] = prefix + b"#EXTINF:2,\nslow.ts\n" + end
        assets["/slow.ts"] = assets["/ts/part11.ts"] * 100
        assets["/direct"] = bytes([0x47]) * 256
        for name, payload in list(assets.items()):
            if name.startswith(("/seek-ts/", "/seek-fmp4/", "/seek-aes/")):
                assets[name.replace("/seek-", "/runtime-", 1)] = payload
        for name,payload in list(assets.items()):
            if name.startswith("/runtime-ts/"):
                assets[name.replace("/runtime-ts/", "/runtime-cancel/")] = payload
                if not name.endswith("part15.ts"):
                    assets[name.replace("/runtime-ts/", "/runtime-broken/")] = payload
        for name,payload in list(assets.items()):
            if name.startswith(("/runtime-ts/", "/runtime-fmp4/", "/runtime-aes/",
                                "/session-ts/", "/session-fmp4/")):
                prefix,rest=name[1:].split("-",1)
                assets["/"+prefix+"-sw-"+rest]=payload
        # Distinct changing tones permit sample-content alignment checks at
        # the resume point, not just packet counts or a periodic fixed sine.
        for kind,start,ext,codec in (("ts",11,"ts","ac3"),("fmp4",21,"m4s","aac")):
            directory=root/f"audio-{kind}"
            directory.mkdir()
            args=["/usr/bin/ffmpeg","-v","error","-i",str(media),"-f","lavfi","-i",
                  "aevalsrc=0.15*sin(2*PI*(230*t+55*t*t))|0.12*sin(2*PI*(470*t+24*t*t)):s=48000",
                  "-map","0:v:0","-map","1:a:0","-t","10","-c:v","copy","-c:a",codec,"-ac","2",
                  "-f","hls","-hls_time","2","-hls_playlist_type","vod","-hls_flags","independent_segments",
                  "-start_number",str(start),"-hls_segment_filename",str(directory/f"part%02d.{ext}")]
            if kind=="fmp4":
                args+=["-hls_segment_type","fmp4","-hls_fmp4_init_filename","init.mp4"]
            run(*args,str(directory/"index.m3u8"))
            for path in directory.iterdir():
                for owner in ("session","runtime"):
                    assets[f"/{owner}-audio-{kind}/{path.name}"]=path.read_bytes()
                    if kind=="ts":
                        assets[f"/{owner}-sw-audio-ts/{path.name}"]=path.read_bytes()
        calls = collections.Counter()
        seek_calls = collections.Counter()
        auth = "Basic " + base64.b64encode(b"fixture:synthetic-secret").decode()
        lock = threading.Lock()

        class Handler(http.server.BaseHTTPRequestHandler):
            def log_message(self, *_):
                pass

            def do_GET(self):
                path = urllib.parse.urlsplit(self.path).path
                with lock:
                    calls[path] += 1
                    visit = calls[path]
                    if path.startswith(("/seek-ts/", "/seek-fmp4/", "/seek-bad/", "/seek-no-independent/", "/seek-aes/", "/seek-unknown/", "/runtime-ts/", "/runtime-fmp4/", "/runtime-aes/", "/runtime-sw-ts/", "/runtime-sw-fmp4/", "/runtime-sw-aes/", "/runtime-audio-ts/", "/runtime-audio-fmp4/", "/runtime-sw-audio-ts/")):
                        folder, filename = path.rsplit("/", 1)
                        seek_calls[(folder, calls[folder + "/index.m3u8"], filename)] += 1
                assert not self.headers.get("X-VDR-Suite-Media-Authorization")
                if self.headers.get("Authorization") != auth:
                    self.send_error(401)
                    return
                if path not in assets:
                    if path == "/runtime-broken/part15.ts":
                        time.sleep(0.5)
                    self.send_error(404)
                    return
                payload = assets[path]
                if path == "/live-rolling.m3u8" and visit > 1:
                    payload += end
                self.send_response(206 if path == "/partial.ts" else 200)
                if path == "/partial.ts":
                    self.send_header("Content-Range", f"bytes 0-{len(payload)-1}/{len(payload)*2}")
                self.send_header("Content-Length", str(len(payload)))
                self.end_headers()
                try:
                    for offset in range(0, len(payload), 8192):
                        self.wfile.write(payload[offset:offset+8192])
                        if path == "/slow.ts":
                            time.sleep(0.002)
                except (BrokenPipeError, ConnectionResetError):
                    pass

        with http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler) as server:
            thread = threading.Thread(target=server.serve_forever)
            thread.start()
            try:
                base = f"http://fixture:synthetic-secret@127.0.0.1:{server.server_port}"
                env = {**os.environ, "http_proxy": "http://127.0.0.1:1", "no_proxy": "",
                       "FFREPORT": f"file={root}/private-report.log:level=48"}
                run(binary, base, tmp, env=env)
            finally:
                server.shutdown()
                thread.join()

        assert not (root / "private-report.log").exists()
        reference = hashes(media)
        assert len(reference) == 150
        for name in ("ts-copy", "fmp4-copy", "session-ts", "session-fmp4"):
            assert hashes(root / f"{name}.mp4") == reference, f"{name} lost/altered frames"
        for name, start, ext in (("ts", 11, "ts"), ("fmp4", 21, "m4s"), ("aes", 11, "ts")):
            assert hashes(root / f"seek-{name}.mp4") == reference[60:]
            folder = "/seek-" + name
            assert all(seek_calls[(folder, 2, f"part{i}.{ext}")] == 0 for i in range(start, start+2))
            assert all(seek_calls[(folder, 2, f"part{i}.{ext}")] == 1 for i in range(start+2, start+5))
            assert not any(n > 0 and f == folder and phase in (3, 4) and filename != "index.m3u8"
                           for (f, phase, filename), n in seek_calls.items())
        print("Verified segment-start suffix: 270 exact decoded frame hashes; no preceding segment fetched in replacement")
        for name, start, ext in (("ts", 11, "ts"), ("fmp4", 21, "m4s"), ("aes", 11, "ts")):
            path=root / f"runtime-{name}.mp4"
            assert hashes(path)==reference[60:]
            pts=run("/usr/bin/ffprobe","-v","error","-select_streams","v:0","-show_entries",
                    "packet=pts_time","-of","csv=p=0",str(path),capture_output=True,text=True).stdout.splitlines()
            timeline=[float(v.split(",")[0]) for v in pts if v]
            assert len(timeline)==90 and abs(timeline[0]-64)<0.002 and abs(timeline[15]-65)<0.002, (name,timeline[:16])
            reference_path=root / ("session-fmp4.mp4" if name=="fmp4" else "session-ts.mp4")
            original=run("/usr/bin/ffprobe","-v","error","-select_streams","v:0","-show_entries",
                         "packet=pts_time","-of","csv=p=0",str(reference_path),capture_output=True,text=True).stdout.splitlines()
            original_pts=[float(v.split(",")[0]) for v in original if v]
            assert max(abs((a-60)-b) for a,b in zip(timeline,original_pts[60:]))<0.035
            audio=run("/usr/bin/ffmpeg","-v","error","-i",str(path),"-map","0:a:0","-ac","1","-ar","48000",
                      "-f","s16le","-",capture_output=True).stdout
            assert 5.85<=len(audio)/96000<=6.15

            folder="/runtime-"+name
            assert all(seek_calls[(folder,2,f"part{i}.{ext}")]==0 for i in range(start,start+2))
            assert all(seek_calls[(folder,2,f"part{i}.{ext}")]==1 for i in range(start+2,start+5))
        print("Actual replacement MediaSession: 270 identical frames, target at source 5s after MSE bias removal")

        # Software resize forces the actual production profile to encode,
        # not remux. Compare decoded frame content and source-relative PTS
        # while allowing ordinary lossy-codec error.
        def raw_frames(path, resize=False):
            args=["/usr/bin/ffmpeg","-v","error","-i",str(path),"-map","0:v:0"]
            if resize:
                args+=["-vf","scale=160:90"]
            return run(*args,"-pix_fmt","yuv420p","-f","rawvideo","-",capture_output=True).stdout
        def packet_times(path, track="v:0"):
            lines=run("/usr/bin/ffprobe","-v","error","-select_streams",track,
                      "-show_entries","packet=pts_time","-of","csv=p=0",str(path),
                      capture_output=True,text=True).stdout.splitlines()
            return [float(v.split(",")[0]) for v in lines if v]
        frame_bytes=160*90*3//2
        scaled=raw_frames(media,True)
        assert len(scaled)==150*frame_bytes
        for name,start,ext in (("ts",11,"ts"),("fmp4",21,"m4s"),("aes",11,"ts")):
            path=root/f"runtime-sw-{name}.mp4"
            full=root/f"session-sw-{'fmp4' if name=='fmp4' else 'ts'}.mp4"
            frames=raw_frames(path)
            assert len(frames)==90*frame_bytes,(name,len(frames))
            assert len(raw_frames(full))==150*frame_bytes
            expected=scaled[60*frame_bytes:]
            mae=sum(abs(a-b) for a,b in zip(frames,expected))/len(frames)
            assert mae<5,(name,mae)
            timeline=packet_times(path)
            assert len(timeline)==90 and abs(timeline[0]-64)<0.035 and abs(timeline[15]-65)<0.035,(name,timeline[:16])
            assert max(abs(a-60-b) for a,b in zip(timeline,packet_times(full)[60:]))<0.035
            audio=run("/usr/bin/ffmpeg","-v","error","-i",str(path),"-map","0:a:0","-ac","1","-ar","48000",
                      "-f","s16le","-",capture_output=True).stdout
            assert 5.85<=len(audio)/96000<=6.15
            audio_pts=packet_times(path,"a:0")
            assert abs(audio_pts[0]-timeline[0])<0.1
            folder="/runtime-sw-"+name
            assert all(seek_calls[(folder,2,f"part{i}.{ext}")]==0 for i in range(start,start+2))
            assert all(seek_calls[(folder,2,f"part{i}.{ext}")]==1 for i in range(start+2,start+5))
            print(f"HLS software {name}: 90 resized frames, MAE={mae:.3f}, source PTS + audio PASS")
        def decoded_audio(path):
            buf=run("/usr/bin/ffmpeg","-v","error","-i",str(path),"-map","0:a:0","-ac","1","-ar","8000",
                    "-f","s16le","-",capture_output=True).stdout
            samples=array.array("h")
            samples.frombytes(buf)
            if sys.byteorder!="little":
                samples.byteswap()
            return samples
        for name,start,ext,channels in (("audio-ts",11,"ts",2),("audio-fmp4",21,"m4s",1),("sw-audio-ts",11,"ts",2)):
            path=root/f"runtime-{name}.mp4"
            full=root/f"session-{name}.mp4"
            codec=run("/usr/bin/ffprobe","-v","error","-select_streams","a:0","-show_entries",
                      "stream=codec_name,channels","-of","csv=p=0",str(path),capture_output=True,text=True).stdout.strip()
            assert codec==f"aac,{channels}",(name,codec)
            if name=="sw-audio-ts":
                frames=raw_frames(path)
                assert len(frames)==90*frame_bytes
                assert sum(abs(a-b) for a,b in zip(frames,scaled[60*frame_bytes:]))/len(frames)<5
            else:
                assert hashes(path)==reference[60:]
            pts=packet_times(path)
            whole_pts=packet_times(full)
            assert len(pts)==90 and len(whole_pts)==150
            assert abs(pts[0]-64)<0.035 and abs(pts[15]-65)<0.035
            assert abs(whole_pts[0]-60)<0.035
            assert max(abs(a-b) for a,b in zip(pts,whole_pts[60:]))<0.002
            audio_pts=packet_times(path,"a:0")
            full_audio_pts=packet_times(full,"a:0")
            assert abs(audio_pts[0]-pts[0])<0.1
            suffix=decoded_audio(path)
            whole=decoded_audio(full)
            assert 5.85<=len(suffix)/8000<=6.15,(name,len(suffix))
            # Compare at source 5.25s, after preroll and encoder warmup.
            # Correct using packet origins (including AAC priming).
            for checkpoint in (5.25,8.25):
                a=round((60+checkpoint-audio_pts[0])*8000)
                b=round((whole_pts[0]+checkpoint-full_audio_pts[0])*8000)
                x=suffix[a:a+2400]
                xnorm=sum(v*v for v in x)
                assert len(x)==2400 and xnorm>0
                def corr(lag):
                    y=whole[b+lag:b+lag+len(x)]
                    return sum(u*v for u,v in zip(x,y))/math.sqrt(xnorm*sum(v*v for v in y))
                lag=max(range(-480,481),key=corr)
                assert corr(lag)>0.88 and abs(lag)<=280,(name,checkpoint,lag,corr(lag))
                print(f"HLS AAC {name} at {checkpoint:.2f}s: sample correlation={corr(lag):.3f}, lag={lag/8:.1f}ms PASS")
            folder="/runtime-"+name
            assert all(seek_calls[(folder,2,f"part{i}.{ext}")]==0 for i in range(start,start+2))
            assert all(seek_calls[(folder,2,f"part{i}.{ext}")]==1 for i in range(start+2,start+5))
            print(f"HLS AAC {name}: 90 video frames, {len(suffix)/8000:.3f}s audio PASS")
        assert len(hashes(root / "ts-software.mp4")) == len(reference)
        assert hashes(root / "ts-aes.mp4") == reference[:30]
        print("HLS TS, fMP4 and AES-128 TS copy: 630 exact frame hashes (including session FIFO outputs); TS software: 150 frames PASS")
        # Decode the actual AAC stream as well; the shared worker must not
        # silently lose audio on either container or the software video path.
        for name in ("ts-copy", "fmp4-copy", "ts-software", "ts-aes", "session-ts", "session-fmp4"):
            audio = run("/usr/bin/ffmpeg", "-v", "error", "-i", str(root / f"{name}.mp4"),
                        "-map", "0:a:0", "-ac", "1", "-ar", "48000", "-f", "s16le", "-",
                        capture_output=True).stdout
            seconds = len(audio) / (48000 * 2)
            expected = 2 if name == "ts-aes" else 10
            assert expected-0.1 <= seconds <= expected+0.15, (name, seconds)
        for name in ("seek-ts", "seek-fmp4", "seek-aes"):
            audio = run("/usr/bin/ffmpeg", "-v", "error", "-i", str(root / f"{name}.mp4"),
                        "-map", "0:a:0", "-ac", "1", "-ar", "48000", "-f", "s16le", "-",
                        capture_output=True).stdout
            assert 5.85 <= len(audio) / 96000 <= 6.15
        print("AAC decoded on six full/short HLS outputs and three verified suffixes: PASS")
        assert calls["/master.m3u8"] == 2 and calls["/ts/index.m3u8"] == 2
        assert calls["/incorrect-variant"] == 0 and calls["/external.m3u8"] == 0
        assert calls["/rolling.m3u8"] == 2
        assert calls["/session-ts/index.m3u8"] == calls["/session-fmp4/index.m3u8"] == 1
        assert calls["/ts/part11.ts"] == 4  # two workers, unknown duration, missing-second
        assert all(calls[f"/ts/part{i}.ts"] == 2 for i in range(12, 16))
        assert all(calls[f"/fmp4/part{i}.m4s"] == 1 for i in range(21, 26))
        assert calls["/fmp4/init.mp4"] == 1 and calls["/missing.ts"] == 1
        assert calls["/key.bin"] == 1 and calls["/encrypted.ts"] == 1 and calls["/partial.ts"] == 1
        assert calls["/live-rolling.m3u8"] == 2
        assert all(calls[f"/liveparts/part{i}.ts"] == 0 for i in (11, 12))
        assert all(calls[f"/liveparts/part{i}.ts"] == 1 for i in (13, 14, 15))
        assert "synthetic-secret" not in "".join(p.read_text(errors="replace") for p in root.glob("*.log"))
        print("Finite HLS ordered whole segments, master choice, private HTTP ownership and credential containment: PASS")


if __name__ == "__main__":
    main(sys.argv[1])
