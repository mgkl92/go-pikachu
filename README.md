# go-pikachu

A game server and its client, written from scratch in this repository.

There is no inherited tree here and no history from an earlier server. `server/`
and `client/` are independent builds that share only the wire contract.

## Layout

| path | owner |
|---|---|
| `server/` | C++20 game server: auth, zones, roles, wire protocol |
| `client/` | game client, speaking the same wire protocol |
| `docs/` | plans for the slices under construction |

## Clone

```sh
git clone https://github.com/mgkl92/go-pikachu.git
```

The first CMake configure downloads and pins every third-party dependency
(SQLite, SQLiteCpp, libsodium, spdlog) through `FetchContent`. Later configures
reuse `server/build/_deps`; an offline build can point
`FETCHCONTENT_SOURCE_DIR_<NAME>` at a local copy of each dependency.

## Quick start

Server:

```sh
cd server
cmake -S . -B build -G Ninja
cmake --build build -j
node tests/f1.mjs        # starts and stops its own server
```

`tests/f1.mjs` is the acceptance check for every server slice: it seeds accounts
and roles through `node:sqlite`, then drives real bytes over a real socket.
There is no guest login and no server-side test backdoor.

Run the server by hand:

```sh
cd server
./build/pkq-ng.exe --port 12400 --db pkq-ng.db --zones config/zones.conf \
  --log-file logs/pkq-ng.log
```

## Rules

1. A feature that does not exist is a command nobody answers. No stubs.
2. Data ownership decides the folder; transport does not own domain state.
3. Duplicate under 30 lines. Promote to a module only when a second real caller
   appears. No abstract layers, no dependency injection, no ORM.
4. Every slice lands with its own test run and its own commit; F1 stays green.

See `server/README.md` for the protocol, the storage schema, and the state
machine, and `docs/auth-plan.md` for what the auth phases established.
