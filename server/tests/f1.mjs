// F1 end-to-end check for the rewritten login/session/zone/role slice.
//
// Run with: node tests/f1.mjs
// The test seeds accounts and roles directly through node:sqlite, then exercises
// only the normal client protocol. There is no guest login and no server-side
// test backdoor.
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import crypto from 'node:crypto';
import fs from 'node:fs';
import net from 'node:net';
import path from 'node:path';
import { DatabaseSync } from 'node:sqlite';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const serverDir = path.resolve(here, '..');
const exe = path.join(serverDir, 'build', 'pkq-ng.exe');
const dbDir = path.join(serverDir, '_tmp');
const dbPath = path.join(dbDir, 'f1.db');
const zonesPath = path.join(serverDir, 'config', 'zones.conf');
const port = 12401;

const Cmd = {
  AuthLogin: 0x7e01,
  AuthResume: 0x7e03,
  AuthHeartbeat: 0x7e05,
  AuthLogout: 0x7e07,
  AuthKick: 0x7e0f,
  ZoneList: 0x7f01,
  ZoneSelect: 0x7f03,
  ZoneExit: 0x7f05,
  RoleInfo: 0x8001,
  RoleCreate: 0x8003,
};

const AuthCode = { Ok: 0, BadRequest: 1, BadCredentials: 2, IdentityNotVerified: 3,
  AlreadyAuthenticated: 4, AuthTokenRejected: 5, StorageFailed: 6 };
const ZoneCode = { Ok: 0, BadRequest: 1, NotFound: 2, Inactive: 3, NoZone: 4,
  NotAuthenticated: 5, Storage: 6 };
const RoleCode = { Ok: 0, BadRequest: 1, BadName: 2, AlreadyHasRole: 3, NoRole: 4,
  NotAuthenticated: 5, Storage: 6 };

// Argon2id t=3, m=65536 KiB, p=1, fixed test-only salts. Real accounts use a
// fresh random salt through libsodium.
const PasswdHashes = new Map([
  ['f1-password', '$argon2id$v=19$m=65536,t=3,p=1$bWdrbGYxc2FsdDAwMDAwMA$yxTcHZq7m5ubHv6S8fZr0WCtGnYjPpRkrqOm5saR9pw'],
  ['f2-password', '$argon2id$v=19$m=65536,t=3,p=1$bWdrbGYyc2FsdDAwMDAwMA$yHSw9igfnRr1kXc5as8T3U1KXmFJs5OKKvwXYbBU6nE'],
]);

function writeStr(value) {
  const bytes = Buffer.from(value, 'utf8');
  const head = Buffer.alloc(2);
  head.writeUInt16BE(bytes.length, 0);
  return Buffer.concat([head, bytes]);
}

function u32(value) {
  const bytes = Buffer.alloc(4);
  bytes.writeUInt32BE(value, 0);
  return bytes;
}

function clientFrame(cmd, payload = Buffer.alloc(0)) {
  const head = Buffer.alloc(5);
  head.writeUInt16BE(5 + payload.length, 0);
  head.writeUInt8(0, 2);
  head.writeUInt16BE(cmd, 3);
  return Buffer.concat([head, payload]);
}

class Reader {
  constructor(buffer) {
    this.buffer = buffer;
    this.offset = 0;
  }
  u8() {
    const value = this.buffer.readUInt8(this.offset);
    this.offset += 1;
    return value;
  }
  u16() {
    const value = this.buffer.readUInt16BE(this.offset);
    this.offset += 2;
    return value;
  }
  u32() {
    const value = this.buffer.readUInt32BE(this.offset);
    this.offset += 4;
    return value;
  }
  u64() {
    const value = this.buffer.readBigUInt64BE(this.offset);
    this.offset += 8;
    return Number(value);
  }
  str() {
    const length = this.u16();
    const value = this.buffer.subarray(this.offset, this.offset + length).toString('utf8');
    this.offset += length;
    return value;
  }
  bytes(length) {
    const value = this.buffer.subarray(this.offset, this.offset + length);
    this.offset += length;
    return Buffer.from(value);
  }
  get remaining() {
    return this.buffer.length - this.offset;
  }
}

