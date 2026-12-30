# SPDX-License-Identifier: GPL-3.0-or-later
"""epgd publication without a channelmap writer. Synthetic files only."""
import json
import io
import os
from pathlib import Path
import shutil
import sqlite3
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

ADDON = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ADDON))
import extepg

ONE, TWO, GEN = 'a' * 32, 'c' * 32, 'b' * 32
ID = 'I-1-10001-1'
MANUAL = b'// manual\r\nvdr:000:0:0 = I-1-10001-1\ntvm:1 = C-1-2-3\n'


def guide(title='News', key='One.de'):
    return (f'<tv><channel id="{key}"><display-name>One</display-name></channel>'
            f'<programme channel="{key}" start="20990101200000 +0100" '
            f'stop="20990101210000 +0100"><title>{title}</title></programme></tv>').encode()


def shell_filter(generated, fragment):
    return subprocess.run(['sh', ADDON / 'proposals/mld-channelmap-fragment.sh', fragment],
                          input=generated, capture_output=True, check=True, timeout=10).stdout


class Files:
    def __init__(self, base):
        self.base = base
        self.xml, self.map, self.fragment = (base / n for n in ('suite.xml', 'channelmap.conf', 'rows.conf'))
        for path, data, mode in ((self.xml, b'', 0o644), (self.map, MANUAL, 0o640),
                                 (self.fragment, b'', 0o640)):
            path.write_bytes(data)
            path.chmod(mode)
        self.root = base / 'private'
        self.root.mkdir(mode=0o700)

    def publication(self, source=ONE, title='News', native=ID, foreign=None, wait=30):
        mapping, body = extepg.plan(guide(title), {native: 'One.de'}, {}, 0)
        return extepg.EpgdPublication((self.xml, self.map, self.fragment, foreign), self.root,
                                      'local', source, mapping, body, wait)

    def apply(self):  # the map owner, here the proposed MLD filter
        self.map.write_bytes(shell_filter(self.map.read_bytes(), self.fragment))

    def state(self):
        return tuple(p.read_bytes() for p in (self.xml, self.map, self.fragment))


class PublicationTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.fx = Files(Path(tmp.name))

    def test_map_is_never_written_and_xml_waits(self):
        item = self.fx.publication()
        self.assertIn('Fragment bereitgestellt', item.publish())
        self.assertEqual(item.status, 'pending')
        self.assertEqual((self.fx.xml.read_bytes(), self.fx.map.read_bytes()), (b'', MANUAL))
        self.fx.apply()
        self.assertTrue(self.fx.map.read_bytes().startswith(MANUAL))
        before = self.fx.map.read_bytes()
        item = self.fx.publication()
        self.assertIn('nicht bestätigt', item.publish())
        self.assertEqual(self.fx.map.read_bytes(), before)
        self.assertIn(b'vdr-suite-source="' + item.set_id.encode(), self.fx.xml.read_bytes())
        self.assertTrue(item.unchanged())
        self.assertEqual(self.fx.xml.stat().st_mode & 0o777, 0o644)
        self.assertEqual(self.fx.fragment.stat().st_mode & 0o777, 0o640)

    def test_dvb_cli_shares_existing_iptv_epgd_owner(self):
        fx = self.fx
        database = fx.base / 'suite.db'
        database.touch()
        fx.root = database.parent / 'secrets' / 'iptv'
        fx.root.mkdir(parents=True, mode=0o700)
        foreign = fx.base / 'foreign.xml'
        foreign.write_bytes(guide('Foreign','Foreign.de'))
        # Same source ID and guide key deliberately used for IPTV and DVB.
        # Their namespace and registry membership must remain independent.
        iptv = fx.publication(ONE, title='IPTV News', foreign=foreign)
        iptv.publish()
        fx.apply()
        iptv.publish()
        self.assertTrue(iptv.unchanged())
        sat, cable, terrestrial = 'S19.2E-1-2-3-4', 'C-7-8-9', 'T-1-2-3'
        native = {sat:'One.de', cable:'One.de', terrestrial:'One.de'}
        cfg = extepg.dvb_manifest('local',ONE,'epgd',native,60,{sat:2,cable:3,terrestrial:0})
        inventory, xml, manifest = (fx.base/n for n in ('catalog.json','guide.xml','dvb.json'))
        inventory.write_text(json.dumps(dict(
            items=[dict(backendId='local',channelId=n) for n in native],
            page=dict(limit=len(native),hasMore=False,nextCursor=None),
            meta=dict(partial=False,sources=[dict(backendId='local',state='ok')]),
            links=dict(self='/api/v1/channels?backendId=local&view=catalog',next=None))))
        manifest.write_text(json.dumps(cfg))
        xml.write_bytes(guide('DVB News'))
        before_map = fx.map.read_bytes() + f'vdr:000:0:0 = {sat}\n'.encode()
        fx.map.write_bytes(before_map)
        target = ['--database',str(database),'--mapping-file',str(manifest),
                  '--epgd-xml',str(fx.xml),'--epgd-map',str(fx.map),'--epgd-fragment',str(fx.fragment)]
        inputs = ['--inventory',str(inventory),'--xmltv',str(xml)]
        cli = [sys.executable,'-I','-B',str(ADDON/'extepg.py')]
        def run(action, extra=(), *, profile=target):
            return subprocess.run(cli+['--dvb-epgd-'+action]+profile+
                (inputs if action!='remove' else [])+list(extra),capture_output=True,timeout=15)
        def preview():
            result=run('preview')
            self.assertEqual(result.returncode,0,result.stderr)
            return json.loads(result.stdout)
        def publish(digest):
            result=run('publish',['--approval',digest])
            self.assertEqual(result.returncode,0,result.stderr)
            return json.loads(result.stdout)
        def files():
            return fx.state(), iptv.registry.read_bytes()
        original=files()
        root_before={p.name for p in fx.root.iterdir()}
        first=preview()
        self.assertEqual(first['mapping'],'owner_pending')
        self.assertEqual(files(),original)  # preview never writes lock or files
        self.assertEqual({p.name for p in fx.root.iterdir()},root_before)
        ext=extepg.epgd_external_id('local','dvb:'+ONE,'One.de')
        self.assertNotEqual(ext,extepg.epgd_external_id('local',ONE,'One.de'))
        self.assertIn(f'xmltv:{ext}:2 = {sat}',first['fragment'])
        self.assertIn(f'xmltv:{ext}:3 = {cable}',first['fragment'])
        self.assertIn(f'xmltv:{ext}:0 = {terrestrial}',first['fragment'])
        self.assertNotEqual(run('publish',['--approval','0'*64]).returncode,0)
        self.assertEqual(files(),original)
        # Lose the first DVB registry commit after the fragment write.
        # The source checkpoint must already identify epgd as its owner.
        save = extepg.save_state
        def fail_registry(path, state):
            if path == iptv.registry:
                raise OSError('interrupted registry write')
            save(path, state)
        with patch.object(extepg,'save_state',fail_registry), self.assertRaises(OSError):
            extepg.dvb_epgd_main(target+inputs+['--approval',first['publicationDigest']], 'publish')
        checkpoint=fx.root/('dvb-'+ONE+'.guide-state')
        self.assertTrue(json.loads(checkpoint.read_bytes())['pending'])
        self.assertNotIn('local/dvb:'+ONE,extepg.epgd_registry(iptv.registry)['sources'])
        ext_cfg=extepg.dvb_manifest('local',ONE,'extepg',native,60,dict.fromkeys(native,1))
        with self.assertRaises(ValueError):
            extepg.dvb_publication_state(fx.root,ext_cfg,'127.0.0.1:8080')
        after_failure=files(),checkpoint.read_bytes()
        retry=preview()
        self.assertEqual((files(),checkpoint.read_bytes()),after_failure)
        self.assertEqual(publish(retry['publicationDigest'])['publication'],'owner_pending')
        self.assertEqual(fx.map.read_bytes(),before_map)
        self.assertIn(b'IPTV News',fx.xml.read_bytes())
        self.assertIn(b'Foreign',fx.xml.read_bytes())
        self.assertNotIn(b'DVB News',fx.xml.read_bytes())
        state=extepg.epgd_registry(iptv.registry)
        key='local/dvb:'+ONE
        self.assertEqual(set(state['sources']),{'local/'+ONE,key})
        self.assertIsNone(state['sources'][key]['applied'])
        # The existing map owner adopts rows, not Suite. Preserve DVB EIT.
        fx.apply()
        adopted=fx.map.read_bytes()
        self.assertIn(f'vdr:000:0:0 = {sat}'.encode(),adopted)
        self.assertIn(f'xmltv:{ext}:3 = {cable}'.encode(),adopted)
        self.assertNotEqual(run('publish',['--approval',first['publicationDigest']]).returncode,0)
        second=preview()
        self.assertEqual(second['mapping'],'present_in_owner_file')
        # Interrupted XML publication remains pending; preview cannot resume it.
        old_files=files()
        with patch.object(extepg,'replace_owner_file',side_effect=OSError):
            with self.assertRaises(OSError):
                extepg.dvb_epgd_main(target+inputs+['--approval',second['publicationDigest']], 'publish')
        self.assertEqual(files(),old_files)
        self.assertEqual(preview()['publicationDigest'],second['publicationDigest'])
        self.assertEqual(files(),old_files)
        self.assertEqual(publish(second['publicationDigest'])['publication'],'published')
        self.assertEqual(fx.map.read_bytes(),adopted)
        combined=fx.xml.read_bytes()
        for value in (b'IPTV News',b'DVB News',b'Foreign',ext.encode()):
            self.assertIn(value,combined)
        self.assertTrue(iptv.unchanged())
        state=extepg.epgd_registry(iptv.registry)
        self.assertEqual(state['sources'][key]['applied'],state['sources'][key]['wanted'])
        self.assertEqual(fx.xml.stat().st_mode & 0o777,0o644)
        self.assertEqual(fx.fragment.stat().st_mode & 0o777,0o640)
        # Exact duplicate or unrelated manual mapping must not be adopted
        # as ownership or overwrite the user's current map.
        for extra in (f'xmltv:{ext}:2 = {sat}\n',f'xmltv:manual:1 = {sat}\n'):
            fx.map.write_bytes(adopted+extra.encode())
            conflict=files()
            self.assertNotEqual(run('preview').returncode,0)
            self.assertNotEqual(run('publish',['--approval',second['publicationDigest']]).returncode,0)
            self.assertEqual(files(),conflict)
        fx.map.write_bytes(adopted)
        xml.write_bytes(guide('New DVB News'))
        self.assertNotEqual(run('publish',['--approval',second['publicationDigest']]).returncode,0)
        stale=preview()['publicationDigest']
        iptv=fx.publication(ONE,title='Updated IPTV News',foreign=foreign)
        iptv.publish()
        concurrent=files()
        self.assertNotEqual(run('publish',['--approval',stale]).returncode,0)
        self.assertEqual(files(),concurrent)
        self.assertEqual(publish(preview()['publicationDigest'])['publication'],'published')
        self.assertIn(b'New DVB News',fx.xml.read_bytes())
        self.assertIn(b'Updated IPTV News',fx.xml.read_bytes())
        # Change the external ID, adopt it, then prove withdrawal also waits
        # for a lingering earlier ID despite the revised manifest.
        revised = extepg.dvb_manifest('local',ONE,'epgd',
            {n:'Two.de' for n in native},60,{sat:2,cable:3,terrestrial:0})
        manifest.write_text(json.dumps(revised))
        xml.write_bytes(guide('Revised DVB News','Two.de'))
        self.assertEqual(publish(preview()['publicationDigest'])['publication'],'owner_pending')
        fx.apply()
        self.assertEqual(publish(preview()['publicationDigest'])['publication'],'published')
        adopted=fx.map.read_bytes()
        new_ext=extepg.epgd_external_id('local','dvb:'+ONE,'Two.de')
        self.assertNotIn(ext.encode(),adopted)
        self.assertIn(new_ext.encode(),adopted)
        # A wrong-target removal must not remove membership on the real target.
        other=fx.base / 'other.xml'
        other.write_bytes(b'')
        wrong=list(target)
        wrong[wrong.index(str(fx.xml))]=str(other)
        self.assertNotEqual(run('remove',profile=wrong).returncode,0)
        self.assertIn(key,extepg.epgd_registry(iptv.registry)['sources'])
        removed=run('remove')
        self.assertEqual(removed.returncode,0,removed.stderr)
        self.assertEqual(json.loads(removed.stdout)['publication'],'owner_pending')
        checkpoint=fx.root/('dvb-'+ONE+'.guide-state')
        self.assertTrue(checkpoint.exists())
        self.assertEqual(fx.map.read_bytes(),adopted)
        self.assertNotIn(b'New DVB News',fx.xml.read_bytes())
        self.assertNotIn(b'Revised DVB News',fx.xml.read_bytes())
        self.assertIn(b'Updated IPTV News',fx.xml.read_bytes())
        self.assertIn(b'Foreign',fx.xml.read_bytes())
        fx.apply()
        self.assertNotIn(new_ext.encode(),fx.map.read_bytes())
        clean_map=fx.map.read_bytes()
        fx.map.write_bytes(clean_map+f'xmltv:{ext}:2 = {sat}\n'.encode())
        result=run('remove')
        self.assertEqual(result.returncode,0,result.stderr)
        self.assertEqual(json.loads(result.stdout)['publication'],'owner_pending')
        self.assertTrue(checkpoint.exists())
        fx.map.write_bytes(clean_map)
        result=run('remove')
        self.assertEqual(result.returncode,0,result.stderr)
        self.assertEqual(json.loads(result.stdout)['publication'],'withdrawn')
        self.assertFalse(checkpoint.exists())
        self.assertTrue(iptv.unchanged())
        self.assertEqual(set(extepg.epgd_registry(iptv.registry)['sources']),{'local/'+ONE})
        self.assertEqual(foreign.read_bytes(),guide('Foreign','Foreign.de'))

    def test_checks_are_read_only_after_interruption(self):
        """Reproduced on the first candidate: unchanged() resumed a write."""
        real = extepg.replace_owner_file
        self.fx.publication().publish()
        self.fx.apply()
        with patch.object(extepg, 'replace_owner_file', side_effect=OSError), \
                self.assertRaises(OSError):
            self.fx.publication().publish()  # interrupted before the XML
        before = self.fx.state()
        with patch.object(extepg, 'replace_owner_file') as write:
            self.assertFalse(self.fx.publication().unchanged())
            write.assert_not_called()
        self.assertEqual(self.fx.state(), before)
        self.fx.publication().publish()  # only an explicit publication completes it
        self.assertTrue(self.fx.publication().unchanged())
        # Crash between the two files of a changed mapping.
        other = self.fx.publication(native='I-1-10002-1')
        calls = []

        def once(path, data, mode):
            calls.append(path)
            real(path, data, mode)
            raise OSError('crash after first file')

        with patch.object(extepg, 'replace_owner_file', once), self.assertRaises(OSError):
            other.publish()
        self.assertEqual(calls, [self.fx.fragment])
        self.assertIn(ID.encode(), self.fx.xml.read_bytes() + self.fx.map.read_bytes())

    def test_no_hash_file_is_touched_and_mapping_changes_content(self):
        """Reproduced on the first candidate: an unrelated *.hash was deleted."""
        unrelated = self.fx.base / 'unrelated.hash'
        unrelated.write_text('keep')
        self.fx.publication().publish()
        self.fx.apply()
        self.fx.publication().publish()
        first = self.fx.xml.read_bytes()
        self.fx.publication(native='I-1-10002-1').publish()
        self.fx.apply()
        self.fx.publication(native='I-1-10002-1').publish()
        self.assertNotEqual(self.fx.xml.read_bytes(), first)
        self.assertEqual(unrelated.read_text(), 'keep')
        self.assertFalse(hasattr(extepg.EpgdPublication, 'hash'))

    def test_foreign_owners_fail_closed(self):
        cases = [(self.fx.xml, guide('Theirs')), (self.fx.fragment, b'xmltv:x:1 = C-1-2-3\n'),
                 (self.fx.map, b'xmltv:manual:1 = ' + ID.encode() + b'\n')]
        for path, data in cases:
            original = path.read_bytes()
            path.write_bytes(data)
            before = self.fx.state()
            with self.assertRaises(ValueError, msg=path):
                self.fx.publication().publish()
            self.assertEqual(self.fx.state(), before)
            path.write_bytes(original)
        self.fx.publication().publish()
        with self.assertRaises(ValueError):  # the same channel from a second source
            self.fx.publication(TWO).publish()

    def test_file_attributes(self):
        self.fx.xml.unlink()
        with self.assertRaises(OSError):  # never created by the Suite
            self.fx.publication().publish()
        self.fx.xml.write_bytes(b'')
        os.link(self.fx.xml, self.fx.base / 'second-name')
        with self.assertRaises(ValueError):
            self.fx.publication().publish()
        (self.fx.base / 'second-name').unlink()
        with patch.object(extepg.os, 'listxattr', return_value=['system.posix_acl_access']), \
                self.assertRaises(ValueError):
            self.fx.publication().publish()
        with patch.object(extepg.os, 'getegid', return_value=os.getegid() + 1), \
                self.assertRaises(ValueError):
            self.fx.publication().publish()
        self.assertEqual(self.fx.xml.read_bytes(), b'')

    def test_remove_keeps_foreign_feed(self):
        foreign = self.fx.base / 'foreign.xml'
        foreign.write_bytes(guide('Keep', 'other'))
        self.fx.publication(foreign=foreign).publish()
        self.fx.apply()
        self.fx.publication(foreign=foreign).publish()
        self.fx.publication(foreign=foreign).remove()
        self.fx.apply()
        self.assertEqual(self.fx.map.read_bytes(), MANUAL)
        self.assertIn(b'Keep', self.fx.xml.read_bytes())
        self.assertNotIn(b'News', self.fx.xml.read_bytes())
        # Released files are usable again, also by another source.
        self.fx.publication(TWO).publish()


