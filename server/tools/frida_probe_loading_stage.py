"""Trace TK_SceneLoading's loading index and every server reply that feeds it.

`onServerMsgRecv` increments `this+0x188` once per tracked `sc_*` reply, and `tick`
only leaves the wait loop when the value is greater than 17. This probe prints each
incoming command together with the counter value before and after the handler, so a
stuck counter can be attributed to a specific missing or mis-numbered reply.

It also reports `+0x190` (the staged request pass) so the two loading axes stay
distinguishable. `+0x18c/+0x18d/+0x18e` are printed when they change.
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
  var lastOffsets = {};
  var replies = 0;
  var dispatches = 0;
  var tickPtr = null;

  function readOffsets(p) {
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

  // The handler itself reads the command after SkipUINT16 + SkipUINT8, so the
  // authoritative value is the u16 at SerBuffer.data + 3. Dump the header too,
  // because the wire layout differs between the two directions.
  function bufferOf(resp) {
    try {
      var sb = resp.add(0x18).readPointer();
      return { sb: sb, data: sb.add(0x8).readPointer() };
    } catch (e) { return null; }
  }

  function cmdOf(resp) {
    try {
      var b = bufferOf(resp);
      return (b.data.add(3).readU8() << 8) | b.data.add(4).readU8();
    } catch (e) { return -1; }
  }

  function headerOf(resp) {
    try {
      var b = bufferOf(resp);
      var out = [];
      for (var i = 0; i < 7; i++) out.push(b.data.add(i).readU8());
      return out.map(function (v) { return ('0' + v.toString(16)).slice(-2); }).join(' ') +
             ' u2=0x' + b.data.add(2).readU16().toString(16) +
             ' u3=0x' + b.data.add(3).readU16().toString(16);
    } catch (e) { return '?'; }
  }

  Interceptor.attach(base.add(0x1e48d28), {
    onEnter: function () { send('initData this=' + this.context.x0); }
  });

  // Registration bookkeeping: a disconnect wipes the whole table, which silently
  // removes the loading scene's 24 callbacks and makes every later reply a no-op.
  Interceptor.attach(base.add(0x112bcec), {
    onEnter: function () {
      send('register cmd=0x' + (this.context.x1 & 0xffff).toString(16) +
           ' obj=' + this.context.x4);
    }
  });
  Interceptor.attach(base.add(0x112ada8), {
    onEnter: function () { send('CLEAR-RESPONSE-OBJECTS'); }
  });
  Interceptor.attach(base.add(0x112b0c4), {
    onEnter: function () { this.n = ++dispatches; },
    onLeave: function () { if (this.n % 100 === 0) send('dispatch #' + this.n); }
  });

  Interceptor.attach(base.add(0x1e49a60), {
    onEnter: function () {
      var p = this.context.x0;
      this.p = p;
      if (!tickPtr) { tickPtr = p; send('tick this=' + p); }
      var v = readOffsets(p);
      if (!v) return;
      var key = 'tick';
      if (!lastOffsets[key] || lastOffsets[key].idx !== v.idx ||
          lastOffsets[key].pass !== v.pass) {
        send('tick idx=' + v.idx + ' pass=' + v.pass +
             ' c=' + v.flagc + ' d=' + v.flagd + ' e=' + v.flage);
        lastOffsets[key] = v;
      }
    }
  });

  Interceptor.attach(base.add(0x1e4abdc), {
    onEnter: function () {
      this.self = this.context.x0;
      this.cmd = cmdOf(this.context.x2);
      var v = readOffsets(this.self);
      replies++;
      send('recv #' + replies + ' cmd=0x' + this.cmd.toString(16) +
           ' hdr=[' + headerOf(this.context.x2) + ']' +
           ' idx_before=' + (v ? v.idx : '?'));
    },
    onLeave: function () {
      var v = readOffsets(this.self);
      send('  after cmd=0x' + this.cmd.toString(16) +
           ' idx=' + (v ? v.idx : '?') + ' pass=' + (v ? v.pass : '?') +
           ' e=' + (v ? v.flage : '?'));
    }
  });

  Interceptor.attach(base.add(0x1e4914c), {
    onLeave: function () {
      var p = this.context.x0;
      var v = readOffsets(p);
      if (!v) return;
      var key = 'frame';
      if (!lastOffsets[key] || lastOffsets[key].pass !== v.pass ||
          lastOffsets[key].flage !== v.flage) {
        send('frame pass=' + v.pass + ' idx=' + v.idx + ' e=' + v.flage);
        lastOffsets[key] = v;
      }
    }
  });

  setTimeout(function () { send('done replies=' + replies); }, 24000);
  send('armed');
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
