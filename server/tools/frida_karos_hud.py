"""Fly the plane to a mine and print the war map's 资源 label while it collects.

The HUD number is the only thing the screenshots cannot be trusted for (the red-packet
banner covers it, and `adb exec-out screencap` takes ~40 s on this emulator), so the
label text is read straight out of CCLabelTTF once a second instead of off pixels.

  ~/pkq-venv/bin/python -u tools/frida_karos_hud.py --mine 1 [--seconds 20]

It sends cs_carlos_mov 0x39e6 the same way frida_karos_send.py does, then walks the
running scene for labels whose text contains "/3000" (or 资源) and prints the distinct
values with a timestamp.
"""
import argparse
import subprocess
import sys
import time

import frida

PACKAGE = "net.crimoon.pm.quickgame"

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
const operatorNew   = new NativeFunction(base.add(0x21e6604), 'pointer', ['uint']);
const ccoCtor       = new NativeFunction(base.add(0x1f31c54), 'void', ['pointer']);
const sockInstance  = new NativeFunction(base.add(0x112a268), 'pointer', []);
const sockSend      = new NativeFunction(base.add(0x1129d70), 'void', ['pointer','pointer']);
const writeBegin    = new NativeFunction(base.add(0x11289b0), 'void', ['pointer']);
const writeU8       = new NativeFunction(base.add(0x1128a74), 'void', ['pointer','uint']);
const writeU16      = new NativeFunction(base.add(0x1128b08), 'void', ['pointer','uint']);
const writeEnd      = new NativeFunction(base.add(0x1128a40), 'void', ['pointer']);
const SOCKETREQ_VTABLE = base.add(0x28f78b0);

const sd = new NativeFunction(base.add(0x1f35100), 'pointer', []);
const kids = new NativeFunction(base.add(0x1f29940), 'pointer', ['pointer']);
const cnt = new NativeFunction(base.add(0x1f3311c), 'int', ['pointer']);
const at = new NativeFunction(base.add(0x1f3313c), 'pointer', ['pointer', 'uint']);
const ttfString = new NativeFunction(base.add(0x1f48c34), 'pointer', ['pointer']);
const bmString = new NativeFunction(base.add(0x1f43aa4), 'pointer', ['pointer']);

function cls(o) {
  try {
    const v = o.readPointer();
    const t = v.sub(8).readPointer();
    return t.add(8).readPointer().readCString();
  } catch (e) { return '?'; }
}

function textOf(node, c) {
  let p = null;
  try {
    p = c.indexOf('LabelTTF') >= 0 ? ttfString(node) : bmString(node);
  } catch (e) { return ''; }
  if (!p || p.isNull()) return '';
  const bytes = [];
  for (let i = 0; i < 64; i++) {
    let b = 0;
    try { b = p.add(i).readU8(); } catch (e) { break; }
    if (b === 0) break;
    bytes.push(b);
  }
  if (bytes.length === 0) return '';
  try {
    return decodeURIComponent(bytes.map(function (b) {
      return '%' + ('0' + b.toString(16)).slice(-2); }).join(''));
  } catch (e) { return ''; }
}

const labels = [];
function walk(node, depth) {
  if (!node || node.isNull() || depth > 14) return;
  const c = cls(node);
  if (c && c.indexOf('Label') >= 0) {
    const t = textOf(node, c);
    if (t) labels.push(t);
  }
  const n = cnt(kids(node));
  for (let i = 0; i < n; i++) {
    try { walk(at(kids(node), i), depth + 1); } catch (e) {}
  }
}

function hud() {
  labels.length = 0;
  // Same entry point as frida_ui_text.py: the running scene, not the director.
  try { walk(sd().add(0xb0).readPointer(), 0); } catch (e) {}
  const hits = labels.filter(function (t) {
    return t.indexOf('/3000') >= 0 || t.indexOf('资源') >= 0;
  });
  return hits.join(' | ');
}

function fire(cmd, reply, body) {
  const req = operatorNew(0x40);
  ccoCtor(req);
  req.writePointer(SOCKETREQ_VTABLE);
  const buf = operatorNew(0x28);
  for (let o = 0; o < 0x28; o += 4) buf.add(o).writeU32(0);
  req.add(0x18).writePointer(buf);
  req.add(0x20).writeU16(reply);
  req.add(0x28).writeU64(0);
  req.add(0x30).writeU64(0);
  req.add(0x38).writeU64(0);
  writeBegin(buf);
  writeU8(buf, 0);
  writeU16(buf, cmd);
  for (let i = 0; i < body.length; i++) writeU8(buf, body[i]);
  writeEnd(buf);
  sockSend(sockInstance(), req);
  const release = new NativeFunction(req.readPointer().add(0x18).readPointer(),
                                     'void', ['pointer']);
  release(req);
}

const mine = __MINE__;
let sent = false;
let ticks = 0;
const start = Date.now();
Interceptor.attach(base.add(0x1f36748), {   // CCDirector::drawScene
  onEnter: function () {
    if (!sent) {
      sent = true;
      try {
        fire(0x39e6, 0x39e7, [mine]);
        send({e: 'sent 0x39e6 mine=' + mine});
      } catch (err) { send({e: 'send failed: ' + err.message}); }
    }
    if (++ticks % 5 !== 0) return;   // ~every 5 frames, the layer ticks at 60
    const now = ((Date.now() - start) / 1000).toFixed(1);
    send({e: 't+' + now + 's ' + hud()});
  }
});
send({e: 'armed'});
"""


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--mine", type=int, default=1, help="mine id 1..5")
    parser.add_argument("--seconds", type=float, default=20.0)
    args = parser.parse_args()

    pid = subprocess.run(["adb", "shell", "pidof", PACKAGE],
                         capture_output=True, text=True, timeout=30).stdout.strip()
    if not pid:
        print("client is not running")
        return 1
    session = frida.get_usb_device(timeout=10).attach(int(pid.split()[0]))
    script = session.create_script(SCRIPT.replace("__MINE__", str(args.mine)))
    script.on("message", lambda message, data: print(message.get("payload", message)))
    script.load()
    time.sleep(args.seconds)
    session.detach()
    return 0


if __name__ == "__main__":
    sys.exit(main())
