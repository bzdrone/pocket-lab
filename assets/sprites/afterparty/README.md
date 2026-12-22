# Afterparty sprites

Code-rendered transparent RGBA sheets by **bzdrone**, copied
unchanged from [video-toolkit](https://github.com/bzdrone/video-toolkit),
`stills/2026-12-21-afterparty-sprites` (`npm run still -- afterparty-sprites`).
The source checkout was based on `6030a8d03a2a8a8180fe3b0389bb369f21ceac82`;
that commit does **not** contain the pack generator. The file hashes below
identify this export. No external artwork.

[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Credit bzdrone,
link to the source and license, and indicate changes. Resource prefix:
`res://assets/sprites/afterparty/`.

## Layout

The stage sheets are at one pixel per floor unit. The two UI sheets
use the double resolution. The walk and reaction sheets at double size
exceed 4096 pixels in height, so they are not included. The grid gives
`Sprite2D.hframes` × `vframes`. All cells are square and centred.
Keep `centered = true` and use the same foot position even in mid-jump.

| File | Pixels | Grid | Cell | Contents | SHA-256 |
|---|---:|---:|---:|---|---|
| `sheet-stage.png` | 704×528 | 8×6 | 88 | Idle, eight directions per member | `fe6668eb9b6f4cf17ae90ae53d4c5a002cf0c08aca8bea81c4ac86b46f357918` |
| `walk-stage.png` | 1408×2112 | 16×24 | 88 | Eight steps per member, two steps per row | `2a192a8a9edb10fb9a066371c1fac7129572aa278baa5666f20290693d17bb18` |
| `fire-stage.png` | 704×352 | 8×4 | 88 | Kick and return, two leads only | `552c20daa32ac547790398ef04dce70ef625002f9eadd3932585c43179e3eb80` |
| `react-stage.png` | 1856×2088 | 16×18 | 116 | Cheer and tag, three poses each | `cc9a507947e18f2e76fd36eb2fbb21505176dd7733d2dd96081206f2f979647b` |
| `portraits-double.png` | 432×216 | 6×3 | 72 | Open, blink, tagged; members across | `1c36e2f3e1d811e6e0a99833c0613b74ceba5d93f56573b219af54bee38ee62a` |
| `badges-double.png` | 288×48 | 6×1 | 48 | Personality icons | `a76d05d9565fa08e62bb8efec3c2c8b6fa36ad1b560ffd0b8699fa08f3185ba9` |
| `props-stage.png` | 528×176 | 6×2 | 88 | Floor marks, emblems, kits and case | `57926b8178169338db775e230cf56b47aba60dfa9249af8f224c90abfb1bcfb5` |
| `balls-stage.png` | 160×80 | 2×1 | 80 | Mint, amber; facing right | `d7a9ab68c541a5c0933291518f9b4c11da508dbd17c705fdf9b3c3f4ed575192` |
| `bursts-stage.png` | 576×384 | 6×4 | 96 | Mint hit, amber hit, mint miss, amber miss | `ed3cbffd19df4db25208251d24e7dcbf752f056e173a728d34ccb0ae95d5333e` |

## Frame selection

Indices are zero-based, row-major. Member `m`: Latch, Zip, Kettle, Fizz,
Purl, Noon. Heading `h`: E, SE, S, SW, W, NW, N, NE. For y down, round
`atan2(y, x) / (pi / 4)` and wrap to 0–7. Keep the last heading when
stopped. Leave sprite rotation at zero; the face and feet stay upright.

| Action | Frame | Playback |
|---|---|---|
| Idle | `8*m + h` | Kit already in hand |
| Walk | `64*m + 8*phase + h` | `floor(distance * 8 / 38) % 8` in stage units; preserve phase through turns |
| Fire | `16*m + 8*phase + h` | Latch and Zip only. Phases 0, 1 for 100 ms each, then idle |
| React | `48*m + 8*pose + h` | Cheer 0,1,2,1,0 or tagged 3,4,5,4,3 over about 0.3 or 0.4 seconds |

The baked walk faces the direction of travel. Draw the contact shadow
and team mark separately beneath the foot anchor. Do not infer a hit
from the art bounds. On the SDL3 software renderer, check clipping at
screen edges when enlarging these centred cells: in a 720×480 check at
1.75×, partially offscreen cells showed black backing, unlike the same
frames fully inside the viewport or at native scale.

- Portrait: `row * 6 + m`. Badges: Sporty, Quiet, Wise, Prankster, Foodie,
  Perfectionist.
- Props 0–3 are the two leads' ring and chevron and their thinner variants
  for the other four members. Props 4–5 are the team emblems; 6–11 are
  popper, mint fan, amber fan, mint baton, amber baton and road case.
- Ball pivot is the ball centre, not the trail. Rotate along travel.
  Bursts play once, six columns at 18 fps, centred at the projected impact.
