#!/usr/bin/env python3
"""Packages the web build for a host of our own.

Usage: package_web.py [--site DIR] [--out DIR] [--online]

Writes OUT/site, a flat folder holding everything the host serves, and
OUT/artifact.json, which lists each file's size and SHA-256. Publishes nothing.

Players can't sign in on the page unless --online is given.

Every file but index.html has a hash of its contents in its name. A browser
can keep those for good, and a returning player never gets files from two
versions. The host must not keep index.html for long, and must send the
policy in src/platform/web/content-security-policy.json with every file.
"""

import argparse
import hashlib
import html
import json
import pathlib
import re
import shutil

ROOT = pathlib.Path(__file__).resolve().parent.parent
POLICY = ROOT / "src" / "platform" / "web" / "content-security-policy.json"
ONLINE_SCENE = ROOT / "scenes" / "online.scene"


def hashed_name(name, data):
    stem, suffix = name.rsplit(".", 1)
    return f"{stem.lower()}-{hashlib.sha256(data).hexdigest()[:12]}.{suffix}"


def replace_once(text, old, new):
    if text.count(old) != 1:
        raise SystemExit(f"index.html should have exactly one {old!r}")
    return text.replace(old, new)


def merge_notices(site):
    """NOTICES.txt followed by the license texts, as one file."""
    parts = [(site / "NOTICES.txt").read_text(encoding="utf-8").replace("in the licenses folder", "below")]
    for path in sorted((site / "licenses").iterdir(), key=lambda path: path.name.lower()):
        title = f"licenses/{path.name}"
        parts.append(f"{'=' * 78}\n{title}\n{'=' * 78}\n\n{path.read_text(encoding='utf-8')}")
    return "\n\n".join(part.strip() for part in parts) + "\n"


def build_files(site, online=False):
    """Everything to serve, by name."""
    banks = sorted(path.name for path in site.glob("bank-*.data"))
    game = {name: (site / name).read_bytes()
            for name in ("pocket_lab.js", "pocket_lab.wasm", "pocket_lab.data", *banks)}
    names = {name: hashed_name(name, data) for name, data in game.items()}
    files = {names[name]: data for name, data in game.items()}

    def add(name, data):
        files[hashed_name(name, data)] = data
        return hashed_name(name, data)

    page_js = add("page.js", (site / "page.js").read_bytes())
    notices = add("notices.txt", merge_notices(site).encode("utf-8"))
    located = {name: new for name, new in names.items() if name != "pocket_lab.js"}

    page = (site / "index.html").read_text(encoding="utf-8")
    page = replace_once(page, '<html lang="en">', '<html lang="en" data-online>' if online else '<html lang="en">')
    page = replace_once(page, 'src="page.js"', f'src="{page_js}" data-files="{html.escape(json.dumps(located))}"')
    page = replace_once(page, 'src="pocket_lab.js"', f'src="{names["pocket_lab.js"]}"')
    page = replace_once(page, 'href="NOTICES.txt"', f'href="{notices}"')
    files["index.html"] = page.encode("utf-8")
    return files


def check_service(scene, policy):
    """The policy must allow the service that the game signs in to."""
    service = re.search(r'^service_url = "([^"]+)"', scene, re.M).group(1)
    if service not in policy["connect-src"]:
        raise SystemExit(f"content-security-policy.json does not allow {service}, which scenes/online.scene uses")


def write_package(files, out):
    if out.exists():
        # Only ever replace an earlier package.
        if {path.name for path in out.iterdir()} - {"site", "artifact.json"}:
            raise SystemExit(f"{out} holds something other than a package; choose another --out")
        shutil.rmtree(out)
    (out / "site").mkdir(parents=True)
    for name, data in files.items():
        (out / "site" / name).write_bytes(data)
    entries = [{"path": name, "bytes": len(files[name]), "sha256": hashlib.sha256(files[name]).hexdigest()}
               for name in sorted(files)]
    (out / "artifact.json").write_text(json.dumps({"schema": 1, "files": entries}, indent=2) + "\n",
                                       encoding="utf-8", newline="\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--site", type=pathlib.Path, default=ROOT / "build" / "web" / "site")
    parser.add_argument("--out", type=pathlib.Path, default=ROOT / "build" / "package" / "web")
    parser.add_argument("--online", action="store_true", help="let players sign in")
    args = parser.parse_args()
    if not (args.site / "pocket_lab.wasm").is_file():
        parser.error(f"no web build in {args.site}; run `pl build web` first")
    if args.online:
        check_service(ONLINE_SCENE.read_text(encoding="utf-8"), json.loads(POLICY.read_text(encoding="utf-8")))
    files = build_files(args.site, args.online)
    write_package(files, args.out)
    for name in sorted(files):
        print(f"{len(files[name]):>10}  {name}")
    print(f"wrote {args.out}, sign-in {'ON' if args.online else 'off'}")


if __name__ == "__main__":
    main()