class MultiSourceTest(unittest.TestCase):
    OTHER = 'I-1-10002-1'

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.fx = Files(Path(tmp.name))

    def one(self, **kwargs):
        return self.fx.publication(**kwargs)

    def two(self, title='Film', **kwargs):
        return self.fx.publication(TWO, title, self.OTHER, **kwargs)

    def publish_both(self, foreign=None):
        for item in (self.one, self.two):
            item(foreign=foreign).publish()
            self.fx.apply()
            item(foreign=foreign).publish()

    def guide(self):
        return self.fx.xml.read_bytes()

    def test_sources_combine_and_leave_independently(self):
        self.publish_both()
        self.assertIn(b'News', self.guide())
        self.assertIn(b'Film', self.guide())
        self.assertTrue(self.one().unchanged() and self.two().unchanged())
        self.one(title='Sport').publish()  # an update keeps the other source
        self.assertIn(b'Sport', self.guide())
        self.assertIn(b'Film', self.guide())
        self.one().remove()
        self.assertNotIn(b'Sport', self.guide())
        self.assertIn(b'Film', self.guide())
        self.fx.apply()
        self.assertEqual(self.fx.map.read_bytes().count(b'xmltv:s'), 1)
        self.two().remove()
        self.fx.apply()
        self.assertEqual((self.fx.map.read_bytes(), self.fx.fragment.read_bytes()), (MANUAL, b''))
        self.assertIn(b'released', self.guide())

    def test_waiting_source_never_drops_a_published_one(self):
        self.one().publish()
        self.fx.apply()
        self.one().publish()
        item = self.two()
        item.publish()  # rows of the second source are not applied yet
        self.assertEqual(item.status, 'pending')
        self.assertIn(b'News', self.guide())
        self.assertNotIn(b'Film', self.guide())
        self.fx.map.write_bytes(MANUAL)  # the map owner regenerated without rows
        before = self.guide()
        self.one(title='Later').publish()
        self.assertEqual(self.guide(), before)

    def test_remove_preserves_other_applied_source_without_map_rows(self):
        # V3 lost source B's guide when A was removed during map regeneration.
        self.publish_both()
        self.fx.map.write_bytes(MANUAL)
        self.one().remove()
        self.assertNotIn(b'News', self.guide())
        self.assertIn(b'Film', self.guide())
        self.assertEqual(self.fx.fragment.read_bytes().count(b'xmltv:s'), 1)
        self.fx.apply()
        self.assertTrue(self.two().unchanged())

    def test_foreign_feed_is_target_scoped_and_inherited(self):
        # V3 allowed the second source to silently replace the target feed.
        foreign = self.fx.base / 'foreign.xml'
        foreign.write_bytes(guide('Foreign', 'other'))
        self.one(foreign=foreign).publish()
        self.fx.apply()
        self.one(foreign=foreign).publish()
        self.two().publish()
        self.fx.apply()
        self.two().publish()
        self.assertIn(b'Foreign', self.guide())
        self.assertIn(b'News', self.guide())
        self.assertIn(b'Film', self.guide())
        self.assertTrue(self.two().unchanged())
        registry = self.one().registry
        different = self.fx.base / 'different.xml'
        different.write_bytes(guide('Wrong', 'different'))
        before = (self.fx.state(), registry.read_bytes())
        with self.assertRaises(ValueError):
            self.two(foreign=different).publish()
        self.assertEqual((self.fx.state(), registry.read_bytes()), before)
        self.one().remove()
        self.two().remove()
        self.assertIn(b'Foreign', self.guide())
        self.assertNotIn(b'News', self.guide())
        self.assertNotIn(b'Film', self.guide())

    def test_foreign_configuration_survives_interrupted_first_publication(self):
        foreign = self.fx.base / 'foreign.xml'
        foreign.write_bytes(guide('Foreign', 'other'))
        item = self.one(foreign=foreign)
        with patch.object(extepg, 'replace_owner_file', side_effect=OSError('full')):
            with self.assertRaises(OSError):
                item.publish()
        target = extepg.epgd_registry(item.registry)
        self.assertEqual(target['foreign'], str(foreign))
        self.assertFalse(target['sources'])
        self.two().publish()
        self.fx.apply()
        self.two().publish()
        self.assertIn(b'Foreign', self.guide())
        self.assertIn(b'Film', self.guide())
        self.assertNotIn(b'News', self.guide())

    def test_other_source_never_completes_pending_projection(self):
        # A map owner took the rows for A, but only A can publish its data.
        self.one().publish()
        self.fx.apply()
        self.two().publish()
        self.assertNotIn(b'News', self.guide())
        self.fx.apply()
        self.two().publish()
        self.assertIn(b'Film', self.guide())
        self.assertNotIn(b'News', self.guide())
        entry = extepg.epgd_registry(self.one().registry)['sources']['local/' + ONE]
        self.assertIsNone(entry['applied'])
        self.one().publish()
        self.assertIn(b'News', self.guide())
        # Changed pending A must not supersede its last applied data via B.
        self.fx.map.write_bytes(MANUAL)
        self.one(title='UnapprovedLater').publish()
        self.fx.apply()
        self.two(title='UpdatedFilm').publish()
        self.assertIn(b'News', self.guide())
        self.assertNotIn(b'UnapprovedLater', self.guide())
        self.one(title='UnapprovedLater').publish()
        self.assertIn(b'UnapprovedLater', self.guide())

    def test_validation_inside_target_lock_precedes_writes(self):
        item = self.one()
        before = self.fx.state()
        def invalid():
            # The mutation's own validation failed after planning.
            with self.assertRaises(ValueError):
                self.two(wait=0).publish()
            raise ValueError('scope changed')
        with self.assertRaisesRegex(ValueError, 'scope changed'):
            item.publish(invalid)
        self.assertEqual(self.fx.state(), before)
        self.assertFalse(item.registry.exists())

    def test_interrupted_source_is_not_completed_by_another(self):
        self.publish_both()
        real = extepg.replace_owner_file

        def xml_fails(path, data, mode):
            if path == self.fx.xml:
                raise OSError('full')
            real(path, data, mode)

        with patch.object(extepg, 'replace_owner_file', xml_fails), self.assertRaises(OSError):
            self.one(title='Unfinished').publish()
        with patch.object(extepg, 'save_state', side_effect=OSError), self.assertRaises(OSError):
            self.one(title='Unrecorded').publish()
        self.assertIn(b'Unrecorded', self.guide())
        self.two(title='Changed').publish()
        self.assertNotIn(b'Unrecorded', self.guide())  # reverted, not replayed
        self.assertIn(b'News', self.guide())
        self.assertIn(b'Changed', self.guide())

    def test_invalid_foreign_feed_changes_nothing(self):
        """Reproduced on V2: remove() emptied the fragment before failing."""
        foreign = self.fx.base / 'foreign.xml'
        foreign.write_bytes(guide('Keep', 'other'))
        self.publish_both(foreign)
        registry = self.one(foreign=foreign).registry
        for bad in (b'<tv><broken', b'<!DOCTYPE tv><tv/>', b'<other/>'):
            foreign.write_bytes(bad)
            before = (self.fx.state(), registry.read_bytes())
            for action in (self.one(foreign=foreign).remove, self.one(title='x', foreign=foreign).publish):
                with self.assertRaises((ValueError, extepg.ET.ParseError)):
                    action()
                self.assertEqual((self.fx.state(), registry.read_bytes()), before)
        foreign.unlink()
        with self.assertRaises(OSError):
            self.one(foreign=foreign).remove()
        self.assertTrue(self.fx.fragment.read_bytes())

    def test_partial_remove_can_be_repeated(self):
        self.publish_both()
        real = extepg.replace_owner_file

        def fragment_fails(path, data, mode):
            if path == self.fx.fragment:
                raise OSError('full')
            real(path, data, mode)

        with patch.object(extepg, 'replace_owner_file', fragment_fails), self.assertRaises(OSError):
            self.one().remove()
        self.one().remove()
        self.assertNotIn(b'News', self.guide())
        self.assertIn(b'Film', self.guide())
        self.assertEqual(self.fx.fragment.read_bytes().count(b'xmltv:s'), 1)

    def test_writers_of_one_target_are_serialized(self):
        item = self.one(wait=0)
        with item.locked(), self.assertRaises(ValueError):
            self.two(wait=0).publish()
        self.assertEqual(self.fx.fragment.read_bytes(), b'')


