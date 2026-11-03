"""Trace where TK_SceneGame+0x5a0 (the createHulao damage argument) is written.

Hooks:
  TK_SceneGame::loadArmy       0x1e432c4  dump the p_fighter list fields
  TK_SceneGame::delayOver      0x1e46e28  print scene+0x5a0 right before the
                                          result layer is built
  PM_LayerAllResult::createHulao 0x1361678 print a1..a5
and finally calls TK_NodeNanMan::cs_nanm_fight so the battle starts while the
hooks are active.

Usage: reach the world boss panel, then
  ~/pkq-venv/bin/python -u tools/frida_damage_probe.py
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
  var sceneRef = null;
  function u64(p, off) { try { return p.add(off).readU64().toString(); } catch (e) { return '?'; } }
  function u32(p, off) { try { return p.add(off).readU32(); } catch (e) { return '?'; } }
  function u16(p, off) { try { return p.add(off).readU16(); } catch (e) { return '?'; } }
  function s8(p, off) { try { return p.add(off).readS8(); } catch (e) { return '?'; } }
  function u8(p, off) { try { return p.add(off).readU8(); } catch (e) { return '?'; } }
  function bytes(p, off, n) {
    try {
      var a = new Uint8Array(p.add(off).readByteArray(n));
      return Array.prototype.join.call(a, ',');
    } catch (e) { return '?'; }
  }

  Interceptor.attach(base.add(0x1e432c4), {
    onEnter: function () {
      var scene = this.context.x0;
      sceneRef = scene;
      var fight = null;
      try { fight = scene.add(0x4360).readPointer(); } catch (e) {}
      if (fight === null) { send('LOADARMY no sc_fight'); return; }
      var out = [];
      out.push('LOADARMY scene=' + scene + ' fight=' + fight +
               ' type=' + u32(fight, 0x1c) +
               ' win=' + u8(fight, 0x19) +
               ' flags=' + bytes(fight, 0x10, 6));
      var p = null;
      try { p = fight.readPointer(); } catch (e) {}
      var n = 0;
      while (p !== null && !p.isNull() && n < 24) {
        out.push('  f' + n +
                 ' uid=' + u64(p, 0) +
                 ' type=' + u16(p, 8) +
                 ' lv=' + s8(p, 0xc) +
                 ' f1=' + u64(p, 0x10) +
                 ' f2=' + u64(p, 0x18) +
                 ' f3=' + u64(p, 0x20) +
                 ' f4=' + u64(p, 0x28) +
                 ' pos=' + u32(p, 0x30) +
                 ' camp=' + u8(p, 0x38) +
                 ' harm=' + u32(p, 0x48) +
                 ' extra=' + u64(p, 0x40));
        try { p = p.add(0x58).readPointer(); } catch (e) { p = null; }
        n++;
      }
      send(out.join('\n'));
    },
    onLeave: function () {
      send('LOADARMY leave +5a0=' + u64(sceneRef, 0x5a0));
    }
  });

  Interceptor.attach(base.add(0x1e46e28), {
    onEnter: function () {
      var scene = this.context.x0;
      sceneRef = scene;
      var fight = null;
      try { fight = scene.add(0x4360).readPointer(); } catch (e) {}
      send('DELAYOVER scene=' + scene + ' +5a0=' + u64(scene, 0x5a0) +
           ' type=' + (fight === null ? '?' : u32(fight, 0x1c)) +
           ' win=' + (fight === null ? '?' : u8(fight, 0x19)));
    }
  });

  Interceptor.attach(base.add(0x1361678), {
    onEnter: function () {
      var c = this.context;
      send('CREATEHULAO a1=' + c.x0 + ' a2=' + c.x1 + ' a3=' + c.x2 +
           ' a4=' + c.x3 + ' a5=' + c.x4);
    }
  });

  var sd = new NativeFunction(base.add(0x1f35100), 'pointer', []);
  var kids = new NativeFunction(base.add(0x1f29940), 'pointer', ['pointer']);
  var cnt = new NativeFunction(base.add(0x1f3311c), 'int', ['pointer']);
  var at = new NativeFunction(base.add(0x1f3313c), 'pointer', ['pointer', 'uint']);
  var fightFn = new NativeFunction(base.add(0x1de7158), 'void', ['pointer']);

  function readable(p) {
    try { return !p.isNull() && Process.findRangeByAddress(p) !== null; }
    catch (e) { return false; }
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

  var target = null;
  try {
    (function walk(n, d) {
      if (d > 10 || !readable(n) || target !== null) return;
      if (cname(n).indexOf('TK_NodeNanMan') >= 0) { target = n; return; }
      var k = kids(n);
      if (!readable(k)) return;
      var c = cnt(k);
      for (var i = 0; i < c; i++) {
        var child = null;
        try { child = at(k, i); } catch (e) { continue; }
        walk(child, d + 1);
      }
    })(sd().add(0xb0).readPointer(), 0);
  } catch (e) {}
  send('node=' + target);

  if (target !== null) {
    var frames = 0, done = false;
    Interceptor.attach(base.add(0x1f36748), {
      onEnter: function () {
        frames++;
        if (frames === 3 && !done) {
          done = true;
          try { fightFn(target); send('fight sent'); } catch (e) { send('ERR ' + e); }
        }
      }
    });
  }
  setTimeout(function () { send('done'); }, 12000);
  send('armed');
}
'''


def main():
    signal.signal(signal.SIGALRM, lambda *_: (print('HARD-TIMEOUT'),
                                              sys.stdout.flush(), os._exit(0)))
    signal.alarm(35)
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
