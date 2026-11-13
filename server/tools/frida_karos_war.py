"""Re-open the 飞机 battlefield (PM_LayerKarosMain) on a client that already saw it.

The honest entry is `sc_carlos_war_base_info` 0x39e0 status 1: it sets
PM_KarosManager::isInWar(+0x20a) and, when the once-per-run flag at +0x13c is
clear, schedules `toShowTip` half a second later. toShowTip creates
PM_LayerKarosOpen and adds it as tag/z 7 of the 时空要塞 container the client
finds by tag 0x65 on the running scene; that layer renders the 「进入战场」 button and
its over-handler sends cs_carlos_self 0x39e4, whose reply 0x39e5 is what calls
PM_LayerKarosMain::create() plus the add. So the whole chain is client state:

  * +0x13c is "the tip has been shown", set even when the container was not open
    (findChildByTag returned null), which is exactly the dead end on a second probe;
  * the container must be open, which is what `frida_goto_plane.py` (goFunction
    0x2c4) puts on screen.

This probe clears +0x13c and calls toShowTip() itself, on the cocos thread, and then
the ordinary server frames take over. Drive the battlefield afterwards with
frida_karos_send.py.

  ~/pkq-venv/bin/python -u tools/frida_karos_war.py
  ~/pkq-venv/bin/python -u tools/frida_karos_send.py --cmd 0x39e6 --body 03
"""
import subprocess
import sys
import time

import frida

PACKAGE = "net.crimoon.pm.quickgame"

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
// file vaddr = Ghidra vaddr - 0x100000 (CODE_MAP §3), i.e. the allsyms.txt value
const getInstance = new NativeFunction(base.add(0x1312234), 'pointer', []);
const toShowTip = new NativeFunction(base.add(0x1308718), 'void', ['pointer']);
const kTipShown = 0x13c;  // PM_KarosManager::sc_carlos_war_base_info's once-a-run flag

let fired = false;
Interceptor.attach(base.add(0x1f36748), {   // cocos2d::CCDirector::drawScene()
  onEnter: function () {
    if (fired) return;
    fired = true;
    try {
      const mgr = getInstance();
      const was = mgr.add(kTipShown).readU8();
      mgr.add(kTipShown).writeU8(0);
      toShowTip(mgr);
      send({e: 'toShowTip(manager=' + mgr + ') tipShown ' + was + ' -> 0'});
    } catch (err) {
      send({e: 'error: ' + err});
    }
  },
  onLeave: function () {}
});

setTimeout(function () {
  send({e: fired ? 'done' : 'drawScene was never hit'});
}, 1500);
"""


def app_pid(device: "frida.core.Device") -> int:
    """The package lookup is flaky on this emulator, so fall back to adb."""
    try:
        return device.get_process(PACKAGE).pid
    except frida.ProcessNotFoundError:
        out = subprocess.run(["adb", "shell", "pidof", PACKAGE],
                             capture_output=True, text=True, check=True)
        return int(out.stdout.split()[0])


def main() -> int:
    device = frida.get_usb_device(timeout=20)
    session = device.attach(app_pid(device))
    script = session.create_script(SCRIPT)

    seen = []
    script.on("message", lambda message, data: seen.append(message))
    script.load()
    time.sleep(3.0)
    for message in seen:
        if message.get("type") == "send":
            print(message["payload"])
        elif message.get("type") == "error":
            print("frida error:", message.get("description"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
