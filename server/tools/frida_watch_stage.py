"""Watch the TK_SceneLoading stage field and report every change.

`TK_SceneLoading::initData` writes this field once (measured value 1) and `tick` returns
early while it is <= 17, so the loading state machine only runs once something else
raises it. This probe reports when the value changes and what it changed to, so it can
be correlated with the server log to name the reply responsible.

Hook onServerMsgRecv as well to print each incoming cmd, which lines up the change with
the message that caused it.
"""
import os
import signal
import subprocess
import sys
import time

import frida

PKG = 'net.crimoon.pm.quickgame'
STAGE_OFFSET = 0x188

JS = r'''
var base = null;
for (var i = 0; i < 300 && base === null; i++) {
  var m = Process.findModuleByName('libgame.so');
  if (m) base = m.base; else Thread.sleep(0.1);
}
if (base === null) { send('NO-MODULE'); } else {
  var last = null, frames = 0, replies = 0;

  // Any reply that changes the stage field is the one to chase, so timestamp each
  // incoming message to make the correlation obvious in the log.
  Interceptor.attach(base.add(0x1e4abdc), {
    onEnter: function () { replies++; send('reply #' + replies); }
  });

  Interceptor.attach(base.add(0x1e49a60), {
    onEnter: function () {
      frames++;
      try {
        var v = this.context.x0.add(0x188).readS32();
        if (last === null) { last = v; send('stage initial=' + v); }
        else if (v !== last) { send('stage ' + last + ' -> ' + v + ' at frame ' + frames); last = v; }
      } catch (e) {}
    }
  });

  setTimeout(function () { send('frames=' + frames + ' replies=' + replies); }, 10000);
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
    time.sleep(14)
    os._exit(0)


if __name__ == '__main__':
    sys.exit(main())