class MldFilterTest(unittest.TestCase):
    def test_first_n_output_keeps_manual_rows_and_is_stable(self):
        with tempfile.TemporaryDirectory() as tmp:
            fragment = Path(tmp) / 'rows'
            generated = b'vdr:000:0:0 = I-1-1-1\ntvm:1 = C-1-2-3,I-1-3-1\n// note\n'
            self.assertEqual(shell_filter(generated, fragment), generated)  # no fragment
            fragment.write_bytes(b'// vdr-suite set/' + ONE.encode() + b'\n'
                                 b'xmltv:sabcdefghi:1 = I-1-1-1\n'
                                 b'xmltv:sjklmnopqr:1 = I-1-2-1,I-1-3-1\n'
                                 b'rm -rf / = x\n')
            merged = shell_filter(generated, fragment)
            self.assertEqual(merged, generated + b'// vdr-suite begin\n'
                             b'xmltv:sabcdefghi:1 = I-1-1-1\n// vdr-suite end\n')
            self.assertEqual(shell_filter(merged, fragment), merged)  # idempotent
            fragment.write_bytes(b'')
            self.assertEqual(shell_filter(merged, fragment), generated)

    def test_damaged_blocks_and_fragments_lose_nothing(self):
        """Reproduced on V2: an unterminated block removed every following row."""
        with tempfile.TemporaryDirectory() as tmp:
            fragment = Path(tmp) / 'rows'
            row = b'xmltv:sabcdefghi:1 = I-1-1-1\n'
            manual = b'tvm:9 = C-9-9-9\nvdr:000:0:0 = I-1-1-1\n'
            damaged = b'tvm:1 = C-1-2-3\n// vdr-suite begin\n' + manual
            self.assertEqual(shell_filter(damaged, fragment), damaged)  # missing fragment
            for content in (b'', b'garbage\n', b'// vdr-suite set/' + ONE.encode() + b'\n' + row):
                fragment.write_bytes(content)
                merged = shell_filter(damaged, fragment)
                self.assertTrue(merged.startswith(damaged), content)
                self.assertEqual(shell_filter(merged, fragment), merged)
            fragment.write_bytes(b'')
            edited = (b'// vdr-suite begin\n' + row + b'xmltv:mine:1 = I-1-5-1\n// note\n'
                      b'// vdr-suite end\ntvm:2 = C-2-2-2\n// vdr-suite end\n')
            self.assertEqual(shell_filter(edited, fragment),
                             b'xmltv:mine:1 = I-1-5-1\n// note\ntvm:2 = C-2-2-2\n// vdr-suite end\n')
            fragment.write_bytes(b'not a fragment\n')
            self.assertEqual(shell_filter(edited, fragment), edited)


class WebPublicationTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.base = Path(tmp.name)
        self.fx = Files(self.base)
        self.db = self.base / 'suite.db'
        self.root = self.base / 'secrets' / 'iptv'
        self.root.mkdir(mode=0o700, parents=True)
        with sqlite3.connect(self.db) as db:
            db.executescript(f"""
                CREATE TABLE addon_activation_intents AS SELECT 'iptv' module_id,'local' backend_id,
                    1 desired_enabled,1 revision;
                CREATE TABLE iptv_guide AS SELECT 'local' backend_id,'{ONE}' source_id,
                    1 revision,1 version,'6|0||epgd' settings;
                CREATE TABLE iptv_sources AS SELECT 'local' backend_id,'{ONE}' source_id,
                    '{GEN}' active_generation,1 revision,1 active_revision,'m3u-file' kind;
                CREATE TABLE iptv_catalog_entries AS SELECT 'local' backend_id,'{ONE}' source_id,
                    '{GEN}' generation,'e' entry_id,0 position,'live' kind;
                CREATE TABLE iptv_native_binding AS SELECT 'local' backend,'{ONE}' source,
                    'e' entry,1 revision,1 verified,10001 tid;
                CREATE TABLE security_actors AS SELECT 'admin' actor_id,'user' actor_type,1 active,'' revoked_at;
                CREATE TABLE security_actor_permission_grants AS SELECT 'admin' actor_id,'role.admin' permission,
                    '*' backend_id,1 active,'' revoked_at;
                CREATE TABLE backend_runtime_generations AS SELECT 'local' backend_id,2 generation;
                CREATE TABLE backend_agents(backend_id TEXT,backend_generation INTEGER);
            """)
        data = b'http://provider/private\0One.de'
        locator = self.root / f'{ONE}.{GEN}.locators'
        locator.write_bytes(struct.pack('<QQQQ', 0x31534C5054564956, 1, 32, len(data)) + data)
        locator.chmod(0o600)
        self.provider = self.root / f'{ONE}.1.guide-url'
        self.provider.write_text('https://example.org/xml?key=private')
        self.provider.chmod(0o600)
        self.config = self.base / '.config/vdr-suite' / f'iptv-guide-{ONE}.env'
        self.config.parent.mkdir(parents=True)
        self.config.write_text(f'GUIDE_SCRIPT=/unused/helper.py\nSUITE_DB={self.db}\nBACKEND_ID=local\n'
            f'EXTEPG_PORT=8080\nGUIDE_EXTRA_ARGS="--epgd-xml {self.fx.xml} --epgd-map {self.fx.map} '
            f'--epgd-fragment {self.fx.fragment}"\n')
        self.config.chmod(0o600)
        self.version = extepg.web_provider_version(self.root, ONE, 1)

    def invoke(self, *action, content=None, failure=False, fetch=None):
        output = io.StringIO()
        argv = ['helper', str(self.db), 'local', ONE, '--provider','--web','--web-actor','admin',
                '--web-generation','2','--web-activation','1','--expected-revision','1',
                '--expected-generation',GEN,'--expected-guide-version','1',
                '--expected-provider-version',self.version,*action]
        with patch.dict(os.environ, HOME=str(self.base)), patch.object(sys,'argv',argv), \
                patch.object(sys,'stdout',output), patch.object(sys,'stderr',io.StringIO()), \
                patch.object(extepg,'download',side_effect=fetch,return_value=content or guide()), \
                patch.object(extepg,'send') as send:
            if failure:
                with self.assertRaises((ValueError, OSError)):
                    extepg.main()
                send.assert_not_called()
                return
            self.assertEqual(extepg.main(),0)
            self.assertNotIn('private',output.getvalue())
            return json.loads(output.getvalue()),send.call_count

    def test_preview_explicit_publish_and_owner_pending(self):
        original = self.fx.state()
        report, calls = self.invoke('--publication-preview')
        self.assertEqual((report['mapped'],report['total'],report['backend'],calls),(1,1,'epgd',0))
        self.assertEqual(self.fx.state(),original)
        self.assertFalse((self.root/(ONE+'.guide-state')).exists())
        self.invoke('--publish',report['digest'],content=guide('Changed'),failure=True)
        self.assertEqual(self.fx.state(),original)
        result,calls=self.invoke('--publish',report['digest'])
        self.assertEqual((result,calls),({'status':'pending'},0))
        self.assertEqual(self.fx.map.read_bytes(),MANUAL)
        self.assertEqual(self.fx.xml.read_bytes(),b'')
        self.fx.apply()
        report,_ = self.invoke('--publication-preview')
        result,_ = self.invoke('--publish',report['digest'])
        self.assertEqual(result,{'status':'sent'})
        self.assertIn(b'News',self.fx.xml.read_bytes())

    def test_extepg_and_explicit_switch(self):
        with sqlite3.connect(self.db) as db:
            db.execute("UPDATE iptv_guide SET settings='6|0||extepg'")
        report,calls=self.invoke('--publication-preview')
        self.assertEqual((report['backend'],calls),('extepg',0))
        result,calls=self.invoke('--publish',report['digest'])
        self.assertEqual((result,calls),({'status':'sent'},1))
        with sqlite3.connect(self.db) as db:
            db.execute("UPDATE iptv_guide SET settings='6|0||epgd'")
        report,_=self.invoke('--publication-preview')
        self.assertEqual(report['previousBackend'],'extepg')
        self.invoke('--publish',report['digest'],failure=True)
        self.assertEqual(self.fx.fragment.read_bytes(),b'')
        result,calls=self.invoke('--publish',report['digest'],'--switch-backend')
        self.assertEqual((result,calls),({'status':'pending'},0))

    def test_provider_target_and_revocation_fence(self):
        report,_=self.invoke('--publication-preview')
        original=self.fx.state()
        original_config=self.config.read_text()
        self.config.write_text(original_config.replace('8080','8081'))
        self.invoke('--publish',report['digest'],failure=True)
        self.config.write_text(original_config)
        self.assertEqual(self.fx.state(),original)
        def revoked(_):
            with sqlite3.connect(self.db) as db:
                db.execute('UPDATE security_actor_permission_grants SET active=0')
            return guide()
        report,_=self.invoke('--publication-preview')
        self.invoke('--publish',report['digest'],fetch=revoked,failure=True)
        self.assertEqual(self.fx.state(),original)

class DvbWebPublicationTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.base = Path(tmp.name)
        self.fx = Files(self.base)
        self.db = self.base/'suite.db'
        self.root = self.base/'secrets'/'iptv'
        self.root.mkdir(mode=0o700,parents=True)
        with sqlite3.connect(self.db) as db:
            # No IPTV activation/source/catalog tables: DVB is independent.
            db.executescript("""
                CREATE TABLE security_actors AS SELECT 'admin' actor_id,'user' actor_type,1 active,'' revoked_at;
                INSERT INTO security_actors VALUES('other','user',1,'');
                CREATE TABLE security_actor_permission_grants AS SELECT 'admin' actor_id,'role.admin' permission,
                    '*' backend_id,1 active,'' revoked_at;
                INSERT INTO security_actor_permission_grants VALUES('other','role.admin','*',1,'');
                CREATE TABLE backend_runtime_generations AS SELECT 'local' backend_id,2 generation;
                CREATE TABLE backend_agents(backend_id TEXT,backend_generation INTEGER);
            """)
        self.native='C-1-2-3-4'
        self.mapping,self.inventory,self.xmltv,self.owner=(self.base/n for n in
            ('dvb.json','inventory.json','guide.xml','ext-map.conf'))
        self.input_config('epgd')
        self.inventory.write_text(json.dumps(dict(items=[dict(backendId='local',channelId=self.native)],
            page=dict(limit=1,hasMore=False,nextCursor=None),
            meta=dict(partial=False,sources=[dict(backendId='local',state='ok')]),
            links=dict(self='/api/v1/channels?backendId=local&view=catalog',next=None))))
        self.xmltv.write_bytes(guide())
        self.owner.write_text(f'vdr:0:0 = {self.native}\n')
        for path in (self.mapping,self.inventory,self.xmltv,self.owner):
            path.chmod(0o600)
        # Reuse an existing owner profile ID distinct from the DVB provider.
        self.config=self.base/'.config/vdr-suite'/f'iptv-guide-{TWO}.env'
        self.config.parent.mkdir(parents=True)
        self.config.write_text(f'GUIDE_SCRIPT=/unused/helper.py\nSUITE_DB={self.db}\nBACKEND_ID=local\n'
            f'EXTEPG_PORT=8080\nGUIDE_EXTRA_ARGS="--epgd-xml {self.fx.xml} --epgd-map {self.fx.map} '
            f'--epgd-fragment {self.fx.fragment}"\n')
        self.config.chmod(0o600)

    def input_config(self, target):
        self.mapping.write_text(json.dumps(extepg.dvb_manifest('local',ONE,target,
            {self.native:'One.de'},0,{self.native:2})))

    def invoke(self, approval=None, *, target='epgd', actor='admin', generation='2',
               failure=False):
        output=io.StringIO()
        argv=['--database',str(self.db),'--backend','local','--web-actor',actor,
              '--web-generation',generation,'--profile',TWO,'--mapping-file',str(self.mapping),
              '--inventory',str(self.inventory),'--xmltv',str(self.xmltv)]
        if target=='extepg':
            argv.extend(['--extepg-map',str(self.owner)])
        if approval is not None:
            argv.extend(['--approval',approval])
        with patch.dict(os.environ, HOME=str(self.base)), patch.object(sys,'stdout',output), \
                patch.object(extepg,'send') as send:
            if failure:
                with self.assertRaises((ValueError,OSError)):
                    extepg.dvb_web_main(argv,publish=approval is not None)
                send.assert_not_called()
                return
            self.assertEqual(extepg.dvb_web_main(argv,publish=approval is not None),0)
            for secret in ('One.de','News',str(self.base),'xmltv:'):
                self.assertNotIn(secret,output.getvalue())
            if target=='extepg' and approval is not None:
                send.assert_called_once()
                self.assertEqual(send.call_args.args[:2],(8080,'dvb-'+ONE))
            else:
                send.assert_not_called()
            return json.loads(output.getvalue())

    def test_worker_cli_redacts_preview_and_reports_pending(self):
        cmd=[sys.executable,'-I','-B',str(ADDON/'extepg.py')]
        inputs=['--database',str(self.db),'--backend','local','--web-actor','admin',
                '--web-generation','2','--profile',TWO,'--mapping-file',str(self.mapping),
                '--inventory',str(self.inventory),'--xmltv',str(self.xmltv)]
        env=dict(os.environ, HOME=str(self.base))
        result=subprocess.run(cmd+['--dvb-web-preview']+inputs,env=env,capture_output=True,timeout=10)
        self.assertEqual(result.returncode,0,result.stderr)
        preview=json.loads(result.stdout)
        self.assertEqual(preview['mapping'],'owner_pending')
        self.assertNotIn(str(self.base).encode(),result.stdout)
        self.assertNotIn(b'One.de',result.stdout)
        result=subprocess.run(cmd+['--dvb-web-publish']+inputs+['--approval',preview['digest']],
                              env=env,capture_output=True,timeout=10)
        self.assertEqual(result.returncode,0,result.stderr)
        self.assertEqual(json.loads(result.stdout),{'status':'pending'})

    def test_core_worker_bridge_real_helper(self):
        driver = os.environ.get('DVB_GUIDE_WORKER_TEST')
        if not driver:
            self.skipTest('Core worker bridge executable not supplied')
        stage = self.base/'stage'
        stage.mkdir(mode=0o700)
        env = dict(os.environ, HOME=str(self.base), TMPDIR=str(stage))
        def run(action, approval=None, source=ONE, target='epgd'):
            cmd = [driver, action, str(ADDON/'extepg.py'), str(self.db),
                   str(self.mapping), str(self.xmltv), str(self.inventory),
                   source, target, str(self.owner)]
            if approval is not None:
                cmd.append(approval)
            result = subprocess.run(cmd, env=env, capture_output=True, timeout=20)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(list(stage.iterdir()), [])  # also on failure
            return result.stdout.decode().strip()
        before = self.fx.state()
        self.input_config('extepg')
        ext_state, ext_digest = run('preview', target='extepg').split()
        self.assertEqual(ext_state, 'unmapped_in_export')
        self.assertEqual(len(ext_digest), 64)
        self.input_config('epgd')
        self.assertEqual(run('denied'), 'unavailable')
        self.assertEqual(run('preview', source='d'*32), 'unavailable')
        status, digest = run('preview').split()
        self.assertEqual(status, 'owner_pending')
        self.assertEqual(self.fx.state(), before)
        self.assertEqual(run('publish', digest, source='d'*32), 'unknown')
        self.assertEqual(self.fx.state(), before)
        self.assertEqual(run('publish', digest), 'pending')
        self.assertEqual(self.fx.map.read_bytes(), MANUAL)
        self.assertEqual(self.fx.xml.read_bytes(), b'')
        self.fx.apply()
        status, digest = run('preview').split()
        self.assertEqual(status, 'present_in_owner_file')
        self.assertEqual(run('publish', digest), 'sent')
        self.assertIn(b'News', self.fx.xml.read_bytes())
        self.input_config('extepg')
        self.assertEqual(run('preview'), 'unavailable')  # mismatched owner
        self.assertEqual(run('publish', digest), 'unknown')

    def test_epgd_preview_publish_restage_and_owner_pending(self):
        original=self.fx.state()
        report=self.invoke()
        self.assertEqual(set(report),{'backend','source','target','mapped','mapping','digest','nativeImport'})
        self.assertEqual((report['source'],report['mapping'],report['nativeImport']),
                         (ONE,'owner_pending','not_verified'))
        self.assertEqual(self.fx.state(),original)
        self.assertFalse(list(self.root.iterdir()))
        self.invoke(report['digest'],actor='other',failure=True)
        self.invoke(report['digest'],generation='1',failure=True)
        self.assertEqual(self.fx.state(),original)
        # A fresh worker request stages identical bytes at new file paths.
        for key in ('mapping','inventory','xmltv'):
            old=getattr(self,key)
            new=old.with_name('restaged-'+old.name)
            old.rename(new)
            setattr(self,key,new)
        self.assertEqual(self.invoke(report['digest']),{'status':'pending'})
        self.assertEqual(self.fx.map.read_bytes(),MANUAL)
        self.assertEqual(self.fx.xml.read_bytes(),b'')
        self.fx.apply()
        report=self.invoke()
        self.assertEqual(report['mapping'],'present_in_owner_file')
        self.assertEqual(self.invoke(report['digest']),{'status':'sent'})
        self.assertIn(b'News',self.fx.xml.read_bytes())
        self.assertTrue((self.root/('dvb-'+ONE+'.guide-state')).exists())
        self.input_config('extepg')
        self.invoke(target='extepg',failure=True)

    def test_ext_epg_authority_and_target_change_under_publication_lock(self):
        self.input_config('extepg')
        original=self.fx.state()
        report=self.invoke(target='extepg')
        self.assertEqual(report['mapping'],'unmapped_in_export')
        self.assertEqual(self.fx.state(),original)
        old=self.config.read_text()
        self.config.write_text(old.replace('8080','8081'))
        self.invoke(report['digest'],target='extepg',failure=True)
        self.config.write_text(old)
        self.xmltv.write_bytes(guide('Different'))
        self.invoke(report['digest'],target='extepg',failure=True)
        self.xmltv.write_bytes(guide())
        # Revoke the grant after the initial preview/digest is checked,
        # inside the same source lock immediately before mutation.
        real=extepg.dvb_extepg_approval
        def revoke(*args):
            digest=real(*args)
            with sqlite3.connect(self.db) as db:
                db.execute("UPDATE security_actor_permission_grants SET active=0 WHERE actor_id='admin'")
            return digest
        with patch.object(extepg,'dvb_extepg_approval',revoke):
            self.invoke(report['digest'],target='extepg',failure=True)
        self.assertEqual(self.fx.state(),original)
        self.assertFalse((self.root/('dvb-'+ONE+'.guide-state')).exists())
        with sqlite3.connect(self.db) as db:
            db.execute("UPDATE security_actor_permission_grants SET active=1 WHERE actor_id='admin'")
        self.assertEqual(self.invoke(report['digest'],target='extepg'),{'status':'sent'})
        self.assertEqual(self.fx.state(),original)

    def test_epgd_revocation_inside_target_lock_and_private_inputs(self):
        report=self.invoke()
        original=self.fx.state()
        real=extepg.EpgdPublication.publish
        def revoked(publication,*args,**kwargs):
            with sqlite3.connect(self.db) as db:
                db.execute("UPDATE backend_runtime_generations SET generation=3")
            return real(publication,*args,**kwargs)
        with patch.object(extepg.EpgdPublication,'publish',revoked):
            self.invoke(report['digest'],failure=True)
        self.assertEqual(self.fx.state(),original)
        self.assertFalse((self.root/('dvb-'+ONE+'.guide-state')).exists())
        with sqlite3.connect(self.db) as db:
            db.execute("UPDATE backend_runtime_generations SET generation=2")
        self.inventory.chmod(0o644)
        self.invoke(failure=True)
        self.inventory.chmod(0o600)
        foreign=json.loads(self.inventory.read_text())
        foreign['items'][0]['backendId']='elsewhere'
        self.inventory.write_text(json.dumps(foreign))
        self.invoke(failure=True)
        self.assertEqual(self.fx.state(),original)


