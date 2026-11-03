"""Print the ancestor chain of a CCLabelTTF so a hidden button can be traced.

Usage: reach the world boss panel, then
  ~/pkq-venv/bin/python -u tools/frida_label_chain.py 挑战

For every label whose text contains the needle it walks CCNode::getParent and
prints class / tag / visible / position / size / scale for the label and each
ancestor, which shows exactly which node the game hides.
"""
import subprocess
import sys
import time

import frida

PACKAGE = 'net.crimoon.pm.quickgame'

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
const CCDirector_sharedDirector = 0x1f35100;
const CCNode_getChildren = 0x1f29940;
const CCNode_getParent = 0x1f299d0;
const CCNode_isVisible = 0x1f299a0;
const CCArray_count = 0x1f3311c;
const CCArray_objectAtIndex = 0x1f3313c;
const CCNode_getTag = 0x1f29a0c;
const CCNode_getPosition = 0x1f29938;
const CCNode_getContentSize = 0x1f299c0;
const CCNode_getScaleX = 0x1f29900;
const CCNode_getScaleY = 0x1f2991c;
const CCLabelTTF_getString = 0x1f48c34;

const f = (off, ret, args) => new NativeFunction(base.add(off), ret, args);
const sharedDirector = f(CCDirector_sharedDirector, 'pointer', []);
const getChildren = f(CCNode_getChildren, 'pointer', ['pointer']);
const getParent = f(CCNode_getParent, 'pointer', ['pointer']);
const isVisible = f(CCNode_isVisible, 'bool', ['pointer']);
const arrCount = f(CCArray_count, 'int', ['pointer']);
const arrAt = f(CCArray_objectAtIndex, 'pointer', ['pointer', 'uint']);
const getTag = f(CCNode_getTag, 'int', ['pointer']);
const getPos = f(CCNode_getPosition, 'pointer', ['pointer']);
const getSize = f(CCNode_getContentSize, 'pointer', ['pointer']);
const getScaleX = f(CCNode_getScaleX, 'float', ['pointer']);
const getScaleY = f(CCNode_getScaleY, 'float', ['pointer']);
const getString = f(CCLabelTTF_getString, 'pointer', ['pointer']);

function className(obj) {
  try {
    const vtable = obj.readPointer();
    const typeinfo = vtable.sub(8).readPointer();
    return typeinfo.add(8).readPointer().readCString();
  } catch (e) { return '?'; }
}

function describe(n) {
  let x = 0, y = 0, w = 0, h = 0, sx = 1, sy = 1, tag = -1, vis = false;
  try { tag = getTag(n); } catch (e) {}
  try { const p = getPos(n); x = p.readFloat(); y = p.add(4).readFloat(); } catch (e) {}
  try { const s = getSize(n); w = s.readFloat(); h = s.add(4).readFloat(); } catch (e) {}
  try { sx = getScaleX(n); sy = getScaleY(n); } catch (e) {}
  try { vis = isVisible(n); } catch (e) {}
  return 'tag=' + tag + ' visible=' + vis +
         ' pos=' + x.toFixed(1) + ',' + y.toFixed(1) +
         ' size=' + w.toFixed(0) + 'x' + h.toFixed(0) +
         ' scale=' + sx.toFixed(2) + ',' + sy.toFixed(2) +
         ' ' + className(n);
}

const needle = NEEDLE;
const scene = sharedDirector().add(0xb0).readPointer();
const found = [];

function walk(n, depth) {
  if (depth > 12 || n.isNull()) return;
  if (className(n).indexOf('CCLabelTTF') >= 0) {
    try {
      const s = getString(n);
      if (!s.isNull()) {
        const t = s.readUtf8String() || '';
        if (t.indexOf(needle) >= 0) found.push({ node: n, text: t });
      }
    } catch (e) {}
  }
  let kids = null;
  try { kids = getChildren(n); } catch (e) { return; }
  if (kids.isNull()) return;
  const c = arrCount(kids);
  for (let i = 0; i < c && i < 300; i++) {
    try { walk(arrAt(kids, i), depth + 1); } catch (e) {}
  }
}

walk(scene, 0);
for (let i = 0; i < found.length && i < 3; i++) {
  send('LABEL [' + found[i].text + '] ' + describe(found[i].node));
  let p = found[i].node;
  for (let d = 1; d <= 8; d++) {
    try { p = getParent(p); } catch (e) { break; }
    if (p.isNull()) break;
    send('  ^' + d + ' ' + describe(p));
  }
}
send('done');
"""


def main():
    needle = sys.argv[1] if len(sys.argv) > 1 else '挑战'
    dev = frida.get_usb_device(timeout=15)
    pid = subprocess.run(['adb', 'shell', 'pidof', PACKAGE], capture_output=True,
                         text=True, timeout=30).stdout.strip()
    if not pid:
        print('no pid')
        return 1
    session = dev.attach(int(pid.split()[0]))
    script = session.create_script(SCRIPT.replace('NEEDLE', repr(needle)))
    script.on('message', lambda m, _d: print(m.get('payload', m), flush=True))
    script.load()
    time.sleep(4)
    return 0


if __name__ == '__main__':
    sys.exit(main())
