# Sprites

Every sprite sheet here, where it came from and how it's laid out. Sheets
are copies: re-render them at the source and copy again when the art
changes, then update this file.

## town-sweep-units-48.png

- **Kind:** code-rendered (drawn by code; no generative model).
- **Source:** [video-toolkit](https://github.com/bzdrone/video-toolkit) (working tree on top of commit `706076c`),
  still set `stills/2026-11-30-town-sweep-sprites`, page `sheet`, format
  `tank48` (`npm run still -- town-sweep-sprites sheet tank48`).
- **SHA-256:** `f9fa62bdef0776422acf28d98c43da8678c60fcdfd6d1cc1bd1cff4705689c6c`
- **License:** the author's own work, rendered from video-toolkit's MIT
  code. (Video-toolkit's license section covers its code and rendered
  videos, but doesn't yet mention rendered still sheets.)
- **Layout** (from the still set's README): 1184 × 518, 16 columns × 7
  rows of 74 × 74 cells, pivot at each cell's centre.
  - Columns are headings: column *i* faces *i* × 22.5° clockwise from
    facing right; column = `round(heading / (2π / 16)) mod 16`.
  - Rows: 0 player tank hull, 1 player tank turret, 2 enemy tank hull,
    3 enemy tank turret, 4 buggy body, 5 buggy gun, 6 items (columns
    0–3: rapid fire, triple shot, bonus star, repair).
  - Turrets and guns share the hull's pivot. Hull shadows fall
    bottom-right in every column.

## town-sweep-blocks-88.png

- **Kind:** code-rendered (drawn by code; no generative model).
- **Source:** [video-toolkit](https://github.com/bzdrone/video-toolkit) (working tree on top of commit `706076c`),
  still set `stills/2026-12-08-town-sweep-blocks`, page `sheet`, format
  `block88` (`npm run still -- town-sweep-blocks sheet block88`).
- **SHA-256:** `9e76803f5fdc8155d3b740ce62c609c35de96e227a03f3058f840c4a4d1540b6`
- **License:** the author's own work, rendered from video-toolkit's MIT
  code.
- **Layout** (from the still set's README): 480 × 240, 4 columns × 2
  rows of 120 × 120 cells, with each 88 × 72 city block centred at the
  cell pivot `(60, 60)` and transparent margin for cast shadows.
  - Frames 0–7: 0 terracotta hip hall, 1 commercial flat pair, 2 twin
    ochre gables, 3 parking lot, 4 town park, 5 slate flat + orange
    gable + tree, 6 crimson gable + olive shop, 7 steel-blue depot + tan
    gable annex.
