# SPDX-License-Identifier: GPL-3.0-or-later
"""Local administrator preview and explicit XMLTV handoff to Extepg."""
import argparse
import base64
from collections import Counter
from contextlib import contextmanager
from datetime import datetime, timedelta, timezone
import fcntl
from functools import partial
import gzip
import hashlib
import io
import ipaddress
import socket
import ssl
import urllib.parse
import zlib
import json
import tempfile
import time
import http.client
import os
from pathlib import Path
import re
import sqlite3
import stat
import shlex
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


def catalog_hint_key(hint):
    # Match M3uSourceRuntime::hintKey (FNV-1a, repository identity only).
    value = 1469598103934665603
    for byte in hint.encode('utf-8'):
        value = ((value ^ byte) * 1099511628211) & ((1 << 64) - 1)
    return str(value)


def bindings(db, root, backend, source, catalog=None):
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
    use_catalog = catalog is not None and db.execute(
        "SELECT 1 FROM sqlite_master WHERE type='table' AND name='iptv_catalog_mapping'").fetchone()
    accepted = {}
    if use_catalog:
        accepted = {(name, group, kind, hint): (channel, feed)
                    for name, group, kind, hint, channel, feed in db.execute(
                        """SELECT name,grp,kind,hint_key,channel_id,feed_id
                        FROM iptv_catalog_mapping WHERE backend_id=? AND source_id=?""",
                        (backend, source))}
    columns = ',c.name,c.group_name,c.kind' if use_catalog else ''
    rows = db.execute('SELECT b.tid,c.position' + columns + ''' FROM iptv_native_binding b
        JOIN iptv_catalog_entries c ON c.backend_id=b.backend AND c.source_id=b.source
        AND c.entry_id=b.entry WHERE b.backend=? AND b.source=? AND b.revision=?
        AND b.verified=1 AND c.generation=? AND c.kind='live' ORDER BY b.tid''',
                      (backend, source, rev, gen)).fetchall()
    result = {}
    counts = Counter(values)
    for tid, pos, *identity in rows:
        check(10000 <= tid <= 65535 and 0 <= pos < len(values))
        key = values[pos]
        native = f'I-1-{tid}-1'
        result[native] = key if counts[key] == 1 and kind != 'xtream-live' else ''
        # A saved catalog correction is a proposal for this provider, not an
        # EPG override. It must match the same identity tuple as the C++ owner.
        if use_catalog and '\ufffd' not in key:
            selected = accepted.get((*identity, catalog_hint_key(key)))
            if selected and selected[0]:
                channel, feed = selected
                catalog[native] = channel + ('@' + feed if feed else '')
    expected = db.execute("""SELECT count(*) FROM iptv_native_binding
        WHERE backend=? AND source=? AND revision=? AND verified=1""",
                          (backend, source, rev)).fetchone()[0]
    check(result and len(result) == expected)
    return result, gen, rev


# XMLTV channel ID, optionally with one exact regional feed: "Channel.cc@Feed".
# Lookups compare the whole string; a feed is never dropped or guessed.
XMLTV_ID = r'(?=.{1,128}\Z)[A-Za-z0-9_][A-Za-z0-9_.-]*(?:@[A-Za-z0-9_][A-Za-z0-9_.-]*)?'


def guide_hint(header):
    return bool(re.search(rb'(?i)\s(?:x-tvg-url|url-tvg|tvg-url)\s*=\s*["\x27]?https?://',
                          header.lstrip(b'\xef\xbb\xbf').split(b'\n', 1)[0]))


def stamp(value):
    check(re.fullmatch(r'[0-9]{14} [+-][0-9]{4}', value))
    return datetime.strptime(value, '%Y%m%d%H%M%S %z').astimezone(timezone.utc)


def xmltv_root(data):
    # Accept plain UTF-8 only. Do not process DTDs or provider entities.
    check(len(data) <= 64 << 20 and b'\0' not in data and b'<!DOCTYPE' not in data)
    root = ET.fromstring(data.decode('utf-8-sig'))
    check(root.tag == 'tv')
    return root


def plan(data, bindings, overrides, shift):
    root = xmltv_root(data)
    check(abs(shift) <= 1440)
    ids = Counter(c.get('id') for c in root.findall('channel'))
    mapping = {}
    check(overrides.keys() <= bindings.keys())
    for native, hint in bindings.items():
        key = overrides.get(native, hint)
        if ids[key] == 1 and re.fullmatch(XMLTV_ID, key):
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


def mapping_preview(data, channels, overrides, shift, catalog):
    """Read-only provider-scoped mapping evidence, never automatic mapping."""
    root = xmltv_root(data)
    check(abs(shift) <= 1440 and overrides.keys() <= channels.keys())
    ids = Counter(c.get('id') for c in root.findall('channel'))
    named = {c.get('id') for c in root.findall('channel')
             if (c.findtext('display-name') or '').strip()}
    wanted = {overrides.get(native, hint) for native, hint in channels.items()} | set(catalog.values())
    programmes, invalid = set(), set()
    for event in root.findall('programme'):
        key = event.get('channel')
        if key not in wanted:
            continue
        programmes.add(key)
        try:
            start, end = (stamp(event.get(k, '')) for k in ('start', 'stop'))
            check(start < end and (event.findtext('title') or '').strip())
            for value in (start, end):
                value + timedelta(minutes=shift)
        except (ValueError, OverflowError):
            invalid.add(key)

    def state(key):
        if not key:
            return 'none'
        # Never shorten an ID the grammar rejects: that could name another region.
        if not re.fullmatch(XMLTV_ID, key):
            return 'unsupported-id'
        if ids[key] > 1:
            return 'ambiguous'
        if ids[key] != 1:
            return 'missing'
        if key not in named or key not in programmes:
            return 'incomplete'
        if key in invalid:
            return 'invalid-programme'
        return 'valid'

    rows = []
    for native, hint in channels.items():
        key = overrides.get(native, hint)
        current_state = state(key)
        current = key if current_state == 'valid' else None
        suggested = catalog.get(native)
        catalog_state = state(suggested)
        if catalog_state == 'valid':
            catalog_state = 'confirmed' if current == suggested else 'suggested'
        # Never disclose an unmatched playlist hint or provider URL.
        rows.append(dict(nativeId=native, currentId=current, currentState=current_state,
                         currentOrigin='manual' if native in overrides else 'playlist' if hint else None,
                         catalogId=suggested, catalogState=catalog_state,
                         conflict=bool(current and current != suggested and catalog_state == 'suggested')))
    return rows


LIMIT = 64 << 20


def provider_url(root, source, revision):
    return private(root / f'{source}.{revision}.guide-url', 8192).decode('ascii').rstrip('\r\n')


def provider_request(url):
    check(url.isascii() and all(32 < ord(c) < 127 for c in url))
    parsed = urllib.parse.urlsplit(url)
    check(parsed.scheme == 'https' and parsed.hostname and parsed.port in (None, 443)
          and not parsed.fragment and parsed.username is None and '\\' not in url
          and re.fullmatch('[a-zA-Z0-9.-]+', parsed.hostname))
    target = parsed.path or '/'
    check(not target.startswith('//'))
    if parsed.query:
        target += '?' + parsed.query
    return parsed.hostname, target


class ProviderConnection(http.client.HTTPSConnection):
    def connect(self):
        # Connect to the checked sockaddr, retaining the hostname for certificate verification.
        addresses = socket.getaddrinfo(self.host, 443, type=socket.SOCK_STREAM)
        check(addresses)
        for _, _, _, _, addr in addresses:
            ip = ipaddress.ip_address(addr[0])
            check(ip.is_global and not ip.is_multicast and not ip.is_reserved
                  and not getattr(ip, 'ipv4_mapped', None))
        family, kind, proto, _, addr = addresses[0]
        with socket.socket(family, kind, proto) as raw:
            raw.settimeout(self.timeout)
            raw.connect(addr)
            self.sock = ssl.create_default_context().wrap_socket(raw, server_hostname=self.host)


def decode_guide(data, compressed=False):
    # Shared 64 MiB bound for local grabber output and HTTPS acquisition.
    check(0 < len(data) <= LIMIT)
    if compressed or data.startswith(b'\x1f\x8b'):
        with gzip.GzipFile(fileobj=io.BytesIO(data)) as stream:
            data = stream.read(LIMIT + 1)
        check(0 < len(data) <= LIMIT)
    return data


def download(url):
    host, target = provider_request(url)
    conn = ProviderConnection(host, timeout=20)
    try:
        conn.request('GET', target, headers={'Accept-Encoding': 'gzip'})
        response = conn.getresponse()
        check(response.status == 200 and response.getheader('Content-Encoding', 'identity').lower()
              in ('gzip', 'identity'))
        size = response.getheader('Content-Length')
        if size is not None:
            check(0 < int(size) <= LIMIT)
        data = response.read(LIMIT + 1)
        check(0 < len(data) <= LIMIT and (size is None or len(data) == int(size)))
        return decode_guide(data, response.getheader('Content-Encoding', '').lower() == 'gzip')
    finally:
        conn.close()


def send(port, src, body):
    conn = http.client.HTTPConnection('127.0.0.1', port, timeout=30)
    try:
        conn.request('POST', '/extepg/insertxmltvepg?src=' + src, body,
                     {'Content-Type': 'application/xml; charset=utf-8'})
        check(200 <= conn.getresponse().status < 300)
    finally:
        conn.close()



def local_probe_json(port, path, limit):
    """Read only fixed loopback discovery endpoints; no redirect or upload."""
    conn = http.client.HTTPConnection('127.0.0.1', port, timeout=2)
    try:
        conn.request('GET', path, headers={'Accept': 'application/json',
                                           'Connection': 'close'})
        response = conn.getresponse()
        check(response.status == 200)
        data = response.read(limit + 1)
        check(len(data) <= limit)
        result = json.loads(data)
        check(isinstance(result, dict))
        return result
    finally:
        conn.close()


def probe_extepg(port):
    """API evidence is not evidence that any programme was imported."""
    check(1 <= port <= 65535)
    result = dict(state='not_verified', importVerified=False)
    try:
        spec = local_probe_json(port, '/q/openapi?format=json', 512 << 10)
        check(isinstance(spec.get('paths'), dict))
        route = spec['paths'].get('/extepg/insertxmltvepg')
        check(isinstance(route, dict) and isinstance(route.get('post'), dict))
        result['state'] = 'api_detected'
        health = local_probe_json(port, '/q/health/ready', 32 << 10)
        if health.get('status') == 'UP':
            result['state'] = 'api_ready'
        elif health.get('status') == 'DOWN':
            result['state'] = 'api_not_ready'
    except (OSError, ValueError, RecursionError, http.client.HTTPException):
        pass
    return result


def probe_read(path, limit):
    # procfs files report zero length. Never block on a FIFO or read
    # arbitrarily large content, and don't follow final-component symlinks.
    with os.fdopen(os.open(path, os.O_RDONLY | os.O_NONBLOCK | os.O_NOFOLLOW), 'rb') as f:
        check(stat.S_ISREG(os.fstat(f.fileno()).st_mode))
        data = f.read(limit + 1)
        check(len(data) <= limit)
        return data


def probe_epgd(proc=Path('/proc')):
    """Observe running instances and loaded XMLTV library, not installation."""
    result = dict(state='not_observed', xmltvPlugin='not_verified',
                  publication='owner_integration_required', importVerified=False)
    instances = []
    try:
        with os.scandir(proc) as entries:
            for index, entry in enumerate(entries):
                check(index < 32768)
                if not entry.name.isascii() or not entry.name.isdecimal():
                    continue
                try:
                    if probe_read(Path(entry.path) / 'comm', 256).strip() == b'epgd':
                        instances.append(Path(entry.path))
                except (OSError, ValueError):
                    # Process exit, hidepid or permissions: absence is not proof.
                    continue
                if len(instances) > 1:
                    result['state'] = 'ambiguous'
                    return result
    except (OSError, ValueError):
        result['state'] = 'not_verified'
        return result
    if not instances:
        return result
    result['state'] = 'running_observed'
    try:
        maps = probe_read(instances[0] / 'maps', 2 << 20)
        # Recheck the process name after the maps snapshot. Deleted libraries
        # and similarly named files must not count as a loaded plugin.
        check(probe_read(instances[0] / 'comm', 256).strip() == b'epgd')
        result['xmltvPlugin'] = (
            'observed' if re.search(rb'^[0-9a-f]+-[0-9a-f]+ r.x[ps] [^\n]*/libepgd-xmltv\.so(?:\.[0-9]+)*$', maps, re.M)
            else 'not_observed')
    except (OSError, ValueError):
        pass
    return result


def discover_backends(port, proc=Path('/proc')):
    # Advisory only. Never change configured routing (even if ExtEPG is
    # unavailable) and never offer epgd as a fallback before owner integration.
    return dict(existingPublicationBackend='extepg', automaticSwitch=False,
                extepg=probe_extepg(port), epgd=probe_epgd(proc))


