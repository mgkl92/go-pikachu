"""Trace the client's 4-byte frame-length reads on every socket.

The loading stream occasionally desynchronises: a recv thread reads `00 <cmd_hi>
<cmd_lo> 00` as a multi-megabyte length and then stalls. This probe logs the first
four bytes of each length read together with its fd, so the bad frame can be matched
against the server log instead of guessed from `error get` values.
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
  var seen = 0;
  var installed = false;
  var frame = 0;

  var recvFn = Module.getExportByName(null, 'recv');
  Interceptor.attach(recvFn, {
    onEnter: function (args) {
      this.fd = args[0].toInt32();
      this.size = args[2].toInt32();
      this.buf = args[1];
    },
    onLeave: function (ret) {
      var n = ret.toInt32();
      if (this.size !== 4 || n !== 4) return;
      if (seen++ > 120) return;
      var b = [];
      for (var i = 0; i < 4; i++) b.push(this.buf.add(i).readU8());
      var len = ((b[0] << 24) | (b[1] << 16) | (b[2] << 8) | b[3]) >>> 0;
      send('LEN tid=' + Process.getCurrentThreadId() + ' fd=' + this.fd +
           ' bytes=' + b.map(function (v) {
             return ('0' + v.toString(16)).slice(-2);
           }).join(' ') + ' len=' + len);
    }
  });

  function idxOf(p) {
    try { return p.add(0x188).readS32(); } catch (e) { return -1; }
  }

  var sd = new NativeFunction(base.add(0x1f35100), 'pointer', []);
  var rs = new NativeFunction(base.add(0x1f35c9c), 'void', ['pointer', 'pointer']);
  var mk = new NativeFunction(base.add(0x1e48ff8), 'pointer', ['char']);

  Interceptor.attach(base.add(0x1e49a60), {
    onEnter: function () {
      var p = this.context.x0;
      var idx = idxOf(p);
      if (this.last !== idx) { this.last = idx; }
    }
  });
  Interceptor.attach(base.add(0x1e4abdc), {
    onEnter: function () { this.p = this.context.x0; }
  });

  Interceptor.attach(base.add(0x1f36748), {
    onEnter: function () {
      frame++;
      if (installed || frame !== 3) return;
      installed = true;
      var s = mk(0);
      send('create ret=' + s + ' idx=' + idxOf(s));
      if (!s.isNull()) { rs(sd(), s); send('installed'); }
    }
  });

  setTimeout(function () { send('done lenReads=' + seen); }, 30000);
  send('armed base=' + base);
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
    time.sleep(32)
    os._exit(0)


if __name__ == '__main__':
    sys.exit(main())
