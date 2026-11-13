"""Open the 飞机 page (PM_LayerUnionPlaneSign) without hunting for a main-city button.

The plane module registers itself as 功能 type 0x2c4 (PM_FlyInterface::getFunctionType
@0x12a1200 returns the immediate 0x2c4) and PM_FunctionManager::goFunction routes a
type to that interface's onEntryClicked, which builds PM_LayerUnionPlaneSign and
replaces the main-scene sub layer. This probe does exactly that call, so the page is
the *client's own* page driven by the client's own code - it is not a hand-built UI.

The call has to happen on the cocos thread, so it is made from an Interceptor.onEnter
of cocos2d::CCDirector::drawScene (the render thread's per-frame entry) instead of from
the frida JS thread.

  ~/pkq-venv/bin/python -u tools/frida_goto_plane.py            # open the page
  ~/pkq-venv/bin/python -u tools/frida_goto_plane.py --type 0x2c4
"""
import argparse
import subprocess
import sys
import time

import frida

PACKAGE = "net.crimoon.pm.quickgame"

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
// file vaddr = Ghidra vaddr - 0x100000 (CODE_MAP §3)
const getInstance = new NativeFunction(base.add(0x12b5370), 'pointer', []);
const goFunction = new NativeFunction(base.add(0x12b6558), 'void',
                                      ['pointer', 'int', 'pointer']);
const TYPE = %(type)d;

let fired = false;
Interceptor.attach(base.add(0x1f36748), {   // cocos2d::CCDirector::drawScene()
  onEnter: function () {
    if (fired) return;
    fired = true;
    try {
      const mgr = getInstance();
      send({e: 'goFunction(type=' + TYPE + ') manager=' + mgr});
      goFunction(mgr, TYPE, ptr(0));
      send({e: 'goFunction returned'});
    } catch (err) {
      send({e: 'goFunction threw: ' + err.message});
    }
  }
});
send({e: 'hook armed on CCDirector::drawScene'});
"""


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--type", default="0x2c4", help="功能 type (default 0x2c4 飞机)")
    parser.add_argument("--wait", type=float, default=6.0, help="seconds to stay attached")
    args = parser.parse_args()

    pid = subprocess.run(["adb", "shell", "pidof", PACKAGE], capture_output=True,
                         text=True, timeout=30).stdout.strip()
    if not pid:
        print("client is not running")
        return 1
    device = frida.get_usb_device(timeout=10)
    session = device.attach(int(pid.split()[0]))
    script = session.create_script(SCRIPT % {"type": int(args.type, 16)})
    script.on("message", lambda message, data: print(message.get("payload", message)))
    script.load()
    time.sleep(args.wait)
    session.detach()
    return 0


if __name__ == "__main__":
    sys.exit(main())
