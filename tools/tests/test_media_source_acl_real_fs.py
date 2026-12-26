"""Real POSIX ACLs, real UID switch, real unlink. Needs root; no mocked filesystem."""
import importlib.util
import os
import shutil
import tempfile
import types
import unittest
from pathlib import Path

SPEC = importlib.util.spec_from_file_location(
    "autostart", Path(__file__).parents[1] / "vdr_suite_backend_agent_autostart.py")
subject = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(subject)

UID = GID = 61234


def as_service(action):
    child = os.fork()
    if not child:
        try:
            os.setgroups([])
            os.setgid(GID)
            os.setuid(UID)
            action()
        except BaseException:
            os._exit(1)
        os._exit(0)
    return os.waitpid(child, 0)[1] == 0


@unittest.skipUnless(os.geteuid() == 0, "needs root")
class RealMediaSourceAcl(unittest.TestCase):
    def setUp(self):
        self.base = Path(tempfile.mkdtemp(prefix="vdr-suite-acl-", dir="/srv"))
        self.addCleanup(shutil.rmtree, self.base)
        os.chmod(self.base, 0o755)
        data = self.base / "data"
        self.video, self.source = data / "tv", data / "video" / "Filme neu"
        self.child = self.source / "Serie"
        for path in (data, self.video, self.source.parent, self.source, self.child):
            path.mkdir()
            os.chmod(path, 0o755)
        self.films = [self.source / "a.mkv", self.child / "b.mkv"]
        for film in self.films:
            film.write_bytes(b"\x1a\x45\xdf\xa3")
            os.chmod(film, 0o644)
        self.account = types.SimpleNamespace(pw_name="svc", pw_uid=UID, pw_gid=GID)
        self.saved = {n: getattr(subject, n) for n in (
            "MEDIA_ACL_GRANTS", "mld_native_video_layout")}
        self.addCleanup(lambda: [setattr(subject, n, v) for n, v in self.saved.items()])
        subject.MEDIA_ACL_GRANTS = self.base / "grants.json"
        subject.mld_native_video_layout = lambda: True

    def reconcile(self, sources):
        return subject.mld_data_source_acls(sources, str(self.video), self.account, True)

    def delete(self, film):
        return as_service(lambda: os.unlink(film))

    def test_grant_delete_and_revoke(self):
        self.assertFalse(self.delete(self.films[0]))
        self.assertEqual(self.reconcile([str(self.source)]), {str(self.source)})
        for film in self.films:
            self.assertTrue(self.delete(film), film)
        self.reconcile([])
        (self.source / "c.mkv").write_bytes(b"x")
        self.assertFalse(self.delete(self.source / "c.mkv"))

    def test_symlinked_source_gets_nothing(self):
        link = self.source.parent / "link"
        link.symlink_to(self.source)
        self.assertEqual(self.reconcile([str(link)]), set())
        self.assertFalse(self.delete(self.films[0]))

    def test_parent_writable_by_others_gets_nothing(self):
        os.chmod(self.source.parent.parent.parent, 0o777)
        self.assertEqual(self.reconcile([str(self.source)]), set())
        self.assertFalse(self.delete(self.films[0]))


if __name__ == "__main__":
    unittest.main()
