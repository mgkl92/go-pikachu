"""Dump what the 新签到 panel actually parsed out of 0x4207 (sc_dSign_info).

Usage: open 主城 → 签到, then
  ~/pkq-venv/bin/python -u tools/frida_dsign_state.py

Every field is read straight off PM_NewDailyRewardDataManager::getInstance()
(base + 0x1241ae0), so the offsets below are the parser's own setters
(sc_dSign_info @0x123e258, see M15_DSIGN.md §2.2):

  +0x18 BirthDay            +0x1c SevenConDays        +0x20 HistroySignTotal
  +0x24 TodaySignedMon      +0x28 LastMonSignDate     +0x30 HistroyMonthArray
  +0x38 SevenRewardArray    +0x40 MonthRewardArray    +0x48 ServerMonthRewardArray
  +0x50 DailyRewardArray    +0x58 CurrentMonth_DailyArray
  +0x60 DailyTodayCheck     +0x62 LeftDrawCount       +0x64 PoolLv
  +0x66 PoolLvUpLeftTimes   +0x68 RewardIndex         +0x6c ChipNum

PM_EveryMonthData rows are {u32 startTime, u32 signBitmap, u16 signedDays,
u8 monthRewardClaimed}. The reward arrays hold RewardTempleteValue objects:
u8 type (+0x18), u16 id (+0x1a), and the value/count pair the client formats
with `%lld` (+0x20).
"""
import subprocess
import sys

import frida

PACKAGE = 'net.crimoon.pm.quickgame'

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
const getInstance = new NativeFunction(base.add(0x1241ae0), 'pointer', []);
const cnt = new NativeFunction(base.add(0x1f3311c), 'int', ['pointer']);
const at = new NativeFunction(base.add(0x1f3313c), 'pointer', ['pointer', 'uint']);

function dumpArray(label, arr) {
  if (arr.isNull()) { send(label + ': null'); return; }
  const n = cnt(arr);
  let line = label + ': n=' + n;
  for (let i = 0; i < n && i < 12; i++) {
    const e = at(arr, i);
    if (e.isNull()) { line += ' [' + i + ']=null'; continue; }
    // RewardTempleteValue: +0x18 kind, +0x1a id, +0x20 value
    line += ' [' + i + ']{t=' + e.add(0x18).readU8() +
            ' id=' + e.add(0x1a).readU16() +
            ' v=' + e.add(0x20).readU64() + '}';
  }
  send(line);
}

const m = getInstance();
send('manager=' + m);
send('BirthDay=' + m.add(0x18).readU32() +
     ' SevenConDays=' + m.add(0x1c).readU32() +
     ' HistroySignTotal=' + m.add(0x20).readU32() +
     ' TodaySignedMon=' + m.add(0x24).readU8() +
     ' LastMonSignDate=' + m.add(0x28).readU32() +
     ' DailyTodayCheck=' + m.add(0x60).readU8() +
     ' LeftDrawCount=' + m.add(0x62).readU16() +
     ' PoolLv=' + m.add(0x64).readU16() +
     ' PoolLvUpLeftTimes=' + m.add(0x66).readU16() +
     ' RewardIndex=' + m.add(0x68).readU8() +
     ' ChipNum=' + m.add(0x6c).readU32());

const months = m.add(0x30).readPointer();
if (!months.isNull()) {
  const n = cnt(months);
  for (let i = 0; i < n && i < 12; i++) {
    const e = at(months, i);
    if (e.isNull()) continue;
    send('month[' + i + '] start=' + e.add(0x18).readU32() +
         ' bitmap=0x' + e.add(0x1c).readU32().toString(16) +
         ' signedDays=' + e.add(0x20).readU16() +
         ' claimed=' + e.add(0x22).readU8());
  }
}

dumpArray('SevenRewardArray(+0x38)', m.add(0x38).readPointer());
dumpArray('MonthRewardArray(+0x40)', m.add(0x40).readPointer());
dumpArray('ServerMonthRewardArray(+0x48)', m.add(0x48).readPointer());
"""


def main() -> int:
    out = subprocess.run(['adb', 'shell', 'pidof', PACKAGE],
                         capture_output=True, text=True)
    pid = out.stdout.strip().split()[0] if out.stdout.strip() else None
    if pid is None:
        print('app is not running')
        return 1
    device = frida.get_usb_device(timeout=10)
    session = device.attach(int(pid))
    done = []
    script = session.create_script(SCRIPT)
    script.on('message', lambda message, data: done.append(
        message.get('payload') or message))
    script.load()
    for _ in range(200):
        if done:
            break
        import time
        time.sleep(0.05)
    for line in done:
        print(line)
    session.detach()
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