function readCode(reader) {
  return { code: reader.u16(), ok: reader.u8() };
}

function roleSummary(reader) {
  return {
    uuid: reader.bytes(16),
    name: reader.str(),
    level: reader.u16(),
  };
}

function parseRoleInfo(reader) {
  const role = roleSummary(reader);
  role.exp = reader.u64();
  role.gold = reader.u64();
  role.diamond = reader.u32();
  role.energy = reader.u16();
  role.vipLevel = reader.u8();
  return role;
}

class Client {
  constructor(socket) {
    this.socket = socket;
    this.pending = Buffer.alloc(0);
    this.queue = [];
    this.waiter = null;
    socket.on('data', (chunk) => {
      this.pending = Buffer.concat([this.pending, chunk]);
      this.#drain();
    });
    socket.on('close', () => {
      if (this.waiter) {
        this.waiter.reject(new Error('socket closed'));
        this.waiter = null;
      }
    });
  }

  static async connect() {
    const socket = await new Promise((resolve, reject) => {
      const attempt = net.connect({ port, host: '127.0.0.1' }, () => resolve(attempt));
      attempt.once('error', reject);
    });
    socket.setNoDelay(true);
    return new Client(socket);
  }

  #drain() {
    while (this.pending.length >= 7) {
      const total = this.pending.readUInt32BE(0);
      if (total < 7 || this.pending.length < total) return;
      const kind = this.pending.readUInt8(4);
      const cmd = this.pending.readUInt16BE(5);
      const payload = this.pending.subarray(7, total);
      this.pending = this.pending.subarray(total);
      const frame = { kind, cmd, payload };
      if (this.waiter) {
        const waiter = this.waiter;
        this.waiter = null;
        waiter.resolve(frame);
      } else {
        this.queue.push(frame);
      }
    }
  }

  readFrame(timeoutMs = 5000) {
    if (this.queue.length > 0) return Promise.resolve(this.queue.shift());
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        this.waiter = null;
        reject(new Error('timed out waiting for a frame'));
      }, timeoutMs);
      this.waiter = {
        resolve: (frame) => {
          clearTimeout(timer);
          resolve(frame);
        },
        reject: (error) => {
          clearTimeout(timer);
          reject(error);
        },
      };
    });
  }

  async request(cmd, payload = Buffer.alloc(0)) {
    this.socket.write(clientFrame(cmd, payload));
    const frame = await this.readFrame();
    assert.equal(frame.cmd, cmd + 1, `reply cmd for 0x${cmd.toString(16)}`);
    return frame.payload;
  }

  close() {
    this.socket.destroy();
  }
}

function wsMaskFrame(payload) {
  const mask = Buffer.from([0x11, 0x22, 0x33, 0x44]);
  const masked = Buffer.from(payload);
  for (let i = 0; i < masked.length; ++i) masked[i] ^= mask[i % 4];
  const head = [];
  head.push(0x82);
  if (masked.length < 126) {
    head.push(0x80 | masked.length);
  } else if (masked.length <= 0xffff) {
    head.push(0x80 | 126, masked.length >> 8, masked.length & 0xff);
  } else {
    throw new Error('frame too large for the test client');
  }
  return Buffer.concat([Buffer.from(head), mask, masked]);
}

class WsClient {
  constructor(socket) {
    this.socket = socket;
    this.raw = Buffer.alloc(0);
    this.upgraded = false;
    this.gameBuffer = Buffer.alloc(0);
    this.queue = [];
    this.waiter = null;
    socket.on('data', (chunk) => {
      this.raw = Buffer.concat([this.raw, chunk]);
      this.#pump();
    });
  }

