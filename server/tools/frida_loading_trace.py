"""Install TK_SceneLoading inside the tracing session and follow its loading index.

Two separate Frida sessions cannot reliably share an Interceptor on the same address:
when `frida_goto_loading.py` calls `create` via NativeFunction while another script is
hooked there, the hook is bypassed. Installing the scene from this same script keeps
every probe and the call in one session.

The trace answers one question: which `sc_*` reply raises `TK_SceneLoading+0x188` past
17. It logs:
  - `init` / `initData` entry, to prove the registration pass actually ran
  - every `registerResponseObject` command, to see the 24 tracked replies
  - every `onServerMsgRecv` command with the counter before/after
  - `clearResponseObjects`, which silently drops those callbacks on disconnect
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
  var replies = 0;
  var scene = null;
  var lastTick = null;
  var seen = {};

  function offsets(p) {
    try {
      return {
        idx: p.add(0x188).readS32(),
        pass: p.add(0x190).readS32(),
        flagc: p.add(0x18c).readU8(),
        flagd: p.add(0x18d).readU8(),
        flage: p.add(0x18e).readU8()
      };
    } catch (e) { return null; }
  }

  // S->C wire bytes are [u32 len][u8 kind][u16 cmd]; Frida reads native LE, so
  // take the two command bytes explicitly to avoid the byte-order trap.
  function cmdOf(resp) {
    try {
      var sb = resp.add(0x18).readPointer();
      var d = sb.add(0x8).readPointer();
      return (d.add(3).readU8() << 8) | d.add(4).readU8();
    } catch (e) { return -1; }
  }

  Interceptor.attach(base.add(0x1e4a2ac), {
    onEnter: function () { send('init this=' + this.context.x0 + ' arg=' + this.context.x1); },
    onLeave: function () { send('init ret=' + (this.returnValue & 0xff)); }
  });

  Interceptor.attach(base.add(0x1e48d28), {
    onEnter: function () {
      scene = this.context.x0;
      send('initData this=' + scene);
    }
  });

  Interceptor.attach(base.add(0x112bcec), {
    onEnter: function () {
      var cmd = this.context.x1 & 0xffff;
      seen[cmd] = (seen[cmd] || 0) + 1;
      send('register cmd=0x' + cmd.toString(16) + ' obj=' + this.context.x4);
    }
  });

  Interceptor.attach(base.add(0x112ada8), {
    onEnter: function () { send('CLEAR-RESPONSE-OBJECTS'); }
  });

  Interceptor.attach(base.add(0x1e4abdc), {
    onEnter: function () {
      this.self = this.context.x0;
      this.cmd = cmdOf(this.context.x2);
      var v = offsets(this.self);
      replies++;
      send('recv #' + replies + ' cmd=0x' + this.cmd.toString(16) +
           ' idx_before=' + (v ? v.idx : '?') + ' pass=' + (v ? v.pass : '?'));
    },
    onLeave: function () {
      var v = offsets(this.self);
      send('  after cmd=0x' + this.cmd.toString(16) +
           ' idx=' + (v ? v.idx : '?') + ' pass=' + (v ? v.pass : '?') +
           ' e=' + (v ? v.flage : '?'));
    }
  });

  Interceptor.attach(base.add(0x1e49a60), {
    onEnter: function () {
      var p = this.context.x0;
      var v = offsets(p);
      if (!v) return;
      if (!lastTick || lastTick.self !== p) {
        lastTick = v;
        send('tick self=' + p + ' idx=' + v.idx + ' pass=' + v.pass);
        return;
      }
      if (v.idx !== lastTick.idx || v.pass !== lastTick.pass ||
          v.flage !== lastTick.flage) {
        send('tick idx=' + v.idx + ' pass=' + v.pass + ' e=' + v.flage);
        lastTick = v;
      }
    }
  });

  // Scene work must run on the render thread. Installing here keeps create() in
  // the same Frida session as the hooks above.
  var sd = new NativeFunction(base.add(0x1f35100), 'pointer', []);
  var rs = new NativeFunction(base.add(0x1f35c9c), 'void', ['pointer', 'pointer']);
  var mk = new NativeFunction(base.add(0x1e48ff8), 'pointer', ['char']);
  var frame = 0;
  Interceptor.attach(base.add(0x1f36748), {
    onEnter: function () {
      if (frame++ !== 3) return;
      try {
        var s = mk(0);
        send('create ret=' + s);
        if (!s.isNull()) { rs(sd(), s); send('installed'); }
      } catch (e) { send('install ERR ' + e); }
    }
  });

  setTimeout(function () { send('done replies=' + replies); }, 24000);
  send('armed base=' + base);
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
    time.sleep(26)
    os._exit(0)


if __name__ == '__main__':
    sys.exit(main())
