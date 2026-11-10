"""Fire one of the 新签到 box commands from inside the running client.

Why: in this client build the panel's 7-day box and 喂养 button are covered by
other CCB nodes - `m_pMenuItemSevenDay` (+0x260) and `m_pFeedMenuItem` (+0x2c8)
sit behind the 抽奖 entry and the month box's 领取 (+0x2d8), so no tap reaches
them (offsets from PM_NewDailyRewardMainLayer::onAssignCCBMemberVariable
@0x1242e80, see M15_DSIGN.md §7). This tool calls the very functions the
buttons call, so the request, the server's reply and the client's own parser all
run for real.

Usage: open 主城 → 签到, then
  ~/pkq-venv/bin/python -u tools/frida_dsign_box.py --cmd seven   # 0x420C
  ~/pkq-venv/bin/python -u tools/frida_dsign_box.py --cmd feed    # 0x4210
"""
import argparse
import subprocess
import time

import frida

PACKAGE = 'net.crimoon.pm.quickgame'

# PM_NewDailyRewardDataManager::cs_dSign_get_sevenReward @0x123f390 (empty body,
# expects 0x420D) and cs_dSign_mark_mon @0x1240344 (empty body, expects 0x4211).
COMMANDS = {
    'seven': ('0x123f390', 'SevenConDays', 0x1c),
    'feed': ('0x1240344', 'ChipNum', 0x6c),
}

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
const getInstance = new NativeFunction(base.add(0x1241ae0), 'pointer', []);
const call = new NativeFunction(base.add(__ADDR__), 'int', []);
const m = getInstance();
send('field __FIELD__=' + m.add(__OFF__).readU32());
send('call returned ' + call());
"""


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument('--cmd', choices=sorted(COMMANDS), default='seven')
    args = parser.parse_args()
    addr, field, offset = COMMANDS[args.cmd]
    script_source = (SCRIPT.replace('__ADDR__', addr)
                           .replace('__FIELD__', field)
                           .replace('__OFF__', hex(offset)))
    pid = subprocess.run(['adb', 'shell', 'pidof', PACKAGE],
                         capture_output=True, text=True).stdout.strip()
    if not pid:
        print('app is not running')
        return 1
    device = frida.get_usb_device(timeout=10)
    session = device.attach(int(pid.split()[0]))
    payloads = []
    script = session.create_script(script_source)
    script.on('message', lambda message, _data: payloads.append(
        message.get('payload') or message))
    script.load()
    for _ in range(60):
        if len(payloads) >= 2:
            break
        time.sleep(0.05)
    for line in payloads:
        print(line)
    session.detach()
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