def discovery_source_publication(database, source):
    """Report only the last private checkpoint, never an effective service setting."""
    check(re.fullmatch('[a-f0-9]{32}', source))
    try:
        root = database.resolve(strict=True).parent / 'secrets' / 'iptv'
        info = root.lstat()
        check(stat.S_ISDIR(info.st_mode) and info.st_uid == os.geteuid()
              and stat.S_IMODE(info.st_mode) == 0o700)
        state = json.loads(private(root / (source + '.guide-state'), 16 << 20))
        check(isinstance(state, dict))
        backend = state.get('backend', 'extepg')
        check(backend in ('extepg', 'epgd'))
        if state.get('pending') is True:
            return backend + '_pending'
        check(isinstance(state.get('scope'), str) and isinstance(state.get('content'), str))
        return backend + '_checkpoint'
    except FileNotFoundError:
        return 'no_checkpoint'
    except (OSError, ValueError, TypeError, RecursionError):
        return 'not_verified'


def discovery_main(argv):
    parser = argparse.ArgumentParser(description='Read-only local EPG backend diagnosis')
    parser.add_argument('--port', type=int, default=8080)
    parser.add_argument('--database', type=Path)
    parser.add_argument('--source')
    args = parser.parse_args(argv)
    check(1 <= args.port <= 65535 and (args.database is None) == (args.source is None))
    result = discover_backends(args.port)
    if args.source is not None:
        result['sourcePublication'] = discovery_source_publication(args.database, args.source)
    print(json.dumps(result, sort_keys=True))
    return 0


def epgd_owner_settings(data):
    """Conservative inventory of the relevant file settings, not an epgd parser."""
    check(b'\0' not in data)
    settings = {}
    for line in data.splitlines():
        line = line.strip()
        if not line or line.startswith(b'#'):
            continue
        key = re.match(rb'(xmltv\.(?:input|getdata)|channelmapcount)(?=$|[ \t=])',
                       line, re.I)
        if key is None:
            continue
        name = key.group().lower().decode('ascii')
        rest = line[key.end():].lstrip()
        check(rest.startswith(b'=') and name not in settings)
        settings[name] = rest[1:].strip()
    return settings


def epgd_file_observation(path):
    """Metadata only: no write, follow of final symlink, or access claim."""
    try:
        info = path.lstat()
    except FileNotFoundError:
        return dict(state='not_observed'), None
    except OSError:
        return dict(state='not_verified'), None
    if not stat.S_ISREG(info.st_mode):
        return dict(state='not_regular'), None
    return dict(state='regular_observed', uid=info.st_uid, gid=info.st_gid,
                mode=format(stat.S_IMODE(info.st_mode), '04o')), (info.st_dev, info.st_ino)


def inspect_epgd_owner(config_dir, updater=None):
    """Local, explicitly scoped inventory; never authorize or execute an owner."""
    result = dict(configScope='operator_supplied', config='not_verified',
                  inputKind='not_verified', acquisitionHook='not_verified',
                  channelmapCount='not_verified', mapFile={'state': 'not_verified'},
                  inputFile={'state': 'not_verified'}, inputHash={'state': 'not_verified'},
                  updater={'state': 'not_verified'}, observedFileAlias=False,
                  publication='owner_integration_required', importVerified=False)
    # No distro default, auto path selection, command execution or remote probe.
    check(config_dir.is_absolute() and (updater is None or updater.is_absolute()))
    config = config_dir / 'epgd.conf'
    channelmap = config_dir / 'channelmap.conf'
    result['mapFile'], map_id = epgd_file_observation(channelmap)
    config_info, config_id = epgd_file_observation(config)
    result['config'] = config_info['state']
    if config_id is not None:
        try:
            settings = epgd_owner_settings(probe_read(config, 256 << 10))
            result['config'] = 'observed'
            hook = settings.get('xmltv.getdata', b'')
            result['acquisitionHook'] = 'configured' if hook else 'not_configured_in_file'
            count = settings.get('channelmapcount')
            if count is None:
                result['channelmapCount'] = 'not_configured_in_file'
            elif re.fullmatch(rb'[0-9]{1,9}', count):
                result['channelmapCount'] = int(count)
            value = settings.get('xmltv.input', b'')
            if not value:
                result['inputKind'] = 'not_configured_in_file'
            elif value.startswith((b'http://', b'https://')):
                result['inputKind'] = 'remote'
            elif (value.startswith(b'/') and not re.search(rb"""[\x00-\x1f\x7f#"'$\\]""", value)
                  and b'..' not in value.split(b'/')):
                result['inputKind'] = 'absolute_local'
                path = Path(os.fsdecode(value))
                result['inputFile'], input_id = epgd_file_observation(path)
                result['inputHash'], hash_id = epgd_file_observation(Path(str(path) + '.hash'))
                identities = [i for i in (config_id, map_id, input_id, hash_id) if i is not None]
                result['observedFileAlias'] = len(set(identities)) != len(identities)
            else:
                result['inputKind'] = 'unsupported_or_ambiguous'
        except (OSError, ValueError):
            result['config'] = 'not_verified'
    if updater is not None:
        result['updater'], updater_id = epgd_file_observation(updater)
        if updater_id is not None:
            try:
                raw = probe_read(updater, 256 << 10)
                result['updater']['sha256'] = hashlib.sha256(raw).hexdigest()
                # Fingerprint an explicit candidate, do not claim installed
                # package identity or infer whether it is an active writer.
            except (OSError, ValueError):
                result['updater'] = {'state': 'not_verified'}
    return result


def owner_inspection_main(argv):
    parser = argparse.ArgumentParser(description='Read-only local epgd owner inventory')
    parser.add_argument('--config-dir', required=True, type=Path,
                        help='Effective epgd configuration directory verified by the operator')
    parser.add_argument('--channelmap-updater', type=Path,
                        help='Explicit existing map writer script to fingerprint, never execute')
    args = parser.parse_args(argv)
    print(json.dumps(inspect_epgd_owner(args.config_dir, args.channelmap_updater), sort_keys=True))
    return 0


def owner_file(path, limit):
    """An output the administrator created for epgd. The Suite never creates it,
    so owner, group and mode stay the administrator's decision. Anything an
    atomic replacement could not keep is refused instead of silently dropped."""
    path = os.path.realpath(path)
    with os.fdopen(os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK), 'rb') as f:
        info = os.fstat(f.fileno())
        check(stat.S_ISREG(info.st_mode) and info.st_uid == os.geteuid()
              and info.st_gid == os.getegid() and info.st_nlink == 1
              and not info.st_mode & 0o7000 and info.st_size <= limit
              and not os.listxattr(f.fileno()))  # ACLs and labels are xattrs
        data = f.read(limit + 1)
        check(len(data) == info.st_size)
    return data, stat.S_IMODE(info.st_mode)


def replace_owner_file(path, data, mode):
    path = Path(os.path.realpath(path))
    fd, name = tempfile.mkstemp(dir=path.parent, prefix='.' + path.name + '.')
    try:
        with os.fdopen(fd, 'wb') as out:
            out.write(data)
            out.flush()
            os.fchmod(out.fileno(), mode)  # the mode it already had
            check(os.fstat(out.fileno()).st_gid == os.getegid() and not os.listxattr(out.fileno()))
            os.fsync(out.fileno())
        os.replace(name, path)
    finally:
        Path(name).unlink(missing_ok=True)
    directory = os.open(path.parent, os.O_DIRECTORY)
    try:
        os.fsync(directory)
    finally:
        os.close(directory)


def map_lines(data):
    return [line.rstrip(b'\r') for line in data.split(b'\n')]


def pack(projection):
    body, fragment = projection
    return [base64.b64encode(zlib.compress(body)).decode('ascii'), fragment]


def unpack(value):
    stream = zlib.decompressobj()
    body = stream.decompress(base64.b64decode(value[0], validate=True), LIMIT + 1)
    check(stream.eof and len(body) <= LIMIT)
    return body, value[1]


def epgd_registry(path):
    """One target's shared foreign-feed configuration and source projections."""
    try:
        value = json.loads(private(path, 16 << 20))
    except FileNotFoundError:
        return {'foreign': None, 'sources': {}}
    check(isinstance(value, dict) and isinstance(value['sources'], dict)
          and (value['foreign'] is None or isinstance(value['foreign'], str)))
    return value


def epgd_memberships(root, key):
    return {path for path in root.glob('epgd-*.sources')
            if key in epgd_registry(path)['sources']}


class EpgdPublication:
    """Publish Suite guide sources to one epgd without ever writing the channelmap.

    The Suite owns two files the administrator created: the XMLTV input and a
    fragment naming the wanted map rows, both for all sources of this target.
    The channelmap owner applies the fragment. A source enters the XML only once
    the map carries its rows and the source's own current request is validated.
    Other sources contribute only their last applied projection. Everything is
    validated before the first file is changed.
    """
    name = 'epgd'

    def __init__(self, paths, root, backend, source, mapping, body, wait=30, *, dvb_priorities=None):
        self.xml_path, self.map_path, self.fragment_path, self.foreign_path = paths
        names = [os.path.realpath(n) for n in paths if n is not None]
        check(len(set(names)) == len(names))
        self.target = json.dumps([str(root)] + [os.path.realpath(n) for n in paths[:3]])
        self.set_id = hashlib.sha256(self.target.encode()).hexdigest()[:32]
        self.registry = root / f'epgd-{self.set_id}.sources'
        self.lock_path = root / f'epgd-{self.set_id}.lock'
        self.header = ('// vdr-suite set/' + self.set_id).encode('ascii')
        dvb = dvb_priorities is not None
        self.dvb = dvb
        self.key = backend + '/' + ('dvb:' if dvb else '') + source
        self.body = body
        self.wait = wait
        self.projection = (project_epgd(backend, source, mapping, body,
                                        dvb_priorities if dvb else dict.fromkeys(mapping, 1),
                                        dvb=dvb) if mapping else None)
        self.fragment = self.projection[1] if self.projection else ''
        self.status = 'sent'

    def effective_foreign(self, target):
        configured = target['foreign']
        requested = os.path.realpath(self.foreign_path) if self.foreign_path else None
        # A source omitting the target's foreign feed must not erase it.
        # Conflicting paths are a configuration error, not a second feed.
        check(configured is None or requested is None or configured == requested)
        effective = configured or requested
        if effective:
            check(effective not in {os.path.realpath(p) for p in
                                     (self.xml_path, self.map_path, self.fragment_path)})
        return effective

    def preview_digest(self, generation, revision, activation, version, provider):
        foreign = self.effective_foreign(epgd_registry(self.registry))
        prefix = (f'epgd/{self.xml_path}/{self.map_path}/{self.fragment_path}/{foreign}/'
                  f'{generation}/{revision}/{activation}/{version}/{provider}/{self.fragment}\n')
        return hashlib.sha256(prefix.encode() + self.body).hexdigest()

    def scope_digest(self, backend, revision, activation, offset):
        # Omitted foreign input means inherit the target's shared configuration.
        # This source's schedule is not invalidated when another source adds it.
        foreign = os.path.realpath(self.foreign_path) if self.foreign_path else None
        scope = (f'epgd/{backend}/{self.xml_path}/{self.map_path}/{self.fragment_path}/'
                 f'{foreign}/{revision}/{activation}/{offset}/{self.fragment}')
        return hashlib.sha256(scope.encode()).hexdigest()

    @contextmanager
    def locked(self):
        """One writer per target; bounded wait for another source's timer."""
        fd = os.open(self.lock_path, os.O_RDWR | os.O_CREAT | os.O_NOFOLLOW, 0o600)
        try:
            deadline = time.monotonic() + self.wait
            while True:
                try:
                    fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
                    break
                except BlockingIOError:
                    check(time.monotonic() < deadline)
                    time.sleep(0.1)
            yield
        finally:
            os.close(fd)

    def read_outputs(self):
        """Current files, refused unless empty or written for this target."""
        fragment, fragment_mode = owner_file(self.fragment_path, 4 << 20)
        check(not fragment or map_lines(fragment)[0] == self.header)
        xml, xml_mode = owner_file(self.xml_path, LIMIT)
        if xml:
            check(b'<!DOCTYPE' not in xml and b'\0' not in xml)
            check(ET.fromstring(xml).get('vdr-suite-source') in (self.set_id, 'released'))
        return fragment, fragment_mode, xml, xml_mode

    def plan(self, target, wanted, previous_fragment, *, advance=False):
        """Build outputs; only this source may advance its applied projection."""
        committed = target['sources']
        current_map = owned_or_public_read(self.map_path, 4 << 20)
        foreign_path = self.effective_foreign(target)
        foreign = owned_or_public_read(foreign_path, LIMIT) if foreign_path else None
        projections = {key: unpack(entry['wanted']) for key, entry in sorted(wanted.items())}
        rows = [row for _, fragment in projections.values()
                for row in fragment.encode('ascii').split(b'\n')]
        ours = set(rows) | (set(map_lines(previous_fragment)[1:]) - {b''})
        for entry in committed.values():
            for value in (entry['wanted'], entry['applied']):
                if value:
                    ours.update(value[1].encode('ascii').split(b'\n'))
        counts = Counter(map_lines(current_map))
        # A duplicate in the DVB source's wanted rows is not evidence that
        # the owner adopted an unambiguous mapping. Leave legacy IPTV
        # publication behavior and other sources' applied rows unchanged.
        if self.dvb and self.projection:
            check(all(counts[row] <= 1 for row in epgd_owned_rows(self.fragment)))
        present = set(counts)
        others = b'\n'.join(line for line in map_lines(current_map) if line not in ours)
        if projections:
            prepare_epgd_update(str(self.xml_path), others, b'', foreign, list(projections.values()))
        registry, included, applied_rows = {}, [], []
        ready = False
        for key in sorted(wanted):
            entry = dict(wanted[key])
            if key == self.key:
                ready = all(row in present for row in entry['wanted'][1].encode('ascii').split(b'\n'))
                if advance and ready:
                    entry['applied'] = entry['wanted']
            # Preserve the last applied EPG even when the map owner temporarily
            # removes its rows. Never advance another source's pending order.
            if entry['applied']:
                body, fragment = unpack(entry['applied'])
                included.append((body, fragment))
                applied_rows.extend(fragment.encode('ascii').split(b'\n'))
            registry[key] = entry
        root = ET.fromstring(combine_epgd(included, foreign)[0])
        root.set('vdr-suite-source', self.set_id if wanted else 'released')
        root.set('vdr-suite-map', hashlib.sha256(b'\n'.join(applied_rows)).hexdigest())
        fragment = self.header + b'\n' + b'\n'.join(rows) + b'\n' if rows else b''
        state = dict(foreign=foreign_path, sources=registry)
        check(len(json.dumps(state, separators=(',', ':'))) <= 16 << 20)
        return dict(fragment=fragment, xml=ET.tostring(root, encoding='utf-8'),
                    included=len(included), ready=ready, registry=state,
                    map_sha256=hashlib.sha256(current_map).hexdigest())

    def with_source(self, committed):
        applied = committed.get(self.key, {}).get('applied')
        return {**committed, self.key: dict(wanted=pack(self.projection), applied=applied)}

    def unchanged(self):
        """Read only: takes no lock, writes nothing, completes nothing."""
        check(self.projection)
        target = epgd_registry(self.registry)
        committed = target['sources']
        entry = committed.get(self.key)
        if not entry or entry['applied'] != entry['wanted']:
            return False
        if unpack(entry['wanted']) != tuple(self.projection):
            return False
        fragment, _, xml, _ = self.read_outputs()
        plan = self.plan(target, committed, fragment)
        return (plan['ready'] and fragment == plan['fragment'] and xml == plan['xml']
                and target == plan['registry'])

    def publish(self, validate=None, *, expected_plan_digest=None, before_write=None):
        check(self.projection)
        with self.locked():
            target = epgd_registry(self.registry)
            fragment, fragment_mode, xml, xml_mode = self.read_outputs()
            plan = self.plan(target, self.with_source(target['sources']), fragment, advance=True)
            write_xml = bool(plan['included'] or xml)
            # The target lock may have been contended. Recheck the caller's
            # approved source/provider/target scope after planning, before writes.
            if validate is not None:
                validate()
            if expected_plan_digest is not None:
                check(expected_plan_digest == epgd_plan_digest(plan))
                check(plan['map_sha256'] == hashlib.sha256(
                    owned_or_public_read(self.map_path, 4 << 20)).hexdigest())
            if before_write is not None:
                before_write(target)
            # Persist the shared configuration before the first output write,
            # without advancing any source. A crash after XML replacement but
            # before saving applied state must not forget the foreign feed.
            if target['foreign'] != plan['registry']['foreign']:
                save_state(self.registry, dict(foreign=plan['registry']['foreign'],
                                               sources=target['sources']))
            if fragment != plan['fragment']:
                replace_owner_file(self.fragment_path, plan['fragment'], fragment_mode)
            if write_xml and xml != plan['xml']:
                replace_owner_file(self.xml_path, plan['xml'], xml_mode)
            save_state(self.registry, plan['registry'])
        if not write_xml or not plan['ready']:
            self.status = 'pending'
            return ('epgd: Fragment bereitgestellt. XMLTV folgt erst, wenn der '
                    'Channelmap-Owner die Zeilen übernommen hat.')
        return 'epgd: XMLTV veröffentlicht. Reload und Import sind nicht bestätigt.'

    def remove(self, *, allow_unrecorded=False):
        """Withdraw only this source; retain the others' last applied guide."""
        with self.locked():
            target = epgd_registry(self.registry)
            committed = target['sources']
            if self.key not in committed and not allow_unrecorded:
                return
            fragment, fragment_mode, xml, xml_mode = self.read_outputs()
            if not committed and not fragment and not xml:
                return
            wanted = {key: value for key, value in committed.items() if key != self.key}
            plan = self.plan(target, wanted, fragment)
            if xml != plan['xml'] and (xml or plan['included']):
                replace_owner_file(self.xml_path, plan['xml'], xml_mode)
            if fragment != plan['fragment']:
                replace_owner_file(self.fragment_path, plan['fragment'], fragment_mode)
            save_state(self.registry, plan['registry'])


