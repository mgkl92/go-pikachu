"""Record every framed request the client sends, with payloads.

The client's socket layer shreds the loading burst, but the requests themselves are
complete in `SocketClient::Send` before the send thread races on the shared fd. This
probe hooks Send, installs TK_SceneLoading and prints one line per request so the
synthetic capture client can replay the exact sequence against the server.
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
  var seen = {};

  Interceptor.attach(base.add(0x1129d70), {
    onEnter: function (args) {
      var req = args[1];
      if (req.isNull()) return;
      var sb = req.add(0x18).readPointer();
      if (sb.isNull()) return;
      var data = sb.add(0x8).readPointer();
      var end = sb.add(0x10).readPointer();
      var n = end.sub(data).toInt32();
      if (n < 5) return;
      var cmd = (data.add(3).readU8() << 8) | data.add(4).readU8();
      var payload = '';
      for (var i = 5; i < n; i++) {
        payload += ('0' + data.add(i).readU8().toString(16)).slice(-2);
      }
      var key = cmd + ':' + payload;
      if (seen[key]) return;
      seen[key] = true;
      send('REQ 0x' + cmd.toString(16) + ' ' + payload);
    }
  });

  var sd = new NativeFunction(base.add(0x1f35100), 'pointer', []);
  var rs = new NativeFunction(base.add(0x1f35c9c), 'void', ['pointer', 'pointer']);
  var mk = new NativeFunction(base.add(0x1e48ff8), 'pointer', ['char']);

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

  setTimeout(function () { send('done requests=' + Object.keys(seen).length); }, 20000);
  send('armed');
}
'''


def main():
    signal.signal(signal.SIGALRM, lambda *_: (print('HARD-TIMEOUT'),
                                              sys.stdout.flush(), os._exit(0)))
    signal.alarm(40)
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
    time.sleep(22)
    os._exit(0)


if __name__ == '__main__':
    sys.exit(main())
