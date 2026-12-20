# SPDX-License-Identifier: GPL-3.0-or-later
import http.server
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
                    '{GEN}' generation,'e' entry_id,0 position,'live' kind;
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
                result = subprocess.run([sys.executable, extepg.__file__, base / 'suite.db',
                                         'local', SOURCE, guide, '--port', str(server.server_port),
                                         *extra], capture_output=True, text=True, timeout=5)
                self.assertEqual(result.returncode, code, result.stderr)
                self.assertNotIn('private', result.stdout + result.stderr)
                return result

            run(1, '--scheduled')
            preview = run(0)
            self.assertIn('XMLTV-Verweis', preview.stderr)
            self.assertIn(f'iptv-{SOURCE}:One.de:1 = {ID}', preview.stdout)
            digest = preview.stderr.split()[-1]
            run(1, '--publish', digest, '--minutes', '5')
            self.assertFalse(requests)
            run(0, '--publish', digest)
            self.assertEqual(requests[0][0], '/extepg/insertxmltvepg?src=iptv-' + SOURCE)
            self.assertNotIn(b'Other', requests[0][1])
            state_path = root / (SOURCE + '.guide-state')

            def due():
                state = json.loads(state_path.read_bytes())
                state['checked'] = 1
                extepg.save_state(state_path, state)

            due()
            run(0, '--scheduled')
            self.assertEqual(len(requests), 1)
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
            self.assertIn(b'Sport', requests[-1][1])
            due()
            guide.write_bytes(future)
            run(1, '--scheduled')
            run(1, '--scheduled')
            self.assertEqual(len(requests), 3)
            db.executescript('UPDATE iptv_sources SET revision=2;')
            run(1, '--publish', digest)
            self.assertEqual(len(requests), 3)
            db.close()


if __name__ == '__main__':
    unittest.main()
