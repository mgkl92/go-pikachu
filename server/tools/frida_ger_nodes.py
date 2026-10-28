"""Grab the m_pNodeGer container and report its spirits' screen positions.

onAssignCCBMemberVariable(target, name, node) delivers the *node* as its third
argument, so when name == "m_pNodeGer" that node IS the spirit container -- no
need to search the tree for it. Must run in spawn mode: the binding happens while
the CCB graph is loaded, long before any attach-time probe could see it.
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
const getTag = new NativeFunction(base.add(0x1f29a0c), 'int', ['pointer']);

function cls(o) {
  try { return o.readPointer().sub(8).readPointer().add(8).readPointer().readCString(); }
  catch (e) { return '?'; }
}
const zero = Memory.alloc(8); zero.writeFloat(0); zero.add(4).writeFloat(0);
const SCALE = 1080 / 640;
function screenPos(node) {
  const w = toWorldAR(node, zero);
  const t = Memory.alloc(8);
  t.writeFloat(w.readFloat()); t.add(4).writeFloat(w.add(4).readFloat());
  const ui = toUI(sharedDirector(), t);
  return [ui.readFloat() * SCALE, ui.add(4).readFloat() * SCALE];
}

let gerBox = null;
let scheduled = false;
Interceptor.attach(base.add(0x13d2178), {
  onEnter(args) {
    let name = '';
    try { name = args[2].readUtf8String(); } catch (e) { return; }
    if (name === 'm_pNodeGer' && gerBox === null) {
      gerBox = args[3];
      send({ e: 'm_pNodeGer = ' + gerBox });
    }
    if (scheduled || gerBox === null) return;
    scheduled = true;
    setTimeout(function () {
      try { campaignInit(args[0]); } catch (e) {}
      setTimeout(function () {
        const kids = getChildren(gerBox);
        const n = kids.isNull() ? 0 : arrCount(kids);
        send({ e: 'm_pNodeGer children = ' + n });
        for (let i = 0; i < n && i < 20; i++) {
          const node = arrAt(kids, i);
          let w = 0, h = 0, tag = -1;
          try { const s = getSize(node); w = s.readFloat(); h = s.add(4).readFloat(); } catch (e) {}
          try { tag = getTag(node); } catch (e) {}
          const p = screenPos(node);
          send({ e: 'ger[' + i + '] ' + cls(node).split('2d').pop() + ' tag=' + tag +
                   ' size=' + w.toFixed(0) + 'x' + h.toFixed(0) +
                   ' screen=' + p[0].toFixed(0) + ',' + p[1].toFixed(0) });
        }
      }, 1200);
    }, 900);
  }
});

const scene = sharedDirector().add(0xb0).readPointer();
try { onEnter(scene); } catch (e) {}
setTimeout(function () { try { csTrSpecialInfo(trainerInst()); } catch (e) {} }, 900);
"""


def main() -> int:
    seconds = int(sys.argv[1]) if len(sys.argv) > 1 else 25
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
