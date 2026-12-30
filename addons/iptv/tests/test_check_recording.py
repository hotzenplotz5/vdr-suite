# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import sys
import shutil
import subprocess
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

    def test_event_and_segment_scope(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(check, 'command') as run:
            folder = Path(tmp)
            info = folder / 'info'
            segment = folder / '00002.ts'
            segment.touch()
            event = (123, 1792892700, 1800)
            header = 'C I-1-9900-1 Test\n'
            row = 'E 123 1792892700 1800 4E 01\n'
            run.return_value = '0, 1\n1, 2\n'
            for bad in ('', row+row, 'E 124 1792892700 1800 4E 01\n',
                        'E 123 1792892701 1800 4E 01\n',
                        'E 123 1792892700 1799 4E 01\n',
                        'E 123 1792892700 1800 XX 01\n'):
                info.write_text(header+bad)
                with self.assertRaises(ValueError):
                    check.check_recording(folder, 'I-1-9900-1', event, 2, 5)
            run.assert_not_called()
            info.write_text(header+row)
            for selected in (0, 100000, 1):
                with self.assertRaises(ValueError):
                    check.check_recording(folder, 'I-1-9900-1', event, selected, 5)
            with self.assertRaises(ValueError):
                check.check_recording(folder, 'I-1-9900-1', event, 2, -1)
            run.assert_not_called()
            check.check_recording(folder, 'I-1-9900-1', event, 2, 5)
            args = run.call_args.args
            self.assertEqual(args[args.index('-ss')+1], '5')
            self.assertLess(args.index('-ss'), args.index('-i'))
            self.assertEqual(args[args.index('-i')+1], str(segment.resolve()))
            self.assertFalse((folder/'00001.ts').exists())
            self.assertEqual(info.read_text(), header+row)

    @unittest.skipUnless(shutil.which('ffmpeg'), 'FFmpeg executable not installed')
    def test_real_synthetic_ts_audio_video_and_seek(self):
        # No VDR/service or network: generate a tiny original test signal
        # and exercise the real decoder, not a mocked framecrc response.
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            info = folder/'info'
            info.write_text('C I-1-9900-1 Test\nE 123 1792892700 1800 4E 01\n')
            segment = folder/'00001.ts'
            subprocess.run(['ffmpeg', '-nostdin', '-v', 'error',
                            '-f', 'lavfi', '-i', 'testsrc2=size=96x64:rate=10',
                            '-f', 'lavfi', '-i', 'sine=frequency=1000:sample_rate=48000',
                            '-t', '6', '-c:v', 'mpeg2video', '-g', '10', '-threads', '1',
                            '-c:a', 'mp2', '-f', 'mpegts', str(segment)],
                           check=True, capture_output=True, timeout=15)
            original = segment.read_bytes()
            event = (123, 1792892700, 1800)
            check.check_recording(folder, 'I-1-9900-1', event)
            check.check_recording(folder, 'I-1-9900-1', event, 1, 2)
            with self.assertRaises((ValueError, subprocess.SubprocessError)):
                check.check_recording(folder, 'I-1-9900-1', event, 1, 90)
            self.assertEqual(segment.read_bytes(), original)
            self.assertEqual(set(folder.iterdir()), {info, segment})
            video_only = folder/'00002.ts'
            subprocess.run(['ffmpeg', '-nostdin', '-v', 'error', '-i', str(segment),
                            '-map', '0:v:0', '-c', 'copy', '-f', 'mpegts', str(video_only)],
                           check=True, capture_output=True, timeout=15)
            with self.assertRaises((ValueError, subprocess.SubprocessError)):
                check.check_recording(folder, 'I-1-9900-1', event, 2, 2)
            # Actual CLI argument handling and confirmation; systemd may
            # be absent in an isolated CI environment.
            cmd = [sys.executable, '-B', check.__file__, '--channel', 'I-1-9900-1',
                   '--recording', str(folder), '--event-id', '123',
                   '--event-start', '1792892700', '--event-duration', '1800',
                   '--seek-seconds', '2']
            result = subprocess.run(cmd, capture_output=True, timeout=20)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn(b'Event-ID', result.stdout)
            self.assertIn(b'Offset-Suche 2 s', result.stdout)
            result = subprocess.run(cmd+['--event-id', '124'], capture_output=True, timeout=20)
            self.assertEqual(result.returncode, 1)
            self.assertNotIn(b'Bild und Ton', result.stdout)
            partial = cmd[:cmd.index('--event-start')]
            result = subprocess.run(partial, capture_output=True, timeout=20)
            self.assertEqual(result.returncode, 2)
            self.assertNotIn(b'Bild und Ton', result.stdout)
            self.assertEqual(segment.read_bytes(), original)


if __name__ == '__main__':
    unittest.main()
