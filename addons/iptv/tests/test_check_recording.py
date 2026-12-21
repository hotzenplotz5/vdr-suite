# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import check_recording as check


class RecordingTest(unittest.TestCase):
    def test_device_log(self):
        row = 'iptv: Creating IPTV device 0 (CardIndex=2)\n'
        self.assertEqual(check.devices(row + row + 'Creating IPTV device 1 (CardIndex=3)'), {2, 3})
        self.assertFalse(check.devices('IPTV device 0 idle'))

    def test_native_channel_and_both_tracks(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(check, 'command') as run:
            folder = Path(tmp)
            (folder / 'info').write_text('C I-1-9900-1 Test\n')
            (folder / '00001.ts').touch()
            with self.assertRaises(ValueError):
                check.check_recording(folder, 'I-1-9901-1')
            run.assert_not_called()
            run.return_value = '0, 1\n'
            with self.assertRaises(ValueError):
                check.check_recording(folder, 'I-1-9900-1')
            run.return_value += '1, 2\n'
            check.check_recording(folder, 'I-1-9900-1')


if __name__ == '__main__':
    unittest.main()
