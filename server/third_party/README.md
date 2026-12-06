# Vendored dependencies

- `sqlite/` — SQLite 3.54.1 amalgamation. Public domain.
- `SQLiteCpp/` — SQLiteCpp 3.4.0, MIT. Vendored from
  `https://github.com/SRombauts/SQLiteCpp` at tag `3.4.0`.
  Tests, examples, docs, and the bundled SQLite copy were removed; CMake links
  against the `sqlite/` amalgamation above. See `SQLiteCpp/LICENSE.txt`.
- `libsodium/` — libsodium 1.0.22, ISC. Windows uses the official MinGW-w64
  static library; headers and license are vendored. On other platforms CMake
  links the system libsodium. See `libsodium/README.md` and `libsodium/LICENSE`.
- `spdlog/` — spdlog 1.17.0, MIT. Header-only vendored copy; examples and tests
  were removed. CMake exposes it as the `spdlog` interface target. See
  `spdlog/LICENSE`.
