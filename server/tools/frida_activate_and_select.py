"""Activate the running scene, then ask for trSpecial_info so 0x3b62 arrives.

The RoleCreate tree renders but never ran onEnter, because m_pNextScene (+0xb8) is
null and setNextScene is what normally triggers it. Without activation the scene
has no socket callbacks, so the 0x3b62 reply that is supposed to build the spirit
selector and replaceScene never reaches onServerMsgRecv. This activates the tree
first, then re-asks for trSpecial_info so that reply arrives at a live scene.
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
function cls(o) {
  try { return o.readPointer().sub(8).readPointer().add(8).readPointer().readCString(); }
  catch (e) { return '?'; }
}
const director = sharedDirector();
const scene = director.add(0xb0).readPointer();
send({ e: 'before: running <' + cls(scene) + '>, next=' + director.add(0xb8).readPointer() });

// 1) activate the tree (this is what setNextScene would have done)
try { onEnter(scene); send({ e: 'onEnter(scene) done' }); }
catch (e) { send({ e: 'onEnter threw: ' + e.message }); }

// 2) ask for trSpecial_info, whose reply 0x3b62 builds the selector + replaceScene
setTimeout(function () {
  try {
    const t = trainerInst();
    send({ e: 'PM_TrainerData = ' + t });
    csTrSpecialInfo(t);
    send({ e: 'cs_trSpecial_info() sent' });
  } catch (e) { send({ e: 'cs_trSpecial_info threw: ' + e.message }); }
}, 800);

setTimeout(function () {
  const sc = director.add(0xb0).readPointer();
  send({ e: 'after: running <' + cls(sc) + '>' });
}, 3000);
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
    time.sleep(4)
    return 0


if __name__ == "__main__":
    sys.exit(main())
