#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Optional MLD-owner adapter. Not installed or invoked by VDR-Suite."""
import fcntl
import os
from pathlib import Path
import re
import stat
import subprocess
import sys
import tempfile

HEADER = re.compile(rb'// vdr-suite set/[0-9a-f]{32}')
NATIVE = rb'(?:I-[0-9]+-[0-9]+-[0-9]+|[SCT][A-Za-z0-9.]*(-[0-9]+){3,4})'
ROW = re.compile(rb'xmltv:s[a-z2-7]{9}:[0-3] = ' + NATIVE + rb'(,' + NATIVE + rb')*')
FILTER = Path(__file__).with_name('mld-channelmap-fragment.sh')


def snapshot(path, single_link=False):
    with os.fdopen(os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK), 'rb') as f:
        before = os.fstat(f.fileno())
        if not stat.S_ISREG(before.st_mode) or (single_link and before.st_nlink != 1):
            raise ValueError('unsupported file identity')
        data = f.read()
        attrs = {key: os.getxattr(f.fileno(), key) for key in os.listxattr(f.fileno())}
        after = os.fstat(f.fileno())
        def identity(s):
            return (s.st_dev, s.st_ino, s.st_nlink, s.st_mode, s.st_uid, s.st_gid,
                    s.st_size, s.st_mtime_ns, s.st_ctime_ns)
        if identity(before) != identity(after):
            raise ValueError('file changed while reading')
        return data, identity(after), attrs


def validate_fragment(data):
    if not data:
        return
    lines = data.split(b'\n')
    if (lines[-1] != b'' or not HEADER.fullmatch(lines[0])
            or not all(ROW.fullmatch(row) for row in lines[1:-1])):
        raise ValueError('invalid fragment')


def filtered(data, fragment):
    return subprocess.run(['sh', str(FILTER), str(fragment)], input=data,
                          stdout=subprocess.PIPE, check=True).stdout


def adopted_rows(data):
    """Suite rows of complete managed blocks already in the map, as a fragment."""
    rows, block = [], None
    for line in data.split(b'\n'):
        line = line[:-1] if line.endswith(b'\r') else line
        if line == b'// vdr-suite begin':
            block = []
        elif block is not None and line == b'// vdr-suite end':
            rows += block
            block = None
        elif block is not None and ROW.fullmatch(line):
            block.append(line)
    return b'\n'.join([b'// vdr-suite set/' + b'0' * 32, *rows, b'']) if rows else b''


def wanted_rows(fragment, original):
    """A missing or broken Suite file must not stop the native channel
    management: the last adopted rows are kept instead."""
    # Follow the path only to detect an alias, including a symlink to the
    # live map. The actual snapshot still uses O_NOFOLLOW.
    try:
        target = os.stat(fragment)
    except OSError:
        target = None
    if target is not None and (target.st_dev, target.st_ino) == original[1][:2]:
        raise ValueError('fragment aliases map')
    try:
        data, identity, _ = snapshot(fragment)
    except (OSError, ValueError):
        data = None
    else:
        if identity[:2] == original[1][:2]:
            raise ValueError('fragment aliases map')
        try:
            validate_fragment(data)
        except ValueError:
            data = None
    if data is not None:
        return data
    print('epgd-channelmap-update: Suite fragment unusable; keeping the adopted rows',
          file=sys.stderr)
    return adopted_rows(original[0])


def publish(script, destination, fragment, source):
    if source not in ('all', 'xmltv', 'tvm', 'sngtv'):
        raise ValueError('unknown source')
    # Serialize cooperating owner calls without creating a shared lock file.
    destination = Path(destination).absolute()
    directory = os.open(destination.parent, os.O_RDONLY | os.O_DIRECTORY)
    try:
        fcntl.flock(directory, fcntl.LOCK_EX | fcntl.LOCK_NB)
        original = snapshot(destination, single_link=True)
        desired = wanted_rows(fragment, original)
        with tempfile.TemporaryDirectory(prefix='.suite-map-', dir=destination.parent) as tmp:
            tmp = Path(tmp)
            empty, rows, staged = (tmp / name for name in ('empty', 'fragment', 'map'))
            empty.write_bytes(b'')
            rows.write_bytes(desired)
            # Strip old managed rows BEFORE the native first-N rewrite.
            staged.write_bytes(filtered(original[0], empty))
            env = dict(os.environ, CHANNELMAP_CONF=str(staged), EPGD_SUITE_STAGED='1')
            env.pop('EPGD_SUITE_FRAGMENT', None)
            env.pop('EPGD_SUITE_OWNER', None)
            subprocess.run(['sh', str(Path(script).absolute()), source, '--no-restart'],
                           env=env, check=True)
            result = filtered(snapshot(staged, single_link=True)[0], rows)
            if result == original[0]:
                if snapshot(destination, single_link=True) != original:
                    raise ValueError('map changed concurrently')
                return
            # Reproduce existing metadata on the private replacement, never
            # change permissions or ownership of the live map.
            with staged.open('wb') as f:
                f.write(result)
                f.flush()
                fd = f.fileno()
                _, _, _, mode, uid, gid, *_ = original[1]
                current = os.fstat(fd)
                if (current.st_uid, current.st_gid) != (uid, gid):
                    os.fchown(fd, uid, gid)
                os.fchmod(fd, stat.S_IMODE(mode))
                for key in os.listxattr(fd):
                    if key not in original[2]:
                        os.removexattr(fd, key)
                for key, value in original[2].items():
                    if key not in os.listxattr(fd) or os.getxattr(fd, key) != value:
                        os.setxattr(fd, key, value)
                os.fsync(fd)
            replacement = snapshot(staged, single_link=True)
            if replacement[1][3:6] != original[1][3:6] or replacement[2] != original[2]:
                raise ValueError('cannot preserve metadata')
            if snapshot(destination, single_link=True) != original:
                raise ValueError('map changed concurrently')
            os.replace(staged, destination)
            os.fsync(directory)
    finally:
        os.close(directory)


if __name__ == '__main__':
    try:
        if len(sys.argv) != 5:
            raise ValueError('invalid arguments')
        publish(*sys.argv[1:])
    except (OSError, ValueError, subprocess.SubprocessError):
        print('epgd-channelmap-update: Suite owner operation failed; check configuration and map',
              file=sys.stderr)
        sys.exit(1)
