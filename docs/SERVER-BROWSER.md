# Server browser: game server expectations

**Status:** rooms can be hosted, found and joined through the development deployment of the game services backend, and Town Sweep and Time to Spare play in them over TCP. Dedicated servers are still proposed. In the code: the `SERVERS` and `ROOM` screens (`scenes/servers.scene`, `scenes/room.scene`), `ServerSession`, `GameServicesClient`'s server routes, `OnlineAccount`'s background requests and `SystemLocalIpProvider`. The tests use a fake transport. See [online requirements](ONLINE.md) and [design principles](DESIGN-PRINCIPLES.md).

This document covers what a Pocket Lab game server (listen or dedicated) is expected to do to advertise itself through the game services backend, how it discovers its local address without guessing NAT state, and where the responsibility sits across Pocket Lab's platform, engine, kit, and game layers.

## Core model: auto-detected LAN vs WAN

A game server never looks up or sends its public IP, and does not need to know whether it sits behind a NAT router:

1. The game server binds its gameplay socket on a local `port` and determines its outbound local IPv4 `address` (see [Determining the local IPv4 address](#determining-the-local-ipv4-address)).
2. It sends `address` and `port` in `POST /v1/servers`.
3. The game services backend compares the reported `address` against the HTTPS request's `source_ip`:

| Reported `address` vs `source_ip` | Backend classification | Resulting reachability |
|---|---|---|
| Public IPv4 matching `source_ip` | Direct WAN server | `wan` immediately at `source_ip:port`. |
| RFC 1918 private IPv4 (`10.0.0.0/8`, `172.16.0.0/12`, `192.168.0.0/16`) | NAT server | Starts `lan`-only (`address:port`), visible only to clients sharing `source_ip`. Safe by default: never advertises an unforwarded port. |
| Anything else (mismatched public IP, `127.0.0.1`, `0.0.0.0`, link-local, multicast, IPv6) | Rejected (`400 invalid_address`) | Refused before storage. |

## Determining the local IPv4 address

Behind the platform boundary (`detect_local_ipv4()`), a server finds its real outbound LAN interface without enumerating adapters or picking disconnected virtual NICs:

- Open a connectionless IPv4 UDP socket and `connect()` it to the backend API host on port `443` (sending zero packets), then read the bound local address with `getsockname()`. The OS routing table selects the outbound interface.
- **Local test fallback:** when the configured backend URL points at `localhost` or a loopback address (`127.x`), dialing the API host would yield `127.0.0.1` (which the backend rejects). Fall back to a non-loopback target such as `192.0.2.1:443` for the UDP `connect()` so the OS still picks the LAN interface.
- **Override:** support an explicit bind/advertise address flag or setting for multi-homed hosts and deterministic tests (see `ONLINE.md` ON9).
- **IPv4 to the backend:** Pocket Lab's HTTP transport should reach the backend over IPv4 so devices on the same home NAT share one public IPv4 source address.

## What a room does not protect

Rooms are for playing with people you trust. Requests to the backend use HTTPS and an access token, but the connection between players doesn't:

- **Not encrypted.** Room and game messages are plain TCP. Anyone on the path can read or change them.
- **Not authenticated.** The host believes the player ID and name a client gives. Someone who can reach the port and knows a member's ID, which every member is sent and the public leaderboard shows, can take that member's place in the room. A fix needs the backend to vouch for a player to the host.
- **Addresses are shared.** Players connect to the host directly, so whoever finds the room is given an address for the host, and the host sees theirs.
- **No defence against floods.** Message sizes, waiting game messages and the time to say hello are limited. The number of connections and the data waiting to be sent are not.

The host decides everything in a match and limits a client's controls to what a player could press. It listens only while a room is open.

## Authentication and identity

All server browser routes require a valid bearer access token from the game services backend (a guest identity is sufficient).

- **Listen (player-hosted) servers:** reuse `OnlineAccount` without exposing refresh or access tokens to game code (`ONLINE.md` ON2, ON4). If the player is signed out, hosting stays completely offline and sends no HTTP requests (`ON1`).
- **Dedicated / headless servers:** keep their own guest credential file apart from player saves (written atomically, never logged), exchange their refresh token via `POST /v1/sessions` as needed, keep access tokens in memory only, and refresh once on `401` before retrying.
- **Identity limit:** one identity may hold at most **4** active server registrations at once (`409 server_limit`).

## Server lifecycle and API contract

### Service naming

Each game identifies itself and its compatible network protocol with a `service` string: `<game>.<protocol-version>`, such as `townsweep.1`. Rules:

- 3–48 ASCII characters of `[a-z0-9._-]`, starting and ending with `[a-z0-9]`, with no `..`.
- Bumping the protocol version isolates incompatible builds without requiring a backend change.

### Startup and heartbeats (`POST /v1/servers`)

On server start, and every `refresh_after` seconds (~30s) while running, send an idempotent `POST /v1/servers`:

- **Required fields:**
  - `service` (string)
  - `address` (local IPv4 string)
  - `port` (integer `1`–`65535`)
- **Optional fields:**
  - `display_name`: 1–48 printable ASCII characters (`0x20`–`0x7E`), no leading or trailing space (or omitted / `""`).
  - `players`: integer `0`–`10000`.
  - `max_players`: integer `0`–`10000` (`0` or omitted means unspecified; when `> 0`, `players <= max_players`).
  - `region`: omitted / `""` when unspecified, or one of the 9 coarse region codes: `na-west`, `na-east`, `sa`, `eu`, `me`, `af`, `as-east`, `as-south`, `oc`.
  - `wan_port`: optional integer `1`–`65535` for NAT hosts with permanent router port forwarding configured. On a direct WAN server, omitting it uses `port`, and supplying a value different from `port` is rejected (`400 invalid_port`).

Example registration from a NAT'd host:

```json
POST /v1/servers
{
  "service": "townsweep.1",
  "address": "192.168.1.10",
  "port": 6869,
  "display_name": "Alice's Room",
  "players": 1,
  "max_players": 4,
  "region": "na-west"
}
→ 200 {
  "server_id": "s_...",
  "service": "townsweep.1",
  "reach": "lan",
  "lan_address": "192.168.1.10",
  "port": 6869,
  "expires_at": "2026-12-15T17:01:30Z",
  "refresh_after": 30
}
```

Key behaviors for the server implementation:

- **Deduplication:** the backend deduplicates on `(service, public_ip, lan_address, port)`. Refreshing returns the same `server_id`, so two machines on the same LAN can host on the same port without colliding.
- **Leases:** each listing expires **90 seconds** (`expires_at`) after its last `POST`. Schedule heartbeats off the simulation thread at `refresh_after` (~30s).
- **Early metadata updates:** when `players` or `display_name` changes, wake the background worker to send an early heartbeat, throttled (for example, at most once every few seconds) so rapid joins/leaves do not burst against API throttles.
- **Preserving WAN port:** when `wan_port` is omitted on a heartbeat refresh, the backend preserves whatever WAN port was set via `PUT /v1/servers/{id}/wan-port`.
- **Recovery after drops:** if connectivity drops for longer than 90 seconds, the next `POST /v1/servers` seamlessly creates a fresh lease (with a new `server_id`) once the backend is reachable again.

### NAT WAN port-forwarding management (owner-only)

A NAT server starts `lan`-only. When port forwarding is configured on the host's router (for example, external port `7000` forwarded to local `192.168.1.10:6869`), the server owner can expose or withdraw WAN visibility without restarting the server:

- **Enable WAN listing:** `PUT /v1/servers/{id}/wan-port` with `{"port": 7000}` → `200` with `"reach": "lan+wan"`, `"wan_address": "<public_ip>"`, `"wan_port": 7000` (alongside `lan_address` and `port`).
- **Disable WAN listing:** `DELETE /v1/servers/{id}/wan-port` → `200` returning `"reach": "lan"`.
- Calling either route on a direct public-IP server returns `400 not_nat_server`.
- **Lease trade-off:** a WAN port set only via `PUT` is tied to the 90-second lease; if the server restarts cleanly (`DELETE`) or loses connectivity for >90 seconds, the WAN port must be re-applied (or passed via optional `wan_port` in `POST /v1/servers`).

### Clean shutdown (`DELETE /v1/servers/{id}`)

On clean server exit, issue a best-effort `DELETE /v1/servers/{id}` with a short timeout so the listing disappears immediately. If the server crashes or loses network, the lease expires naturally after 90 seconds.

## Failure handling (non-blocking)

Consistent with `ONLINE.md` ON3:

- **Never block the simulation or UI thread.** All registration, heartbeat, WAN-port, and shutdown requests run on a background worker.
- **Transient failures** (offline, timeout, `429` rate limit, `503 servers_unavailable`, `5xx`): never interrupt gameplay or disconnect local players. Record a brief status message and back off until the next heartbeat / backoff window.
- **`401` expired/invalid access token:** refresh the access token via `POST /v1/sessions` once in memory and retry the request once.
- **Definitive errors** (`400 invalid_*`, `403 not_owner`, `404 player_not_found`, `409 server_in_use`, `409 server_limit`): stop blind retries, surface a concise status string, and let the user or operator resolve it.

## Companion client search (`GET /v1/servers`)

Joining clients query `GET /v1/servers?service=<service>` (plus optional `region`, `has_space=true`, and `q` case-insensitive name substring) with an access token:

- Reachability is implicit — no `reach` filter is passed.
- Clients on the same public IP as a NAT server receive its `lan_address` and internal `port` (`"reach": "lan"`), avoiding router NAT loopback issues even when the server also has `"reach": "lan+wan"`.
- External clients receive `"address": "<public_ip>"` and `"port": <wan_port>` (`"reach": "wan"`).
- LAN servers are listed first, followed by WAN servers sorted by player count descending.

## Pocket Lab platform boundary (engine, platform, kit, game)

- **Built in Pocket Lab (2026-12-15):**
  - **Platform (`src/platform/net/`):** `SystemLocalIpProvider` (`detect_local_ipv4()`) using WinSock on Windows and POSIX sockets on Linux/handheld, plus IPv4 pinning (`CURLOPT_IPRESOLVE = CURL_IPRESOLVE_V4`) in `CurlTransport`.
  - **Engine (`src/engine/online/`):** `LocalIpProvider` / `FixedLocalIpProvider`, `GameServicesClient` (`register_server`, `set_server_wan_port`, `clear_server_wan_port`, `delete_server`, `search_servers`), `OnlineAccount` background server ops with `401` refresh retry, and `ServerSession` (30s heartbeats, throttled metadata updates, WAN-port toggle, clean-exit `shutdown()`).
  - **Game (`src/game/`, `scenes/`):** signed-in-only `SERVERS` button on `LabMenu` (`scenes/menu.scene`) and `ServersScreen` (`scenes/servers.scene`, service `pocketlab.1`) for hosting, toggling WAN port, browsing/filtering, and joining/leaving a lobby session.
- **Games (`games/`):** Town Sweep and Time to Spare run their matches over the room's connection, through the kit's [multiplayer sessions](../src/features/PLAN.md#multiplayer-sessions).
- **Later (proposed):**
  - **Kit (`src/features/`):** reusable in-game server browser widgets once multiple games need them.

## Checks that would demonstrate the boundary

Following `ONLINE.md` ON9 (tests never touch the network or real save directory):

1. **Signed out / offline hosting is silent:** hosting a game while signed out makes zero `HttpTransport` calls.
2. **Lifecycle with a fake transport and fake local IP:** startup `POST`, `refresh_after` heartbeat preserving `wan_port`, throttled metadata update, `401` refresh + retry once, and clean-exit `DELETE`.
3. **Loopback fallback:** local-IP helper falls back away from `127.0.0.1` when the backend URL is loopback, and honours explicit overrides.
4. **Non-blocking errors:** `503`, `429`, `409 server_in_use`, and `409 server_limit` leave the local game session running and surface clear status messages.

## Open questions

- How will hosts/admins set `wan-port` in practice: an in-game host UI control, a dedicated server CLI/flag, or both?
- Should Pocket Lab also support offline LAN UDP broadcast discovery as a complement when the game services backend is unreachable or the host is signed out?
- Should native games move from TCP to raw UDP? Browsers would join over [WebSockets](../src/engine/PLAN.md#joining-rooms-from-a-browser) beside either one.
