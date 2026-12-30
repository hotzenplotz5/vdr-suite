#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
import os
import runpy
from pathlib import Path
import stat
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import extepg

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

    def test_unusable_fragment_keeps_rows_and_native_management(self):
        for data in (b'garbage', HEADER + ROW + b'bad\n', None):
            self.map.write_bytes(MANUAL + BLOCK)
            if data is None:
                self.fragment.unlink()
            else:
                self.fragment.write_bytes(data)
            self.assertIn(b'keeping the adopted rows', self.run_owner().stderr)
            self.assertEqual(self.map.read_bytes(), MANUAL + GENERATED + BLOCK)
        self.fragment.write_bytes(b'')  # an empty fragment is the withdrawal
        self.map.write_bytes(MANUAL + BLOCK)
        self.run_owner()
        self.assertEqual(self.map.read_bytes(), MANUAL + GENERATED)

    def test_without_adopted_rows_only_native_management_runs(self):
        orphan = b'// vdr-suite begin\nxmltv:szzzzzzzzz:1 = I-9-9-9\n'  # unterminated
        self.map.write_bytes(MANUAL + orphan)
        self.fragment.unlink()
        self.run_owner()
        self.assertEqual(self.map.read_bytes(), MANUAL + orphan + GENERATED)

    def test_fragment_disappearing_during_identity_check(self):
        owner = runpy.run_path(str(OWNER))
        real_stat = os.stat

        def disappearing_stat(path, *args, **kwargs):
            result = real_stat(path, *args, **kwargs)
            if path == self.fragment:
                self.fragment.unlink()
            return result

        with patch('os.stat', side_effect=disappearing_stat):
            owner['publish'](self.script, self.map, self.fragment, 'all')
        self.assertEqual(self.map.read_bytes(), MANUAL + GENERATED + BLOCK)

    def test_unusable_fragment_preserves_manual_precedence(self):
        foreign = b'xmltv:manual:1 = I-1-2-3\n'
        second = b'xmltv:szzzzzzzzz:1 = I-9-9-9\n'
        mixed = (b'// vdr-suite begin\r\n' + ROW + foreign + second
                 + b'// vdr-suite end\r\n')
        self.map.write_bytes(MANUAL + mixed)
        self.fragment.unlink()
        self.run_owner()
        self.assertEqual(self.map.read_bytes(), MANUAL + foreign + GENERATED
                         + b'// vdr-suite begin\n' + second + b'// vdr-suite end\n')

    def test_fragment_aliasing_the_map_is_refused(self):
        self.fragment.unlink()
        self.fragment.symlink_to(self.map)
        self.run_owner(False)
        self.assertEqual(self.map.read_bytes(), MANUAL + BLOCK)

    def test_suite_publication_reaches_the_guide_through_the_owner(self):
        xml, private = self.root / 'suite.xml', self.root / 'private'
        xml.write_bytes(b'')
        private.mkdir(mode=0o700)
        self.map.write_bytes(MANUAL)
        self.fragment.write_bytes(b'')
        guide = (b'<tv><channel id="One.de"><display-name>One</display-name></channel>'
                 b'<programme channel="One.de" start="20990101120000 +0100" '
                 b'stop="20990101210000 +0100"><title>News</title></programme></tv>')

        def publication():
            mapping, body = extepg.plan(guide, {'I-1-10001-1': 'One.de'}, {}, 0)
            return extepg.EpgdPublication((xml, self.map, self.fragment, None), private,
                                          'local', 'a' * 32, mapping, body)

        item = publication()
        item.publish()
        self.assertEqual((item.status, xml.read_bytes()), ('pending', b''))
        self.run_owner()
        self.assertTrue(self.map.read_bytes().startswith(MANUAL + GENERATED + b'// vdr-suite begin'))
        item = publication()
        item.publish()
        self.assertEqual(item.status, 'sent')
        self.assertIn(b'News', xml.read_bytes())
        self.assertTrue(publication().unchanged())
        before = self.map.read_bytes()
        self.map.write_bytes(before.replace(GENERATED, b''))
        self.run_owner()  # repeated native runs are stable
        self.assertEqual(self.map.read_bytes(), before)
        publication().remove()
        self.run_owner()
        self.assertNotIn(b'xmltv:s', self.map.read_bytes())

    def test_dvb_rows_share_existing_owner_and_respect_native_mapping(self):
        sat, cable, terrestrial = 'S19.2E-1-2-3-4', 'C-7-8-9', 'T-1-2-3'
        dvb_row = f'xmltv:szzzzzzzzz:2 = {sat},{terrestrial}\n'.encode()
        conflict = f'xmltv:sddddddddd:3 = {cable}\n'.encode()
        manual = f'vdr:000:0:0 = {sat}\nxmltv:manual:1 = {cable}\n'.encode()
        self.map.write_bytes(MANUAL+manual+BLOCK)
        self.fragment.write_bytes(HEADER+ROW+dvb_row+conflict)
        self.run_owner()
        adopted=self.map.read_bytes()
        self.assertIn(manual,adopted)
        self.assertIn(ROW,adopted)
        self.assertIn(dvb_row,adopted)
        self.assertNotIn(conflict,adopted)
        # The same adapter handles a lost fragment, keeps adopted rows,
        # and subsequently removes only explicit managed DVB rows.
        self.fragment.unlink()
        # The synthetic native updater appends its generated line on
        # every run; simulate its regeneration without a duplicate.
        self.map.write_bytes(adopted.replace(GENERATED,b''))
        self.run_owner()
        self.assertEqual(self.map.read_bytes(),adopted)
        self.fragment.write_bytes(HEADER+ROW)
        self.map.write_bytes(adopted.replace(GENERATED,b''))
        self.run_owner()
        self.assertNotIn(dvb_row,self.map.read_bytes())
        self.assertIn(manual,self.map.read_bytes())
        self.assertIn(ROW,self.map.read_bytes())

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
