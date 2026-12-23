# Online features: product-line domain requirements

**Status: first-pass domain analysis.** Built (2026-12-11): optional guest
sign-in on the Windows build (ON1–ON4, ON7, ON9), on the `ONLINE` screen,
tested end to end against the game services backend's development deployment, and
handheld sign-in copied from Windows with `scripts/pl copy login`
(ON8, option A below), tested on the RG34XXSP. Time to Spare uses the
score outbox and local/online results status (ON5, ON6), tested against the
backend running locally and, for a finish, end to end against its
development deployment (2026-12-12). Online
board browsing, a separate handheld token, and [server browser](SERVER-BROWSER.md)
integration are still proposed. See the
[PLE domain analysis](PLE-DOMAIN.md) for framing and terms,
[leaderboards](LEADERBOARDS.md) for local run records, and
[design principles](DESIGN-PRINCIPLES.md) for reviewing boundaries.

The services themselves (accounts, tokens, online boards, server lists,
scheduling) belong to a separate game services backend, which has its own
documentation. This document covers the game side: what every Pocket Lab
game needs from being online, and what stays the same when it is not.

## Core insight

Online is an optional layer over games that are complete offline. Five
concerns, each changing for different reasons:

1. **Account state.** One account per installation, shared by every game:
   signed out, or signed in as a player with a display name. Games read it;
   only the Online screen changes it.
2. **Transport.** HTTPS requests behind the platform boundary. A web page
   uses the browser's `fetch()`. Windows uses static libcurl with Schannel; the handheld build (and opt-in Linux builds)
   use static libcurl with static mbedTLS 3.6.8 (LTS) and the system CA bundle.
   Being offline is normal, not an error.
3. **Credentials.** A long-lived refresh token is the whole guest identity.
   It is stored apart from scores and settings, never shown or logged, and
   can be prepared on one device and moved to another.
4. **Online uses of the account.** Posting scores and reading online
   boards first; later the server browser and scheduled matches. Each is a
   client of the account, not part of it.
5. **Presentation.** Games show different results depending on the account
   state, for example an end-of-round scoreboard that only shows local
   records when signed out, and also shows whether the run was posted when
   signed in.

## Evidence and scope

| Game or device | What it needs online | Requirement it motivates |
|---|---|---|
| **Time to Spare** (Stage 8 results, local Top 10) | Post finished runs to an online board when signed in; show the local board either way. | Optional login (ON1); scoreboard variants (ON6); local-first records with an outbox (ON5). |
| **Town Sweep** | Same as Time to Spare, later. | One account shared by every game (ON2). |
| **Handheld (RG34XXSP, Knulli)** | No browser, no keyboard, slow CPU, often no network; static libcurl + mbedTLS HTTPS transport built in. | Sign in on a computer and move the credential (ON8), or verify/post/browse on-device; offline as a normal state (ON3, ON5). |
| **Windows build** | Has a network and a keyboard; HTTPS through libcurl. | Where sign-in happens first. |
| **Future multiplayer games** | Find servers and join them; schedule a match. | Online uses stay separate from the account (concern 4); see [server browser](SERVER-BROWSER.md). |

## Required behaviour

- **ON1 — Login is optional.** Every game is fully playable signed out.
  Signed out, the game makes no network requests at all. Signing in is an
  explicit player action on the Online screen, never a prompt that blocks
  play.
- **ON2 — One account per installation, read by every game.** The account
  answers two questions for games: whether a player is signed in, and the
  display name. Only the Online screen signs in or out. A game never
  creates an account as a side effect.
- **ON3 — Never block a frame.** Requests and the sign-up proof of work run
  off the game thread, or in a browser, a few milliseconds of each frame. The screen shows progress ("SIGNING IN…") and the
  result. Failures (no network, service paused, rejected) become short
  messages; none of them crash the game or lose local data.
- **ON4 — Credentials are stored apart, and only the refresh token lasts.**
  The credential file holds the service address it belongs to, the player
  ID, the display name and the refresh token. It lives in the save
  directory, separate from leaderboard files, and is written atomically.
  Access tokens stay in memory. Tokens are never drawn on screen or
  written to logs. Signing out deletes the file. A web page keeps the same text in the
  browser's local storage instead, at an address no other page shares. Deleting the player on the
  service is a separate, explicit action.
