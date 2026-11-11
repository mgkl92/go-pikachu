"""Ask the running client for the 图鉴 data and dump what it parsed.

Why: PM_LayerPokedex (the 图鉴 window) is only reachable from PM_LayerCampaign's
spirit nodes in this build - the 主城 entry PM_NodeGerHandBookEntry opens the
different 宝典 window (PM_GerHandBookManager / cs_gerBook_*). So the panel itself
cannot be opened by tapping; this tool calls the two requests the panel sends
(PM_PokedexManager::cs_gather_manual_info @0x1b8e6fc and
cs_gather_manual_info_for_tag @0x1b8dfc0), waits for the replies to be parsed,
and reads the manager's own fields back:

  +0x18 + 8*(tag-1)  GatherData* (tag, manual list @+0x20, collect list @+0x28)
  +0x40..+0x43       the four 图鉴宝箱 claim flags
  +0x78              the global p_collect_unit list (getTotalCollecList)

p_collect_unit::create @0x1b8de7c reads u32 taskID, u32 finish, u8 state,
u8 type, u8 tag; p_ger_manual_unit::create @0x1b8ddec reads u32 gerTypeID,
u8 gerManual, u8 tag. A green run proves the client accepted the server's frame
(wrong lengths would leave the arrays short or throw), which is all slice 1 can
show while the window has no reachable entry.

Usage: client parked in 主城, then
  ~/pkq-venv/bin/python -u tools/frida_pokedex_state.py
"""
import subprocess
import time

import frida

PACKAGE = 'net.crimoon.pm.quickgame'

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
const getInstance = new NativeFunction(base.add(0x1b8fb38), 'pointer', []);
const askAll = new NativeFunction(base.add(0x1b8e6fc), 'void', ['pointer']);
const askTag = new NativeFunction(base.add(0x1b8dfc0), 'void', ['pointer', 'uint8']);
const cnt = new NativeFunction(base.add(0x1f3311c), 'int', ['pointer']);
const at = new NativeFunction(base.add(0x1f3313c), 'pointer', ['pointer', 'uint']);

const m = getInstance();
send('manager=' + m);
askAll(m);
for (let t = 1; t <= 5; t++) askTag(m, t);

setTimeout(function () {
  const mgr = getInstance();
  const total = mgr.add(0x78).readPointer();
  if (total.isNull()) { send('global list is null'); return; }
  let line = 'global n=' + cnt(total);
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
  send('flags=' + flags);

  for (let t = 1; t <= 5; t++) {
    const gd = mgr.add(0x18 + 8 * (t - 1)).readPointer();
    if (gd.isNull()) { send('tag' + t + '=null'); continue; }
    const manual = gd.add(0x20).readPointer();
    const coll = gd.add(0x28).readPointer();
    const mn = cnt(manual);
    let mask = -1;
    for (let i = 0; i < mn; i++) {
      const e = at(manual, i);
      if (e.add(0x18).readU32() === 5020) mask = e.add(0x1c).readU8();
    }
    send('tag' + t + ' tag=' + gd.add(0x18).readU8() +
         ' manual=' + mn + ' collect=' + cnt(coll) + ' mask5020=' + mask);
  }
}, 2000);
"""


def main() -> int:
    pid = subprocess.run(['adb', 'shell', 'pidof', PACKAGE],
                         capture_output=True, text=True).stdout.strip()
    if not pid:
        print('app is not running')
        return 1
    device = frida.get_usb_device(timeout=10)
    session = device.attach(int(pid.split()[0]))
    payloads = []
    script = session.create_script(SCRIPT)
    script.on('message', lambda message, _data: payloads.append(
        message.get('payload') or message))
    script.load()
    for _ in range(100):
        if len(payloads) >= 8:
            break
        time.sleep(0.05)
    for line in payloads:
        print(line)
    session.detach()
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