def epgd_plan_digest(plan):
    """Fingerprint the exact combined target update reviewed by the operator."""
    hashes = [hashlib.sha256(plan[key]).hexdigest() for key in ('fragment', 'xml')]
    registry = json.dumps(plan['registry'], sort_keys=True, separators=(',', ':')).encode()
    return hashlib.sha256(json.dumps([plan['map_sha256'], *hashes,
        hashlib.sha256(registry).hexdigest(), plan['ready']], separators=(',', ':')).encode()).hexdigest()


def owned_or_public_read(path, limit):
    """Read-only input of another owner (channelmap, foreign feed)."""
    with os.fdopen(os.open(os.path.realpath(path), os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK), 'rb') as f:
        info = os.fstat(f.fileno())
        check(stat.S_ISREG(info.st_mode) and info.st_size <= limit)
        data = f.read(limit + 1)
        check(len(data) == info.st_size)
        return data


class ExtEpgPublication:
    """Backend projection of a validated, source-scoped XMLTV plan.

    Acquisition, native binding validation, scheduling and checkpoint lifecycle
    stay in process(). Preserve the original ExtEPG digest/scope format so that
    existing approved previews and scheduled updates survive this extraction.
    A future backend must bind its own target and effective mapping to both
    fingerprints and must distinguish acceptance from native EPG readback.
    """

    def __init__(self, port, source, mapping, body):
        self.port = port
        self.source = 'iptv-' + source
        self.body = body
        lines = []
        for native, key in mapping.items():
            lines.extend([f'vdr:0:0 = {native}', f'{self.source}:{key}:1 = {native}'])
        self.fragment = '\n'.join(lines)

    def preview_digest(self, generation, revision, activation, version, provider):
        prefix = f'{self.port}/{generation}/{revision}/{activation}/{version}/{provider}/{self.fragment}\n'
        return hashlib.sha256(prefix.encode() + self.body).hexdigest()

    def scope_digest(self, backend, revision, activation, offset):
        scope = f'{backend}/{self.port}/{revision}/{activation}/{offset}/{self.fragment}'
        return hashlib.sha256(scope.encode()).hexdigest()

    name = 'extepg'
    status = 'sent'

    def unchanged(self):
        return True  # the server keeps what it accepted

    def publish(self):
        send(self.port, self.source, self.body)
        return 'Extepg hat die XMLTV-Anfrage angenommen.'


def epgd_external_id(backend, source, key):
    """Stable ASCII ID fitting both known epgd extid widths (10 and 50)."""
    identity = json.dumps([backend, source, key], ensure_ascii=True,
                          separators=(',', ':')).encode('ascii')
    digest = base64.b32encode(hashlib.sha256(identity).digest()).decode('ascii').lower()
    return 's' + digest[:9]


DVB_NATIVE_ID = r'[SCT][A-Za-z0-9.]*(-[0-9]+){3,4}'


def project_epgd(backend, source, mapping, body, merge, *, dvb=False):
    """Pure projection of the common validated guide plan; no host writes.

    Merge priorities are supplied by the mapping owner, not inferred from
    ExtEPG source order. The returned fragment is a proposal, not a map edit.
    """
    check(backend and re.fullmatch('[a-f0-9]{32}', source))
    check(mapping and merge.keys() == mapping.keys())
    # Keep DVB proposal IDs distinct from existing IPTV source IDs.
    namespace = 'dvb:' + source if dvb else source
    ids = {key: epgd_external_id(backend, namespace, key) for key in mapping.values()}
    check(len(set(ids.values())) == len(ids))
    root = ET.fromstring(body)
    check(root.tag == 'tv')
    check(Counter(c.get('id') for c in root.findall('channel')) ==
          Counter(ids.keys()))
    check({event.get('channel') for event in root.findall('programme')} == ids.keys())
    groups = {}
    for native, key in mapping.items():
        if dvb:
            check(re.fullmatch(DVB_NATIVE_ID, native))
        else:
            check(re.fullmatch(r'I-1-[0-9]+-1', native))
            check(10000 <= int(native.split('-')[2]) <= 65535)
        priority = merge[native]
        check(type(priority) is int and priority in (0, 1, 2, 3))
        groups.setdefault((ids[key], priority), []).append(native)
    for channel in root.findall('channel'):
        channel.set('id', ids[channel.get('id')])
    for event in root.findall('programme'):
        event.set('channel', ids[event.get('channel')])
    lines = [f'xmltv:{external}:{priority} = {",".join(natives)}'
             for (external, priority), natives in groups.items()]
    return ET.tostring(root, encoding='utf-8'), '\n'.join(lines)


def combine_epgd(projections, foreign_body=None, reserved_ids=()):
    """Combine complete source projections and an owner-supplied foreign feed.

    Reserved IDs include foreign channelmap IDs even without current events.
    No prior Suite source is implicitly replaced or deleted: the caller must
    supply the complete desired source set and the separate foreign snapshot.
    Collision checking is case-insensitive to cover DB collation differences.
    """
    if foreign_body is None:
        root = ET.Element('tv')
    else:
        check(len(foreign_body) <= LIMIT and b'\0' not in foreign_body
              and b'<!DOCTYPE' not in foreign_body)
        parser = ET.XMLParser(target=ET.TreeBuilder(insert_comments=True, insert_pis=True))
        root = ET.fromstring(foreign_body.decode('utf-8-sig'), parser=parser)
        check(root.tag == 'tv')
    foreign_ids = [channel.get('id', '').casefold() for channel in root.findall('channel')]
    check(all(foreign_ids) and len(foreign_ids) == len(set(foreign_ids)))
    occupied = set(foreign_ids) | {value.casefold() for value in reserved_ids}
    # A foreign programme referencing a missing definition still reserves its ID.
    occupied.update(event.get('channel', '').casefold() for event in root.findall('programme'))
    fragments = []
    native_ids = set()
    channels, programmes = [], []
    total = len(foreign_body or b'')
    for body, fragment in projections:
        total += len(body)
        check(total <= LIMIT)
        source = ET.fromstring(body)
        check(source.tag == 'tv')
        ids = [channel.get('id', '').casefold() for channel in source.findall('channel')]
        check(all(ids) and len(ids) == len(set(ids)) and not occupied.intersection(ids))
        occupied.update(ids)
        for line in fragment.splitlines():
            natives = line.split(' = ', 1)[1].split(',')
            check(not native_ids.intersection(natives))
            native_ids.update(natives)
        channels.extend(source.findall('channel'))
        programmes.extend(source.findall('programme'))
        fragments.append(fragment)
    # Insert definitions in one batch before the first foreign programme.
    # Preserve the relative order and content of all foreign elements.
    index = next((i for i, element in enumerate(root) if element.tag == 'programme'), len(root))
    root[index:index] = channels
    root.extend(programmes)
    # Bound the shared output just like the common XMLTV acquisition limit.
    body = ET.tostring(root, encoding='utf-8')
    check(len(body) <= LIMIT)
    return body, '\n'.join(fragments)



def epgd_map_row(line):
    """Conservative subset of epgd 1.4.42's channelmapfile parser."""
    text = re.sub(rb'[ \f\n\r\t\v]', b'', line).split(b'/', 1)[0].decode('utf-8')
    if not text:
        return None
    check(text.count('=') == 1)
    left, right = text.split('=')
    fields = left.split(':')
    natives = right.split(',')
    check(2 <= len(fields) <= 4 and all(fields))
    check(len(fields) < 3 or fields[2] in ('0', '1', '2', '3'))
    check(len(fields) < 4 or fields[3] in ('0', '1', 'y', 'Y', 'n', 'N'))
    check(all(re.fullmatch(r'[A-Za-z][A-Za-z0-9.]*(-[0-9]+){3,4}', n)
              for n in natives))
    return fields[0], fields[1], natives


def dvb_inventory(data, backend):
    """Validate an explicit full Public-v1 catalog snapshot, not live authority."""
    check(re.fullmatch(r'[A-Za-z0-9._-]{1,128}', backend))
    def unique_object(pairs):
        result = dict(pairs)
        check(len(result) == len(pairs))
        return result
    snapshot = json.loads(data, object_pairs_hook=unique_object)
    items, page, meta, links = (snapshot[key] for key in ('items', 'page', 'meta', 'links'))
    check(isinstance(items, list) and len(items) <= 50000)
    check(page['hasMore'] is False and page['nextCursor'] is None
          and type(page['limit']) is int and page['limit'] == max(1, len(items)))
    check(meta['partial'] is False and meta['sources'] == [dict(backendId=backend, state='ok')])
    check(links['self'] == '/api/v1/channels?backendId=' + backend + '&view=catalog'
          and links['next'] is None)
    seen, dvb = set(), set()
    for item in items:
        native = item['channelId']
        check(item['backendId'] == backend and isinstance(native, str)
              and re.fullmatch(r'[A-Za-z0-9._-]{1,256}', native) and native not in seen)
        seen.add(native)
        # VDR source letter and existing native IDs, not generated from names
        # or channel numbers. Keep the optional RID component if present.
        if re.fullmatch(DVB_NATIVE_ID, native):
            dvb.add(native)
    return dvb