  static async connect() {
    const socket = await new Promise((resolve, reject) => {
      const attempt = net.connect({ port, host: '127.0.0.1' }, () => resolve(attempt));
      attempt.once('error', reject);
    });
    socket.setNoDelay(true);
    const client = new WsClient(socket);
    const key = 'dGhlIHNhbXBsZSBub25jZQ==';
    socket.write(
      'GET /ws HTTP/1.1\r\n' +
        'Host: 127.0.0.1\r\n' +
        'Upgrade: websocket\r\n' +
        'Connection: Upgrade\r\n' +
        `Sec-WebSocket-Key: ${key}\r\n` +
        'Sec-WebSocket-Version: 13\r\n\r\n',
    );
    const expected = crypto
      .createHash('sha1')
      .update(key + '258EAFA5-E914-47DA-95CA-C5AB0DC85B11')
      .digest('base64');
    await client.#waitUpgrade(expected);
    return client;
  }

  #waitUpgrade(expected) {
    return new Promise((resolve, reject) => {
      this.upgradeWaiter = { resolve, reject, expected };
    });
  }

  #pump() {
    if (!this.upgraded) {
      const end = this.raw.indexOf('\r\n\r\n');
      if (end < 0) return;
      const header = this.raw.subarray(0, end + 4).toString('latin1');
      this.raw = this.raw.subarray(end + 4);
      const lines = header.split('\r\n');
      assert.match(lines[0], /^HTTP\/1\.1 101/, 'upgrade status line');
      const acceptLine = lines.find((line) => /^sec-websocket-accept:/i.test(line));
      assert.ok(acceptLine, 'upgrade carries Sec-WebSocket-Accept');
      const accepted = acceptLine.split(':').slice(1).join(':').trim();
      this.upgraded = true;
      assert.equal(accepted, this.upgradeWaiter?.expected, 'Sec-WebSocket-Accept matches');
      this.upgradeWaiter?.resolve();
      this.upgradeWaiter = null;
    }

    for (;;) {
      if (this.raw.length < 2) return;
      const opcode = this.raw[0] & 0x0f;
      let length = this.raw[1] & 0x7f;
      let offset = 2;
      if (length === 126) {
        if (this.raw.length < offset + 2) return;
        length = this.raw.readUInt16BE(offset);
        offset += 2;
      } else if (length === 127) {
        if (this.raw.length < offset + 8) return;
        length = Number(this.raw.readBigUInt64BE(offset));
        offset += 8;
      }
      if ((this.raw[1] & 0x80) !== 0) throw new Error('server frames must not be masked');
      if (this.raw.length < offset + length) return;
      const payload = this.raw.subarray(offset, offset + length);
      this.raw = this.raw.subarray(offset + length);
      if (opcode === 0x8) {
        this.socket.destroy();
        return;
      }
      if (opcode !== 0x1 && opcode !== 0x2) continue;
      this.gameBuffer = Buffer.concat([this.gameBuffer, payload]);
      this.#drainGameFrames();
    }
  }

  #drainGameFrames() {
    while (this.gameBuffer.length >= 7) {
      const total = this.gameBuffer.readUInt32BE(0);
      if (total < 7 || this.gameBuffer.length < total) return;
      const cmd = this.gameBuffer.readUInt16BE(5);
      const payload = this.gameBuffer.subarray(7, total);
      this.gameBuffer = this.gameBuffer.subarray(total);
      const frame = { cmd, payload };
      if (this.waiter) {
        const waiter = this.waiter;
        this.waiter = null;
        waiter.resolve(frame);
      } else {
        this.queue.push(frame);
      }
    }
  }

  readFrame(timeoutMs = 5000) {
    if (this.queue.length > 0) return Promise.resolve(this.queue.shift());
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        this.waiter = null;
        reject(new Error('timed out waiting for a websocket frame'));
      }, timeoutMs);
      this.waiter = {
        resolve: (frame) => {
          clearTimeout(timer);
          resolve(frame);
        },
        reject: (error) => {
          clearTimeout(timer);
          reject(error);
        },
      };
    });
  }

  async request(cmd, payload = Buffer.alloc(0)) {
    this.socket.write(wsMaskFrame(clientFrame(cmd, payload)));
    const frame = await this.readFrame();
    assert.equal(frame.cmd, cmd + 1, `websocket reply cmd for 0x${cmd.toString(16)}`);
    return frame.payload;
  }

  close() {
    this.socket.destroy();
  }
}

