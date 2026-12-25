"""Populate a dedicated IPTV fallback directory from the public iptv-org DE list.

Run as an unprivileged user. Only a fixed public playlist is read. No provider
settings, channel streams, cookies or VDR credentials are used.
"""
import argparse
import concurrent.futures
import ipaddress
import os
from pathlib import Path
import re
import socket
import subprocess
import tempfile
import time
from urllib.parse import urlsplit

LIST = "https://iptv-org.github.io/iptv/countries/de.m3u"
HOSTS = {"i.imgur.com", "upload.wikimedia.org", "iptv-org.github.io",
         "raw.githubusercontent.com", "i.postimg.cc"}
PNG = b"\x89PNG\r\n\x1a\n"


def fetch(url, limit):
    parts = urlsplit(url)
    if (parts.scheme != "https" or parts.netloc not in HOSTS or
            not re.fullmatch(r"/[A-Za-z0-9._%/()+~-]{1,512}", parts.path)
            or parts.query or parts.fragment):
        raise ValueError("unapproved logo source")
    host = parts.netloc
    for result in socket.getaddrinfo(host, 443, type=socket.SOCK_STREAM):
        ip = ipaddress.ip_address(result[4][0])
        if not ip.is_global or ip.is_multicast:
            continue
        address = str(ip) if ip.version == 4 else f"[{ip}]"
        # Pin the checked address, verify TLS and never follow a redirect.
        response = subprocess.run([
            "curl", "-q", "--silent", "--fail", "--noproxy", "*",
            "--resolve", f"{host}:443:{address}", "--max-time", "8",
            "--proto", "=https", "--max-filesize", str(limit),
            "--write-out", "%{http_code}", url
        ], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, timeout=10)
        if response.returncode:
            continue
        if response.stdout[-3:] != b"200" or len(response.stdout) > limit+3:
            break
        return response.stdout[:-3]
    raise ValueError("download failed")


def candidates(text):
    entries = {}
    for line in text.splitlines():
        if not line.startswith("#EXTINF:") or len(line) > 8192:
            continue
        match = re.search(r'\btvg-logo="(https://[^"\s]+)"', line)
        if not match or "," not in line:
            continue
        name = " ".join(line.rsplit(",", 1)[1].lower().split())
        name = re.sub(r"(?:\s*(?:\(\d+p\)|\[geo-blocked\]|\[not 24/7\]))+$", "", name).strip()
        if not re.fullmatch(r"[a-z0-9äöüß ()+._-]{1,100}", name):
            continue
        url = match[1]
        if entries.setdefault(name, url) != url:
            entries[name] = None
    return [(name, url) for name, url in entries.items() if url][:500]


def thumbnail(data):
    if data.startswith(PNG):
        codec = "png"
    elif data.startswith(b"\xff\xd8\xff"):
        codec = "mjpeg"
    elif data.startswith(b"RIFF") and data[8:12] == b"WEBP":
        codec = "webp"
    else:
        raise ValueError("unsupported raster image")
    result = subprocess.run([
        "ffmpeg", "-nostdin", "-v", "error", "-max_alloc", "33554432",
        "-protocol_whitelist", "pipe", "-f", "image2pipe", "-c:v", codec,
        "-threads", "1", "-max_pixels", "4194304", "-i", "pipe:0",
        "-vf", "scale=240:144:force_original_aspect_ratio=decrease",
        "-frames:v", "1", "-map_metadata", "-1", "-threads", "1",
        "-f", "image2pipe", "-c:v", "png", "pipe:1"
    ], input=data, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, timeout=6)
    if result.returncode or not result.stdout.startswith(PNG) or len(result.stdout) > 262144:
        raise ValueError("invalid thumbnail")
    return result.stdout


def populate(directory, playlist):
    deadline = time.monotonic()+120

    def save(entry):
        name, url = entry
        path = directory/(name+".png")
        if time.monotonic() > deadline:
            return False
        try:
            if path.is_file() and time.time()-path.stat().st_mtime < 86400:
                return True
            image = thumbnail(fetch(url, 1048576))
            with tempfile.NamedTemporaryFile(dir=directory, delete=False) as out:
                out.write(image)
                os.fchmod(out.fileno(), 0o644)
            os.replace(out.name, path)
            return True
        except (ValueError, OSError, subprocess.SubprocessError):
            return False

    with concurrent.futures.ThreadPoolExecutor(max_workers=3) as pool:
        return sum(pool.map(save, candidates(playlist)))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    args = parser.parse_args()
    if not os.geteuid():
        parser.error("Use an unprivileged account")
    try:
        playlist = fetch(LIST, 4194304).decode("utf-8-sig")
        count = populate(args.directory, playlist)
    except (ValueError, OSError, subprocess.SubprocessError):
        parser.exit(1, "IPTV_LOGOS=SOURCE_UNAVAILABLE\n")
    print("IPTV_LOGOS_AVAILABLE="+str(count))
    if not count:
        raise SystemExit(1)
