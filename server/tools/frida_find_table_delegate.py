"""Locate the CCTableView delegate inside TK_SceneServerList.

The server row is a table cell, so entering the game means calling the delegate's
tableCellTouched(table, cell). The delegate is a plain member pointer, so scan the
table view's header for a pointer whose target has RTTI -- the class name tells us
which member it is.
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
if (base === null) { send('NO-MODULE'); } else {
  var sd = new NativeFunction(base.add(0x1f35100), 'pointer', []);
  var kids = new NativeFunction(base.add(0x1f29940), 'pointer', ['pointer']);
  var cnt = new NativeFunction(base.add(0x1f3311c), 'int', ['pointer']);
  var at = new NativeFunction(base.add(0x1f3313c), 'pointer', ['pointer', 'uint']);
  function cname(p) {
    try {
      var ti = p.readPointer().sub(8).readPointer();
      return ti.add(8).readPointer().readUtf8String();
    } catch (e) { return null; }
  }
  function inModule(p) { return p.compare(base) >= 0 && p.compare(base.add(0x3000000)) < 0; }

  var table = null;
  (function walk(n, d) {
    if (d > 9 || table !== null) return;
    var nm = cname(n) || '';
    if (nm.indexOf('CCTableView') >= 0) { table = n; return; }
    var k = kids(n); if (k.isNull()) return;
    var c = cnt(k);
    for (var i = 0; i < c && table === null; i++) walk(at(k, i), d + 1);
  })(sd().add(0xb0).readPointer(), 0);

  if (table === null) { send('no CCTableView'); } else {
    send('table=' + table + ' class=' + cname(table));
    // The delegate sits somewhere in the object header; report every member that
    // resolves to an object with a usable RTTI name.
    var seen = [];
    for (var off = 0; off < 0x400; off += 8) {
      try {
        var v = table.add(off).readPointer();
        // Objects live on the heap, so test the target's vtable instead.
        if (!inModule(v.readPointer())) continue;
        var nm = cname(v);
        if (nm === null || nm === '?') continue;
        seen.push('+' + off.toString(16) + '=' + v + ' ' + nm);
      } catch (e) {}
    }
    send('members=' + seen.length);
    seen.slice(0, 20).forEach(function (s) { send('  ' + s); });
  }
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
    time.sleep(8)
    os._exit(0)


if __name__ == '__main__':
    sys.exit(main())