function startServer() {
  fs.mkdirSync(dbDir, { recursive: true });
  const child = spawn(exe, ['--port', String(port), '--db', dbPath, '--zones', zonesPath], {
    cwd: serverDir,
    stdio: ['ignore', 'pipe', 'pipe'],
  });
  child.stdout.setEncoding('utf8');
  child.stderr.setEncoding('utf8');
  const log = [];
  child.stdout.on('data', (text) => log.push(text));
  child.stderr.on('data', (text) => log.push(text));
  child.log = log;
  return child;
}

async function waitForListen(child) {
  for (let i = 0; i < 100; ++i) {
    if (child.exitCode !== null) throw new Error('server exited: ' + child.log.join(''));
    try {
      const probe = net.connect({ port, host: '127.0.0.1' });
      await new Promise((resolve, reject) => {
        probe.once('connect', resolve);
        probe.once('error', reject);
      });
      probe.destroy();
      return;
    } catch {
      await new Promise((resolve) => setTimeout(resolve, 50));
    }
  }
  throw new Error('server did not start listening');
}

function stopServer(child) {
  return new Promise((resolve) => {
    if (child.exitCode !== null) {
      resolve();
      return;
    }
    child.once('exit', resolve);
    child.kill();
    setTimeout(() => {
      if (child.exitCode === null) child.kill('SIGKILL');
    }, 2000);
  });
}

function seedAccount({ email, passwd, zoneId = 1, roleName = null }) {
  const now = Math.floor(Date.now() / 1000);
  const accountUuid = crypto.randomBytes(16);
  const identityUuid = crypto.randomBytes(16);
  const encoded = PasswdHashes.get(passwd);
  assert.ok(encoded, `missing test hash for ${passwd}`);

  db.prepare('INSERT INTO account(uuid, status, created_at, last_login_at) VALUES (?, ?, ?, ?)')
    .run(accountUuid, 0, now, 0);
  db.prepare(
    'INSERT INTO account_identity(uuid, account_uuid, kind, normalized, verified_at) ' +
      'VALUES (?, ?, ?, ?, ?)',
  ).run(identityUuid, accountUuid, 1, email.toLowerCase(), now);
  db.prepare(
    'INSERT INTO account_credential(account_uuid, password_hash, updated_at) VALUES (?, ?, ?)',
  ).run(accountUuid, encoded, now);

  let roleUuid = null;
  if (roleName !== null) {
    roleUuid = crypto.randomBytes(16);
    db.prepare(
      'INSERT INTO role(uuid, account_uuid, zone_id, name, level, exp, gold, diamond, ' +
        'energy, vip_level, created_at) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)',
    ).run(roleUuid, accountUuid, zoneId, roleName, 1, 0, 0, 0, 120, 0, now);
  }
  return { email, passwd, accountUuid, roleUuid };
}

async function login(client, account) {
  const payload = Buffer.concat([writeStr(account.email), writeStr(account.passwd)]);
  const reader = new Reader(await client.request(Cmd.AuthLogin, payload));
  const { code, ok } = readCode(reader);
  assert.equal(code, AuthCode.Ok, 'login code');
  assert.equal(ok, 1, 'login ok');
  const token = reader.str();
  const expiresAt = reader.u64();
  const now = reader.u64();
  assert.equal(token.length, 64, 'token is 64 hex chars');
  assert.match(token, /^[0-9a-f]{64}$/, 'token is hex');
  assert.ok(expiresAt > now, 'auth token outlives login');
  assert.equal(reader.remaining, 0, 'login reply has no trailing bytes');
  return { token, expiresAt, now };
}

async function resume(client, token) {
  const reader = new Reader(await client.request(Cmd.AuthResume, writeStr(token)));
  const { code, ok } = readCode(reader);
  assert.equal(code, AuthCode.Ok, 'resume code');
  assert.equal(ok, 1, 'resume ok');
  const nextToken = reader.str();
  const expiresAt = reader.u64();
  assert.equal(reader.remaining, 0, 'resume reply has no trailing bytes');
  return { token: nextToken, expiresAt };
}

