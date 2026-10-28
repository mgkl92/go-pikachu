"""Dump the Java view tree of the foreground activity.

uiautomator returns "null root node" for the QuickSDK login screen, so the
accessibility bridge cannot tell us where the buttons are. The Java view tree
can: WindowManagerGlobal keeps every attached root view, and each View exposes
its class, text and on-screen bounds. Run it while the login dialog is up to
learn the real tap coordinates.
"""

import subprocess
import sys

import frida

PACKAGE = "net.crimoon.pm.quickgame"

SCRIPT = r"""
Java.perform(function () {
  const View = Java.use('android.view.View');
  function textOf(v) {
    try { const t = v.getText(); if (t !== null) return String(t); } catch (e) {}
    try { const d = v.getContentDescription(); if (d !== null) return String(d); } catch (e) {}
    return '';
  }
  function walk(v, depth) {
    if (depth > 14) return;
    const cls = String(v.getClass().getName());
    const label = textOf(v);
    let box = '';
    try {
      const loc = Java.array('int', [0, 0]);
      v.getLocationOnScreen(loc);
      const x = loc[0], y = loc[1];
      box = ' @[' + x + ',' + y + ' ' + v.getWidth() + 'x' + v.getHeight() +
            ' center=' + (x + Math.floor(v.getWidth() / 2)) + ',' +
            (y + Math.floor(v.getHeight() / 2)) + ']';
    } catch (e) {}
    let visible = true;
    try { visible = v.getVisibility() === 0; } catch (e) {}
    if (visible && (label !== '' || cls.indexOf('Button') >= 0 ||
                    cls.indexOf('ImageView') >= 0 || cls.indexOf('EditText') >= 0)) {
      send({ e: '  '.repeat(depth) + cls.split('.').pop() + ' "' + label + '"' + box });
    }
    try {
      const n = v.getChildCount();
      for (let i = 0; i < n; i++) walk(v.getChildAt(i), depth + 1);
    } catch (e) {}
  }
  const WMG = Java.use('android.view.WindowManagerGlobal');
  const inst = WMG.getInstance();
  const views = inst.mViews.value;
  const size = views.size();
  send({ e: 'root views: ' + size });
  for (let i = 0; i < size; i++) walk(views.get(i), 0);
  send({ e: 'done' });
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
    script.on("message", lambda m, d: print((m.get("payload") or m).get("e", m)))
    script.load()
    return 0


if __name__ == "__main__":
    sys.exit(main())
