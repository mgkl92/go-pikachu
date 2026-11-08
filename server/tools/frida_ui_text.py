"""Print the label text of every visible node under the running scene.

Usage: whatever screen is up, then
  ~/pkq-venv/bin/python -u tools/frida_ui_text.py [--depth 12]

This exists because the harness has no eyes: instead of a screenshot, read the
text the client is actually rendering plus the screen-space position of each
label, and turn it into a device tap coordinate.  The walk covers only nodes
reachable from CCDirector::getRunningScene(), so a layer that was pushed onto a
different parent (some CCB panels) will not show up here -- TK_NodeNanMan is one
of those, see tools/frida_nanm_state.py.

  device_x = ui_x * 1.6875        (640 logical -> 1080 px)
  device_y = (1223 - ui_y) * 1.9131
"""
import argparse
import subprocess
import sys
import time

import frida

PACKAGE = 'net.crimoon.pm.quickgame'

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
const sd = new NativeFunction(base.add(0x1f35100), 'pointer', []);
const kids = new NativeFunction(base.add(0x1f29940), 'pointer', ['pointer']);
const cnt = new NativeFunction(base.add(0x1f3311c), 'int', ['pointer']);
const at = new NativeFunction(base.add(0x1f3313c), 'pointer', ['pointer', 'uint']);
const vis = new NativeFunction(base.add(0x1f299a0), 'bool', ['pointer']);
const ttfString = new NativeFunction(base.add(0x1f48c34), 'pointer', ['pointer']);
const bmString = new NativeFunction(base.add(0x1f43aa4), 'pointer', ['pointer']);
// cocos2d::CCNode::getPositionX/getPositionY both return a float in s0.
const posX = new NativeFunction(base.add(0x1f2b46c), 'float', ['pointer']);
const posY = new NativeFunction(base.add(0x1f2b474), 'float', ['pointer']);
const parentOf = new NativeFunction(base.add(0x1f299d0), 'pointer', ['pointer']);
const pt = Memory.alloc(8);
pt.writeFloat(0);
pt.add(4).writeFloat(0);
const view = new DataView(new ArrayBuffer(8));

function cls(o) {
  try {
    const v = o.readPointer();
    const t = v.sub(8).readPointer();
    return t.add(8).readPointer().readCString();
  } catch (e) { return '?'; }
}

// convertToWorldSpaceAR returns its CCPoint as a homogeneous float aggregate
// (s0/s1), which Frida cannot read back, so the world position is rebuilt the
// slow way: sum every ancestor's position/scale. Panels here are scale 1, and
// for a menu item the position is the anchor point (centre), which is also what
// a tap should hit.
// CCLabelTTF::getString @0x1f48c34 returns the CCString at +0x320 and
// CCLabelBMFont::getString @0x1f43aa4 the one at +0x208.  Both hold a libc++
// std::string whose data starts at +0 in this build, so byte-wise reads of the
// CCString give the rendered text.
function textOf(node, c) {
  let p = null;
  try {
    p = c.indexOf('LabelTTF') >= 0 ? ttfString(node) : bmString(node);
  } catch (e) { return ''; }
  if (!p || p.isNull()) return '';
  const bytes = [];
  for (let i = 0; i < 48; i++) {
    let b = 0;
    try { b = p.add(i).readU8(); } catch (e) { break; }
    if (b === 0) break;
    bytes.push(b);
  }
  if (bytes.length === 0) return '';
  try {
    return decodeURIComponent(bytes.map(function (b) {
      return '%' + ('0' + b.toString(16)).slice(-2); }).join(''));
  } catch (e) {}
  return '';
}

function world(node) {
  let x = 0, y = 0, n = node, guard = 0;
  try {
    while (n && !n.isNull() && guard++ < 24) {
      x += posX(n);
      y += posY(n);
      n = parentOf(n);
    }
  } catch (e) { return null; }
  return [x, y];
}

const depth = __DEPTH__;
const found = [];
(function walk(n, d) {
  if (d > depth || n.isNull()) return;
  let c = '?';
  try { c = cls(n); } catch (e) {}
  let v = true;
  try { v = vis(n); } catch (e) {}
  if (c.indexOf('Label') >= 0 || c.indexOf('Layer') >= 0 ||
      c.indexOf('Scene') >= 0) {
    const t = c.indexOf('Label') >= 0 ? textOf(n, c) : '';
    if (c.indexOf('Label') < 0 || t) {
      const w = world(n);
      found.push({d: d, c: c, t: t, w: w, v: v});
    }
  }
  let k = null;
  try { k = kids(n); } catch (e) {}
  if (!k || k.isNull()) return;
  const total = cnt(k);
  for (let i = 0; i < total; i++) {
    try { walk(at(k, i), d + 1); } catch (e) {}
  }
})(sd().add(0xb0).readPointer(), 0);

for (const f of found) {
  let pos = '';
  if (f.w) {
    pos = ' tap=(' + Math.round(f.w[0] * 1.6875) + ',' +
          Math.round((1223 - f.w[1]) * 1.9131) + ')';
  }
  send('  '.repeat(f.d) + f.c + (f.v ? '' : ' [hidden]') +
       (f.t ? ' "' + f.t + '"' : '') + pos);
}
send('nodes=' + found.length);
"""


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument('--depth', type=int, default=12)
    args = parser.parse_args()
    dev = frida.get_usb_device(timeout=15)
    pid = subprocess.run(['adb', 'shell', 'pidof', PACKAGE], capture_output=True,
                         text=True, timeout=30).stdout.strip()
    if not pid:
        print('no pid')
        return 1
    session = dev.attach(int(pid.split()[0]))
    script = session.create_script(
        SCRIPT.replace('__DEPTH__', str(args.depth)))
    script.on('message', lambda m, _d: print(m.get('payload', m), flush=True))
    script.load()
    time.sleep(5)
    return 0


if __name__ == '__main__':
    sys.exit(main())
