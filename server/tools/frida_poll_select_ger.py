"""Wait for TK_SceneRoleCreate, then invoke its cs_role_select_ger().

The role-creation scene's spirit selector is driven by actions, so its nodes have
no usable static position and no tap can hit them. The scene itself owns the
sender (0x1e56bb0 writes flag 0 and cmd 0x27c6), so we poll the running scene and
call it as soon as the scene appears -- this bypasses the input layer entirely.
"""

import subprocess
import sys
import time

import frida

PACKAGE = "net.crimoon.pm.quickgame"

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
const sharedDirector = new NativeFunction(base.add(0x1f35100), 'pointer', []);
const getChildren = new NativeFunction(base.add(0x1f29940), 'pointer', ['pointer']);
const arrCount = new NativeFunction(base.add(0x1f3311c), 'int', ['pointer']);
const arrAt = new NativeFunction(base.add(0x1f3313c), 'pointer', ['pointer', 'uint']);
const sendSelect = new NativeFunction(base.add(0x1e56bb0), 'void', ['pointer']);

// cs_role_select_ger() starts with TK_Message::showMessage(msg, 5.0) before it
// builds the frame, and that toast path needs UI singletons we never built by
// jumping into the scene. Replace both showMessage overloads with no-ops so the
// send itself can run.
[0x1d92ec8, 0x1d930b4].forEach(function (addr) {
  try {
    Interceptor.replace(base.add(addr), new NativeCallback(function () {}, 'void', []));
    send({ e: 'disabled showMessage @0x' + addr.toString(16) });
  } catch (e) { send({ e: 'replace failed 0x' + addr.toString(16) + ': ' + e.message }); }
});

function cls(o) {
  try { return o.readPointer().sub(8).readPointer().add(8).readPointer().readCString(); }
  catch (e) { return '?'; }
}

let fired = false;
let ticks = 0;
const timer = setInterval(function () {
  ticks++;
  if (fired) return;
  try {
    const scene = sharedDirector().add(0xb0).readPointer();
    if (scene.isNull()) return;
    const kids = getChildren(scene);
    if (kids.isNull()) return;
    const n = arrCount(kids);
    for (let i = 0; i < n; i++) {
      const node = arrAt(kids, i);
      if (cls(node).indexOf('TK_SceneRoleCreate') >= 0) {
        fired = true;
        clearInterval(timer);
        // The scene may still be inside its constructor when the class name is
        // already visible, so give it a moment before touching its methods.
        send({ e: 'found TK_SceneRoleCreate at ' + node + ', waiting 2s' });
        setTimeout(function () {
          send({ e: 'calling cs_role_select_ger()' });
          try { sendSelect(node); send({ e: 'cs_role_select_ger() returned' }); }
          catch (e) { send({ e: 'call threw: ' + e.message }); }
        }, 2000);
        return;
      }
    }
  } catch (e) {}
  if (ticks % 40 === 0) {
    let name = '?';
    try { name = cls(arrAt(getChildren(sharedDirector().add(0xb0).readPointer()), 0)); } catch (e) {}
    send({ e: 'waiting… scene=' + name });
  }
}, 250);
send({ e: 'polling for TK_SceneRoleCreate' });
"""


def main() -> int:
    seconds = int(sys.argv[1]) if len(sys.argv) > 1 else 90
    pid = subprocess.run(["adb", "shell", "pidof", PACKAGE],
                         capture_output=True, text=True).stdout.split()
    if not pid:
        print("client not running")
        return 1
    session = frida.get_device("emulator-5554", timeout=10).attach(int(pid[0]))
    script = session.create_script(SCRIPT)
    script.on("message", lambda m, d: print("  ", (m.get("payload") or m).get("e", m)))
    script.load()
    time.sleep(seconds)
    return 0


if __name__ == "__main__":
    sys.exit(main())
