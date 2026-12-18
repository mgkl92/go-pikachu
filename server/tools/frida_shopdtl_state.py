"""Read PM_CallShopInterface's three PM_CallShopTemple refresh-time slots.

Read-only probe for M27 slice 2: cs_box_shopboxdtl (0x2EF4) -> sc_box_shopboxdtl
(0x2EF5) writes 3 cards x 3 mode timestamps through
PM_CallShopTemple::setShopRefreshTime at +0x44/+0x48/+0x4c. The old
PM_LayerCardBoxShop panel is not reachable from the current main city, so this
checks the live client state after the login-time 0x2EF4 exchange instead of
injecting a panel or a response.

Usage: ~/pkq-venv/bin/python -u tools/frida_shopdtl_state.py
"""
import os
import signal
import subprocess
import sys
import time

import frida

PACKAGE = 'net.crimoon.pm.quickgame'

JS = r"""
const base = Process.getModuleByName('libgame.so').base;
// Doc addresses minus 0x100000: PM_FunctionManager::getInstance @0x13b5370,
// PM_FunctionOperator::queryFunctionByType @0x13b6378.
const getInst = new NativeFunction(base.add(0x12b5370), 'pointer', []);
const query = new NativeFunction(base.add(0x12b6378), 'bool',
                                 ['pointer', 'int', 'pointer']);
const fnMgr = getInst();
const out = Memory.alloc(8);
out.writePointer(ptr(0));
const ok = query(fnMgr, 0x68, out);
const iface = out.readPointer();
const rows = [];
if (!iface.isNull()) {
  for (let i = 0; i < 3; ++i) {
    const tpl = iface.add(0x28 + i * 8).readPointer();
    if (tpl.isNull()) {
      rows.push(null);
      continue;
    }
    rows.push([
      tpl.add(0x44).readInt(),
      tpl.add(0x48).readInt(),
      tpl.add(0x4c).readInt(),
    ]);
  }
}
send({ok: ok, iface: iface.toString(), rows: rows});
"""


def main() -> int:
    signal.signal(signal.SIGALRM, lambda *_: (print('HARD-TIMEOUT'), os._exit(1)))
    signal.alarm(25)
    device = frida.get_usb_device(timeout=15)
    output = subprocess.run(
        ['adb', 'shell', 'pidof', PACKAGE],
        capture_output=True, text=True, timeout=20).stdout.strip()
    if not output:
        print('no pid: start the client first')
        return 1
    session = device.attach(int(output.split()[0]))
    script = session.create_script(JS)
    script.on('message', lambda msg, _: print(msg.get('payload', msg), flush=True))
    script.load()
    time.sleep(1.5)
    return 0


if __name__ == '__main__':
    sys.exit(main())
