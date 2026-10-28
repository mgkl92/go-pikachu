"""Call PM_LayerCampaign::init only after its CCB graph has been read.

Manual init right after the scene switch did not make the selectors usable, most
likely because the graph was still being loaded, so init ran while the member
variables were not yet available. This waits for CCBReader to finish reading one
of the spirit-picker graphs and only then calls init, and it also reports the
real member names (the name is the third argument, not the second).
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

let bindCount = 0;
Interceptor.attach(base.add(0x13d2178), {         // onAssignCCBMemberVariable
  onEnter(args) {
    bindCount++;
    let name = '?';
    try { name = args[2].readUtf8String(); } catch (e) {}   // third arg = name
    if (bindCount <= 8) send({ e: 'bind #' + bindCount + ' "' + name + '"' });
  }
});

let didInit = false;
Interceptor.attach(base.add(0x1ebce68), {         // CCBReader::readNodeGraphFromFile
  onEnter(args) { try { this.file = args[1].readUtf8String(); } catch (e) { this.file = ''; } },
  onLeave() {
    if (didInit || !/gerpick/.test(this.file)) return;
    didInit = true;
    send({ e: 'graph loaded: ' + this.file + ' -> calling init in 600ms' });
    setTimeout(function () {
      const layer = campaignLayer();
      if (layer === null) { send({ e: 'campaign layer not found' }); return; }
      try { campaignInit(layer); send({ e: 'init() after graph load OK' }); }
      catch (e) { send({ e: 'init threw: ' + e.message }); }
    }, 600);
  }
});

// drive the switch
setTimeout(function () {
  const scene = sharedDirector().add(0xb0).readPointer();
  send({ e: 'scene=' + cls(scene) + ', activating' });
  try { onEnter(scene); } catch (e) { send({ e: 'onEnter threw: ' + e.message }); }
  setTimeout(function () { csTrSpecialInfo(trainerInst()); send({ e: 'cs_trSpecial_info sent' }); }, 800);
}, 500);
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