async function heartbeat(client) {
  const reader = new Reader(await client.request(Cmd.AuthHeartbeat));
  const { code, ok } = readCode(reader);
  assert.equal(code, AuthCode.Ok, 'heartbeat code');
  assert.equal(ok, 1, 'heartbeat ok');
  const now = reader.u64();
  const expiresAt = reader.u64();
  assert.equal(reader.remaining, 0, 'heartbeat reply has no trailing bytes');
  return { now, expiresAt };
}

async function zoneList(client) {
  const reader = new Reader(await client.request(Cmd.ZoneList));
  const { code, ok } = readCode(reader);
  assert.equal(code, ZoneCode.Ok, 'zone list code');
  assert.equal(ok, 1, 'zone list ok');
  const count = reader.u16();
  const zones = [];
  for (let i = 0; i < count; ++i) {
    const zone = {
      id: reader.u32(),
      name: reader.str(),
      active: reader.u8(),
      hasRole: reader.u8(),
    };
    if (zone.hasRole) zone.role = roleSummary(reader);
    zones.push(zone);
  }
  assert.equal(reader.remaining, 0, 'zone list has no trailing bytes');
  return zones;
}

async function zoneSelect(client, zoneId) {
  const reader = new Reader(await client.request(Cmd.ZoneSelect, u32(zoneId)));
  const { code, ok } = readCode(reader);
  assert.equal(code, ZoneCode.Ok, 'zone select code');
  assert.equal(ok, 1, 'zone select ok');
  const state = reader.u8();
  const result = { state };
  if (state === 1) result.role = roleSummary(reader);
  assert.equal(reader.remaining, 0, 'zone select has no trailing bytes');
  return result;
}

async function roleInfo(client) {
  const reader = new Reader(await client.request(Cmd.RoleInfo));
  const { code, ok } = readCode(reader);
  assert.equal(code, RoleCode.Ok, 'role info code');
  assert.equal(ok, 1, 'role info ok');
  const info = parseRoleInfo(reader);
  assert.equal(reader.remaining, 0, 'role info has no trailing bytes');
  return info;
}

async function roleCreate(client, name) {
  const reader = new Reader(await client.request(Cmd.RoleCreate, writeStr(name)));
  const { code, ok } = readCode(reader);
  assert.equal(code, RoleCode.Ok, 'role create code');
  assert.equal(ok, 1, 'role create ok');
  const info = parseRoleInfo(reader);
  assert.equal(reader.remaining, 0, 'role create has no trailing bytes');
  return info;
}

