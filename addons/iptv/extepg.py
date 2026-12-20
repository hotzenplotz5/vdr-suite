# SPDX-License-Identifier: GPL-3.0-or-later
"""Local administrator preview and explicit XMLTV handoff to Extepg."""
import argparse
from collections import Counter
from datetime import datetime, timedelta, timezone
import hashlib
import http.client
import os
from pathlib import Path
import re
import sqlite3
import stat
import struct
import sys
import xml.etree.ElementTree as ET


def check(ok):
    if not ok:
        raise ValueError()


def private(path, limit):
    with os.fdopen(os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK), 'rb') as f:
        info = os.fstat(f.fileno())
        check(stat.S_ISREG(info.st_mode) and info.st_uid == os.geteuid()
              and stat.S_IMODE(info.st_mode) == 0o600 and info.st_size <= limit)
        data = f.read(limit + 1)
        check(len(data) == info.st_size)
        return data


def hints(data):
    # M3uPrivateLocators v1. Never print the locator or an unmatched hint.
    magic, count = struct.unpack_from('<QQ', data)
    check(magic == 0x31534C5054564956 and 0 < count <= 250000)
    offset = 16 + 16 * count
    for i in range(count):
        start, size = struct.unpack_from('<QQ', data, 16 + 16 * i)
        check(start == offset and 2 <= size <= 131073 and start + size <= len(data))
        offset += size
        url, hint = data[start:offset].split(b'\0')
        check(url and max(len(url), len(hint)) <= 65536)
        yield hint.decode('utf-8', 'replace')
    check(offset == len(data))


def bindings(db, root, backend, source):
    check(re.fullmatch('[a-f0-9]{32}', source))
    info = root.lstat()
    check(stat.S_ISDIR(info.st_mode) and info.st_uid == os.geteuid()
          and stat.S_IMODE(info.st_mode) == 0o700)
    row = db.execute('''SELECT active_generation,revision,kind FROM iptv_sources
        WHERE backend_id=? AND source_id=? AND active_revision=revision''',
                     (backend, source)).fetchone()
    check(row and re.fullmatch('[a-f0-9]{32}', row[0]))
    gen, rev, kind = row
    values = list(hints(private(root / f'{source}.{gen}.locators', 72 << 20)))
    rows = db.execute('''SELECT b.tid,c.position FROM iptv_native_binding b
        JOIN iptv_catalog_entries c ON c.backend_id=b.backend AND c.source_id=b.source
        AND c.entry_id=b.entry WHERE b.backend=? AND b.source=? AND b.revision=?
        AND b.verified=1 AND c.generation=? AND c.kind='live' ORDER BY b.tid''',
                      (backend, source, rev, gen)).fetchall()
    result = {}
    counts = Counter(values)
    for tid, pos in rows:
        check(10000 <= tid <= 65535 and 0 <= pos < len(values))
        key = values[pos]
        result[f'I-1-{tid}-1'] = key if counts[key] == 1 and kind != 'xtream-live' else ''
    expected = db.execute("""SELECT count(*) FROM iptv_native_binding
        WHERE backend=? AND source=? AND revision=? AND verified=1""",
                          (backend, source, rev)).fetchone()[0]
    check(result and len(result) == expected)
    return result, gen, rev


def guide_hint(header):
    return bool(re.search(rb'(?i)\s(?:x-tvg-url|url-tvg|tvg-url)\s*=\s*["\x27]?https?://',
                          header.lstrip(b'\xef\xbb\xbf').split(b'\n', 1)[0]))


def stamp(value):
    check(re.fullmatch(r'[0-9]{14} [+-][0-9]{4}', value))
    return datetime.strptime(value, '%Y%m%d%H%M%S %z').astimezone(timezone.utc)


