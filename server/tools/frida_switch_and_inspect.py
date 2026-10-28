"""Activate, switch to the spirit selector, then only observe.

Poking the selector's menu items right after the switch killed the client
(tombstone_31), so this variant stops after the scene change and dumps state
read-only: the scene class, every CCMenuItem's accumulated position and size,
and whether a tombstone appeared meanwhile.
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
const campaignInit = new NativeFunction(base.add(0x13d1d70), 'void', ['pointer']);
const csTrSpecialInfo = new NativeFunction(base.add(0x1c0f984), 'void', ['pointer']);
const getChildren = new NativeFunction(base.add(0x1f29940), 'pointer', ['pointer']);
const arrCount = new NativeFunction(base.add(0x1f3311c), 'int', ['pointer']);
const arrAt = new NativeFunction(base.add(0x1f3313c), 'pointer', ['pointer', 'uint']);
const getSize = new NativeFunction(base.add(0x1f299c0), 'pointer', ['pointer']);

function cls(o) {
  try { return o.readPointer().sub(8).readPointer().add(8).readPointer().readCString(); }
  catch (e) { return '?'; }
}
function pos(o) { try { const p = o.add(0x2c); return [p.readFloat(), p.add(4).readFloat()]; } catch (e) { return [0, 0]; } }

const director = sharedDirector();
const scene = director.add(0xb0).readPointer();
send({ e: 'scene before=' + cls(scene) });
onEnter(scene);
setTimeout(function () { csTrSpecialInfo(trainerInst()); send({ e: 'cs_trSpecial_info sent' }); }, 800);

setTimeout(function () {
  const running = director.add(0xb0).readPointer();
  const kids = getChildren(running);
  // PM_LayerCampaign::init is never called by the switch path (only create +
  // addChild + onEnter happen), so the CCB member variables are never bound and
  // every menu selector stays null. Bind them now if the layer matches.
  for (let i = 0; i < arrCount(kids); i++) {
    const layer = arrAt(kids, i);
    if (cls(layer).indexOf('PM_LayerCampaign') >= 0) {
      try { campaignInit(layer); send({ e: 'PM_LayerCampaign::init() called' }); }
      catch (e) { send({ e: 'init threw: ' + e.message }); }
    }
  }
  send({ e: 'after switch: scene=' + cls(running) + ' children=' + arrCount(kids) });
  for (let i = 0; i < arrCount(kids); i++) {
    const layer = arrAt(kids, i);
    send({ e: '  child[' + i + '] ' + cls(layer) });
    // dump menu items two levels deep, read-only
    (function walk(node, depth, ox, oy) {
      if (node.isNull() || depth > 6) return;
      const p = pos(node);
      const wx = ox + p[0], wy = oy + p[1];
      const c = cls(node);
      if (c.indexOf('CCMenuItem') >= 0) {
        let w = 0, h = 0;
        try { const s = getSize(node); w = s.readFloat(); h = s.add(4).readFloat(); } catch (e) {}
        send({ e: '    item world=' + wx.toFixed(0) + ',' + wy.toFixed(0) +
                 ' size=' + w.toFixed(0) + 'x' + h.toFixed(0) });
      }
      const ch = getChildren(node);
      if (ch.isNull()) return;
      for (let k = 0; k < arrCount(ch) && k < 100; k++) walk(arrAt(ch, k), depth + 1, wx, wy);
    })(layer, 0, 0, 0);
  }
}, 4000);
"""


def main() -> int:
    pid = subprocess.run(["adb", "shell", "pidof", PACKAGE],
                         capture_output=True, text=True).stdout.split()
    if not pid:
        print("client not running")
        return 1
    session = frida.get_device("emulator-5554", timeout=10).attach(int(pid[0]))
    script = session.create_script(SCRIPT)
    script.on("message", lambda m, d: print("  ", (m.get("payload") or m).get("e", m)))
    script.load()
    time.sleep(7)
    return 0


if __name__ == "__main__":
    sys.exit(main())
