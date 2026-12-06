# Auth slice plan

The login slice (email + passwd, resume, heartbeat, logout, single-socket
accounts, zones, roles) is implemented and green. Registration and email
verification landed in schema v3 as `0x7E11` / `0x7E13`. This file tracks what
remains. Each phase lands as its own commit with its own test run; F1 must stay
green between phases.

## Invariants

- Identity is UUID only. Role names never address anything; email identity is
  unique and normalized (trim + lowercase).
- An auth token has a fixed deadline. Resume rotates the token but keeps the
  deadline. Heartbeat only `SELECT`s; it never extends a ticket.
- One live socket per account across all zones. A new login or resume displaces
  the old socket.
- No test backdoors. Tests seed SQLite directly; registration and mail tests use
  a local SMTP capture.
- No hand-written cryptography. Argon2id, CSPRNG, hashes, and hex come from
  libsodium.
- The passwd parameter is `passwd` in new code. The `password_hash` column keeps
  its name; renaming it is not worth a migration.
- No warnings, clang-format clean, F1 green.

## Phase 1 — registration, email verification, account creation (done)

`register.request(email)` mails a one-time code; `register.verify(email, code,
passwd)` creates account + identity + credential and returns an auth token, all
in one `BEGIN IMMEDIATE` transaction. The code is high-entropy, single use,
stored as a BLAKE2b digest, expires after 30 minutes, survives five wrong
attempts, and resends are throttled for 60 seconds. An email that already has
an account receives a notice mail instead of a code, with the same reply, and
the notice shares the resend cooldown.

Mail goes through the `mail` module over plain SMTP; until Phase 3 settles TLS,
the relay must be local or the deployment must terminate TLS in front of it.
Codes and passwds are never logged. The `account_verification` table is schema
v3, with a tested upgrade from v2 and from a fresh database.

## Phase 2 — protection and online account state (done)

- Login, registration, and resume are rate limited per IP and per identity; the
  limiter runs before Argon2, so a limited request costs no hash work.
- An unknown email is verified against a precomputed dummy Argon2 hash, so the
  failure path costs the same as a real one.
- Resume and heartbeat re-check `account.status` and `identity.verified_at`; a
  banned online socket receives `KickReason::kAccountBanned` and a disabled and
  unverified identity loses its token.
- Argon2 runs outside the session-issuing lock: login authenticates without it,
  then takes it only for token issuance plus registry binding. Two concurrent
  logins still leave exactly one live socket and one token.
- Login rehashes a credential whose Argon2 parameters are outdated.

## Phase 3 — token hardening and transport (done)

- `auth_token` stores a SHA-256 digest of the bearer token; lookup and rotation
  hash the presented value. Schema v4 drops every pre-hash token, so old
  sessions must log in again; v2 and v3 upgrades are tested.
- A background task deletes tokens past their deadline (`--token-cleanup-seconds`,
  default 60).
- `--revoke-account <uuid>` is the operator revoke path: it deletes the
  account's tokens from a second process, and an online socket receives
  `KickReason::kAuthTokenRevoked` after the next heartbeat's error reply.
- TLS is terminated at a reverse proxy; the server keeps speaking plain HTTP/WS
  and is bound with `--bind 127.0.0.1`. `server/README.md` documents the Caddy
  example and the cleartext rule for the SMTP relay.

## Phase 4 — passwd lifecycle (done)

- Change passwd for an authenticated session: `0x7E21` verifies the current
  one, validates the new one, rehashes, deletes every token, and closes the
  socket; the client must log in again.
- Forgot/reset: `0x7E23` requests a code by email, `0x7E25` verifies it and sets
  a new passwd, then deletes every token. Reset rows live in
  `account_verification` under `kind = 2`, so they share the TTL, cooldown, and
  attempt limits with registration while remaining independent of them.
- Enumeration rules match registration: an unknown address gets `kOk` and no
  mail; codes are single use and hashed at rest.
- Change and reset apply the passwd policy (8..128 bytes) before hashing and
  are limited per IP and per account/address.

## Phase 5 — session observability

- On heartbeat rejection, send the kick frame with its reason before closing.
- Structured audit log for register, login success/failure, rate limit, kick,
  logout, passwd change. Never log passwd, raw token, or verification code.
- Counters for login result, Argon2 latency, live sessions, kicks.
- Make token lifetime, rate limits, log level, mail, and TLS mode configurable.
- F1 cases for kick reason, token cleanup, ban, and audit redaction.
