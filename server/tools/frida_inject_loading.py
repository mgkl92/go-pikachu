"""Feed TK_SceneLoading the captured loading replies without going through the socket.

The client's recv threads all read one shared fd, so the 200-reply burst is shredded
and the loading index stalls. This probe installs the scene, then calls
`TK_SceneLoading::onServerMsgRecv` directly with the payloads captured from the server
by `tools/capture_loading_replies.py`. It answers the "is the data sufficient for the
main city?" question independently of the client's socket bug.
"""
import os
import signal
import subprocess
import sys
import time

import frida

PKG = 'net.crimoon.pm.quickgame'
TABLE = os.path.join(os.path.dirname(__file__), '..', 'build', 'loading_replies.js')

# Reply order the client would see for the request sequence; role info first.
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
  var frame = 0;
  var scene = null;

  function hexBytes(hex) {
    var out = [];
    for (var i = 0; i < hex.length; i += 2) out.push(parseInt(hex.substr(i, 2), 16));
    return out;
  }

  // testResponse copies the SerBuffer for every callback registered on the cmd and
  // queues it for the normal dispatcher, so TK_RoleData / ItemManager / the loading
  // scene all see the payload exactly as if it had arrived over the socket. It owns
  // and frees the SerBuffer, so allocate with the client's operator new.
  var getInstance = new NativeFunction(base.add(0x112a268), 'pointer', []);
  var testResponse = new NativeFunction(base.add(0x112b838), 'void',
                                       ['pointer', 'uint16', 'pointer']);
  var opNew = new NativeFunction(base.add(0x21e6604), 'pointer', ['ulong']);

  function feed(cmd, hex) {
    var payload = hexBytes(hex);
    var total = 5 + payload.length;
    var data = opNew(Math.max(total, 1));
    data.writeU8(0);
    data.add(1).writeU8(0);
    data.add(2).writeU8(0);
    data.add(3).writeU8((cmd >> 8) & 0xff);
    data.add(4).writeU8(cmd & 0xff);
    for (var i = 0; i < payload.length; i++) data.add(5 + i).writeU8(payload[i]);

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
  var gated = false;
  var lastIdx = -1;
  Interceptor.attach(base.add(0x1e49a60), {
    onEnter: function () {
      scene = this.context.x0;
      try {
        var idx = scene.add(0x188).readS32();
        if (idx !== lastIdx) {
          lastIdx = idx;
          send('tick idx=' + idx + ' pass=' + scene.add(0x190).readS32());
        }
        if (!gated && installed && idx >= 18) {
          gated = true;
          scene.add(0x18e).writeU8(1);
          scene.add(0x18d).writeU8(1);
          scene.add(0x18c).writeU8(0);
          send('GATE OPEN idx=' + idx);
        }
      } catch (e) {}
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
        if (s.isNull()) return;
        rs(sd(), s);
        scene = s;
        send('installed');
        var order = __ORDER__;
        for (var i = 0; i < order.length; i++) {
          var cmd = order[i];
          var hex = REPLIES[cmd];
          if (!hex) { send('missing 0x' + cmd.toString(16)); continue; }
          feed(cmd, hex);
          send('fed 0x' + cmd.toString(16) +
               ' idx=' + s.add(0x188).readS32());
        }
        send('fed all, waiting for idx>=18 (currently ' + s.add(0x188).readS32() + ')');
      } catch (e) { send('inject ERR ' + e); }
    }
  });

  setTimeout(function () { send('done'); }, 25000);
  send('armed base=' + base);
}
'''


def main():
    signal.signal(signal.SIGALRM, lambda *_: (print('HARD-TIMEOUT'),
                                              sys.stdout.flush(), os._exit(0)))
    signal.alarm(40)
    table = open(TABLE).read()
    # Keep only the object literal.
    start = table.index('{')
    end = table.rindex('}') + 1
    js = JS.replace('__REPLIES__', table[start:end])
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
    time.sleep(27)
    alive = subprocess.run(['adb', 'shell', 'pidof', PKG], capture_output=True,
                           text=True, timeout=30).stdout.strip()
    print('alive after inject:', alive or 'DEAD', flush=True)
    os._exit(0)


if __name__ == '__main__':
    sys.exit(main())
