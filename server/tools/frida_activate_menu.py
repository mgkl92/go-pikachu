"""Activate cocos menu items one by one, bypassing touch coordinates entirely.

Coordinates kept landing off target (the scene reports 640x1223 but node world
positions reach y=1773, and convertToUI returns address-like garbage), so instead
of synthesising a tap we call cocos2d::CCMenuItem::activate @0x1f560cc, which is
exactly what a real tap ends up invoking: it fires the item's bound selector.
"""

import subprocess
import sys
import time

import frida

PACKAGE = "net.crimoon.pm.quickgame"

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
const sharedDirector = new NativeFunction(base.add(0x1f35100), 'pointer', []);
const getChildren = new NativeFunction(base.add(0x1f29940), 'pointer', ['pointer']);
const arrCount = new NativeFunction(base.add(0x1f3311c), 'int', ['pointer']);
const arrAt = new NativeFunction(base.add(0x1f3313c), 'pointer', ['pointer', 'uint']);
const getSize = new NativeFunction(base.add(0x1f299c0), 'pointer', ['pointer']);
const activate = new NativeFunction(base.add(0x1f560cc), 'void', ['pointer']);
const getTag = new NativeFunction(base.add(0x1f29a0c), 'int', ['pointer']);

function className(obj) {
  try {
    const ti = obj.readPointer().sub(8).readPointer();
    return ti.add(8).readPointer().readCString();
  } catch (e) { return '?'; }
}

function sceneName() {
  try {
    const scene = sharedDirector().add(0xb0).readPointer();
    const kids = getChildren(scene);
    if (kids.isNull() || arrCount(kids) === 0) return 'empty';
    return className(arrAt(kids, 0));
  } catch (e) { return 'err'; }
}

const items = [];
function walk(node, depth) {
  if (node.isNull() || depth > 9) return;
  const cls = className(node);
  if (cls.indexOf('CCMenuItem') >= 0) {
    let w = 0, h = 0;
    try { const s = getSize(node); w = s.readFloat(); h = s.add(4).readFloat(); } catch (e) {}
    items.push({ node: node, cls: cls, tag: (function () { try { return getTag(node); } catch (e) { return -1; } })(), w: w, h: h });
  }
  try {
    const kids = getChildren(node);
    if (kids.isNull()) return;
    const n = arrCount(kids);
    for (let i = 0; i < n && i < 200; i++) walk(arrAt(kids, i), depth + 1);
  } catch (e) {}
}

walk(sharedDirector().add(0xb0).readPointer(), 0);
send({ e: 'scene before: ' + sceneName() + ', items: ' + items.length });
items.forEach(function (it, i) {
  send({ e: '#' + i + ' ' + it.cls.split('2d').pop() + ' tag=' + it.tag +
           ' ' + it.w.toFixed(0) + 'x' + it.h.toFixed(0) });
});
const ONLY = %(only)d;
for (let i = 0; i < items.length; i++) {
  if (ONLY >= 0 && i !== ONLY) continue;
  const before = sceneName();
  try { activate(items[i].node); } catch (e) { send({ e: '#' + i + ' activate threw: ' + e.message }); continue; }
  const after = sceneName();
  send({ e: '#' + i + ' -> scene ' + before + ' => ' + after });
  if (before !== after) { send({ e: 'scene changed at #' + i + '; stopping' }); break; }
  if (ONLY >= 0) break;
  if (i >= 24) { send({ e: 'gave up after 25 items' }); break; }
}
"""


def main() -> int:
    only = int(sys.argv[1]) if len(sys.argv) > 1 else -1
    pid = subprocess.run(["adb", "shell", "pidof", PACKAGE],
                         capture_output=True, text=True).stdout.split()
    if not pid:
        print("client not running")
        return 1
    session = frida.get_device("emulator-5554", timeout=10).attach(int(pid[0]))
    script = session.create_script(SCRIPT % {"only": only})
    script.on("message", lambda m, d: print("  ", (m.get("payload") or m).get("e", m)))
    script.load()
    time.sleep(6)
    return 0


if __name__ == "__main__":
    sys.exit(main())
