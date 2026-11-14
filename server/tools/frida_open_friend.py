"""Open the client's own 好友 panel (PM_LayerFriend) without an entry button.

`PM_LayerHome::onFriendClick @0x16e5c48` builds the layer and hands it to
`CCFunctionInterface::replaceMainSceneLayer`, but this client build's home CCB has
no node bound to that selector (`onResolveCCBCCMenuItemSelector` still carries the
string, the art is missing), so the panel is unreachable by tapping.

What the level system needs is only "a friend list on screen built from the
server's 0x2db6"; this tool opens the real layer instead of faking a panel:

  1. hook `CCDirector::drawScene` (the GL thread) and wait for the scene;
  2. call `PM_LayerFriend::create(true)`  (runtime 0x1554fec = vaddr - 0x100000);
  3. `scene->addChild(layer, 100, tag)` so it survives without
     replaceMainSceneLayer (which would tear the main city down).

The successful path prints `opened <layer>` and leaves the panel up; `--close`
removes the tag again.

  ~/pkq-venv/bin/python -u tools/frida_open_friend.py
  ~/pkq-venv/bin/python -u tools/frida_open_friend.py --close
"""
import argparse
import subprocess
import sys
import time

import frida

PACKAGE = "net.crimoon.pm.quickgame"
TAG = 0x46524E44  # 'FRND'

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
const drawScene   = base.add(0x1f36748);   // CCDirector::drawScene
const sharedDir   = new NativeFunction(base.add(0x1f35100), 'pointer', []);
const addChild    = new NativeFunction(base.add(0x1f2b9dc), 'void',
                                       ['pointer','pointer','int','int']);
const getChildByTag = new NativeFunction(base.add(0x1f2b6cc), 'pointer', ['pointer','int']);
const removeChild = new NativeFunction(base.add(0x1f2b918), 'void',
                                       ['pointer','pointer','bool']);
const friendCreate = new NativeFunction(base.add(0x1554fec), 'pointer', ['uint8']);
const MODE = '__MODE__';
const TAG = __TAG__;

let frames = 0;
const listener = Interceptor.attach(drawScene, { onEnter() {
  frames += 1;
  if (frames !== 8) return;
  try { listener.detach(); } catch (e) {}
  const dir = sharedDir();
  const scene = dir.add(0xb0).readPointer();   // getRunningScene()
  if (scene.isNull()) return send({ok: false, why: 'no running scene'});
  if (MODE === 'close') {
    const node = getChildByTag(scene, TAG);
    if (node.isNull()) return send({ok: false, why: 'not open'});
    removeChild(scene, node, true);
    return send({ok: true, mode: 'close'});
  }
  const layer = friendCreate(1);   // create(true)
  if (layer.isNull()) return send({ok: false, why: 'create returned null'});
  addChild(scene, layer, 100, TAG);
  send({ok: true, mode: 'open', layer: layer.toString()});
}});
send({armed: true, base: base.toString()});
"""


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--close", action="store_true", help="remove the layer again")
    parser.add_argument("--wait", type=float, default=20.0)
    parser.add_argument("--pid", type=int, default=None,
                        help="attach by pid; attach-by-name fails on this build")
    args = parser.parse_args()

    device = frida.get_usb_device(timeout=10)
    pid = args.pid
    if pid is None:
        out = subprocess.run(["adb", "shell", "pidof", PACKAGE],
                             capture_output=True, text=True).stdout.strip()
        pid = int(out.split()[0]) if out else None
    if pid is None:
        raise SystemExit("client is not running")
    session = device.attach(pid)
    result = {}
    script = session.create_script(
        SCRIPT.replace("__MODE__", "close" if args.close else "open")
        .replace("__TAG__", str(TAG)))
    script.on("message", lambda message, data: result.update(message.get("payload") or {}))
    script.load()
    deadline = time.time() + args.wait
    while time.time() < deadline and not result.get("mode"):
        time.sleep(0.2)
    print(result)
    return 0 if result.get("ok") else 1


if __name__ == "__main__":
    sys.exit(main())
