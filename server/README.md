# server

C++20 game server. One process, one SQLite file, raw frames and WebSocket on a
single port.

## Build, run, test

```sh
cmake -S . -B build -G Ninja
cmake --build build -j
./build/pkq-ng.exe --port 12400 --db pkq-ng.db --zones config/zones.conf \
  --log-file logs/pkq-ng.log
node tests/f1.mjs        # starts and stops its own server
```

Options: `--port`, `--db`, `--zones`, `--log-file`.

Logs go to stdout and to a rotating file (10 MiB × 5 by default). The default
file is `logs/pkq-ng.log`; override it with `--log-file`.

## Login slice

- account identity is `account.uuid`; roles are `role.uuid`;
- login is email + passwd; the passwd is Argon2id via libsodium;
- one email identity maps to one account; email is normalized (trim + lowercase);
- an auth token is fixed at `issued_at + 30 days`; resume rotates the token but
  keeps the same deadline; heartbeat never extends it;
- one live socket per account, across all zones; a new login or resume kicks the
  old socket;
- a socket already authenticated cannot login/resume again;
- zones come from `config/zones.conf`; one role per `(account, zone)`;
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
| `0x7F01` zone list | done (role summary per zone) |
| `0x7F03` zone select | done (in-game or naming) |
| `0x7F05` zone exit | done (back to zone list, keeps auth token) |
| `0x8001` role info | done |
| `0x8003` role create | done (display name, no uniqueness) |

`AuthCode`, `ZoneCode`, `RoleCode`, and `KickReason` live next to their owning
module; see `src/account/account.h`, `src/wire/commands.h`.

## Storage

SQLite (`third_party/sqlite` amalgamation through SQLiteCpp). One connection,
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
| `auth_token` | `token` | fixed `expires_at`, one row per account |

Migrations are forward-only. A schema newer than the binary refuses to start.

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
