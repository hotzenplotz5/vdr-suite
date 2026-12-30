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


def check_recording(folder, channel, event=None, sample_segment=1, seek_seconds=0):
    if not re.fullmatch(r'I-[0-9]+-[0-9]+-[0-9]+(?:-[0-9]+)?', channel):
        raise ValueError()
    if not 1 <= sample_segment <= 99999 or seek_seconds < 0:
        raise ValueError()
    info, segment = folder / 'info', folder / f'{sample_segment:05d}.ts'
    if any(p.is_symlink() or not p.is_file() for p in (info, segment)):
        raise ValueError()
    with info.open('rb') as f:
        data = f.read(1048577)
    if len(data) > 1048576:
        raise ValueError()
    ids = [line.split()[1] for line in data.splitlines() if line.startswith(b'C ') and len(line.split()) >= 2]
    if ids != [channel.encode()]:
        raise ValueError()
    if event is not None:
        # The native info E record identifies the scheduled airing, not
        # the timer's padded recording start or the provider's event ID.
        event_rows = [line.split()[1:] for line in data.splitlines() if line.startswith(b'E ')]
        if (len(event_rows) != 1 or len(event_rows[0]) not in (3, 4, 5)
                or not all(re.fullmatch(rb'[0-9]{1,19}', part) for part in event_rows[0][:3])
                or not all(re.fullmatch(rb'[0-9a-fA-F]{1,2}', part) for part in event_rows[0][3:])):
            raise ValueError()
        if tuple(map(int, event_rows[0][:3])) != event:
            raise ValueError()
    # Restrict demuxing to local MPEG-TS and require decoded frames on both tracks.
    # An explicit offset is relative to the chosen segment, not the recording
    # timeline. Input seek keeps the sample bounded without decoding hours.
    seek = ('-ss', str(seek_seconds)) if seek_seconds else ()
    output = command('ffmpeg', '-nostdin', '-v', 'error', '-protocol_whitelist', 'file',
                     '-f', 'mpegts', *seek, '-i', str(segment.resolve()), '-map', '0:v:0', '-map', '0:a:0',
                     '-t', '2', '-f', 'framecrc', '-')
    tracks = {int(i) for i in re.findall(r'^([01]),', output, re.MULTILINE)}
    if tracks != {0, 1}:
        raise ValueError()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--recording', type=Path)
    parser.add_argument('--channel')
    parser.add_argument('--event-id', type=int, help='Native EPG event ID from VDR')
    parser.add_argument('--event-start', type=int, help='Native event start (Unix seconds)')
    parser.add_argument('--event-duration', type=int, help='Native event duration in seconds')
    parser.add_argument('--sample-segment', type=int, default=1, help='Native TS segment number, default 1')
    parser.add_argument('--seek-seconds', type=int, default=0, help='Sample offset relative to that segment')
    args = parser.parse_args()
    if bool(args.recording) != bool(args.channel):
        parser.error('--recording und --channel gemeinsam angeben')
    event_fields = (args.event_id, args.event_start, args.event_duration)
    event = None
    if any(value is not None for value in event_fields):
        if (not args.recording or any(value is None for value in event_fields)
                or not 0 <= args.event_id <= 0xffffffff
                or not 0 < args.event_start < 1 << 63 or not 0 < args.event_duration < 1 << 63):
            parser.error('Native Event-ID, Start und Dauer gemeinsam mit Aufnahme angeben')
        event = event_fields
    if (not 1 <= args.sample_segment <= 99999 or args.seek_seconds < 0
            or ((args.sample_segment != 1 or args.seek_seconds) and not args.recording)):
        parser.error('Gültiges TS-Segment und nichtnegativen Offset mit Aufnahme angeben')
    try:
        cards = inspect_devices()
    except (OSError, subprocess.SubprocessError):
        cards = set()
    print('IPTV-Geräte laut Startprotokoll:', len(cards) if cards else 'unbekannt')
    if args.recording:
        try:
            check_recording(args.recording, args.channel, event,
                            args.sample_segment, args.seek_seconds)
        except (ValueError, OSError, subprocess.SubprocessError):
            sys.exit('Aufnahme nicht bestätigt. Kanal, optionales EPG-Ereignis, Leserechte, TS-Datei und ffmpeg prüfen.')
        if event is not None:
            print('Native Event-ID, Start und Dauer stimmen mit Aufnahme-info überein.')
        if args.sample_segment == 1 and not args.seek_seconds:
            print('Kanal-ID stimmt. Bild und Ton im ersten TS-Segment dekodiert.')
        else:
            print(f'Kanal-ID stimmt. Bild und Ton in Segment {args.sample_segment:05d} '
                  f'ab Offset-Suche {args.seek_seconds} s dekodiert.')
    elif not cards:
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
