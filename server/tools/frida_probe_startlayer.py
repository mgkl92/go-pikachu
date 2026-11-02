"""Read-only: does PM_LayerStart::create() succeed, and which CheckOver arm runs?

Hooks the two CheckOver arms plus PM_LayerStart::create's return value. Kept short
(one launch, 50s window) so the run stays well under tool timeouts, and it writes
results as they arrive instead of only at the end.
"""
import subprocess
import sys
import time

import frida

PKG = 'net.crimoon.pm.quickgame'
ACT = 'com.crimoon.common.SplashActivity'

JS = r'''
var base = null;
for (var i = 0; i < 300 && base === null; i++) {
  var m = Process.findModuleByName('libgame.so');
  if (m) base = m.base; else Thread.sleep(0.1);
}
if (base === null) { send('NO-MODULE'); } else {
  Interceptor.attach(base.add(0x1576C6C), {
    onEnter: function (a) { send('CheckOver arm=PM_LayerStart'); }
  });
  Interceptor.attach(base.add(0x1576CA0), {
    onEnter: function (a) { send('CheckOver arm=EMPTY-SCENE'); }
  });
  Interceptor.attach(base.add(0x17FDAFC), {
    onLeave: function (r) { send('PM_LayerStart::create ret=' + r); }
  });
  Interceptor.attach(base.add(0x17FDB94), {
    onEnter: function (a) { send('PM_LayerStart::scene called'); }
  });
  send('hooks ok');
}
'''


def main():
    subprocess.run(['adb', 'shell', 'am', 'force-stop', PKG], timeout=60)
    subprocess.run(['adb', 'shell', 'logcat', '-c'], timeout=60)
    subprocess.run(['adb', 'shell', 'am', 'start', '-n', f'{PKG}/{ACT}'],
                   timeout=60, stdout=subprocess.DEVNULL)
    dev = frida.get_usb_device(timeout=15)
    session = None
    for _ in range(90):
        out = subprocess.run(['adb', 'shell', 'pidof', PKG], capture_output=True,
                             text=True, timeout=30).stdout.strip()
        if out:
            try:
                session = dev.attach(int(out.split()[0]))
                break
            except Exception:
                session = None
        time.sleep(0.5)
    if session is None:
        print('no pid', flush=True)
        return 1
    print('attached', flush=True)

    def on_msg(m, _d):
        print(' ', m.get('payload', m), flush=True)

    script = session.create_script(JS)
    script.on('message', on_msg)
    script.load()
    time.sleep(50)
    print('--- done ---', flush=True)
    try:
        session.detach()
    except Exception:
        pass
    return 0


if __name__ == '__main__':
    sys.exit(main())
