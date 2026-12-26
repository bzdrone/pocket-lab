# Web build

[Project README](../README.md) · [Play on GitHub Pages](https://bzdrone.github.io/pocket-lab/) · [Native builds](BUILD.md)

[Local build](#build-and-serve-locally) · [Browser sign-in](#signing-in-from-a-browser) · [LAN rooms](#joining-a-room-from-a-browser) · [GitHub Pages deployment](#github-pages-deployment)

## Build and serve locally

Pocket Lab runs in a browser, compiled with Emscripten. The GitHub Pages
build opens in solo mode and doesn’t offer account sign-in. Solo scores
last until the page closes or reloads. GitHub
[logs visitor IP addresses](https://docs.github.com/en/pages/getting-started-with-github-pages/about-github-pages#data-collection)
for security. Use a locally served copy to
[join a room](#joining-a-room-from-a-browser) on the same network or test
[guest sign-in](#signing-in-from-a-browser).

Install Python 3 to pack the images and sounds, and the
[Emscripten SDK](https://emscripten.org/docs/getting_started/downloads.html),
7.0.5 or later, in `~/emsdk` or set `EMSDK` to its folder. The SDK doesn't
need to be on `PATH`. On Windows the build runs natively, without WSL.

```sh
scripts/pl build web                         # writes build/web/site/
scripts/pl run web                           # build, serve on this computer only and open it
scripts/pl run web townsweep                 # open one game directly
node scripts/check_web.mjs --scene townsweep --keys 1000,KeyD:900 --shot build/web/check.png
```

`build/web/site/` holds all a web host needs. The page must come from a
server: a browser won't load the game from a file.
[scripts/check_web.mjs](../scripts/check_web.mjs) plays keys in headless Chrome,
saves a screenshot and fails if the page reported an error. It can also slow
the downloads or fail one, and measure the sound. The unit tests run in the
native builds.

The menu needs about 3 MB. Images and sounds are in banks, one file each, that
download when a game first needs them:
[banks.json](../src/platform/web/banks.json) says which files and scenes belong
to each, and [scripts/pack_banks.py](../scripts/pack_banks.py) packs them. A
game waits for its own bank, and starts without its music, which plays once
it arrives. The build stops if a new image or sound belongs to no bank.

## Signing in from a browser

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
[content-security-policy.json](../src/platform/web/content-security-policy.json)
with every file. To check a package under it, and test the scripts:

```sh
node scripts/check_web.mjs --dir build/package/web/site --policy src/platform/web/content-security-policy.json
python -m unittest tests/test_pack_banks.py tests/test_package_web.py tests/test_serve_web.py
```

## Joining a room from a browser

A room hosted by the native game takes browser players on the same port,
over WebSockets. A browser player needs no account, but can't host or see
the server list, so they need the room's address:

1. On the hosting computer, run `scripts/pl run web --lan`. It prints a link
   such as `http://192.168.1.20:8090/?join=192.168.1.20&name=YOU`.
2. Host a room in the native game: `SERVERS`, then `HOST ROOM`.
3. Open the link on another device on the network, with a display name in it.
   Add `:PORT` to the `join` address if the room isn't on port 6869. Room
   links put the address and display name in the URL. Keep them on your
   local network; don’t put a real name in the link.

The host accepts browsers only from pages on the player's own computer and
pages served from the host's own address. `--web-origin URL` on the native
game lets in another page, and can be repeated. A page served over HTTPS
also needs the browser's permission to reach the local network, and can't
reach a room over the internet.

[scripts/check_web_room.mjs](../scripts/check_web_room.mjs) starts a native
host, joins it from headless Chrome and has both play themselves:

```sh
node scripts/check_web_room.mjs --bin build/windows-native/pocket_lab.exe --scene townsweep
```

## GitHub Pages deployment

The [Web page workflow](../.github/workflows/web.yml) builds the page on GitHub,
plays each game in headless Chrome and publishes the page on GitHub Pages.
It runs by hand from `main`: **Actions → Web page → Run workflow**. Pushing
alone does not change the published page.
The page carries [NOTICES.txt](../src/platform/web/NOTICES.txt) and the license
texts for Pocket Lab's code, SDL3 and Emscripten's libraries.
