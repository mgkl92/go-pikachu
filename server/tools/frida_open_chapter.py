#!/usr/bin/env python3
"""Open the client's own 冒险 chapter map (PM_LayerAbsolvedIland) on a live run.

This is a test helper only; the real main-city 冒险 entry is restored by leaving
`PM_AbsolvedInterface::allowShow` true (fix28 and later). It lets tests jump
directly to the chapter island without walking the main city. The original
interfaces are still built:
`PM_FunctionManager::init` inserts `PM_AbsolvedInterface` under type 303, and
`PM_AbsolvedInterface::createFunctionDialog @0x1187770` builds the layer from
the already-loaded `sc_battle_progress` data.

Once the layer is added to the running scene:
  - tap the green island (540, 1550) -> cs_battle_info(1, 1001)
    (the request carries the chapter id; the reply builds PM_LayerDungeonUnit)
  - `--close` removes our added layer so the dungeon list underneath shows
  - tap a dungeon node (e.g. 阿柏蛇 at 660, 1480), then 决斗 (744, 1476)
    -> cs_battle_challenge -> real battle scene and settlement

Usage:
  ~/pkq-venv/bin/python -u tools/frida_open_chapter.py
  ~/pkq-venv/bin/python -u tools/frida_open_chapter.py --close
"""
import argparse
import subprocess
import sys
import time

import frida

PACKAGE = "net.crimoon.pm.quickgame"
TAG = 0x43484150  # 'CHAP'

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
const drawScene = base.add(0x1f36748);   // CCDirector::drawScene
const sharedDir = new NativeFunction(base.add(0x1f35100), 'pointer', []);
const addChild = new NativeFunction(base.add(0x1f2b9dc), 'void',
                                      ['pointer', 'pointer', 'int', 'int']);
const getChildByTag = new NativeFunction(base.add(0x1f2b6cc), 'pointer',
                                          ['pointer', 'int']);
const removeChild = new NativeFunction(base.add(0x1f2b918), 'void',
                                        ['pointer', 'pointer', 'int']);
const functionManager = new NativeFunction(base.add(0x12b5370), 'pointer', []);
const queryFunctionByType = new NativeFunction(base.add(0x12b6378), 'bool',
                                                ['pointer', 'int', 'pointer']);
const createFunctionDialog = new NativeFunction(base.add(0x1187770), 'pointer',
                                                 ['pointer']);
const MODE = '__MODE__';
const TAG = __TAG__;

let frames = 0;
const listener = Interceptor.attach(drawScene, { onEnter() {
  frames += 1;
  if (frames !== 8) return;
  try { listener.detach(); } catch (e) {}
  try {
    const scene = sharedDir().add(0xb0).readPointer();
    if (MODE === 'close') {
      const node = getChildByTag(scene, TAG);
      if (node.isNull()) return send({ ok: false, why: 'not open' });
      removeChild(scene, node, 1);
      return send({ ok: true, mode: 'close' });
    }
    const out = Memory.alloc(8);
    out.writePointer(ptr(0));
    const found = queryFunctionByType(functionManager(), 303, out);
    const iface = out.readPointer();
    if (!found || iface.isNull()) return send({ ok: false, why: 'no type 303' });
    const layer = createFunctionDialog(iface);
    if (layer.isNull()) return send({ ok: false, why: 'create returned null' });
    addChild(scene, layer, 100, TAG);
    send({ ok: true, mode: 'open', layer: layer.toString(),
           iface: iface.toString() });
  } catch (err) {
    send({ ok: false, why: String(err) });
  }
}});
send({ armed: true, base: base.toString() });
"""


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--close", action="store_true",
                        help="remove the injected chapter map layer")
    parser.add_argument("--wait", type=float, default=15.0)
    args = parser.parse_args()

    device = frida.get_usb_device(timeout=10)
    out = subprocess.run(["adb", "shell", "pidof", PACKAGE],
                         capture_output=True, text=True).stdout.strip()
    if not out:
        print("client is not running")
        return 1
    session = device.attach(int(out.split()[0]))
    result = {}
    script = session.create_script(
        SCRIPT.replace("__MODE__", "close" if args.close else "open")
        .replace("__TAG__", str(TAG)))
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