class CliTest(unittest.TestCase):
    def test_approval_schedule_switch_and_remove(self):
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            fx = Files(base)
            db = sqlite3.connect(base / 'suite.db')
            db.executescript(f"""
                CREATE TABLE addon_activation_intents AS SELECT 'iptv' module_id,'local' backend_id,
                    1 desired_enabled,1 revision;
                CREATE TABLE iptv_guide AS SELECT 'local' backend_id,'{ONE}' source_id,
                    1 revision,1 version,'6|0|' settings;
                CREATE TABLE iptv_sources AS SELECT 'local' backend_id,'{ONE}' source_id,
                    '{GEN}' active_generation,1 revision,1 active_revision,'m3u-file' kind;
                CREATE TABLE iptv_catalog_entries AS SELECT 'local' backend_id,'{ONE}' source_id,
                    '{GEN}' generation,'e' entry_id,0 position,'live' kind;
                CREATE TABLE iptv_native_binding AS SELECT 'local' backend,'{ONE}' source,
                    'e' entry,1 revision,1 verified,10001 tid;
            """)
            db.commit()
            db.close()
            root = base / 'secrets' / 'iptv'
            root.mkdir(mode=0o700, parents=True)
            data = b'http://provider/private\0One.de'
            locator = root / f'{ONE}.{GEN}.locators'
            locator.write_bytes(struct.pack('<QQQQ', 0x31534C5054564956, 1, 32, len(data)) + data)
            locator.chmod(0o600)
            xml = base / 'guide.xml'
            xml.write_bytes(guide())
            state = root / (ONE + '.guide-state')
            epgd = ['--epgd-xml', fx.xml, '--epgd-map', fx.map, '--epgd-fragment', fx.fragment]

            def run(code, *extra, files=True):
                result = subprocess.run(
                    [sys.executable, '-I', '-B', extepg.__file__, base / 'suite.db', 'local', ONE,
                     *([] if '--epgd-remove' in extra else [xml]), '--port', '1',
                     *(epgd if files else []), *extra], capture_output=True, text=True, timeout=10)
                self.assertEqual(result.returncode, code, result.stderr)
                self.assertNotIn('private', result.stdout + result.stderr)
                return result

            def due():
                value = json.loads(state.read_bytes())
                value['checked'] = 1
                extepg.save_state(state, value)

            digest = run(0).stderr.split()[-1]
            self.assertEqual(fx.fragment.read_bytes(), b'')  # preview writes nothing
            run(1, '--publish', digest, files=False)  # approval is backend specific
            run(0, '--publish', digest)
            self.assertEqual(fx.xml.read_bytes(), b'')
            self.assertEqual(json.loads(state.read_bytes())['backend'], 'epgd')
            fx.apply()
            due()
            run(0, '--scheduled')
            self.assertIn(b'News', fx.xml.read_bytes())
            due()
            run(0, '--scheduled')
            self.assertIn('|unchanged|', (root / (ONE + '.guide-status')).read_text())
            # Explicitly selecting ExtEPG prepares the next handoff but does not
            # abandon the previously approved epgd update or bypass withdrawal.
            db = sqlite3.connect(base / 'suite.db')
            db.execute("UPDATE iptv_guide SET settings='6|0||extepg',version=2")
            db.commit()
            db.close()
            due()
            run(0, '--scheduled')
            self.assertIn('|unchanged|', (root / (ONE + '.guide-status')).read_text())
            ext = run(0)
            self.assertIn('iptv-' + ONE + ':One.de', ext.stdout)
            self.assertEqual(ext.stderr.split()[-1], run(0, files=False).stderr.split()[-1])
            run(1, '--publish', ext.stderr.split()[-1])
            self.assertEqual(json.loads(state.read_bytes())['backend'], 'epgd')
            # Selecting epgd again consumes only explicit owner paths.
            db = sqlite3.connect(base / 'suite.db')
            db.execute("UPDATE iptv_guide SET settings='6|0||epgd',version=3")
            db.commit()
            db.close()
            no_target = run(1, files=False)
            self.assertIn('epgd gewählt', no_target.stderr)
            self.assertEqual(json.loads(run(0, '--epgd-preview', files=False).stdout)['backend'], 'epgd')
            run(1, '--publish', digest)  # old approval revoked by changed settings version
            # A changed guide offset changes the approved order.
            db = sqlite3.connect(base / 'suite.db')
            db.execute("UPDATE iptv_guide SET settings='6|5|',version=4")
            db.commit()
            db.close()
            run(1, '--publish', digest)
            due()
            run(1, '--scheduled', files=False)  # never falls back to ExtEPG
            other = run(0, files=False).stderr.split()[-1]
            run(1, '--publish', other, files=False)
            run(1, '--publish', other, '--switch-backend', files=False)  # would publish twice
            # Another epgd target while still a member of this one is refused too.
            second = base / 'second-rows.conf'
            second.write_bytes(b'')
            moved = ['--epgd-fragment', second]
            run(1, '--publish', run(0, *moved).stderr.split()[-1], *moved)
            self.assertEqual(second.read_bytes(), b'')
            # Removing via the wrong target must not clear the active source.
            before_remove = (fx.state(), state.read_bytes())
            run(1, '--epgd-remove', *moved)
            self.assertEqual((fx.state(), state.read_bytes()), before_remove)
            state_backup = state.read_bytes()
            state.unlink()  # the registry alone still blocks a second publisher
            run(1, '--publish', other, files=False)
            state.write_bytes(state_backup)
            state.chmod(0o600)
            run(0, '--epgd-remove')
            self.assertNotIn(b'News', fx.xml.read_bytes())
            self.assertEqual(fx.fragment.read_bytes(), b'')
            self.assertFalse(state.exists())
            # From a recorded ExtEPG publication only with an explicit switch.
            extepg.save_state(state, {'pending': True})
            digest = run(0).stderr.split()[-1]
            run(1, '--publish', digest)
            run(0, '--publish', digest, '--switch-backend')
            self.assertEqual(json.loads(state.read_bytes())['backend'], 'epgd')


if __name__ == '__main__':
    unittest.main()
