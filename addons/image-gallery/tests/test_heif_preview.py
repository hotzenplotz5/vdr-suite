#!/usr/bin/env python3
"""Real offline HEVC still-image fixtures; grid and irot must decode fully."""
import struct
import subprocess
import sys
import tempfile
from pathlib import Path


def u16(n):
    return struct.pack(">H", n)


def u32(n):
    return struct.pack(">I", n)


def box(t, data):
    return u32(len(data) + 8) + t.encode() + data


def full(t, version, flags, data):
    return box(t, bytes([version]) + flags.to_bytes(3, "big") + data)


def get_box(path, name):
    data = path.read_bytes()
    i = data.index(name.encode())
    length = int.from_bytes(data[i - 4:i], "big")
    return data[i + 4:i - 4 + length]


def make_fixture(root, grid, rotate=False, width=64, height=64):
    items = [(1, "hvc1", get_box(root / "red.mp4", "mdat"))]
    if grid:
        items += [(2, "hvc1", get_box(root / "blue.mp4", "mdat")),
                  (3, "grid", bytes([0, 0, 0, 1]) + u16(128) + u16(64))]
    props = [box("hvcC", get_box(root / "red.mp4", "hvcC")),
             full("ispe", 0, 0, u32(width) + u32(height)),
             full("pixi", 0, 0, bytes([3, 8, 8, 8]))]
    if grid:
        props += [full("ispe", 0, 0, u32(128) + u32(64))]
    if rotate:
        props += [box("irot", bytes([1]))]
    ipma = full("ipma", 0, 0, u32(len(items)) + b"".join(
        u16(i) + bytes([3, 0x81, 2, 3] if t == "hvc1" else
                       ([3, 4, 3, 5] if rotate else [2, 4, 3]))
        for i, t, _ in items))
    iprp = box("iprp", box("ipco", b"".join(props)) + ipma)
    iinf = full("iinf", 0, 0, u16(len(items)) + b"".join(
        full("infe", 2, 0, u16(i) + u16(0) + t.encode() + b"\0")
        for i, t, _ in items))
    pitm = full("pitm", 0, 0, u16(3 if grid else 1))
    hdlr = full("hdlr", 0, 0, u32(0) + b"pict" + b"\0" * 12 + b"PictureHandler\0")
    iref = full("iref", 0, 0, box("dimg", u16(3) + u16(2) + u16(1) + u16(2))) if grid else b""
    ftyp = box("ftyp", b"heic" + u32(0) + b"mif1heic")

    def meta(start):
        offset, locations = start, b""
        for i, _, data in items:
            locations += u16(i) + u16(0) + u16(1) + u32(offset) + u32(len(data))
            offset += len(data)
        iloc = full("iloc", 0, 0, bytes([0x44, 0]) + u16(len(items)) + locations)
        return full("meta", 0, 0, hdlr + pitm + iloc + iinf + iref + iprp)

    m = meta(len(ftyp) + len(meta(0)) + 8)
    return ftyp + m + box("mdat", b"".join(data for _, _, data in items))


def run():
    helper, test = map(lambda p: str(Path(p).resolve()), sys.argv[1:])
    info = subprocess.check_output([helper, "--decoder-info"], timeout=10)
    assert b"LIBHEIF_VERSION=" in info and b"HEVC_DECODER=AVAILABLE" in info, info
    with tempfile.TemporaryDirectory(prefix="vdr-image-heif-") as directory:
        root = Path(directory)
        for color in ("red", "blue"):
            subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i",
                            "color=c=" + color + ":s=64x64", "-frames:v", "1",
                            "-c:v", "libx265", "-x265-params",
                            "pools=1:frame-threads=1:log-level=error",
                            "-tag:v", "hvc1", str(root / (color + ".mp4"))],
                           check=True, timeout=30)
        for name, grid, rotate in (("single", False, False), ("grid", True, False),
                                   ("rotated", True, True)):
            (root / (name + ".heic")).write_bytes(make_fixture(root, grid, rotate))
        large = root / "large"
        large.mkdir()
        subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i",
                        "testsrc2=size=1920x1080", "-frames:v", "1", "-c:v", "libx265",
                        "-x265-params", "pools=1:frame-threads=1:log-level=error",
                        "-tag:v", "hvc1", str(large / "red.mp4")],
                       check=True, timeout=45)
        (root / "big.heic").write_bytes(make_fixture(large, False, width=1920, height=1080))
        invalid = root / "invalid.heic"
        invalid.write_bytes(b"not a HEIF file")
        failure = subprocess.run([helper, str(invalid)], capture_output=True, timeout=10)
        assert failure.returncode != 0 and not failure.stdout
        assert b"HEIF read failed: code=" in failure.stderr, failure.stderr
        # Exercise the actual optional runtime staging target, not a second
        # hand-built package layout. No system directories are modified.
        stage = root / "stage"
        stage.mkdir()
        subprocess.run(["make", "stage-image-gallery-runtime", "PREFIX=/usr",
                        "DESTDIR=" + str(stage),
                        "BUILD_DIR=" + str(Path(helper).parent.parent)],
                       check=True, timeout=60)
        installed = stage / "usr/libexec/vdr-suite/addons/image/vdr-suite-heif-preview"
        assert installed.read_bytes() == Path(helper).read_bytes()
        assert (stage / "usr/share/vdr-suite/web/frontend/modules/image-gallery.js").is_file()
        subprocess.run([test, str(installed), directory], check=True, timeout=60)
        for name, width, height in (("single", 64, 64), ("grid", 128, 64),
                                    ("rotated", 64, 128)):
            path = str(root / (name + ".jpg"))
            size = subprocess.check_output(["ffprobe", "-v", "error", "-show_entries",
                                            "stream=width,height", "-of", "csv=p=0", path],
                                           timeout=10).decode().strip()
            assert size == f"{width},{height}", size
            rgb = subprocess.check_output(["ffmpeg", "-v", "error", "-i", path,
                                           "-frames:v", "1", "-threads", "1",
                                           "-f", "rawvideo", "-pix_fmt", "rgb24", "pipe:1"],
                                          timeout=10)
            def pixel(x, y):
                start = (y * width + x) * 3
                return rgb[start:start + 3]
            def red(p):
                return p[0] > 200 and p[2] < 40
            def blue(p):
                return p[2] > 200 and p[0] < 40
            if name == "grid":
                assert red(pixel(20, 30)) and blue(pixel(100, 30))
            elif name == "rotated":
                assert blue(pixel(30, 20)) and red(pixel(30, 100))
            else:
                assert red(pixel(30, 30))
        for name, size in (("big-thumb.jpg", "896,504"), ("big-full.jpg", "1920,1080")):
            actual = subprocess.check_output(["ffprobe", "-v", "error", "-show_entries",
                                              "stream=width,height", "-of", "csv=p=0",
                                              str(root / name)], timeout=10).decode().strip()
            assert actual == size, (name, actual)
        print("IMAGE_GALLERY_HEIF_SINGLE_GRID_ROTATION=PASS")
        print("IMAGE_GALLERY_HEIF_FULLSCREEN=PASS")


if __name__ == "__main__":
    run()