async function main() {
  assert.ok(fs.existsSync(exe), `build the server first (${exe})`);
  for (const suffix of ['', '-wal', '-shm']) {
    fs.rmSync(dbPath + suffix, { force: true });
  }

  console.log('-- F1: rewrite baseline');
  child = startServer();
  await waitForListen(child);

  db = new DatabaseSync(dbPath);
  db.exec('PRAGMA busy_timeout=5000');
  const primary = seedAccount({
    email: 'f1@example.com',
    passwd: 'f1-password',
    roleName: 'F1Tester',
  });
  const second = seedAccount({
    email: 'f2@example.com',
    passwd: 'f2-password',
    roleName: null,
  });

  let client = await Client.connect();
  const first = await login(client, primary);
  let zones = await zoneList(client);
  assert.equal(zones.length, 2, 'two zones configured');
  assert.equal(zones[0].id, 1);
  assert.equal(zones[0].hasRole, 1, 'zone 1 has a role');
  assert.equal(zones[1].id, 2);
  assert.equal(zones[1].hasRole, 0, 'zone 2 has no role');

  let selected = await zoneSelect(client, 1);
  assert.equal(selected.state, 1, 'selecting a role zone enters the game');
  assert.deepEqual(selected.role.uuid, primary.roleUuid, 'zone binds the seeded role');
  assert.equal(selected.role.name, 'F1Tester');

  const info = await roleInfo(client);
  assert.deepEqual(info.uuid, primary.roleUuid, 'role info uuid');
  assert.equal(info.name, 'F1Tester');
  assert.equal(info.level, 1);
  assert.equal(info.energy, 120);

  const heartbeat1 = await heartbeat(client);
  assert.equal(heartbeat1.expiresAt, first.expiresAt, 'heartbeat does not extend the auth token');
  console.log(`   login / zone / role / heartbeat: ok (${info.name})`);

  // Re-authentication on a bound socket is refused, without changing state.
  {
    const reader = new Reader(
      await client.request(
        Cmd.AuthLogin,
        Buffer.concat([writeStr(primary.email), writeStr(primary.passwd)]),
      ),
    );
    const { code, ok } = readCode(reader);
    assert.equal(code, AuthCode.AlreadyAuthenticated, 'second login on the same socket is refused');
    assert.equal(ok, 0);
  }

  // Resume rotates the token but keeps the absolute deadline, and displaces
  // the socket that was already bound to the account.
  const displaced = client;
  client = await Client.connect();
  const resumed = await resume(client, first.token);
  assert.notEqual(resumed.token, first.token, 'resume rotates the token');
  assert.equal(resumed.expiresAt, first.expiresAt, 'resume does not extend the auth token');

  const kickFrame = await displaced.readFrame(2000);
  assert.equal(kickFrame.cmd, Cmd.AuthKick, 'old socket receives a kick');
  {
    const reader = new Reader(kickFrame.payload);
    assert.equal(reader.u16(), 2, 'kick reason is another resume');
  }
  displaced.close();

  const heartbeat2 = await heartbeat(client);
  assert.equal(heartbeat2.expiresAt, first.expiresAt, 'heartbeat still keeps the deadline');

  // Logout revokes the rotated token and closes the socket.
  {
    const reader = new Reader(await client.request(Cmd.AuthLogout));
    const { code, ok } = readCode(reader);
    assert.equal(code, AuthCode.Ok, 'logout code');
    assert.equal(ok, 1, 'logout ok');
  }
  client.close();

  {
    const probe = await Client.connect();
    const reader = new Reader(await probe.request(Cmd.AuthResume, writeStr(resumed.token)));
    const { code, ok } = readCode(reader);
    assert.equal(code, AuthCode.AuthTokenRejected, 'logged-out token is rejected');
    assert.equal(ok, 0);
    probe.close();
  }
  console.log('   resume rotates, old socket kicked, logout revokes: ok');

  // Same socket may switch zones. A zone without a role enters naming.
  client = await Client.connect();
  const secondLogin = await login(client, primary);
  selected = await zoneSelect(client, 2);
  assert.equal(selected.state, 2, 'zone without a role enters naming');
  const created = await roleCreate(client, 'F1Tester');
  assert.equal(created.name, 'F1Tester', 'duplicate display names are allowed');
  assert.notDeepEqual(created.uuid, primary.roleUuid, 'naming creates a new role uuid');
  zones = await zoneList(client);
  assert.equal(zones[1].hasRole, 1, 'zone 2 now has a role');

  // Role creation is refused once the session is in game.
  {
    const reader = new Reader(await client.request(Cmd.RoleCreate, writeStr('AnotherName')));
    const { code, ok } = readCode(reader);
    assert.equal(code, RoleCode.AlreadyHasRole, 'role create in game is refused');
    assert.equal(ok, 0);
  }

  // Exit back to the zone list, then switch back to zone 1.
  {
    const reader = new Reader(await client.request(Cmd.ZoneExit));
    const { code, ok } = readCode(reader);
    assert.equal(code, ZoneCode.Ok, 'zone exit code');
    assert.equal(ok, 1);
  }
  selected = await zoneSelect(client, 1);
  assert.equal(selected.state, 1, 'switching back enters zone 1');
  assert.deepEqual(selected.role.uuid, primary.roleUuid);
  client.close();

  // A second account with no role can create the same display name.
  client = await Client.connect();
  await login(client, second);
  selected = await zoneSelect(client, 1);
  assert.equal(selected.state, 2, 'second account enters naming in zone 1');
  const sameName = await roleCreate(client, 'F1Tester');
  assert.equal(sameName.name, 'F1Tester', 'role names are not unique');
  client.close();
  console.log('   zone switch / naming / duplicate names: ok');

  // A new login for the same account displaces the current socket.
  client = await Client.connect();
  await login(client, primary);
  const displacedByLogin = client;
  client = await Client.connect();
  await login(client, primary);
  const loginKick = await displacedByLogin.readFrame(2000);
  assert.equal(loginKick.cmd, Cmd.AuthKick, 'login displaces the old socket');
  assert.equal(new Reader(loginKick.payload).u16(), 1, 'kick reason is another login');
  displacedByLogin.close();
  client.close();
  console.log('   single-end login kick: ok');

  // Restart persists roles; auth tokens are not extended by a restart.
  await stopServer(child);
  child = startServer();
  await waitForListen(child);
  client = await Client.connect();
  const afterRestart = await login(client, primary);
  selected = await zoneSelect(client, 1);
  assert.equal(selected.state, 1, 'role survives restart');
  assert.deepEqual(selected.role.uuid, primary.roleUuid, 'role uuid survives restart');
  assert.equal((await roleInfo(client)).name, 'F1Tester');
  client.close();
  console.log('   restart keeps account and role: ok');

  // WebSocket uses the same protocol on the same port.
  const ws = await WsClient.connect();
  const wsLogin = await login(ws, primary);
  selected = await zoneSelect(ws, 1);
  assert.equal(selected.state, 1, 'websocket zone select');
  assert.deepEqual(selected.role.uuid, primary.roleUuid);
  assert.equal((await roleInfo(ws)).name, 'F1Tester');
  ws.close();
  console.log('   websocket login / zone / role: ok');

  // Wrong passwd is rejected without creating an auth token.
  {
    const wrong = await Client.connect();
    const reader = new Reader(
      await wrong.request(
        Cmd.AuthLogin,
        Buffer.concat([writeStr(primary.email), writeStr('wrong-password')]),
      ),
    );
    const { code, ok } = readCode(reader);
    assert.equal(code, AuthCode.BadCredentials, 'wrong passwd is rejected');
    assert.equal(ok, 0);
    wrong.close();
  }

  // Strong B: an auth token revoked in the DB is detected by the next heartbeat even
  // though the session's cached deadline is still in the future.
  client = await Client.connect();
  const strong = await login(client, primary);
  db.prepare('DELETE FROM auth_token WHERE token = ?').run(strong.token);
  {
    const reader = new Reader(await client.request(Cmd.AuthHeartbeat));
    const { code, ok } = readCode(reader);
    assert.equal(code, AuthCode.AuthTokenRejected, 'heartbeat notices a revoked auth token');
    assert.equal(ok, 0);
  }
  client.close();
  console.log('   revoked auth token detected by heartbeat: ok');

  // A fixed-expiry auth token that is already past is rejected by resume.
  client = await Client.connect();
  const expiring = await login(client, primary);
  const past = Math.floor(Date.now() / 1000) - 1;
  db.prepare('UPDATE auth_token SET expires_at = ? WHERE token = ?').run(past, expiring.token);
  {
    const probe = await Client.connect();
    const reader = new Reader(await probe.request(Cmd.AuthResume, writeStr(expiring.token)));
    const { code, ok } = readCode(reader);
    assert.equal(code, AuthCode.AuthTokenRejected, 'expired auth token is rejected');
    assert.equal(ok, 0);
    probe.close();
  }
  client.close();
  console.log('   expired auth token rejected: ok');

  db.close();
  await stopServer(child);
  console.log('-- F1: green');
}

let db;
let child;
main().catch(async (error) => {
  console.error(error);
  try {
    await stopServer(child);
  } catch {}
  process.exit(1);
});
