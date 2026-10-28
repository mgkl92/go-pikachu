"""Walk the running cocos2d scene and print node geometry.

The client renders its UI itself, so uiautomator and Accessibility see nothing.
Every CCNodes carries a tag, a position and a content size, and its vtable-8
slot points at the RTTI type_info: that is enough to locate a button even when
we do not know the CCB layout.
"""

import subprocess
import sys
import time

import frida

PACKAGE = "net.crimoon.pm.quickgame"

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
const CCDirector_sharedDirector = 0x1f35100;
const CCNode_getChildren = 0x1f29940;
const CCArray_count = 0x1f3311c;
const CCArray_objectAtIndex = 0x1f3313c;
const CCNode_getTag = 0x1f29a0c;
const CCNode_getPosition = 0x1f29938;
const CCNode_getContentSize = 0x1f299c0;

const sharedDirector = new NativeFunction(base.add(CCDirector_sharedDirector), 'pointer', []);
const getChildren = new NativeFunction(base.add(CCNode_getChildren), 'pointer', ['pointer']);
const arrCount = new NativeFunction(base.add(CCArray_count), 'int', ['pointer']);
const arrAt = new NativeFunction(base.add(CCArray_objectAtIndex), 'pointer', ['pointer', 'uint']);
const getTag = new NativeFunction(base.add(CCNode_getTag), 'int', ['pointer']);
// Both accessors just return `this + offset` (0x1f29938: add x0,x0,#0x2c /
// 0x1f299c0: add x0,x0,#0x4c), so they take only `this` and hand back a pointer
// to the CCPoint/CCSize. Declaring them with an out-parameter read uninitialised
// memory and made every node look like 0x0 at 0,0.
const getPos = new NativeFunction(base.add(CCNode_getPosition), 'pointer', ['pointer']);
const getSize = new NativeFunction(base.add(CCNode_getContentSize), 'pointer', ['pointer']);

function className(obj) {
  try {
    const vtable = obj.readPointer();
    const typeinfo = vtable.sub(8).readPointer();
    const namePtr = typeinfo.add(8).readPointer();
    return namePtr.readCString();
  } catch (e) { return '?'; }
}

const out = [];
function walk(node, depth, ox, oy) {
  if (node.isNull() || depth > 9) return;
  let tag = -1, x = 0, y = 0, w = 0, h = 0;
  try { tag = getTag(node); } catch (e) {}
  try {
    const p = getPos(node);
    x = p.readFloat(); y = p.add(4).readFloat();
  } catch (e) {}
  try {
    const s = getSize(node);
    w = s.readFloat(); h = s.add(4).readFloat();
  } catch (e) {}
  const cls = className(node);
  const wx = ox + x, wy = oy + y;
  if (depth <= 8 && w > 30) {
    out.push(depth + '|tag=' + tag + '|local=' + x.toFixed(0) + ',' + y.toFixed(0) +
             '|world=' + wx.toFixed(0) + ',' + wy.toFixed(0) +
             '|' + w.toFixed(0) + 'x' + h.toFixed(0) + '|' + cls);
  }
  try {
    const kids = getChildren(node);
    if (kids.isNull()) return;
    const n = arrCount(kids);
    for (let i = 0; i < n && i < 200; i++) {
      walk(arrAt(kids, i), depth + 1, wx, wy);
    }
  } catch (e) {}
}

try {
  const director = sharedDirector();
  const scene = director.add(0xb0).readPointer();
  send({ e: 'director=' + director + ' scene=' + scene });
  walk(scene, 0, 0, 0);
} catch (e) { send({ e: 'walk failed: ' + e.message }); }
out.forEach(function (l) { send({ e: l }); });
send({ e: 'total ' + out.length });
"""


def main() -> int:
    pid = subprocess.run(["adb", "shell", "pidof", PACKAGE],
                         capture_output=True, text=True).stdout.split()
    if not pid:
        print("client not running")
        return 1
    session = frida.get_device("emulator-5554", timeout=10).attach(int(pid[0]))
    script = session.create_script(SCRIPT)
    script.on("message", lambda m, d: print((m.get("payload") or m).get("e", "")))
    script.load()
    time.sleep(2)
    return 0


if __name__ == "__main__":
    sys.exit(main())
