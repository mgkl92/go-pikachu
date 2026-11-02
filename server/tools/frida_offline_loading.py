"""Offline loading: drop socket sends, feed the captured replies directly.

Every recv thread reads the same `[SocketClient+0x20]` fd, so a 200-reply burst is
shredded no matter how the server paces it. This probe removes the socket from the
equation: it replaces libc `send` with a stub that reports success without putting
anything on the wire, installs TK_SceneLoading, waits for initDataOnFrame to register
its callbacks, then feeds the 19 captured replies through
`SocketClient::testResponse`. The normal dispatcher delivers them to every registered
manager, and the loading index is advanced by the real handlers.
"""
import os
import signal
import subprocess
import sys
import time

import frida

PKG = 'net.crimoon.pm.quickgame'
TABLE = os.path.join(os.path.dirname(__file__), '..', 'build', 'loading_replies.js')

ORDER = [
    0x2776, 0x27AA, 0x27DA, 0x283F, 0x28AC, 0x28BB, 0x28D3, 0x296A,
    0x296D, 0x2984, 0x298E, 0x2A32, 0x2A96, 0x2AFA, 0x2D52, 0x3B62,
    0x3B67, 0x3C9F, 0x4012,
]

JS = r'''
var REPLIES = __REPLIES__;

var base = null;
for (var i = 0; i < 300 && base === null; i++) {
  var m = Process.findModuleByName('libgame.so');
  if (m) base = m.base; else Thread.sleep(0.1);
}
if (base === null) {
  send('NO-MODULE');
} else {
  var installed = false;
  var injectAt = -1;
  var injected = false;
  var frame = 0;
  var scene = null;
  var lastIdx = -1;
  var gated = false;
  var dropped = 0;

  // --- cut the game socket: no requests -> no burst -> no recv-thread race -----
  var sendAddr = Module.getExportByName(null, 'send');
  Interceptor.replace(sendAddr, new NativeCallback(function (fd, buf, len, flags) {
    dropped++;
    return len;  // pretend the whole request was written
  }, 'long', ['int', 'pointer', 'ulong', 'int']));

  function hexBytes(hex) {
    var out = [];
    for (var i = 0; i < hex.length; i += 2) out.push(parseInt(hex.substr(i, 2), 16));
    return out;
  }

  var getInstance = new NativeFunction(base.add(0x112a268), 'pointer', []);
  var testResponse = new NativeFunction(base.add(0x112b838), 'void',
                                       ['pointer', 'uint16', 'pointer']);
  var opNew = new NativeFunction(base.add(0x21e6604), 'pointer', ['ulong']);

  function feed(cmd, hex) {
    // testResponse prepends the u16 length itself, so the input starts at kind/cmd.
    var payload = hexBytes(hex);
    var total = 3 + payload.length;
    var data = opNew(Math.max(total, 1));
    data.writeU8(0);
    data.add(1).writeU8((cmd >> 8) & 0xff);
    data.add(2).writeU8(cmd & 0xff);
    for (var i = 0; i < payload.length; i++) data.add(3 + i).writeU8(payload[i]);
    var sb = opNew(0x28);
    sb.add(0x8).writePointer(data);
    sb.add(0x10).writePointer(data.add(total));
    sb.add(0x20).writeS32(0);
    testResponse(getInstance(), cmd, sb);
  }

  Interceptor.attach(base.add(0x18d9774), {
    onEnter: function () { send('HIT onEnterGame'); }
  });
  Interceptor.attach(base.add(0x1e5039c), {
    onEnter: function () { send('HIT TK_SceneMain::scene'); }
  });

  Interceptor.attach(base.add(0x1e49a60), {
    onEnter: function () {
      var p = this.context.x0;
      scene = p;
      var idx = p.add(0x188).readS32();
      if (idx !== lastIdx) {
        lastIdx = idx;
        send('idx=' + idx + ' pass=' + p.add(0x190).readS32());
      }
      if (!gated && idx >= 18) {
        gated = true;
        p.add(0x18e).writeU8(1);
        p.add(0x18d).writeU8(1);
        p.add(0x18c).writeU8(0);
        send('GATE OPEN idx=' + idx);
      }
    }
  });

  var sd = new NativeFunction(base.add(0x1f35100), 'pointer', []);
  var rs = new NativeFunction(base.add(0x1f35c9c), 'void', ['pointer', 'pointer']);
  var mk = new NativeFunction(base.add(0x1e48ff8), 'pointer', ['char']);

  Interceptor.attach(base.add(0x1f36748), {
    onEnter: function () {
      frame++;
      if (installed && !injected && frame >= injectAt) {
        injected = true;
        var order = __ORDER__;
        for (var i = 0; i < order.length; i++) {
          var cmd = order[i];
          var hex = REPLIES[cmd];
          if (!hex) { send('missing 0x' + cmd.toString(16)); continue; }
          feed(cmd, hex);
        }
        send('injected all, idx=' + scene.add(0x188).readS32() +
             ' pass=' + scene.add(0x190).readS32());
        return;
      }
      if (installed || frame !== 3) return;
      try {
        var s = mk(0);
        send('create ret=' + s);
        if (s.isNull()) return;
        rs(sd(), s);
        scene = s;
        installed = true;
        injectAt = frame + 30;  // let initData register the 24 callbacks first
        send('installed injectAt=' + injectAt);
      } catch (e) { send('install ERR ' + e); }
    }
  });

  setTimeout(function () {
    send('done idx=' + (scene ? scene.add(0x188).readS32() : -1) +
         ' droppedSends=' + dropped);
  }, 35000);
  send('armed base=' + base);
}
'''


def main():
    signal.signal(signal.SIGALRM, lambda *_: (print('HARD-TIMEOUT'),
                                              sys.stdout.flush(), os._exit(0)))
    signal.alarm(55)
    table = open(TABLE).read()
    js = JS.replace('__REPLIES__', table[table.index('{'):table.rindex('}') + 1])
    js = js.replace('__ORDER__', '[' + ','.join(hex(c) for c in ORDER) + ']')

    dev = frida.get_usb_device(timeout=15)
    out = subprocess.run(['adb', 'shell', 'pidof', PKG], capture_output=True,
                         text=True, timeout=30).stdout.strip()
    if not out:
        print('no pid', flush=True)
        return 1
    session = dev.attach(int(out.split()[0]))
    script = session.create_script(js)
    script.on('message', lambda m, _d: print(' ', m.get('payload', m), flush=True))
    script.load()
    time.sleep(37)
    alive = subprocess.run(['adb', 'shell', 'pidof', PKG], capture_output=True,
                           text=True, timeout=30).stdout.strip()
    print('alive after offline load:', alive or 'DEAD', flush=True)
    os._exit(0)


if __name__ == '__main__':
    sys.exit(main())
