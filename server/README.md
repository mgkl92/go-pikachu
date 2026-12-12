# server

C++20 game server. One process, one SQLite file, raw frames and WebSocket on a
single port.

## Build, run, test

```sh
cmake -S . -B build -G Ninja
cmake --build build -j
./build/pkq-ng.exe --port 12400 --bind 127.0.0.1 --db pkq-ng.db \
  --zones config/zones.conf --level-curve config/role_level_exp.conf \
  --log-file logs/pkq-ng.log \
  --mail-host 127.0.0.1 --mail-port 25 --mail-from noreply@example.com
node tests/f1.mjs        # starts and stops its own server
```

Options: `--port`, `--bind` (IPv4 literal, default `0.0.0.0`), `--db`,
`--zones`, `--level-curve`, `--log-file`, `--log-level` (`trace`..`critical`,
default `info`),
`--token-cleanup-seconds` (default 60, 0 disables), `--token-lifetime-days`
(default 30), `--stats-interval` (default 60, 0 disables), `--revoke-account`
(operator one-shot), `--mail-host`, `--mail-port`, `--mail-from`, `--mail-user`,
`--mail-passwd`. Without `--mail-host` and `--mail-from`, registration is
refused with `kMailUnavailable`; login and the game are unaffected.

Each auth rate limit is overridable at startup, repeatable:
`--limit <name>=<max>/<seconds>`. Names: `login-ip`, `login-email`,
`register-ip`, `register-email`, `resume-ip`, `passwd-ip`, `passwd-account`,
`reset-ip`, `reset-email`. An unknown name aborts startup.

`--revoke-account <uuid>` opens the database, deletes every token for that
account, prints the count, and exits. An online socket notices at its next
heartbeat and is kicked with `kAuthTokenRevoked`.

Logs go to stdout and to a rotating file (10 MiB × 5 by default). The default
file is `logs/pkq-ng.log`; override it with `--log-file`.

Auth and session events are logged as one greppable line each:
`[audit] event=login result=ok account=<uuid> ip=<ip>`. Passwds, raw tokens,
and verification codes never reach the log; failures carry a reason string,
not the submitted value. Every `--stats-interval` seconds one `[metrics]` line
reports connections, live sessions, login outcomes, kicks by class, and the
Argon2 attempt count and average latency.

## Shutdown

There is no drain period: a client treats a closed socket as "resume later".
Every connection thread holds a `shared_ptr` to the server, so the object (and
its stores) cannot be destroyed while a socket is still being served; `~Server`
closes the listener and joins the maintenance thread. The process itself stops
when the OS terminates it.

## Login slice

- account identity is `account.uuid`; roles are `role.uuid`;
- registration is `register.request` (one code by mail) then `register.verify`
  (code + passwd creates account + identity + credential and returns a token);
- the pending code is single use, expires after 30 minutes, survives five wrong
  attempts, and is stored only as a BLAKE2b digest; a resend is throttled for 60 s;
- login is email + passwd; the passwd is Argon2id via libsodium (8–128 bytes);
  an unknown email still spends the same Argon2 work, so timing does not reveal
  whether the address is registered; a login whose stored hash uses older
  parameters is rehashed on success;
- login, registration, resume, and passwd are rate limited per process: 30
  login attempts per IP and 10 per identity in 5 minutes, 30 registration
  requests per IP in 10 minutes (verify counts the same key, plus 10 per
  identity), 60 resumes per IP in 5 minutes, passwd change 30 per IP and 10 per
  account in 5 minutes, and reset 30 per IP and 10 per address in 10 minutes.
  The limiter runs before Argon2. State is in-memory, so a restart clears every
  window;
- one email identity maps to one account; email is normalized (trim + lowercase);
- an auth token is fixed at `issued_at + 30 days`; resume rotates the token but
  keeps the same deadline; heartbeat never extends it;
