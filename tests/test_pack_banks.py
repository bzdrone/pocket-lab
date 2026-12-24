"""Tests for scripts/pack_banks.py. Run: python -m unittest tests/test_pack_banks.py"""

import json
import pathlib
import struct
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "scripts"))
import pack_banks  # noqa: E402

CONFIG = json.loads(pack_banks.CONFIG.read_text(encoding="utf-8"))


def unpack(data):
    at = 4 + struct.unpack("<I", data[:4])[0]
    files = {}
    for path, size in json.loads(data[4:at]).items():
        files[path] = data[at:at + size]
        at += size
    assert at == len(data)
    return files


class PackBanksTest(unittest.TestCase):
    def test_every_asset_is_in_one_bank(self):
        files, index = pack_banks.build_banks(ROOT, CONFIG)
        self.assertEqual({f"bank-{name}.data": bank["bytes"] for name, bank in index.items()},
                         {name: len(data) for name, data in files.items()})
        packed = [item for data in files.values() for item in unpack(data).items()]
        assets = [path for path in (ROOT / "assets").rglob("*") if path.suffix in (".png", ".wav")]
        self.assertEqual(sorted(path for path, _ in packed), sorted(path.relative_to(ROOT).as_posix() for path in assets))
        for path, data in packed:
            self.assertEqual(data, (ROOT / path).read_bytes())

    def test_scenes_exist(self):
        scenes = {path.stem for path in [*ROOT.glob("scenes/*.scene"), *ROOT.glob("games/*/scenes/*.scene")]}
        for name, bank in CONFIG.items():
            self.assertLessEqual(set(bank.get("scenes", [])), scenes, name)

    def test_only_music_can_arrive_late(self):
        for name, files in pack_banks.sort_into_banks(
                [path.relative_to(ROOT).as_posix() for path in (ROOT / "assets").rglob("*.wav")]
                + [path.relative_to(ROOT).as_posix() for path in (ROOT / "assets").rglob("*.png")], CONFIG).items():
            if CONFIG[name].get("music"):
                self.assertEqual([path for path in files if not path.startswith("assets/music/")], [], name)

    def test_a_file_without_a_bank_stops_the_build(self):
        with self.assertRaises(SystemExit):
            pack_banks.sort_into_banks(["assets/sfx/new-game/a.wav"], CONFIG)


if __name__ == "__main__":
    unittest.main()
