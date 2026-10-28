"""Walk the spirit-picker's menu items and report what each one triggers.

Requires the full preparation chain first (activate the tree, let the CCB graph
load, then init), otherwise every activate hits a null selector. Items are
activated one at a time with a gap so the resulting server commands can be
matched to them in order. The four 4x4 placeholders are skipped: they used to
abort the process.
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
const activate = new NativeFunction(base.add(0x1f560cc), 'void', ['pointer']);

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

let scheduled = false;
function startWalking() {
  const layer = campaignLayer();
  if (layer === null) { send({ e: 'campaignLayer() returned null' }); return; }
  const items = [];
  (function walk(node, depth) {
    if (node.isNull() || depth > 8) return;
    if (cls(node).indexOf('CCMenuItem') >= 0) {
      let w = 0, h = 0;
      try { const s = getSize(node); w = s.readFloat(); h = s.add(4).readFloat(); } catch (e) {}
      if (w > 100 && h > 30) items.push({ node: node, w: w, h: h });
    }
    const kids = getChildren(node);
    if (kids.isNull()) return;
    for (let i = 0; i < arrCount(kids) && i < 120; i++) walk(arrAt(kids, i), depth + 1);
  })(layer, 0);
  send({ e: 'walking ' + items.length + ' sized items on ' + cls(layer) });
  items.forEach(function (it, i) {
    setTimeout(function () {
      send({ e: 'ACT ' + i + ' (' + it.w.toFixed(0) + 'x' + it.h.toFixed(0) + ')' });
      try { activate(it.node); } catch (e) { send({ e: 'ACT ' + i + ' threw: ' + e.message }); }
    }, i * 1600);
  });
}

// m_pNodeGer is the spirit container: binding it means the picker's nodes exist.
// appear/selected graphs are read once per spirit, so they are not a ready signal.
Interceptor.attach(base.add(0x13d2178), {
  onEnter(args) {
    if (scheduled) return;
    let name = '';
    try { name = args[2].readUtf8String(); } catch (e) { return; }
    if (name !== 'm_pNodeGer') return;
    scheduled = true;
    send({ e: 'm_pNodeGer bound -> init + walk in 800ms' });
    setTimeout(function () {
      const layer = campaignLayer();
      if (layer === null) { send({ e: 'no campaign layer at init time' }); return; }
      try { campaignInit(layer); send({ e: 'init OK' }); }
      catch (e) { send({ e: 'init threw: ' + e.message }); return; }
      setTimeout(startWalking, 900);
    }, 800);
  }
});

const scene = sharedDirector().add(0xb0).readPointer();
send({ e: 'scene=' + cls(scene) + ' -> activate + request trSpecial' });
try { onEnter(scene); } catch (e) {}
setTimeout(function () { try { csTrSpecialInfo(trainerInst()); } catch (e) {} }, 800);
"""


def main() -> int:
    seconds = int(sys.argv[1]) if len(sys.argv) > 1 else 40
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
