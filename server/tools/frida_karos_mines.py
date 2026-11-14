"""Read the war map's mine rows out of the live PM_KarosManager.

The 资源 bar at the top of PM_LayerKarosMain is summed client-side from
`PM_Carlos_Mine::getAGas()` over the mines the manager holds, so this probe reads
the manager's own objects instead of the pixels: targID/owner/aGas/ownSec for the
five templates (xml/item/megamine.xml, targID 1..5).

  ~/pkq-venv/bin/python -u tools/frida_karos_mines.py
"""
import subprocess
import sys
import time

import frida

PACKAGE = "net.crimoon.pm.quickgame"

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
// File offsets = allsyms vaddrs (see HANDOFF_NEXT §3 / CODE_MAP §3).
const getInstance = new NativeFunction(base.add(0x1312234), 'pointer', []);
const getMineBy = new NativeFunction(base.add(0x13094c8), 'pointer', ['pointer', 'char']);

setTimeout(function () {
  const mgr = getInstance();
  const rows = [];
  for (let id = 1; id <= 5; id++) {
    const mine = getMineBy(mgr, id);
    if (mine.isNull()) { rows.push({ targID: id, missing: true }); continue; }
    rows.push({
      targID: mine.add(0x18).readU8(),
      owner: mine.add(0x19).readU8(),
      attackerNum: mine.add(0x1a).readU8(),
      aGas: mine.add(0x24).readS32(),
      ownSec: mine.add(0x2c).readS32()
    });
  }
  send({ mines: rows });
}, 300);
"""


def main() -> int:
    pid = subprocess.run(["adb", "shell", "pidof", PACKAGE],
                         capture_output=True, text=True, timeout=30).stdout.strip()
    if not pid:
        print("client is not running")
        return 1
    device = frida.get_usb_device(timeout=10)
    session = device.attach(int(pid.split()[0]))
    script = session.create_script(SCRIPT)
    seen = []
    script.on("message", lambda message, data: seen.append(message))
    script.load()
    time.sleep(2.0)
    for message in seen:
        if message.get("type") == "send":
            payload = message["payload"]
            if "mines" in payload:
                for row in payload["mines"]:
                    print("  ", row)
            else:
                print("  ", payload)
        else:
            print("frida error:", message.get("description"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
