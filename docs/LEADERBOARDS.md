# Leaderboards: product-line domain requirements

**Status:** domain requirements. Time to Spare is the first implementation;
other games and entry points are candidates.
This document analyses local leaderboards and persistent run records as a
cross-family concern in Pocket Lab's product line; see the
[PLE domain analysis](PLE-DOMAIN.md) for framing and terms,
[product line scoping](PLE-SCOPING.md) for the games and candidates that motivate
it, [terrain materials](TERRAIN-MATERIALS.md) for the surface model behind Time to
Spare's stages, and [design principles](DESIGN-PRINCIPLES.md) for reviewing
boundaries.

**Time to Spare** (`games/time_to_spare/`) is the first motivating consumer: a
multi-stage rally whose run ends when Stage 8 is cleared, with the player's
accumulated extra time ("time to spare") as their score, and a local leaderboard
that avoids manual initial entry by identifying entries automatically from the
**day, month, and that day's run count** (for example, `10 Dec #3`).

## Core insight

Leaderboards across Pocket Lab's games are local, persistent run-record tables
separated into five orthogonal concerns:

1. **Metric & ordering:** a canonical fixed-precision/integer score or duration
   and sort direction (`HigherIsBetter` vs. `LowerIsBetter`), formatted for
   display by the game.
2. **Board scope & eligibility:** named boards partitioned by game and optional
   rule/mode key, with game-owned submission policies (for example, beating
   Stage 8 in Time to Spare vs. any finished/lost run in Town Sweep or a
   roguelike).
3. **Automatic run identity:** zero-friction labelling stored as ISO date +
   per-day sequence number and rendered as day + month + daily run count (no
   gamepad initials wheel), with optional short metadata.
4. **Platform-abstracted, crash-safe persistence:** local storage behind the
   platform boundary, kept outside deployed binary/asset folders so `pl copy`
   and rebuilds never wipe saved records.
5. **Derived presentation & retention:** read-only 720×480 modal overlays that
   render ranked entries, highlight a newly placed run, and impose zero overhead
   on games or scenes that do not opt in.

## Evidence and scope

| Game or candidate | Primary metric & direction | Eligibility & label needs | Requirement it motivates |
|---|---|---|---|
| **Time to Spare** (playable 8-stage run) | Accumulated extra time (higher is better, e.g. deciseconds / `+42.6s`). | Only completing Stage 8 finishes and records a run; no initials — display day, month, and daily run count (`10 Dec #2`). | Completion-only gate; higher-is-better time metric; zero-input automatic identity; per-day monotonic run counter surviving Top-N eviction. |
| **Town Sweep** (playable scene) | Wave combat score (integer points, higher is better). | Both `"TOWN CLEAR"` wins and `"GAME OVER"` losses record a score; optional metadata such as wave reached (`W3/4`). | All-attempts submission policy alongside wins; compact extra detail column per entry. |
| **Side Yard** (playable platformer test) | Score / pickups collected or clear time. | Opt-in only; test scene does not require persistence unless explicitly attached. | Zero-overhead opt-in: scenes without a leaderboard pay no I/O or UI cost. |
| **Roguelike** (candidate, Rogue 5.4 reference) | Points (gold/score, higher is better), optionally ranked by dungeon depth reached. | Classic Rogue records every completed or fatal run with outcome summary (killed by monster vs. ascended) without initial prompts or with optional handle. | Richer outcome metadata tag and game-owned formatting without forcing initials. |
| **Command Seat / Battle Victory / Wheels Up 2D** (candidates) | Clear time (lower is better), mission score, or survival duration. | Separate boards per mission, difficulty, or mode (`LowerIsBetter` vs. `HigherIsBetter`). | Per-board ID / partition key and explicit sort order (`HigherIsBetter` \| `LowerIsBetter`). |

## Required behaviour of leaderboards

- **LB1 — Canonical metric, explicit sort order, and game formatting.** Store
  primary scores as exact 64-bit integers in canonical units (such as integer
  points, centiseconds, or deciseconds) paired with an explicit sort order
  (`HigherIsBetter` or `LowerIsBetter`) and deterministic tie-breaking (earlier
  record keeps priority on equal metric, or game-chosen secondary rule). Each
  game supplies its own formatting function (for example, `+42.6s` vs. `1250`).
