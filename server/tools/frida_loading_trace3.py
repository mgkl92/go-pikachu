"""Serialize SocketClient::lazyInitThreadSemphore, then drive the loading scene.

Twenty modules call `SocketClient::Send` at once; `lazyInitThreadSemphore` checks the
"already started" byte, sleeps while creating the thread, and only then sets it. Every
racer therefore creates another connect thread, and all their recv threads read the
same `[SocketClient+0x20]` fd, shredding the reply stream. Wrapping the function in a
process-wide pthread mutex makes the first caller finish before the others look at the
flag, so exactly one recv thread owns the socket.

This probe installs TK_SceneLoading and reports the loading index, the reply commands
and the distinct recv fds.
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
  var installed = false;
  var frame = 0;
  var scene = null;
  var lastIdx = -1;
  var replies = 0;
  var lenReads = {};
  var lenTotal = 0;

  // --- serialize lazyInitThreadSemphore -------------------------------------
  var pthread_mutex_init = new NativeFunction(
      Module.getExportByName(null, 'pthread_mutex_init'), 'int', ['pointer', 'pointer']);
  var pthread_mutex_lock = new NativeFunction(
      Module.getExportByName(null, 'pthread_mutex_lock'), 'int', ['pointer']);
  var pthread_mutex_unlock = new NativeFunction(
      Module.getExportByName(null, 'pthread_mutex_unlock'), 'int', ['pointer']);
  var mutex = Memory.alloc(0x40);
  pthread_mutex_init(mutex, ptr(0));
  Interceptor.attach(base.add(0x1129cbc), {
    onEnter: function () { pthread_mutex_lock(mutex); },
    onLeave: function () { pthread_mutex_unlock(mutex); }
  });

  // --- observe frame-length reads -------------------------------------------
  var recvFn = Module.getExportByName(null, 'recv');
  Interceptor.attach(recvFn, {
    onEnter: function (args) {
      this.fd = args[0].toInt32();
      this.size = args[2].toInt32();
      this.buf = args[1];
    },
    onLeave: function (ret) {
      if (this.size !== 4 || ret.toInt32() !== 4) return;
      var fd = this.fd;
      lenReads[fd] = (lenReads[fd] || 0) + 1;
      if (lenTotal++ < 40) {
        var b = [];
        for (var i = 0; i < 4; i++) b.push(this.buf.add(i).readU8());
        var len = ((b[0] << 24) | (b[1] << 16) | (b[2] << 8) | b[3]) >>> 0;
        send('LEN tid=' + Process.getCurrentThreadId() + ' fd=' + fd +
             ' len=' + len);
      }
    }
  });

  function idxOf(p) {
    try { return p.add(0x188).readS32(); } catch (e) { return -1; }
  }

  Interceptor.attach(base.add(0x1e4abdc), {
    onEnter: function () {
      this.p = this.context.x0;
      this.cmd = (function (resp) {
        try {
          var sb = resp.add(0x18).readPointer();
          var d = sb.add(0x8).readPointer();
          return (d.add(3).readU8() << 8) | d.add(4).readU8();
        } catch (e) { return -1; }
      })(this.context.x2);
      replies++;
      send('recv cmd=0x' + this.cmd.toString(16) + ' idx=' + idxOf(this.p));
    }
  });

  Interceptor.attach(base.add(0x18d9774), {
    onEnter: function () { send('HIT onEnterGame'); }
  });
  Interceptor.attach(base.add(0x1e5039c), {
    onEnter: function () { send('HIT TK_SceneMain::scene'); }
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
        send('idx=' + idx + ' frame=' + frame);
      }
    }
  });

  Interceptor.attach(base.add(0x1f36748), {
    onEnter: function () {
      frame++;
      if (installed || frame !== 3) return;
      installed = true;
      try {
        var s = mk(0);
        send('create ret=' + s);
        if (!s.isNull()) { rs(sd(), s); send('installed'); }
      } catch (e) { send('install ERR ' + e); }
    }
  });

  setTimeout(function () {
    var fds = [];
    for (var k in lenReads) fds.push(k + ':' + lenReads[k]);
    send('done replies=' + replies + ' idx=' + lastIdx +
         ' fds=[' + fds.join(',') + ']');
  }, 40000);
  send('armed base=' + base);
}
'''


def main():
    signal.signal(signal.SIGALRM, lambda *_: (print('HARD-TIMEOUT'),
                                              sys.stdout.flush(), os._exit(0)))
    signal.alarm(60)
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
    time.sleep(42)
    os._exit(0)


if __name__ == '__main__':
    sys.exit(main())
