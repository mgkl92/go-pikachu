"""Drive TK_SceneLoading past the gate once enough data has landed.

The client's recv threads share one socket fd, so a 200-reply burst corrupts the
stream long before all 18 tracked replies are dispatched. This probe separates the
two questions: it installs the scene normally, waits until the index stops moving,
then forces the three gate fields (+0x18D main-city flag, +0x18E ready flag,
+0x188 index) and reports whether `PM_LoadingManager::onEnterGame` and
`TK_SceneMain::scene` are reached. If the process dies, the last hook name says
which step still lacks data.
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
if (base === null) {
  send('NO-MODULE');
} else {
  var scene = null;
  var frame = 0;
  var installFrame = 0;
  var installed = false;
  var lastIdx = -1;
  var lastChangeFrame = -1;
  var forced = false;
  var replies = 0;

  function idxOf(p) {
    try { return p.add(0x188).readS32(); } catch (e) { return -1; }
  }

  Interceptor.attach(base.add(0x18d9774), {
    onEnter: function () { send('HIT PM_LoadingManager::onEnterGame'); }
  });
  Interceptor.attach(base.add(0x1e5039c), {
    onEnter: function () { send('HIT TK_SceneMain::scene'); }
  });
  Interceptor.attach(base.add(0x1e4abdc), {
    onEnter: function () {
      var p = this.context.x0;
      this.p = p;
      replies++;
    },
    onLeave: function () {
      send('recv total=' + replies + ' idx=' + idxOf(this.p));
    }
  });

  var sd = new NativeFunction(base.add(0x1f35100), 'pointer', []);
  var rs = new NativeFunction(base.add(0x1f35c9c), 'void', ['pointer', 'pointer']);
  var mk = new NativeFunction(base.add(0x1e48ff8), 'pointer', ['char']);

  Interceptor.attach(base.add(0x1e49a60), {
    onEnter: function () {
      var p = this.context.x0;
      if (p !== scene) { scene = p; send('scene=' + p); }
      var idx = idxOf(p);
      if (idx !== lastIdx) {
        lastIdx = idx;
        lastChangeFrame = frame;
        send('idx=' + idx + ' at frame ' + frame);
      }
      if (forced) return;
      // Force after the index has been stable for ~8 seconds (240 frames at 30fps),
      // or after 50 seconds when nothing ever arrived.
      if ((lastChangeFrame >= 0 && frame - lastChangeFrame > 240 && frame > 300) ||
          frame > 1500) {
        forced = true;
        p.add(0x18d).writeU8(1);   // take the main-city branch
        p.add(0x18e).writeU8(1);   // data-ready flag
        p.add(0x18c).writeU8(0);   // not the login-notice branch
        p.add(0x188).writeS32(18); // index above the 17 gate
        send('FORCED idx=18 at frame ' + frame + ' (was ' + idx + ')');
      }
    }
  });

  Interceptor.attach(base.add(0x1f36748), {
    onEnter: function () {
      frame++;
      if (installed || installFrame++ !== 3) return;
      installed = true;
      try {
        var s = mk(0);
        send('create ret=' + s);
        if (!s.isNull()) { rs(sd(), s); send('installed'); }
      } catch (err) { send('install ERR ' + err); }
    }
  });

  setTimeout(function () { send('done replies=' + replies + ' forced=' + forced); }, 55000);
  send('armed base=' + base);
}
'''


def main():
    signal.signal(signal.SIGALRM, lambda *_: (print('HARD-TIMEOUT'),
                                              sys.stdout.flush(), os._exit(0)))
    signal.alarm(75)
    dev = frida.get_usb_device(timeout=15)
    out = subprocess.run(['adb', 'shell', 'pidof', PKG], capture_output=True,
                         text=True, timeout=30).stdout.strip()
    if not out:
        print('no pid', flush=True)
        return 1
    pid = int(out.split()[0])
    session = dev.attach(pid)
    script = session.create_script(JS)
    script.on('message', lambda m, _d: print(' ', m.get('payload', m), flush=True))
    script.load()
    time.sleep(58)
    alive = subprocess.run(['adb', 'shell', 'pidof', PKG], capture_output=True,
                           text=True, timeout=30).stdout.strip()
    print('alive after force:', alive or 'DEAD', flush=True)
    os._exit(0)


if __name__ == '__main__':
    sys.exit(main())
