"""Remove the dimming overlay that swallows every touch.

QuickSDK puts up a full-screen window with FLAG_DIM_BEHIND | FLAG_NOT_FOCUSABLE
and dismisses it from its own init/login callbacks. Because frida_forge_sdk.py
short-circuits those callbacks, the window is never taken down: key events still
reach the game (the overlay is not focusable) while every touch lands on the
overlay, so the client looks frozen.

WindowManagerGlobal keeps every attached root view together with its
LayoutParams, so the overlay can be identified by its flags and removed here.
"""

import subprocess
import sys
import time

import frida

PACKAGE = "net.crimoon.pm.quickgame"
FLAG_DIM_BEHIND = 0x00000002
FLAG_NOT_TOUCHABLE = 0x00000010

SCRIPT = r"""
Java.perform(function () {
  const WMG = Java.use('android.view.WindowManagerGlobal');
  const inst = WMG.getInstance();
  const views = inst.mViews.value;
  const params = inst.mParams.value;
  const n = views.size();
  send({ e: 'root views: ' + n });
  for (let i = n - 1; i >= 0; i--) {
    let cls = '?', flags = 0, w = 0, h = 0;
    try { cls = views.get(i).getClass().getName(); } catch (e) {}
    try { flags = params.get(i).flags.value; } catch (e) {}
    try { w = params.get(i).width.value; h = params.get(i).height.value; } catch (e) {}
    send({ e: '[' + i + '] ' + cls + ' flags=0x' + flags.toString(16) + ' ' + w + 'x' + h });
  }
  let removed = 0;
  for (let i = n - 1; i >= 0; i--) {
    let flags = 0;
    try { flags = params.get(i).flags.value; } catch (e) { continue; }
    const dims = (flags & 0x2) !== 0;          // FLAG_DIM_BEHIND
    if (!dims) continue;
    try {
      const v = views.get(i);
      inst.removeViewImmediate(v);
      send({ e: 'removed dim view: ' + v.getClass().getName() });
      removed++;
    } catch (e) {
      try {
        views.get(i).setVisibility(8);         // View.GONE
        send({ e: 'hid dim view: ' + e.message });
        removed++;
      } catch (e2) { send({ e: 'could not remove: ' + e2.message }); }
    }
  }
  send({ e: 'removed ' + removed });
});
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
    time.sleep(2)
    return 0


if __name__ == "__main__":
    sys.exit(main())
