"""Capture a real-client session byte for byte.

Hooks libc send/recv in the game process and writes every plausible protocol
frame to a file, so a session against the real server can be diffed against
what our own server replies. HTTP traffic is filtered out by shape:

  client -> server : [u16 len][u8 flag(0)][u16 cmd]      len == total
  server -> client : [u32 len][u8 kind(0|1)][u16 cmd]    len == total
"""

import json
import subprocess
import sys
import time

import frida

PACKAGE = "net.crimoon.pm.quickgame"

SCRIPT = r"""
const sendPtr = Module.getExportByName(null, 'send');
const recvPtr = Module.getExportByName(null, 'recv');
const MAX = 4096;

function hex(buf, n) {
  const b = new Uint8Array(buf, 0, n);
  let s = '';
  for (let i = 0; i < n; i++) s += b[i].toString(16).padStart(2, '0');
  return s;
}

function looksLikeFrame(b) {
  // client -> server
  if (b.length >= 5) {
    const total = (b[0] << 8) | b[1];
    if (b[2] === 0 && total === b.length) return 'c2s';
  }
  // server -> client
  if (b.length >= 7) {
    const total = ((b[0] << 24) | (b[1] << 16) | (b[2] << 8) | b[3]) >>> 0;
    if ((b[4] === 0 || b[4] === 1) && total === b.length) return 's2c';
  }
  return null;
}

Interceptor.attach(sendPtr, {
  onEnter(args) {
    const len = args[2].toInt32();
    if (len < 5 || len > MAX) return;
    const raw = args[1].readByteArray(len);
    if (raw === null) return;
    const bytes = Array.from(new Uint8Array(raw));
    const kind = looksLikeFrame(bytes);
    if (kind === null) return;
    send({ dir: kind, len: len, hex: bytes.map(function (x) { return ('0' + x.toString(16)).slice(-2); }).join('') });
  }
});

let pending = null;
Interceptor.attach(recvPtr, {
  onEnter(args) { pending = { fd: args[0], buf: args[1], len: args[2].toInt32() }; },
  onLeave(ret) {
    if (pending === null) return;
    const got = ret.toInt32();
    if (got < 5 || got > MAX) { pending = null; return; }
    try {
      const raw = pending.buf.readByteArray(got);
      if (raw === null) { pending = null; return; }
      const bytes = Array.from(new Uint8Array(raw));
      const kind = looksLikeFrame(bytes);
      if (kind !== null) {
        send({ dir: kind, len: got, hex: bytes.map(function (x) { return ('0' + x.toString(16)).slice(-2); }).join('') });
      }
    } catch (e) {}
    pending = null;
  }
});
send({ e: 'capture ready' });
"""


def main() -> int:
    out_path = sys.argv[1] if len(sys.argv) > 1 else "/tmp/pkq_real_session.txt"
    seconds = int(sys.argv[2]) if len(sys.argv) > 2 else 300
    pid = subprocess.run(["adb", "shell", "pidof", PACKAGE],
                         capture_output=True, text=True).stdout.split()
    if not pid:
        print("client not running; start it first")
        return 1
    frames = []
    session = frida.get_device("emulator-5554", timeout=10).attach(int(pid[0]))
    script = session.create_script(SCRIPT)

    def on_message(message, data):
        payload = message.get("payload") or {}
        if "e" in payload:
            print("  ", payload["e"])
            return
        if "dir" in payload:
            frames.append(payload)

    script.on("message", on_message)
    script.load()
    print(f"[capture] attached to {pid[0]}, writing to {out_path} ({seconds}s)")
    try:
        time.sleep(seconds)
    finally:
        with open(out_path, "w") as handle:
            for frame in frames:
                handle.write(f"{frame['dir']} {frame['len']} {frame['hex']}\n")
        print(f"[capture] {len(frames)} frames -> {out_path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
