"""Read-only: who is the parent when enterVersionLayer adds the login layer?

Hooks only the single addChild call site inside enterVersionLayer and prints
parent/child pointers plus the running scene, so we can tell whether the layer
lands inside the scene that is actually displayed. No backtrace calls: this must
not perturb startup timing.
"""
import sys
import time

import frida

ADB = ['adb', 'shell']
PKG = 'net.crimoon.pm.quickgame'
ACT = 'net.crimoon.pm.quickgame/com.crimoon.common.SplashActivity'

BASE = None
JS = r'''
var base = null;
for (var i = 0; i < 600 && base === null; i++) {
  var m = Process.findModuleByName('libgame.so');
  if (m) base = m.base; else Thread.sleep(0.1);
}
if (base === null) { send('NO-MODULE'); } else {
  var addChild = base.add(0x1E4CDC0);
  Interceptor.attach(addChild, {
    onEnter: function (a) {
      var d = Process.findModuleByName('libgame.so');
      var dir = null;
      try {
        // CCDirector is a singleton; +0xb0 holds the running scene.
        var sd = new NativeFunction(base.add(0x1f35100), 'pointer', []);
        dir = sd();
      } catch (e) {}
      var scene = null;
      try { scene = dir.add(0xb0).readPointer(); } catch (e) {}
      send('> addChild parent=' + a[0] + ' child=' + a[1] +
           ' scene=' + scene + ' same=' + (a[0].equals(scene)));
    }
  });
  send('hooks ok');
}
'''


def main():
    import subprocess
    subprocess.run(ADB + ['am', 'force-stop', PKG], timeout=60)
    time.sleep(1)
    subprocess.run(ADB + ['logcat', '-c'], timeout=60)
    subprocess.run(ADB + ['am', 'start', '-n', ACT], timeout=60,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    dev = frida.get_usb_device(timeout=30)
    # NOTE: enumerate_processes() does not list this package (frida hides it here),
    # but attaching by pid works, so resolve the pid through adb instead.
    session = None
    for _ in range(120):
        out = subprocess.run(ADB + ['pidof', PKG], capture_output=True,
                             text=True, timeout=30).stdout.strip()
        if out:
            try:
                session = dev.attach(int(out.split()[0]))
                break
            except Exception:
                session = None
        time.sleep(0.5)
    if session is None:
        print('no pid')
        return 1
    print('attached')
    seen = []
    script = session.create_script(JS)
    script.on('message', lambda m, d: seen.append(m['payload']
                                                  if m['type'] == 'message' else m))
    script.load()
    time.sleep(70)
    print('--- trace ---')
    for s in seen:
        print(' ', s)
    session.detach()
    return 0


if __name__ == '__main__':
    sys.exit(main())
