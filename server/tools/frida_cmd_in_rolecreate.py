"""Show which command ids actually reach TK_SceneRoleCreate::onServerMsgRecv.

That handler reads a u16 command from the response buffer before dispatching
(0x2721 / 0x2714 / 0x3b62 / 0x3b64). If 0x3b62 never shows up here, the reply is
being consumed or dropped upstream; if it shows up and the scene still does not
switch, the handler's own field checks reject our payload.
"""

import subprocess
import sys
import time

import frida

PACKAGE = "net.crimoon.pm.quickgame"

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
let depth = 0;
const seen = {};

Interceptor.attach(base.add(0x1e56940), {          // TK_SceneRoleCreate::onServerMsgRecv
  onEnter() { depth++; },
  onLeave() { depth = Math.max(0, depth - 1); }
});

Interceptor.attach(base.add(0x1128d84), {          // SerBuffer::ReadUINT16
  onEnter(args) {
    this.armed = depth > 0;
    if (this.armed) this.out = args[1];
  },
  onLeave(ret) {
    if (!this.armed) return;
    try {
      const cmd = this.out.readU16();
      const key = '0x' + cmd.toString(16);
      if (!seen[key]) { seen[key] = 0; send({ e: 'RoleCreate saw cmd ' + key }); }
      seen[key]++;
    } catch (e) {}
  }
});
send({ e: 'watching RoleCreate::onServerMsgRecv' });
"""


def main() -> int:
    seconds = int(sys.argv[1]) if len(sys.argv) > 1 else 120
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
