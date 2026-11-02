#!/usr/bin/env python3
"""Probe the login-scene hand-off: does TK_LayerFirstLogin get created, and does
the client replace the scene after "go to : TK_SceneServerList"?

Hooks (libgame.so offsets, see NEXT_STEP.md):
  0x1e4cd10  TK_SceneLoginBackground::enterVersionLayer
  0x1d02674  TK_LayerFirstLogin::create
  0x1f35c9c  cocos2d::CCDirector::replaceScene   (prints the target scene class)
  0x1e5de88  TK_ServerList::getInstance
Hooks must be installed before the flow reaches them, so the script restarts the
app itself and attaches as soon as the pid appears.
"""
import subprocess
import sys
import time

import frida

PKG = "net.crimoon.pm.quickgame"
ACT = "com.crimoon.common.SplashActivity"

JS = r"""
// libgame.so is not mapped yet when we attach this early; poll for it first.
let base = null;
for (let i = 0; i < 600 && base === null; i++) {
  const m = Process.findModuleByName('libgame.so');
  if (m !== null) base = m.base;
  else Thread.sleep(0.1);
}
if (base === null) { send('NO-MODULE'); } else {
function cls(o){ try { const vt = o.readPointer(); const ti = vt.sub(8).readPointer();
  return ti.add(8).readPointer().readCString(); } catch (e) { return '?'; } }
function hook(addr, name, fn) {
  try { Interceptor.attach(base.add(addr), fn || function () { send('> ' + name); }); }
  catch (e) { send('ATTACH-FAIL ' + name); }
}
hook(0x1e4cd10, 'enterVersionLayer');
hook(0x1d02674, 'LayerFirstLogin::create');
hook(0x1f35c9c, 'replaceScene', function (a) {
  // A bare cocos2d::CCScene target means someone replaced the scene with an
  // empty one (black screen); print the native caller chain to find them.
  const bt = Thread.backtrace(this.context, Backtracer.ACCURATE)
      .slice(0, 6).map(x => x.sub(base).toString());
  send('> replaceScene -> ' + cls(a[1]) + ' from ' + bt.join(','));
});
hook(0x1e5de88, 'ServerList::getInstance');
// Who is supposed to drive the startup check? If neither of these fires, the
// layer is never created and the chain must be traced one step earlier.
hook(0x1576e74, 'GameStartCheck::init');
hook(0x1576c54, 'GameStartCheck::CheckOver');
hook(0x1b86478, 'PM_PlatformManager::getInstance');
hook(0x17fdb94, 'PM_LayerStart::scene');
send('hooks ok');
}
"""


def adb(*args, **kw):
    return subprocess.run(["adb", *args], capture_output=True, text=True, **kw)


def main() -> int:
    adb("shell", "am", "force-stop", PKG)
    time.sleep(2)
    adb("logcat", "-c")
    adb("shell", "am", "start", "-n", f"{PKG}/{ACT}")
    pid = None
    for _ in range(60):
        time.sleep(1)
        out = adb("shell", "pidof", PKG).stdout.strip()
        if out:
            pid = int(out.split()[0])
            break
    if pid is None:
        print("no pid")
        return 1
    print("pid", pid)
    session = frida.get_usb_device().attach(pid)
    script = session.create_script(JS)
    seen = []
    script.on("message", lambda m, d: seen.append(str(m.get("payload", m))))
    script.load()
    for _ in range(120):
        time.sleep(1)
        if any("replaceScene" in s for s in seen):
            break
    print("--- trace ---")
    for line in seen:
        print(" ", line)
    try:
        session.detach()
    except Exception:
        pass
    return 0


if __name__ == "__main__":
    sys.exit(main())
