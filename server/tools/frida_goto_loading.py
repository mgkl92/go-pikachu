"""Install TK_SceneLoading so the client runs its own data-loading sequence.

The server list's row handler is an empty stub, so the client never enters the loading
scene on its own. Installing it manually makes the scene send cs_account_login and
issue the couple of hundred cs_* requests that fill the main-city managers.

The bool passed to create must be false: passing true crashes the process.
"""
import os
import signal
import subprocess
import sys
import time

import frida

PKG = 'net.crimoon.pm.quickgame'

JS = r'''
var base = null;
for (var i = 0; i < 300 && base === null; i++) {
  var m = Process.findModuleByName('libgame.so');
  if (m) base = m.base; else Thread.sleep(0.1);
}
if (base === null) { send('NO-MODULE'); } else {
  var sd = new NativeFunction(base.add(0x1f35100), 'pointer', []);
  var rs = new NativeFunction(base.add(0x1f35c9c), 'void', ['pointer', 'pointer']);
  var mk = new NativeFunction(base.add(0x1e48ff8), 'pointer', ['char']);
  var f = 0;
  // Scene work has to run on the render thread, so drive it from the drawScene hook.
  Interceptor.attach(base.add(0x1f36748), {
    onEnter: function () {
      if (f++ !== 3) return;
      try {
        var scene = mk(0);
        send('loading=' + scene);
        if (!scene.isNull()) { rs(sd(), scene); send('installed'); }
      } catch (e) { send('ERR ' + e); }
    }
  });
  send('armed');
}
'''


def main():
    signal.signal(signal.SIGALRM, lambda *_: (print('HARD-TIMEOUT'),
                                              sys.stdout.flush(), os._exit(0)))
    signal.alarm(45)
    dev = frida.get_usb_device(timeout=15)
    out = subprocess.run(['adb', 'shell', 'pidof', PKG], capture_output=True,
                         text=True, timeout=30).stdout.strip()
    if not out:
        print('no pid', flush=True)
        return 1
    session = dev.attach(int(out.split()[0]))
    script = session.create_script(JS)
    script.on('message', lambda m, _d: print(' ', m.get('payload', m), flush=True))
    script.load()
    time.sleep(12)
    os._exit(0)


if __name__ == '__main__':
    sys.exit(main())
