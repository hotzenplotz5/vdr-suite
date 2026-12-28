#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
import os
from pathlib import Path
import stat
import subprocess
import tempfile
import unittest

PROPOSALS = Path(__file__).resolve().parents[1] / 'proposals'
OWNER = PROPOSALS / 'mld-channelmap-owner.py'
HEADER = b'// vdr-suite set/' + b'a' * 32 + b'\n'
ROW = b'xmltv:sabcdefghi:1 = I-1-2-3\n'
BLOCK = b'// vdr-suite begin\n' + ROW + b'// vdr-suite end\n'
MANUAL = b'// manual\ntvm:mine = C-1-2-3\n'
GENERATED = b'vdr:000:0:0 = C-1-2-3\n'


class OwnerTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.map = self.root / 'channelmap.conf'
        self.map.write_bytes(MANUAL + BLOCK)
        self.map.chmod(0o640)
        self.fragment = self.root / 'fragment'
        self.fragment.write_bytes(HEADER + ROW)
        self.script = self.root / 'update.sh'
        self.script.write_text('''#!/bin/sh
set -eu
[ "$1" = all ] && [ "$2" = --no-restart ]
[ "${EPGD_SUITE_STAGED}" = 1 ]
[ -z "${EPGD_SUITE_OWNER:-}" ] && [ -z "${EPGD_SUITE_FRAGMENT:-}" ]
# Simulate native first-N management: old Suite rows must not participate.
! grep -q 'sabcdefghi' "$CHANNELMAP_CONF" || exit 2
printf '%s\\n' 'vdr:000:0:0 = C-1-2-3' >> "$CHANNELMAP_CONF"
''')

    def run_owner(self, success=True):
        result = subprocess.run(['python3', '-I', '-B', OWNER, self.script,
                                 self.map, self.fragment, 'all'],
                                env=dict(os.environ, EPGD_SUITE_OWNER=str(OWNER),
                                         EPGD_SUITE_FRAGMENT=str(self.fragment)),
                                capture_output=True)
        self.assertEqual(result.returncode == 0, success, result.stderr)
        return result

    def test_native_first_n_and_metadata(self):
        orig = self.map.stat()
        try:
            os.setxattr(self.map, 'user.fixture', b'preserve')
        except OSError:
            xattr = False
        else:
            xattr = True
        self.run_owner()
        self.assertEqual(self.map.read_bytes(), MANUAL + GENERATED + BLOCK)
        new = self.map.stat()
        self.assertEqual((new.st_uid, new.st_gid, stat.S_IMODE(new.st_mode)),
                         (orig.st_uid, orig.st_gid, 0o640))
        if xattr:
            self.assertEqual(os.getxattr(self.map, 'user.fixture'), b'preserve')

    def test_empty_withdraws_but_missing_and_invalid_do_not(self):
        for data in (b'garbage', HEADER + ROW + b'bad\n', None):
            if data is None:
                self.fragment.unlink()
            else:
                self.fragment.write_bytes(data)
            self.run_owner(False)
            self.assertEqual(self.map.read_bytes(), MANUAL + BLOCK)
        self.fragment.write_bytes(b'')
        self.run_owner()
        self.assertEqual(self.map.read_bytes(), MANUAL + GENERATED)

    def test_native_failure_is_not_published(self):
        with self.script.open('a') as f:
            f.write('exit 42\n')
        self.run_owner(False)
        self.assertEqual(self.map.read_bytes(), MANUAL + BLOCK)

    def test_manual_conflict_wins(self):
        foreign = b'xmltv:manual:1 = I-1-2-3\n'
        self.map.write_bytes(MANUAL + foreign + BLOCK)
        self.run_owner()
        self.assertEqual(self.map.read_bytes(), MANUAL + foreign + GENERATED)

    def test_live_edit_is_not_overwritten(self):
        with self.script.open('a') as f:
            f.write('printf "%s\\n" "// concurrent" >> ' + str(self.map) + '\n')
        self.run_owner(False)
        self.assertEqual(self.map.read_bytes(), MANUAL + BLOCK + b'// concurrent\n')

    def test_linked_map_is_not_replaced(self):
        alias = self.root / 'alias'
        os.link(self.map, alias)
        self.run_owner(False)
        self.map.unlink()
        self.map.symlink_to(alias)
        self.run_owner(False)
        self.assertEqual(alias.read_bytes(), MANUAL + BLOCK)
        self.assertTrue(self.map.is_symlink())


if __name__ == '__main__':
    unittest.main()
