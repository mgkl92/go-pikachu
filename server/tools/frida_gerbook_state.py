"""Ask the running client for the 宝典 data and dump what it parsed.

宝典 is the first window this server can be opened from the armchair-free way:
主城 底栏 `(241,1938)` is `PM_NodeGerHandBookEntry`, which really runs
`PM_GerHandBookInterface::create` (HANDOFF_NEXT.md §5), so the panel can also be
opened by tapping. This tool does what the panel's own buttons do, without the
UI, so the frame parse can be checked on its own:

  1. `PM_GerHandBookManager::cs_gerBook_task` (0x13ce7d4, empty body) - the 83
     collect rows land in the task array at manager+0xc8;
  2. `cs_gerBook_info(type, 1)` (0x13ce3a4) for the eight tab bytes
     2,3,4,5,6,7,0x47,0x48 - each reply fills that tab's own CCArray;
  3. read the arrays back: `getHaveGerArrayCount(i)` is the count of the
     PM_GerHandBookGerInfo array at manager+0xd8+8*i, i.e. slot 0..7 of the
     eight tabs, and the first rows of one tab are printed field by field
     (gerId +0x18, rank +0x1c, obtain time +0x20, source +0x24, red +0x26).

Every NativeFunction call has to happen on the GL thread (Frida's own thread
faults inside cocos), so the calls are made from a CCDirector::drawScene hook.

Usage: client parked in 主城, then
  ~/pkq-venv/bin/python -u tools/frida_gerbook_state.py [tab index 0..7]
"""
import subprocess
import sys
import time

import frida

PACKAGE = 'net.crimoon.pm.quickgame'

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
// Ghidra vaddr - 0x100000 = the offset from the module base (see HANDOFF).
const drawScene = base.add(0x2036748 - 0x100000);
const getInstance = new NativeFunction(base.add(0x13d17d4 - 0x100000), 'pointer', []);
const askInfo = new NativeFunction(base.add(0x13ce3a4 - 0x100000), 'void',
                                   ['pointer', 'uint8', 'uint8']);
const askTask = new NativeFunction(base.add(0x13ce7d4 - 0x100000), 'void', ['pointer']);
// cocos2d::CCArray::count / objectAtIndex: runtime offsets, no -0x100000.
const cnt = new NativeFunction(base.add(0x1f3311c), 'int', ['pointer']);
const at = new NativeFunction(base.add(0x1f3313c), 'pointer', ['pointer', 'uint']);
const TAB_TYPES = [2, 3, 4, 5, 6, 7, 0x47, 0x48];
const dumpTab = %TAB%;

let ticks = 0;
const hook = Interceptor.attach(drawScene, {
  onEnter(args) {
    ticks += 1;
    // Tick 1: send the nine requests. The replies are parsed on the socket
    // thread, so the read-back waits for a later frame (the hook keeps firing
    // ~60 times a second, and both the calls and the reads stay on the GL
    // thread -- Frida's own thread faults inside cocos).
    if (ticks === 1) {
      try {
        const mgr = getInstance();
        send('manager=' + mgr);
        askTask(mgr);
        for (let i = 0; i < TAB_TYPES.length; i++) askInfo(mgr, TAB_TYPES[i], 1);
      } catch (e) {
        send('call failed: ' + e);
      }
      return;
    }
    if (ticks !== 90) return;  // ~1.5 s later
    Interceptor.detachAll();
    try {
      const mgr = getInstance();
      const tasks = mgr.add(0xc8).readPointer();
      send('tasks=' + (tasks.isNull() ? 'null' : cnt(tasks)));
      for (let i = 0; i < TAB_TYPES.length; i++) {
        const arr = mgr.add(0xd8 + 8 * i).readPointer();
        const n = arr.isNull() ? -1 : cnt(arr);
        let line = 'tab' + (i + 1) + ' type=' + TAB_TYPES[i] + ' info=' + n;
        if (!arr.isNull() && n > 0) {
          const e = at(arr, 0);
          line += ' first{ger=' + e.add(0x18).readU32() +
                  ' rank=' + e.add(0x1c).readU16() +
                  ' time=' + e.add(0x20).readU32() +
                  ' source=' + e.add(0x24).readU16() +
                  ' red=' + e.add(0x26).readU8() + '}';
        }
        send(line);
      }
      const redBegin = mgr.add(0x78).readPointer();
      const redEnd = mgr.add(0x80).readPointer();
      send('redList=' + redEnd.sub(redBegin).toInt32() +
           ' firstEntry=' + mgr.add(0x140).readU8() +
           ' homeTip=' + mgr.add(0x148).readU8());
    } catch (e) {
      send('read failed: ' + e);
    }
  }
});
"""


def main() -> int:
    tab = int(sys.argv[1]) if len(sys.argv) > 1 else 2
    pid = subprocess.run(['adb', 'shell', 'pidof', PACKAGE],
                         capture_output=True, text=True).stdout.strip()
    if not pid:
        print('app is not running')
        return 1
    device = frida.get_usb_device(timeout=10)
    session = device.attach(int(pid.split()[0]))
    payloads = []
    script = session.create_script(SCRIPT.replace('%TAB%', str(tab)))
    script.on('message', lambda message, _data: payloads.append(
        message.get('payload') or message))
    script.load()
    for _ in range(200):
        if len(payloads) >= 12:
            break
        time.sleep(0.05)
    for line in payloads:
        print(line)
    session.detach()
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