- only a SHA-256 digest of the token is stored, so a database dump holds no
  usable bearer token; a periodic task deletes tokens past their deadline;
- one live socket per account, across all zones; a new login or resume kicks the
  old socket;
- resume and heartbeat re-check `account.status` and `identity.verified_at`, not
  just login; a banned online socket is kicked with reason 6, a revoked or
  unverified token with reason 4, and a cached deadline that has passed with
  reason 3;
- a socket already authenticated cannot login/resume/register again;
- passwd change (`0x7E21`) needs an authenticated socket, deletes every token,
  and closes it, so the client logs in again; reset (`0x7E23`/`0x7E25`) works
  from an anonymous one and also revokes every token. An unknown address gets
  the same reply as a known one and no mail;
- zones come from `config/zones.conf`; one role per `(account, zone)`;
- the role level curve comes from `config/role_level_exp.conf`, the shipped
  `role_level_exp` table (600 levels, exp to reach the next level). A missing or
  malformed table aborts startup, so the exp bar never runs on a guess;
- the town ships built: `role.create` writes the three drawn buildings at level
  1 of 20 (`buildings_up_level` has 20 levels for every building). Nothing
  upgrades them yet, so `0x5141` only ever reports what is stored;
- role names are display-only: not unique, case-sensitive, never used for lookup;
- no zone selected allows only auth/zone commands; no role allows naming/zone
  commands; `role.create` moves the session into the game;
- heartbeat is separate from business commands: business frames only reset idle,
  heartbeat does a DB `SELECT` and kicks a revoked/expired auth token.

## Wire

Two different headers, and the asymmetry is intentional:

```
C -> S: [u16 BE total][u8 flag][u16 BE cmd][payload]
S -> C: [u32 BE total][u8 kind][u16 BE cmd][payload]
```

Both lengths include their own header, so a client frame is at least 5 bytes and
a server frame at least 7. A reply uses `request + 1`; `0x7E0F` is the only
server push (kick). Strings are `[u16 BE length][utf8 bytes]`.

| 命令 | 状态 |
|---|---|
| `0x7E01` login | done (email + passwd) |
| `0x7E03` resume | done (rotates token, keeps fixed deadline) |
| `0x7E05` heartbeat | done (DB check, no extension) |
| `0x7E07` logout | done (revokes auth token, closes) |
| `0x7E0F` kick | server push: `[u16 reason]` |
| `0x7E11` register request | done: `[str email]` → `[u16 code][u8 ok]`, mails one code |
| `0x7E13` register verify | done: `[str email][str code][str passwd]` → `[u16 code][u8 ok][str token][u64 expires_at][u64 now]` |
| `0x7E21` passwd change | done: `[str current][str new]` → `[u16 code][u8 ok]`, revokes tokens, closes |
| `0x7E23` passwd reset request | done: `[str email]` → `[u16 code][u8 ok]`, mails one code when the address exists |
| `0x7E25` passwd reset verify | done: `[str email][str code][str new]` → `[u16 code][u8 ok]` |
| `0x7F01` zone list | done (role summary per zone) |
| `0x7F03` zone select | done (in-game or naming) |
| `0x7F05` zone exit | done (back to zone list, keeps auth token) |
| `0x8001` role info | done: summary + `[u64 exp][u64 gold][u32 diamond][u16 energy][u8 vip][u64 exp_to_next][u64 reputation]` |
| `0x8003` role create | done (display name, no uniqueness) |
| `0x5141` homeland info | done: → `0x5142` `[u8 stage][u16 n]{[u32 kind][u32 level][u32 max]}[u32 win_rate]`, the shipped layout; only a request outside the game gets the usual `[u16 code][u8 ok]` |

`AuthCode`, `ZoneCode`, `RoleCode`, and `KickReason` live next to their owning
module; see `src/account/account.h`, `src/wire/commands.h`.

## Storage

