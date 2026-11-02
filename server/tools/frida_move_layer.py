"""Read/write probe: is the login panel merely positioned off-screen?

Walks the running scene, reports every node whose y lies outside the scene height,
then calls CCNode::setPositionY to bring those nodes back into view. Used to test
the hypothesis that TK_LayerFirstLogin exists but never got its slide-in action.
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
  var sharedDirector = new NativeFunction(base.add(0x1f35100), 'pointer', []);
  var getChildren = new NativeFunction(base.add(0x1f29940), 'pointer', ['pointer']);
  var count = new NativeFunction(base.add(0x1f3311c), 'int', ['pointer']);
  var at = new NativeFunction(base.add(0x1f3313c), 'pointer',
                              ['pointer', 'uint']);
  var getPos = new NativeFunction(base.add(0x1f29938), 'pointer', ['pointer']);
  var setY = new NativeFunction(base.add(0x1f2b4e8), 'void',
                                ['pointer', 'float']);
  var getTag = new NativeFunction(base.add(0x1f29a0c), 'int', ['pointer']);

  var scene = sharedDirector().add(0xb0).readPointer();
  var moved = 0;
  function walk(node, depth) {
    if (depth > 6) return;
    var p = getPos(node);
    var y = p.add(4).readFloat();
    if (y > 1300 || y < -400) {
      send('offscreen y=' + y.toFixed(1) + ' tag=' + getTag(node) +
           ' depth=' + depth + ' -> setPositionY(0)');
      setY(node, 0.0);
      moved++;
    }
    var kids = getChildren(node);
    if (kids.isNull()) return;
    var n = count(kids);
    for (var i = 0; i < n; i++) walk(at(kids, i), depth + 1);
  }
  walk(scene, 0);
  send('moved=' + moved);
}
'''


def main():
    signal.signal(signal.SIGALRM, lambda *_: (print('HARD-TIMEOUT'),
                                              sys.stdout.flush(), os._exit(0)))
    signal.alarm(60)
    dev = frida.get_usb_device(timeout=15)
    out = subprocess.run(['adb', 'shell', 'pidof', PKG], capture_output=True,
                         text=True, timeout=30).stdout.strip()
    if not out:
        print('no pid', flush=True)
        return 1
    session = dev.attach(int(out.split()[0]))
    script = session.create_script(JS)
    script.on('message', lambda m, _d: print(' ', m.get('payload', m),
                                             flush=True))
    script.load()
    time.sleep(6)
    print('done', flush=True)
    os._exit(0)


if __name__ == '__main__':
    sys.exit(main())
