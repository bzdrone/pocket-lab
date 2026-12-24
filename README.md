# Pocket Lab

A home for small 2D games and experiments in how to build and debug them.

## What drives Pocket Lab

Pocket Lab is a place to make small games worth playing and see where the
work leads.

**Pocket** is about keeping the work portable and manageable. A Chromebook
and a handheld make it possible to develop and play away from the desk.
Keeping the games and tools small also makes them easier to understand and
change, so trying an idea doesn’t have to become a project of its own.

**Lab** is about exploring ideas in games that are worth making in their own
right. A small game can be a place to try a multiplayer idea, build a
debugging tool, or find a concrete way to explain a software design problem.
It’s also a way to see what making and releasing games on a small scale
might grow into.

## Product line

Pocket Lab is being built as a small software product line, using
product line engineering (PLE): a shared platform serves a family of
real-time 2D games, and each game picks the features it needs. The
repository uses three everyday terms:

- **Engine:** lower-level services such as scenes, physics, input and
  drawing (`src/engine/`).
- **Kit:** shared gameplay features such as vehicle combat and teams
  (`src/features/`).
- **Game:** a playable title, such as Town Sweep, with its own rules,
  scenes and tuning (`games/`).

The engine and kit together form the platform. "Domain" means the PLE
domain: the family of games the platform serves. The
[PLE domain analysis](docs/PLE-DOMAIN.md) records the scope, terms and
feature model; other files in `docs/` analyse single areas such as
weapons and vehicles. The [project plan](PLAN.md) links to the
[engine](src/engine/PLAN.md), [kit](src/features/PLAN.md) and individual
game plans.

## Engine design references