def dvb_mapping_preview(data, verified_inventory, backend, native_ids, overrides, shift, owner_map=None):
    """Common XMLTV evidence for explicit DVB targets; never a publication plan."""
    check(0 < len(native_ids) <= 100 and len(native_ids) == len(set(native_ids)))
    check(set(native_ids) <= verified_inventory
          and overrides.keys() <= set(native_ids))
    wanted = set(native_ids)
    owner_rows = {native: [] for native in native_ids}
    if owner_map is not None:
        for line in map_lines(owner_map):
            parsed = epgd_map_row(line)
            if parsed:
                source, key, targets = parsed
                for native in targets:
                    if native in wanted:
                        owner_rows[native].append((source, key))
    # An existing XMLTV row is a hint, not proof it belongs to this provider.
    # Do not silently use it, even when the offered key is present exactly.
    hints = {}
    for native, entries in owner_rows.items():
        xmltv = [key for source, key in entries if source == 'xmltv']
        if len(xmltv) == 1 and re.fullmatch(XMLTV_ID, xmltv[0]):
            hints[native] = xmltv[0]
    rows = mapping_preview(data, dict.fromkeys(native_ids, ''), overrides, shift, hints)
    for row in rows:
        native = row['nativeId']
        entries = owner_rows[native]
        row['requestedId'] = row.pop('currentId')
        row['requestedState'] = row.pop('currentState')
        row.pop('currentOrigin')
        # Report only an XMLTV key with verified syntax (never arbitrary map
        # contents, names, provider URLs or XML programme data).
        row['ownerCandidateId'] = row.pop('catalogId')
        candidate_state = row.pop('catalogState')
        row['ownerCandidateState'] = {'confirmed': 'matches-request', 'suggested': 'available'}.get(
            candidate_state, candidate_state)
        row['ownerCandidateDiffers'] = row.pop('conflict')
        row['ownerMap'] = ('not_checked' if owner_map is None else
                           'external_present' if any(source != 'vdr' for source, _ in entries)
                           else 'native_only' if entries else 'unmapped')
        row['externalRows'] = (None if owner_map is None else
                               sum(source != 'vdr' for source, _ in entries))
    return dict(backend=backend, inventory='exported_snapshot', publication='not_available',
                rows=rows)


def dvb_preview_main(argv):
    parser = argparse.ArgumentParser(description='Read-only DVB/XMLTV mapping evidence for a local operator')
    parser.add_argument('--backend', required=True)
    parser.add_argument('--inventory', required=True, type=Path,
                        help='Saved complete Public-v1 channels view=catalog JSON (one backend)')
    parser.add_argument('--xmltv', required=True, type=Path)
    parser.add_argument('--native-id', action='append', default=[])
    parser.add_argument('--map', action='append', default=[], metavar='VDR-ID=XMLTV-ID')
    parser.add_argument('--minutes', type=int, default=0)
    parser.add_argument('--epgd-map', type=Path, help='Optional existing owner channelmap, only read')
    args = parser.parse_args(argv)
    pairs = [value.split('=', 1) for value in args.map]
    check(all(len(pair) == 2 and pair[1] for pair in pairs))
    overrides = dict(pairs)
    check(len(overrides) == len(args.map) and len(set(args.native_id)) == len(args.native_id))
    native_ids = list(dict.fromkeys(args.native_id + list(overrides)))
    check(0 < len(native_ids) <= 100 and abs(args.minutes) <= 1440)
    inventory = owned_or_public_read(args.inventory, 64 << 20)
    # Reject foreign/stale-in-snapshot targets before parsing guide or map.
    verified_inventory = dvb_inventory(inventory, args.backend)
    check(set(native_ids) <= verified_inventory)
    data = decode_guide(owned_or_public_read(args.xmltv, LIMIT))
    owner = owned_or_public_read(args.epgd_map, 16 << 20) if args.epgd_map else None
    result = dvb_mapping_preview(data, verified_inventory, args.backend, native_ids, overrides, args.minutes, owner)
    print(json.dumps(result, ensure_ascii=True, separators=(',', ':')))
    return 0


def dvb_manifest(backend, source, target, mapping, minutes, priorities):
    """Portable operator input, not a second runtime configuration owner."""
    check(isinstance(backend, str) and re.fullmatch(r'[A-Za-z0-9._-]{1,128}', backend))
    check(isinstance(source, str) and re.fullmatch('[a-f0-9]{32}', source))
    check(target in ('extepg', 'epgd'))
    check(type(minutes) is int and abs(minutes) <= 1440)
    check(isinstance(mapping, dict) and 0 < len(mapping) <= 100)
    check(isinstance(priorities, dict) and priorities.keys() == mapping.keys())
    for native, key in mapping.items():
        check(re.fullmatch(DVB_NATIVE_ID, native) and len(native) <= 256)
        check(isinstance(key, str) and re.fullmatch(XMLTV_ID, key))
        priority = priorities[native]
        check(type(priority) is int and priority in (
            (0, 1, 2, 3) if target == 'epgd' else (1, 2)))
    return dict(version=1, backend=backend, source=source, target=target,
                mapping=mapping, minutes=minutes, priorities=priorities)


def validated_dvb_manifest(manifest):
    """Structural validation is shared by preview, publication and removal."""
    check(isinstance(manifest, dict) and type(manifest.get('version')) is int
          and manifest['version'] == 1)
    cfg = dvb_manifest(*(manifest[key] for key in
        ('backend', 'source', 'target', 'mapping', 'minutes', 'priorities')))
    check(cfg == manifest)
    return cfg


def dvb_validated_plan(cfg, inventory, data):
    mapping = cfg['mapping']
    check(mapping.keys() <= dvb_inventory(inventory, cfg['backend']))
    actual, body = plan(data, dict.fromkeys(mapping, ''), mapping, cfg['minutes'])
    check(actual == mapping and len(body) <= LIMIT)
    return actual, body


def dvb_owner_proposal(manifest, inventory, data, owner_map=None):
    """Revalidate the saved intent and serialize an owner-ready proposal only."""
    cfg = validated_dvb_manifest(manifest)
    backend, source, target = (cfg[key] for key in ('backend', 'source', 'target'))
    actual, body = dvb_validated_plan(cfg, inventory, data)
    if target == 'epgd':
        body, fragment = project_epgd(backend, source, actual, body, cfg['priorities'], dvb=True)
        external_ids = {epgd_external_id(backend, 'dvb:' + source, key)
                        for key in actual.values()}
        owner = None
        if owner_map is not None:
            # Even an exact generated ID is not proof of ownership. Do not
            # adopt, remove or replace any existing owner row.
            owner = dict(existingExternalTargets=[], generatedIdRows=0)
            targets = set()
            for line in map_lines(owner_map):
                row = epgd_map_row(line)
                if row:
                    kind, key, natives = row
                    if kind != 'vdr':
                        targets.update(set(natives) & actual.keys())
                    if kind == 'xmltv' and key in external_ids:
                        owner['generatedIdRows'] += 1
            owner['existingExternalTargets'] = sorted(targets)
        publication_source = 'xmltv'
    else:
        check(owner_map is None)
        publication_source = 'dvb-' + source
        # The operator explicitly chooses source position. Never emit a
        # vdr row or reorder existing DVB EIT/native source configuration.
        fragment = '\n'.join(f'{publication_source}:{key}:{cfg["priorities"][native]} = {native}'
                             for native, key in actual.items())
        owner = None
    check(len(body) <= LIMIT)
    return dict(backend=backend, target=target, source=publication_source,
                inventory='exported_snapshot', publication='proposal_only',
                ownerMap=owner, fragment=fragment, xmltv=body.decode('utf-8'),
                xmlSha256=hashlib.sha256(body).hexdigest(),
                manifestSha256=hashlib.sha256(json.dumps(
                    cfg, sort_keys=True, separators=(',', ':')).encode()).hexdigest())


def native_epg_events(data, native, at):
    """Parse one complete SVDRP LSTE <channel-id> AT <unix-time> reply."""
    check(len(data) <= 1 << 20 and b'\0' not in data)
    channel = event = None
    opened = finished = greeted = closed = False
    events = []
    for line in data.decode('utf-8').splitlines():
        if line.startswith('220 '):
            check(not (greeted or opened or finished or closed))
            greeted = True
        elif line.startswith('221 '):
            check(finished and not closed)
            closed = True
        elif line == '215 End of EPG data':
            check(not finished and channel is None and event is None)
            finished = True
        else:
            check(not finished and not closed and line.startswith('215-'))
            row = line[4:]
            if row.startswith('C '):
                check(not opened and channel is None and event is None)
                channel = row[2:].split(' ', 1)[0]
                check(channel == native)
                opened = True
            elif row == 'c':
                check(channel is not None and event is None)
                channel = None
            elif row.startswith('E '):
                check(channel is not None and event is None)
                fields = row[2:].split()
                check(len(fields) in (3, 4, 5) and all(
                    re.fullmatch(r'[0-9]{1,19}', field) for field in fields[:3])
                    and all(re.fullmatch(r'[a-fA-F0-9]{1,2}', field) for field in fields[3:]))
                ident, start, duration = map(int, fields[:3])
                check(0 <= ident <= 0xffffffff and duration > 0
                      and start <= at < start + duration)
                event = dict(id=ident, start=start, end=start + duration)
            elif row.startswith('T '):
                check(event is not None and 'title' not in event and row[2:].strip())
                event['title'] = row[2:]
            elif row == 'e':
                check(event is not None and 'title' in event)
                events.append(event)
                event = None
            else:
                check(event is not None and len(row) >= 2 and
                      row[0] in 'SDGRXV@' and row[1] == ' ')
    check(finished and channel is None and event is None)
    return events


def native_readback_expected(data, native, key, shift, at):
    """Prepare the exact guide airing once for the selected channel and instant."""
    check(len(native) <= 256 and re.fullmatch(
        r'(?:I-[0-9]+-[0-9]+-[0-9]+(?:-[0-9]+)?|' + DVB_NATIVE_ID + r')', native))
    check(type(at) is int and 0 < at < 1 << 63 and abs(shift) <= 1440)
    _, body = plan(data, {native: ''}, {native: key}, shift)
    expected = []
    for event in ET.fromstring(body).findall('programme'):
        start, end = (int(stamp(event.get(k)).timestamp()) for k in ('start', 'stop'))
        if start <= at < end:
            expected.append((start, end, event.findtext('title')))
    return expected


def native_readback_observation(expected, native, at, reply):
    actual = native_epg_events(reply, native, at)
    state = ('ambiguous' if len(expected) > 1 or len(actual) > 1 else
             'no_expected_programme' if not expected else
             'not_observed' if not actual else
             'exact_in_native_reply' if expected[0] ==
                (actual[0]['start'], actual[0]['end'], actual[0]['title']) else
             'different_in_native_reply')
    # No provider names, programme text, credentials or other channel IDs.
    result = dict(nativeId=native, at=at, expected=len(expected), observed=len(actual),
                  comparison=state, sourceAttribution='not_verified', importVerified=False)
    if state == 'exact_in_native_reply':
        result['eventId'] = actual[0]['id']
    return result


def native_readback(data, native, key, shift, at, reply):
    """Compare exact title and UTC airing interval, never attribute the source."""
    expected = native_readback_expected(data, native, key, shift, at)
    return native_readback_observation(expected, native, at, reply)


def native_readback_pair(data, native, key, shift, at, before, after):
    """Compare two explicitly supplied replies against the same airing."""
    expected = native_readback_expected(data, native, key, shift, at)
    old = native_readback_observation(expected, native, at, before)
    new = native_readback_observation(expected, native, at, after)
    first, last = old['comparison'], new['comparison']
    exact = 'exact_in_native_reply'
    if first in ('ambiguous', 'no_expected_programme') or last in ('ambiguous', 'no_expected_programme'):
        transition = 'inconclusive'
    elif first == exact:
        transition = 'already_exact' if last == exact else 'lost_exact'
    elif last == exact:
        transition = 'became_exact'
    else:
        transition = 'no_exact_observed'
    # The input order is supplied by the operator. Even a changed exact
    # airing does not establish backend attribution or observed import.
    return dict(nativeId=native, at=at, minutes=shift, transition=transition,
                before={k: old[k] for k in ('comparison', 'expected', 'observed', 'eventId') if k in old},
                after={k: new[k] for k in ('comparison', 'expected', 'observed', 'eventId') if k in new},
                sourceAttribution='not_verified', importVerified=False)