SQLite (amalgamation fetched by CMake, through SQLiteCpp). One connection,
one mutex: SQLiteCpp does not support serialized mode, so a store holds
`Database::mutex()` across read-then-write sequences and transactions.

Schema version lives in `PRAGMA user_version` and is owned by
`src/store/schema.cpp`:

| table | key | notes |
|---|---|---|
| `account` | `uuid` | `status`, `created_at`, `last_login_at` |
| `account_identity` | `uuid` | `UNIQUE(kind, normalized)`; `verified_at` |
| `account_credential` | `account_uuid` | Argon2id string via libsodium |
| `role` | `uuid` | `UNIQUE(account_uuid, zone_id)` |
| `role_building` | `(role_uuid, kind)` | homeland level per shipped build type; a missing row means unbuilt |
| `auth_token` | `token_hash` | SHA-256 of the bearer token, fixed `expires_at`, one row per account |
| `account_verification` | `(kind, normalized)` | code digest, TTL, resend time, attempts |

Version 3 adds `account_verification`. Version 4 stores only token digests: the
migration drops pre-hash tokens, so every client logs in again once. Version 5
adds `role.reputation` (徽章), the fourth currency pill the shipped client
fills from `setReputation`. Version 6 adds `role_building`, backfilled at level
1 for every existing role so a town does not turn into unbuilt plots. The
verification-code digest is BLAKE2b and the token digest is SHA-256, both via
libsodium. An empty verification digest marks the cooldown row written for an
email that already has an account, so the notice mail is throttled too.

Migrations are forward-only. A schema newer than the binary refuses to start.

## Transport and TLS

The server speaks plain HTTP/WS. TLS terminates at a reverse proxy, and clients
use `wss://`:

```
game.example.com {
    reverse_proxy 127.0.0.1:12400
}
```

Run the server with `--bind 127.0.0.1` behind that proxy and expose only the
proxy port. Passwds, tokens, and verification codes never cross a public
cleartext hop. The SMTP relay follows the same rule: `--mail-host` is expected
to be a local relay until mail TLS exists, so do not point it at a remote
submission server over the public network.

## Layout

Top-level directories under `src/` are data owners, not layers.

```
src/
  wire/       frames, big-endian codec, WebSocket upgrade, command numbers
  store/      SQLiteCpp connection, UUID, schema
  log/        spdlog initialization
  account/    account identity, passwd login, fixed-expiry auth tokens
  role/       role entity, role store, zone config, role messages
  net/        listener, session state machine, registry, dispatch
```

## Rules

1. **No god class.** `net/server.cpp` owns transport and the session state
   machine; account and role data stay in their stores. When a domain outgrows a
   handful of handlers, they move into that domain.
2. **No stubs.** A feature that does not exist is a command nobody answers. The
   server logs the command id and stays silent.
3. **Data ownership decides the folder.** If two panels need it, it is an entity
   with its own name; if one panel needs it, it lives in that panel.
4. **Duplicate under 30 lines.** Promote to a module only when a second real
   caller appears. No abstract layers, no dependency injection, no ORM.

## Dependencies

`CMakeLists.txt` fetches and pins all of them with `FetchContent`:

| dependency | pin |
|---|---|
| SQLite | 3.54.1 amalgamation zip, SHA-256 verified |
| SQLiteCpp | git tag `3.4.0` |
| libsodium | `1.0.22-RELEASE` MinGW-w64 build, SHA-256 verified (Linux links the system library) |
| spdlog | git tag `v1.17.0` |

The first configure needs network; later configures reuse `build/_deps`. To
build offline, set `FETCHCONTENT_SOURCE_DIR_SQLITE`,
`FETCHCONTENT_SOURCE_DIR_SQLITECPP`, `FETCHCONTENT_SOURCE_DIR_LIBSODIUM` and
`FETCHCONTENT_SOURCE_DIR_SPDLOG` to local copies. Nothing third-party is
committed to this repository.