Pocket Lab implements its own C++ engine. [Godot](https://godotengine.org/)
inspires the scene tree, node lifecycle and signals. Erin Catto’s
[Box2D v3.2.0](https://github.com/erincatto/box2d/tree/v3.2.0) is the
design reference for [physics rollback](games/town_sweep/PLAN.md#co-op-town-sweep-rollback-and-selective-prediction).
We study how it restores a world, keeps collision data consistent when a
game moves a body, and tests that simulation resumes correctly. Building
Pocket Lab requires neither engine.

## Build and run

Needs CMake (3.25 or later), Ninja and a C++20 compiler.

```sh
cmake --preset native-debug            # configure (debug, with sanitizers)
cmake --build --preset native-debug    # build
ctest --preset native-debug            # run the tests
./build/native-release/pocket_lab      # open the window (after a release build)
./build/native-release/pocket_lab --scene townsweep      # three towns
./build/native-release/pocket_lab --scene time_to_spare  # eight-stage rally
./build/native-release/pocket_lab --scene wheels_up     # Wheels Up escape run
./build/native-release/pocket_lab --scene afterparty    # Boy Band Brawl: Afterparty Tag
./build/native-debug/pocket_lab --headless --scene side   # no window, scripted input
./build/native-debug/pocket_lab --headless --scene townsweep --frames 1800 --fire  # ...only holding fire
```

The first configure downloads SDL 3.4.2 (checksum-pinned) and builds it
statically inside `build/`. On Debian it needs the X11 and Wayland
development packages SDL lists in its Linux README; on this Chromebook
the missing ones were `libwayland-dev libxkbcommon-dev libdecor-0-dev
libxss-dev libdbus-1-dev`. Configure with `-DPOCKET_WITH_SDL3=OFF` for
a headless-only build with no download.

Use `native-release` for an optimised build.

### Windows native build (MSYS2 UCRT64)

Use the `windows-native` (Release) or `windows-debug` (Debug) CMake
presets from an MSYS2 UCRT64 shell, PowerShell (with MSYS2 UCRT64 on
`PATH`), or any shell shortcut/function:

```sh
cmake --preset windows-native                  # configure
cmake --build --preset windows-native          # build
ctest --preset windows-native                  # run the tests
cmake --workflow --preset windows-native       # configure, build, and test
./build/windows-native/pocket_lab.exe --scene townsweep
```

The Windows configure also downloads curl 8.24.0 (checksum-pinned) and
builds it statically for the optional online sign-in; see
[Online sign-in](#online-sign-in). Configure with `-DPOCKET_WITH_CURL=OFF`
for a Windows build with no network code.

Replace `windows-native` with `windows-debug` for a debug build. The
[workflow helper](#workflow-helper) wraps these presets for MSYS2 and
Git Bash:

```sh
scripts/pl build                             # configure (if needed) and build
scripts/pl test                              # build and run the CTest suite
scripts/pl run townsweep                     # build and launch townsweep
scripts/pl run side --frames 60 --headless
```

### Web build

**Play it at <https://bzdrone.github.io/pocket-lab/>.** The game also runs in
a browser, compiled with Emscripten. The published page plays every game
offline. A page you build and serve yourself can also
[join a room](#joining-a-room-from-a-browser) on the same network and offer
[guest sign-in](#signing-in-from-a-browser).
Records last until the page closes, since saves aren't kept yet.

Install the [Emscripten SDK](https://emscripten.org/docs/getting_started/downloads.html),
7.0.5 or later, in `~/emsdk` or set `EMSDK` to its folder. It doesn't need
to be on `PATH`. On Windows the build runs natively, without WSL.

```sh
scripts/pl build web                         # writes build/web/site/
scripts/pl run web                           # build, serve on this computer only and open it
scripts/pl run web townsweep                 # open one game directly
node scripts/check_web.mjs --scene townsweep --keys 1000,KeyD:900 --shot build/web/check.png
```

`build/web/site/` holds all a web host needs. The page must come from a
server: a browser won't load the game from a file.
[scripts/check_web.mjs](scripts/check_web.mjs) plays keys in headless Chrome,
saves a screenshot and fails if the page reported an error. It can also slow
the downloads or fail one, and measure the sound. The unit tests run in the
native builds.

The menu needs about 3 MB. Images and sounds are in banks, one file each, that
download when a game first needs them:
[banks.json](src/platform/web/banks.json) says which files and scenes belong
to each, and [scripts/pack_banks.py](scripts/pack_banks.py) packs them. A
game waits for its own bank, and starts without its music, which plays once
it arrives. The build stops if a new image or sound belongs to no bank.

#### Signing in from a browser

A page offers sign-in only if its `<html>` tag has `data-online`. The sign-in
is kept in the browser's storage, which every page at the same address can
read, so add it only where the game has the address to itself. The service's
[privacy policy](https://login.battlestuffsgv.net/privacy) says what it stores
and who sees it. The
development service accepts only listed addresses. For testing, those are
`http://localhost:8081` and `http://localhost:8082` (not `127.0.0.1`). Other
projects use them too, so both commands take whichever is free:

```sh
scripts/pl run web --online
node scripts/check_web.mjs --online --scene online --keys 800,Enter,6000 --delete-guest
```

The second command signs in as a new guest in headless Chrome and then
deletes that guest from the service. To use a service on your own computer
that accepts the page's address, add `--service http://localhost:8080` to it,
or `&service=http://localhost:8080` to the page's link.

`scripts/pl package web` writes a page for a host of our own to
`build/package/web/`, without sign-in unless `--online` is added. It holds a
flat `site/` folder to serve, and
`artifact.json`, which lists each file's size and SHA-256. It publishes
nothing. The host must send the policy in
[content-security-policy.json](src/platform/web/content-security-policy.json)
with every file. To check a package under it, and test the scripts:

```sh
node scripts/check_web.mjs --dir build/package/web/site --policy src/platform/web/content-security-policy.json
python -m unittest tests/test_pack_banks.py tests/test_package_web.py tests/test_serve_web.py
```

#### Joining a room from a browser

A room hosted by the native game takes browser players on the same port,
over WebSockets. A browser player needs no account, but can't host or see
the server list, so they need the room's address:

1. On the hosting computer, run `scripts/pl run web --lan`. It prints a link
   such as `http://192.168.1.20:8090/?join=192.168.1.20&name=YOU`.
2. Host a room in the native game: `SERVERS`, then `HOST ROOM`.
3. Open the link on another device on the network, with your name in it. Add
   `:PORT` to the `join` address if the room isn't on port 6869.

The host accepts browsers only from pages on the player's own computer and
pages served from the host's own address. `--web-origin URL` on the native
game lets in another page, and can be repeated. A page served over HTTPS
also needs the browser's permission to reach the local network, and can't
reach a room over the internet.

[scripts/check_web_room.mjs](scripts/check_web_room.mjs) starts a native
host, joins it from headless Chrome and has both play themselves:

```sh
node scripts/check_web_room.mjs --bin build/windows-native/pocket_lab.exe --scene townsweep
```

The [Web page workflow](.github/workflows/web.yml) builds the page on GitHub,
plays each game in headless Chrome and publishes the page on GitHub Pages.
It runs only by hand from `main`, so a push never changes the published page.
The page carries [NOTICES.txt](src/platform/web/NOTICES.txt) and the license
texts for Pocket Lab's code, SDL3 and Emscripten's libraries.

### Windows releases

`scripts/pl package windows` builds `windows-native` and writes
`build/package/PocketLab-windows-REV.zip` and its `.sha256`, where REV is
`git describe` (with `-dirty` for uncommitted changes). The zip holds the game,
its three MinGW runtime DLLs, the scenes and assets, a player
[README.txt](scripts/windows/README.txt), [NOTICES.txt](scripts/windows/NOTICES.txt)
and the license texts for Pocket Lab's code, curl, SDL3 and the MinGW-w64 and
GCC runtimes, which giving the build to others requires. It takes nothing else from the build
folder: no tests, saves or credentials. A rebuilt commit gives a zip with the
same entries and timestamps. The packager is
[scripts/package_windows.py](scripts/package_windows.py).

The [Windows release workflow](.github/workflows/windows-release.yml) does the
same on a GitHub Windows runner with MSYS2 UCRT64, after the tests pass.
Pushing a tag `v*` publishes the zip and its `.sha256` as a GitHub release;
running the workflow by hand keeps them as a 14-day workflow artifact.
Pocket Lab is public, so a tagged release is public too. Pushing only the
`main` branch does not publish a release.

### Workflow helper

`scripts/pl` works in MSYS2, Git Bash and Linux (including WSL). To call
it as `pl` from any directory, add a function to `~/.bashrc`:

```sh
pl() { "/path/to/pocket-lab/scripts/pl" "$@"; }
```

On Windows it finds UCRT64 under
`/ucrt64/bin` in MSYS2 or in the default MSYS2 installation from Git Bash.
For a custom installation in Git Bash, add its `ucrt64/bin` directory
to `PATH`.

The helper wraps the build, test, run and handheld workflows.
`pl run` and `pl afterparty` build only the shared `pocket_lab` target and
its dependencies. The scene changes, not the executable. Use `pl test`
to build the test programs and run CTest in the same preset.

```sh
scripts/pl help
scripts/pl build
scripts/pl test
scripts/pl run menu
scripts/pl afterparty                  # shortcut for scripts/pl run afterparty
scripts/pl run wheels_up_flight        # direct-launch flight practice
scripts/pl run menu local-gs
scripts/pl party 4
scripts/pl party 4 --autoplay
scripts/pl party replay 2 --gdb
scripts/pl build web
scripts/pl run web
scripts/pl build retro
scripts/pl package retro
scripts/pl package windows
scripts/pl copy //host/share/roms/ports
scripts/pl create login handheld
scripts/pl copy login handheld
scripts/pl copy login
scripts/pl show login
scripts/pl check login
```

`copy` packages the existing handheld build and overwrites matching files
at the destination; it does not rebuild first. Optional `PL_PRESET`,
`PL_SCENE`, `PL_LOCAL_URL`, `PL_RG_HOST` and `PL_RG_PORTS` defaults can
be set in an ignored `local/pl.env` or the environment. The local file is
sourced as shell code, so use only a trusted file. For Bash tab
completion, source `scripts/pl-completion.bash` in the current shell or
in `~/.bashrc`. `create login`, `copy login`, `show login` and
`check login` wrap [scripts/online_login.py](scripts/online_login.py)
(standard-library Python 3.9+) to mint, copy, inspect locally and verify
saved `ONLINE` sign-ins (see [Online sign-in](#online-sign-in)).
`PL_SAVE_DIR` overrides the computer's save directory used by these
commands.

### Handheld build (RG34XXSP, Knulli)

The handheld build uses the SDL2 platform (`src/platform/sdl2/`), not
SDL3: Knulli's H700 build has no DRM/KMS and drives the GPU through a
Mali fbdev driver, which only the firmware's own patched SDL2 supports.
SDL2 2.30.12 (the version Knulli ships) is built only to link against;
the binary loads the firmware's `libSDL2-2.0.so.0`, and the port does
not bundle SDL. SDL3 stays the platform for desktop and tablet, for its
pen and touch support.

The [workflow helper](#workflow-helper) wraps the handheld CMake preset:

```sh
scripts/pl build retro       # configure and build
scripts/pl package retro     # package the existing build into build/port/
scripts/pl copy              # package the existing build and copy it to the handheld
```

From MSYS2 or Git Bash, `build retro` and `package retro` run in the
default WSL distribution, which needs the cross-compiler below; from WSL
or Linux they run directly. The build goes to `build/handheld-arm64/`.
`copy` recreates `build/port/` and copies it to the handheld's Samba Ports
directory, overwriting matching files. The destination is
`//PL_RG_HOST/share/roms/ports`, with the handheld's network name from
`PL_RG_HOST` in `local/pl.env`; to use another, set `PL_RG_HOST` or
`PL_RG_PORTS`, or pass the directory: `scripts/pl copy DIR`.
It does not rebuild first. No SSH is needed.

The handheld workflow cross-compiles to ARM64 Linux from WSL (Ubuntu) or
any Debian-style machine. One-time setup:

```sh
sudo apt install g++-aarch64-linux-gnu cmake ninja-build
```

```sh
cmake --preset handheld-arm64
cmake --build --preset handheld-arm64
scripts/package_port.sh               # writes build/port/
```

Copy `build/port/PocketLab.sh` and `build/port/pocketlab/` to
`/userdata/roms/ports/` on the SD card (or over SSH), then update the game
lists on the device; Pocket Lab appears under Ports. The launcher writes
`pocketlab/pocket_lab.log`, whose first line shows the SDL version, video
driver and renderer (with "accelerated" when the GPU draws), and lists
gamepads, including any SDL could not map. `PocketLab.sh` opens the
`menu` picker by default so you can choose a game or quit. Controls:
d-pad or left stick moves, south button jumps/fires/accelerates/selects,
east and west buttons fire/brake/handbrake, Start restarts (or pauses in
scenes with `PauseMenu`), and Select or Menu (Guide) pauses or returns to
the menu from a launched game and quits from the menu.

The libstdc++ and libgcc are linked statically, so the binary needs only
the device's C library and SDL2: glibc 2.38 or later when built on Ubuntu
24.04 (Knulli's build uses 2.40; check with `ldd --version` on the
device). If it fails to start with a `GLIBC_x.y not found` error, build
in an older distribution release. One-shot WAV SFX (`assets/sfx/`) and
background music/fanfares (`assets/music/`) play through SDL's audio
mixer; tank engine loop audio is planned separately.

To try the SDL2 platform on a desktop, configure with
`-DPOCKET_WITH_SDL3=OFF -DPOCKET_WITH_SDL2=ON`. Its `--screenshot` saves
a BMP.

### Dependency inventory

| Dependency | Upstream and release | Resolved commit | Advisories |
|---|---|---|---|
| SDL3 | [libsdl-org/SDL, `release-3.4.2`](https://github.com/libsdl-org/SDL/releases/tag/release-3.4.2) | `683181b47cfabd293e3ea409f838915b8297a4fd` | [SDL security advisories](https://github.com/libsdl-org/SDL/security/advisories) |
| SDL2 (handheld) | [libsdl-org/SDL, `release-2.30.12`](https://github.com/libsdl-org/SDL/releases/tag/release-2.30.12) | `8236e01a9f758d15927624925c6043f84d8a261f` | [SDL security advisories](https://github.com/libsdl-org/SDL/security/advisories) |
| stb_image (handheld) | [nothings/stb, `stb_image.h` v2.34](https://github.com/nothings/stb/blob/6b5799bae8a1fe3792691ef4b72ae26434c3e799/stb_image.h) (no releases) | `6b5799bae8a1fe3792691ef4b72ae26434c3e799` | [Upstream advisories](https://github.com/nothings/stb/security/advisories), [GHSL-2023 reports](https://github.com/nothings/stb/issues?q=GHSL) |
| curl (Windows, handheld / Linux) | [curl/curl, `curl-8_24_0`](https://github.com/curl/curl/releases/tag/curl-8_24_0) | `e84766b621302deca6061aa5687a24e73bfaabbe` | [curl security advisories](https://curl.se/docs/security.html) |
| mbedTLS (handheld / Linux) | [Mbed-TLS/mbedtls, `mbedtls-3.6.8`](https://github.com/Mbed-TLS/mbedtls/releases/tag/mbedtls-3.6.8) | `82e69999f91126589a28b70dd75b69fbcabe2711` | [Mbed TLS security advisories](https://mbed-tls.readthedocs.io/en/latest/security-advisories/) |
| Emscripten SDK (web) | [emscripten-core/emsdk, `7.0.5`](https://github.com/emscripten-core/emsdk/releases/tag/7.0.5) | emsdk `5ae2b4675db7bf3f066f9b2c74f6e45837e2c0dd`, emscripten `8a4769663e53a3b44b1da03809cb079b45e032a4` | [Upstream advisories](https://github.com/emscripten-core/emscripten/security/advisories) |
| actions/checkout (CI) | [actions/checkout, `v7.0.1`](https://github.com/actions/checkout/releases/tag/v7.0.1) | `3d3c42e5aac5ba805825da76410c181273ba90b1` | [Upstream advisories](https://github.com/actions/checkout/security/advisories) |
| msys2/setup-msys2 (CI) | [msys2/setup-msys2, `v2.34.0`](https://github.com/msys2/setup-msys2/releases/tag/v2.34.0) | `3c51bf698df1e37b2261f53cb67797b97761185c` | [Upstream advisories](https://github.com/msys2/setup-msys2/security/advisories) |
| actions/upload-artifact (CI) | [actions/upload-artifact, `v7.0.2`](https://github.com/actions/upload-artifact/releases/tag/v7.0.2) | `cf430e030ddbb5b0abf93d22962f4752f3646cd9` | [Upstream advisories](https://github.com/actions/upload-artifact/security/advisories) |
| actions/upload-pages-artifact (CI) | [actions/upload-pages-artifact, `v5.0.1`](https://github.com/actions/upload-pages-artifact/releases/tag/v5.0.1) | `184611a949513b20f61dfa428290541c8711cfdf` | [Upstream advisories](https://github.com/actions/upload-pages-artifact/security/advisories) |
| actions/deploy-pages (CI) | [actions/deploy-pages, `v5.0.1`](https://github.com/actions/deploy-pages/releases/tag/v5.0.1) | `368f82528645a54fb793d4d04e342629a3f51346` | [Upstream advisories](https://github.com/actions/deploy-pages/security/advisories) |
| yaml-cpp (opt-in) | [jbeder/yaml-cpp, fix after `yaml-cpp-0.9.0`](https://github.com/jbeder/yaml-cpp/commit/8b2e6ba3288de15ed7a61d5c89cde2ed47327c1e) | `8b2e6ba3288de15ed7a61d5c89cde2ed47327c1e` | [Upstream advisories](https://github.com/jbeder/yaml-cpp/security/advisories), [CVE-2026-75432](https://security-tracker.debian.org/tracker/CVE-2026-75432) |

curl is built statically, HTTP and HTTPS only, and with no optional libraries
(no zlib, brotli, zstd, HTTP/2 or IDN). On Windows it uses Windows' own TLS
(Schannel) and certificate store; on the handheld (and opt-in Linux builds via
`-DPOCKET_WITH_CURL=ON`) it uses static mbedTLS 3.6.8 (LTS) and the system CA
bundle (`/etc/ssl/certs/ca-certificates.crt`, overridable via `CURL_CA_BUNDLE`
or `SSL_CERT_FILE`). Its release archive's
signature was verified against Daniel Stenberg's key
`27EDEAF22F3ABCEB50DB9A125CC908FDB71E12C2`, and its SHA-256 matches the
digest GitHub publishes for the release. OSV returned no matches for the
tag's commit (2026-12-11); 8.24.0 fixes the Schannel advisories published
with it. **License:** the curl license, an MIT-style license that allows
commercial use. Two files (`inet_ntop.c`, `inet_pton.c`) are ISC, also
permissive. Both require keeping their copyright and permission notices
with every copy, so any build shipping curl to others must ship curl's
`COPYING` file; the authors' names may not be used to promote the game.

mbedTLS 3.6.8's archive SHA-256 matches both `mbedtls-3.6.8-sha256sum.txt`
and the digest GitHub publishes for the release. OSV returned no matches for
the tag's commit, and GitHub lists no published advisories for it (2026-12-19).
**License:** dual-licensed under Apache-2.0 or GPL-2.0-or-later; Pocket Lab
uses it under Apache-2.0.

The Emscripten SDK is installed separately, not downloaded by CMake, which
refuses releases older than 7.0.5. OSV returned no matches for the
emscripten commit, and GitHub lists no published advisories for it
(2026-12-23).

The SDL3 and SDL2 archives, stb_image and their SHA-256 pins are in
[CMakeLists.txt](CMakeLists.txt). The SDL2 archive's release signature
was verified against Sam Lantinga's key
`1528635D8053A57F77D1E08630A59377A7763BE6` (the key Debian ships for
libsdl2 and Arch lists for sdl2). stb has no signed releases; it is
pinned by commit and file hash, and built with only its PNG decoder
(`STBI_ONLY_PNG`), loading only this project's own assets.

[src/platform/sdl2/SDL_render_debug_font.h](src/platform/sdl2/SDL_render_debug_font.h)
is an unmodified copy of SDL 3.4.2's 8×8 debug font (zlib license, glyphs
public domain), so debug text looks the same under SDL2.
The GitHub Actions run only in the
[Windows release](.github/workflows/windows-release.yml) and
[Web page](.github/workflows/web.yml) workflows, pinned by full commit SHA.
OSV returned no matches for any of their commits, and none has a published
GitHub advisory (2026-12-12; the two Pages actions 2026-12-23). The Windows
runner installs MSYS2's current UCRT64 GCC, CMake, Ninja and Python packages,
and the web runner uses Ubuntu's Ninja and its own CMake, Node and Chrome;
none of these are pinned.
See [AGENTS.md](AGENTS.md#dependency-security) for the pinning and advisory
review process.

`-DPOCKET_WITH_YAML_CPP=ON` fetches and builds the pinned dependency.
The runtime game loader is pending.

### Scene files

Scenes are text files in `scenes/` and `games/town_sweep/scenes/`, in a format inspired by Godot's
`.tscn`: `[node name= type= parent=]` sections in tree order, each with
`key = value` properties. `--scene NAME` loads `scenes/NAME.scene` from
next to the executable (CMake copies the folder there on every build);
a path to any `.scene` file works too. Values are numbers, `true`/
`false`, `"strings"`, `Vector2(x, y)`, `Color8(r, g, b[, a])` (0-255),
`Color(r, g, b[, a])` (0-1), and shapes `Rectangle(w, h)` and
`Circle(r)`. A mistake stops loading with the file and line, for
example `scenes/side.scene:23: Block 'Ground' has no property 'colour'
that takes Color8(70, 90, 60)`.

Layout and settings live in the scene file; behaviour lives in C++ node
types registered by name (`Runner`, `Patroller`, `Tank`, `Block`,
`Pickup`, ...), the way a Godot script is attached to a node.

Unit scenes in `games/town_sweep/scenes/units/` (`enemy_tank`, `buggy`) are instanced at
runtime by waves, like Godot's `load(path).instantiate()`.

### Sprites and assets

Images live in `assets/`, copied next to the executable with the scenes.
Paths starting `res://` mean that folder, as in Godot:
`texture = "res://assets/sprites/town-sweep-units-48.png"`. A `Sprite2D`
draws one frame of a sheet (`hframes` × `vframes`). For pre-rotated
sheets, the node stays unrotated and code picks the frame from the
heading, as the top-down tank does.

Sprite sheets come from video-toolkit's sprite-sheet process.
`assets/sprites/README.md` records each sheet's source, checksum and
layout; re-render, copy and update it when the art changes.

### Screenshots

`pocket_lab --scene townsweep --screenshot shot.png --frames 30` opens the
window, saves frame 30 as a PNG and quits: a way to check what the game
draws without watching it.

### Local replay experiment (SDL3)

Desktop SDL3 starts recording at launch for the main menu and built-in
game scenes. Menu navigation, game changes, retries and visits to Online
stay in one session. Quit normally or open **Replays** from the menu
with T, Tab, the left shoulder button or a click to finish the recording.

- The newest recording appears first. Use up/down to select, left/right
  to page and Enter, Space or the south button to play. You can tap a row.
- Playback starts in a fresh game world inside the same window. Esc,
  the east button, Select or the Stop area on the bottom right returns
  to the library.
  Back from the library starts a new session at the main menu.
- Playback and browsing are outside capture. The library also opens older
  automatic Wheels Up recordings. Use `--no-auto-record` to browse without
  recording. Headless runs, screenshots and SDL2 builds skip capture.
- Sessions record what the outside world answered, at the call that
  asked: each socket call's result and received bytes, the local address
  lookup, the account's view of each finished online request, saves and
  the local clock. Playback answers from the recording and never opens a
  socket, sends a request or touches a file, so a hosted or joined room
  plays back as it ran. Access and refresh tokens are never recorded;
  player IDs, display names, addresses and service replies are, so check
  a recording before you share it.
- Opening **Replays** leaves any room, settles any request in progress and
  holds score reporting until you return to the menu.

Look in `replays/auto/` under the save directory (on Windows,
`%APPDATA%\PocketLab\replays\auto`, or under `--save-dir DIR`).
Files stay local. At session start and finish the game keeps up to 20
newest automatic recordings totalling at most 100 MiB. An individual
capture over that limit is abandoned. Interrupted automatic files ending
in `.part` expire after 24 hours. To keep a favourite, copy it elsewhere
or rename it outside the `session-<digits>.replay` and legacy
`wheels-up-<digits>.replay` patterns. Cleanup
checks both the filename and automatic recording header. Explicit
recordings and traces are excluded.

To play the newest run from PowerShell with the same build and content:

```powershell
$recent = Get-ChildItem "$env:APPDATA\PocketLab\replays\auto" -Filter 'session-*.replay' |
    Sort-Object LastWriteTime -Descending | Select-Object -First 1
if ($recent) { .\build\windows-native\pocket_lab.exe --replay $recent.FullName }
```

Manual recording and playback work with `--scene wheels_up` and
`--scene townsweep` (the original Old Town arena). Press Esc or the
controller's Back button to finish. Recording overwrites the named file.

```sh
pocket_lab --scene wheels_up --record build/chase.replay
pocket_lab --scene wheels_up --replay build/chase.replay
pocket_lab --scene townsweep --record build/town-run.replay > build/town-record.txt
pocket_lab --scene townsweep --replay build/town-run.replay > build/town-replay.txt
```

Version 2 captures frame timing, bound keyboard input and the active
gamepad's logical buttons, sticks, triggers and connection changes.
Playback works without a controller. The reader also accepts version 1
keyboard recordings. Automatic version 3 sessions add the start scene,
visited screens, duration, online state and mouse, touch and pen input.
Version 4 adds the outside answers above; version 3 sessions still play
back offline. Use the same executable, scene content and machine.
Explicit recording runs in a window with saves and online services
disabled. Compare `replay probe:` lines every 60 frames and at exit.
Wheels Up reports the controlled body's position and heading. The
simulation trace examples below use Old Town's instrumentation.

#### Trace comparison

Run the same recording twice to create a reference trace and check it:

```sh
pocket_lab --scene townsweep --replay build/town-run.replay --record-trace build/town-ref
pocket_lab --scene townsweep --replay build/town-run.replay --validate-trace build/town-ref
```

The prefix names two files, `build/town-ref.sim.trace` and
`build/town-ref.local.trace`. The simulation stream samples active vehicle
position and health and bot RNG draws. The local stream samples elapsed
time and physics step count for each rendered frame. Both use exact,
ordered bytes. Validation reports the first differing sample with the
frame, tick, payload byte offset, and expected and actual bytes. It
exits unsuccessfully if a trace ends early or has data left over.

`--record-trace` also works alongside `--record`. To add trace calls
while investigating a difference, regenerate the reference trace with the
new calls in place. The input recording itself is separate; if the replay
boundary hasn't changed, it can be used again.

#### Several windows

`scripts/pl party [N]` builds the debug preset and opens N windows (2 to
4, default 4) on this computer, each with its own save directory
`build/party/p<K>` and its own `--server-port`. The first run signs each
window in as a new guest on the development service (`--service-url URL`
picks another, such as a local game service). The windows are packed
together from the upper left of the display: two side by side, three or
four in two rows. Window 1 hosts a room with a fresh name, the others
find and join it, and once all are in the room opens the rally
(`--room-scene NAME` for another game). Each window records its own
session; `scripts/pl party replay K` plays window K's newest recording
alone, and `--gdb` runs it under GDB. The launch options behind this are
`--host-room NAME --players N` and `--join-room NAME`, recorded with the
session so playback meets the room the same way.

`--window-tile K/N` does the tiling, and works for any windows you start
yourself: it places this one as window K of N (up to 4) and puts the
number in its title. The window keeps its normal 720×480, so the picture
isn't scaled, and shrinks only if that doesn't fit. It uses the display
the window opens on, less the taskbar. Desktops that don't let programs
place their own windows, such as Wayland, may ignore it.

Add `--autoplay` (`scripts/pl party 4 --autoplay`) and every window plays
itself: the rally driver presses the same actions a keyboard player uses,
steering with the kit's `PathFollower` along the stage, fits the next
surface's tyre in the Service Park when it can, readies up, and after the
final standings returns to the room. In solo play it starts a new rally.
Town Sweep (`--room-scene townsweep`) is played by the bot that drives its
enemies, in a role of its own; the host starts the next tour. Autoplay is
recorded with the session too.

To playtest with bots, take over any window: click it and press a game
control. It is yours at once, and stays yours until the window loses the
keyboard; then its bot plays on. Clicking alone, Esc, P and F1 don't take
over. The title says who is playing, and only the window you are in is heard.
Take window 2, 3 or 4 to play as a client; window 1 is the host. Closing
window 1 closes the others, each saving its recording.

```sh
scripts/pl party 4 --autoplay                            # rally
scripts/pl party 2 --room-scene townsweep --autoplay     # Town Sweep
```

`--replay FILE --screenshot OUT --frames N` saves what the window showed
at frame N, then stops. Debug builds stop in the debugger when one frame
runs over two seconds and print a warning without one (on Windows, GDB
stops in the watchdog's thread: `thread 1` then `bt` shows the frame).
`--watchdog SECONDS` changes the limit, and 0 turns it off.

### Test scenes

The window shows the 720×480 game screen, letterboxed to fit if the
window is resized. Esc quits; F1
shows the collision shapes (blue static, orange characters, green
areas, white tops on one-way platforms) and Town Sweep's road graph.
The bottom line shows the video driver and how many pen, touch and mouse
events have arrived.

- **`menu`** opens by default on desktop and handheld. Time to Spare,
  Town Sweep, Wheels Up, Boy Band Brawl: Afterparty Tag and Input Test
  share one screen. Use up/down to move and Enter, Space or the south
  face button to play. Click or tap any title or button directly.
  E or the north face button opens
  Online. T or the left shoulder button opens [Replays](#local-replay-experiment-sdl3)
  on SDL3. Esc, Select or Guide quits from the main menu. Prompts start
  with keyboard controls, even with a pad attached. Plugging in a pad
  after launch or using one switches the prompts to gamepad controls.
- **Menu controls** — Enter, Space or the south face button accepts a
  selection. In Online, Servers, Room and Replays, use the upper-right
  Back button, Esc, the east face button, Select or Guide to return to
  the main menu. Cancel resumes play when paused. In Room, Back keeps
  you connected. Choose Leave Room or Close Room to end the session.
- **Servers** — Once signed in, press B on the keyboard or the right
  shoulder button to browse rooms. Use up/down to move through the
  list, scroll with the mouse wheel, swipe the list or drag the scrollbar.
  Release over a row to select it. The same shortcut reopens an active room.
  Players connect to the host directly, without encryption, so play with
  people you trust; see [what a room does not protect](docs/SERVER-BROWSER.md#what-a-room-does-not-protect).
- **`afterparty`** is [Boy Band Brawl: Afterparty Tag](games/afterparty/README.md),
  an offline 3v3 match. Pick a role, two traits and a habit with the
  arrows and Enter. Move with WASD and hold Space to fire. First to
  three tags wins.
- **`wheels_up`** starts on foot. Steal the Bruiser with E or the top face
  button, evade city patrols and break into Halberd Field. Use the same
  button to get out and board the Strix. Take off and bank back over Port
  Calloway to finish.
  The score follows the chase, base alert and flight. Engines, sirens and
  the alarm fade independently. Use `wheels_up_flight` to practice from
  the apron without pursuit.
  See the [Wheels Up README](games/wheels_up/README.md).
- **`side`** (direct-launch test fixture): a yard twice the screen's width, with
  the camera following the player. Move with the arrows or A/D, jump
  with Space, W or Up, and pause with `Esc`, `P`, `Start`, `Select`, or
  `Menu` (Guide) (`PauseMenu` is opt-in per scene). The shed and garage
  roofs are jump-through; the fence is too tall to jump from the ground,
  so the way past it is off the garage roof to reach the leaf pile orb
  and clear the yard (`"YARD CLEAR"`). A patroller on the garage roof
  costs a life. On a touch screen, touch the top band to jump and hold
  the left or right half to move.
- **`townsweep`** (the menu's Town Sweep entry): clear four waves of
  enemy tanks and buggies in each of Old Town, Canal District and Main
  Street USA. Score carries over; between towns you get a fresh tank and
  recover one life, up to three. Clear all three for `TOUR CLEAR`; losing
  your last life ends the tour. R, Enter or a tap starts over. Left/right
  turn the tank, up/down drive it, and Space, Z or J fire. Holding a
  pointer steers and fires. See the [Town Sweep README](games/town_sweep/README.md).
  For the in-process server and client experiment, try
  `--scene townsweep --wingman --replicate reduced` and see
  [selective replication and prediction](games/town_sweep/README.md#selective-replication-and-prediction).
- **`time_to_spare`**: top-down rally across eight timed stages on tarmac,
  gravel, mud and ice. Bank the seconds left after each stage and spend them
  on tyres or an engine upgrade between stages. Clear Stage 8 to see the
  local Top 10 ranked by unspent time; no sign-in or initials required.
  See [its README](games/time_to_spare/README.md) for controls and save details.
- **`input`**: draw with a pen, the mouse or a finger, or plug in a
  gamepad. Dot size follows pressure and colour follows tilt; the pen's
  eraser end clears it. The readout shows the pointer's kind, position,
  pressure, tilt and eraser state, plus connected gamepad name, SDL3
  face labels, 4-button diamond, bumpers, triggers, D-pad and sticks.
  Exit via `Esc`, `Select` / `Menu` (Guide), or the on-screen `MENU` /
  `QUIT` button.
  Use it to check what a new device or controller passes through.

- **`online`**: optional guest sign-in (the menu's `ONLINE` button). Signed
  out by default; see [Online sign-in](#online-sign-in).

### Online sign-in

Online features are optional: every game plays the same signed out, and
signed out the game sends no requests. The `ONLINE` screen signs in as a
guest of the game services backend's development deployment, a test service
whose players and scores may be reset at any time:
the game solves a small proof-of-work puzzle, gets a generated name such
as `Pilot 1350`, and saves the sign-in in `online-credential` in the save
directory: `%APPDATA%\PocketLab` on Windows, `pocketlab/save/` on the
handheld (its launcher passes `--save-dir`), `~/.local/share/PocketLab`
elsewhere, or `--save-dir DIR`. That file is the whole guest identity:
anyone holding it can play as that player, and deleting it (or `SIGN OUT`)
loses the guest for good. Windows (Schannel) and handheld builds (static
mbedTLS 3.6.8 with the device's system CA bundle) can both reach the service;
Linux desktop builds can enable it with `-DPOCKET_WITH_CURL=ON`.

If you finish Time to Spare signed in, or run out of retries (a DNF),
Pocket Lab also queues the score for the public online board. The
local Top 10 still works if you're offline, and the results screen shows
whether the online score is queued or posted. The service keeps your best
score and can publish your guest display name, opaque player ID, score and
finish date. A signed-in Windows finish posted to the development board end
to end on 2026-12-12. DNFs post the same way but have been tested
only against the local service.
See [docs/ONLINE.md](docs/ONLINE.md).

To give the handheld a guest sign-in:

- **Separate guest (recommended when both devices play multiplayer):**
  1. Run `scripts/pl create login handheld`. It solves the sign-up puzzle on
     this computer and stages a fresh guest `online-credential` locally under
     `<save_dir>/handheld/` (no handheld connection needed yet), leaving this
     computer's sign-in untouched.
  2. When the handheld's share is reachable (as for `pl copy`), run
     `scripts/pl copy login handheld` to copy that staged guest to the
     handheld's `pocketlab/save/` (add `--replace` to overwrite a different
     guest).
- **Share this computer's guest:** sign in on Windows on the `ONLINE` screen
  (or run `scripts/pl create login pc`), then run `scripts/pl copy login` (or
  `scripts/pl copy login pc`). Both devices then hold the same player ID and
  refresh token, so signing out on one device does not sign out the other, and
  both cannot join the same multiplayer room together.

Use `scripts/pl show login` to inspect PC, staged handheld and handheld-device
logins locally without network requests or printing tokens, and
`scripts/pl check login` to verify them against the service (and refresh
changed display names). `scripts/pl create login local-gs [profile]` mints a
guest against `PL_LOCAL_URL` under `build/local-saves/<profile>`.

SDL chooses X11 on the Chromebook by default. To try Wayland:
`SDL_VIDEO_DRIVER=wayland ./build/native-release/pocket_lab`.

## Layout

| Path | What |
|---|---|
| `src/engine/` | The Godot-inspired engine: nodes, scene tree, signals, input, drawing, camera, platform interface |
| `src/engine/physics/` | Collision shapes, static and character bodies, areas, the physics space |
| `src/platform/sdl3/` | The SDL3 platform: window, input, drawing |
| `src/platform/sdl2/` | The SDL2 platform for the Knulli handheld: window, keys and gamepad, drawing |
| `src/platform/web/` | The web page and the browser's frame loop |
| `src/engine/online/` | The online account, the game services client, the credential file, JSON and SHA-256 |
| `src/platform/debug/` | The frame watchdog that stops a debug build in a slow frame |
| `src/platform/curl/` | HTTPS through static libcurl (Schannel on Windows, mbedTLS on handheld/Linux) |
| `src/features/` | Vehicle combat, teams, weapons, healing, damage attribution, graph navigation, and shared multiplayer sessions |
| `src/game/` | Lab entry point, menu picker, common game nodes, and side and input scene code |
| `games/afterparty/` | Boy Band Brawl persona builder, foam-tag arena and commentary |
| `games/town_sweep/` | Town Sweep's streets, wave rules, powerups, scenes, and runtime configuration files |
| `games/time_to_spare/` | Time to Spare rally stages, Time Bank, Service Park, and results |
| `scenes/` | Lab scenes: `menu`, `side`, and `input` |
| `assets/` | Images and other files scenes use (`res://assets/...`), with provenance |
| `tests/` | Engine and combat tests (`engine_tests`, `combat_tests`) |
| `docs/` | Product line analysis (`PLE-DOMAIN.md`), scoping (`PLE-SCOPING.md`), design principles, networked play (`ROLLBACK.md`), and debugging and profiling (`DEBUGGING-AND-PERFORMANCE.md`) |

## Status

Early engine work. The game runs on a small engine of its own, written
in C++ and inspired by Godot, on SDL3. It has a scene tree, signals, input, drawing in local
coordinates, cameras and screen-space layers, and a light physics layer
that serves side-on and top-down games alike, with scenes loaded from
text files. The lab has three test scenes and Time to Spare's eight-stage rally;
no standalone game is finished yet. See [PLAN.md](PLAN.md).

## License

The code is under the [MIT license](LICENSE). The sprites, sound effects
and music are under CC BY 4.0 (see below and the READMEs in `assets/`).
Dependencies keep their own licenses; see the
[dependency inventory](#dependency-inventory).

## AI assistance

Much of this project was written or assisted by AI tools and reviewed by
the author. [AI-ASSISTANCE.md](AI-ASSISTANCE.md) lists the tools and
models used.

Media here is **code-rendered**: sprites, sound effects and music come
from video-toolkit under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
(credit `bzdrone`; see the READMEs in `assets/sprites/`, `assets/sfx/`
and `assets/music/`), and the game draws everything else itself. Nothing
is model-generated.
