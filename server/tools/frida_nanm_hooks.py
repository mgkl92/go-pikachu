"""Watch the world-boss node's lifecycle hooks while the panel is opened.

The panel never redraws after sc_nanm_open only updates fields, so this tool
answers the next question: does a *fresh* TK_NodeNanMan ever run onResetWnd?
It hooks init / onEnter / onResetWnd / onServerMsgRecv and prints the state byte
that onResetWnd would branch on, plus a timestamp so the log can be matched with
the taps that caused each call.

Usage:  ~/pkq-venv/bin/python -u tools/frida_nanm_hooks.py [seconds]
Then leave the trial layer and open the world-boss panel again.
"""
import subprocess
import sys
import time

import frida

PACKAGE = 'net.crimoon.pm.quickgame'

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
const kInit = base.add(0x1de769c);
const kEnter = base.add(0x1de5510);
const kReset = base.add(0x1de7fa0);
const kRecv = base.add(0x1de99f0);
const kOpen = base.add(0x1c693d0);       // TK_EventManager::sc_nanm_open
const kInitState = base.add(0x1c6967c);  // TK_EventManager::sc_nanm_init_state (0x3073)
const kHpSync = base.add(0x1c6a2b8);     // TK_EventManager::sc_nanm_hp_sync (0x3084)
const kCurInfo = base.add(0x1de6184);

function cls(p) {
  try {
    const v = p.readPointer();
    const t = v.sub(8).readPointer();
    return t.add(8).readPointer().readCString();
  } catch (e) { return '?'; }
}

// The nanm node keeps the state object at +0x298; the state byte is its +0x32.
function stateOf(self) {
  try {
    const d = self.add(0x298).readPointer();
    if (d.isNull()) return 'data=null';
    return 'state=' + d.add(0x32).readU8() + ' boss=' + d.add(0x34).readU32() +
           ' hp=' + d.add(0x40).readU64() + ' end=' + d.add(0x6c).readU32();
  } catch (e) { return 'state=?'; }
}

function hook(addr, name, extra) {
  Interceptor.attach(addr, {
    onEnter: function (args) {
      this.t0 = Date.now();
      send('[' + ((Date.now() % 100000) / 1000).toFixed(3) + '] ' + name +
           ' self=' + args[0] + ' ' + (extra ? extra.call(this, args) : ''));
    },
    onLeave: function () {
      send('    ' + name + ' leave ' + (Date.now() - this.t0) + 'ms');
    },
  });
}

hook(kInit, 'TK_NodeNanMan::init', function (a) { return stateOf(a[0]); });
hook(kEnter, 'TK_NodeNanMan::onEnter', function (a) { return stateOf(a[0]); });
hook(kReset, 'TK_NodeNanMan::onResetWnd', function (a) { return stateOf(a[0]); });
hook(kRecv, 'TK_NodeNanMan::onServerMsgRecv',
     function (a) { return 'buf=' + a[1]; });
hook(kCurInfo, 'sc_nanm_cur_info', function (a) { return 'buf=' + a[1]; });
// sc_nanm_open lives on TK_EventManager and only stores fields.
Interceptor.attach(kOpen, {
  onEnter: function () {
    send('[' + ((Date.now() % 100000) / 1000).toFixed(3) + '] TK_EventManager::sc_nanm_open');
  },
});
// 0x3073 / 0x3084: both write +0x50 (HP bar) and +0x58 (累计伤害) on the data
// object at [manager+0x18] objectAtIndex:2. Logging the call is enough to tell
// "the frame was routed" from "the frame was dropped".
for (const [addr, name] of [[kInitState, 'sc_nanm_init_state'],
                            [kHpSync, 'sc_nanm_hp_sync']]) {
  Interceptor.attach(addr, {
    onEnter: function (args) {
      send('[' + ((Date.now() % 100000) / 1000).toFixed(3) + '] TK_EventManager::' + name +
           ' buf=' + args[1]);
    },
  });
}
send('armed');
"""


def main():
    seconds = int(sys.argv[1]) if len(sys.argv) > 1 else 120
    dev = frida.get_usb_device(timeout=15)
    pid = subprocess.run(['adb', 'shell', 'pidof', PACKAGE], capture_output=True,
                         text=True, timeout=30).stdout.strip()
    if not pid:
        print('no pid')
        return 1
    session = dev.attach(int(pid.split()[0]))
    script = session.create_script(SCRIPT)
    script.on('message', lambda m, _d: print(m.get('payload', m), flush=True))
    script.load()
    time.sleep(seconds)
    return 0


if __name__ == '__main__':
    sys.exit(main())
