#!/usr/bin/env python3
"""Packs the web build's images and sounds into banks, one file each.

Usage: pack_banks.py --out DIR --index FILE [--root DIR] [--config FILE]

Writes DIR/bank-NAME.data for each bank in src/platform/web/banks.json, and
the index the game reads to know which banks a scene needs. In banks.json:

  files   patterns; a file goes in the first bank with one that matches it
  scenes  the scenes that need the bank; without this, every scene does
  music   true if a scene can start without it, and play it once it arrives.
          A tune that plays once as a scene starts belongs in another bank

A bank is the length of its header (4 bytes, little-endian), the header (JSON,
each file's path and size) and then the files. The same files always make the
same bank, so a browser keeps the one it has.
"""

import argparse
import json
import pathlib
import struct

ROOT = pathlib.Path(__file__).resolve().parent.parent
CONFIG = ROOT / "src" / "platform" / "web" / "banks.json"


def sort_into_banks(paths, config):
    """The files in each bank, by its name."""
    banks = {name: [] for name in config}
    for path in sorted(paths):
        for name, bank in config.items():
            if any(pathlib.PurePosixPath(path).match(pattern) for pattern in bank["files"]):
                banks[name].append(path)
                break
        else:
            raise SystemExit(f"{path} matches no bank in banks.json")
    for name, files in banks.items():
        if not files:
            raise SystemExit(f"no files for bank {name} in banks.json")
    return banks


def pack(root, files):
    contents = [(root / path).read_bytes() for path in files]
    header = json.dumps({path: len(data) for path, data in zip(files, contents)}, separators=(",", ":")).encode()
    return struct.pack("<I", len(header)) + header + b"".join(contents)


def build_banks(root, config):
    """Each bank's contents by file name, and the index."""
    paths = [path.relative_to(root).as_posix() for path in (root / "assets").rglob("*")
             if path.suffix in (".png", ".wav")]
    files, index = {}, {}
    for name, members in sort_into_banks(paths, config).items():
        data = pack(root, members)
        files[f"bank-{name}.data"] = data
        index[name] = {"bytes": len(data), **{key: value for key, value in config[name].items() if key != "files"}}
    return files, index


def write_if_changed(path, data):
    if not path.is_file() or path.read_bytes() != data:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--out", type=pathlib.Path, required=True)
    parser.add_argument("--index", type=pathlib.Path, required=True)
    parser.add_argument("--root", type=pathlib.Path, default=ROOT)
    parser.add_argument("--config", type=pathlib.Path, default=CONFIG)
    args = parser.parse_args()
    files, index = build_banks(args.root, json.loads(args.config.read_text(encoding="utf-8")))
    for old in args.out.glob("bank-*.data"):
        if old.name not in files:
            old.unlink()
    for name, data in files.items():
        write_if_changed(args.out / name, data)
        print(f"{len(data):>10}  {name}")
    write_if_changed(args.index, json.dumps(index, separators=(",", ":")).encode())


if __name__ == "__main__":
    main()
