"""Focused fixture test for the read-only MLD runtime diagnosis."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


SCRIPT = Path(__file__).with_name("diagnose_mld_media_tools_runtime.sh")


class RuntimeDiagnosisTest(unittest.TestCase):
    def test_legacy_and_current_worker_lines_and_media_metadata(self):
        with tempfile.TemporaryDirectory() as work:
            root = Path(work)
            bin_dir = root / "bin"
            bin_dir.mkdir()
            src, dst = root / "private-source", root / "private-target"
            src.mkdir()
            dst.mkdir()
            marker = dst / ".update"
            marker.write_bytes(b"untouched")
            (dst / ".vdr-suite-import-test").mkdir()
            (dst / ".vdr-suite-media-import.lock").write_bytes(b"")
            ledger = root / "ledger"
            ledger.write_text(f"private-backend\tprivate-profile\t{src}\t{dst}\t1\n")

            def command(name, body):
                file = bin_dir / name
                file.write_text("#!/bin/sh\n" + body + "\n")
                file.chmod(0o755)

            command("systemctl", f"""case "$*" in
              *MainPID*) echo {os.getpid()} ;;
              *LoadState*) printf 'loaded\\nactive\\n' ;;
              *) echo unknown ;;
            esac""")
            command("journalctl", """case "$*" in
              *backend-agent*) cat <<'EOF'
MEDIA_IMPORT_WORKER_DIAG operation=op_old backend=private-backend exit=82 reason=worker_failed
MEDIA_IMPORT_WORKER_DIAG operation=op_new backend=private-backend exit=81 reason=ffmpeg_permission_denied stage=remux detail=permission_denied diagnostic_exit=78
MEDIA_IMPORT_WORKER_DIAG operation=op_bad backend=private-backend exit=1 reason=worker_failed /private/raw-log
MEDIA_REFRESH_ACL=ACL_UNSUPPORTED
MEDIA_MLD_SOURCE_ACL=DIRECT_DAC_NO_ACL
private raw diagnostic
EOF
              ;;
            esac""")
            command("ffmpeg", """case "$*" in
              *-version*) echo 'ffmpeg version 7.1.6' ;;
              *-muxers*) echo ' E mpegts MPEG-TS' ;;
              *-encoders*) printf ' A..... aac AAC\\n V..... libx264 H264\\n' ;;
              *-bsfs*) echo h264_mp4toannexb ;;
            esac""")
            command("ffprobe", "echo 'ffprobe version 7.1.6'")
            command("opkg", "echo 'vdr-suite - 1.2.3'")
            command("dpkg-query", "exit 1")
            # Substitute only the canonical ledger location, using real local
            # process credentials and a disposable source/target fixture.
            script = root / "diagnose.sh"
            script.write_text(SCRIPT.read_text().replace(
                "/etc/vdr-suite/addon-sources/media-import.tsv", str(ledger)))
            before = marker.stat()
            result = subprocess.run(["sh", str(script)], text=True, capture_output=True,
                                    timeout=45, check=True,
                                    env={**os.environ, "PATH": f"{bin_dir}:{os.environ['PATH']}"})
            out = result.stdout
            for line in ("WORKER_DIAG_LINES: 2", "operation=op_old",
                         "stage=remux detail=permission_denied diagnostic_exit=78",
                         "MEDIA_REFRESH_ACL=ACL_UNSUPPORTED count=1",
                         "MEDIA_MLD_SOURCE_ACL=DIRECT_DAC_NO_ACL count=1",
                         "vdr-suite 1.2.3", "FFMPEG_MPEGTS: LISTED",
                         "FFMPEG_AAC: LISTED", "FFMPEG_LIBX264: LISTED",
                         "FFMPEG_H264_MP4TOANNEXB: LISTED",
                         "ACCESS_CONTEXT: AGENT_MOUNT_AND_DAC",
                         "CONFIGURED_SOURCE_TARGET_PAIRS: 1",
                         "UPDATE_MARKER_1:", "RECORDING_IMPORT_LOCK_1:", "ROOT_STAGING_1: 1"):
                self.assertIn(line, out)
            for private in ("private-backend", "private-profile", str(src), str(dst),
                            "private raw diagnostic", "op_bad", "private/raw-log"):
                self.assertNotIn(private, out)
            self.assertEqual(marker.read_bytes(), b"untouched")
            self.assertEqual(marker.stat().st_mtime_ns, before.st_mtime_ns)
            self.assertEqual(sorted(x.name for x in dst.iterdir()),
                             [".update", ".vdr-suite-import-test", ".vdr-suite-media-import.lock"])
            self.assertEqual(list(src.iterdir()), [])


if __name__ == "__main__":
    unittest.main()