- **LB2 — Stable board IDs and game-owned submission eligibility.** Each board
  has a stable string key (for example, `time_to_spare` or `townsweep`). The
  game decides when a run begins, when it completes, and whether the attempt
  qualifies. In Time to Spare, beating Stage 8 or running out of retries (a
  DNF) submits a run score; quitting mid-run does not record an entry.
- **LB3 — Automatic run identity without initial entry.** Never require a
  virtual keyboard or arcade three-letter initial picker to save a score. Record
  the canonical local date (`YYYY-MM-DD`) and the 1-based per-day run sequence
  number (`run_index`), and format the primary player/run column compactly for
  720×480 screens as day, month, and daily run count (for example, `10 Dec #3` or
  `Dec 10 #3`), plus optional short game metadata (such as `272s` or `W4/4`).
  Optional manual handles remain a future variation point, never the default.
- **LB4 — Persistent per-day run counter independent of Top-N eviction.** Store
  the daily `(date, run_count)` counter alongside each board (or store) outside
  the retained Top-N entry list. If a day has five runs and only three make the
  Top 10 (or earlier entries are later displaced), the next run on that day still
  receives `#6`, never a reused or duplicate `#4`.
- **LB5 — Platform-abstracted, crash-safe local storage.** Persist records as a
  simple line/versioned text format (zero external parser dependency) under a
  platform-resolved writable save directory outside the executable, `scenes/`,
  and `assets/` folders so `pl copy` and build outputs never erase high scores.
  Updates write to a temporary sibling file and atomically replace the target on
  commit. Missing, empty, or malformed save files recover cleanly to an empty
  board without crashing gameplay. (A future Web build maps the same store
  contract to browser `localStorage`.)
- **LB6 — Offline and no-RTC handheld resilience.** Handheld Linux devices such
  as the RG34XXSP may lack Wi-Fi NTP sync or boot with a default firmware clock
  date (for example, before 2020 or repeated across boots). Daily run counters
  must still increment monotonically against whatever date the clock reports, and
  clearly unset/pre-2020 dates must fall back to a clean label (such as
  `RUN #3`) instead of displaying a misleading `01 Jan #3`.
- **LB7 — Derived modal presentation fitting 720×480.** A reusable overlay view
  renders ranked rows cleanly above the 20-px platform footer using the shared
  bitmap font scale, highlights the newly submitted run (by unique record ID),
  and shows the player's placement and rank even if their finished score fell
  outside the displayed Top-N rows. Presentation reads the board and never mutates
  simulation or store state on draw.
- **LB8 — Zero-overhead opt-in and headless test isolation.** Games and test
  scenes without a leaderboard perform no filesystem I/O and configure no
  boards. Headless runs (`pocket_lab --headless`) and unit tests inject a
  temporary/in-memory path and deterministic clock/date provider so automated
  runs never pollute the player's real save file.

## Variability and binding time

| Variation point | Choices and constraints | When bound |
|---|---|---|
| Board partitioning | One board per game, per mode, or per stage set. | Game defines board keys at design/scene load time. |
| Metric & ordering | Integer points (`HigherIsBetter`) or fixed-unit time (`HigherIsBetter` extra time vs. `LowerIsBetter` elapsed race time). | Bound per board by the game; immutable once records exist for that board ID. |
| Eligibility gate | All ended runs, wins only, or final-stage completion only (e.g., Stage 8 beaten in Time to Spare). | Evaluated by game rules at runtime before submission. |
| Identity label policy | Automatic `date + daily run #` (default) vs. optional preset/manual tag; pre-2020 fallback `RUN #N`. | Default automatic policy built into kit; future games may opt into custom tags. |
| Daily counter trigger | Increment on every run started today vs. every finished/qualifying run recorded today. | Game calls increment at run start or submission according to its policy. |
| Retention policy | Bounded `Top-N` (default Top 5 or Top 10) + optional `Recent-N` or full counter history. | Configured per board when opening/loading the store. |
| Tie-breaking | Keep earlier timestamp/seq first (`>=` / `<=` stability) vs. replace with newer entry. | Kit default preserves earlier record; overridable per board if needed. |
| Persistence backend | POSIX/Windows writable user-data file (`SDL_GetPrefPath` or local fallback), in-memory test double, or Web `localStorage`. | Selected per platform/test harness (`Platform` interface). |
| View triggers | End-of-run summary, dedicated leaderboard screen from menu/pause, or both. | Game/UI flow wires `LeaderboardView` where players inspect records. |

