"""Open the client's own 飞机赛季排行榜 (PM_LayerKarosRank) without walking the 公会 chain.

`PM_LayerKarosSign::onRankClick @0x17546b0` registers 0x3a02 and calls
`PM_KarosManager::cs_carlos_rank_list(1)`, then `PM_LayerKarosSign::onServerMsgRecv`
builds `PM_LayerKarosRank` only when its parent is `PM_LayerUnionPlaneSign`. That
means the real panel needs the guild -> plane page on screen; this tool skips that
walk by creating the layer directly (the panel itself is the untouched APK code):

  1. hook `CCDirector::drawScene` (the GL thread) and wait for the scene;
  2. call `PM_LayerKarosRank::create()` (runtime 0x1652cb4 = vaddr - 0x100000);
  3. `scene->addChild(layer, 100, tag)`;
  4. call `PM_KarosManager::cs_carlos_rank_list(1)` so the server answers 0x3a02
     and the layer's own registered handler fills the table.

The successful path prints `opened <layer>` and leaves the panel up; `--close`
removes the tag again.

  ~/pkq-venv/bin/python -u tools/frida_open_karos_rank.py
  ~/pkq-venv/bin/python -u tools/frida_open_karos_rank.py --close
"""
import argparse
import subprocess
import sys
import time

import frida

PACKAGE = "net.crimoon.pm.quickgame"
TAG = 0x4B52524B  # 'KRRK'

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
const drawScene     = base.add(0x1f36748);   // CCDirector::drawScene
const sharedDir     = new NativeFunction(base.add(0x1f35100), 'pointer', []);
const addChild      = new NativeFunction(base.add(0x1f2b9dc), 'void',
                                         ['pointer','pointer','int','int']);
const getChildByTag = new NativeFunction(base.add(0x1f2b6cc), 'pointer', ['pointer','int']);
const removeChild   = new NativeFunction(base.add(0x1f2b918), 'void',
                                         ['pointer','pointer','int']);
const rankCreate    = new NativeFunction(base.add(0x1652cb4), 'pointer', []);
const karosManager  = new NativeFunction(base.add(0x1312234), 'pointer', []);
const rankList      = new NativeFunction(base.add(0x130cb24), 'uint8',
                                         ['pointer','int8']);
const rankRecv      = base.add(0x165319c);   // PM_LayerKarosRank::onServerMsgRecv
const MODE = '__MODE__';
const SEASON = __SEASON__;
const TAG = __TAG__;

// Log that the untouched 0x3a02 handler actually ran (the panel's table is filled
// from inside this call; seeing it is the proof the reply reached the layer).
Interceptor.attach(rankRecv, { onEnter(args) {
  send({kind: 'rank-reply', layer: args[0].toString()});
}});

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
    removeChild(scene, node, 0);
    return send({ok: true, mode: 'close'});
  }
  const layer = rankCreate();
  if (layer.isNull()) return send({ok: false, why: 'create returned null'});
  addChild(scene, layer, 100, TAG);
  // Ask for 本赛季. Without this the panel is up but its table is empty: nothing
  // else in this path sends 0x3a01.
  const status = rankList(karosManager(), SEASON);
  send({ok: true, mode: 'open', layer: layer.toString(), status: status});
}});
send({armed: true, base: base.toString()});
"""


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--close", action="store_true", help="remove the layer again")
    parser.add_argument("--season", type=int, default=1, choices=(1, 2),
                        help="1 = 本赛季 (default), 2 = 上赛季")
    parser.add_argument("--wait", type=float, default=20.0)
    parser.add_argument("--pid", type=int, default=None,
                        help="attach by pid; attach-by-name fails on this build")
    args = parser.parse_args()

    device = frida.get_usb_device(timeout=10)
    pid = args.pid
    if pid is None:
        out = subprocess.run(["adb", "shell", "pidof", PACKAGE],
                             capture_output=True, text=True).stdout.strip()
        if not out:
            print("client is not running")
            return 1
        pid = int(out.split()[0])
    session = device.attach(pid)
    script = session.create_script(
        SCRIPT.replace("__MODE__", "close" if args.close else "open")
        .replace("__TAG__", str(TAG))
        .replace("__SEASON__", str(args.season)))
    results = []
    script.on("message", lambda message, data: results.append(message))
    script.load()

    deadline = time.time() + args.wait
    while time.time() < deadline and not any(
            m.get("payload", {}).get("ok") for m in results if m.get("type") == "message"):
        time.sleep(0.2)
    for message in results:
        print(message.get("payload", message))
    ok = any(m.get("payload", {}).get("ok") for m in results if m.get("type") == "message")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