def native_readback_main(argv):
    parser = argparse.ArgumentParser(description='Read-only XMLTV versus native VDR LSTE snapshot')
    parser.add_argument('--native-id', required=True)
    parser.add_argument('--xmltv-id', required=True)
    parser.add_argument('--xmltv', type=Path, required=True)
    parser.add_argument('--minutes', type=int, default=0)
    parser.add_argument('--at', type=int, required=True)
    parser.add_argument('--svdrp-output', default='-', help='Saved LSTE reply, or - for stdin')
    parser.add_argument('--before-svdrp-output', type=Path,
                        help='Optional saved earlier LSTE reply for the same channel and instant')
    args = parser.parse_args(argv)
    raw = owned_or_public_read(args.xmltv, LIMIT)
    guide_sha256 = hashlib.sha256(raw).hexdigest() if args.before_svdrp_output is not None else None
    data = decode_guide(raw)
    del raw
    reply = (sys.stdin.buffer.read((1 << 20) + 1) if args.svdrp_output == '-' else
             owned_or_public_read(Path(args.svdrp_output), 1 << 20))
    if args.before_svdrp_output is not None:
        before = owned_or_public_read(args.before_svdrp_output, 1 << 20)
        result = native_readback_pair(data, args.native_id, args.xmltv_id,
                                      args.minutes, args.at, before, reply)
        result['guideSha256'] = guide_sha256
        print(json.dumps(result, separators=(',', ':')))
        return 0 if result['transition'] == 'became_exact' else 2
    result = native_readback(data, args.native_id, args.xmltv_id, args.minutes, args.at, reply)
    print(json.dumps(result, separators=(',', ':')))
    return 0 if result['comparison'] == 'exact_in_native_reply' else 2


def dvb_extepg_rows(data, source):
    check(b'\0' not in data)
    result = []
    for raw in data.decode('utf-8-sig').splitlines():
        line = raw.split('//', 1)[0].strip()
        if not line:
            continue
        check(line.count('=') == 1)
        left, right = (part.strip() for part in line.split('='))
        name, sep, remainder = left.partition(':')
        key, colon, order = remainder.rpartition(':')
        check(sep and colon and name.strip() and key.strip() and
              re.fullmatch(r'[0-9]+', order.strip()))
        natives = [native.strip() for native in right.split(',')]
        check(all(re.fullmatch(r'[A-Za-z][A-Za-z0-9.]*(-[0-9]+){3,4}', native)
                  for native in natives))
        # Other owner's source rows may use orders beyond 2 and
        # arbitrary external IDs. Never interpret or change those.
        if name.strip() == source:
            result.extend((native, key.strip(), int(order)) for native in natives)
    return Counter(result)


def dvb_extepg_handoff(proposal, inventory, owner_export, port):
    """Bind the existing ExtEPG XMLTV import to a reviewed owner export.

    The export is evidence of mapping intent, not live server state. ExtEPG
    needs the first XMLTV import before its channels can be selected in the
    native mapping UI. Missing rows are therefore not a publication conflict.
    An existing different mapping for this source is a conflict: insert_xml
    replaces the source's not-delivered events/channels.
    """
    check(proposal['target'] == 'extepg' and 1 <= port <= 65535)
    source = proposal['source']
    expected = dvb_extepg_rows(proposal['fragment'].encode('utf-8'), source)
    actual = dvb_extepg_rows(owner_export, source)
    matched = sum((expected & actual).values())
    conflict = bool(actual - expected)
    state = ('conflict' if conflict else 'complete_in_export' if actual == expected
             else 'partial_in_export' if matched else 'unmapped_in_export')
    fingerprint = hashlib.sha256(json.dumps([
        'dvb-extepg-v1', port, proposal['manifestSha256'], proposal['xmlSha256'],
        proposal['fragment'], hashlib.sha256(inventory).hexdigest(),
        hashlib.sha256(owner_export).hexdigest()
    ], ensure_ascii=True, separators=(',', ':')).encode()).hexdigest()
    return dict(port=port, mapping=state, matched=matched, total=sum(expected.values()),
                owner='exported_snapshot', publicationDigest=None if conflict else fingerprint)


def unique_dvb_object(pairs):
    result = dict(pairs)
    check(len(result) == len(pairs))
    return result



def dvb_guide_root(database):
    root = database.resolve(strict=True).parent / 'secrets' / 'iptv'
    info = root.lstat()
    check(stat.S_ISDIR(info.st_mode) and info.st_uid == os.geteuid()
          and stat.S_IMODE(info.st_mode) == 0o700)
    return root


def dvb_scope(cfg):
    return hashlib.sha256(json.dumps([cfg['backend'], cfg['source']],
                        separators=(',', ':')).encode()).hexdigest()


def dvb_guide_state(root, cfg):
    path = root / ('dvb-' + cfg['source'] + '.guide-state')
    try:
        state = json.loads(private(path, 16 << 20))
    except FileNotFoundError:
        return path, {}
    check(isinstance(state, dict) and state.get('scope') == dvb_scope(cfg)
          and state.get('backend') in ('extepg', 'epgd')
          and isinstance(state.get('target'), str)
          and type(state.get('pending')) is bool)
    if state['backend'] == 'epgd':
        check(isinstance(state.get('coverage'), dict) and all(
            re.fullmatch(r's[a-z2-7]{9}', key) for key in state['coverage']))
    return path, state


def dvb_epgd_memberships(root, cfg):
    suffix = '/dvb:' + cfg['source']
    key = cfg['backend'] + suffix
    membership = set()
    for path in root.glob('epgd-*.sources'):
        matches = [name for name in epgd_registry(path)['sources'] if name.endswith(suffix)]
        check(all(name == key for name in matches))
        if matches:
            membership.add(path)
    return membership


@contextmanager
def dvb_guide_lock(root, cfg):
    lock = os.open(root / ('dvb-' + cfg['source'] + '.guide-lock'),
                   os.O_RDWR | os.O_CREAT | os.O_NOFOLLOW, 0o600)
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        yield
    finally:
        os.close(lock)


def dvb_publication_state(root, cfg, target, *, registry=None):
    path, state = dvb_guide_state(root, cfg)
    check(not state or (state['backend'] == cfg['target'] and state['target'] == target))
    members = dvb_epgd_memberships(root, cfg)
    check(members <= ({registry} if registry else set()))
    return path, state


def dvb_checkpoint(cfg, target, previous, pending=True):
    # Reuse the existing guide checkpoint fields. For epgd, preserve the
    # last observed interval coverage of every projected external ID until
    # the native owner has withdrawn its rows.
    return dict(previous, scope=dvb_scope(cfg), backend=cfg['target'],
                target=target, pending=pending)


def dvb_extepg_approval(handoff, root, cfg, state):
    if handoff['publicationDigest'] is None:
        return None
    return hashlib.sha256(json.dumps([handoff['publicationDigest'], str(root),
        state], sort_keys=True, separators=(',', ':')).encode()).hexdigest()


def dvb_manifest_main(argv, export, publish=False, *, web=None):
    parser = argparse.ArgumentParser(description='Portable DVB mapping and local native owner proposal')
    parser.add_argument('--inventory', required=True, type=Path)
    parser.add_argument('--xmltv', required=True, type=Path)
    if export:
        parser.add_argument('--backend', required=True)
        parser.add_argument('--source', required=True, help='Stable operator-chosen 32-hex provider ID')
        parser.add_argument('--target', required=True, choices=('extepg', 'epgd'))
        parser.add_argument('--map', required=True, action='append', metavar='VDR-ID=XMLTV-ID')
        parser.add_argument('--priority', required=True, action='append', metavar='VDR-ID=NUMBER')
        parser.add_argument('--minutes', type=int, default=0)
    else:
        parser.add_argument('--mapping-file', required=True, type=Path)
        maps = parser.add_mutually_exclusive_group()
        maps.add_argument('--epgd-map', type=Path)
        maps.add_argument('--extepg-map', type=Path,
                          help='Current channelmap export from the ExtEPG web interface')
        parser.add_argument('--port', type=int, default=8080, help='ExtEPG loopback port')
        parser.add_argument('--database', type=Path, help='Existing Suite guide checkpoint owner')
        if publish:
            parser.add_argument('--approval', required=True, metavar='PREVIEW_SHA256')
    args = parser.parse_args(argv)
    if publish and not (args.extepg_map and args.database):
        parser.error('--extepg-map and --database are required for coordinated ExtEPG import')
    inventory = owned_or_public_read(args.inventory, 64 << 20)
    data = decode_guide(owned_or_public_read(args.xmltv, LIMIT))
    if export:
        def pairs(values):
            return unique_dvb_object([value.split('=', 1) for value in values])
        mapping = pairs(args.map)
        priorities = {native: int(value) for native, value in pairs(args.priority).items()}
        manifest = dvb_manifest(args.backend, args.source, args.target, mapping, args.minutes, priorities)
        dvb_owner_proposal(manifest, inventory, data)
        result = manifest
    else:
        manifest = json.loads(owned_or_public_read(args.mapping_file, 1 << 20), object_pairs_hook=unique_dvb_object)
        if web:
            web.validate(manifest)
        owner = owned_or_public_read(args.epgd_map, 16 << 20) if args.epgd_map else None
        result = dvb_owner_proposal(manifest, inventory, data, owner)
        if args.extepg_map:
            export_bytes = owned_or_public_read(args.extepg_map, 16 << 20)
            handoff = dvb_extepg_handoff(result, inventory, export_bytes, args.port)
            result['extepgHandoff'] = handoff
            if args.database:
                root = dvb_guide_root(args.database)
                target = '127.0.0.1:' + str(args.port)
                path, state = dvb_publication_state(root, manifest, target)
                if publish:
                    with dvb_guide_lock(root, manifest):
                        path, state = dvb_publication_state(root, manifest, target)
                        digest = dvb_extepg_approval(handoff, root, manifest, state)
                        check(args.approval == (web.bind(digest) if web else digest))
                        check(handoff['publicationDigest'] is not None)
                        # Recheck source inputs before the first mutating request.
                        check(inventory == owned_or_public_read(args.inventory, 64 << 20)
                              and data == decode_guide(owned_or_public_read(args.xmltv, LIMIT))
                              and manifest == json.loads(owned_or_public_read(args.mapping_file, 1 << 20),
                                                        object_pairs_hook=unique_dvb_object)
                              and export_bytes == owned_or_public_read(args.extepg_map, 16 << 20))
                        if web:
                            web.validate(manifest)
                        marker = dvb_checkpoint(manifest, target, state)
                        save_state(path, marker)
                        # Source-level HTTP acceptance may be uncertain if the
                        # connection fails. Keep the pending owner in that case.
                        send(args.port, result['source'], result['xmltv'].encode('utf-8'))
                        save_state(path, dict(marker, pending=False))
                    result = dict(backend=result['backend'], target='extepg', source=result['source'],
                                  publication='accepted', mapping=handoff['mapping'],
                                  nativeImport='not_verified')
                else:
                    digest = dvb_extepg_approval(handoff, root, manifest, state)
                    handoff['publicationDigest'] = web.bind(digest) if web else digest
            else:
                handoff['publicationDigest'] = None
                handoff['coordination'] = 'database_required'
    if web:
        return result
    print(json.dumps(result, ensure_ascii=True, separators=(',', ':')))
    return 0


