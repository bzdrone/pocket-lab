#!/bin/sh
# Launcher for Knulli's Ports menu (PortMaster layout). Copy this file and
# the pocketlab/ folder next to it into /userdata/roms/ports/.
DIR="$(cd "$(dirname "$0")" && pwd)/pocketlab"
cd "$DIR" || exit 1

# The firmware's SDL2 picks its own video driver (Mali fbdev on Knulli's
# H700 build); don't override it.
# Use PortMaster's controller mappings when it is installed.
for db in /userdata/roms/ports/PortMaster/gamecontrollerdb.txt \
          /roms/ports/PortMaster/gamecontrollerdb.txt; do
    if [ -f "$db" ]; then
        export SDL_GAMECONTROLLERCONFIG_FILE="$db"
        break
    fi
done

exec ./pocket_lab --scene "${1:-townsweep}" > "$DIR/pocket_lab.log" 2>&1
