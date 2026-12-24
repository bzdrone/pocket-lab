# Pocket Lab

**[Play Pocket Lab in your browser → GitHub Pages](https://bzdrone.github.io/pocket-lab/)**

No installation or account needed. Pick a game from the menu and play solo.
Browser scores reset when you close or reload the page.

Pocket Lab is a home for small 2D games and experiments in how to build and
debug them. The games share a C++ engine and gameplay kit, with builds for
desktop, browser and handheld.

## Games

| Game | What you do |
|---|---|
| [Time to Spare](games/time_to_spare/README.md) | Race eight rally stages. Bank spare seconds and spend them on tyres or an engine upgrade. |
| [Town Sweep](games/town_sweep/README.md) | Drive a tank through three towns and clear waves of enemy tanks and buggies. |
| [Wheels Up](games/wheels_up/README.md) | Escape a city pursuit by car, on foot and by plane. |
| [Boy Band Brawl: Afterparty Tag](games/afterparty/README.md) | Build a persona and play a 3v3 foam-tag match. First to three tags wins. |

## Build and run

- [Linux and Chromebook](docs/BUILD.md#linux-and-chromebook), [Windows](docs/BUILD.md#windows-native-build-msys2-ucrt64), or [Knulli handheld](docs/BUILD.md#handheld-build-rg34xxsp-knulli): build, run and test from source.
- [Web build](docs/WEB.md): run locally, test browser multiplayer, or deploy to GitHub Pages.
- [Playtesting](docs/PLAYTESTING.md): test scenes, screenshots, replays, and local multiplayer windows.
- [Scene files and assets](docs/BUILD.md#scene-files) · [Dependency inventory](docs/DEPENDENCIES.md)

## How it fits together

- **Engine** ([`src/engine/`](src/engine/)): scenes, physics, input and drawing.
- **Kit** ([`src/features/`](src/features/)): shared gameplay such as vehicle combat, navigation and multiplayer sessions.
- **Games** ([`games/`](games/)): playable titles with their own rules, scenes and tuning.

The [project plan](PLAN.md) links to the engine, kit and game plans. The
[product-line domain analysis](docs/PLE-DOMAIN.md) explains what the games
share and where they differ.

### Engine design references

[Godot](https://godotengine.org/) inspires the scene tree, node lifecycle and
signals. [Box2D v3.2.0](https://github.com/erincatto/box2d/tree/v3.2.0) is the
reference for [physics rollback](games/town_sweep/PLAN.md#co-op-town-sweep-rollback-and-selective-prediction).
Building Pocket Lab requires neither engine.

## License and credits

Code: [MIT](LICENSE). Sprites, sound effects and music are code-rendered by
video-toolkit and licensed [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
(credit `bzdrone`): [sprites](assets/sprites/README.md), [sound effects](assets/sfx/README.md),
[music](assets/music/README.md). Dependencies keep their own licenses. See
[AI-ASSISTANCE.md](AI-ASSISTANCE.md) for how AI tools were used.
