"""Offline full loading: drop sends and inject every captured reply.

Builds on frida_offline_loading.py, but feeds the complete reply stream (218 frames)
captured by tools/capture_all_replies.py, not just the 18 index-tracked ones. That
loads the dynamic config tables (role head frame, VIP, function entries) which are
populated from loading-time replies and are required by TK_SceneMain::init.
"""
import os
import signal
import subprocess
import sys
import time

import frida

PKG = 'net.crimoon.pm.quickgame'
TABLE = os.path.join(os.path.dirname(__file__), '..', 'build', 'loading_replies_all.js')

JS = r'''
var REPLIES_ALL = __REPLIES__;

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
  var cursor = 0;
  var frame = 0;
  var scene = null;
  var lastIdx = -1;
  var gated = false;
  var gateAfter = -1;
  var dropped = 0;

  var sendAddr = Module.getExportByName(null, 'send');
  Interceptor.replace(sendAddr, new NativeCallback(function (fd, buf, len, flags) {
    dropped++;
    return len;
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
      if (!gated && idx >= 18 && gateAfter > 0 && frame >= gateAfter) {
        gated = true;
        p.add(0x18e).writeU8(1);
        p.add(0x18d).writeU8(1);
        p.add(0x18c).writeU8(0);
        send('GATE OPEN idx=' + idx + ' frame=' + frame);
      }
    }
  });

  var sd = new NativeFunction(base.add(0x1f35100), 'pointer', []);
  var rs = new NativeFunction(base.add(0x1f35c9c), 'void', ['pointer', 'pointer']);
  var mk = new NativeFunction(base.add(0x1e48ff8), 'pointer', ['char']);

  Interceptor.attach(base.add(0x1f36748), {
    onEnter: function () {
      frame++;
      if (installed && cursor < REPLIES_ALL.length && frame >= injectAt) {
        // Keep each frame's queue small; the dispatcher drains at most a batch.
        for (var n = 0; n < 24 && cursor < REPLIES_ALL.length; n++, cursor++) {
          feed(REPLIES_ALL[cursor][0], REPLIES_ALL[cursor][1]);
        }
        if (cursor % 96 === 0 || cursor >= REPLIES_ALL.length) {
          send('injected ' + cursor + '/' + REPLIES_ALL.length +
               ' idx=' + scene.add(0x188).readS32());
        }
        if (cursor >= REPLIES_ALL.length) {
          gateAfter = frame + 300;  // let tables/dispatcher settle
          send('injection done, gateAfter=' + gateAfter);
        }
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
        injectAt = frame + 30;
        send('installed injectAt=' + injectAt);
      } catch (e) { send('install ERR ' + e); }
    }
  });

  setTimeout(function () {
    send('done idx=' + (scene ? scene.add(0x188).readS32() : -1) +
         ' cursor=' + cursor + ' droppedSends=' + dropped);
  }, 55000);
  send('armed base=' + base);
}
'''


def main():
    signal.signal(signal.SIGALRM, lambda *_: (print('HARD-TIMEOUT'),
                                              sys.stdout.flush(), os._exit(0)))
    signal.alarm(75)
    table = open(TABLE).read()
    js = JS.replace('__REPLIES__', table[table.index('['):table.rindex(']') + 1])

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
    time.sleep(57)
    alive = subprocess.run(['adb', 'shell', 'pidof', PKG], capture_output=True,
                           text=True, timeout=30).stdout.strip()
    print('alive after full offline load:', alive or 'DEAD', flush=True)
    os._exit(0)


if __name__ == '__main__':
    sys.exit(main())
