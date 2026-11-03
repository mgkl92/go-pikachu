"""Dump the world-boss panel state and which CCBI parts onResetWnd shows.

Usage: reach the world boss panel, then
  ~/pkq-venv/bin/python -u tools/frida_nanm_state.py

It reads [[nanm+0x298]+0x32] (the sc_nanm_open state byte), the parsed fields,
TK_RoleData+0xbc and the visibility of the members that onResetWnd toggles.
Do not call onResetWnd from the Frida thread: it touches the UI and needs the
GL thread, so the tool is read-only.
"""
import subprocess
import sys
import time

import frida

PACKAGE = 'net.crimoon.pm.quickgame'

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
const sd = new NativeFunction(base.add(0x1f35100), 'pointer', []);
const kids = new NativeFunction(base.add(0x1f29940), 'pointer', ['pointer']);
const cnt = new NativeFunction(base.add(0x1f3311c), 'int', ['pointer']);
const at = new NativeFunction(base.add(0x1f3313c), 'pointer', ['pointer', 'uint']);
const vis = new NativeFunction(base.add(0x1f299a0), 'bool', ['pointer']);
const roleGet = new NativeFunction(base.add(0x1e38014), 'pointer', []);

function cls(o) {
  try {
    const v = o.readPointer();
    const t = v.sub(8).readPointer();
    return t.add(8).readPointer().readCString();
  } catch (e) { return '?'; }
}

let nanm = null;
(function walk(n, d) {
  if (d > 10 || n.isNull() || nanm) return;
  if (cls(n).indexOf('TK_NodeNanMan') >= 0) { nanm = n; return; }
  let k = null;
  try { k = kids(n); } catch (e) {}
  if (!k || k.isNull()) return;
  const c = cnt(k);
  for (let i = 0; i < c; i++) { try { walk(at(k, i), d + 1); } catch (e) {} }
})(sd().add(0xb0).readPointer(), 0);

if (!nanm) {
  send('no nanm (open the world boss panel first)');
} else {
  const data = nanm.add(0x298).readPointer();
  send('nanm=' + nanm + ' data=' + data +
       ' state=' + data.add(0x32).readU8() +
       ' boss=' + data.add(0x34).readU32() +
       ' hp=' + data.add(0x40).readU64() +
       ' lv=' + data.add(0x48).readU16() +
       ' b4a=' + data.add(0x4a).readU8() +
       ' pct=' + data.add(0x4c).readU16() +
       ' b4e=' + data.add(0x4e).readU16() +
       ' end=' + data.add(0x6c).readU32() +
       ' b70=' + data.add(0x70).readU8());
  send('role+0xbc=' + roleGet().add(0xbc).readU8());
  const offs = [0x1f8, 0x200, 0x208, 0x220, 0x228, 0x230, 0x238, 0x258, 0x278,
                0x2b8, 0x2c0, 0x2c8, 0x2d0, 0x328, 0x368, 0x370, 0x380, 0x388,
                0x390, 0x398, 0x3a8, 0x3c8, 0x3d0];
  const out = [];
  for (const o of offs) {
    let p = null;
    try { p = nanm.add(o).readPointer(); } catch (e) {}
    if (p && !p.isNull()) {
      let v = false;
      try { v = vis(p); } catch (e) {}
      out.push('+0x' + o.toString(16) + ' vis=' + (v ? 1 : 0) + ' ' + cls(p));
    }
  }
  send(out.join('\n'));
}
send('done');
"""


def main():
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
    time.sleep(4)
    return 0


if __name__ == '__main__':
    sys.exit(main())
