#!/bin/bash
# Packages the handheld build as a Knulli/PortMaster port:
#   build/port/PocketLab.sh and build/port/pocketlab/
# Run after: cmake --build --preset handheld-arm64
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
build="$root/build/handheld-arm64"
out="$root/build/port"

[ -x "$build/pocket_lab" ] || { echo "build the handheld-arm64 preset first" >&2; exit 1; }

rm -rf "$out"
mkdir -p "$out/pocketlab"
cp "$build/pocket_lab" "$out/pocketlab/"
cp -r "$build/scenes" "$build/assets" "$out/pocketlab/"
cp "$root/scripts/port/PocketLab.sh" "$out/"
chmod +x "$out/PocketLab.sh" "$out/pocketlab/pocket_lab"
echo "port ready in $out"
