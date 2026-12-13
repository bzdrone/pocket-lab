# Sprites

Every sprite sheet here, where it came from and how it's laid out. Sheets
are copies: re-render them at the source and copy again when the art
changes, then update this file.

## town-sweep-units-48.png

- **Kind:** code-rendered (drawn by code; no generative model).
- **Source:** [video-toolkit](https://github.com/bzdrone/video-toolkit), commit
  `0732161e78c798e74b44e238b9525e2ecb1a8616`, still set
  `stills/2026-11-30-town-sweep-sprites`, page `sheet`, format
  `tank48` (`npm run still -- town-sweep-sprites sheet tank48`).
- **SHA-256:** `f9fa62bdef0776422acf28d98c43da8678c60fcdfd6d1cc1bd1cff4705689c6c`
- **License:** [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
  (author's own work, credit `bzdrone`, link to `video-toolkit` and the
  license, indicate changes; rendered from `video-toolkit`'s MIT code).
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
- **Source:** [video-toolkit](https://github.com/bzdrone/video-toolkit), commit
  `0732161e78c798e74b44e238b9525e2ecb1a8616`, still set
  `stills/2026-12-08-town-sweep-blocks`, page `sheet`, format
  `block88` (`npm run still -- town-sweep-blocks sheet block88`).
- **SHA-256:** `9e76803f5fdc8155d3b740ce62c609c35de96e227a03f3058f840c4a4d1540b6`
- **License:** [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
  (author's own work, credit `bzdrone`, link to `video-toolkit` and the
  license, indicate changes; rendered from `video-toolkit`'s MIT code).
- **Layout** (from the still set's README): 480 × 240, 4 columns × 2
  rows of 120 × 120 cells, with each 88 × 72 city block centred at the
  cell pivot `(60, 60)` and transparent margin for cast shadows.
  - Frames 0–7: 0 terracotta hip hall, 1 commercial flat pair, 2 twin
    ochre gables, 3 parking lot, 4 town park, 5 slate flat + orange
    gable + tree, 6 crimson gable + olive shop, 7 steel-blue depot + tan
    gable annex.

## canal-district-blocks-88.png

- **Kind:** code-rendered (drawn by code; no generative model).
- **Source:** [video-toolkit](https://github.com/bzdrone/video-toolkit), commit
  `c54d942d3205da8c11f816bcc4de7391a33f2506`, still set
  `stills/2026-12-12-canal-district-blocks`, page `sheet`, format
  `block88` (`npm run still -- canal-district-blocks sheet block88`).
- **SHA-256:** `18adef411ecb994a3230b8c0987c82007e5463c02fadae6235fd5a93dc577653`
- **License:** [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/),
  credit `bzdrone`; the rendered PNG is copied unchanged from video-toolkit.
- **Layout:** 480 × 240, 4 × 2 cells of 120 × 120 with the 88 × 72 block
  centred at (60, 60). Frames 0–7: gable rowhouses, merchant rowhouses,
  gable hall, east quay, west quay, stone bridge, café terrace, market square.

## main-street-blocks-88.png

- **Kind:** code-rendered (drawn by code; no generative model).
- **Source:** [video-toolkit](https://github.com/bzdrone/video-toolkit), commit
  `c54d942d3205da8c11f816bcc4de7391a33f2506`, still set
  `stills/2026-12-12-main-street-blocks`, page `sheet`, format
  `block88` (`npm run still -- main-street-blocks sheet block88`).
- **SHA-256:** `d697ce2a3aba9c09539e17ce9c468e5fd12c1ff9a2d13168272ebb00841ed970`
- **License:** [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/),
  credit `bzdrone`; the rendered PNG is copied unchanged from video-toolkit.
- **Layout:** 480 × 240, 4 × 2 cells of 120 × 120 with the 88 × 72 block
  centred at (60, 60). Frames 0–7: baseball diamond, schoolhouse, firehouse
  and water tower, diner, east storefronts, west storefronts, suburban
  houses, courthouse square.

## time-to-spare-car-40.png

- **Kind:** code-rendered (drawn by code; no generative model).
- **Source:** [video-toolkit](https://github.com/bzdrone/video-toolkit), commit
  `6bb49678dc3ee3c867d43df74666573195ca166e`, still set
  `stills/2026-12-10-time-to-spare-sprites`, page `sheet`, format
  `car40` (`npm run still -- time-to-spare-sprites sheet car40`).
- **SHA-256:** `d5622599402174d3203a134260619a61b7d1143cfa7a6947f50806e7390763f3`
- **License:** [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
  (author's own work, credit `bzdrone`, link to `video-toolkit` and the
  license, indicate changes; rendered from `video-toolkit`'s MIT code).
- **Layout** (from the still set's README): 1920 × 120, 32 columns × 2 rows
  of 60 × 60 cells, pivot at each cell's centre.
  - Columns are headings: column *i* faces *i* × 11.25° clockwise from
    facing right; column = `round(heading / (2π / 32)) mod 32`.
  - Rows: 0 rally car (bonnet lamps lit, light frost dusting), 1 rally car
    braking (tail lights lit).
  - Drop shadows fall bottom-right in every column.
