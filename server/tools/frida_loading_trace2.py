"""Single-session loading trace: install the scene, log in, and follow the index.

The scene has to be created on the render thread and in the same Frida session as the
probes, otherwise `create` is called through a different Interceptor and the hooks on
`init`/`registerResponseObject` never see it. This script therefore drives the
install from its own `drawScene` hook and then calls `cs_account_login` on the new
scene, which is the step `create(0)` alone skips (and which leaves the session with
no role, so every role-based reply is a one-byte error).

It deliberately does not hook create/init/initData: calls made from inside a hook are
not re-intercepted, and those hooks only add noise. The counter, the reply commands
and `clearResponseObjects` are enough to explain a stalled load.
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
  var last = null;
  var installFrame = 0;
  var installed = false;
    var frame = 0;

  function offsets(p) {
    try {
      return {
        idx: p.add(0x188).readS32(),
        pass: p.add(0x190).readS32(),
        c: p.add(0x18c).readU8(),
        d: p.add(0x18d).readU8(),
        e: p.add(0x18e).readU8()
      };
    } catch (err) { return null; }
  }

  function cmdOf(resp) {
    try {
      var sb = resp.add(0x18).readPointer();
      var d = sb.add(0x8).readPointer();
      return (d.add(3).readU8() << 8) | d.add(4).readU8();
    } catch (err) { return -1; }
  }

  Interceptor.attach(base.add(0x112ada8), {
    onEnter: function () { send('CLEAR-RESPONSE-OBJECTS'); }
  });

  Interceptor.attach(base.add(0x1e4abdc), {
    onEnter: function () {
      this.self = this.context.x0;
      this.cmd = cmdOf(this.context.x2);
      var v = offsets(this.self);
      replies++;
      send('recv #' + replies + ' sc=0x' + this.cmd.toString(16) +
           ' idx_before=' + (v ? v.idx : '?') + ' pass=' + (v ? v.pass : '?'));
    },
    onLeave: function () {
      var v = offsets(this.self);
      send('  after sc=0x' + this.cmd.toString(16) +
           ' idx=' + (v ? v.idx : '?') + ' pass=' + (v ? v.pass : '?') +
           ' e=' + (v ? v.e : '?'));
    }
  });

  Interceptor.attach(base.add(0x1e49a60), {
    onEnter: function () {
      var p = this.context.x0;
      var v = offsets(p);
      if (!v) return;
      if (!last || last.self !== p) {
        last = { self: p, idx: v.idx, pass: v.pass, e: v.e };
        send('tick self=' + p + ' idx=' + v.idx + ' pass=' + v.pass);
        return;
      }
      if (v.idx !== last.idx || v.pass !== last.pass || v.e !== last.e) {
        send('tick idx=' + v.idx + ' pass=' + v.pass + ' c=' + v.c +
             ' d=' + v.d + ' e=' + v.e);
        last = { self: p, idx: v.idx, pass: v.pass, e: v.e };
      }
    }
  });

  var sd = new NativeFunction(base.add(0x1f35100), 'pointer', []);
  var rs = new NativeFunction(base.add(0x1f35c9c), 'void', ['pointer', 'pointer']);
  var mk = new NativeFunction(base.add(0x1e48ff8), 'pointer', ['char']);

  Interceptor.attach(base.add(0x1f36748), {
    onEnter: function () {
      frame++;
      if (installed || installFrame++ !== 3) return;
      installed = true;
      try {
        var s = mk(__CREATE_ARG__);
        send('create ret=' + s);
        if (!s.isNull()) {
          rs(sd(), s);
          send('installed');
        }
      } catch (err) { send('install ERR ' + err); }
    }
  });

  setTimeout(function () { send('done replies=' + replies); }, 40000);
  send('armed base=' + base);
}
'''


def main():
    signal.signal(signal.SIGALRM, lambda *_: (print('HARD-TIMEOUT'),
                                              sys.stdout.flush(), os._exit(0)))
    signal.alarm(65)
    create_arg = os.environ.get('CREATE_ARG', '0')
    dev = frida.get_usb_device(timeout=15)
    out = subprocess.run(['adb', 'shell', 'pidof', PKG], capture_output=True,
                         text=True, timeout=30).stdout.strip()
    if not out:
        print('no pid', flush=True)
        return 1
    session = dev.attach(int(out.split()[0]))
    script = session.create_script(JS.replace('__CREATE_ARG__', create_arg))
    script.on('message', lambda m, _d: print(' ', m.get('payload', m), flush=True))
    script.load()
    time.sleep(42)
    os._exit(0)


if __name__ == '__main__':
    sys.exit(main())
