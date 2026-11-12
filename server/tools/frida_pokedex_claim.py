"""Claim one 图鉴宝箱 (0x2D5B) from inside the running client and read it back.

Why this shape: PM_LayerPokedex (the 图鉴 window) is only reachable from
PM_LayerCampaign's spirit nodes, so neither the box button nor its reply can be
driven by tapping (M17_POKEDEX.md §4.6). This tool does what the panel does:

  1. `PM_PokedexManager::cs_gather_manual_info` (0x1b8e6fc) +
     `cs_gather_manual_info_for_tag` 1..5 (0x1b8dfc0) - the two info requests,
     so the manager owns the box rows the panel would paint;
  2. `PM_PokedexManager::cs_gather_manual_collect_draw` (0x1b8e8c0, the body of
     the panel's 领取 button) with the box id given on the command line;
  3. read the manager back and show that the 0x2D57 sc_gather_manual_update push
     merged the box's new state into the per-tab list.

Field offsets (p_collect_unit: u32 taskID +0x18, u32 finish +0x1c, u8 state
+0x20, u8 type +0x21, u8 tag +0x22; GatherData: tag +0x18, manual +0x20,
collect +0x28; manager: slots at +0x18+8*(tag-1), global list +0x78) are the ones
tools/frida_pokedex_state.py already validated on device.

Every NativeFunction call has to happen on the GL thread (Frida's own thread
faults inside cocos), so the work is stepped from a CCDirector::drawScene hook.

Usage: client parked anywhere (主城 is enough), then
  ~/pkq-venv/bin/python -u tools/frida_pokedex_claim.py 1003
"""
import subprocess
import sys
import time

import frida

PACKAGE = 'net.crimoon.pm.quickgame'

SCRIPT = r"""
const boxId = %BOX_ID%;
const base = Process.getModuleByName('libgame.so').base;
// Ghidra vaddr - 0x100000 = the offset from the module base (see HANDOFF).
const drawScene = base.add(0x2036748 - 0x100000);
const getInstance = new NativeFunction(base.add(0x1c8fb38 - 0x100000), 'pointer', []);
const askAll = new NativeFunction(base.add(0x1c8e6fc - 0x100000), 'void', ['pointer']);
const askTag = new NativeFunction(base.add(0x1c8dfc0 - 0x100000), 'void', ['pointer', 'uint8']);
const claim = new NativeFunction(base.add(0x1c8e8c0 - 0x100000), 'void', ['pointer', 'uint']);
// CCArray::count / CCArray::dataForObject: already runtime offsets (the same
// pair tools/frida_pokedex_state.py uses), not Ghidra vaddrs.
const cnt = new NativeFunction(base.add(0x1f3311c), 'int', ['pointer']);
const at = new NativeFunction(base.add(0x1f3313c), 'pointer', ['pointer', 'uint']);

function dump(where) {
  const mgr = getInstance();
  const total = mgr.add(0x78).readPointer();
  let line = where + ' global n=' + cnt(total);
  const n = cnt(total);
  for (let i = 0; i < n && i < 4; i++) {
    const e = at(total, i);
    line += ' [' + i + ']{id=' + e.add(0x18).readU32() +
            ' finish=' + e.add(0x1c).readU32() +
            ' state=' + e.add(0x20).readU8() +
            ' type=' + e.add(0x21).readU8() +
            ' tag=' + e.add(0x22).readU8() + '}';
  }
  send(line);
  let flags = '';
  for (let i = 0; i < 4; i++) flags += mgr.add(0x40 + i).readU8();
  send(where + ' flags=' + flags);
  for (let t = 1; t <= 5; t++) {
    const gd = mgr.add(0x18 + 8 * (t - 1)).readPointer();
    if (gd.isNull()) { send(where + ' tag' + t + '=null'); continue; }
    const manual = gd.add(0x20).readPointer();
    const coll = gd.add(0x28).readPointer();
    let row = where + ' tag' + t + ' tag=' + gd.add(0x18).readU8() +
              ' manual=' + cnt(manual) + ' collect=' + cnt(coll);
    const m = cnt(coll);
    for (let i = 0; i < m && i < 4; i++) {
      const e = at(coll, i);
      row += ' {' + e.add(0x18).readU32() + ',' + e.add(0x1c).readU32() +
             ',s' + e.add(0x20).readU8() + ',t' + e.add(0x21).readU8() +
             ',g' + e.add(0x22).readU8() + '}';
    }
    send(row);
  }
}

// Time-stepped, not frame-stepped: this emulator renders slowly (swiftshader),
// so a frame budget would make the waits unpredictable.
let step = 0;
let t0 = Date.now();
Interceptor.attach(drawScene, {
  onEnter() {
    const now = Date.now();
    if (step === 0) {
      step = 1;
      t0 = now;
      const m = getInstance();
      askAll(m);
      for (let t = 1; t <= 5; t++) askTag(m, t);
      send('asked info for all five tabs');
      return;
    }
    if (step === 1 && now - t0 > 3000) {   // the info replies are parsed
      step = 2;
      t0 = now;
      dump('before');
      claim(getInstance(), boxId);
      send('fired cs_gather_manual_collect_draw(' + boxId + ')');
      return;
    }
    if (step === 2 && now - t0 > 6000) {   // reply + the 0x2D57 push arrived
      step = 3;
      dump('after');
      send('done');
    }
  }
});
"""


def main() -> int:
    box_id = int(sys.argv[1]) if len(sys.argv) > 1 else 1001
    pid = subprocess.run(['adb', 'shell', 'pidof', PACKAGE],
                         capture_output=True, text=True).stdout.strip()
    if not pid:
        print('app is not running')
        return 1
    device = frida.get_usb_device(timeout=10)
    session = device.attach(int(pid.split()[0]))
    payloads = []
    script = session.create_script(SCRIPT.replace('%BOX_ID%', str(box_id)))
    script.on('message', lambda message, _data: payloads.append(
        message.get('payload') or message))
    script.load()
    for _ in range(400):
        if any(isinstance(p, str) and p == 'done' for p in payloads):
            break
        time.sleep(0.05)
    for line in payloads:
        print(line)
    session.detach()
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
