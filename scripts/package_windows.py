#!/usr/bin/env python3
"""Packages a windows-native build as a shareable zip.

    python scripts/package_windows.py [--build DIR] [--out DIR] [--revision REV]

Writes OUT/PocketLab-windows-REV.zip and OUT/PocketLab-windows-REV.zip.sha256.
The zip holds one folder: the game, its runtime DLLs, scenes and assets, a
player README, NOTICES.txt and the license texts that
distributing those DLLs and libraries requires. It takes nothing else from
the build folder: no tests, saves or credentials. Asset READMEs stay out;
NOTICES.txt carries their credit and license.

Run after `cmake --build --preset windows-native`, with the MSYS2 UCRT64
compiler on PATH: its share/licenses folder supplies the MinGW-w64 and GCC
runtime licenses. Uses Python's standard library only.
"""

import argparse
import hashlib
import shutil
import subprocess
import sys
import time
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TEMPLATES = ROOT / "scripts" / "windows"
RUNTIME_DLLS = ["libstdc++-6.dll", "libgcc_s_seh-1.dll", "libwinpthread-1.dll"]


def fail(message):
    print(f"package_windows: {message}", file=sys.stderr)
    sys.exit(1)


def git(*args):
    return subprocess.run(["git", "-C", str(ROOT), *args], check=True,
                          capture_output=True, text=True).stdout.strip()


def mingw_licenses():
    gcc = shutil.which("gcc")
    if not gcc:
        fail("gcc is not on PATH; run from the MSYS2 UCRT64 environment.")
    licenses = Path(gcc).resolve().parent.parent / "share" / "licenses"
    if not licenses.is_dir():
        fail(f"no license folder at {licenses}")
    return licenses


def collect(build, licenses, revision):
    """Returns (path in the zip, bytes) pairs, sorted."""
    files = {}

    def add(name, data):
        files[name] = data

    exe = build / "pocket_lab.exe"
    if not exe.is_file():
        fail(f"{exe} is missing; build the windows-native preset first.")
    add("pocket_lab.exe", exe.read_bytes())
    for dll in RUNTIME_DLLS:
        path = build / dll
        if not path.is_file():
            fail(f"{path} is missing")
        add(dll, path.read_bytes())

    for folder in ("scenes", "assets"):
        base = build / folder
        if not base.is_dir():
            fail(f"{base} is missing")
        for path in sorted(base.rglob("*")):
            if path.is_file() and path.name != "README.md":
                add(path.relative_to(build).as_posix(), path.read_bytes())

    readme = (TEMPLATES / "README.txt").read_text(encoding="utf-8")
    add("README.txt", readme.replace("{revision}", revision).encode("utf-8"))
    add("NOTICES.txt", (TEMPLATES / "NOTICES.txt").read_bytes())

    deps = build / "_deps"
    license_files = {
        "PocketLab-LICENSE.txt": ROOT / "LICENSE",
        "SDL3-LICENSE.txt": deps / "sdl3-src" / "LICENSE.txt",
        "curl-COPYING.txt": deps / "pocket_curl-src" / "COPYING",
        "MinGW-w64-runtime.txt": licenses / "crt" / "COPYING.MinGW-w64-runtime.txt",
        "winpthreads-COPYING.txt": licenses / "libwinpthread" / "COPYING",
        "GCC-COPYING3.txt": licenses / "gcc" / "COPYING3",
        "GCC-COPYING.RUNTIME.txt": licenses / "gcc" / "COPYING.RUNTIME",
    }
    for name, path in license_files.items():
        if not path.is_file():
            fail(f"license file {path} is missing")
        add(f"licenses/{name}", path.read_bytes())
    return sorted(files.items())


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--build", default=str(ROOT / "build" / "windows-native"))
    parser.add_argument("--out", default=str(ROOT / "build" / "package"))
    parser.add_argument("--revision", help="label for the zip (default: git describe)")
    args = parser.parse_args()

    build = Path(args.build)
    revision = args.revision or git("describe", "--tags", "--always", "--dirty")
    if revision.endswith("-dirty"):
        print("package_windows: warning: the working tree has uncommitted changes.",
              file=sys.stderr)
    # Entries carry the commit's time, so a rebuild of a commit gives the same zip.
    stamp = time.gmtime(int(git("log", "-1", "--format=%ct")))[:6]

    files = collect(build, mingw_licenses(), revision)
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    name = f"PocketLab-windows-{revision}"
    zip_path = out / f"{name}.zip"
    with zipfile.ZipFile(zip_path, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as zf:
        for path, data in files:
            info = zipfile.ZipInfo(f"{name}/{path}", date_time=stamp)
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o644 << 16
            zf.writestr(info, data)

    digest = hashlib.sha256(zip_path.read_bytes()).hexdigest()
    (out / f"{name}.zip.sha256").write_text(f"{digest}  {zip_path.name}\n", encoding="ascii", newline="\n")
    print(f"{zip_path} ({zip_path.stat().st_size} bytes, {len(files)} files)")
    print(f"SHA-256 {digest}")


if __name__ == "__main__":
    main()
