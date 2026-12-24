# Dependency inventory

[Project README](../README.md) · [Build and run](BUILD.md)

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
[CMakeLists.txt](../CMakeLists.txt). The SDL2 archive's release signature
was verified against Sam Lantinga's key
`1528635D8053A57F77D1E08630A59377A7763BE6` (the key Debian ships for
libsdl2 and Arch lists for sdl2). stb has no signed releases; it is
pinned by commit and file hash, and built with only its PNG decoder
(`STBI_ONLY_PNG`), loading only this project's own assets.

[src/platform/sdl2/SDL_render_debug_font.h](../src/platform/sdl2/SDL_render_debug_font.h)
is an unmodified copy of SDL 3.4.2's 8×8 debug font (zlib license, glyphs
public domain), so debug text looks the same under SDL2.
The GitHub Actions run only in the
[Windows release](../.github/workflows/windows-release.yml) and
[Web page](../.github/workflows/web.yml) workflows, pinned by full commit SHA.
OSV returned no matches for any of their commits, and none has a published
GitHub advisory (2026-12-12; the two Pages actions 2026-12-23). The Windows
runner installs MSYS2's current UCRT64 GCC, CMake, Ninja and Python packages,
and the web runner uses Ubuntu's Ninja and its own CMake, Node and Chrome;
none of these are pinned.
See [AGENTS.md](../AGENTS.md#dependency-security) for the pinning and advisory
review process.

`-DPOCKET_WITH_YAML_CPP=ON` fetches and builds the pinned dependency.
The runtime game loader is pending.
