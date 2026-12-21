# SPDX-License-Identifier: GPL-3.0-or-later
"""Read-only local IPTV device and VDR recording check."""
import argparse
from pathlib import Path
import re
import subprocess
import sys


def command(*args):
    return subprocess.run(args, stdin=subprocess.DEVNULL, capture_output=True,
                          timeout=15, check=True).stdout.decode(errors='replace')


def devices(log):
    pairs = re.findall(r'Creating IPTV device (\d+) \(CardIndex=(\d+)\)', log)
    return {int(card) for _, card in pairs}


def inspect_devices():
    invocation = command('systemctl', 'show', 'vdr.service', '-p', 'InvocationID', '--value').strip()
    if not re.fullmatch('[0-9a-f]{32}', invocation):
        return set()
    log = command('journalctl', '-b', '--no-pager', '-o', 'cat',
                  '_SYSTEMD_INVOCATION_ID=' + invocation, '--grep=Creating IPTV device', '-n', '256')
    return devices(log)


def check_recording(folder, channel):
    if not re.fullmatch(r'I-[0-9]+-[0-9]+-[0-9]+(?:-[0-9]+)?', channel):
        raise ValueError()
    info, segment = folder / 'info', folder / '00001.ts'
    if any(p.is_symlink() or not p.is_file() for p in (info, segment)):
        raise ValueError()
    with info.open('rb') as f:
        data = f.read(1048577)
    if len(data) > 1048576:
        raise ValueError()
    ids = [line.split()[1] for line in data.splitlines() if line.startswith(b'C ') and len(line.split()) >= 2]
    if ids != [channel.encode()]:
        raise ValueError()
    # Restrict demuxing to local MPEG-TS and require decoded frames on both tracks.
    output = command('ffmpeg', '-nostdin', '-v', 'error', '-protocol_whitelist', 'file',
                     '-f', 'mpegts', '-i', str(segment.resolve()), '-map', '0:v:0', '-map', '0:a:0',
                     '-t', '2', '-f', 'framecrc', '-')
    tracks = {int(i) for i in re.findall(r'^([01]),', output, re.MULTILINE)}
    if tracks != {0, 1}:
        raise ValueError()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--recording', type=Path)
    parser.add_argument('--channel')
    args = parser.parse_args()
    if bool(args.recording) != bool(args.channel):
        parser.error('--recording und --channel gemeinsam angeben')
    try:
        cards = inspect_devices()
    except (OSError, subprocess.SubprocessError):
        cards = set()
    print('IPTV-Geräte laut Startprotokoll:', len(cards) if cards else 'unbekannt')
    if args.recording:
        try:
            check_recording(args.recording, args.channel)
        except (ValueError, OSError, subprocess.SubprocessError):
            sys.exit('Aufnahme nicht bestätigt. Kanal, Leserechte, TS-Datei und ffmpeg prüfen.')
        print('Kanal-ID stimmt. Bild und Ton im ersten TS-Segment dekodiert.')
    elif not cards:
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
