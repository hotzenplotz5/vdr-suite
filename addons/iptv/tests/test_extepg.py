# SPDX-License-Identifier: GPL-3.0-or-later
import http.server
import gzip
import hashlib
import io
from unittest.mock import patch
import json
from pathlib import Path
import sqlite3
import struct
import subprocess
import sys
import tempfile
import threading
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import extepg

SOURCE = 'a' * 32
GEN = 'b' * 32
ID = 'I-1-10001-1'
GUIDE = b'''<tv>
<channel id="One.de"><display-name>One</display-name></channel>
<channel id="Other"><display-name>Other</display-name></channel>
<programme channel="One.de" start="20261025024500 +0200" stop="20261025021500 +0100">
<title>News</title></programme></tv>'''


class GuideTest(unittest.TestCase):
    def test_native_readback_exact_scope_time_and_source(self):
        # The guide spans the autumn clock change. Compare corrected UTC
        # instants, not local clock labels or provider/channel names.
        start = int(extepg.stamp('20261025024500 +0200').timestamp()) + 600
        end = int(extepg.stamp('20261025021500 +0100').timestamp()) + 600
        at = start + 60
        def reply(native, title='News', begin=start, duration=end-start, extra=''):
            return (f'220 fixture SVDRP VideoDiskRecorder\n215-C {native} Test\n'
                    f'215-E 123 {begin} {duration} 4E 01\n215-T {title}\n'
                    '215-D details not disclosed\n215-e\n' + extra +
                    '215-c\n215 End of EPG data\n221 fixture closing connection\n').encode()
        def verify(channel, data, guide=GUIDE, shift=10, instant=at):
            return extepg.native_readback(guide, channel, 'One.de', shift, instant, data)
        for channel in (ID, 'S19.2E-1-2-3-4', 'C-1-2-3', 'T-1-2-3'):
            result = verify(channel, reply(channel))
            self.assertEqual(result['comparison'], 'exact_in_native_reply')
            self.assertEqual(result['eventId'], 123)
            self.assertFalse(result['importVerified'])
            self.assertEqual(result['sourceAttribution'], 'not_verified')
            self.assertNotIn('News', json.dumps(result))
        for changed in (reply(ID, title='Other'), reply(ID, duration=end-start+60),
                        reply(ID, begin=start-60)):
            self.assertEqual(verify(ID, changed)['comparison'], 'different_in_native_reply')
        self.assertEqual(verify(ID, b'215 End of EPG data\n')['comparison'], 'not_observed')
        self.assertEqual(verify(ID, reply(ID, begin=end, duration=60), instant=end)['comparison'],
                         'no_expected_programme')
        duplicate = f'215-E 456 {start} {end-start} 00 01\n215-T News\n215-e\n'
        self.assertEqual(verify(ID, reply(ID, extra=duplicate))['comparison'], 'ambiguous')
        repeated_guide = GUIDE.replace(b'</tv>', GUIDE[GUIDE.index(b'<programme'):GUIDE.index(b'</tv>')]+b'</tv>')
        self.assertEqual(verify(ID, reply(ID), repeated_guide)['comparison'], 'ambiguous')
        for bad in (reply('I-1-10002-1'), reply(ID).replace(b'215-e\n', b''),
                    reply(ID).replace(b'215 End of EPG data\n', b''),
                    reply(ID).replace(b'215-T News\n', b'215-T News\n215-T News\n'),
                    reply(ID, begin=end), b'550 Channel not defined\n',
                    reply(ID)+b'550 failed\n', b'x'*(1<<20)+b'x'):
            with self.assertRaises((ValueError, UnicodeError)):
                verify(ID, bad)
        # Production CLI uses the same bounded input parser, from a pipe
        # or saved file, and never needs a database/owner/service.
        with tempfile.TemporaryDirectory() as root:
            guide = Path(root)/'guide.xml.gz'
            guide.write_bytes(gzip.compress(GUIDE))
            cmd = [sys.executable,'-I','-B',str(Path(extepg.__file__)), '--native-readback',
                   '--native-id',ID,'--xmltv-id','One.de','--xmltv',str(guide),
                   '--minutes','10','--at',str(at)]
            original = guide.read_bytes()
            for payload, code in ((reply(ID),0),(reply(ID,title='Other'),2),(b'550 error',1)):
                run = subprocess.run(cmd,input=payload,capture_output=True,timeout=10)
                self.assertEqual(run.returncode,code,run.stderr)
                if code != 1:
                    self.assertFalse(json.loads(run.stdout)['importVerified'])
            snapshot=Path(root)/'vdr.txt'
            snapshot.write_bytes(reply(ID))
            run=subprocess.run(cmd+['--svdrp-output',str(snapshot)],capture_output=True,timeout=10)
            self.assertEqual(run.returncode,0,run.stderr)
            self.assertEqual(guide.read_bytes(),original)
            self.assertEqual(snapshot.read_bytes(),reply(ID))
            self.assertEqual(set(Path(root).iterdir()),{guide,snapshot})

    def test_native_readback_pair_transition(self):
        start = int(extepg.stamp('20261025024500 +0200').timestamp()) + 600
        end = int(extepg.stamp('20261025021500 +0100').timestamp()) + 600
        at = start + 60
        def reply(native, title='News', event_id=123, duplicate=False):
            event = f'215-E {event_id} {start} {end-start} 4E 01\n215-T {title}\n215-e\n'
            return (f'215-C {native} Test\n' + event +
                    (event.replace(f'E {event_id} ', 'E 456 ') if duplicate else '') +
                    '215-c\n215 End of EPG data\n').encode()
        empty = b'215 End of EPG data\n'
        for native in (ID, 'S19.2E-1-2-3-4', 'C-1-2-3', 'T-1-2-3'):
            exact, other = reply(native), reply(native, 'Unrelated')
            for before, after, transition in (
                    (empty, exact, 'became_exact'), (other, exact, 'became_exact'),
                    (exact, exact, 'already_exact'), (exact, reply(native, event_id=789), 'already_exact'),
                    (exact, empty, 'lost_exact'), (exact, other, 'lost_exact'),
                    (empty, other, 'no_exact_observed'), (other, empty, 'no_exact_observed'),
                    (reply(native, duplicate=True), exact, 'inconclusive'),
                    (exact, reply(native, duplicate=True), 'inconclusive')):
                with self.subTest(native=native, transition=transition):
                    result = extepg.native_readback_pair(GUIDE, native, 'One.de', 10, at, before, after)
                    self.assertEqual(result['transition'], transition)
                    self.assertEqual(result['nativeId'], native)
                    self.assertEqual(result['at'], at)
                    self.assertEqual(result['minutes'], 10)
                    self.assertFalse(result['importVerified'])
                    self.assertEqual(result['sourceAttribution'], 'not_verified')
                    self.assertNotIn('News', json.dumps(result))
                    self.assertNotIn('Unrelated', json.dumps(result))
                    for key, raw in (('before', before), ('after', after)):
                        single = extepg.native_readback(GUIDE, native, 'One.de', 10, at, raw)
                        self.assertEqual(result[key]['comparison'], single['comparison'])
                        self.assertEqual(result[key].get('eventId'), single.get('eventId'))
            missing = extepg.native_readback_pair(GUIDE, native, 'One.de', 10, end, empty, empty)
            self.assertEqual(missing['transition'], 'inconclusive')
            for broken in (reply('I-1-10002-1'), exact[:-16], b'550 denied\n', b'x' * ((1 << 20) + 1)):
                for before, after in ((broken, exact), (exact, broken)):
                    with self.assertRaises((ValueError, UnicodeError)):
                        extepg.native_readback_pair(GUIDE, native, 'One.de', 10, at, before, after)
        with tempfile.TemporaryDirectory() as root:
            guide, before, after = (Path(root)/name for name in ('guide.gz', 'before.txt', 'after.txt'))
            original = gzip.compress(GUIDE)
            guide.write_bytes(original)
            before.write_bytes(empty)
            after.write_bytes(reply(ID))
            cmd = [sys.executable, '-I', '-B', str(Path(extepg.__file__)), '--native-readback',
                   '--native-id', ID, '--xmltv-id', 'One.de', '--xmltv', str(guide),
                   '--minutes', '10', '--at', str(at), '--before-svdrp-output', str(before)]
            for suffix, payload in ((['--svdrp-output', str(after)], b''), ([], reply(ID))):
                run = subprocess.run(cmd+suffix, input=payload, capture_output=True, timeout=10)
                self.assertEqual(run.returncode, 0, run.stderr)
                result = json.loads(run.stdout)
                self.assertEqual(result['transition'], 'became_exact')
                self.assertEqual(result['guideSha256'], hashlib.sha256(original).hexdigest())
                self.assertFalse(result['importVerified'])
            self.assertEqual(guide.read_bytes(), original)
            self.assertEqual(before.read_bytes(), empty)
            self.assertEqual(after.read_bytes(), reply(ID))
            self.assertEqual(set(Path(root).iterdir()), {guide, before, after})
            before.write_bytes(reply(ID))
            run = subprocess.run(cmd, input=reply(ID), capture_output=True, timeout=10)
            self.assertEqual(run.returncode, 2, run.stderr)
            self.assertEqual(json.loads(run.stdout)['transition'], 'already_exact')
            before.write_bytes(b'550 denied\n')
            run = subprocess.run(cmd, input=reply(ID), capture_output=True, timeout=10)
            self.assertEqual(run.returncode, 1)
            self.assertFalse(run.stdout)
            self.assertNotIn(b'denied', run.stderr)

    def test_provider(self):
        for url in ['http://example.org/a', 'https://user:pass@example.org/',
                    'https://example.org:8080/a', 'https://example.org/a#token']:
            with self.assertRaises(ValueError):
                extepg.provider_request(url)
        with patch.object(extepg.socket, 'getaddrinfo', return_value=[
                (2, 1, 6, '', ('127.0.0.1', 443))]):
            with self.assertRaises(ValueError):
                extepg.download('https://example.org/a')
        with patch.object(extepg, 'ProviderConnection') as conn:
            response = conn.return_value.getresponse.return_value
            response.status = 200
            response.getheader.side_effect = lambda name, default=None: default
            response.read.return_value = gzip.compress(GUIDE)
            self.assertEqual(extepg.download('https://example.org/x?key=test'), GUIDE)
            conn.return_value.request.assert_called_once_with('GET', '/x?key=test',
                                                              headers={'Accept-Encoding': 'gzip'})
            response.status = 302
            with self.assertRaises(ValueError):
                extepg.download('https://example.org/a')
            response.status = 200
            with patch.object(extepg, 'LIMIT', len(GUIDE)-1):
                with self.assertRaises(ValueError):
                    extepg.download('https://example.org/a')

    def test_selection(self):
        mapping, xml = extepg.plan(GUIDE, {ID: 'One.de'}, {}, -60)
        self.assertEqual(mapping, {ID: 'One.de'})
        self.assertIn(b'20261024234500 +0000', xml)
        self.assertIn(b'20261025001500 +0000', xml)
        self.assertNotIn(b'Other', xml)
        self.assertFalse(extepg.plan(GUIDE, {ID: ''}, {}, 0)[0])
        self.assertTrue(extepg.plan(GUIDE, {ID: ''}, mapping, 0)[0])
        duplicate = GUIDE.replace(b'<tv>', b'<tv><channel id="One.de"/>')
        self.assertFalse(extepg.plan(duplicate, mapping, {}, 0)[0])
        for bad in [b'<!DOCTYPE tv>' + GUIDE, GUIDE.replace(b'+0200', b'-0300'),
                    GUIDE.replace(b'programme ', b'ignored ').replace(b'/programme', b'/ignored')]:
            with self.assertRaises(ValueError):
                extepg.plan(bad, mapping, {}, 0)

    def test_catalog_mapping_preview(self):
        other = 'I-1-10002-1'
        different = GUIDE.replace(b'</tv>', b'<programme channel="Other" start="20261025024500 +0200" stop="20261025021500 +0100"><title>Two</title></programme></tv>')
        rows = extepg.mapping_preview(different, {ID:'One.de', other:''}, {}, 0,
                                     {ID:'Other', other:'One.de'})
        self.assertEqual(rows[0]['currentId'], 'One.de')
        self.assertEqual(rows[0]['catalogState'], 'suggested')
        self.assertTrue(rows[0]['conflict'])
        self.assertEqual(rows[1]['currentId'], None)
        self.assertEqual(rows[1]['catalogState'], 'suggested')
        rows = extepg.mapping_preview(different, {ID:'One.de'}, {ID:'Other'}, 0, {ID:'One.de'})
        self.assertEqual(rows[0]['currentOrigin'], 'manual')
        self.assertEqual(rows[0]['currentId'], 'Other')
        self.assertTrue(rows[0]['conflict'])
        for key, data, expected in [
            ('Missing.de', GUIDE, 'missing'),
            ('One.de@HD', GUIDE, 'missing'),  # never the channel without the feed
            ('One.de@HD@SD', GUIDE, 'unsupported-id'),
            ('Other', GUIDE, 'incomplete'),
            ('One.de', GUIDE.replace(b'+0200', b'-0300'), 'invalid-programme'),
            ('One.de', GUIDE.replace(b'<tv>', b'<tv><channel id="One.de"/>'), 'ambiguous'),
        ]:
            row = extepg.mapping_preview(data, {ID:''}, {}, 0, {ID:key})[0]
            self.assertEqual(row['catalogState'], expected)
            self.assertIsNone(row['currentId'])
        self.assertEqual(extepg.mapping_preview(GUIDE, {ID:'One.de'}, {}, 0,
                                                {ID:'One.de'})[0]['catalogState'], 'confirmed')

    def test_exact_regional_feed_ids(self):
        ids = ['WDR.de@Koln', 'WDR.de@Aachen', 'WDR.de']
        data = ('<tv>' + ''.join(
            f'<channel id="{key}"><display-name>WDR</display-name></channel>' for key in ids)
            + ''.join(f'<programme channel="{key}" start="20990101120000 +0100" '
                      f'stop="20990101130000 +0100"><title>{key}</title></programme>' for key in ids)
            + '</tv>').encode()
        one, two, three = (f'I-1-1000{n}-1' for n in (1, 2, 3))
        mapping, body = extepg.plan(data, {one: 'WDR.de@Koln', two: '', three: 'WDR.de'},
                                    {two: 'WDR.de@Aachen'}, 0)
        self.assertEqual(mapping, {one: 'WDR.de@Koln', two: 'WDR.de@Aachen', three: 'WDR.de'})
        # A missing feed never falls back to the channel or a sibling, and back.
        only = data.replace(b'WDR.de@Koln', b'WDR.de@Bonn')
        for wanted in ('WDR.de@Koln', 'WDR.de@koln'):
            self.assertEqual(extepg.plan(only, {one: wanted}, {}, 0)[0], {})
            with self.assertRaises(ValueError):
                extepg.plan(only, {one: ''}, {one: wanted}, 0)
        self.assertEqual(extepg.plan(data.replace(b'"WDR.de"', b'"Other"'),
                                     {three: 'WDR.de'}, {}, 0)[0], {})
        for bad in ('@Koln', 'WDR.de@', 'a@b@c', 'WDR.de@-x', 'a:b@c', 'a@b c', 'a@' + 'b' * 127):
            self.assertIsNone(extepg.re.fullmatch(extepg.XMLTV_ID, bad), bad)
        # ExtEPG: the server's channelmap pattern keeps the whole ID.
        lines = extepg.ExtEpgPublication(1, 'a' * 32, mapping, body).fragment.split('\n')
        pattern = extepg.re.compile(r'^(.*?):(.*?):(\d{1,9})\s*=\s*(.*?)\s*$')
        parsed = [pattern.match(line).group(2, 4) for line in lines if not line.startswith('vdr:')]
        self.assertEqual(sorted(parsed), sorted((key, native) for native, key in mapping.items()))
        self.assertIn(b'channel="WDR.de@Aachen"', body)
        # epgd: one distinct external ID per feed, and no "@" in its map.
        fragment = extepg.project_epgd('local', 'a' * 32, mapping, body,
                                       dict.fromkeys(mapping, 1))[1]
        self.assertNotIn('@', fragment)
        self.assertEqual(len({line.split(':')[1] for line in fragment.split('\n')}), 3)
        rows = extepg.mapping_preview(data, {one: 'WDR.de@Koln', two: 'a@b@c'}, {}, 0,
                                      {one: 'WDR.de@Koln', two: 'WDR.de@Bonn'})
        self.assertEqual([(r['currentState'], r['currentId'], r['catalogState']) for r in rows],
                         [('valid', 'WDR.de@Koln', 'confirmed'), ('unsupported-id', None, 'missing')])

    def test_dvb_mapping_preview(self):
        sat, cable, terrestrial = 'S19.2E-1-1019-10301', 'C-1-2-3', 'T-1-2-3-4'
        ids = [sat, cable, terrestrial, ID]
        def inventory(items=ids, backend='local'):
            return dict(items=[dict(backendId=backend, channelId=native,
                                    channelNumber=i+1, name='Identical name') for i, native in enumerate(items)],
                        page=dict(limit=max(1,len(items)), nextCursor=None, hasMore=False),
                        meta=dict(partial=False,sources=[dict(backendId=backend,state='ok')]),
                        links=dict(self='/api/v1/channels?backendId='+backend+'&view=catalog',next=None))
        def encode(data):
            return json.dumps(data).encode()
        snapshot = encode(inventory())
        verified = extepg.dvb_inventory(snapshot, 'local')
        self.assertEqual(verified, {sat,cable,terrestrial})
        guide = GUIDE.replace(b'One.de', b'One.de@HD')
        owner = (f'vdr:0:0 = {sat}\nxmltv:One.de@HD:2 = {sat}\n'
                 f'tvm:99:1 = {sat}\nxmltv:One.de@HD:1 = {cable},{terrestrial}\n'
                 f'xmltv:Other:1 = {terrestrial}\n').encode()
        result = extepg.dvb_mapping_preview(guide, verified, 'local',
            [sat,cable,terrestrial], {sat:'One.de@HD', cable:'One.de'}, -60, owner)
        self.assertEqual(result['publication'], 'not_available')
        self.assertEqual(result['inventory'], 'exported_snapshot')
        one, two, three = result['rows']
        self.assertEqual((one['requestedId'],one['requestedState'],one['ownerCandidateState']),
                         ('One.de@HD','valid','matches-request'))
        self.assertEqual((one['ownerMap'],one['externalRows']),('external_present',2))
        self.assertEqual((two['requestedState'],two['ownerCandidateState']),('missing','available'))
        self.assertEqual((three['requestedState'],three['ownerCandidateId'],three['externalRows']),
                         ('none',None,2))
        self.assertNotIn('99', json.dumps(result))  # no foreign mapping keys
        for altered, state in (
            (guide.replace(b'<tv>', b'<tv><channel id="One.de@HD"/>'), 'ambiguous'),
            (guide.replace(b'<programme ', b'<ignored ').replace(b'</programme>', b'</ignored>'), 'incomplete'),
            (guide.replace(b'+0200', b'-0300'), 'invalid-programme'),
        ):
            row = extepg.dvb_mapping_preview(altered, verified, 'local',
                [sat], {sat:'One.de@HD'}, 0, owner)['rows'][0]
            self.assertEqual((row['requestedId'],row['requestedState']),(None,state))
        duplicate_owner = extepg.dvb_mapping_preview(guide, verified, 'local', [sat],
            {}, 0, f'xmltv:One.de@HD:1 = {sat},{sat}'.encode())['rows'][0]
        self.assertEqual((duplicate_owner['ownerCandidateId'],duplicate_owner['externalRows']),(None,2))
        bare = extepg.dvb_mapping_preview(guide, verified, 'local', [sat], {}, 0)['rows'][0]
        self.assertEqual((bare['ownerMap'],bare['requestedState']),('not_checked','none'))
        for target in (ID, 'C-9-9-9'):
            with self.assertRaises(ValueError):
                extepg.dvb_mapping_preview(guide, verified, 'local', [target], {}, 0)
        for mutation in ('partial','foreign','duplicate','paged','wrong_link'):
            value = inventory()
            if mutation == 'partial': value['meta']['partial'] = True
            if mutation == 'foreign': value['items'][0]['backendId'] = 'another'
            if mutation == 'duplicate': value['items'][1]['channelId'] = sat
            if mutation == 'paged': value['page']['hasMore'] = True
            if mutation == 'wrong_link': value['links']['self'] = '/api/v1/channels?backendId=local&limit=4'
            with self.assertRaises(ValueError, msg=mutation):
                extepg.dvb_inventory(encode(value),'local')
        with self.assertRaises(ValueError):
            extepg.dvb_inventory(snapshot,'another')
        # CLI exercises bounded gzip input, exact regional ID, owner hints and
        # absence of any database, checkpoint, map, or programme mutation.
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            catalog, xml, channelmap = (root/name for name in ('catalog.json','guide.xml.gz','channelmap.conf'))
            catalog.write_bytes(snapshot)
            xml.write_bytes(gzip.compress(guide))
            channelmap.write_bytes(owner)
            before = {p.name:p.read_bytes() for p in root.iterdir()}
            cmd = [sys.executable,'-I','-B',str(Path(extepg.__file__)), '--dvb-mapping-preview',
                   '--backend','local','--inventory',str(catalog),'--xmltv',str(xml),
                   '--epgd-map',str(channelmap),'--map',sat+'=One.de@HD','--native-id',cable]
            completed = subprocess.run(cmd, capture_output=True, check=True)
            rows = json.loads(completed.stdout)['rows']
            self.assertEqual({row['nativeId'] for row in rows},{sat,cable})
            for invalid in (['--map',ID+'=One.de@HD'], ['--publish','approval'],
                            ['--map',sat+'=One.de'], ['--native-id','C-9-9-9']):
                failed = subprocess.run(cmd+invalid,capture_output=True)
                self.assertNotEqual(failed.returncode,0)
                self.assertFalse(failed.stdout)
            self.assertEqual({p.name:p.read_bytes() for p in root.iterdir()},before)

    def test_dvb_manifest_owner_handoff(self):
        sat, cable = 'S19.2E-1-2-3-4', 'C-1-2-3'
        mapping = {sat:'One.de', cable:'One.de'}
        def snapshot(ids=(sat,cable), backend='local'):
            return json.dumps(dict(
                items=[dict(backendId=backend,channelId=n) for n in ids],
                page=dict(limit=max(1,len(ids)),hasMore=False,nextCursor=None),
                meta=dict(partial=False,sources=[dict(backendId=backend,state='ok')]),
                links=dict(self='/api/v1/channels?backendId='+backend+'&view=catalog',next=None))).encode()
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            catalog, xml, saved, owner = (root/name for name in
                ('catalog.json','guide.xml.gz','mapping.json','channelmap.conf'))
            catalog.write_bytes(snapshot())
            xml.write_bytes(gzip.compress(GUIDE))
            cli = [sys.executable,'-I','-B',str(Path(extepg.__file__))]
            common = ['--inventory',str(catalog),'--xmltv',str(xml)]
            def run(args):
                return subprocess.run(cli+args+common,capture_output=True)
            export = ['--dvb-mapping-export','--backend','local','--source',SOURCE,
                      '--target','epgd','--map',sat+'=One.de','--map',cable+'=One.de',
                      '--priority',sat+'=2','--priority',cable+'=3','--minutes','60']
            result = run(export)
            self.assertEqual(result.returncode,0,result.stderr)
            manifest = json.loads(result.stdout)
            self.assertEqual(manifest['mapping'],mapping)
            saved.write_bytes(result.stdout)
            preview = ['--dvb-owner-preview','--mapping-file',str(saved)]
            external = extepg.epgd_external_id('local','dvb:'+SOURCE,'One.de')
            self.assertNotEqual(external,extepg.epgd_external_id('local',SOURCE,'One.de'))
            owner.write_text(f'vdr:0:0 = {sat}\nxmltv:{external}:2 = {sat}\n'
                             f'tvm:99:1 = {cable}\n')
            before = {p.name:p.read_bytes() for p in root.iterdir()}
            proposal = run(preview+['--epgd-map',str(owner)])
            self.assertEqual(proposal.returncode,0,proposal.stderr)
            evidence = json.loads(proposal.stdout)
            self.assertEqual(evidence['publication'],'proposal_only')
            self.assertEqual(evidence['ownerMap'],dict(existingExternalTargets=sorted(mapping),
                                                       generatedIdRows=1))
            self.assertEqual(evidence['fragment'],f'xmltv:{external}:2 = {sat}\nxmltv:{external}:3 = {cable}')
            body = evidence['xmltv'].encode()
            self.assertEqual(evidence['xmlSha256'],hashlib.sha256(body).hexdigest())
            self.assertIn(b'20261025014500 +0000',body)
            self.assertIn(external.encode(),body)
            self.assertNotIn(b'Other',body)
            self.assertEqual({p.name:p.read_bytes() for p in root.iterdir()},before)
            absent = json.loads(run(preview).stdout)
            self.assertIsNone(absent['ownerMap'])
            self.assertEqual(absent['manifestSha256'],evidence['manifestSha256'])
            # Explicit alternative backend produces its own proposal, never
            # EIT lines or a silent backend switch.
            ext = extepg.dvb_manifest('local',SOURCE,'extepg',mapping,60,{sat:2,cable:1})
            saved.write_text(json.dumps(ext))
            alternative = json.loads(run(preview).stdout)
            self.assertEqual(alternative['source'],'dvb-'+SOURCE)
            self.assertEqual(alternative['fragment'],
                             f'dvb-{SOURCE}:One.de:2 = {sat}\ndvb-{SOURCE}:One.de:1 = {cable}')
            self.assertNotIn('vdr:0:0',alternative['fragment'])
            self.assertIn('One.de',alternative['xmltv'])
            self.assertNotEqual(alternative['manifestSha256'],evidence['manifestSha256'])
            self.assertNotEqual(run(preview+['--epgd-map',str(owner)]).returncode,0)
            for changed in (snapshot((sat,)),snapshot(backend='other'),snapshot((sat,sat))):
                catalog.write_bytes(changed)
                failure = run(preview)
                self.assertNotEqual(failure.returncode,0)
                self.assertFalse(failure.stdout)
            catalog.write_bytes(snapshot())
            for value in (dict(ext,version=True),dict(ext,priorities={sat:2}),
                          dict(ext,mapping={ID:'One.de'},priorities={ID:1}),
                          dict(ext,source='https://invalid'),dict(ext,minutes=1441),
                          dict(ext,priorities={sat:True,cable:2})):
                saved.write_text(json.dumps(value))
                failure = run(preview)
                self.assertNotEqual(failure.returncode,0)
                self.assertFalse(failure.stdout)
            saved.write_text(json.dumps(ext).replace('"version": 1','"version": 1, "version": 1'))
            self.assertNotEqual(run(preview).returncode,0)
            saved.write_text(json.dumps(ext))
            xml.write_bytes(gzip.compress(GUIDE.replace(b'One.de',b'Regional')))
            self.assertNotEqual(run(preview).returncode,0)
            self.assertNotEqual(run(export).returncode,0)
            xml.write_bytes(gzip.compress(GUIDE))
            self.assertNotEqual(run(export+['--map',sat+'=One.de']).returncode,0)
            self.assertNotEqual(run(export+['--publish','approval']).returncode,0)
            self.assertEqual(owner.read_bytes(),before[owner.name])

    def test_dvb_extepg_loopback_import(self):
        requests = []
        response = [200]

        class Owner(http.server.BaseHTTPRequestHandler):
            def log_message(self, *_):
                pass

            def do_POST(self):
                requests.append((self.path, self.headers['Content-Type'],
                                 self.rfile.read(int(self.headers['Content-Length']))))
                self.send_response(response[0])
                self.end_headers()

        sat, cable = 'S19.2E-1-2-3-4', 'C-1-2-3'
        mapping = {sat:'One.de@HD', cable:'One.de@HD'}
        manifest = extepg.dvb_manifest('local',SOURCE,'extepg',mapping,60,{sat:2,cable:1})
        src = 'dvb-'+SOURCE
        foreign = (f'// owner export\nvdr:0:0 = {sat}\nweb.magentatv.de:123:1 = {sat}\n'
                   f'xmltv:Other:4 = {cable}\niptv-{SOURCE}:Other:1 = {ID}\n').encode()
        with tempfile.TemporaryDirectory() as tmp, http.server.HTTPServer(('127.0.0.1',0),Owner) as server:
            worker = threading.Thread(target=server.serve_forever,daemon=True)
            worker.start()
            self.addCleanup(worker.join,2)
            try:
                root = Path(tmp)
                database = root / 'suite.db'
                database.touch()
                private_root = root / 'secrets' / 'iptv'
                private_root.mkdir(parents=True, mode=0o700)
                checkpoint = private_root / ('dvb-'+SOURCE+'.guide-state')
                inventory, xml, saved, owner = (root/name for name in
                    ('catalog.json','guide.xml.gz','mapping.json','channelmap.conf'))
                inventory.write_text(json.dumps(dict(
                    items=[dict(backendId='local',channelId=n) for n in mapping],
                    page=dict(limit=len(mapping),hasMore=False,nextCursor=None),
                    meta=dict(partial=False,sources=[dict(backendId='local',state='ok')]),
                    links=dict(self='/api/v1/channels?backendId=local&view=catalog',next=None))))
                original_inventory = inventory.read_bytes()
                guide = GUIDE.replace(b'One.de',b'One.de@HD')
                xml.write_bytes(gzip.compress(guide))
                saved.write_text(json.dumps(manifest))
                owner.write_bytes(foreign)
                cli = [sys.executable,'-I','-B',str(Path(extepg.__file__))]
                common = ['--mapping-file',str(saved),'--inventory',str(inventory),'--xmltv',str(xml),
                          '--extepg-map',str(owner),'--port',str(server.server_port),'--database',str(database)]
                def run(action, extra=()):
                    return subprocess.run(cli+[action]+common+list(extra),capture_output=True,timeout=10)
                def preview():
                    result=run('--dvb-owner-preview')
                    self.assertEqual(result.returncode,0,result.stderr)
                    return json.loads(result.stdout)
                def publish(digest, extra=()):
                    return run('--dvb-extepg-publish',['--approval',digest,*extra])
                before={p.name:p.read_bytes() for p in root.iterdir() if p.is_file()}
                proposal=preview()
                self.assertEqual(proposal['publication'],'proposal_only')
                handoff=proposal['extepgHandoff']
                self.assertEqual(handoff['mapping'],'unmapped_in_export')
                self.assertEqual((handoff['matched'],handoff['total']),(0,2))
                self.assertFalse(requests)
                digest=handoff['publicationDigest']
                self.assertNotEqual(publish('0'*64).returncode,0)
                self.assertNotEqual(publish(digest,['--port','1']).returncode,0)
                self.assertFalse(requests)
                result=publish(digest)
                self.assertEqual(result.returncode,0,result.stderr)
                self.assertEqual(json.loads(result.stdout),dict(backend='local',target='extepg',source=src,
                    publication='accepted',mapping='unmapped_in_export',nativeImport='not_verified'))
                self.assertEqual(requests,[('/extepg/insertxmltvepg?src='+src,
                    'application/xml; charset=utf-8',proposal['xmltv'].encode())])
                self.assertNotIn(b'Other',requests[0][2])
                self.assertEqual({p.name:p.read_bytes() for p in root.iterdir() if p.is_file()},before)
                self.assertEqual(json.loads(checkpoint.read_text())['backend'],'extepg')
                self.assertFalse(json.loads(checkpoint.read_text())['pending'])
                # The native owner may now map the source's channels via
                # its own UI. A new export verifies only that snapshot.
                row1=f'{src}:One.de@HD:2 = {sat}\n'.encode()
                row2=f'{src}:One.de@HD:1 = {cable}\n'.encode()
                owner.write_bytes(foreign+row1)
                partial=preview()['extepgHandoff']
                self.assertEqual(partial['mapping'],'partial_in_export')
                self.assertNotEqual(partial['publicationDigest'],digest)
                self.assertNotEqual(publish(digest).returncode,0)
                owner.write_bytes(foreign+row1+row2)
                complete=preview()['extepgHandoff']
                self.assertEqual(complete['mapping'],'complete_in_export')
                self.assertEqual(complete['matched'],2)
                self.assertEqual(len(requests),1)
                # Source-specific unexpected rows would risk replacing data
                # used by another mapping. Duplicate rows are also conflicts.
                for extra in (row1,f'{src}:Other:2 = {sat}\n'.encode(),
                              f'{src}:One.de@HD:2 = C-9-9-9\n'.encode()):
                    owner.write_bytes(foreign+row1+row2+extra)
                    evidence=preview()['extepgHandoff']
                    self.assertEqual(evidence['mapping'],'conflict')
                    self.assertIsNone(evidence['publicationDigest'])
                    self.assertNotEqual(publish(complete['publicationDigest']).returncode,0)
                    self.assertEqual(len(requests),1)
                owner.write_bytes(foreign+row1+row2)
                # Digest binds guide, manifest, current inventory and port.
                for path, changed in ((xml,gzip.compress(guide.replace(b'News',b'New News'))),
                        (saved,json.dumps(dict(manifest,minutes=30)).encode()),
                        (inventory,original_inventory+b'\n')):
                    original=path.read_bytes()
                    path.write_bytes(changed)
                    self.assertNotEqual(publish(complete['publicationDigest']).returncode,0)
                    path.write_bytes(original)
                saved.write_text(json.dumps(dict(manifest,target='epgd')))
                self.assertNotEqual(publish(complete['publicationDigest']).returncode,0)
                saved.write_text(json.dumps(manifest))
                self.assertEqual(len(requests),1)
                # Failure does not claim successful acceptance, and no
                # automatic retry takes place or changes native files.
                response[0]=500
                result=publish(complete['publicationDigest'])
                self.assertNotEqual(result.returncode,0)
                self.assertFalse(result.stdout)
                self.assertEqual(len(requests),2)
                self.assertEqual(owner.read_bytes(),foreign+row1+row2)
                self.assertTrue(json.loads(checkpoint.read_text())['pending'])
                response[0]=200
                self.assertNotEqual(publish(complete['publicationDigest']).returncode,0)
                self.assertEqual(publish(preview()['extepgHandoff']['publicationDigest']).returncode,0)
                self.assertEqual(len(requests),3)

                # Contract-level two-way switch through both actual paths.
                epgd_manifest, epgd_xml, epgd_fragment, epgd_map = (root/name for name in
                    ('epgd.json','epgd.xml','rows.conf','epgd-map.conf'))
                epgd_manifest.write_text(json.dumps(dict(manifest,target='epgd')))
                epgd_xml.touch()
                epgd_fragment.touch()
                epgd_map.write_text(f'vdr:000:0:0 = {sat}\n')
                epgd_args=['--database',str(database),'--mapping-file',str(epgd_manifest),
                           '--epgd-xml',str(epgd_xml),'--epgd-fragment',str(epgd_fragment),
                           '--epgd-map',str(epgd_map)]
                def epgd(action, extra=()):
                    return subprocess.run(cli+['--dvb-epgd-'+action]+epgd_args+
                        ([] if action=='remove' else ['--xmltv',str(xml),'--inventory',str(inventory)])+
                        list(extra),capture_output=True,timeout=10)
                def ext_remove(extra=()):
                    return subprocess.run(cli+['--dvb-extepg-remove','--database',str(database),
                        '--mapping-file',str(saved),'--extepg-map',str(owner),
                        '--port',str(server.server_port)]+list(extra),capture_output=True,timeout=10)
                self.assertNotEqual(epgd('preview').returncode,0)
                self.assertNotEqual(epgd('publish',['--approval','0'*64]).returncode,0)
                self.assertNotEqual(ext_remove(['--port','1']).returncode,0)
                self.assertEqual(json.loads(ext_remove().stdout)['publication'],'owner_pending')
                self.assertTrue(checkpoint.exists())
                self.assertNotEqual(epgd('preview').returncode,0)
                # The native ExtEPG user withdraws mappings; only the exported
                # evidence is observed, not a deletion of imported events.
                owner.write_bytes(foreign)
                self.assertEqual(json.loads(ext_remove().stdout)['publication'],'withdrawn_in_export')
                self.assertFalse(checkpoint.exists())
                ep=epgd('preview')
                self.assertEqual(ep.returncode,0,ep.stderr)
                ep_digest=json.loads(ep.stdout)['publicationDigest']
                pending=epgd('publish',['--approval',ep_digest])
                self.assertEqual(pending.returncode,0,pending.stderr)
                self.assertEqual(json.loads(pending.stdout)['publication'],'owner_pending')
                self.assertEqual(json.loads(checkpoint.read_text())['backend'],'epgd')
                self.assertNotEqual(run('--dvb-owner-preview').returncode,0)
                self.assertNotEqual(publish(digest).returncode,0)
                # Simulate the existing native epgd owner applying its fragment.
                native_map=epgd_map.read_bytes()
                epgd_map.write_bytes(native_map+b'\n'.join(epgd_fragment.read_bytes().splitlines()[1:])+b'\n')
                confirmed=epgd('preview')
                self.assertEqual(confirmed.returncode,0,confirmed.stderr)
                self.assertEqual(json.loads(epgd('publish',['--approval',
                    json.loads(confirmed.stdout)['publicationDigest']]).stdout)['publication'],'published')
                self.assertIn(b'News',epgd_xml.read_bytes())
                withdrawal=epgd('remove')
                self.assertEqual(withdrawal.returncode,0,withdrawal.stderr)
                self.assertEqual(json.loads(withdrawal.stdout)['publication'],'owner_pending')
                self.assertTrue(checkpoint.exists())
                self.assertNotEqual(run('--dvb-owner-preview').returncode,0)
                epgd_map.write_bytes(native_map)
                self.assertEqual(json.loads(epgd('remove').stdout)['publication'],'withdrawn')
                self.assertFalse(checkpoint.exists())
                self.assertNotIn(b'News',epgd_xml.read_bytes())
                self.assertEqual(publish(preview()['extepgHandoff']['publicationDigest']).returncode,0)
                self.assertEqual(len(requests),4)
            finally:
                server.shutdown()

    def test_local_gzip_bounds(self):
        self.assertEqual(extepg.decode_guide(gzip.compress(GUIDE)), GUIDE)
        self.assertEqual(extepg.decode_guide(GUIDE), GUIDE)
        with patch.object(extepg, 'LIMIT', len(GUIDE)-1):
            with self.assertRaises(ValueError):
                extepg.decode_guide(gzip.compress(GUIDE))
        with self.assertRaises(EOFError):
            extepg.decode_guide(gzip.compress(GUIDE)[:-5])

    def test_publication_compatibility(self):
        # The old inline serialization is a wire/checkpoint contract, not
        # merely an implementation detail of the new adapter.
        mapping = {ID: 'One.de', 'I-1-10002-1': 'Other'}
        body = b'<tv/>'
        fragment = (f'vdr:0:0 = {ID}\niptv-{SOURCE}:One.de:1 = {ID}\n'
                    f'vdr:0:0 = I-1-10002-1\niptv-{SOURCE}:Other:1 = I-1-10002-1')
        publication = extepg.ExtEpgPublication(8080, SOURCE, mapping, body)
        self.assertEqual(publication.fragment, fragment)
        expected = hashlib.sha256(f'8080/{GEN}/1/2/3/provider/{fragment}\n'.encode() + body).hexdigest()
        self.assertEqual(publication.preview_digest(GEN, 1, 2, 3, 'provider'), expected)
        expected_scope = hashlib.sha256(f'local/8080/1/2/-60/{fragment}'.encode()).hexdigest()
        self.assertEqual(publication.scope_digest('local', 1, 2, -60), expected_scope)
        # A different endpoint or mapping must not reuse the previous approval.
        for other in (extepg.ExtEpgPublication(8081, SOURCE, mapping, body),
                      extepg.ExtEpgPublication(8080, 'c' * 32, mapping, body),
                      extepg.ExtEpgPublication(8080, SOURCE, {ID: 'Other'}, body)):
            self.assertNotEqual(other.preview_digest(GEN, 1, 2, 3, 'provider'), expected)
            self.assertNotEqual(other.scope_digest('local', 1, 2, -60), expected_scope)
        with patch.object(extepg, 'send') as send:
            self.assertEqual(publication.publish(), 'Extepg hat die XMLTV-Anfrage angenommen.')
            send.assert_called_once_with(8080, 'iptv-' + SOURCE, body)

    def test_epgd_daylight_saving_and_day_change(self):
        # Claude's independent UTC conversion regression, retained from
        # iptv6.patch without integrating its live filesystem writer.
        for start, stop, expected in [
                ('20260329013000 +0100', '20260329033000 +0200', ('20260329003000', '20260329013000')),
                ('20261025023000 +0200', '20261025023000 +0100', ('20261025003000', '20261025013000')),
                ('20261231233000 +0100', '20270101003000 +0100', ('20261231223000', '20261231233000'))]:
            data = (f'<tv><channel id="One.de"><display-name>One</display-name></channel>'
                    f'<programme channel="One.de" start="{start}" stop="{stop}">'
                    '<title>News</title></programme></tv>').encode()
            mapping, body = extepg.plan(data, {ID: 'One.de'}, {}, 0)
            projected, _ = extepg.project_epgd('local', SOURCE, mapping, body, {ID: 1})
            event = extepg.ET.fromstring(projected).find('programme')
            self.assertEqual((event.get('start'), event.get('stop')),
                             tuple(value + ' +0000' for value in expected))

    def test_epgd_projection(self):
        mapping, body = extepg.plan(GUIDE, {ID: 'One.de'}, {}, -60)
        first = extepg.project_epgd('local', SOURCE, mapping, body, {ID: 1})
        external = extepg.epgd_external_id('local', SOURCE, 'One.de')
        self.assertRegex(external, r'^s[a-z2-7]{9}$')
        self.assertEqual(first[1], f'xmltv:{external}:1 = {ID}')
        result = extepg.ET.fromstring(first[0])
        self.assertEqual(result.find('channel').get('id'), external)
        event = result.find('programme')
        self.assertEqual(event.get('channel'), external)
        self.assertEqual(event.get('start'), '20261024234500 +0000')
        self.assertEqual(event.findtext('title'), 'News')
        self.assertEqual(extepg.project_epgd('local', SOURCE, mapping, body, {ID: 1}), first)
        other = 'I-1-10002-1'
        second = extepg.project_epgd('local', 'c' * 32, {other: 'One.de'}, body, {other: 2})
        self.assertNotEqual(first[1].split(':')[1], second[1].split(':')[1])
        self.assertNotEqual(external, extepg.epgd_external_id('remote', SOURCE, 'One.de'))
        # Two native IDs intentionally mapped to the same external station.
        same = extepg.project_epgd('local', SOURCE, {ID: 'One.de', other: 'One.de'},
                                  body, {ID: 1, other: 1})
        self.assertEqual(same[1], f'xmltv:{external}:1 = {ID},{other}')
        foreign = b'<tv generator-info-name="Foreign"><!--manual--><channel id="foreign"><display-name>Original</display-name></channel><programme channel="foreign"><title>Keep</title></programme></tv>'
        combined, fragment = extepg.combine_epgd([first, second], foreign, ['reserved'])
        self.assertIn(b'<!--manual-->', combined)
        root = extepg.ET.fromstring(combined)
        self.assertEqual(root.get('generator-info-name'), 'Foreign')
        self.assertEqual(len(root.findall('channel')), 3)
        self.assertEqual(len(root.findall('programme')), 3)
        self.assertEqual(root.find('programme[@channel="foreign"]').findtext('title'), 'Keep')
        self.assertEqual(fragment, first[1] + '\n' + second[1])
        self.assertEqual(extepg.combine_epgd([first, second], foreign, ['reserved']), (combined, fragment))
        # Never silently overwrite a foreign, reserved or colliding source ID.
        for projections, foreign_input, reserved in [
                ([first, first], None, []),
                ([first], None, [external.upper()]),
                ([first], foreign.replace(b'foreign', external.encode()), []),
                ([first, extepg.project_epgd('local', 'c' * 32, mapping, body, {ID: 2})], None, [])]:
            with self.assertRaises(ValueError):
                extepg.combine_epgd(projections, foreign_input, reserved)
        with patch.object(extepg, 'epgd_external_id', return_value=external):
            with self.assertRaises(ValueError):
                extepg.project_epgd('local', SOURCE, {ID: 'One.de', other: 'Other'},
                                    body, {ID: 1, other: 1})
        with patch.object(extepg, 'LIMIT', len(first[0])):
            with self.assertRaises(ValueError):
                extepg.combine_epgd([first, second])

    def test_epgd_update_plan(self):
        mapping, body = extepg.plan(GUIDE, {ID: 'One.de'}, {}, 0)
        first = extepg.project_epgd('local', SOURCE, mapping, body, {ID: 1})
        second = extepg.project_epgd('local', SOURCE, mapping, body, {ID: 2})
        foreign = b'<tv><channel id="foreign"><display-name>Other</display-name></channel></tv>'
        prefix = b'// manual notes\r\n' + f'vdr:0:0 = {ID}\r\n'.encode()
        suffix = b'xmltv:foreign:3:y = C-1-2-3 / retain VPS\r\n'
        original = prefix + suffix
        old_xml = foreign
        plan = extepg.prepare_epgd_update('owner-A', original, old_xml, foreign, [first])
        self.assertEqual(plan['map'], original + first[1].encode() + b'\n')
        self.assertEqual(plan['expected_map_sha256'], hashlib.sha256(original).hexdigest())
        self.assertEqual(plan['expected_xml_sha256'], hashlib.sha256(old_xml).hexdigest())
        self.assertTrue(plan['map_changed'] and plan['xml_changed'])
        self.assertFalse(plan['hash_reimport_required'])

        # An unchanged row stays exactly where the owner put it, including CRLF.
        applied = prefix + first[1].encode() + b'\r\n' + suffix
        same = extepg.prepare_epgd_update('owner-A', applied, plan['xml'], foreign,
                                        [first], previous_fragment=first[1])
        self.assertEqual(same['map'], applied)
        self.assertFalse(same['map_changed'] or same['xml_changed'] or same['hash_reimport_required'])
        change = extepg.prepare_epgd_update('owner-A', applied, plan['xml'], foreign,
                                          [second], previous_fragment=first[1])
        self.assertEqual(change['map'], original + second[1].encode() + b'\n')
        self.assertTrue(change['map_changed'] and change['hash_reimport_required'])
        self.assertFalse(change['xml_changed'])
        self.assertNotEqual(change['fingerprint'], same['fingerprint'])
        different_target = extepg.prepare_epgd_update('owner-B', applied, plan['xml'], foreign,
                                                     [second], previous_fragment=first[1])
        self.assertNotEqual(change['fingerprint'], different_target['fingerprint'])
        self.assertNotEqual(change['fingerprint'], extepg.prepare_epgd_update(
            'owner-A', applied + b'// new comment\n', plan['xml'], foreign,
            [second], previous_fragment=first[1])['fingerprint'])
        removed = extepg.prepare_epgd_update('owner-A', applied, plan['xml'], foreign,
                                            [], previous_fragment=first[1])
        self.assertEqual(removed['map'], original)

    def test_epgd_reconcile_readback(self):
        mapping, body = extepg.plan(GUIDE, {ID: 'One.de'}, {}, 0)
        first = extepg.project_epgd('local', SOURCE, mapping, body, {ID: 1})
        original = b'// manual notes\n'
        old_xml = b'<tv/>'
        plan = extepg.prepare_epgd_update('owner-A', original, old_xml, None, [first])

        def reconcile(candidate, actual_map, actual_xml):
            return extepg.reconcile_epgd_update(candidate, 'owner-A',
                                               candidate['fingerprint'],
                                               actual_map, actual_xml)

        for actual_map, actual_xml, state, map_state, xml_state in [
                (original, old_xml, 'not_applied', 'before', 'before'),
                (plan['map'], old_xml, 'map_only', 'after', 'before'),
                (original, plan['xml'], 'xml_only', 'before', 'after'),
                (plan['map'], plan['xml'], 'applied', 'after', 'after'),
                (plan['map'] + b'// foreign edit\n', plan['xml'], 'conflict', 'conflict', 'after'),
                (original, old_xml + b' ', 'conflict', 'before', 'conflict'),
                (None, plan['xml'], 'not_verified', 'not_verified', 'after'),
                (plan['map'], None, 'not_verified', 'after', 'not_verified'),
                (b'x' * ((4 << 20) + 1), plan['xml'], 'not_verified', 'not_verified', 'after'),
                (b'', None, 'conflict', 'conflict', 'not_verified')]:
            with self.subTest(state=state, map_state=map_state, xml_state=xml_state):
                report = reconcile(plan, actual_map, actual_xml)
                self.assertEqual((report['state'], report['map_state'], report['xml_state']),
                                 (state, map_state, xml_state))
                self.assertFalse(report['import_verified'])

        stable = extepg.prepare_epgd_update('owner-A', plan['map'], plan['xml'],
                                            None, [first], previous_fragment=first[1])
        self.assertEqual(reconcile(stable, plan['map'], plan['xml'])['state'], 'unchanged')
        second = extepg.project_epgd('local', SOURCE, mapping, body, {ID: 2})
        map_only = extepg.prepare_epgd_update('owner-A', plan['map'], plan['xml'],
                                              None, [second], previous_fragment=first[1])
        self.assertEqual(reconcile(map_only, plan['map'], plan['xml'])['state'], 'not_applied')
        self.assertEqual(reconcile(map_only, map_only['map'], plan['xml'])['state'], 'applied')
        xml_only = extepg.prepare_epgd_update('owner-A', plan['map'], old_xml,
                                              None, [first], previous_fragment=first[1])
        self.assertEqual(reconcile(xml_only, plan['map'], old_xml)['state'], 'not_applied')
        self.assertEqual(reconcile(xml_only, plan['map'], xml_only['xml'])['state'], 'applied')

        for target, fingerprint, candidate in [
                ('owner-B', plan['fingerprint'], plan),
                ('owner-A', stable['fingerprint'], plan),
                ('owner-A', plan['fingerprint'], dict(plan, map=b'changed')),
                ('owner-A', plan['fingerprint'], dict(plan, expected_xml_sha256='0' * 64))]:
            with self.assertRaises(ValueError):
                extepg.reconcile_epgd_update(candidate, target, fingerprint, original, old_xml)

    def test_epgd_update_conflicts(self):
        mapping, body = extepg.plan(GUIDE, {ID: 'One.de'}, {}, 0)
        first = extepg.project_epgd('local', SOURCE, mapping, body, {ID: 1})
        row = first[1].encode()
        external = first[1].split(':')[1]
        for foreign_map, previous in [
                # No inferred ownership based on the generated ID prefix.
                (row + b'\n', ''),
                (f'xmltv:{external.upper()}:1 = C-1-2-3\n'.encode(), ''),
                (f'tvm:foreign:2 = {ID},C-1-2-3\n'.encode(), ''),
                # Owner's previously committed row missing, edited, or duplicated.
                (b'', first[1]),
                (row + b' / manual edit\n', first[1]),
                (row + b'\n' + row + b'\n', first[1]),
                (b'xmltv:other:9 = C-1-2-3\n', ''),
                (b'not a map line', ''),
                (b'xmltv:foreign:1 = C-1-2-3\n', 'xmltv:foreign:1 = C-1-2-3')]:
            with self.subTest(foreign_map=foreign_map, previous=previous):
                with self.assertRaises(ValueError):
                    extepg.prepare_epgd_update('owner-A', foreign_map, b'<tv/>', None,
                                              [first], previous_fragment=previous)

    def test_backend_discovery_http(self):
        requests = []
        replies = {}

        class Probe(http.server.BaseHTTPRequestHandler):
            def log_message(self, *args):
                pass

            def do_GET(self):
                requests.append(self.path)
                code, payload = replies[self.path]
                self.send_response(code)
                self.end_headers()
                self.wfile.write(payload)

        openapi = '/q/openapi?format=json'
        health = '/q/health/ready'
        spec = b'{"paths":{"/extepg/insertxmltvepg":{"post":{}}}}'
        with http.server.HTTPServer(('127.0.0.1', 0), Probe) as server:
            thread = threading.Thread(target=server.serve_forever, daemon=True)
            thread.start()
            try:
                port = server.server_port
                replies.update({openapi: (200, spec), health: (200, b'{"status":"UP"}')})
                self.assertEqual(extepg.probe_extepg(port)['state'], 'api_ready')
                self.assertEqual(requests, [openapi, health])
                replies[health] = (200, b'{"status":"DOWN"}')
                self.assertEqual(extepg.probe_extepg(port)['state'], 'api_not_ready')
                replies[health] = (404, b'')
                self.assertEqual(extepg.probe_extepg(port)['state'], 'api_detected')
                for reply in [(302, spec), (200, b'{"paths":{}}'),
                              (200, b'not JSON'), (200, b' ' * (512 << 10) + spec)]:
                    requests.clear()
                    replies[openapi] = reply
                    self.assertEqual(extepg.probe_extepg(port)['state'], 'not_verified')
                    self.assertEqual(requests, [openapi])
                replies.update({openapi: (200, spec), health: (200, b'{"status":"UP"}')})
                result = subprocess.run([sys.executable, '-I', '-B', extepg.__file__,
                                         '--discover-backends', '--port', str(port)],
                                        capture_output=True, text=True, timeout=10, check=True)
                report = json.loads(result.stdout)
                self.assertEqual(report['existingPublicationBackend'], 'extepg')
                self.assertFalse(report['automaticSwitch'])
                self.assertEqual(report['extepg']['state'], 'api_ready')
                self.assertFalse(report['extepg']['importVerified'])
                self.assertEqual(report['epgd']['publication'], 'owner_integration_required')
                self.assertFalse(report['epgd']['importVerified'])
                with tempfile.TemporaryDirectory() as tmp:
                    db = Path(tmp) / 'suite.db'
                    db.touch()
                    root = db.parent / 'secrets' / 'iptv'
                    root.mkdir(parents=True, mode=0o700)
                    source = 'a' * 32
                    extepg.save_state(root / (source + '.guide-state'),
                                      {'backend': 'epgd', 'pending': True, 'target': 'secret'})
                    scoped = subprocess.run([sys.executable, '-I', '-B', extepg.__file__,
                                             '--discover-backends', '--port', str(port),
                                             '--database', str(db), '--source', source],
                                            capture_output=True, text=True, timeout=10, check=True)
                    self.assertEqual(json.loads(scoped.stdout)['sourcePublication'], 'epgd_pending')
                    self.assertNotIn('secret', scoped.stdout)
                    self.assertNotIn(str(db), scoped.stdout)
            finally:
                server.shutdown()
                thread.join()

    def test_backend_discovery_epgd(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            self.assertEqual(extepg.probe_epgd(root)['state'], 'not_observed')
            instance = root / '123'
            instance.mkdir()
            (instance / 'comm').write_bytes(b'epgd\n')
            self.assertEqual(extepg.probe_epgd(root)['xmltvPlugin'], 'not_verified')
            self.assertEqual(extepg.probe_epgd(root)['state'], 'running_observed')
            maps = instance / 'maps'
            for data, expected in [
                    (b'1000-2000 r-xp 0 00:01 1 /usr/lib/libepgd-xmltv.so.1\n', 'observed'),
                    (b'1000-2000 r-xp 0 00:01 1 /usr/lib/libepgd-xmltv.so (deleted)\n', 'not_observed'),
                    (b'1000-2000 r--p 0 00:01 1 /usr/lib/libepgd-xmltv.so\n', 'not_observed'),
                    (b'1000-2000 r-xp 0 00:01 1 /usr/lib/not-libepgd-xmltv.so\n', 'not_observed')]:
                maps.write_bytes(data)
                result = extepg.probe_epgd(root)
                self.assertEqual(result['xmltvPlugin'], expected)
                self.assertEqual(result['publication'], 'owner_integration_required')
                self.assertFalse(result['importVerified'])
            second = root / '124'
            second.mkdir()
            (second / 'comm').write_bytes(b'epgd\n')
            self.assertEqual(extepg.probe_epgd(root)['state'], 'ambiguous')
            self.assertEqual(extepg.probe_epgd(root / 'missing')['state'], 'not_verified')
            with patch.object(extepg, 'probe_extepg', return_value={'state': 'not_verified'}):
                result = extepg.discover_backends(8080, root)
                self.assertEqual(result['existingPublicationBackend'], 'extepg')
                self.assertFalse(result['automaticSwitch'])

    def test_discovery_source_checkpoint(self):
        with tempfile.TemporaryDirectory() as tmp:
            db = Path(tmp) / 'suite.db'
            db.touch()
            root = db.parent / 'secrets' / 'iptv'
            root.mkdir(parents=True, mode=0o700)
            source = 'a' * 32
            path = root / (source + '.guide-state')
            self.assertEqual(extepg.discovery_source_publication(db, source), 'no_checkpoint')
            for state, expected in [
                    ({'scope': 'private', 'content': 'private'}, 'extepg_checkpoint'),
                    ({'scope': 'private', 'content': 'private', 'backend': 'epgd'}, 'epgd_checkpoint'),
                    ({'pending': True, 'backend': 'epgd'}, 'epgd_pending'),
                    ({'backend': 'unknown'}, 'not_verified')]:
                extepg.save_state(path, state)
                initial = path.read_bytes()
                self.assertEqual(extepg.discovery_source_publication(db, source), expected)
                self.assertEqual(path.read_bytes(), initial)
            path.unlink()
            path.symlink_to(db)
            self.assertEqual(extepg.discovery_source_publication(db, source), 'not_verified')


    def test_epgd_owner_inventory(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            config = root / 'epgd.conf'
            channelmap = root / 'channelmap.conf'
            guide = root / 'guide-private.xml'
            digest = root / 'guide-private.xml.hash'
            updater = root / 'epgd-channelmap-update'
            marker = root / 'executed'
            files = {config: (f'DbPass = private-password\n'
                              f'XMLTV.INput = {guide}\n'
                              f'# xmltv.input = /ignored\n'
                              f'xmltv.getdata = /private-hook --secret\n'
                              f'ChannelmapCount = 30\n').encode(),
                     channelmap: b'// manual notes\n',
                     guide: b'<tv/>', digest: b'do-not-delete',
                     updater: f'#!/bin/sh\ntouch {marker}\n'.encode()}
            for file, value in files.items():
                file.write_bytes(value)
            report = extepg.inspect_epgd_owner(root, updater)
            self.assertEqual(report['config'], 'observed')
            self.assertEqual(report['inputKind'], 'absolute_local')
            self.assertEqual(report['acquisitionHook'], 'configured')
            self.assertEqual(report['channelmapCount'], 30)
            self.assertEqual(report['inputFile']['state'], 'regular_observed')
            self.assertEqual(report['inputHash']['state'], 'regular_observed')
            self.assertEqual(report['mapFile']['state'], 'regular_observed')
            self.assertEqual(report['updater']['sha256'], hashlib.sha256(files[updater]).hexdigest())
            self.assertFalse(report['observedFileAlias'])
            self.assertFalse(report['importVerified'])
            self.assertEqual(report['publication'], 'owner_integration_required')
            output = subprocess.run([sys.executable, '-I', '-B', extepg.__file__,
                                     '--inspect-epgd-owner', '--config-dir', str(root),
                                     '--channelmap-updater', str(updater)],
                                    capture_output=True, text=True, check=True).stdout
            self.assertEqual(json.loads(output), report)
            for secret in ('private-password', 'private-hook', 'guide-private', str(root)):
                self.assertNotIn(secret, output)
            self.assertFalse(marker.exists())
            self.assertEqual({file: file.read_bytes() for file in files}, files)

            config.write_text('xmltv.input = https://example.test/guide?token=private-token\n')
            remote = extepg.inspect_epgd_owner(root)
            self.assertEqual(remote['inputKind'], 'remote')
            self.assertEqual(remote['inputHash']['state'], 'not_verified')
            self.assertNotIn('private-token', json.dumps(remote))
            self.assertEqual(remote['acquisitionHook'], 'not_configured_in_file')
            self.assertEqual(remote['updater']['state'], 'not_verified')

            config.write_text(f'xmltv.input = {channelmap}\n')
            self.assertTrue(extepg.inspect_epgd_owner(root)['observedFileAlias'])
            config.write_text('xmltv.input = relative.xml\n')
            self.assertEqual(extepg.inspect_epgd_owner(root)['inputKind'], 'unsupported_or_ambiguous')
            config.write_text('xmltv.input = /a\nXMLTV.INPUT = /b\n')
            self.assertEqual(extepg.inspect_epgd_owner(root)['config'], 'not_verified')
            config.write_text('xmltv.input /a\n')
            self.assertEqual(extepg.inspect_epgd_owner(root)['config'], 'not_verified')
            config.write_text('xmltv.input = /a\nChannelmapCount = unknown\n')
            self.assertEqual(extepg.inspect_epgd_owner(root)['channelmapCount'], 'not_verified')
            config.unlink()
            config.symlink_to(guide)
            self.assertEqual(extepg.inspect_epgd_owner(root)['config'], 'not_regular')
            config.unlink()
            config.write_text(f'xmltv.input = {guide}\n')
            guide.unlink()
            guide.symlink_to(channelmap)
            self.assertEqual(extepg.inspect_epgd_owner(root)['inputFile']['state'], 'not_regular')
            with self.assertRaises(ValueError):
                extepg.inspect_epgd_owner(Path('relative'))

    def test_coverage(self):
        old = {'x': [[0, 20], [30, 40]]}
        self.assertTrue(extepg.preserves(old, {'x': [[10, 20], [30, 50]]}, 10))
        self.assertFalse(extepg.preserves(old, {'x': [[10, 19], [30, 50]]}, 10))
        self.assertFalse(extepg.preserves(old, {'x': [[11, 40]]}, 10))
        self.assertFalse(extepg.preserves(old, {'x': [[10, 39]]}, 10))
        self.assertFalse(extepg.preserves(old, old, 40))

    def test_handoff(self):
        requests = []

        class Owner(http.server.BaseHTTPRequestHandler):
            def log_message(self, *args):
                pass

            def do_POST(self):
                requests.append((self.path, self.rfile.read(int(self.headers['Content-Length']))))
                self.send_response(204 if len(requests) <= 2 else 503)
                self.end_headers()

        with tempfile.TemporaryDirectory() as tmp, http.server.HTTPServer(('127.0.0.1', 0), Owner) as server:
            threading.Thread(target=server.serve_forever, daemon=True).start()
            self.addCleanup(server.shutdown)
            base = Path(tmp)
            db = sqlite3.connect(base / 'suite.db')
            db.executescript(f"""
                CREATE TABLE addon_activation_intents AS SELECT 'iptv' module_id,'local' backend_id,
                    1 desired_enabled,1 revision;
                CREATE TABLE iptv_guide AS SELECT 'local' backend_id,'{SOURCE}' source_id,
                    1 revision,1 version,'6|0|' settings;
                CREATE TABLE iptv_sources AS SELECT 'local' backend_id,'{SOURCE}' source_id,
                    '{GEN}' active_generation,1 revision,1 active_revision,'m3u-file' kind;
                CREATE TABLE iptv_catalog_entries AS SELECT 'local' backend_id,'{SOURCE}' source_id,
                    '{GEN}' generation,'e' entry_id,0 position,'live' kind,'One' name,'News' group_name;
                CREATE TABLE iptv_catalog_mapping (backend_id TEXT, source_id TEXT, name TEXT, grp TEXT, kind TEXT, hint_key TEXT, channel_id TEXT, feed_id TEXT, channel_name TEXT);
                CREATE TABLE iptv_native_binding AS SELECT 'local' backend,'{SOURCE}' source,
                    'e' entry,1 revision,1 verified,10001 tid;
            """)
            root = base / 'secrets' / 'iptv'
            root.mkdir(mode=0o700, parents=True)
            loc = root / f'{SOURCE}.{GEN}.locators'
            data = b'http://provider/private\0One.de'
            loc.write_bytes(struct.pack('<QQQQ', 0x31534C5054564956, 1, 32, len(data)) + data)
            loc.chmod(0o600)
            playlist = root / f'{SOURCE}.1.source'
            playlist.write_bytes(b'#EXTM3U x-tvg-url="https://private/guide"\n')
            playlist.chmod(0o600)
            guide = base / 'guide.xml'
            future = GUIDE.replace(b'2026', b'2099')
            guide.write_bytes(future)

            def run(code, *extra):
                result = subprocess.run([sys.executable, "-I", "-B", extepg.__file__, base / 'suite.db',
                                         'local', SOURCE, guide, '--port', str(server.server_port),
                                         *extra], capture_output=True, text=True, timeout=5)
                self.assertEqual(result.returncode, code, result.stderr)
                self.assertNotIn('private', result.stdout + result.stderr)
                return result

            # Scope the accepted catalog identity to source, backend and exact
            # current entry tuple. Foreign/stale corrections cannot leak in.
            key = extepg.catalog_hint_key('One.de')
            self.assertEqual(key, str(12435268846907065722))
            db.executemany('INSERT INTO iptv_catalog_mapping VALUES (?,?,?,?,?,?,?,?,?)', [
                ('local', SOURCE, 'One', 'News', 'live', key, 'One.de', '', 'One'),
                ('remote', SOURCE, 'One', 'News', 'live', key, 'Foreign', '', 'Foreign'),
                ('local', SOURCE, 'Changed', 'News', 'live', key, 'Stale', '', 'Stale'),
                ('local', 'c'*32, 'One', 'News', 'live', key, 'CrossSource', '', 'CrossSource')])
            db.commit()
            raw = run(0, '--mapping-preview')
            preview_json = json.loads(raw.stdout)
            self.assertEqual(preview_json['provider'], 'file')
            self.assertEqual(preview_json['rows'][0]['catalogId'], 'One.de')
            self.assertEqual(preview_json['rows'][0]['catalogState'], 'confirmed')
            self.assertFalse(requests)
            self.assertFalse((root / (SOURCE + '.guide-state')).exists())
            scope = ('--expected-revision', '1', '--expected-generation', GEN,
                     '--expected-guide-version', '1')
            self.assertEqual(json.loads(run(0, '--mapping-preview', *scope,
                                            '--preview-native-id', ID).stdout), preview_json)
            # Two real native rows; scoped preview returns exactly the requested row.
            another = b'http://provider/second\0Other.de'
            original_locators = loc.read_bytes()
            loc.write_bytes(struct.pack('<QQQQQQ', 0x31534C5054564956, 2,
                                        48, len(data), 48 + len(data), len(another)) + data + another)
            db.execute('INSERT INTO iptv_catalog_entries VALUES (?,?,?,?,?,?,?,?)',
                       ('local', SOURCE, GEN, 'second', 1, 'live', 'Other', 'News'))
            db.execute('INSERT INTO iptv_native_binding VALUES (?,?,?,?,?,?)',
                       ('local', SOURCE, 'second', 1, 1, 10002))
            db.commit()
            self.assertEqual(len(json.loads(run(0, '--mapping-preview').stdout)['rows']), 2)
            self.assertEqual(json.loads(run(0, '--mapping-preview', *scope,
                                            '--preview-native-id', ID).stdout), preview_json)
            db.execute("DELETE FROM iptv_catalog_entries WHERE entry_id='second'")
            db.execute("DELETE FROM iptv_native_binding WHERE entry='second'")
            db.commit()
            loc.write_bytes(original_locators)
            run(1, '--mapping-preview', *scope, '--preview-native-id', 'I-1-10002-1')
            run(1, '--mapping-preview', *scope, '--preview-native-id', ID, '--preview-native-id', ID)
            run(1, '--mapping-preview', '--expected-revision', '1')
            run(1, '--mapping-preview', '--expected-revision', '2',
                '--expected-generation', GEN, '--expected-guide-version', '1')
            run(1, '--mapping-preview', '--expected-revision', '1',
                '--expected-generation', 'f'*32, '--expected-guide-version', '1')
            run(1, '--mapping-preview', '--expected-revision', '1',
                '--expected-generation', GEN, '--expected-guide-version', '2')
            run(1, '--preview-native-id', ID)
            guide.write_bytes(gzip.compress(future))
            self.assertEqual(json.loads(run(0, '--mapping-preview').stdout), preview_json)
            guide.write_bytes(future)
            before = {p.name: p.read_bytes() for p in root.iterdir()}
            proposal = json.loads(run(0, '--epgd-preview').stdout)
            self.assertTrue(proposal['complete'])
            self.assertEqual(proposal['backend'], 'epgd')
            self.assertEqual(proposal['publication'], 'owner_integration_required')
            self.assertEqual(proposal['fragment'],
                             f"xmltv:{extepg.epgd_external_id('local', SOURCE, 'One.de')}:1 = {ID}")
            mapping, body = extepg.plan(future, {ID: 'One.de'}, {}, 0)
            projected, _ = extepg.project_epgd('local', SOURCE, mapping, body, {ID: 1})
            self.assertEqual(proposal['projectedXmlSha256'], hashlib.sha256(projected).hexdigest())
            self.assertEqual(json.loads(run(0, '--epgd-preview').stdout), proposal)
            guide.write_bytes(future.replace(b'<tv>', b'<tv><channel id="One.de"/>'))
            incomplete = json.loads(run(2, '--epgd-preview').stdout)
            guide.write_bytes(future)
            run(1, '--epgd-preview', '--map', ID + '=Missing')
            self.assertFalse(incomplete['complete'])
            self.assertFalse(incomplete['fragment'])
            run(2, '--epgd-preview', '--publish', 'invalid')
            self.assertEqual({p.name: p.read_bytes() for p in root.iterdir()}, before)
            self.assertFalse(requests)
            provider = root / (SOURCE + '.1.guide-url')
            provider.write_text('https://example.org/xml?key=private')
            provider.chmod(0o600)
            argv = ['extepg.py', str(base / 'suite.db'), 'local', SOURCE, '--provider']
            with patch.object(sys, 'argv', argv), patch.object(sys, 'stderr', io.StringIO()) as log, \
                    patch.object(sys, 'stdout', io.StringIO()) as out, \
                    patch.object(extepg, 'download', return_value=future) as fetch, \
                    patch.object(extepg, 'send') as send:
                argv.append('--mapping-preview')
                self.assertEqual(extepg.main(), 0)
                provider_preview = json.loads(out.getvalue())
                self.assertEqual(provider_preview['provider'], 'https')
                self.assertEqual(provider_preview['rows'], preview_json['rows'])
                self.assertFalse(send.called)
                self.assertFalse((root / (SOURCE + '.guide-state')).exists())
                # A stale caller must fail before contacting the provider.
                argv.extend(['--expected-revision', '2', '--expected-generation', GEN,
                             '--expected-guide-version', '1'])
                before_fetch = fetch.call_count
                with self.assertRaises(ValueError):
                    extepg.main()
                self.assertEqual(fetch.call_count, before_fetch)
                del argv[-6:]
                # Replace the private URL while acquiring data: no stale preview,
                # output, publication or checkpoint must be returned.
                original = provider.read_text()
                def changed_provider(url):
                    provider.write_text('https://example.org/changed?key=private')
                    return future
                out.seek(0)
                out.truncate(0)
                fetch.side_effect = changed_provider
                with self.assertRaises(ValueError):
                    extepg.main()
                self.assertEqual(out.getvalue(), '')
                self.assertFalse(send.called)
                self.assertFalse((root / (SOURCE + '.guide-state')).exists())
                provider.write_text(original)
                fetch.side_effect = None
                argv.pop()
                out.seek(0)
                out.truncate(0)
                self.assertEqual(extepg.main(), 0)
                approval = log.getvalue().split()[-1]
                argv.extend(['--publish', approval])
                self.assertEqual(extepg.main(), 0)
                argv[-2:] = ['--scheduled']
                with patch.object(extepg.time, 'time', return_value=extepg.time.time()+86400):
                    fetch.return_value = future.replace(b'News', b'Sport')
                    self.assertEqual(extepg.main(), 0)
                self.assertEqual(send.call_count, 2)
                self.assertIn(b'Sport', send.call_args.args[2])
                self.assertNotIn('private', log.getvalue() + out.getvalue())
            (root / (SOURCE + '.guide-state')).unlink()
            run(1, '--scheduled')
            preview = run(0)
            self.assertIn('XMLTV-Verweis', preview.stderr)
            self.assertIn(f'iptv-{SOURCE}:One.de:1 = {ID}', preview.stdout)
            digest = preview.stderr.split()[-1]
            guide.write_bytes(gzip.compress(future))
            self.assertEqual(run(0).stderr.split()[-1], digest)
            guide.write_bytes(future)
            run(1, '--publish', digest, '--minutes', '5')
            self.assertFalse(requests)
            run(0, '--publish', digest)
            self.assertEqual(requests[0][0], '/extepg/insertxmltvepg?src=iptv-' + SOURCE)
            self.assertNotIn(b'Other', requests[0][1])
            status = root / (SOURCE + '.guide-status')
            self.assertIn('|sent|', status.read_text())
            self.assertEqual(status.stat().st_mode & 0o777, 0o600)
            state_path = root / (SOURCE + '.guide-state')
            # Write a checkpoint in the pre-extraction format, independently of
            # the adapter, and exercise the real scheduled CLI against it.
            fragment = f'vdr:0:0 = {ID}\niptv-{SOURCE}:One.de:1 = {ID}'
            _, legacy_body = extepg.plan(future, {ID: 'One.de'}, {}, 0)
            legacy_digest = hashlib.sha256(
                f'{server.server_port}/{GEN}/1/1/1//{fragment}\n'.encode() + legacy_body).hexdigest()
            self.assertEqual(digest, legacy_digest)
            legacy_scope = hashlib.sha256(
                f'local/{server.server_port}/1/1/0/{fragment}'.encode()).hexdigest()
            legacy_state = dict(provider='', scope=legacy_scope, checked=1,
                                content=hashlib.sha256(legacy_body).hexdigest(),
                                coverage=extepg.coverage(legacy_body))
            self.assertEqual(json.loads(state_path.read_bytes())['scope'], legacy_scope)
            extepg.save_state(state_path, legacy_state)

            def due():
                state = json.loads(state_path.read_bytes())
                state['checked'] = 1
                extepg.save_state(state_path, state)

            due()
            run(0, '--scheduled')
            self.assertIn('|unchanged|', status.read_text())
            self.assertEqual(len(requests), 1)
            # A newly supported regional feed changes the approved scope.
            # Even a complete provider guide must not publish it on a timer.
            db.executescript(f"UPDATE iptv_guide SET settings='6|0|{ID}=One.de@HD';")
            guide.write_bytes(future.replace(b'One.de', b'One.de@HD'))
            due()
            run(1, '--scheduled')
            self.assertEqual(len(requests), 1)
            regional = run(0)
            self.assertIn(f'iptv-{SOURCE}:One.de@HD:1 = {ID}', regional.stdout)
            self.assertNotEqual(regional.stderr.split()[-1], digest)
            run(1, '--publish', digest)
            self.assertEqual(len(requests), 1)
            db.executescript("UPDATE iptv_guide SET settings='6|0|';")
            guide.write_bytes(future)
            # A saved epgd choice is for the next explicit handoff. The already
            # approved ExtEPG scheduled update stays valid without new paths.
            db.executescript("UPDATE iptv_guide SET settings='6|0||epgd',version=2;")
            due()
            run(0, '--scheduled')
            self.assertIn('|unchanged|', status.read_text())
            self.assertEqual(len(requests), 1)
            run(1)  # explicit preview needs configured epgd targets
            db.executescript("UPDATE iptv_guide SET settings='6|0||extepg',version=3;")
            self.assertIn('iptv-' + SOURCE,run(0).stdout)
            db.executescript("UPDATE iptv_guide SET settings='6|0|',version=1;")
            guide.write_bytes(future.replace(b'News', b'Sport'))
            run(0, '--scheduled')
            self.assertEqual(len(requests), 1)
            due()
            db.executescript('UPDATE addon_activation_intents SET desired_enabled=0;')
            run(1, '--scheduled')
            db.executescript('UPDATE addon_activation_intents SET desired_enabled=1;')
            db.executescript("UPDATE iptv_guide SET settings='0|0|';")
            run(0, '--scheduled')
            db.executescript("UPDATE iptv_guide SET settings='6|0|';")
            guide.write_bytes(future.replace(b'021500', b'020000'))
            run(1, '--scheduled')
            self.assertEqual(len(requests), 1)
            guide.write_bytes(future.replace(b'News', b'Sport'))
            run(0, '--scheduled')
            self.assertEqual(len(requests), 2)
            self.assertIn('|sent|', status.read_text())
            self.assertIn(b'Sport', requests[-1][1])
            due()
            guide.write_bytes(future)
            run(1, '--scheduled')
            run(1, '--scheduled')
            self.assertIn('|pending|', status.read_text())
            self.assertEqual(len(requests), 3)
            db.executescript('UPDATE iptv_sources SET revision=2;')
            run(1, '--publish', digest)
            self.assertEqual(len(requests), 3)
            db.close()


if __name__ == '__main__':
    unittest.main()
