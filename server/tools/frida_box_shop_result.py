#!/usr/bin/env python3
"""Feed the 扭蛋 result frame (0x2EE4) to the client's own handlers.

The server's cs_box_shop (0x2EE3) is still a zero stub, so the 购买1次 button
cannot produce a result list yet. This tool exercises the client side only:
it builds the exact 0x2EE4 reply layout read by TK_ShopManager::sc_box_shop and
PM_LayerNewEgg::onServerMsgRecv, then hands it to SocketClient::testResponse
(prepends u16 length, dispatches to every registered callback for 0x2EE4).

Payload layout (after [u16 length][u8 kind][u16 cmd]):
  u8 status = 1, u16 count, count × { u8 rewardType, u32 value }
  rewardType 7 = spirit, value = (gerId << 16) | number
  rewardType 1..6 = fixed items (0x4e27/0x4e28/0x4e26/0x4e25/0x4e24/dynamic)
     with value = number; see reverse/code/readable/TK_ShopManager/sc_box_shop.c

Open the 扭蛋 panel first (main city 扭蛋 button at 428, 970), then run:
  ~/pkq-venv/bin/python -u tools/frida_box_shop_result.py
  ~/pkq-venv/bin/python -u tools/frida_box_shop_result.py --ger 5020 --count 1
"""
import argparse
import subprocess
import sys
import time

import frida

PACKAGE = "net.crimoon.pm.quickgame"

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
const drawScene = base.add(0x1f36748);
const getInstance = new NativeFunction(base.add(0x112a268), 'pointer', []);
const testResponse = new NativeFunction(base.add(0x112b838), 'void',
                                         ['pointer', 'uint16', 'pointer']);
const opNew = new NativeFunction(base.add(0x21e6604), 'pointer', ['ulong']);
const cmd = 0x2ee4;
const ger = __GER__;
const count = __COUNT__;

// One reward row of type 7: the u32 is (gerId << 16) | number.
const value = ((ger & 0xffff) << 16) | (count & 0xffff);
const body = [0x01, 0x00, 0x01, 0x07,
              (value >>> 24) & 0xff, (value >>> 16) & 0xff,
              (value >>> 8) & 0xff, value & 0xff];
let frames = 0;
let done = false;
const listener = Interceptor.attach(drawScene, { onEnter() {
  frames += 1;
  if (done || frames < 5) return;
  done = true;
  try { listener.detach(); } catch (e) {}
  try {
    // testResponse prepends the u16 frame length, so the input starts at kind/cmd.
    const total = 3 + body.length;
    const data = opNew(total);
    data.writeU8(0);
    data.add(1).writeU8((cmd >> 8) & 0xff);
    data.add(2).writeU8(cmd & 0xff);
    for (let i = 0; i < body.length; i++) data.add(3 + i).writeU8(body[i]);
    const sb = opNew(0x28);
    for (let i = 0; i < 0x28; i++) sb.add(i).writeU8(0);
    sb.add(0x8).writePointer(data);
    sb.add(0x10).writePointer(data.add(total));
    sb.add(0x20).writeS32(0);
    testResponse(getInstance(), cmd, sb);
    send({ ok: true, ger: ger, count: count, bytes: total });
  } catch (err) {
    send({ ok: false, why: String(err) });
  }
}});
send({ armed: true, base: base.toString() });
"""


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--ger", type=int, default=5020,
                        help="spirit type id put in the type-7 reward row")
    parser.add_argument("--count", type=int, default=1)
    parser.add_argument("--wait", type=float, default=8.0)
    args = parser.parse_args()
    if not 0 < args.ger <= 0xffff:
        parser.error("ger must fit in u16")
    if not 0 < args.count <= 0xffff:
        parser.error("count must fit in u16 and be non-zero")

    device = frida.get_usb_device(timeout=10)
    out = subprocess.run(["adb", "shell", "pidof", PACKAGE],
                         capture_output=True, text=True).stdout.strip()
    if not out:
        print("client is not running")
        return 1
    session = device.attach(int(out.split()[0]))
    result = {}
    script = session.create_script(
        SCRIPT.replace("__GER__", str(args.ger))
        .replace("__COUNT__", str(args.count)))
    script.on("message",
              lambda msg, data: result.update(msg.get("payload") or {}))
    script.load()
    deadline = time.time() + args.wait
    while time.time() < deadline and "ok" not in result:
        time.sleep(0.2)
    print(result)
    session.detach()
    return 0 if result.get("ok") else 1


if __name__ == "__main__":
    sys.exit(main())
