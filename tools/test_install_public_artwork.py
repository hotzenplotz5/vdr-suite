"""Verify the standalone public SVG install without building runtime binaries."""
from pathlib import Path
import stat
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class PublicArtworkInstallTest(unittest.TestCase):
    def test_public_assets_do_not_depend_on_private_roots(self):
        with tempfile.TemporaryDirectory() as tmp:
            stage = Path(tmp)
            private = [stage / "var/cache/vdr-suite", stage / "var/lib/vdr-suite"]
            public = stage / "usr/share/vdr-suite"
            logos = public / "channel-logos"
            brand = logos / "vdr-suite-brand"
            for path in (public, logos, brand):
                path.mkdir(parents=True, exist_ok=True)
                path.chmod(0o700)
            for path in private:
                path.mkdir(parents=True)
                path.chmod(0o700)
            subprocess.run(
                ["make", "-f", "mk/install.mk", "install-public-artwork",
                 "PREFIX=/usr", f"DESTDIR={stage}"],
                cwd=ROOT, check=True, umask=0o077,
            )
            for path in (public, logos, brand):
                self.assertEqual(stat.S_IMODE(path.stat().st_mode), 0o755)
            sources = sorted(
                p for p in (ROOT / "web/frontend/assets").glob("*-genre-*.svg")
                if p.name.startswith(("recording-genre-", "music-genre-"))
            )
            self.assertTrue(sources)
            self.assertEqual({p.name for p in brand.iterdir()}, {p.name for p in sources})
            for source in sources:
                target = brand / source.name
                self.assertEqual(target.read_bytes(), source.read_bytes())
                self.assertEqual(stat.S_IMODE(target.stat().st_mode), 0o644)
                self.assertFalse(target.is_symlink())
            for path in private:
                self.assertEqual(stat.S_IMODE(path.stat().st_mode), 0o700)


if __name__ == "__main__":
    unittest.main()
