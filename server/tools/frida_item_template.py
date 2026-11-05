"""Print every ItemManager::getItemTempleteByID lookup during login.

Use this to answer one question first: does the client's template map contain
the formation gem ids? Adding item 3105 to cs_item_bag made the client crash in
ItemManager::sendTheDataToArray (null template), so the next session needs to
see whether getItemTempleteByID(3105) returns a pointer at all.

Attach it *before* the login burst: start it while m5_launch.sh is waiting for
the SDK (about 100 s after the cold start), then let the loading scene install.
It also reports whether ItemManager::initItemTemplete ran, and how many
templates it inserted.

Usage:
  ~/pkq-venv/bin/python -u tools/frida_item_template.py            # all ids
  ~/pkq-venv/bin/python -u tools/frida_item_template.py 3105 32128 # filter
"""
import subprocess
import sys
import time

import frida

PACKAGE = 'net.crimoon.pm.quickgame'

JS = r"""
const base = Process.getModuleByName('libgame.so').base;
const getTpl = base.add(0x1c9b734);       // ItemManager::getItemTempleteByID(u16)
const initTpl = base.add(0x1ca0834);      // ItemManager::initItemTemplete()
const FILTER = WANT;

let inserted = 0;
Interceptor.attach(initTpl, {
  onEnter: function () { send('initItemTemplete enter'); },
  onLeave: function () { send('initItemTemplete leave'); }
});

Interceptor.attach(getTpl, {
  onEnter: function () {
    this.id = this.context.x1 & 0xffff;
  },
  onLeave: function () {
    const id = this.id;
    if (FILTER.length > 0 && FILTER.indexOf(id) < 0) return;
    inserted++;
    send('tpl(' + id + ') -> ' + this.returnValue);
  }
});
send('armed');
"""


def main():
    wanted = [int(a) for a in sys.argv[1:]] if len(sys.argv) > 1 else []
    dev = frida.get_usb_device(timeout=15)
    pid = subprocess.run(['adb', 'shell', 'pidof', PACKAGE], capture_output=True,
                         text=True, timeout=30).stdout.strip()
    if not pid:
        print('no pid: cold start the client first, then attach before login')
        return 1
    session = dev.attach(int(pid.split()[0]))
    script = session.create_script(JS.replace('WANT', repr(wanted)))
    script.on('message', lambda m, _d: print(m.get('payload', m), flush=True))
    script.load()
    time.sleep(120)
    return 0


if __name__ == '__main__':
    sys.exit(main())
