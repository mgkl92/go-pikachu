// Wire client for the go-pikachu server.
//
// C -> S: [u16 BE total][u8 flag][u16 BE cmd][payload]
// S -> C: [u32 BE total][u8 kind][u16 BE cmd][payload]
// Payload integers are big-endian, strings are [u16 length][UTF-8 bytes].

export const Cmd = {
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

export const AuthCode = {
  0: 'ok',
  1: '请求格式错误',
  2: '邮箱或密码错误',
  3: '账号未验证',
  4: '已经登录',
  5: '登录已失效',
  6: '服务器存储错误',
  7: '操作太频繁，请稍后再试',
  8: '账号已被禁用',
  9: '验证码无效或已过期',
  10: '密码长度需为 8-128 字节',
  11: '邮件服务不可用',
};

export const ZoneCode = {
  1: '请求格式错误',
  2: '区服不存在',
  3: '区服未开放',
  4: '尚未选择区服',
  5: '尚未登录',
  6: '服务器存储错误',
};

export const RoleCode = {
  1: '请求格式错误',
  2: '角色名不合法',
  3: '该区服已有角色',
  4: '尚未创建角色',
  5: '尚未登录',
  6: '服务器存储错误',
};

const CLIENT_HEADER = 5;
const SERVER_HEADER = 7;

const encoder = new TextEncoder();

export function encodeStr(value) {
  const bytes = encoder.encode(value);
  const out = new Uint8Array(2 + bytes.length);
  new DataView(out.buffer).setUint16(0, bytes.length);
  out.set(bytes, 2);
  return out;
}

export function encodeU32(value) {
  const out = new Uint8Array(4);
  new DataView(out.buffer).setUint32(0, value);
  return out;
}

export function concatBytes(...parts) {
  const total = parts.reduce((sum, part) => sum + part.length, 0);
  const out = new Uint8Array(total);
  let offset = 0;
  for (const part of parts) {
    out.set(part, offset);
    offset += part.length;
  }
  return out;
}

class PayloadReader {
  constructor(bytes) {
    this.bytes = bytes;
    this.view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    this.offset = 0;
  }

  u8() {
    const value = this.view.getUint8(this.offset);
    this.offset += 1;
    return value;
  }

  u16() {
    const value = this.view.getUint16(this.offset);
    this.offset += 2;
    return value;
  }

  u32() {
    const value = this.view.getUint32(this.offset);
    this.offset += 4;
    return value;
  }

  u64() {
    const value = this.view.getBigUint64(this.offset);
    this.offset += 8;
    return Number(value);
  }

  str() {
    const length = this.u16();
    const value = new TextDecoder().decode(this.bytes.slice(this.offset, this.offset + length));
    this.offset += length;
    return value;
  }

  // Named take() because this.bytes is the frame body itself.
  take(length) {
    const value = this.bytes.slice(this.offset, this.offset + length);
    this.offset += length;
    return value;
  }

  get remaining() {
    return this.bytes.length - this.offset;
  }
}

// role summaries are [16 bytes uuid][str name][u16 level]; the full info adds
// exp, gold, diamond, energy, vip level, the exp-to-next for that level, and
// reputation (徽章).
function readRole(reader, full) {
  const uuid = reader
    .take(16)
    .reduce((hex, byte) => hex + byte.toString(16).padStart(2, '0'), '');
  const role = { uuid, name: reader.str(), level: reader.u16() };
  if (!full) return role;
  role.exp = reader.u64();
  role.gold = reader.u64();
  role.diamond = reader.u32();
  role.energy = reader.u16();
  role.vipLevel = reader.u8();
  role.expNext = reader.u64();
  role.reputation = reader.u64();
  return role;
}

export class Connection {
  constructor(url) {
    this.url = url;
    this.ws = null;
    this.pending = new Map();
    this.onKick = null;
    this.closed = false;
  }

  open() {
    return new Promise((resolve, reject) => {
      const ws = new WebSocket(this.url);
      ws.binaryType = 'arraybuffer';
      this.ws = ws;
      ws.onopen = () => resolve();
      ws.onerror = () => {
        if (!this.closed) reject(new Error('无法连接服务器'));
      };
      ws.onclose = () => {
        this.closed = true;
        this.stopHeartbeat();
        for (const entry of this.pending.values()) {
          entry.reject(new Error('连接已断开'));
        }
        this.pending.clear();
      };
      ws.onmessage = (event) => this.receive(new Uint8Array(event.data));
    });
  }

  receive(frame) {
    if (frame.length < SERVER_HEADER) return;
    const view = new DataView(frame.buffer, frame.byteOffset, frame.byteLength);
    const total = view.getUint32(0);
    const cmd = view.getUint16(5);
    const payload = frame.slice(SERVER_HEADER, total);
    if (cmd === Cmd.AuthKick) {
      // The server pushes [u16 reason] so the client can name the cause.
      if (this.onKick) this.onKick(new PayloadReader(payload).u16());
      return;
    }
    // Replies use request cmd + 1, so the pending entry is keyed on the reply.
    const entry = this.pending.get(cmd);
    if (entry) {
      this.pending.delete(cmd);
      entry.resolve(payload);
    }
  }

  // An authenticated socket idles out after 60 s on the server, so the client
  // keeps it warm; the reply is also the cheapest revocation check.
  startHeartbeat(intervalMs = 25000) {
    this.stopHeartbeat();
    this.heartbeatTimer = setInterval(() => this.heartbeat(), intervalMs);
  }

  stopHeartbeat() {
    if (this.heartbeatTimer) clearInterval(this.heartbeatTimer);
    this.heartbeatTimer = null;
  }

  async heartbeat() {
    if (this.closed) return;
    let code = 0;
    try {
      const payload = await this.request(Cmd.AuthHeartbeat);
      const reader = new PayloadReader(payload);
      code = reader.u16();
      reader.u8();
    } catch {
      // A silent socket has no server reason; report it as a plain disconnect.
      this.stopHeartbeat();
      if (this.onKick) this.onKick(0);
      return;
    }
    if (code === 0) return;
    this.stopHeartbeat();
    if (this.onKick) this.onKick(0);
  }

  request(cmd, payload = new Uint8Array(0), timeoutMs = 8000) {
    if (!this.ws || this.ws.readyState !== WebSocket.OPEN) {
      return Promise.reject(new Error('连接未就绪'));
    }
    const frame = new Uint8Array(CLIENT_HEADER + payload.length);
    const view = new DataView(frame.buffer);
    view.setUint16(0, frame.length);
    view.setUint8(2, 0);
    view.setUint16(3, cmd);
    frame.set(payload, CLIENT_HEADER);

    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        this.pending.delete(cmd);
        reject(new Error('请求超时'));
      }, timeoutMs);
      this.pending.set(cmd + 1, {
        resolve: (value) => {
          clearTimeout(timer);
          resolve(value);
        },
        reject: (error) => {
          clearTimeout(timer);
          reject(error);
        },
      });
      this.ws.send(frame);
    });
  }

  async login(email, passwd) {
    const payload = await this.request(
      Cmd.AuthLogin,
      concatBytes(encodeStr(email), encodeStr(passwd))
    );
    const reader = new PayloadReader(payload);
    const code = reader.u16();
    const ok = reader.u8();
    if (code !== 0 || ok !== 1) throw new Error(AuthCode[code] || `错误码 ${code}`);
    return { token: reader.str(), expiresAt: reader.u64(), now: reader.u64() };
  }

  async registerRequest(email) {
    const payload = await this.request(Cmd.AuthRegisterRequest, encodeStr(email));
    const reader = new PayloadReader(payload);
    const code = reader.u16();
    reader.u8();
    if (code !== 0) throw new Error(AuthCode[code] || `错误码 ${code}`);
  }

  async logout() {
    const payload = await this.request(Cmd.AuthLogout);
    const reader = new PayloadReader(payload);
    const code = reader.u16();
    reader.u8();
    this.closed = true;
    if (this.ws) this.ws.close();
    if (code !== 0) throw new Error(AuthCode[code] || `错误码 ${code}`);
  }

  async resume(token) {
    const payload = await this.request(Cmd.AuthResume, encodeStr(token));
    const reader = new PayloadReader(payload);
    const code = reader.u16();
    const ok = reader.u8();
    if (code !== 0 || ok !== 1) throw new Error(AuthCode[code] || `错误码 ${code}`);
    return { token: reader.str(), expiresAt: reader.u64() };
  }

  async passwdChange(current, next) {
    const payload = await this.request(
      Cmd.AuthPasswdChange,
      concatBytes(encodeStr(current), encodeStr(next))
    );
    const reader = new PayloadReader(payload);
    const code = reader.u16();
    reader.u8();
    if (code !== 0) throw new Error(AuthCode[code] || `错误码 ${code}`);
  }

  async passwdResetRequest(email) {
    const payload = await this.request(Cmd.AuthPasswdResetRequest, encodeStr(email));
    const reader = new PayloadReader(payload);
    const code = reader.u16();
    reader.u8();
    if (code !== 0) throw new Error(AuthCode[code] || `错误码 ${code}`);
  }

  async passwdResetVerify(email, code, passwd) {
    const payload = await this.request(
      Cmd.AuthPasswdResetVerify,
      concatBytes(encodeStr(email), encodeStr(code), encodeStr(passwd))
    );
    const reader = new PayloadReader(payload);
    const result = reader.u16();
    reader.u8();
    if (result !== 0) throw new Error(AuthCode[result] || `错误码 ${result}`);
  }

  async zoneList() {
    const payload = await this.request(Cmd.ZoneList);
    const reader = new PayloadReader(payload);
    const code = reader.u16();
    reader.u8();
    if (code !== 0) throw new Error(ZoneCode[code] || `错误码 ${code}`);
    const count = reader.u16();
    const zones = [];
    for (let i = 0; i < count; i += 1) {
      const zone = {
        id: reader.u32(),
        name: reader.str(),
        active: reader.u8() === 1,
        hasRole: reader.u8() === 1,
      };
      if (zone.hasRole) zone.role = readRole(reader, false);
      zones.push(zone);
    }
    return zones;
  }

  async zoneSelect(zoneId) {
    const payload = await this.request(Cmd.ZoneSelect, encodeU32(zoneId));
    const reader = new PayloadReader(payload);
    const code = reader.u16();
    reader.u8();
    if (code !== 0) throw new Error(ZoneCode[code] || `错误码 ${code}`);
    if (reader.u8() !== 1) return { hasRole: false };
    return { hasRole: true, role: readRole(reader, false) };
  }

  // sc_home_info is the shipped layout and carries no result code:
  // [u8 stage][u16 n]{[u32 kind][u32 level][u32 max]}[u32 win_rate].
  // A request outside the game gets the usual [u16 code][u8 ok] instead, which
  // is the only 3 byte reply this command can produce.
  async homeInfo() {
    const payload = await this.request(Cmd.HomeInfo);
    if (payload.length === 3) {
      const code = payload.readUInt16BE(0);
      throw new Error(RoleCode[code] || `错误码 ${code}`);
    }
    const reader = new PayloadReader(payload);
    const stage = reader.u8();
    const count = reader.u16();
    const buildings = [];
    for (let i = 0; i < count; i += 1) {
      buildings.push({ kind: reader.u32(), level: reader.u32(), max: reader.u32() });
    }
    return { stage, buildings, winRate: reader.u32() };
  }

  async roleInfo() {
    const payload = await this.request(Cmd.RoleInfo);
    const reader = new PayloadReader(payload);
    const code = reader.u16();
    reader.u8();
    if (code !== 0) throw new Error(RoleCode[code] || `错误码 ${code}`);
    return readRole(reader, true);
  }

  async roleCreate(name) {
    const payload = await this.request(Cmd.RoleCreate, encodeStr(name));
    const reader = new PayloadReader(payload);
    const code = reader.u16();
    reader.u8();
    if (code !== 0) throw new Error(RoleCode[code] || `错误码 ${code}`);
    return readRole(reader, true);
  }

  async registerVerify(email, code, passwd) {
    const payload = await this.request(
      Cmd.AuthRegisterVerify,
      concatBytes(encodeStr(email), encodeStr(code), encodeStr(passwd))
    );
    const reader = new PayloadReader(payload);
    const result = reader.u16();
    const ok = reader.u8();
    if (result !== 0 || ok !== 1) throw new Error(AuthCode[result] || `错误码 ${result}`);
    // Verification both creates the account and opens a session, so it hands
    // back a token exactly like login does.
    return { token: reader.str(), expiresAt: reader.u64(), now: reader.u64() };
  }

  close() {
    this.closed = true;
    this.stopHeartbeat();
    if (this.ws) this.ws.close();
  }
}
