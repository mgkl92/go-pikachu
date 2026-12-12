// F1 end-to-end check for the rewritten login/session/zone/role slice.
//
// Run with: node tests/f1.mjs
// The test seeds accounts and roles directly through node:sqlite, then exercises
// only the normal client protocol. There is no guest login and no server-side
// test backdoor.
import assert from 'node:assert/strict';
import { spawn, spawnSync } from 'node:child_process';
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
const migratePort = 12402;
const migrateV3Port = 12403;
const smtpPort = 12525;

const Cmd = {
  AuthLogin: 0x7e01,
  AuthResume: 0x7e03,
  AuthHeartbeat: 0x7e05,
  AuthLogout: 0x7e07,
  AuthKick: 0x7e0f,
  AuthRegisterRequest: 0x7e11,
  AuthRegisterVerify: 0x7e13,
  AuthPasswdChange: 0x7e21,
  AuthPasswdResetRequest: 0x7e23,
  AuthPasswdResetVerify: 0x7e25,
  ZoneList: 0x7f01,
  ZoneSelect: 0x7f03,
  ZoneExit: 0x7f05,
  RoleInfo: 0x8001,
  RoleCreate: 0x8003,
  HomeInfo: 0x5141,
};

const AuthCode = { Ok: 0, BadRequest: 1, BadCredentials: 2, IdentityNotVerified: 3,
  AlreadyAuthenticated: 4, AuthTokenRejected: 5, StorageFailed: 6, RateLimited: 7,
  AccountDisabled: 8, VerificationInvalid: 9, PasswdPolicy: 10, MailUnavailable: 11 };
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
  role.expNext = reader.u64();
  role.reputation = reader.u64();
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

  static async connect(targetPort = port) {
    const socket = await new Promise((resolve, reject) => {
      const attempt = net.connect({ port: targetPort, host: '127.0.0.1' }, () => resolve(attempt));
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

const reservedCodes = [];

function startSmtpCapture() {
  const messages = [];
  const server = net.createServer((socket) => {
    let buffer = '';
    let inData = false;
    let current = { from: '', to: [], data: '' };
    socket.setEncoding('utf8');
    socket.write('220 f1-capture ESMTP\r\n');
    socket.on('error', () => {});
    socket.on('data', (chunk) => {
      buffer += chunk;
      for (;;) {
        const end = buffer.indexOf('\r\n');
        if (end < 0) break;
        const line = buffer.slice(0, end);
        buffer = buffer.slice(end + 2);
        if (inData) {
          if (line === '.') {
            inData = false;
            messages.push(current);
            current = { from: '', to: [], data: '' };
            socket.write('250 2.0.0 queued\r\n');
          } else {
            current.data += (line.startsWith('..') ? line.slice(1) : line) + '\n';
          }
          continue;
        }
        const upper = line.toUpperCase();
        if (upper.startsWith('EHLO')) {
          socket.write('250-f1-capture\r\n250 SIZE 1048576\r\n');
        } else if (upper.startsWith('HELO')) {
          socket.write('250 f1-capture\r\n');
        } else if (upper.startsWith('AUTH ')) {
          socket.write('235 2.7.0 ok\r\n');
        } else if (upper.startsWith('MAIL FROM:')) {
          current.from = line.slice(10).trim();
          socket.write('250 2.1.0 ok\r\n');
        } else if (upper.startsWith('RCPT TO:')) {
          current.to.push(line.slice(8).trim());
          socket.write('250 2.1.5 ok\r\n');
        } else if (upper === 'DATA') {
          inData = true;
          socket.write('354 end with .\r\n');
        } else if (upper === 'QUIT') {
          socket.write('221 bye\r\n');
          socket.end();
        } else {
          socket.write('250 ok\r\n');
        }
      }
    });
  });
  return new Promise((resolve, reject) => {
    server.once('error', reject);
    server.listen(smtpPort, '127.0.0.1', () => resolve({ server, messages }));
  });
}

function hashToken(token) {
  return crypto.createHash('sha256').update(token).digest('hex');
}

function findCode(data) {
  const match = /\b([0-9a-f]{32})\b/.exec(data);
  return match ? match[1] : null;
}

function extractCode(data) {
  const code = findCode(data);
  assert.ok(code, 'mail carries a verification code');
  reservedCodes.push(code);
  return code;
}

function countAccounts(database) {
  return Number(database.prepare('SELECT count(*) AS n FROM account').get().n);
}

function countVerifications(database, normalized) {
  return Number(
    database
      .prepare('SELECT count(*) AS n FROM account_verification WHERE normalized = ?')
      .get(normalized).n,
  );
}

function startServer({ db = dbPath, listenPort = port, extraArgs = [] } = {}) {
  fs.mkdirSync(path.dirname(db), { recursive: true });
  const child = spawn(
    exe,
    [
      '--port', String(listenPort),
      '--db', db,
      '--zones', zonesPath,
      '--mail-host', '127.0.0.1',
      '--mail-port', String(smtpPort),
      '--mail-from', 'noreply@pkq.test',
      '--token-cleanup-seconds', '1',
      ...extraArgs,
    ],
    { cwd: serverDir, stdio: ['ignore', 'pipe', 'pipe'] },
  );
  child.stdout.setEncoding('utf8');
  child.stderr.setEncoding('utf8');
  const log = [];
  child.stdout.on('data', (text) => log.push(text));
  child.stderr.on('data', (text) => log.push(text));
  child.log = log;
  serverLogs.push(log);
  return child;
}

async function waitForListen(child, listenPort = port) {
  for (let i = 0; i < 100; ++i) {
    if (child.exitCode !== null) throw new Error('server exited: ' + child.log.join(''));
    try {
      const probe = net.connect({ port: listenPort, host: '127.0.0.1' });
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

function seedAccount({ email, passwd, zoneId = 1, roleName = null, verified = true, status = 0 }) {
  const now = Math.floor(Date.now() / 1000);
  const accountUuid = crypto.randomBytes(16);
  const identityUuid = crypto.randomBytes(16);
  const encoded = PasswdHashes.get(passwd);
  assert.ok(encoded, `missing test hash for ${passwd}`);

  db.prepare('INSERT INTO account(uuid, status, created_at, last_login_at) VALUES (?, ?, ?, ?)')
    .run(accountUuid, status, now, 0);
  db.prepare(
    'INSERT INTO account_identity(uuid, account_uuid, kind, normalized, verified_at) ' +
      'VALUES (?, ?, ?, ?, ?)',
  ).run(identityUuid, accountUuid, 1, email.toLowerCase(), verified ? now : 0);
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
    // Mirror what RoleStore::Create writes: the town ships with its three
    // buildings built at level 1.
    for (const kind of [1, 2, 3]) {
      db.prepare('INSERT INTO role_building(role_uuid, kind, level) VALUES (?, ?, 1)').run(
        roleUuid,
        kind,
      );
    }
  }
  return { email, passwd, accountUuid, roleUuid };
}

async function loginRaw(client, email, passwd) {
  const payload = Buffer.concat([writeStr(email), writeStr(passwd)]);
  const reader = new Reader(await client.request(Cmd.AuthLogin, payload));
  const { code, ok } = readCode(reader);
  const result = { code, ok };
  if (ok === 1) {
    result.token = reader.str();
    result.expiresAt = reader.u64();
    result.now = reader.u64();
  }
  assert.equal(reader.remaining, 0, 'login reply has no trailing bytes');
  return result;
}

async function login(client, account) {
  const result = await loginRaw(client, account.email, account.passwd);
  assert.equal(result.code, AuthCode.Ok, 'login code');
  assert.equal(result.ok, 1, 'login ok');
  assert.equal(result.token.length, 64, 'token is 64 hex chars');
  assert.match(result.token, /^[0-9a-f]{64}$/, 'token is hex');
  assert.ok(result.expiresAt > result.now, 'auth token outlives login');
  return result;
}

async function readKickOrNull(client, timeoutMs = 1500) {
  try {
    const frame = await client.readFrame(timeoutMs);
    assert.equal(frame.cmd, Cmd.AuthKick, 'displaced socket gets a kick');
    return new Reader(frame.payload).u16();
  } catch {
    return null;
  }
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

// sc_home_info is the shipped layout and carries no result code.
function parseHomeInfo(reader) {
  const stage = reader.u8();
  const count = reader.u16();
  const buildings = [];
  for (let i = 0; i < count; ++i) {
    buildings.push({ kind: reader.u32(), level: reader.u32(), max: reader.u32() });
  }
  return { stage, buildings, winRate: reader.u32() };
}

async function homeInfo(client) {
  const reader = new Reader(await client.request(Cmd.HomeInfo));
  const info = parseHomeInfo(reader);
  assert.equal(reader.remaining, 0, 'home info has no trailing bytes');
  return info;
}

async function registerRequest(client, email) {
  const reader = new Reader(await client.request(Cmd.AuthRegisterRequest, writeStr(email)));
  const { code, ok } = readCode(reader);
  assert.equal(reader.remaining, 0, 'register request reply has no trailing bytes');
  return { code, ok };
}

async function registerVerify(client, email, code, passwd) {
  const payload = Buffer.concat([writeStr(email), writeStr(code), writeStr(passwd)]);
  const reader = new Reader(await client.request(Cmd.AuthRegisterVerify, payload));
  const { code: resultCode, ok } = readCode(reader);
  const result = { code: resultCode, ok };
  if (ok) {
    result.token = reader.str();
    result.expiresAt = reader.u64();
    result.now = reader.u64();
  }
  assert.equal(reader.remaining, 0, 'register verify reply has no trailing bytes');
  return result;
}

async function passwdChange(client, currentPasswd, newPasswd) {
  const payload = Buffer.concat([writeStr(currentPasswd), writeStr(newPasswd)]);
  const reader = new Reader(await client.request(Cmd.AuthPasswdChange, payload));
  const { code, ok } = readCode(reader);
  assert.equal(reader.remaining, 0, 'passwd change reply has no trailing bytes');
  return { code, ok };
}

async function passwdResetRequest(client, email) {
  const reader = new Reader(await client.request(Cmd.AuthPasswdResetRequest, writeStr(email)));
  const { code, ok } = readCode(reader);
  assert.equal(reader.remaining, 0, 'reset request reply has no trailing bytes');
  return { code, ok };
}

async function passwdResetVerify(client, email, code, newPasswd) {
  const payload = Buffer.concat([writeStr(email), writeStr(code), writeStr(newPasswd)]);
  const reader = new Reader(await client.request(Cmd.AuthPasswdResetVerify, payload));
  const { code: resultCode, ok } = readCode(reader);
  assert.equal(reader.remaining, 0, 'reset verify reply has no trailing bytes');
  return { code: resultCode, ok };
}

// Version 2 is the schema this repository shipped before the registration
// slice: everything except the pending-verification table.
function createV2Database(file) {
  for (const suffix of ['', '-wal', '-shm']) fs.rmSync(file + suffix, { force: true });
  const legacy = new DatabaseSync(file);
  legacy.exec(`
    PRAGMA user_version=2;
    CREATE TABLE account(
      uuid BLOB PRIMARY KEY NOT NULL,
      status INTEGER NOT NULL DEFAULT 0,
      created_at INTEGER NOT NULL,
      last_login_at INTEGER NOT NULL DEFAULT 0);
    CREATE TABLE account_identity(
      uuid BLOB PRIMARY KEY NOT NULL,
      account_uuid BLOB NOT NULL REFERENCES account(uuid),
      kind INTEGER NOT NULL,
      normalized TEXT NOT NULL,
      verified_at INTEGER NOT NULL,
      UNIQUE(kind, normalized));
    CREATE TABLE account_credential(
      account_uuid BLOB PRIMARY KEY NOT NULL REFERENCES account(uuid),
      password_hash TEXT NOT NULL,
      updated_at INTEGER NOT NULL);
    CREATE TABLE role(
      uuid BLOB PRIMARY KEY NOT NULL,
      account_uuid BLOB NOT NULL REFERENCES account(uuid),
      zone_id INTEGER NOT NULL,
      name TEXT NOT NULL,
      level INTEGER NOT NULL DEFAULT 1,
      exp INTEGER NOT NULL DEFAULT 0,
      gold INTEGER NOT NULL DEFAULT 0,
      diamond INTEGER NOT NULL DEFAULT 0,
      energy INTEGER NOT NULL DEFAULT 120,
      vip_level INTEGER NOT NULL DEFAULT 0,
      created_at INTEGER NOT NULL,
      UNIQUE(account_uuid, zone_id));
    CREATE TABLE auth_token(
      token TEXT PRIMARY KEY NOT NULL,
      account_uuid BLOB NOT NULL UNIQUE REFERENCES account(uuid),
      issued_at INTEGER NOT NULL,
      expires_at INTEGER NOT NULL);
  `);
  legacy.close();
}

async function runMigrationTest() {
  const file = path.join(dbDir, 'migrate.db');
  createV2Database(file);

  const migrationChild = startServer({ db: file, listenPort: migratePort });
  await waitForListen(migrationChild, migratePort);

  const probe = await Client.connect(migratePort);
  const request = await registerRequest(probe, 'migrate@example.com');
  assert.equal(request.code, AuthCode.Ok, 'a v2 database accepts a register request');
  const code = extractCode(smtp.messages.at(-1).data);
  const verify = await registerVerify(probe, 'migrate@example.com', code, 'migrate-passwd');
  assert.equal(verify.code, AuthCode.Ok, 'a v2 database verifies and creates the account');
  probe.close();
  await stopServer(migrationChild);

  const check = new DatabaseSync(file);
  assert.equal(Number(check.prepare('PRAGMA user_version').get().user_version), 6, 'schema v6');
  assert.equal(countAccounts(check), 1, 'migrated database holds the new account');
  assert.ok(
    check.prepare('PRAGMA table_info(role)').all().some((column) => column.name === 'reputation'),
    'the migration adds the role reputation column',
  );
  check.close();
  console.log('   v2 database migrates to v6: ok');
}

// Version 3 stored bearer tokens in plaintext. The upgrade must drop them.
function createV3Database(file) {
  createV2Database(file);
  const legacy = new DatabaseSync(file);
  const now = Math.floor(Date.now() / 1000);
  const accountUuid = crypto.randomBytes(16);
  const identityUuid = crypto.randomBytes(16);
  legacy.exec(`
    CREATE TABLE account_verification(
      kind INTEGER NOT NULL,
      normalized TEXT NOT NULL,
      secret_hash TEXT NOT NULL,
      created_at INTEGER NOT NULL,
      expires_at INTEGER NOT NULL,
      last_sent_at INTEGER NOT NULL,
      attempts INTEGER NOT NULL DEFAULT 0,
      PRIMARY KEY(kind, normalized));
    PRAGMA user_version=3;
  `);
  legacy
    .prepare('INSERT INTO account(uuid, status, created_at, last_login_at) VALUES (?, 0, ?, 0)')
    .run(accountUuid, now);
  legacy
    .prepare(
      'INSERT INTO account_identity(uuid, account_uuid, kind, normalized, verified_at) ' +
        'VALUES (?, ?, 1, ?, ?)',
    )
    .run(identityUuid, accountUuid, 'v3@example.com', now);
  legacy
    .prepare('INSERT INTO account_credential(account_uuid, password_hash, updated_at) VALUES (?, ?, ?)')
    .run(accountUuid, PasswdHashes.get('f1-password'), now);
  const token = 'ab'.repeat(32);
  legacy
    .prepare('INSERT INTO auth_token(token, account_uuid, issued_at, expires_at) VALUES (?, ?, ?, ?)')
    .run(token, accountUuid, now, now + 3600);
  legacy.close();
  return token;
}

async function runV3MigrationTest() {
  const file = path.join(dbDir, 'migrate-v3.db');
  const staleToken = createV3Database(file);

  const migrationChild = startServer({ db: file, listenPort: migrateV3Port });
  await waitForListen(migrationChild, migrateV3Port);

  const probe = await Client.connect(migrateV3Port);
  const reader = new Reader(await probe.request(Cmd.AuthResume, writeStr(staleToken)));
  assert.equal(readCode(reader).code, AuthCode.AuthTokenRejected, 'plaintext token is invalidated');
  probe.close();
  await stopServer(migrationChild);

  const check = new DatabaseSync(file);
  assert.equal(Number(check.prepare('PRAGMA user_version').get().user_version), 6, 'schema v6');
  assert.equal(
    Number(check.prepare('SELECT count(*) AS n FROM auth_token').get().n),
    0,
    'plaintext tokens are dropped',
  );
  check.close();
  console.log('   v3 database migrates to v6 and drops plaintext tokens: ok');
}

async function main() {
  assert.ok(fs.existsSync(exe), `build the server first (${exe})`);
  smtp = await startSmtpCapture();
  await runMigrationTest();
  await runV3MigrationTest();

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

  // Homeland info needs an in-game session; outside one it answers with the
  // usual result code instead of the shipped body.
  {
    const reader = new Reader(await client.request(Cmd.HomeInfo));
    const { code, ok } = readCode(reader);
    assert.equal(code, RoleCode.NoRole, 'home info needs an in-game session');
    assert.equal(ok, 0);
    assert.equal(reader.remaining, 0, 'the refusal is the plain 3 byte code');
  }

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
  assert.equal(info.exp, 0);
  // config/role_level_exp.conf: level 1 -> 2 costs 10 exp.
  assert.equal(info.expNext, 10, 'role info carries the exp-to-next for its level');
  assert.equal(info.reputation, 0, 'a fresh role has no reputation');

  const home = await homeInfo(client);
  assert.equal(home.stage, 1, 'homeland stage');
  assert.equal(home.winRate, 0, 'no bounty win-rate gate');
  assert.deepEqual(
    home.buildings,
    [
      { kind: 1, level: 1, max: 20 },
      { kind: 2, level: 1, max: 20 },
      { kind: 3, level: 1, max: 20 },
    ],
    'the town ships with its three buildings built at level 1 of 20',
  );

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
  assert.deepEqual(
    (await homeInfo(client)).buildings.map((b) => [b.kind, b.level]),
    [
      [1, 1],
      [2, 1],
      [3, 1],
    ],
    'a newly created role owns its three level 1 buildings',
  );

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
  assert.equal(
    Number(
      db.prepare('SELECT count(*) AS n FROM auth_token WHERE token_hash = ?').get(strong.token).n,
    ),
    0,
    'raw bearer token is not stored',
  );
  assert.equal(
    Number(
      db
        .prepare('SELECT count(*) AS n FROM auth_token WHERE token_hash = ?')
        .get(hashToken(strong.token)).n,
    ),
    1,
    'token digest is stored',
  );
  db.prepare('DELETE FROM auth_token WHERE token_hash = ?').run(hashToken(strong.token));
  {
    const reader = new Reader(await client.request(Cmd.AuthHeartbeat));
    const { code, ok } = readCode(reader);
    assert.equal(code, AuthCode.AuthTokenRejected, 'heartbeat notices a revoked auth token');
    assert.equal(ok, 0);
  }
  {
    const kick = await client.readFrame(2000);
    assert.equal(kick.cmd, Cmd.AuthKick, 'revoked token kicks the socket');
    assert.equal(new Reader(kick.payload).u16(), 4, 'kick reason is token revoked');
  }
  client.close();
  console.log('   revoked auth token detected by heartbeat: ok');

  // A fixed-expiry auth token that is already past is rejected by resume.
  client = await Client.connect();
  const expiring = await login(client, primary);
  const past = Math.floor(Date.now() / 1000) - 1;
  db.prepare('UPDATE auth_token SET expires_at = ? WHERE token_hash = ?').run(
    past,
    hashToken(expiring.token),
  );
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

  // The periodic task removes tokens nobody asked about.
  {
    const probe = await Client.connect();
    const stale = await login(probe, primary);
    db.prepare('UPDATE auth_token SET expires_at = ? WHERE token_hash = ?').run(
      Math.floor(Date.now() / 1000) - 1,
      hashToken(stale.token),
    );
    let remaining = 1;
    for (let i = 0; i < 40 && remaining > 0; ++i) {
      await new Promise((resolve) => setTimeout(resolve, 100));
      remaining = Number(
        db
          .prepare('SELECT count(*) AS n FROM auth_token WHERE token_hash = ?')
          .get(hashToken(stale.token)).n,
      );
    }
    assert.equal(remaining, 0, 'expired token is removed by the periodic task');
    probe.close();
  }
  console.log('   periodic expired-token cleanup: ok');

  // Operator revoke from a second process reaches the online socket as a kick.
  {
    const target = seedAccount({
      email: 'admin-revoke@example.com',
      passwd: 'f1-password',
      roleName: null,
    });
    const probe = await Client.connect();
    await login(probe, target);
    const revoke = spawnSync(
      exe,
      [
        '--db', dbPath,
        '--log-file', path.join(dbDir, 'admin.log'),
        '--revoke-account', target.accountUuid.toString('hex'),
      ],
      { cwd: serverDir, encoding: 'utf8' },
    );
    assert.equal(revoke.status, 0, revoke.stderr);
    assert.match(revoke.stdout, /revoked 1 token/, 'operator revoke removed the token');
    const reader = new Reader(await probe.request(Cmd.AuthHeartbeat));
    assert.equal(readCode(reader).code, AuthCode.AuthTokenRejected, 'revoked token is refused');
    const kick = await probe.readFrame(2000);
    assert.equal(kick.cmd, Cmd.AuthKick, 'revoked socket is kicked');
    assert.equal(new Reader(kick.payload).u16(), 4, 'kick reason is token revoked');
    probe.close();
  }
  console.log('   operator revoke kicks the online socket: ok');

  console.log('-- F1: registration');
  const accountsBefore = countAccounts(db);
  const mailBefore = smtp.messages.length;
  const regEmail = 'Reg@Example.com';
  const normalized = 'reg@example.com';

  // A request issues exactly one mail and creates nothing yet.
  let probe = await Client.connect();
  let reply = await registerRequest(probe, '  ' + regEmail + ' ');
  assert.equal(reply.code, AuthCode.Ok, 'register request accepted');
  assert.equal(reply.ok, 1);
  assert.equal(smtp.messages.length, mailBefore + 1, 'exactly one mail');
  assert.ok(
    smtp.messages[mailBefore].to[0].includes(normalized),
    'mail goes to the normalized identity',
  );
  const regCode = extractCode(smtp.messages[mailBefore].data);
  assert.equal(countAccounts(db), accountsBefore, 'no account before verification');
  assert.equal(countVerifications(db, normalized), 1, 'pending row stored for the normalized identity');

  // The resend cooldown answers the same way and sends no second mail.
  reply = await registerRequest(probe, regEmail);
  assert.equal(reply.code, AuthCode.RateLimited, 'resend cooldown');
  assert.equal(smtp.messages.length, mailBefore + 1, 'cooldown sends no mail');

  // Wrong code and a weak passwd are rejected without creating an account.
  reply = await registerVerify(probe, regEmail, '0'.repeat(32), 'reg-passwd');
  assert.equal(reply.code, AuthCode.VerificationInvalid, 'wrong code rejected');
  assert.equal(countAccounts(db), accountsBefore);
  reply = await registerVerify(probe, regEmail, regCode, 'short');
  assert.equal(reply.code, AuthCode.PasswdPolicy, 'short passwd rejected');
  assert.equal(countAccounts(db), accountsBefore, 'policy failure keeps the code');
  reply = await registerVerify(probe, regEmail, regCode, 'x'.repeat(129));
  assert.equal(reply.code, AuthCode.PasswdPolicy, 'oversized passwd rejected');
  assert.equal(countAccounts(db), accountsBefore, 'oversized passwd keeps the code');

  // The right code creates the account and returns a usable token.
  reply = await registerVerify(probe, regEmail, regCode, 'reg-passwd');
  assert.equal(reply.code, AuthCode.Ok, 'verify creates the account');
  assert.equal(reply.ok, 1);
  assert.match(reply.token, /^[0-9a-f]{64}$/, 'register verify returns an auth token');
  assert.ok(reply.expiresAt > reply.now, 'auth token outlives registration');
  assert.equal(countAccounts(db), accountsBefore + 1, 'one account created');
  assert.equal(countVerifications(db, normalized), 0, 'code is consumed');

  // The code is single use, and the socket is now authenticated.
  reply = await registerRequest(probe, regEmail);
  assert.equal(reply.code, AuthCode.AlreadyAuthenticated, 'register on an authed socket is refused');
  const replayProbe = await Client.connect();
  reply = await registerVerify(replayProbe, regEmail, regCode, 'reg-passwd');
  assert.equal(reply.code, AuthCode.VerificationInvalid, 'code is single use');
  replayProbe.close();
  probe.close();

  // The new passwd logs in, and a duplicate request only sends a notice.
  probe = await Client.connect();
  await login(probe, { email: normalized, passwd: 'reg-passwd' });
  probe.close();
  probe = await Client.connect();
  reply = await registerRequest(probe, regEmail);
  assert.equal(reply.code, AuthCode.Ok, 'duplicate request looks identical');
  assert.equal(smtp.messages.length, mailBefore + 2, 'one notice mail');
  assert.match(smtp.messages[mailBefore + 1].data, /already exists/i, 'notice wording');
  assert.equal(findCode(smtp.messages[mailBefore + 1].data), null, 'notice carries no code');
  assert.equal(countAccounts(db), accountsBefore + 1, 'no second account for the same email');
  reply = await registerRequest(probe, 'not-an-email');
  assert.equal(reply.code, AuthCode.BadRequest, 'malformed identity rejected');
  assert.equal(smtp.messages.length, mailBefore + 2, 'bad identity sends no mail');
  probe.close();

  // An unverified identity can never log in.
  seedAccount({
    email: 'unverified@example.com',
    passwd: 'f1-password',
    roleName: null,
    verified: false,
  });
  {
    const unverified = await Client.connect();
    const reader = new Reader(
      await unverified.request(
        Cmd.AuthLogin,
        Buffer.concat([writeStr('unverified@example.com'), writeStr('f1-password')]),
      ),
    );
    const { code, ok } = readCode(reader);
    assert.equal(code, AuthCode.IdentityNotVerified, 'unverified identity is refused');
    assert.equal(ok, 0);
    unverified.close();
  }

  // Expired codes are rejected and pruned.
  {
    const expired = await Client.connect();
    reply = await registerRequest(expired, 'expired@example.com');
    assert.equal(reply.code, AuthCode.Ok);
    const expiredCode = extractCode(smtp.messages.at(-1).data);
    db.prepare('UPDATE account_verification SET expires_at = ? WHERE normalized = ?').run(
      Math.floor(Date.now() / 1000) - 1,
      'expired@example.com',
    );
    reply = await registerVerify(expired, 'expired@example.com', expiredCode, 'expired-passwd');
    assert.equal(reply.code, AuthCode.VerificationInvalid, 'expired code rejected');
    assert.equal(countVerifications(db, 'expired@example.com'), 0, 'expired row removed');
    expired.close();
  }

  // Five misses prune the row; the correct code no longer works.
  {
    const accountsBeforeAttempts = countAccounts(db);
    const attempts = await Client.connect();
    reply = await registerRequest(attempts, 'attempts@example.com');
    assert.equal(reply.code, AuthCode.Ok);
    const attemptsCode = extractCode(smtp.messages.at(-1).data);
    for (let i = 0; i < 5; ++i) {
      reply = await registerVerify(attempts, 'attempts@example.com', 'f'.repeat(32), 'attempts-passwd');
      assert.equal(reply.code, AuthCode.VerificationInvalid, `miss ${i + 1} rejected`);
    }
    assert.equal(countVerifications(db, 'attempts@example.com'), 0, 'row pruned after the last miss');
    reply = await registerVerify(attempts, 'attempts@example.com', attemptsCode, 'attempts-passwd');
    assert.equal(reply.code, AuthCode.VerificationInvalid, 'correct code is gone after too many misses');
    assert.equal(countAccounts(db), accountsBeforeAttempts, 'failed attempts create no account');
    attempts.close();
  }

  // No code or passwd reaches the log.
  const combinedLog = serverLogs.map((lines) => lines.join('')).join('');
  for (const issued of reservedCodes) {
    assert.ok(!combinedLog.includes(issued), 'verification code is not logged');
  }
  assert.ok(!combinedLog.includes('reg-passwd'), 'passwd is not logged');
  console.log('   register / verify / cooldown / expiry / attempts: ok');

  console.log('-- F1: account state');
  const banned = seedAccount({
    email: 'banned@example.com',
    passwd: 'f1-password',
    roleName: null,
    status: 1,
  });
  {
    const probe = await Client.connect();
    const result = await loginRaw(probe, banned.email, banned.passwd);
    assert.equal(result.code, AuthCode.AccountDisabled, 'banned login is refused');
    probe.close();
  }

  // A ban enforced while online is noticed by heartbeat and pushed as a kick.
  {
    const online = seedAccount({
      email: 'online-ban@example.com',
      passwd: 'f1-password',
      roleName: null,
    });
    const probe = await Client.connect();
    await login(probe, online);
    db.prepare('UPDATE account SET status = 1 WHERE uuid = ?').run(online.accountUuid);
    const reader = new Reader(await probe.request(Cmd.AuthHeartbeat));
    assert.equal(readCode(reader).code, AuthCode.AccountDisabled, 'heartbeat notices the ban');
    const kick = await probe.readFrame(2000);
    assert.equal(kick.cmd, Cmd.AuthKick, 'banned socket is kicked');
    assert.equal(new Reader(kick.payload).u16(), 6, 'kick reason is account banned');
    probe.close();
  }

  // Resume re-checks the account and drops the token of a banned identity.
  {
    const toBan = seedAccount({
      email: 'resume-ban@example.com',
      passwd: 'f1-password',
      roleName: null,
    });
    const first = await Client.connect();
    const issued = await login(first, toBan);
    db.prepare('UPDATE account SET status = 1 WHERE uuid = ?').run(toBan.accountUuid);
    const probe = await Client.connect();
    let reader = new Reader(await probe.request(Cmd.AuthResume, writeStr(issued.token)));
    assert.equal(readCode(reader).code, AuthCode.AccountDisabled, 'banned resume is refused');
    reader = new Reader(await probe.request(Cmd.AuthResume, writeStr(issued.token)));
    assert.equal(readCode(reader).code, AuthCode.AuthTokenRejected, 'banned resume revokes the token');
    probe.close();
    first.close();
  }

  // An unverified identity cannot use a token issued before enforcement.
  {
    const unverified = seedAccount({
      email: 'resume-unverified@example.com',
      passwd: 'f1-password',
      roleName: null,
      verified: false,
    });
    const token = crypto.randomBytes(32).toString('hex');
    const now = Math.floor(Date.now() / 1000);
    db.prepare('INSERT INTO auth_token(token_hash, account_uuid, issued_at, expires_at) VALUES (?, ?, ?, ?)')
      .run(hashToken(token), unverified.accountUuid, now, now + 3600);
    const probe = await Client.connect();
    const reader = new Reader(await probe.request(Cmd.AuthResume, writeStr(token)));
    assert.equal(readCode(reader).code, AuthCode.IdentityNotVerified, 'unverified resume is refused');
    probe.close();
  }
  console.log('   ban on login / heartbeat / resume, unverified resume: ok');

  // Two logins racing for one account leave exactly one live socket.
  {
    const left = await Client.connect();
    const right = await Client.connect();
    const payload = Buffer.concat([writeStr(primary.email), writeStr(primary.passwd)]);
    const [leftReply, rightReply] = await Promise.all([
      left.request(Cmd.AuthLogin, payload),
      right.request(Cmd.AuthLogin, payload),
    ]);
    assert.equal(readCode(new Reader(leftReply)).code, AuthCode.Ok, 'left login succeeded');
    assert.equal(readCode(new Reader(rightReply)).code, AuthCode.Ok, 'right login succeeded');
    const leftKick = await readKickOrNull(left);
    const rightKick = await readKickOrNull(right);
    assert.equal(
      (leftKick === null ? 0 : 1) + (rightKick === null ? 0 : 1),
      1,
      'exactly one racing socket is displaced',
    );
    assert.equal(leftKick ?? rightKick, 1, 'displacement reason is another login');
    const live = leftKick === null ? left : right;
    const beat = await heartbeat(live);
    assert.ok(beat.expiresAt > 0, 'the surviving session still heartbeats');
    left.close();
    right.close();
  }
  console.log('   concurrent logins keep one live session: ok');

  console.log('-- F1: throttling');
  const limited = seedAccount({
    email: 'limited@example.com',
    passwd: 'f1-password',
    roleName: null,
  });
  {
    const probe = await Client.connect();
    for (let i = 0; i < 10; ++i) {
      const result = await loginRaw(probe, limited.email, 'wrong-passwd');
      assert.equal(result.code, AuthCode.BadCredentials, `failed login ${i + 1} is checked`);
    }
    const result = await loginRaw(probe, limited.email, limited.passwd);
    assert.equal(result.code, AuthCode.RateLimited, 'correct passwd is refused once limited');
    probe.close();
  }

  // The limit is per identity: another account still logs in from the same IP.
  {
    const probe = await Client.connect();
    const result = await loginRaw(probe, second.email, second.passwd);
    assert.equal(result.code, AuthCode.Ok, 'another identity is not limited');
    probe.close();
  }

  // Oversized passwd is rejected before any hashing work.
  {
    const probe = await Client.connect();
    const result = await loginRaw(probe, primary.email, 'x'.repeat(129));
    assert.equal(result.code, AuthCode.BadCredentials, 'oversized passwd is rejected');
    probe.close();
  }

  // Per-IP limit: exhaust it with distinct identities, then a valid login fails.
  {
    const probe = await Client.connect();
    let limitedAt = -1;
    for (let i = 0; i < 40 && limitedAt < 0; ++i) {
      const result = await loginRaw(probe, `ip-${i}@example.com`, 'wrong-passwd');
      if (result.code === AuthCode.RateLimited) limitedAt = i;
    }
    assert.ok(limitedAt >= 0, 'per-IP limit is reached');
    const result = await loginRaw(probe, primary.email, primary.passwd);
    assert.equal(result.code, AuthCode.RateLimited, 'a valid login is refused once the IP is limited');
    probe.close();
  }
  console.log('   per-identity and per-IP login limits: ok');

  // Throttling exhausted the per-process login limiter, so the passwd tests
  // restart the server instead of faking a fresh source address.
  await stopServer(child);
  child = startServer();
  await waitForListen(child);

  console.log('-- F1: passwd lifecycle');
  {
    const changer = seedAccount({
      email: 'changer@example.com',
      passwd: 'f1-password',
      roleName: null,
    });
    const probe = await Client.connect();
    const before = await login(probe, changer);

    let reply = await passwdChange(probe, 'wrong-passwd', 'changed-passwd');
    assert.equal(reply.code, AuthCode.BadCredentials, 'wrong current passwd refused');

    reply = await passwdChange(probe, changer.passwd, 'short');
    assert.equal(reply.code, AuthCode.PasswdPolicy, 'weak new passwd refused');

    reply = await passwdChange(probe, changer.passwd, 'changed-passwd');
    assert.equal(reply.code, AuthCode.Ok, 'passwd changed');
    assert.equal(reply.ok, 1);
    probe.close();

    // The reply revokes every token, so the pre-change token cannot resume.
    const resumeProbe = await Client.connect();
    const resumed = new Reader(await resumeProbe.request(Cmd.AuthResume, writeStr(before.token)));
    assert.equal(readCode(resumed).code, AuthCode.AuthTokenRejected, 'change revoked the token');
    resumeProbe.close();

    const stale = await Client.connect();
    reply = await loginRaw(stale, changer.email, changer.passwd);
    assert.equal(reply.code, AuthCode.BadCredentials, 'old passwd refused');
    stale.close();

    const fresh = await Client.connect();
    await login(fresh, { email: changer.email, passwd: 'changed-passwd' });
    fresh.close();
    console.log('   change: wrong current / policy / revoke / re-login: ok');
  }

  {
    const target = seedAccount({
      email: 'reset@example.com',
      passwd: 'f1-password',
      roleName: null,
    });
    const online = await Client.connect();
    await login(online, target);

    const mailBefore = smtp.messages.length;
    const probe = await Client.connect();
    let reply = await passwdResetRequest(probe, 'Reset@Example.com');
    assert.equal(reply.code, AuthCode.Ok, 'reset request accepted');
    assert.equal(smtp.messages.length, mailBefore + 1, 'one reset mail');
    assert.match(smtp.messages[mailBefore].data, /password reset/i, 'mail names the flow');
    const resetCode = extractCode(smtp.messages[mailBefore].data);

    // An unknown address gets the same answer and no mail.
    reply = await passwdResetRequest(probe, 'nobody@example.com');
    assert.equal(reply.code, AuthCode.Ok, 'unknown address looks identical');
    assert.equal(smtp.messages.length, mailBefore + 1, 'unknown address gets no mail');

    reply = await passwdResetVerify(probe, target.email, '0'.repeat(32), 'reset-passwd');
    assert.equal(reply.code, AuthCode.VerificationInvalid, 'wrong reset code refused');
    reply = await passwdResetVerify(probe, target.email, resetCode, 'short');
    assert.equal(reply.code, AuthCode.PasswdPolicy, 'weak reset passwd refused');

    reply = await passwdResetVerify(probe, target.email, resetCode, 'reset-passwd');
    assert.equal(reply.code, AuthCode.Ok, 'reset completed');
    assert.equal(reply.ok, 1);
    probe.close();

    const replay = await Client.connect();
    reply = await passwdResetVerify(replay, target.email, resetCode, 'reset-passwd');
    assert.equal(reply.code, AuthCode.VerificationInvalid, 'reset code is single use');
    replay.close();

    // The reset revoked the token of the socket that was already online.
    const beat = new Reader(await online.request(Cmd.AuthHeartbeat));
    assert.equal(readCode(beat).code, AuthCode.AuthTokenRejected, 'heartbeat refused');
    const kick = await online.readFrame(2000);
    assert.equal(kick.cmd, Cmd.AuthKick, 'reset kick arrives');
    assert.equal(new Reader(kick.payload).u16(), 4, 'kick says token revoked');
    online.close();

    const stale = await Client.connect();
    reply = await loginRaw(stale, target.email, target.passwd);
    assert.equal(reply.code, AuthCode.BadCredentials, 'pre-reset passwd refused');
    stale.close();

    const fresh = await Client.connect();
    await login(fresh, { email: target.email, passwd: 'reset-passwd' });
    fresh.close();
    console.log('   reset: unknown address / code / single use / revoke: ok');
  }

  {
    const target = seedAccount({
      email: 'reset-expired@example.com',
      passwd: 'f1-password',
      roleName: null,
    });
    const probe = await Client.connect();
    let reply = await passwdResetRequest(probe, target.email);
    assert.equal(reply.code, AuthCode.Ok, 'reset request accepted');
    const expiredCode = extractCode(smtp.messages.at(-1).data);

    db.prepare(
      'UPDATE account_verification SET expires_at = ? WHERE kind = 2 AND normalized = ?',
    ).run(Math.floor(Date.now() / 1000) - 1, target.email);
    reply = await passwdResetVerify(probe, target.email, expiredCode, 'reset-passwd');
    assert.equal(reply.code, AuthCode.VerificationInvalid, 'expired reset code refused');
    assert.equal(
      Number(
        db
          .prepare(
            'SELECT count(*) AS n FROM account_verification WHERE kind = 2 AND normalized = ?',
          )
          .get(target.email).n,
      ),
      0,
      'expired reset row removed',
    );
    probe.close();
    console.log('   reset: expired code refused and pruned: ok');
  }

  // Config overrides and observability run in a fresh process so the counters
  // and the login window start at zero.
  await stopServer(child);
  child = startServer({
    extraArgs: [
      '--limit', 'login-ip=4/60',
      '--token-lifetime-days', '1',
      '--stats-interval', '1',
      '--log-level', 'debug',
    ],
  });
  await waitForListen(child);
  console.log('-- F1: config and observability');
  {
    const probe = await Client.connect();
    const first = await login(probe, primary);
    assert.ok(
      Math.abs(first.expiresAt - first.now - 86400) <= 5,
      '--token-lifetime-days sets the deadline',
    );
    probe.close();

    for (let i = 0; i < 3; ++i) {
      const attempt = await Client.connect();
      const reply = await loginRaw(attempt, `limit-${i}@example.com`, 'wrong-passwd');
      assert.equal(reply.code, AuthCode.BadCredentials, `attempt ${i + 1} is allowed`);
      attempt.close();
    }
    const blocked = await Client.connect();
    const reply = await loginRaw(blocked, primary.email, primary.passwd);
    assert.equal(reply.code, AuthCode.RateLimited, '--limit login-ip=4/60 applies');
    blocked.close();
  }

  {
    const bad = spawnSync(
      exe,
      ['--db', path.join(dbDir, 'limit-check.db'), '--limit', 'nope=1/60'],
      { cwd: serverDir, encoding: 'utf8' },
    );
    assert.equal(bad.status, 1, 'an unknown limit name exits 1');
    assert.match(bad.stdout + bad.stderr, /unknown name 'nope'/);
  }

  {
    const bad_port = spawnSync(exe, ['--port', '0'], { cwd: serverDir, encoding: 'utf8' });
    assert.equal(bad_port.status, 2, 'a bad --port exits 2');
    assert.match(bad_port.stdout + bad_port.stderr, /--port needs 1\.\.65535/);

    const bad_cleanup = spawnSync(exe, ['--token-cleanup-seconds', '-1'], {
      cwd: serverDir,
      encoding: 'utf8',
    });
    assert.equal(bad_cleanup.status, 2, 'a negative cleanup interval exits 2');
    assert.match(bad_cleanup.stdout + bad_cleanup.stderr, /non-negative/);
  }

  {
    const curve = path.join(dbDir, 'bad-level-curve.conf');
    fs.writeFileSync(curve, '# level|exp\n1|10\n3|70\n');
    const bad_curve = spawnSync(
      exe,
      ['--db', path.join(dbDir, 'bad-curve.db'), '--level-curve', curve],
      { cwd: serverDir, encoding: 'utf8' },
    );
    assert.equal(bad_curve.status, 1, 'a gapped level curve exits 1');
    assert.match(bad_curve.stdout + bad_curve.stderr, /level curve: .*expected level 2, got 3/);
  }

  // Register once more so the audit check owns a live code and token.
  const secrets = [];
  {
    const email = 'audit@example.com';
    const passwd = 'audit-passwd';
    const probe = await Client.connect();
    const request = await registerRequest(probe, email);
    assert.equal(request.code, AuthCode.Ok, 'audit registration requested');
    const code = extractCode(smtp.messages.at(-1).data);
    const verified = await registerVerify(probe, email, code, passwd);
    assert.equal(verified.code, AuthCode.Ok, 'audit registration completed');
    secrets.push(code, verified.token, passwd);
    probe.close();
  }

  for (let i = 0; i < 25 && !/\[metrics\]/.test(child.log.join('')); ++i) {
    await new Promise((resolve) => setTimeout(resolve, 200));
  }
  const processLogs = child.log.join('');
  assert.match(processLogs, /\[metrics\] [^\n]*login_ok=1/, 'metrics count the login');
  assert.match(
    processLogs,
    /\[metrics\] [^\n]*login_refused=3/,
    'metrics count the failed logins',
  );
  assert.match(
    processLogs,
    /\[metrics\] [^\n]*argon2_calls=[1-9][0-9]*[^\n]*argon2_avg_ms=[0-9]/,
    'metrics report Argon2 work and latency',
  );
  assert.match(processLogs, /\[metrics\] [^\n]*live_sessions=/, 'metrics report live sessions');

  const allLogs = serverLogs.flat().join('');
  assert.match(allLogs, /\[audit\] event=login result=ok/, 'login is audited');
  assert.match(allLogs, /\[audit\] event=login result=refused/, 'failed logins are audited');
  assert.match(allLogs, /\[audit\] event=register result=ok/, 'registration is audited');
  assert.match(allLogs, /\[audit\] event=kick result=sent/, 'kicks are audited');
  for (const secret of [...secrets, 'changed-passwd', 'reset-passwd', 'f1-password']) {
    assert.ok(!allLogs.includes(secret), 'passwd, code, and token stay out of the log');
  }
  assert.ok(!/[0-9a-f]{64}/.test(allLogs), 'no raw auth token reaches the log');
  console.log('   limits, lifetime, metrics, audit redaction: ok');

  db.close();
  await stopServer(child);
  smtp.server.close();
  console.log('-- F1: green');
}

let db;
let child;
let smtp;
const serverLogs = [];
main().catch(async (error) => {
  console.error(error);
  try {
    await stopServer(child);
  } catch {}
  process.exit(1);
});
