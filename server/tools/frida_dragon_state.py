"""Read back what the running client parsed out of the 龙穴 frames.

`TK_SceneLoading::initDataOnFrame` sends both 龙穴 commands on every scene load
(it is one of the four callers of `cs_carlos_relic_info` / `_war_base_info`, next
to the three `onDragonClick` entries), so a freshly loaded client already holds a
parsed `PM_DragonManager`. This tool does not trust that copy: it re-sends both
requests through the manager's own senders and then reads the fields the two
parsers wrote.

  1. `PM_DragonManager::cs_carlos_relic_info` (0x1368228) - the reply lands in
     manager+0x1a0..+0x1dc (see `sc_carlos_relic_info @0x13699d0`);
  2. `cs_carlos_relic_war_base_info` (0x13682e8) - `sc_carlos_relic_war_base_info
     @0x136c970` fills the same object plus the island / ranking maps, and the
     only reliable way to count those from outside is to count the row
     constructors, so `PM_Dragon_island::create` (0x136934c),
     `PM_Dragon_Role::create` (0x1369934) and `PM_Carlos_Player::create`
     (0x14134a0) are hooked while the reply is being parsed;
  3. read the scalars back: canBattleTime (+0x1b0), planeLevel (+0x1b2),
     buyNeedGold (+0x1a8), buyLeft (+0x1ac), endTime (+0x18c), isSign (+0x1a0),
     isInWar (+0x1a3), attack (+0x1d2), damage (+0x1d4), punishState (+0x1d9),
     punishTime (+0x1dc) and the three PM_DragonReward rows at +0x1b8.

Every NativeFunction call has to run on the GL thread (Frida's own thread faults
inside cocos): the sends happen on the first `CCDirector::drawScene` tick and the
read-back ~1.5 s later.

Usage: client parked in 主城, then
  ~/pkq-venv/bin/python -u tools/frida_dragon_state.py
"""
import subprocess
import time

import frida

PACKAGE = 'net.crimoon.pm.quickgame'

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
// Ghidra vaddr - 0x100000 = offset from the module base (see HANDOFF_NEXT §3).
const drawScene = base.add(0x1f36748);
const getInstance = new NativeFunction(base.add(0x136bd88 - 0x100000), 'pointer', []);
const askInfo = new NativeFunction(base.add(0x1368228 - 0x100000), 'void', ['pointer']);
const askWar = new NativeFunction(base.add(0x13682e8 - 0x100000), 'void', ['pointer']);
// CCArray::count, runtime offset (no -0x100000), same one the 宝典 probe uses.
const cnt = new NativeFunction(base.add(0x1f3311c), 'int', ['pointer']);

// Row constructors, counted while the war reply is parsed.
const rows = {island: 0, role: 0, craft: 0};
for (const [name, off] of [['island', 0x136934c], ['role', 0x1369934],
                           ['craft', 0x14134a0]]) {
  Interceptor.attach(base.add(off - 0x100000), {onEnter() { rows[name] += 1; }});
}

let ticks = 0;
Interceptor.attach(drawScene, {
  onEnter() {
    ticks += 1;
    if (ticks === 1) {
      try {
        const mgr = getInstance();
        send('manager=' + mgr);
        askInfo(mgr);
        askWar(mgr);
      } catch (e) {
        send('send failed: ' + e);
      }
      return;
    }
    if (ticks !== 90) return;  // ~1.5 s later, both replies are parsed
    Interceptor.detachAll();
    try {
      const mgr = getInstance();
      const boxes = mgr.add(0x1b8).readPointer();
      send('boxes=' + (boxes.isNull() ? 'null' : cnt(boxes)));
      send('rows island=' + rows.island + ' role=' + rows.role +
           ' craft=' + rows.craft);
      send('canBattleTime=' + mgr.add(0x1b0).readU16() +
           ' planeLevel=' + mgr.add(0x1b2).readU16() +
           ' buyNeedGold=' + mgr.add(0x1a8).readU32() +
           ' buyLeft=' + mgr.add(0x1ac).readU32());
      send('isSign=' + mgr.add(0x1a0).readU8() +
           ' isInWar=' + mgr.add(0x1a3).readU8() +
           ' endTime=' + mgr.add(0x18c).readU32() +
           ' bigBossLong=' + mgr.add(0x188).readU32());
      send('attack=' + mgr.add(0x1d2).readU16() +
           ' damage=' + mgr.add(0x1d4).readU16() +
           ' punishState=' + mgr.add(0x1d9).readU8() +
           ' punishTime=' + mgr.add(0x1dc).readU32());
    } catch (e) {
      send('read failed: ' + e);
    }
  }
});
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
    for _ in range(200):
        if len(payloads) >= 5:
            break
        time.sleep(0.05)
    for line in payloads:
        print(line)
    session.detach()
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
