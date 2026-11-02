"""Activate the server row of TK_SceneServerList without touching the screen.

Enumerates CCMenuItemImage by RTTI (so the pointer is resolved at run time, not
hard-coded), then calls CCMenuItem::activate from inside the drawScene hook --
every cocos UI call must run on the render thread, otherwise script.load() times
out.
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
  var kids = new NativeFunction(base.add(0x1f29940), 'pointer', ['pointer']);
  var cnt = new NativeFunction(base.add(0x1f3311c), 'int', ['pointer']);
  var at = new NativeFunction(base.add(0x1f3313c), 'pointer', ['pointer', 'uint']);
  var pos = new NativeFunction(base.add(0x1f29938), 'pointer', ['pointer']);
  var act = new NativeFunction(base.add(0x1f560cc), 'void', ['pointer']);

  function cname(p) {
    try {
      var ti = p.readPointer().sub(8).readPointer();
      return ti.add(8).readPointer().readUtf8String();
    } catch (e) { return '?'; }
  }

  var scene = sd().add(0xb0).readPointer();
  if (cname(scene).indexOf('ServerList') < 0) {
    send('not-server-list scene=' + cname(scene));
  } else {
    var target = null;
    (function walk(n, d) {
      if (d > 8 || target !== null) return;
      if (cname(n).indexOf('CCMenuItem') >= 0) {
        var p = pos(n);
        // The server row sits in the middle of the layout; the other item is the
        // panel's close button at the origin.
        if (p.readFloat() > 100) { target = n; return; }
      }
      var k = kids(n);
      if (k.isNull()) return;
      var c = cnt(k);
      for (var i = 0; i < c && target === null; i++) walk(at(k, i), d + 1);
    })(scene, 0);
    if (target === null) {
      send('no target menu item');
    } else {
      send('target=' + target);
      var done = false, frames = 0;
      Interceptor.attach(base.add(0x1f36748), {
        onEnter: function () {
          if (done) return;
          if (frames++ < 3) return;
          done = true;
          try { act(target); send('activate ok'); } catch (e) { send('ERR ' + e); }
        }
      });
      send('armed');
    }
  }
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
    script.on('message', lambda m, _d: print(' ', m.get('payload', m),
                                             flush=True))
    script.load()
    time.sleep(12)
    print('done', flush=True)
    os._exit(0)


if __name__ == '__main__':
    sys.exit(main())
