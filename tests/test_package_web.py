"""Tests for scripts/package_web.py. Run: python -m unittest tests/test_package_web.py"""

import hashlib
import html
import json
import pathlib
import re
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "scripts"))
import package_web  # noqa: E402


class PackageWebTest(unittest.TestCase):
    def setUp(self):
        scratch = ROOT / "build" / "test-tmp"
        scratch.mkdir(parents=True, exist_ok=True)
        folder = tempfile.TemporaryDirectory(dir=scratch)
        self.addCleanup(folder.cleanup)
        self.base = pathlib.Path(folder.name)
        self.site = self.base / "in"
        (self.site / "licenses").mkdir(parents=True)
        for name in ("index.html", "page.js", "NOTICES.txt"):
            (self.site / name).write_bytes((ROOT / "src" / "platform" / "web" / name).read_bytes())
        for name in ("pocket_lab.js", "pocket_lab.wasm", "pocket_lab.data", "bank-shared.data", "bank-a-game.data"):
            (self.site / name).write_bytes(name.encode())
        (self.site / "licenses" / "SDL3-LICENSE.txt").write_text("the SDL license", encoding="utf-8")

    def test_page_names_every_file(self):
        files = package_web.build_files(self.site)
        page = files["index.html"].decode("utf-8")
        located = json.loads(html.unescape(re.search(r'data-files="([^"]*)"', page).group(1)))
        self.assertEqual(set(located), {"pocket_lab.wasm", "pocket_lab.data", "bank-shared.data", "bank-a-game.data"})
        named = set(located.values()) | set(re.findall(r'(?:src|href)="([a-z][\w-]*\.\w+)"', page))
        self.assertEqual(named | {"index.html"}, set(files))
        self.assertNotRegex(page, r"<script>|\son\w+=")  # the policy blocks scripts in the page

    def test_sign_in_is_off_unless_asked_for(self):
        self.assertIn('<html lang="en">', package_web.build_files(self.site)["index.html"].decode("utf-8"))
        page = package_web.build_files(self.site, online=True)["index.html"].decode("utf-8")
        self.assertIn('<html lang="en" data-online>', page)

    def test_only_changed_files_are_renamed(self):
        before = set(package_web.build_files(self.site))
        (self.site / "pocket_lab.wasm").write_bytes(b"changed")
        after = set(package_web.build_files(self.site))
        self.assertEqual([name.split("-")[0] for name in before - after], ["pocket_lab"])
        self.assertEqual(len(after - before), 1)

    def test_notices_hold_the_licenses(self):
        files = package_web.build_files(self.site)
        text = next(data for name, data in files.items() if name.startswith("notices-")).decode("utf-8")
        self.assertIn("the SDL license", text)
        self.assertNotIn("licenses folder", text)

    def test_manifest_matches_the_folder(self):
        out = self.base / "out"
        for _ in range(2):  # a second run replaces the first
            package_web.write_package(package_web.build_files(self.site), out)
        manifest = json.loads((out / "artifact.json").read_text(encoding="utf-8"))
        self.assertEqual({entry["path"] for entry in manifest["files"]}, {path.name for path in (out / "site").iterdir()})
        for entry in manifest["files"]:
            data = (out / "site" / entry["path"]).read_bytes()
            self.assertEqual((entry["bytes"], entry["sha256"]), (len(data), hashlib.sha256(data).hexdigest()))
            self.assertRegex(entry["path"], r"^[a-z0-9][a-z0-9_-]*\.[a-z]+$")

    def test_refuses_to_replace_another_folder(self):
        out = self.base / "mine"
        out.mkdir()
        (out / "keep.txt").write_text("x", encoding="utf-8")
        with self.assertRaises(SystemExit):
            package_web.write_package({"index.html": b"x"}, out)
        self.assertTrue((out / "keep.txt").exists())

    def test_page_links_to_the_privacy_policy(self):
        scene = package_web.ONLINE_SCENE.read_text(encoding="utf-8")
        policy = re.search(r'^privacy_url = "([^"]+)"', scene, re.M).group(1)
        self.assertIn(f'href="{policy}"', package_web.build_files(self.site)["index.html"].decode("utf-8"))

    def test_policy_allows_the_service_the_game_uses(self):
        scene = package_web.ONLINE_SCENE.read_text(encoding="utf-8")
        policy = json.loads(package_web.POLICY.read_text(encoding="utf-8"))
        package_web.check_service(scene, policy)
        with self.assertRaises(SystemExit):
            package_web.check_service(scene, {"connect-src": ["'self'"]})


if __name__ == "__main__":
    unittest.main()
