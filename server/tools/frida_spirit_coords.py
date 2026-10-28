"""Report the on-screen position of every spirit in the picker.

Before the scene was activated, convertToWorldSpaceAR returned identity for these
nodes (their transforms were never updated), so every coordinate came out as 0.
Now that the tree really enters the running state the same calls should be
meaningful; both accessors return a pointer to a temporary CCPoint.
"""

import subprocess
import sys
import time

import frida

PACKAGE = "net.crimoon.pm.quickgame"

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
const sharedDirector = new NativeFunction(base.add(0x1f35100), 'pointer', []);
const onEnter = new NativeFunction(base.add(0x1f2c740), 'void', ['pointer']);
const trainerInst = new NativeFunction(base.add(0x1c0f284), 'pointer', []);
const csTrSpecialInfo = new NativeFunction(base.add(0x1c0f984), 'void', ['pointer']);
const campaignInit = new NativeFunction(base.add(0x13d1d70), 'void', ['pointer']);
const getChildren = new NativeFunction(base.add(0x1f29940), 'pointer', ['pointer']);
const arrCount = new NativeFunction(base.add(0x1f3311c), 'int', ['pointer']);
const arrAt = new NativeFunction(base.add(0x1f3313c), 'pointer', ['pointer', 'uint']);
const getSize = new NativeFunction(base.add(0x1f299c0), 'pointer', ['pointer']);
const toWorldAR = new NativeFunction(base.add(0x1f2ca84), 'pointer', ['pointer', 'pointer']);
const toUI = new NativeFunction(base.add(0x1f35a44), 'pointer', ['pointer', 'pointer']);

function cls(o) {
  try { return o.readPointer().sub(8).readPointer().add(8).readPointer().readCString(); }
  catch (e) { return '?'; }
}
function campaignLayer() {
  try {
    const kids = getChildren(sharedDirector().add(0xb0).readPointer());
    for (let i = 0; i < arrCount(kids); i++) {
      const n = arrAt(kids, i);
      if (cls(n).indexOf('PM_LayerCampaign') >= 0) return n;
    }
  } catch (e) {}
  return null;
}

const zero = Memory.alloc(8); zero.writeFloat(0); zero.add(4).writeFloat(0);
function screenPos(node) {
  const w = toWorldAR(node, zero);
  const t = Memory.alloc(8);
  t.writeFloat(w.readFloat()); t.add(4).writeFloat(w.add(4).readFloat());
  const ui = toUI(sharedDirector(), t);
  const SCALE = 1080 / 640;
  return [ui.readFloat() * SCALE, ui.add(4).readFloat() * SCALE];
}

let scheduled = false;
Interceptor.attach(base.add(0x13d2178), {
  onEnter(args) {
    if (scheduled) return;
    let name = '';
    try { name = args[2].readUtf8String(); } catch (e) { return; }
    if (name !== 'm_pNodeGer') return;
    scheduled = true;
    setTimeout(function () {
      const layer = campaignLayer();
      if (layer === null) { send({ e: 'no layer' }); return; }
      try { campaignInit(layer); } catch (e) {}
      setTimeout(function () {
        const sprites = [];
        (function walk(node, depth) {
          if (node.isNull() || depth > 10) return;
          const c = cls(node);
          if (c.indexOf('CCSprite') >= 0) {
            let w = 0, h = 0;
            try { const s = getSize(node); w = s.readFloat(); h = s.add(4).readFloat(); } catch (e) {}
            if (w > 80 && h > 80) {
              const p = screenPos(node);
              sprites.push('sprite ' + w.toFixed(0) + 'x' + h.toFixed(0) +
                           ' screen=' + p[0].toFixed(0) + ',' + p[1].toFixed(0));
            }
          }
          const kids = getChildren(node);
          if (kids.isNull()) return;
          for (let i = 0; i < arrCount(kids) && i < 120; i++) walk(arrAt(kids, i), depth + 1);
        })(layer, 0);
        send({ e: 'sprites: ' + sprites.length });
        sprites.slice(0, 10).forEach(function (s) { send({ e: '  ' + s }); });
      }, 1000);
    }, 800);
  }
});

const scene = sharedDirector().add(0xb0).readPointer();
try { onEnter(scene); } catch (e) {}
setTimeout(function () { try { csTrSpecialInfo(trainerInst()); } catch (e) {} }, 800);
"""


def main() -> int:
    seconds = int(sys.argv[1]) if len(sys.argv) > 1 else 20
    device = frida.get_device("emulator-5554", timeout=10)
    pid = subprocess.run(["adb", "shell", "pidof", PACKAGE],
                         capture_output=True, text=True).stdout.split()
    if not pid:
        print("client not running")
        return 1
    session = device.attach(int(pid[0]))
    script = session.create_script(SCRIPT)
    script.on("message", lambda m, d: print("  ", (m.get("payload") or m).get("e", m)))
    script.load()
    time.sleep(seconds)
    return 0


if __name__ == "__main__":
    sys.exit(main())