def dvb_epgd_main(argv, action, *, web=None):
    parser = argparse.ArgumentParser(description='Explicit local DVB publication through the existing epgd owner')
    parser.add_argument('--database', type=Path, required=True,
                        help='Existing Suite database; reuse its private guide directory')
    parser.add_argument('--mapping-file', type=Path, required=True)
    parser.add_argument('--epgd-xml', type=Path, required=True)
    parser.add_argument('--epgd-fragment', type=Path, required=True)
    parser.add_argument('--epgd-map', type=Path, required=True)
    parser.add_argument('--epgd-foreign', type=Path)
    if action != 'remove':
        parser.add_argument('--inventory', type=Path, required=True)
        parser.add_argument('--xmltv', type=Path, required=True)
    if action == 'publish':
        parser.add_argument('--approval', required=True, metavar='PREVIEW_SHA256')
    args = parser.parse_args(argv)
    paths = (args.epgd_xml, args.epgd_map, args.epgd_fragment, args.epgd_foreign)
    check(all(path.is_absolute() for path in paths[:3]))
    root = dvb_guide_root(args.database)
    inputs = [(args.mapping_file, 1 << 20)]
    if action != 'remove':
        inputs.extend([(args.inventory, 64 << 20), (args.xmltv, LIMIT)])
    check(not {os.path.realpath(path) for path, _ in inputs}.intersection(
        os.path.realpath(path) for path in (args.epgd_xml, args.epgd_fragment)))
    snapshots = [owned_or_public_read(path, limit) for path, limit in inputs]
    cfg = validated_dvb_manifest(json.loads(snapshots[0], object_pairs_hook=unique_dvb_object))
    check(cfg['target'] == 'epgd')
    if web:
        web.validate(cfg)
    backend, source = cfg['backend'], cfg['source']
    mapping, body = (dvb_validated_plan(cfg, snapshots[1], decode_guide(snapshots[2]))
                     if action != 'remove' else ({}, b''))
    publication = EpgdPublication(paths, root, backend, source, mapping, body,
                                  dvb_priorities=cfg['priorities'])
    def status():
        return dvb_publication_state(root, cfg, publication.set_id, registry=publication.registry)

    def marker_for(state, registry):
        # All published and pending external IDs remain recorded until owner
        # withdrawal, including IDs replaced by later mapping revisions.
        observed = dict(state.get('coverage', {}))
        entry = registry['sources'].get(publication.key, {})
        for stored in (entry.get('wanted'), entry.get('applied')):
            if stored:
                observed.update(coverage(unpack(stored)[0]))
        if publication.projection:
            observed.update(coverage(publication.projection[0]))
        return dict(dvb_checkpoint(cfg, publication.set_id, state), coverage=observed)

    def preview():
        _, state = status()
        target = epgd_registry(publication.registry)
        fragment, _, _, _ = publication.read_outputs()
        proposed = publication.plan(target, publication.with_source(target['sources']),
                                    fragment, advance=True)
        plan_digest = epgd_plan_digest(proposed)
        digest = hashlib.sha256(json.dumps([
            'dvb-epgd-v2', publication.target, plan_digest, state,
            *[hashlib.sha256(value).hexdigest() for value in snapshots]
        ], sort_keys=True, separators=(',', ':')).encode()).hexdigest()
        return dict(backend=backend, source=source, target='epgd', publication='proposal_only',
                    mapping='present_in_owner_file' if proposed['ready'] else 'owner_pending',
                    nativeImport='not_verified', fragment=publication.fragment,
                    publicationDigest=web.bind(digest) if web else digest), plan_digest

    if action == 'preview':
        result, _ = preview()  # No lock, output, checkpoint or owner mutation.
    else:
        with dvb_guide_lock(root, cfg):
            path, state = status()
            if action == 'remove':
                registry = epgd_registry(publication.registry)
                # Record the IDs before the existing owner removes registry
                # membership. This also covers a failed first publication.
                marker = marker_for(state, registry)
                had_member = publication.key in registry['sources']
                if had_member or any(state.get('coverage', {}).values()):
                    save_state(path, marker)
                    publication.remove(allow_unrecorded=bool(state))
                    # An interrupted output write is recoverable from the
                    # recorded projection coverage. A legacy map-only claim
                    # has no projection and must never mutate the XML.
                    save_state(path, dict(marker, pending=False))
                # Legacy untracked sources can be checked against their
                # supplied manifest even when membership was already removed.
                ids = set(marker['coverage']) | {
                    epgd_external_id(backend, 'dvb:' + source, key)
                    for key in cfg['mapping'].values()}
                remaining = False
                for line in map_lines(owned_or_public_read(publication.map_path, 4 << 20)):
                    row = epgd_map_row(line)
                    if row and row[0].casefold() == 'xmltv' and row[1].casefold() in ids:
                        remaining = True
                if remaining:
                    # Keep the existing backend owner until the map owner
                    # has actually adopted the withdrawn fragment.
                    # An unrecorded legacy owner row is still a blocker.
                    # Empty coverage for manifest-only IDs never authorizes
                    # rewriting an unrecorded projection.
                    marker['coverage'].update({key: [] for key in ids if key not in marker['coverage']})
                    save_state(path, dict(marker, pending=False))
                else:
                    path.unlink(missing_ok=True)
                result = dict(backend=backend, source=source, target='epgd',
                              publication='owner_pending' if remaining else 'withdrawn',
                              nativeImport='not_verified')
            else:
                result, expected = preview()
                check(args.approval == result['publicationDigest'])
                def validate():
                    status()
                    check(snapshots == [owned_or_public_read(path, limit) for path, limit in inputs])
                    if web:
                        web.validate(cfg)
                def before_write(registry):
                    save_state(path, marker_for(state, registry))
                publication.publish(validate, expected_plan_digest=expected, before_write=before_write)
                _, checkpoint = dvb_guide_state(root, cfg)
                save_state(path, dict(checkpoint, pending=publication.status!='sent'))
                result = dict(backend=backend, source=source, target='epgd',
                              publication='published' if publication.status=='sent' else 'owner_pending',
                              nativeImport='not_verified')
    if web:
        return result
    print(json.dumps(result, ensure_ascii=True, separators=(',', ':')))
    return 0


def dvb_extepg_remove_main(argv):
    parser = argparse.ArgumentParser(description='Confirm ExtEPG owner withdrawal from its mapping export')
    parser.add_argument('--database', required=True, type=Path)
    parser.add_argument('--mapping-file', required=True, type=Path)
    parser.add_argument('--extepg-map', required=True, type=Path)
    parser.add_argument('--port', type=int, default=8080)
    args = parser.parse_args(argv)
    check(1 <= args.port <= 65535)
    root = dvb_guide_root(args.database)
    cfg = validated_dvb_manifest(json.loads(owned_or_public_read(args.mapping_file, 1 << 20),
                                           object_pairs_hook=unique_dvb_object))
    check(cfg['target'] == 'extepg')
    with dvb_guide_lock(root, cfg):
        path, state = dvb_publication_state(root, cfg, '127.0.0.1:' + str(args.port))
        remaining = dvb_extepg_rows(owned_or_public_read(args.extepg_map, 16 << 20),
                                    'dvb-' + cfg['source'])
        if not remaining:
            path.unlink(missing_ok=True)
        elif not state:
            # Previously untracked native mapping, explicitly observed by
            # this operator: keep the old owner until it is withdrawn.
            save_state(path, dvb_checkpoint(cfg, '127.0.0.1:' + str(args.port), {}, pending=False))
        result = dict(backend=cfg['backend'], source=cfg['source'], target='extepg',
                      publication='owner_pending' if remaining else 'withdrawn_in_export',
                      nativeImport='not_verified')
    print(json.dumps(result, ensure_ascii=True, separators=(',', ':')))
    return 0



def epgd_owned_rows(fragment):
    """Only exact generated Suite rows may be claimed by the map owner."""
    rows = fragment.encode('ascii').splitlines()
    check(len(rows) == len(set(rows)))
    native = rb'(?:I-1-[0-9]+-1|' + DVB_NATIVE_ID.encode('ascii') + rb')'
    for row in rows:
        check(re.fullmatch(rb'xmltv:s[a-z2-7]{9}:[0-3] = ' + native + rb'(?:,' + native + rb')*', row))
    return set(rows)


def epgd_update_fingerprint(target, old_hashes, new_hashes):
    return hashlib.sha256(json.dumps([target, old_hashes, new_hashes],
                                    separators=(',', ':')).encode()).hexdigest()


def prepare_epgd_update(target, current_map, current_xml, foreign_xml, projections,
                        previous_fragment=''):
    """Build a conditional update for the existing, authoritative epgd owner.

    previous_fragment is the owner's exact last committed Suite fragment,
    not a heuristic ID-prefix lookup. current_xml is the decompressed input
    snapshot; foreign_xml is the separately maintained foreign feed.
    No files, hashes, signal handlers, scheduler or privileges are changed.
    """
    check(isinstance(target, str) and target)
    check(len(current_map) <= 4 << 20 and b'\0' not in current_map)
    check(len(current_xml) <= LIMIT)
    previous = epgd_owned_rows(previous_fragment)
    # epgd uses getline with LF (not Python's broader splitlines).
    pieces = current_map.split(b'\n')
    lines = [piece + b'\n' for piece in pieces[:-1]]
    if pieces[-1]:
        lines.append(pieces[-1])
    names = [line.removesuffix(b'\n').removesuffix(b'\r') for line in lines]
    counts = Counter(names)
    check(all(counts[row] == 1 for row in previous))
    reserved, foreign_targets = set(), set()
    for line, name in zip(lines, names):
        row = epgd_map_row(line)
        if row is None or name in previous:
            continue
        source, external, natives = row
        if source.casefold() == 'xmltv':
            reserved.add(external)
        # Native vdr/EIT entries are deliberately allowed to coexist.
        # Other external assignments require an explicit owner merge policy.
        if source.casefold() != 'vdr':
            foreign_targets.update(natives)
    body, fragment = combine_epgd(projections, foreign_xml, reserved)
    desired = epgd_owned_rows(fragment)
    for row in desired:
        check(not foreign_targets.intersection(epgd_map_row(row)[2]))
    # Preserve every unowned byte and unchanged owned rows in their original
    # position. Remove only explicitly owned, obsolete rows.
    updated = b''.join(line for line, name in zip(lines, names)
                       if name not in previous or name in desired)
    added = [row for row in fragment.encode('ascii').splitlines() if row not in previous]
    if added:
        if updated and not updated.endswith(b'\n'):
            updated += b'\n'
        updated += b'\n'.join(added) + b'\n'
    check(len(updated) <= 4 << 20)
    old_hashes = tuple(hashlib.sha256(value).hexdigest() for value in (current_map, current_xml))
    new_hashes = tuple(hashlib.sha256(value).hexdigest() for value in (updated, body))
    fingerprint = epgd_update_fingerprint(target, old_hashes, new_hashes)
    map_changed, xml_changed = (old != new for old, new in zip(old_hashes, new_hashes))
    return dict(target=target, map=updated, xml=body, fragment=fragment,
                expected_map_sha256=old_hashes[0], expected_xml_sha256=old_hashes[1],
                fingerprint=fingerprint, map_changed=map_changed, xml_changed=xml_changed,
                hash_reimport_required=map_changed and not xml_changed)


def reconcile_epgd_update(plan, target, fingerprint, actual_map, actual_xml):
    """Classify owner-provided readback against one exact prepared update.

    The caller must independently retain the reviewed target and fingerprint.
    Inputs are coherent snapshots of the authoritative map and decompressed
    XML, or None when a snapshot could not be obtained. No path, journal,
    importer hash or service is accessed. Matching bytes prove neither an
    epgd import nor ownership, authorization or safe replay.
    """
    check(isinstance(target, str) and target and plan['target'] == target)
    old = (plan['expected_map_sha256'], plan['expected_xml_sha256'])
    check(all(isinstance(value, str) and re.fullmatch('[a-f0-9]{64}', value)
              for value in old))
    desired = (plan['map'], plan['xml'])
    limits = (4 << 20, LIMIT)
    check(all(isinstance(value, bytes) and len(value) <= limit
              for value, limit in zip(desired, limits)))
    new = tuple(hashlib.sha256(value).hexdigest() for value in desired)
    check(fingerprint == plan['fingerprint'] == epgd_update_fingerprint(target, old, new))
    states = []
    for before, after, actual, limit in zip(old, new, (actual_map, actual_xml), limits):
        if actual is None or not isinstance(actual, bytes) or len(actual) > limit:
            states.append('not_verified')
            continue
        digest = hashlib.sha256(actual).hexdigest()
        if digest == before == after:
            states.append('unchanged')
        elif digest == before:
            states.append('before')
        elif digest == after:
            states.append('after')
        else:
            states.append('conflict')
    map_state, xml_state = states
    if 'conflict' in states:
        result = 'conflict'
    elif 'not_verified' in states:
        result = 'not_verified'
    elif states == ['unchanged', 'unchanged']:
        result = 'unchanged'
    elif 'after' not in states:
        result = 'not_applied'
    elif 'before' not in states:
        result = 'applied'
    else:
        result = 'map_only' if map_state == 'after' else 'xml_only'
    return dict(target=target, fingerprint=fingerprint, state=result,
                map_state=map_state, xml_state=xml_state,
                import_verified=False)


def settings(db, args, rev):
    if not db.execute("SELECT 1 FROM sqlite_master WHERE type='table' AND name='iptv_guide'").fetchone():
        check(not args.scheduled)
        return '0|0|', 0
    row = db.execute("""SELECT settings, version FROM iptv_guide WHERE backend_id=?
        AND source_id=? AND revision=?""", (args.backend, args.source, rev)).fetchone()
    return tuple(row or ('0|0|', 0))


def snapshot(dbpath, root, args, catalog=None):
    db = sqlite3.connect(dbpath.as_uri() + '?mode=ro', uri=True)
    try:
        db.execute('BEGIN')
        channels, gen, rev = bindings(db, root, args.backend, args.source, catalog)
        config, version = settings(db, args, rev)
        activation = None
        if args.scheduled or args.web or not config.startswith('0|'):
            row = db.execute("""SELECT revision FROM addon_activation_intents
                WHERE module_id='iptv' AND backend_id=? AND desired_enabled=1""",
                             (args.backend,)).fetchone()
            check(row)
            activation = row[0]
        if args.web:
            check(activation == args.web_activation)
            web_authority(db, args)
        return channels, gen, rev, config, version, activation
    finally:
        db.close()


def coverage(body):
    # Store only merged intervals, never programme text or stream URLs.
    ranges = {}
    for event in ET.fromstring(body).findall('programme'):
        span = [int(stamp(event.get(k)).timestamp()) for k in ('start', 'stop')]
        ranges.setdefault(event.get('channel'), []).append(span)
    for key, spans in ranges.items():
        merged = []
        for start, end in sorted(spans):
            if merged and start <= merged[-1][1]:
                merged[-1][1] = max(end, merged[-1][1])
            else:
                merged.append([start, end])
        ranges[key] = merged
    return ranges


def preserves(previous, current, now):
    if not current or previous.keys() != current.keys():
        return False
    for key, spans in current.items():
        if not spans or spans[-1][1] <= now:
            return False
        i = 0
        for start, end in previous[key]:
            if end <= now:
                continue
            while i < len(spans) and spans[i][1] <= max(now, start):
                i += 1
            if i == len(spans) or spans[i][0] > max(now, start) or spans[i][1] < end:
                return False
    return True


def save_state(path, state):
    with tempfile.NamedTemporaryFile('w', dir=path.parent, delete=False) as out:
        try:
            json.dump(state, out, separators=(',', ':'))
            out.flush()
            check(out.tell() <= 16 << 20)
            os.fsync(out.fileno())
            os.replace(out.name, path)
        finally:
            Path(out.name).unlink(missing_ok=True)
    directory = os.open(path.parent, os.O_DIRECTORY)
    try:
        os.fsync(directory)
    finally:
        os.close(directory)


