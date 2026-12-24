# Pocket Lab — project instructions

Read README.md and PLAN.md first. Pocket Lab is a software product line
(engine and kit shared by a family of games); for that framing and its
terms, read docs/PLE-DOMAIN.md, the product line engineering (PLE)
domain analysis. "Domain" here means the PLE domain, not a DDD model.

## Public and private

The repository is public. Private notes live in the git-ignored `local/`
folder; if `local/AGENTS.md` exists, read it and follow it.

- Write tracked files and commit messages for the public: no
  personal details, machine names, machine-specific paths, credentials,
  or references to private projects.
- Never force-add files under `local/`; the ignore rule is a backup, not
  the boundary.
- Do not publish a release or push without explicit approval, and check
  every commit being pushed for private details first.

## Rules

- Work in the repository root with full paths.
- Review system designs against [docs/DESIGN-PRINCIPLES.md](docs/DESIGN-PRINCIPLES.md).
- Keep design decisions and open questions in PLAN.md, and durable
  descriptions in README.md and its linked guides. Docs describe the
  project as it is; history belongs in Git.
- The engine is our own, in C++ and inspired by Godot (see PLAN.md). Keep
  the C++ plain: C++20, simple classes and virtual functions, no heavy
  templates or reflection, no exceptions or RTTI. Use Godot's names and
  structure where they fit; keep netcode in this project's own terms.
- Build with the CMake presets (see [docs/BUILD.md](docs/BUILD.md)). Run
  `ctest --preset native-debug` after engine changes; debug builds use
  sanitizers, so treat their reports as failures.
- When investigating a replay, start by running the debug build under
  GDB with `--replay FILE`. Break on the relevant action or physics tick
  and inspect the game state and call stack before adding instrumentation.
  Keep session-specific GDB scripts in `local/` and report the physics
  ticks that explain the issue.
- Scene layouts and settings go in `scenes/*.scene`, behaviour in C++
  node types registered by name. A new property needs a `_set()` case
  that passes unknown keys on to the base class.
- Assets live in `assets/` and are referenced as `res://assets/...`.
  Record every asset's source, checksum, license and layout in the
  README beside it; sprite sheets come from video-toolkit's sprite-sheet
  process.
- To check a visual change, take a screenshot
  (`pocket_lab --scene NAME --screenshot FILE --frames N`) and look at it,
  rather than claiming it looks right.
- Device code stays behind the `Platform` interface: only the SDL
  platform implementations (`src/platform/sdl3/`, and `src/platform/sdl2/`
  for the Knulli handheld) call SDL; the rest of `src/engine/` and
  `src/game/` never do.
- The platform layer is SDL3, with SDL2 only for the Knulli handheld.
  Ask before adding dependencies or installing toolchains. Open
  questions in PLAN.md stay open until the user decides them.
- Only use assets that are your own or clearly licensed for use.

## Investigating and measuring

Read [docs/DEBUGGING-AND-PERFORMANCE.md](docs/DEBUGGING-AND-PERFORMANCE.md)
before investigating a bug or a slowdown.

- Show the cause before changing code. Test the explanation, and then the
  proposed fix, on data from a recording of the problem.
- Find hot spots by sampling, not by reading code.
  `scripts/gdb_profile.py` needs only GDB. Judge costs in an optimized build.
- Networked games follow [docs/ROLLBACK.md](docs/ROLLBACK.md).

## Dependency security

- Prefer official upstream releases. Pin release archives in CMake with
  `URL_HASH SHA256=...` and Git checkouts with the full commit SHA. Record
  the release tag when available.
- Record each direct dependency's upstream repository, release tag,
  resolved commit and advisory page in the [inventory](docs/DEPENDENCIES.md).
  Keep build pins in CMake or the relevant build tool's dependency file.
- Before adding or updating a dependency, query [OSV](https://google.github.io/osv.dev/api/)
  by commit and review upstream advisories and release notes. Record any
  findings or unavailable checks in the change review. An empty OSV
  result means the database returned no matches.
- When CI is available, use the inventory to recheck pinned versions
  periodically for newly published advisories.
