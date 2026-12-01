# Sprites

Every sprite sheet here, where it came from and how it's laid out. Sheets
are copies: re-render them at the source and copy again when the art
changes, then update this file.

## town-sweep-units-48.png

- **Kind:** code-rendered (drawn by code; no generative model).
- **Source:** [video-toolkit](https://github.com/bzdrone/video-toolkit), commit `ccfeb3e`, still set
  `stills/2026-11-30-town-sweep-sprites`, page `sheet`, format `tank48`
  (`npm run still -- town-sweep-sprites sheet tank48`).
- **SHA-256:** `fd0df73bee9bf4b8146fc12389208ff3dcd7c05d14c0faa753aea48bb6ea5f90`
- **License:** the author's own work, rendered from video-toolkit's MIT
  code. (Video-toolkit's license section covers its code and rendered
  videos, but doesn't yet mention rendered still sheets.)
- **Layout** (from the still set's README): 1184 × 518, 16 columns × 7
  rows of 74 × 74 cells, pivot at each cell's centre.
  - Columns are headings: column *i* faces *i* × 22.5° clockwise from
    facing right; column = `round(heading / (2π / 16)) mod 16`.
  - Rows: 0 player tank hull, 1 player tank turret, 2 enemy tank hull,
    3 enemy tank turret, 4 buggy body, 5 buggy gun, 6 items (columns
    0–2: rapid fire, triple shot, bonus star).
  - Turrets and guns share the hull's pivot. Hull shadows fall
    bottom-right in every column.
