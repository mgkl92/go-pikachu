"""Jump straight into the main city.

TK_SceneLoading::toEngerGame disassembles to CCDirector::sharedDirector,
TK_SceneMain::scene(true), replaceScene and one TK_SDKManager callback, so the
city can be installed the same way the server list was: from the drawScene hook,
because cocos UI calls are not safe on the JS thread.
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
  var mainScene = new NativeFunction(base.add(0x1e5039c), 'pointer', ['char']);
  var f = 0;
  Interceptor.attach(base.add(0x1f36748), {
    onEnter: function () {
      if (f++ !== 3) return;
      try {
        var scene = mainScene(1);
        send('TK_SceneMain::scene(1)=' + scene);
        if (!scene.isNull()) { rs(sd(), scene); send('replaceScene done'); }
      } catch (e) { send('ERR ' + e); }
    }
  });
  send('armed');
}
'''


def main():
    signal.signal(signal.SIGALRM, lambda *_: (print('HARD-TIMEOUT'),
                                              sys.stdout.flush(), os._exit(0)))
    signal.alarm(50)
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
