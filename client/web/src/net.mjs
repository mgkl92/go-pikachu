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

  get remaining() {
    return this.bytes.length - this.offset;
  }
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
      if (this.onKick) this.onKick(payload);
      return;
    }
    // Replies use request cmd + 1, so the pending entry is keyed on the reply.
    const entry = this.pending.get(cmd);
    if (entry) {
      this.pending.delete(cmd);
      entry.resolve(payload);
    }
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
    if (this.ws) this.ws.close();
  }
}