def web_target(args):
    """Reuse the existing private timer environment, never execute its contents."""
    path = Path.home() / '.config/vdr-suite' / f'iptv-guide-{args.source}.env'
    values = {}
    args.web_config_path = path
    args.web_config = private(path, 16384)
    for line in args.web_config.decode('utf-8').splitlines():
        if not line.strip() or line.lstrip().startswith('#'):
            continue
        key, sep, value = line.partition('=')
        check(sep and key in ('GUIDE_SCRIPT', 'SUITE_DB', 'BACKEND_ID',
                              'EXTEPG_PORT', 'GUIDE_EXTRA_ARGS') and key not in values)
        # Existing documented literal assignments; no shell expansion.
        tokens = shlex.split(value)
        if key == 'GUIDE_EXTRA_ARGS':
            values[key] = shlex.split(tokens[0]) if len(tokens) == 1 else tokens
        else:
            check(len(tokens) == 1)
            values[key] = tokens[0]
    check(values.get('BACKEND_ID') == args.backend
          and Path(values['SUITE_DB']).resolve(strict=True) == args.database.resolve(strict=True))
    args.port = int(values['EXTEPG_PORT'])
    options = values.get('GUIDE_EXTRA_ARGS', [])
    check(len(options) % 2 == 0)
    for name, value in zip(options[::2], options[1::2]):
        check(name in ('--epgd-xml', '--epgd-map', '--epgd-fragment', '--epgd-foreign'))
        key = name[2:].replace('-', '_')
        check(getattr(args, key) is None and Path(value).is_absolute())
        setattr(args, key, Path(value))
    return values


def web_digest(args, digest):
    return hashlib.sha256(json.dumps([digest, args.expected_provider_version, args.backend,
        args.web_actor, args.web_generation, args.web_activation,
        hashlib.sha256(args.web_config).hexdigest()], separators=(',', ':')).encode()).hexdigest()


def web_provider_version(root, source, rev):
    st = (root / f'{source}.{rev}.guide-url').lstat()
    check(stat.S_ISREG(st.st_mode) and st.st_uid == os.geteuid()
          and stat.S_IMODE(st.st_mode) == 0o600)
    return 'configured:' + ':'.join(str(x) for x in
        (st.st_dev, st.st_ino, *divmod(st.st_mtime_ns, 10**9), *divmod(st.st_ctime_ns, 10**9)))


def web_authority(db, args):
    # Recheck the same durable admin identity/grant and generation used by
    # Core at dispatch; this is not an independent authorization entry point.
    check(db.execute("""SELECT 1 FROM security_actors a
        JOIN security_actor_permission_grants g ON g.actor_id=a.actor_id
        WHERE a.actor_id=? AND a.actor_type='user' AND a.active=1 AND a.revoked_at=''
        AND g.permission='role.admin' AND g.backend_id='*' AND g.active=1 AND g.revoked_at=''""",
        (args.web_actor,)).fetchone())
    generation = db.execute("""SELECT MAX(value) FROM (
        SELECT generation AS value FROM backend_runtime_generations WHERE backend_id=?
        UNION ALL SELECT backend_generation FROM backend_agents WHERE backend_id=?)""",
        (args.backend, args.backend)).fetchone()[0]
    check(generation == args.web_generation)



class DvbWebScope:
    """Trusted Core worker context; no browser filesystem or target authority."""
    def __init__(self, args, manifest):
        self.args = args
        self.manifest = manifest
        # A reusable existing owner profile, not an IPTV playlist identity.
        # web_target resolves only the known private env filename and data.
        args.source = args.profile or manifest['source']
        check(re.fullmatch('[a-f0-9]{32}', args.source))
        args.epgd_xml = args.epgd_map = args.epgd_fragment = args.epgd_foreign = None
        web_target(args)
        check(1 <= args.port <= 65535)
        self.validate(manifest)

    def validate(self, manifest):
        args = self.args
        check(manifest == self.manifest and manifest['backend'] == args.backend
              and private(args.web_config_path, 16384) == args.web_config)
        db = sqlite3.connect(args.database.as_uri() + '?mode=ro', uri=True)
        try:
            # A common DVB guide must not require IPTV activation or a
            # synthetic IPTV source. Same durable admin and generation.
            web_authority(db, args)
        finally:
            db.close()

    def bind(self, digest):
        if digest is None:
            return None
        args = self.args
        return hashlib.sha256(json.dumps([
            'dvb-web-v1', digest, args.backend, self.manifest['source'],
            args.web_actor, args.web_generation, args.source,
            hashlib.sha256(args.web_config).hexdigest()
        ], separators=(',', ':')).encode()).hexdigest()


def dvb_web_main(argv, publish=False):
    """Bounded private inputs staged by Core; separate from browser API parsing."""
    parser = argparse.ArgumentParser(description='DVB guide worker handoff')
    parser.add_argument('--database', type=Path, required=True)
    parser.add_argument('--backend', required=True)
    parser.add_argument('--web-actor', required=True)
    parser.add_argument('--web-generation', type=int, required=True)
    parser.add_argument('--profile', help='Existing private guide owner profile ID')
    parser.add_argument('--expected-source', help='DVB source reserved by Core')
    parser.add_argument('--expected-target', choices=('epgd', 'extepg'))

    parser.add_argument('--mapping-file', type=Path, required=True)
    parser.add_argument('--inventory', type=Path, required=True,
                        help='Fresh server-owned complete channel catalog, never browser supplied')
    parser.add_argument('--xmltv', type=Path, required=True)
    parser.add_argument('--extepg-map', type=Path)
    if publish:
        parser.add_argument('--approval', required=True)
    args = parser.parse_args(argv)
    args.database = args.database.resolve(strict=True)
    check(args.web_generation > 0 and 0 < len(args.web_actor) <= 160)
    if publish:
        check(re.fullmatch('[a-f0-9]{64}', args.approval))
    # Core creates private temporary inputs. Their paths never originate in
    # a request. The catalog is generated by the existing snapshot owner.
    # Check metadata here without rereading large uploaded files; the
    # underlying publisher validates their bounded contents and snapshots.
    for path, limit in ((args.inventory, 64 << 20), (args.xmltv, LIMIT),
                        (args.extepg_map, 16 << 20)):
        if path is not None:
            info = path.lstat()
            check(stat.S_ISREG(info.st_mode) and info.st_uid == os.geteuid()
                  and stat.S_IMODE(info.st_mode) == 0o600 and info.st_size <= limit)
    manifest = validated_dvb_manifest(json.loads(private(args.mapping_file, 1 << 20),
                                                  object_pairs_hook=unique_dvb_object))
    # A worker reservation must not name a different source or owner from
    # the actual uploaded manifest. Old local fixture callers are unchanged.
    check(args.expected_source is None or manifest['source'] == args.expected_source)
    check(args.expected_target is None or manifest['target'] == args.expected_target)
    scope = DvbWebScope(args, manifest)
    common = ['--database', str(args.database), '--mapping-file', str(args.mapping_file),
              '--inventory', str(args.inventory), '--xmltv', str(args.xmltv)]
    approval = ['--approval', args.approval] if publish else []
    if manifest['target'] == 'extepg':
        check(args.extepg_map is not None)
        result = dvb_manifest_main(common + ['--extepg-map', str(args.extepg_map),
            '--port', str(args.port)] + approval, False, publish=publish, web=scope)
        evidence = result if publish else result['extepgHandoff']
    else:
        check(args.extepg_map is None)
        check(all((args.epgd_xml, args.epgd_map, args.epgd_fragment)))
        options = ['--epgd-xml', str(args.epgd_xml), '--epgd-map', str(args.epgd_map),
                   '--epgd-fragment', str(args.epgd_fragment)]
        if args.epgd_foreign:
            options.extend(['--epgd-foreign', str(args.epgd_foreign)])
        result = dvb_epgd_main(common + options + approval,
                               'publish' if publish else 'preview', web=scope)
        evidence = result
    if publish:
        # Only a confirmed owner handoff, never confirmed native EPG import.
        response = dict(status='pending' if result['publication'] == 'owner_pending' else 'sent')
    else:
        scope.validate(manifest)
        response = dict(backend=manifest['backend'], source=manifest['source'],
                        target=manifest['target'], mapped=len(manifest['mapping']),
                        mapping=evidence['mapping'], digest=evidence['publicationDigest'],
                        nativeImport='not_verified')
    print(json.dumps(response, separators=(',', ':')))
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('database', type=Path)
    parser.add_argument('backend')
    parser.add_argument('source')
    parser.add_argument('xmltv', type=Path, nargs='?')
    parser.add_argument('--provider', action='store_true', help='Read private per-source HTTPS guide URL')
    parser.add_argument('--playlist', type=Path)
    parser.add_argument('--map', action='append', default=[], metavar='VDR-ID=XMLTV-ID')
    parser.add_argument('--minutes', type=int)
    parser.add_argument('--port', type=int, default=8080)
    action = parser.add_mutually_exclusive_group()
    action.add_argument('--publish', metavar='PREVIEW_SHA256')
    action.add_argument('--publication-preview', action='store_true')
    parser.add_argument('--web', action='store_true')
    parser.add_argument('--web-actor')
    parser.add_argument('--web-generation', type=int)
    parser.add_argument('--web-activation', type=int)
    parser.add_argument('--expected-provider-version')
    action.add_argument('--mapping-preview', action='store_true',
                        help='Read-only JSON mapping preview including saved catalog corrections')
    action.add_argument('--epgd-preview', action='store_true',
                        help='Read-only epgd proposal; never publishes or changes backend')
    action.add_argument('--scheduled', action='store_true',
                        help='Run one due update after an approved initial publish')
    parser.add_argument('--expected-revision', type=int)
    parser.add_argument('--expected-generation')
    parser.add_argument('--expected-guide-version', type=int)
    parser.add_argument('--preview-native-id', action='append', default=[],
                        help='Limit mapping preview to requested current native IDs (max 100)')
    action.add_argument('--epgd-remove', action='store_true',
                        help='Withdraw this source from its epgd files')
    parser.add_argument('--epgd-xml', type=Path, help='XMLTV input of epgd, created by you')
    parser.add_argument('--epgd-fragment', type=Path, help='Wanted map rows, created by you')
    parser.add_argument('--epgd-map', type=Path, help='Effective channelmap, only read')
    parser.add_argument('--epgd-foreign', type=Path, help='Other XMLTV feed to keep')
    parser.add_argument('--switch-backend', action='store_true',
                        help='Accept that events of the previous backend remain until they expire')
    args = parser.parse_args()
    expected = (args.expected_revision, args.expected_generation, args.expected_guide_version)
    if any(v is not None for v in expected) or args.preview_native_id:
        check((args.mapping_preview or args.web) and all(v is not None for v in expected)
              and args.expected_revision > 0 and args.expected_guide_version >= 0
              and re.fullmatch('[a-f0-9]{32}', args.expected_generation)
              and len(args.preview_native_id) <= 100
              and len(set(args.preview_native_id)) == len(args.preview_native_id)
              and all(re.fullmatch('I-1-[0-9]{5}-1', native) for native in args.preview_native_id))
    check(not args.publication_preview or args.web)
    if args.web:
        check(args.provider and (args.publication_preview or args.publish) and all(v is not None for v in expected)
              and args.web_actor and args.web_generation and args.web_activation
              and args.expected_provider_version and not args.preview_native_id and not args.map
              and args.minutes is None and not args.playlist
              and all(getattr(args, k) is None for k in ('epgd_xml','epgd_map','epgd_fragment','epgd_foreign'))
              and re.fullmatch('[a-f0-9]{32}', args.source))
        web_target(args)
    check(1 <= args.port <= 65535 and (args.epgd_remove or args.provider == (args.xmltv is None)))
    paths = (args.epgd_xml, args.epgd_map, args.epgd_fragment, args.epgd_foreign)
    epgd = any(value is not None for value in paths)
    if epgd:
        check(all(value is not None and value.is_absolute() for value in paths[:3]))
        check(not args.epgd_preview and not args.mapping_preview)
    else:
        check(not args.epgd_remove)
    dbpath = args.database.resolve(strict=True)
    root = dbpath.parent / 'secrets' / 'iptv'
    publication_factory = (partial(EpgdPublication, paths, root, args.backend) if epgd
                           else partial(ExtEpgPublication, args.port))
    check(re.fullmatch('[a-f0-9]{32}', args.source))
    if args.scheduled:
        # Avoid opening large locator files when the source has no due work.
        db = sqlite3.connect(dbpath.as_uri() + '?mode=ro', uri=True)
        try:
            row = db.execute('''SELECT g.settings FROM iptv_guide g JOIN iptv_sources s
                ON s.backend_id=g.backend_id AND s.source_id=g.source_id AND s.revision=g.revision
                WHERE s.backend_id=? AND s.source_id=?''', (args.backend, args.source)).fetchone()
        finally:
            db.close()
        if not row or row[0].startswith('0|'):
            return 0
    info = root.lstat()
    check(stat.S_ISDIR(info.st_mode) and info.st_uid == os.geteuid()
          and stat.S_IMODE(info.st_mode) == 0o700)
    state_path = root / (args.source + '.guide-state')
    now = int(time.time())
    if args.scheduled or args.publish or args.epgd_remove:
        lock = os.open(root / (args.source + '.guide-lock'),
                       os.O_RDWR | os.O_CREAT | os.O_NOFOLLOW, 0o600)
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            if args.epgd_remove:
                publication = EpgdPublication(paths, root, args.backend, args.source, {}, b'')
                members = epgd_memberships(root, publication.key)
                recorded = json.loads(private(state_path, 16 << 20)) if state_path.exists() else {}
                # Removing the wrong target must not erase the active checkpoint.
                check(members <= {publication.registry})
                active = recorded.get('backend') == 'epgd'
                if active:
                    check(recorded.get('target') == publication.set_id)
                if members or active:
                    publication.remove(allow_unrecorded=active)
                    if active:
                        state_path.unlink(missing_ok=True)
                print('Quelle aus den epgd-Dateien entfernt. Importierte Ereignisse bleiben.',
                      file=sys.stderr)
                return 0
            interval = int(row[0].split('|')[0]) if args.scheduled else 0
            args.status = 'failed'
            try:
                return process(args, root, dbpath, state_path, now, interval,
                               publication_factory=publication_factory)
            finally:
                if args.status and hasattr(args, 'revision'):
                    save_state(root / (args.source + '.guide-status'),
                               f'{args.revision}|{args.status}|{int(time.time())}')
        finally:
            os.close(lock)
    return process(args, root, dbpath, state_path, now, publication_factory=publication_factory)


