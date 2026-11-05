"""Force one onResetWnd from the GL thread after flipping the state byte.

The world-boss panel renders once, when TK_NodeNanMan is created, and nothing
re-runs onResetWnd when sc_nanm_open only updates fields. This tool proves the
state->UI mapping without patching the client: it hooks the countdown tick
(which the scheduler calls on the GL thread, i.e. not the Frida thread), sets
nanm->data+0x32 to the requested state and calls onResetWnd once.

Usage:  open the panel first, then
  ~/pkq-venv/bin/python -u tools/frida_nanm_redraw.py [state]
"""
import subprocess
import sys
import time

import frida

PACKAGE = 'net.crimoon.pm.quickgame'

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
const kTick = base.add(0x1de7cd8);       // TK_NodeNanMan::tickCountToStart(float)
const kReset = base.add(0x1de7fa0);      // TK_NodeNanMan::onResetWnd()
const onReset = new NativeFunction(kReset, 'void', ['pointer']);
const newState = STATE;

let done = false;
Interceptor.attach(kTick, {
  // Runs on the GL thread inside CCDirector::drawScene.
  onEnter: function (args) {
    if (done) return;
    done = true;
    const self = args[0];
    try {
      const data = self.add(0x298).readPointer();
      const before = data.add(0x32).readU8();
      data.add(0x32).writeU8(newState);
      send('tick self=' + self + ' state ' + before + ' -> ' + newState +
           ' calling onResetWnd');
      onReset(self);
      send('onResetWnd returned');
    } catch (e) {
      send('failed: ' + e);
    }
  },
});
send('armed');
"""


def main():
    state = int(sys.argv[1]) if len(sys.argv) > 1 else 3
    dev = frida.get_usb_device(timeout=15)
    pid = subprocess.run(['adb', 'shell', 'pidof', PACKAGE], capture_output=True,
                         text=True, timeout=30).stdout.strip()
    if not pid:
        print('no pid')
        return 1
    session = dev.attach(int(pid.split()[0]))
    script = session.create_script(SCRIPT.replace('STATE', str(state)))
    script.on('message', lambda m, _d: print(m.get('payload', m), flush=True))
    script.load()
    time.sleep(8)
    return 0


if __name__ == '__main__':
    sys.exit(main())