## Platform boundary (engine, kit, game)

- **Engine / Platform:** provides a writable user-save directory (separate from
  `res_root`), atomic text-file read/write primitives, and an overridable local
  calendar-date query (`YYYY-MM-DD`). Knows nothing about scores, ranks, stages,
  or rally timers.
- **Kit (shared feature once needed):** provides `LeaderboardStore` (versioned
  plain-text persistence, `HigherIsBetter` / `LowerIsBetter` sorting, Top-N
  truncation, persistent per-day run counters, record IDs) and a reusable 720×480
  `LeaderboardView` modal overlay matching `LabMenu` / `PauseMenu` styling.
- **Game:** owns the run state that produces a score (in Time to Spare, walking
  Stage 1 → 8, banking/accumulating extra time, gating submission on Stage 8
  clear), chooses formatting (`+42.6s`) and metadata, and decides when to display
  the leaderboard.

## Checks that would demonstrate the boundary

1. **Multi-game policy contrast:** submit runs into two independent boards in
   one `LeaderboardStore`: Time to Spare (`HigherIsBetter` deciseconds, Stage 8
   clear only) and Town Sweep (`HigherIsBetter` points, both win and loss
   recorded), confirming both serialize and sort cleanly under distinct formatters.
2. **Per-day run counter survives Top-N eviction:** submit 12 scores on the
   same injected date into a Top-5 board where later runs are lower than the
   top 5; verify the Top-5 keeps only the highest 5 while the 13th run still
   receives `#13`.
3. **No-RTC / pre-2020 clock resilience:** inject `"1970-01-01"` (handheld
   without RTC sync) and `"2026-12-10"`, confirming formatting switches cleanly
   to fallback (`RUN #1`) on pre-2020 dates and `10 Dec #1` on valid dates while
   preserving monotonic counters for both.
4. **Crash-safe persistence & headless isolation:** test atomic save round-trip,
   graceful recovery from truncated/corrupt file content, and verify CTest
   headless runs write nothing to the user's real save directory.

## Settled decisions (Time to Spare, 2026-12-10)

- **Score metric:** net remaining banked extra time after buying gear and
  upgrades (tyres / Service Park purchases), creating a direct risk/reward
  trade-off between spending time on better equipment and keeping banked time.
- **Eligibility & daily run count:** beating Stage 8 finishes the game;
  `TIME UP` with no retries left (a run starts with 3) is a DNF. Both submit a
  score and increment that day's run count (`10 Dec #1`, `#2`, …); abandoned
  runs do not report. (Changed 2026-12-12 from finishes only, with unlimited
  retries.)
- **DNF ranking (2026-12-12):** every finish ranks above every DNF; DNFs rank
  by stage reached, then bank. The score is one integer: stages cleared ×
  100,000 plus the bank in deciseconds (capped at 36,000), so the online board
  ranks it without a new field. It stays ruleset 1, the work-in-progress
  ruleset, until that is released.
- **Entry point:** shown on the Stage 8 victory screen only for now (no
  separate menu or pause leaderboard viewer yet).
- **Storage scope:** local persistence first (Top 10, compact day + month +
  daily run count label, with `RUN #N` fallback when the handheld clock lacks a
  synced post-2020 date).

## Current implementation

- `src/engine/save_data.*` provides the local date and text-save services.
  `--headless` leaves the service unset, with no file access or live clock.
- `src/features/leaderboard.*` persists only the Top 10 display rows, plus
  daily counters and score frequencies. Frequencies make placement exact even
  outside the retained rows, without saving every run's identity. The format
  is versioned and a damaged board is treated as empty. The desktop and
  handheld file backend expects one writer per save directory.
- The rally owns eligibility, integer decisecond bank accounting, formatting,
  and when to show the modal. It loads and attempts to save the board only
  when a full run finishes Stage 8 or ends as a DNF. A write failure is shown on the
  results screen; it does not spoil the run.
- Signed-in finishes and DNFs also enter a separate outbox for the public
  online board. That service keeps the player's best result for the ruleset; it does
  not replace or sync the local Top 10. Posting is verified against the local
  service, and end to end for a finish against the development deployment
  (2026-12-12). For deployment status and open questions such as handheld
  transport and replay verification, see [ONLINE.md](ONLINE.md).
