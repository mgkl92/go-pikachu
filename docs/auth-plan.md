# Auth slice plan

The login slice (email + passwd, resume, heartbeat, logout, single-socket
accounts, zones, roles) is implemented and green. This file tracks what remains.
Each phase lands as its own commit with its own test run; F1 must stay green
between phases.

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

## Phase 1 — registration, email verification, account creation

`register.request(email)` sends a one-time code; `register.verify(email, code,
passwd)` creates account + identity + credential in one transaction and returns
an auth token. Unverified identities never become accounts.

- Mail goes through a small `mail` module with an SMTP driver; tests run a local
  capture server. Verification codes are never logged.
- Codes are high-entropy, single-use, hashed at rest, with TTL, resend cooldown,
  and a max attempt count.
- Duplicate email and unknown email behave the same from the client's view.
- Schema v3 adds the pending-verification table; migration is tested from a
  fresh DB and from v2.

## Phase 2 — protection and online account state

- Rate-limit login, register request/verify, and resume per IP and per identity.
  Reject before doing Argon2 work.
- Verify against a dummy Argon2 hash for unknown identities so timing does not
  leak account existence.
- Check `account.status` and `identity.verified_at` in resume and heartbeat, not
  only login; push a kick reason for a disabled account.
- Do not serialize every account behind one mutex while hashing; keep the
  single-socket ordering per account.
- Enforce passwd policy (min/max length, no truncation) and rehash on login when
  libsodium reports new parameters.

## Phase 3 — token hardening and transport

- Store a hash of the auth token (libsodium digest), never the bearer token.
  Lookup hashes the presented value. The migration invalidates old plaintext
  tokens.
- Periodically delete expired tokens.
- Make admin revoke / logout-all a real path that kicks with
  `KickReason::kAuthTokenRevoked`.
- TLS: terminate at a reverse proxy and document `wss://`, or add a maintained
  TLS dependency with certificate configuration. Public deployments never send
  passwd or tokens in cleartext.

## Phase 4 — passwd lifecycle

- Change passwd for an authenticated session: verify the current one, validate
  the new one, rehash, revoke all tokens, require a fresh login.
- Forgot/reset: request a code by email, verify it, set a new passwd, revoke all
  tokens. Same mail, code policy, and enumeration rules as registration.

## Phase 5 — session observability

- On heartbeat rejection, send the kick frame with its reason before closing.
- Structured audit log for register, login success/failure, rate limit, kick,
  logout, passwd change. Never log passwd, raw token, or verification code.
- Counters for login result, Argon2 latency, live sessions, kicks.
- Make token lifetime, rate limits, log level, mail, and TLS mode configurable.
- F1 cases for kick reason, token cleanup, ban, and audit redaction.
