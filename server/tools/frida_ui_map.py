"""Dump labels and menu items with accumulated transform.

The dump_scene tool sums raw positions and ignores scale, so its `world`
numbers cannot be mapped to screen pixels. This one accumulates scale like
cocos2d does, prints the label text (CCLabelTTF::getString is at 0x1f48c34)
and the raw accumulated coordinates, which is enough to solve the affine
mapping against a screenshot once.

Usage:  ~/pkq-venv/bin/python -u tools/frida_ui_map.py [needle]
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

const needle = NEEDLE;
const out = [];

function walk(n, depth, ox, oy, sx, sy) {
  if (n.isNull() || depth > 14) return;
  let x = 0, y = 0, w = 0, h = 0, sxn = 1, syn = 1, tag = -1, vis = true;
  try { tag = getTag(n); } catch (e) {}
  try { const p = getPos(n); x = p.readFloat(); y = p.add(4).readFloat(); } catch (e) {}
  try { const s = getSize(n); w = s.readFloat(); h = s.add(4).readFloat(); } catch (e) {}
  try { sxn = getScaleX(n); syn = getScaleY(n); } catch (e) {}
  try { vis = isVisible(n); } catch (e) {}
  const wx = ox + x * sx, wy = oy + y * sy;
  const cls = className(n);
  if (cls.indexOf('CCLabelTTF') >= 0) {
    let text = '';
    try {
      const s = getString(n);
      if (!s.isNull()) text = s.readUtf8String() || '';
    } catch (e) {}
    if (text.indexOf(needle) >= 0) {
      out.push('L|' + text + '|' + wx.toFixed(1) + ',' + wy.toFixed(1) +
               '|scale=' + (sx * sxn).toFixed(3) + ',' + (sy * syn).toFixed(3) +
               '|size=' + w.toFixed(0) + 'x' + h.toFixed(0) + '|vis=' + vis);
    }
  } else if (cls.indexOf('CCMenuItemImage') >= 0 || cls.indexOf('TK_Node') >= 0 ||
             cls.indexOf('TK_Layer') >= 0) {
    out.push('N|' + cls + '|' + wx.toFixed(1) + ',' + wy.toFixed(1) +
             '|' + w.toFixed(0) + 'x' + h.toFixed(0) + '|vis=' + vis);
  }
  let kids = null;
  try { kids = getChildren(n); } catch (e) { return; }
  if (kids.isNull()) return;
  const c = arrCount(kids);
  for (let i = 0; i < c && i < 400; i++) {
    try { walk(arrAt(kids, i), depth + 1, wx, wy, sx * sxn, sy * syn); } catch (e) {}
  }
}

walk(sharedDirector().add(0xb0).readPointer(), 0, 0, 0, 1, 1);
out.forEach(function (l) { send(l); });
send('total ' + out.length);
"""


def main():
    needle = sys.argv[1] if len(sys.argv) > 1 else ''
    pid = subprocess.run(['adb', 'shell', 'pidof', PACKAGE], capture_output=True,
                         text=True, timeout=30).stdout.strip()
    if not pid:
        print('no pid')
        return 1
    dev = frida.get_usb_device(timeout=15)
    session = dev.attach(int(pid.split()[0]))
    script = session.create_script(SCRIPT.replace('NEEDLE', repr(needle)))
    script.on('message', lambda m, _d: print(m.get('payload', m), flush=True))
    script.load()
    time.sleep(3)
    return 0


if __name__ == '__main__':
    sys.exit(main())