def guide_configuration(config):
    parts = config.split('|')
    check(len(parts) in (3, 4))
    hours, minutes, pairs = parts[:3]
    preferred = parts[3] if len(parts) == 4 else 'server'
    check(hours in ('0', '6', '12', '24') and preferred in ('server', 'extepg', 'epgd'))
    return hours, minutes, pairs, preferred


def guide_publication_factory(args, root, preferred, previous, server_factory):
    # The stored choice selects the next explicit preview/publication, not an
    # implicit migration of an already approved scheduled publication.
    if preferred == 'server' or args.mapping_preview or args.epgd_preview:
        return server_factory
    target = previous.get('backend', 'extepg') if args.scheduled else preferred
    check(target in ('extepg', 'epgd'))
    if target == 'extepg':
        return partial(ExtEpgPublication, args.port)
    paths = (args.epgd_xml, args.epgd_map, args.epgd_fragment, args.epgd_foreign)
    if not all(paths[:3]):
        print('epgd gewählt: Bitte XMLTV-Ziel, Fragment und Channelmap durch den Server-Administrator einrichten.', file=sys.stderr)
        raise ValueError('epgd target not configured')
    return partial(EpgdPublication, paths, root, args.backend)


def process(args, root, dbpath, state_path, now, interval=0, *, publication_factory):
    if args.scheduled:
        check(not args.map and args.minutes is None and not args.playlist)
        previous = json.loads(private(state_path, 16 << 20))
        check(isinstance(previous, dict) and not previous.get('pending'))
        check(interval in (6, 12, 24))
        if now < previous['checked'] + interval * 3600:
            return 0
    catalog = {} if args.mapping_preview else None
    initial = snapshot(dbpath, root, args, catalog)
    channels, gen, rev, config, version, activation = initial
    args.revision = rev
    if args.expected_revision is not None:
        check((rev, gen, version) == (args.expected_revision, args.expected_generation,
                                     args.expected_guide_version)
              and set(args.preview_native_id) <= channels.keys())
    hours, minutes, pairs, preferred = guide_configuration(config)
    if args.scheduled and (hours == '0' or now < previous['checked'] + int(hours) * 3600):
        return 0
    publication_factory = guide_publication_factory(args, root, preferred, previous if args.scheduled else {}, publication_factory)
    if not args.scheduled and not args.playlist and (root / f'{args.source}.{rev}.source').is_file():
        if guide_hint(private(root / f'{args.source}.{rev}.source', 64 << 20)[:65536]):
            print('XMLTV-Verweis in der Playlist erkannt.', file=sys.stderr)
    if args.playlist:
        with args.playlist.open('rb') as playlist:
            if guide_hint(playlist.read(65536)):
                print('XMLTV-Verweis in der Playlist erkannt.', file=sys.stderr)
    overrides = dict(pair.split('=', 1) for pair in args.map)
    check(len(overrides) == len(args.map))
    configured = dict(pair.split('=', 1) for pair in pairs.split(',') if pair)
    overrides = {**configured, **overrides}
    offset = int(minutes) if args.minutes is None else args.minutes
    provider = ''
    if args.provider:
        if args.web:
            check(web_provider_version(root, args.source, rev) == args.expected_provider_version)
        url = provider_url(root, args.source, rev)
        provider = hashlib.sha256(url.encode()).hexdigest()
        if args.scheduled:
            check(previous.get('provider') == provider)
        data = download(url)
    else:
        with args.xmltv.open('rb') as guide:
            data = decode_guide(guide.read(LIMIT + 1))
    def check_provider():
        # A revision-scoped provider definition may be replaced during acquisition.
        # Never label old-provider evidence as current. Keep the URL out of output.
        if args.provider:
            check(provider_url(root, args.source, rev) == url)
            if args.web:
                check(web_provider_version(root, args.source, rev) == args.expected_provider_version)
                check(private(args.web_config_path, 16384) == args.web_config)

    if args.mapping_preview:
        rows = mapping_preview(data, channels, overrides, offset, catalog)
        if args.preview_native_id:
            requested = set(args.preview_native_id)
            rows = [row for row in rows if row['nativeId'] in requested]
        latest_catalog = {}
        # Do not present a stale provider result as current after concurrent edits.
        check(snapshot(dbpath, root, args, latest_catalog) == initial and latest_catalog == catalog)
        check_provider()
        print(json.dumps(dict(source=args.source, generation=gen, revision=rev,
                              guideVersion=version, provider='https' if args.provider else 'file',
                              rows=rows), ensure_ascii=True, separators=(',', ':')))
        return 0
    mapping, body = plan(data, channels, overrides, offset)
    # Keep unresolved native IDs visible regardless of the publication backend.
    for native in channels:
        if native not in mapping:
            print(f'{native} offen, bitte --map verwenden', file=sys.stderr)
    if args.epgd_preview:
        # Reuse the validated source projection, but do not grant publication
        # approval or touch any epgd owner files. The merge value is a proposal.
        merge = dict.fromkeys(mapping, 1)
        projected, fragment = (project_epgd(args.backend, args.source, mapping, body, merge)
                               if mapping else (b'', ''))
        check(snapshot(dbpath, root, args) == initial)
        check_provider()
        print(json.dumps(dict(source=args.source, generation=gen, revision=rev,
                              guideVersion=version, backend='epgd',
                              complete=bool(mapping) and len(mapping) == len(channels),
                              proposedMerge=1, fragment=fragment,
                              projectedXmlSha256=hashlib.sha256(projected).hexdigest(),
                              publication='owner_integration_required'),
                         ensure_ascii=True, separators=(',', ':')))
        return 0 if mapping and len(mapping) == len(channels) else 2
    publication = publication_factory(args.source, mapping, body)
    # One publisher per source, judged by the existing checkpoint only.
    if (args.publish or args.scheduled) and state_path.exists():
        recorded = json.loads(private(state_path, 16 << 20))
        # ExtEPG to epgd needs the explicit switch. Leaving epgd needs
        # --epgd-remove, otherwise the source would be published twice.
        check(recorded.get('backend', 'extepg') == publication.name
              or (publication.name == 'epgd' and args.publish and args.switch_backend))
    if args.publish or args.scheduled:
        own = {publication.registry} if publication.name == 'epgd' else set()
        check(epgd_memberships(root, args.backend + '/' + args.source) <= own)
    marker = dict(backend='epgd', target=publication.set_id) if publication.name == 'epgd' else {}
    digest = publication.preview_digest(gen, rev, activation, version, provider)
    if args.web:
        # Bind the actual publication digest to the provider file revision.
        digest = web_digest(args, digest)
    if args.publication_preview:
        check(snapshot(dbpath, root, args) == initial)
        check_provider()
        recorded = json.loads(private(state_path, 16 << 20)) if state_path.exists() else {}
        previous_backend = recorded.get('backend', 'extepg') if recorded else 'none'
        check(previous_backend in ('none', 'extepg', 'epgd'))
        print(json.dumps(dict(source=args.source, generation=gen, revision=rev,
                              guideVersion=version, backend=publication.name,
                              previousBackend=previous_backend, mapped=len(mapping),
                              total=len(channels), digest=digest if mapping and len(mapping)==len(channels) else ''),
                         separators=(',', ':')))
        return 0
    if args.publish or args.scheduled:
        check(mapping and len(mapping) == len(channels))
        scope = publication.scope_digest(args.backend, rev, activation, offset)
        state = dict(provider=provider, scope=scope, checked=now, content=hashlib.sha256(body).hexdigest(),
                     coverage=coverage(body), **marker)
        if args.scheduled:
            check(previous['scope'] == scope)
            check(preserves(previous['coverage'], state['coverage'], now))
            if previous['content'] == state['content'] and publication.unchanged():
                check(snapshot(dbpath, root, args) == initial)
                check_provider()
                save_state(state_path, state)
                args.status = 'unchanged'
                return 0
        else:
            check(args.publish == digest)
        check(snapshot(dbpath, root, args) == initial)
        check_provider()
        save_state(state_path, dict(pending=True, **marker))

        args.status = 'pending'
        save_state(root / (args.source + '.guide-status'), f'{rev}|pending|{now}')
        if publication.name == 'epgd':
            def validate_epgd():
                check(snapshot(dbpath, root, args) == initial)
                check_provider()
                current_digest = publication.preview_digest(gen, rev, activation, version, provider)
                if args.web:
                    current_digest = web_digest(args, current_digest)
                check(current_digest == digest)
            accepted_message = publication.publish(validate_epgd)
        else:
            accepted_message = publication.publish()
        save_state(state_path, state)
        args.status = publication.status
        print(accepted_message, file=sys.stderr)
        if args.web:
            print(json.dumps(dict(status=publication.status), separators=(',', ':')))
    else:
        if publication.fragment:
            print(publication.fragment)
        if len(mapping) == len(channels):
            print('Vorschau geprüft. Zur Übergabe erneut mit --publish ' + digest, file=sys.stderr)
        else:
            return 2
    return 0


if __name__ == '__main__':
    try:
        if sys.argv[1:2] in (['--dvb-web-preview'], ['--dvb-web-publish']):
            sys.exit(dvb_web_main(sys.argv[2:], publish=sys.argv[1] == '--dvb-web-publish'))
        if sys.argv[1:2] == ['--native-readback']:
            sys.exit(native_readback_main(sys.argv[2:]))
        if sys.argv[1:2] == ['--discover-backends']:
            sys.exit(discovery_main(sys.argv[2:]))
        if sys.argv[1:2] == ['--dvb-mapping-preview']:
            sys.exit(dvb_preview_main(sys.argv[2:]))
        if sys.argv[1:2] in (['--dvb-mapping-export'], ['--dvb-owner-preview'], ['--dvb-extepg-publish']):
            sys.exit(dvb_manifest_main(sys.argv[2:], sys.argv[1] == '--dvb-mapping-export',
                                       publish=sys.argv[1] == '--dvb-extepg-publish'))
        if sys.argv[1:2] == ['--dvb-extepg-remove']:
            sys.exit(dvb_extepg_remove_main(sys.argv[2:]))
        if sys.argv[1:2] in (['--dvb-epgd-preview'], ['--dvb-epgd-publish'], ['--dvb-epgd-remove']):
            sys.exit(dvb_epgd_main(sys.argv[2:], sys.argv[1].removeprefix('--dvb-epgd-')))
        if sys.argv[1:2] == ['--inspect-epgd-owner']:
            sys.exit(owner_inspection_main(sys.argv[2:]))
        sys.exit(main())
    except (EOFError, zlib.error, ValueError, KeyError, TypeError, RecursionError, OSError, sqlite3.Error, ET.ParseError, struct.error,
            OverflowError, http.client.HTTPException):
        if sys.argv[1:2] in (['--dvb-web-preview'], ['--dvb-web-publish']):
            sys.exit('DVB-EPG-Übergabe nicht bestätigt. Vorgang und Owner-Konfiguration prüfen.')
        if sys.argv[1:2] == ['--native-readback']:
            sys.exit('EPG-Lesebestätigung unvollständig. XMLTV, Kanal-ID, Zeitpunkt und LSTE-Antwort prüfen.')
        if sys.argv[1:2] in (['--dvb-epgd-preview'], ['--dvb-epgd-publish'], ['--dvb-epgd-remove']):
            sys.exit('DVB-epgd-Übergabe nicht bestätigt. Zuordnung, Eigentümerdateien und Vorschau prüfen.')
        if sys.argv[1:2] in (['--dvb-extepg-publish'], ['--dvb-extepg-remove']):
            sys.exit('DVB-EPG-Übergabe nicht bestätigt. ExtEPG prüfen und erneut ausdrücklich freigeben.')
        if sys.argv[1:2] in (['--dvb-mapping-preview'], ['--dvb-mapping-export'], ['--dvb-owner-preview']):
            sys.exit('DVB-EPG-Vorschau nicht bestätigt. Backend, Senderliste, Zuordnung und XMLTV prüfen.')
        sys.exit('IPTV-EPG nicht bestätigt. Quelle, Zuordnung, XMLTV und Extepg prüfen.')
