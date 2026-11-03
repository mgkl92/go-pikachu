"""Find where PM_LayerAllResult gets the damage/round numbers.

The world boss result does not go through initWithReward: a probe on that
function never fired. The candidates are initHulao/createHulao (the 南蛮/虎牢
result path) and the generic initWithReward/createWithReward. This script hooks
all four, prints their arguments (especially the long argument, likely the total
damage), and records every CCLabelTTF::setString call made while one of them is
on the stack, with a backtrace.

Run it after reaching the world boss panel (see HANDOFF_M6 section 3). It also
finds TK_NodeNanMan and calls cs_nanm_fight on the render thread, so the result
is created while the hooks are active.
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
  var resultDepth = 0;
  var resultName = '';

  function hookResult(off, name) {
    Interceptor.attach(base.add(off), {
      onEnter: function () {
        resultDepth++;
        resultName = name;
        var c = this.context;
        send('RESULT ' + name +
             ' x1=' + c.x1 + ' x2=' + c.x2 +
             ' x3=' + c.x3 + ' x4=' + c.x4 +
             ' x5=' + c.x5);
      },
      onLeave: function () { resultDepth--; }
    });
  }

  // PM_LayerAllResult result constructors/initialisers.
  hookResult(0x1361220, 'initHulao');
  hookResult(0x1361678, 'createHulao');
  hookResult(0x1361760, 'initWithReward');
  hookResult(0x1361dd0, 'createWithReward');

  // Labels set while a result initialiser is running: the string and the caller.
  Interceptor.attach(base.add(0x1f4ab28), {
    onEnter: function (args) {
      if (resultDepth <= 0) return;
      var s = args[1];
      if (s.isNull()) return;
      try {
        var t = s.readUtf8String();
        if (!t || t.length > 48) return;
        send('SET [' + t + '] in ' + resultName);
        var bt = Thread.backtrace(this.context, Backtracer.ACCURATE);
        for (var i = 0; i < bt.length && i < 8; i++) send('  #' + i + ' ' + bt[i]);
      } catch (e) {}
    }
  });

  var sd = new NativeFunction(base.add(0x1f35100), 'pointer', []);
  var kids = new NativeFunction(base.add(0x1f29940), 'pointer', ['pointer']);
  var cnt = new NativeFunction(base.add(0x1f3311c), 'int', ['pointer']);
  var at = new NativeFunction(base.add(0x1f3313c), 'pointer', ['pointer', 'uint']);
  var gs = new NativeFunction(base.add(0x1f48c34), 'pointer', ['pointer']);
  var fight = new NativeFunction(base.add(0x1de7158), 'void', ['pointer']);

  function cname(p) {
    try {
      return p.readPointer().sub(8).readPointer().add(8).readPointer().readUtf8String();
    } catch (e) { return '?'; }
  }

  function dumpLabels() {
    var out = [];
    (function walk(n, d) {
      if (d > 10 || n.isNull()) return;
      if (cname(n).indexOf('CCLabelTTF') >= 0) {
        try {
          var s = gs(n);
          if (!s.isNull()) {
            var t = s.readUtf8String();
            if (t) out.push(t);
          }
        } catch (e) {}
      }
      var k = kids(n);
      if (k.isNull()) return;
      var c = cnt(k);
      for (var i = 0; i < c; i++) walk(at(k, i), d + 1);
    })(sd().add(0xb0).readPointer(), 0);
    send('LABELS ' + JSON.stringify(out));
  }

  var target = null;
  (function walk(n, d) {
    if (d > 10 || n.isNull() || target !== null) return;
    if (cname(n).indexOf('TK_NodeNanMan') >= 0) { target = n; return; }
    var k = kids(n);
    if (k.isNull()) return;
    var c = cnt(k);
    for (var i = 0; i < c; i++) walk(at(k, i), d + 1);
  })(sd().add(0xb0).readPointer(), 0);
  send('node=' + target);

  if (target !== null) {
    var frames = 0, done = false;
    Interceptor.attach(base.add(0x1f36748), {
      onEnter: function () {
        frames++;
        if (frames === 3 && !done) {
          done = true;
          try { fight(target); send('fight sent'); } catch (e) { send('ERR ' + e); }
        }
      }
    });
  }

  setTimeout(dumpLabels, 9000);
  setTimeout(function () { send('done'); }, 16000);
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
    time.sleep(18)
    os._exit(0)


if __name__ == '__main__':
    sys.exit(main())