- **ON5 — Records are local first.** Every eligible run is recorded locally,
  whatever the account state. When signed in, the run is also put in an
  outbox and posted when a transport and the service are available. The
  outbox survives restarts, and posting the same run twice has no effect.
- **ON6 — Scoreboards depend on the account state.**
  - **Signed out:** the local board, plus one quiet line saying scores can
    be posted after signing in on the Online screen.
  - **Signed in:** the local board, the run's online state (posted, waiting
    to post, or not possible on this device), and the server's best score
    and top-100 rank if available. Browsing the full online board is separate.
  - Presentation reads the account and the outbox; it never changes them.
- **ON7 — A credential is bound to one service.** The development
  deployment and any later one are different services. A credential is
  only used with the address it was issued by, so test players never
  appear on another deployment.
- **ON8 — Handheld sign-in is prepared on a computer.** See
  [Handheld sign-in](#handheld-sign-in).
- **ON9 — Tests never touch the network or the real save directory.**
  Unit tests use a fake transport, a temporary directory and a fixed
  difficulty. Headless runs leave the account signed out.

## Time to Spare submission

Only a full run that clears Stage 8 or ends as a DNF (`TIME UP` with no
retries left) while signed in joins the outbox. No backfill after signing
in; no practice or abandoned run is submitted. The shipped scene opts in; a
custom par override disables posting. A run posts to `POST /v1/results` as
board `time-to-spare`, ruleset `1`, with one integer score: stages cleared
× 100,000 plus the net bank in deciseconds, capped at 36,000. Finishes
score 800,000–836,000 and DNFs less, so the service ranks every finish
above every DNF without knowing what a DNF is. Ruleset 1 is the game's
work-in-progress ruleset: until it is released, rule changes such as the
checkpoint time boosts and the 3-retry limit change it in place rather than
starting ruleset 2. The backend raised ruleset 1's bounds to
0–836,000 for this, deployed to development on 2026-12-12.

- An atomic file in the save directory keeps up to 128 pending results
  for the exact service and player (its name is derived from both).
  The file contains result data, not credentials; it is not used with
  another account or deployment. Local scores remain a separate file.
- A finish time is recorded in the device's local offset if its clock
  is set. The server can publish the **date**, not the time, alongside
  the guest display name, opaque ID and best score.
- The background worker reuses an in-memory access token, refreshing
  and retrying once if posting gets a 401. Temporary failures leave the
  result queued; retries while the game runs back off from 30 seconds
  to five minutes. The next launch can resume. A definitive rejection
  (for example, an invalid score or closed board) stops retrying; the
  local record remains.
- Headless and screenshot runs do not post or drain the outbox. The
  handheld uses static libcurl + mbedTLS to post queued finishes when online
  and keeps them locally when offline; `pl copy login` moves only credentials,
  not scores.

The response reports whether the run improved the player's best, the best
score, and its rank if in the public top 100. The results screen shows this
beside the independent local Top 10. The game does not fetch the online list.

## Handheld sign-in

The handheld has no browser or keyboard, and its CPU makes the sign-up proof of
work slow. It now ships static libcurl + mbedTLS for HTTPS (checking, score
posting, and server browsing work on-device), while preparing sign-in on a
computer remains convenient. The backend's own plan also starts handhelds this
way: sign in on a computer, then copy the credentials.

### How the credential moves

1. **Separate guest (for multiplayer between PC and handheld):** run
   `scripts/pl create login handheld` (backed by `scripts/online_login.py`).
   It solves the sign-up proof of work on the computer and saves a fresh
   `online-credential` atomically in the local staging folder
   (`<save_dir>/handheld/online-credential`), leaving the computer's saved
   sign-in untouched and without requiring the handheld to be online. It
   refuses to overwrite an existing staged credential unless given `--replace`.
   Once the handheld's share is reachable, run `scripts/pl copy login handheld`
   to copy the staged credential to `pocketlab/save/` and verify the written
   bytes (add `--replace` to overwrite a different player on the device). Use
   `scripts/pl create login local-gs [profile]` to mint a guest against a local
   backend (`PL_LOCAL_URL`).
2. **Shared guest:** on Windows, sign in on the Online screen (or run
   `scripts/pl create login pc`), which saves `online-credential` in the save
   directory. Then run `scripts/pl copy login` (or `scripts/pl copy login pc`).
   It copies `online-credential` to the handheld's `pocketlab/save/` folder
   and verifies the copy (keeping the computer's saved sign-in intact). It
   refuses to replace a sign-in for a different player on the handheld, or a
   file there it cannot read as a sign-in, unless given `--replace`, and notes when PC and handheld share the same
   `player_id`. It is separate from `pl copy`, so a build package never
   contains a credential.
3. Run `scripts/pl show login` to inspect PC, staged handheld and device
   sign-ins locally (no network requests, never prints tokens), or
   `scripts/pl check login` to verify via `POST /v1/sessions` and `GET /v1/me`
   and refresh changed display names.
4. On start, the handheld reads `pocketlab/save/online-credential` and
   shows "signed in as Pilot 4821". When online it can check the sign-in,
   post queued scores, and browse/join rooms directly; when offline, runs
   wait in the local outbox.

`pocketlab/save/` is outside the files `pl copy` replaces, so updating the
game keeps the sign-in and the scores.

### Which token the handheld gets

| Option | How | Trade-off |
|---|---|---|
| **A. Copy the computer's token** | The handheld file holds the same refresh token. | Works with today's service: tokens do not rotate, so two devices can share one. But the handheld cannot be signed out on its own, and losing the SD card means signing out the computer too. |
| **B. A separate handheld token** (recommended) | The computer asks the service for a second refresh token for the same player, and writes that one. | Each device can be signed out on its own. Needs a new backend route, for example an authenticated `POST /v1/me/refresh-tokens`. |
| **C. Device pairing** | The handheld shows a short code; the player confirms it on a phone or computer. | No file to move. Needs link codes and a web page on the service; the backend plans it for later. |

Start with A on the development deployment, with test players only, and ask
the backend for B before real players. C replaces both only if moving a
file proves too awkward.

### Risks

- **The file is the identity.** Anyone holding it can act as the player.
  Move it only between the player's own devices: a direct SD card copy, or
  the handheld's share on the home network. Not cloud folders or chat.
- **Samba is not encrypted** on most home setups. Acceptable for a guest
  identity on a home network; revisit for linked accounts.
- **Losing it loses the guest.** Until account linking exists, a guest
  whose only credential is deleted cannot be recovered. Signing out should
  say so.

## Platform boundary (engine, kit, game)

- **Engine:**
  - an `HttpTransport` interface: one request and its response, either
    blocking off the game thread or awaited on it (browsers);
  - the game services client: challenge, proof of work, create player,
    refresh, read profile, and post results;
  - the `OnlineAccount`, held by the scene tree beside the registry, so
    any node can ask whether a player is signed in;
  - the credential file and result outbox (`ScoreReporter`);
  - the save directory, chosen by the entry point and overridable for
    tests.
- **Platform:** the transport implementation. Static libcurl everywhere
  online is enabled: Schannel on Windows, static mbedTLS 3.6.8 (LTS) with the
  system CA bundle (`/etc/ssl/certs/ca-certificates.crt`, overridable via
  `CURL_CA_BUNDLE` or `SSL_CERT_FILE`) on the handheld and opt-in Linux builds.
- **Kit (later):** online board browsing once a game needs the full list.
- **Game:** decides which runs qualify, formats scores, and chooses which
  scoreboard variant to show.

## Checks that would demonstrate the boundary

1. **Signed out is silent:** with no credential, starting the game and
   playing a scene sends no request through the transport.
2. **Sign-in round trip with a fake transport:** challenge, proof of work at
   a small difficulty, create, then refresh and read the profile, with the
   credential written atomically and read back.
3. **Failure is a message:** a transport failure, a `429` (paused) and a
   `401` (revoked) each leave the account in a clear state with a message,
   and never delete local records.
4. **Cross-check with the service:** a proof-of-work solution found by the
   C++ client verifies with the service's own Go code.
5. **End to end:** the Windows build signs in against the development
   deployment, restarts, and refreshes from the saved credential.
6. **Hosted results, 2026-12-12:** two signed-in Windows finishes posted to
   the development deployment. The public board showed the better one,
   801,331, at rank 1, and the outbox emptied. A DNF uses the same path but
   was tested only against the local service.

## Open questions

- Should the Online screen offer renaming? It needs text entry, which the
  handheld lacks; generated names may be enough.
- Should the Online screen offer deleting the player, or only signing out?
- Option B needs agreement with the backend on the new route.
