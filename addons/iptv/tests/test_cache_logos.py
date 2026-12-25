"""Offline regression tests for the optional public IPTV logo importer."""
from pathlib import Path
import base64
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import cache_logos as logos


class LogoTest(unittest.TestCase):
    def test_names(self):
        line = '#EXTINF:-1 tvg-logo="https://i.imgur.com/logo.png",SWR Fernsehen HD (720p)'
        self.assertEqual(logos.candidates(line)[0][0], 'swr fernsehen hd')
        self.assertFalse(logos.candidates(line+'\n'+line.replace('logo.png','other.png')))
        self.assertFalse(logos.candidates(line.replace('SWR','../SWR')))

    def test_download_policy(self):
        for url in ['http://i.imgur.com/a.png','https://unknown.example/x',
                    'https://i.imgur.com/x?password=secret','https://user@i.imgur.com/x']:
            with self.assertRaises(ValueError):
                logos.fetch(url, 100)
        with patch.object(logos.socket,'getaddrinfo',return_value=[(0,0,0,0,('127.0.0.1',443))]):
            with self.assertRaises(ValueError):
                logos.fetch('https://i.imgur.com/x.png', 100)
        with self.assertRaises(ValueError):
            logos.thumbnail(b'<svg/>')

    def test_cache(self):
        pixel = base64.b64decode('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUBAScY42YAAAAASUVORK5CYII=')
        with tempfile.TemporaryDirectory() as folder, patch.object(logos,'fetch',return_value=pixel) as read:
            line = '#EXTINF:-1 tvg-logo="https://i.imgur.com/logo.png",SWR Fernsehen HD'
            for _ in range(2):
                self.assertEqual(logos.populate(Path(folder),line),1)
            self.assertEqual(read.call_count,1)
            self.assertTrue((Path(folder)/'swr fernsehen hd.png').read_bytes().startswith(logos.PNG))


if __name__ == '__main__':
    unittest.main()
