"""Generate tiny synthetic bitmap subtitle fixtures without copyrighted media."""
import pathlib
import shutil
import subprocess
import sys
import tempfile

PGS = bytes.fromhex(
    "504700015f9000015f90160013078004381000008000000100000040006400c8"
    "504700015f9000015f9017000a0100006400c800020002"
    "504700015f9000015f9014000c0000001080800001eb8080ff"
    "504700015f9000015f90150013000000c000000c000200020101000001010000"
    "504700015f9000015f90800000"
    "504700041eb000041eb016000b0780043810000100000000"
    "504700041eb000041eb0800000"
)


def main():
    binary = pathlib.Path(sys.argv[1]).resolve()
    worker = pathlib.Path(sys.argv[2]).resolve()
    with tempfile.TemporaryDirectory(prefix="vdrsuite-bitmap-subtitles-") as directory:
        root = pathlib.Path(directory)
        (root / "fixture.sup").write_bytes(PGS)
        manifests = []
        for codec in ("pgs", "dvdsub", "dvbsub"):
            source = "fixture.sup"
            if codec != "pgs":
                source = f"sample-{codec}.mkv"
                subprocess.run([
                    "ffmpeg", "-nostdin", "-v", "error", "-y",
                    "-f", "lavfi", "-i", "color=size=720x576:rate=25:duration=3",
                    "-fix_sub_duration", "-i", "fixture.sup",
                    "-map", "0:v", "-map", "1:s", "-c:v", "mpeg2video",
                    "-c:s", codec, source,
                ], cwd=root, check=True)
            manifest = root / f"{codec}.ffconcat"
            manifest.write_text(f"ffconcat version 1.0\nfile '{source}'\n")
            manifests.append(str(manifest))
            workspace = root / f"workspace-{codec}"
            workspace.mkdir()
            shutil.copyfile(root / source, workspace / source)
            shutil.copyfile(manifest, workspace / "input.ffconcat")
            invocation = [str(worker), "0"]
            ready = subprocess.run(invocation, cwd=workspace, check=True,
                                   capture_output=True, text=True)
            assert ready.stdout == "BITMAP_SUBTITLE_READY\n"
            cache = workspace / "bitmap-subtitle-1"
            index = cache / "index"
            assert index.read_text().startswith("VDRSUITE_BITMAP_SUBTITLE_INDEX_V1\nE ")
            images = list(cache.glob("cue-*.png"))
            assert images and all(image.read_bytes().startswith(b"\x89PNG\r\n\x1a\n")
                                  for image in images)
            before = index.stat().st_mtime_ns
            subprocess.run(invocation, cwd=workspace, check=True, capture_output=True)
            assert index.stat().st_mtime_ns == before
            invalid = subprocess.run([str(worker), "1"], cwd=workspace,
                                     capture_output=True)
            assert invalid.returncode != 0 and not (workspace / "bitmap-subtitle-2").exists()
            assert not list(workspace.glob(".bitmap-subtitle-*"))
        # Match the production VDR workspace convention: two MPEG-TS
        # segments with explicit durations on the indexed concat timeline.
        segmented = root / "workspace-segmented"
        segmented.mkdir()
        shutil.copyfile(root / "fixture.sup", segmented / "fixture.sup")
        subprocess.run([
            "ffmpeg", "-nostdin", "-v", "error", "-y",
            "-f", "lavfi", "-i", "color=size=720x576:rate=25:duration=3",
            "-fix_sub_duration", "-i", "fixture.sup",
            "-map", "0:v", "-map", "1:s", "-c:v", "mpeg2video",
            "-c:s", "dvbsub", "-f", "mpegts", "source-000001.ts",
        ], cwd=segmented, check=True)
        shutil.copyfile(segmented / "source-000001.ts", segmented / "source-000002.ts")
        (segmented / "input.ffconcat").write_text(
            "ffconcat version 1.0\nfile 'source-000001.ts'\nduration 3.000000\n"
            "file 'source-000002.ts'\nduration 3.000000\n"
        )
        subprocess.run([str(worker), "0"], cwd=segmented, check=True, capture_output=True)
        events = [line.split() for line in
                  (segmented / "bitmap-subtitle-1" / "index").read_text().splitlines()
                  if line.startswith("E ")]
        visible_starts = [int(event[1]) for event in events if int(event[5]) > 0]
        assert visible_starts == [0, 3000], visible_starts
        assets = [line.split()[-1] for line in
                  (segmented / "bitmap-subtitle-1" / "index").read_text().splitlines()
                  if line.startswith("R ")]
        assert len(assets) == 2 and assets[0] == assets[1], assets
        assert len(list((segmented / "bitmap-subtitle-1").glob("cue-*.png"))) == 1
        # A published cache from a different track consumes the same session
        # budget. Sparse data exercises the boundary without a large fixture.
        limited = root / "workspace-limited"
        limited.mkdir()
        shutil.copyfile(root / "fixture.sup", limited / "fixture.sup")
        shutil.copyfile(root / "pgs.ffconcat", limited / "input.ffconcat")
        occupied = limited / "bitmap-subtitle-99"
        occupied.mkdir()
        with (occupied / "cue-0-0.png").open("wb") as file:
            file.truncate(256 * 1024 * 1024)
        rejected = subprocess.run([str(worker), "0"], cwd=limited, capture_output=True, text=True)
        assert rejected.returncode != 0
        assert "recording_bitmap_subtitle_cache_limit" in rejected.stderr
        assert not (limited / "bitmap-subtitle-1").exists()
        assert not list(limited.glob(".bitmap-subtitle-*"))
        # DVD bitmap stream-copy into a subtitle-only Matroska sidecar.
        # The first cue is deliberately five seconds into the recording.
        sidecar = root / "subtitles.bitmap.mks"
        subprocess.run([
            "ffmpeg", "-nostdin", "-v", "error", "-y",
            "-itsoffset", "5", "-i", "sample-dvdsub.mkv",
            "-map", "0:s:0", "-c:s", "copy", "-f", "matroska", str(sidecar)
        ], cwd=root, check=True)
        subprocess.run([str(binary), *manifests, str(sidecar)], check=True)
        sidecar_workspace = root / "workspace-sidecar"
        sidecar_workspace.mkdir()
        # Canonical public track 6 refers to ordinal 0 in the sidecar,
        # not ordinal 5 in the recording.
        subprocess.run([str(worker), "5", str(sidecar), "0"], cwd=sidecar_workspace,
                       check=True, capture_output=True)
        sidecar_index = sidecar_workspace / "bitmap-subtitle-6" / "index"
        assert "E 5000 " in sidecar_index.read_text()
        assert list(sidecar_index.parent.glob("cue-*.png"))
        invalid_path = root / "wrong.mks"
        shutil.copyfile(sidecar, invalid_path)
        invalid = subprocess.run([str(worker), "6", str(invalid_path), "0"],
                                 cwd=sidecar_workspace, capture_output=True)
        assert invalid.returncode != 0
        assert not (sidecar_workspace / "bitmap-subtitle-7").exists()


if __name__ == "__main__":
    main()
