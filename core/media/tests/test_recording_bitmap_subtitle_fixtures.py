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
        subprocess.run([str(binary), *manifests], check=True)


if __name__ == "__main__":
    main()