def plan(data, bindings, overrides, shift):
    # Accept plain UTF-8 only. Do not process DTDs or provider entities.
    check(len(data) <= 64 << 20 and b'\0' not in data and b'<!DOCTYPE' not in data)
    root = ET.fromstring(data.decode('utf-8-sig'))
    check(root.tag == 'tv' and abs(shift) <= 1440)
    ids = Counter(c.get('id') for c in root.findall('channel'))
    mapping = {}
    check(overrides.keys() <= bindings.keys())
    for native, hint in bindings.items():
        key = overrides.get(native, hint)
        if ids[key] == 1 and re.fullmatch(r'[A-Za-z0-9_][A-Za-z0-9_.-]{0,127}', key):
            mapping[native] = key
        else:
            check(native not in overrides)
    selected = set(mapping.values())
    output = ET.Element('tv')
    seen = set()
    for c in root.findall('channel'):
        if c.get('id') in selected:
            check((c.findtext('display-name') or '').strip())
            output.append(c)
    for event in root.findall('programme'):
        key = event.get('channel')
        if key not in selected:
            continue
        start, end = (stamp(event.get(k, '')) for k in ('start', 'stop'))
        check(start < end and (event.findtext('title') or '').strip())
        for field, t in [('start', start), ('stop', end)]:
            event.set(field, (t + timedelta(minutes=shift)).strftime('%Y%m%d%H%M%S +0000'))
        output.append(event)
        seen.add(key)
    check(seen == selected)
    return mapping, ET.tostring(output, encoding='utf-8')


def send(port, src, body):
    conn = http.client.HTTPConnection('127.0.0.1', port, timeout=30)
    try:
        conn.request('POST', '/extepg/insertxmltvepg?src=' + src, body,
                     {'Content-Type': 'application/xml; charset=utf-8'})
        check(200 <= conn.getresponse().status < 300)
    finally:
        conn.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('database', type=Path)
    parser.add_argument('backend')
    parser.add_argument('source')
    parser.add_argument('xmltv', type=Path)
    parser.add_argument('--playlist', type=Path)
    parser.add_argument('--map', action='append', default=[], metavar='VDR-ID=XMLTV-ID')
    parser.add_argument('--minutes', type=int, default=0)
    parser.add_argument('--port', type=int, default=8080)
    parser.add_argument('--publish', metavar='PREVIEW_SHA256')
    args = parser.parse_args()
    check(1 <= args.port <= 65535)
    dbpath = args.database.resolve(strict=True)
    root = dbpath.parent / 'secrets' / 'iptv'
    db = sqlite3.connect(dbpath.as_uri() + '?mode=ro', uri=True)
    db.execute('BEGIN')
    channels, gen, rev = bindings(db, root, args.backend, args.source)
    db.close()
    if not args.playlist and (root / f'{args.source}.{rev}.source').is_file():
        if guide_hint(private(root / f'{args.source}.{rev}.source', 64 << 20)[:65536]):
            print('XMLTV-Verweis in der Playlist erkannt.', file=sys.stderr)
    if args.playlist:
        with args.playlist.open('rb') as playlist:
            if guide_hint(playlist.read(65536)):
                print('XMLTV-Verweis in der Playlist erkannt.', file=sys.stderr)
    overrides = dict(pair.split('=', 1) for pair in args.map)
    check(len(overrides) == len(args.map))
    with args.xmltv.open('rb') as guide:
        mapping, body = plan(guide.read((64 << 20) + 1), channels, overrides, args.minutes)
    src = 'iptv-' + args.source
    lines = []
    for native in channels:
        if native in mapping:
            lines.extend([f'vdr:0:0 = {native}', f'{src}:{mapping[native]}:1 = {native}'])
        else:
            print(f'{native} offen, bitte --map verwenden', file=sys.stderr)
    fragment = '\n'.join(lines)
    digest = hashlib.sha256(f'{args.port}/{gen}/{rev}/{fragment}\n'.encode() + body).hexdigest()
    if args.publish:
        check(mapping and len(mapping) == len(channels) and args.publish == digest)
        send(args.port, src, body)
        print('Extepg hat die XMLTV-Anfrage angenommen.', file=sys.stderr)
    else:
        if fragment:
            print(fragment)
        if len(mapping) == len(channels):
            print('Vorschau geprüft. Zur Übergabe erneut mit --publish ' + digest, file=sys.stderr)
        else:
            return 2
    return 0


if __name__ == '__main__':
    try:
        sys.exit(main())
    except (ValueError, RecursionError, OSError, sqlite3.Error, ET.ParseError, struct.error,
            OverflowError, http.client.HTTPException):
        sys.exit('IPTV-EPG nicht bestätigt. Quelle, Zuordnung, XMLTV und Extepg prüfen.')
