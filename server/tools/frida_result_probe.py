"""Find where PM_LayerAllResult gets the damage/round numbers.

The world boss result does not go through initWithReward: a probe on that
function never fired. The candidates are initHulao/createHulao (the 南蛮/虎牢
result path) and the generic initWithReward/createWithReward. This script hooks
all four and prints their raw argument registers, records every
CCLabelTTF::setString call made while one of them is on the stack, then dumps
the labels of the running scene.

Run it after reaching the world boss panel (see HANDOFF_M6 section 3). It also
finds TK_NodeNanMan and calls cs_nanm_fight on the render thread, so the result
is created while the hooks are active.

Signature notes (arm64, static factory):
  createHulao(int a1, int a2, char a3, long a4, signed char a5)
    a1 -> TK_NodeItem(20007).setNum      a2 -> TK_NodeItem(20006).setNum
    a3 -> 1 = "win" animation, else "lose"
    a4 -> the "造成伤害: %s" number
  initHulao(this, int, int, char, long, signed char)
The earlier version of this script used Thread.backtrace() inside the setString
hook; on this build the walk dereferenced a bad frame and killed the process, so
the backtrace is gone.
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
             ' x0=' + c.x0 + ' x1=' + c.x1 +
             ' x2=' + c.x2 + ' x3=' + c.x3 +
             ' x4=' + c.x4 + ' x5=' + c.x5);
      },
      onLeave: function () { resultDepth--; }
    });
  }

  // PM_LayerAllResult result constructors/initialisers.
  hookResult(0x1361220, 'initHulao');
  hookResult(0x1361678, 'createHulao');
  hookResult(0x1361760, 'initWithReward');
  hookResult(0x1361dd0, 'createWithReward');

  // Labels set while a result initialiser is running.
  Interceptor.attach(base.add(0x1f4ab28), {
    onEnter: function (args) {
      if (resultDepth <= 0) return;
      try {
        var s = args[1];
        if (s.isNull() || Process.findRangeByAddress(s) === null) return;
        var t = s.readUtf8String();
        if (!t || t.length > 48) return;
        send('SET [' + t + '] in ' + resultName);
      } catch (e) {}
    }
  });

  var sd = new NativeFunction(base.add(0x1f35100), 'pointer', []);
  var kids = new NativeFunction(base.add(0x1f29940), 'pointer', ['pointer']);
  var cnt = new NativeFunction(base.add(0x1f3311c), 'int', ['pointer']);
  var at = new NativeFunction(base.add(0x1f3313c), 'pointer', ['pointer', 'uint']);
  var gs = new NativeFunction(base.add(0x1f48c34), 'pointer', ['pointer']);
  var fight = new NativeFunction(base.add(0x1de7158), 'void', ['pointer']);

  function readable(p) {
    try {
      return !p.isNull() && Process.findRangeByAddress(p) !== null;
    } catch (e) { return false; }
  }

  function cname(p) {
    try {
      if (!readable(p)) return '?';
      var v = p.readPointer();
      if (!readable(v)) return '?';
      var meta = v.sub(8).readPointer();
      if (!readable(meta)) return '?';
      var name = meta.add(8).readPointer();
      if (!readable(name)) return '?';
      return name.readUtf8String() || '?';
    } catch (e) { return '?'; }
  }

  function children(n) {
    try {
      var k = kids(n);
      return readable(k) ? k : null;
    } catch (e) { return null; }
  }

  function dumpLabels() {
    var out = [];
    try {
      (function walk(n, d) {
        if (d > 10 || !readable(n)) return;
        if (cname(n).indexOf('CCLabelTTF') >= 0) {
          try {
            var s = gs(n);
            if (readable(s)) {
              var t = s.readUtf8String();
              if (t) out.push(t);
            }
          } catch (e) {}
        }
        var k = children(n);
        if (k === null) return;
        var c = cnt(k);
        for (var i = 0; i < c; i++) {
          var child = null;
          try { child = at(k, i); } catch (e) { continue; }
          walk(child, d + 1);
        }
      })(sd().add(0xb0).readPointer(), 0);
    } catch (e) { send('DUMP-ERR ' + e); }
    send('LABELS ' + JSON.stringify(out));
  }

  var target = null;
  try {
    (function walk(n, d) {
      if (d > 10 || !readable(n) || target !== null) return;
      if (cname(n).indexOf('TK_NodeNanMan') >= 0) { target = n; return; }
      var k = children(n);
      if (k === null) return;
      var c = cnt(k);
      for (var i = 0; i < c; i++) {
        var child = null;
        try { child = at(k, i); } catch (e) { continue; }
        walk(child, d + 1);
      }
    })(sd().add(0xb0).readPointer(), 0);
  } catch (e) { send('FIND-ERR ' + e); }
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

  setTimeout(dumpLabels, 8000);
  setTimeout(function () { send('done'); }, 12000);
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
    time.sleep(13)
    os._exit(0)


if __name__ == '__main__':
    sys.exit(main())
