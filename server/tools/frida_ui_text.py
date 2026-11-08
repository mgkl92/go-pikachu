"""Print the label text of every visible node under the running scene.

Usage: whatever screen is up, then
  ~/pkq-venv/bin/python -u tools/frida_ui_text.py [--depth 12] [--nodes]

`--nodes` also lists PM_* / TK_* / CCMenuItem nodes, not just labels and
layers: enough to find an unlabelled button (the bottom command bar entries are
PM_NodeProvingEntry and friends) and its tap coordinate.

This exists because the harness has no eyes: instead of a screenshot, read the
text the client is actually rendering plus the screen-space position of each
label, and turn it into a device tap coordinate.  The walk covers only nodes
reachable from CCDirector::getRunningScene(), so a layer that was pushed onto a
different parent (some CCB panels) will not show up here -- TK_NodeNanMan is one
of those, see tools/frida_nanm_state.py.

Two things used to make the printed taps unusable; both are fixed here.

1. The transform fold.  The tap point is the centre of the node folded the way
   cocos2d folds it: every ancestor contributes
       (p - anchorInPoints) * scale + position (+ anchor if the node ignores it)
   (CCNode::nodeToParentTransform @0x1f2a148; CCNode::convertToWorldSpace
   @0x1f2c99c only maps node -> parent, so the walk has to be done by hand).
   Summing raw positions ignored both scale and anchor, and every full-screen
   CCLayer here has anchor (320, 611) with ignoreAnchorPointForPosition set.

2. The logical -> device mapping.  It is NOT a 640x1223 design stretched over
   the 1080x2340 screen.  CCEGLView keeps a 1080x2063 surface (frameSize) with
   designResolutionSize 640x1222.5 and a *uniform* scale of 1.6875 on both
   axes; the surface sits at the app window's top-left, i.e. y = 145 under the
   status bar.  So

       device_x = win_x + ui_x  * scaleX
       device_y = win_y + (frame_h - ui_y * scaleY)

   where frame/scale come from the client and win_xy from `dumpsys window`.
   The old (1223 - ui_y) * 1.9131 was 1.13x too tall: fine at the bottom of the
   screen, ~110 px off on the main-city top bar.
"""
import argparse
import json
import re
import subprocess
import sys
import time

import frida

PACKAGE = 'net.crimoon.pm.quickgame'
WINDOW_TITLE = PACKAGE + '/com.crimoon.common.ProjectTK'

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
const sd = new NativeFunction(base.add(0x1f35100), 'pointer', []);
const kids = new NativeFunction(base.add(0x1f29940), 'pointer', ['pointer']);
const cnt = new NativeFunction(base.add(0x1f3311c), 'int', ['pointer']);
const at = new NativeFunction(base.add(0x1f3313c), 'pointer', ['pointer', 'uint']);
const vis = new NativeFunction(base.add(0x1f299a0), 'bool', ['pointer']);
const ttfString = new NativeFunction(base.add(0x1f48c34), 'pointer', ['pointer']);
const bmString = new NativeFunction(base.add(0x1f43aa4), 'pointer', ['pointer']);

// cocos2d::CCNode field offsets, read off the exported getters in
// libgame_arm64.so (getPositionX @0x1f2b46c, getScaleX @0x1f29900,
// getAnchorPointInPoints @0x1f299b0, getContentSize @0x1f299c0,
// getParent @0x1f299d0, isIgnoreAnchorPointForPosition @0x1f299e0).
// Reading the fields directly keeps the whole walk inside one Frida call
// instead of 5 native calls per node.
const OFF_SCALE_X = 0x20;      // float
const OFF_SCALE_Y = 0x24;      // float
const OFF_POS_X = 0x2c;        // float
const OFF_POS_Y = 0x30;        // float
const OFF_ROT_X = 0x34;        // float
const OFF_ROT_Y = 0x38;        // float
const OFF_ANCHOR_X = 0x3c;     // anchorPointInPoints.x
const OFF_ANCHOR_Y = 0x40;
const OFF_SIZE_X = 0x4c;       // contentSize
const OFF_SIZE_Y = 0x50;
const OFF_PARENT = 0xc0;
const OFF_IGNORE_ANCHOR = 0x10d;  // m_bIgnoreAnchorPointForPosition

// CCEGLViewProtocol: frameSize at +0x10, designResolutionSize at +0x18,
// scaleX/scaleY at +0x64/+0x68 (see getFrameSize @0x1f6dcc8,
// getScaleX @0x1f6e390, sharedOpenGLView @0x1f6eae4).
const OFF_VIEW_FRAME_W = 0x10;
const OFF_VIEW_FRAME_H = 0x14;
const OFF_VIEW_SCALE_X = 0x64;
const OFF_VIEW_SCALE_Y = 0x68;

function cls(o) {
  try {
    const v = o.readPointer();
    const t = v.sub(8).readPointer();
    return t.add(8).readPointer().readCString();
  } catch (e) { return '?'; }
}

// CCLabelTTF::getString @0x1f48c34 returns the CCString at +0x320 and
// CCLabelBMFont::getString @0x1f43aa4 the one at +0x208.  Both hold a libc++
// std::string whose data starts at +0 in this build, so byte-wise reads of the
// CCString give the rendered text.
function textOf(node, c) {
  let p = null;
  try {
    p = c.indexOf('LabelTTF') >= 0 ? ttfString(node) : bmString(node);
  } catch (e) { return ''; }
  if (!p || p.isNull()) return '';
  const bytes = [];
  for (let i = 0; i < 48; i++) {
    let b = 0;
    try { b = p.add(i).readU8(); } catch (e) { break; }
    if (b === 0) break;
    bytes.push(b);
  }
  if (bytes.length === 0) return '';
  try {
    return decodeURIComponent(bytes.map(function (b) {
      return '%' + ('0' + b.toString(16)).slice(-2); }).join(''));
  } catch (e) {}
  return '';
}

function fld(n, off) {
  try { return n.add(off).readFloat(); } catch (e) { return 0; }
}

// Centre of the node's content box, in the coordinate space of the scene.
// Rotation/skew are skipped (the UI here never rotates); the caller still gets
// a [rotated] marker so a bad number is never silently trusted.
function world(node) {
  let n = node, guard = 0, rotated = false;
  let x = 0.5 * fld(n, OFF_SIZE_X);   // centre, in the node's own space
  let y = 0.5 * fld(n, OFF_SIZE_Y);
  try {
    while (n && !n.isNull() && guard++ < 24) {
      const sx = fld(n, OFF_SCALE_X), sy = fld(n, OFF_SCALE_Y);
      const ax = fld(n, OFF_ANCHOR_X), ay = fld(n, OFF_ANCHOR_Y);
      const ig = n.add(OFF_IGNORE_ANCHOR).readU8() ? 1 : 0;
      if (fld(n, OFF_ROT_X) !== 0 || fld(n, OFF_ROT_Y) !== 0) rotated = true;
      x = (x - ax) * sx + fld(n, OFF_POS_X) + ax * ig;
      y = (y - ay) * sy + fld(n, OFF_POS_Y) + ay * ig;
      n = n.add(OFF_PARENT).readPointer();
    }
  } catch (e) { return null; }
  return [x, y, rotated];
}

const depth = __DEPTH__;
const withNodes = __NODES__;
const found = [];
(function walk(n, d) {
  if (d > depth || n.isNull()) return;
  let c = '?';
  try { c = cls(n); } catch (e) {}
  let v = true;
  try { v = vis(n); } catch (e) {}
  const isLabel = c.indexOf('Label') >= 0;
  const isPanel = c.indexOf('Layer') >= 0 || c.indexOf('Scene') >= 0;
  const isWidget = withNodes && (c.indexOf('PM_') >= 0 || c.indexOf('TK_') >= 0 ||
                                  c.indexOf('CCMenuItem') >= 0);
  if (isLabel || isPanel || isWidget) {
    const t = isLabel ? textOf(n, c) : '';
    if (!isLabel || t) {
      const w = world(n);
      found.push({d: d, c: c, t: t, w: w, v: v});
    }
  }
  let k = null;
  try { k = kids(n); } catch (e) {}
  if (!k || k.isNull()) return;
  const total = cnt(k);
  for (let i = 0; i < total; i++) {
    try { walk(at(k, i), d + 1); } catch (e) {}
  }
})(sd().add(0xb0).readPointer(), 0);

const view = new NativeFunction(base.add(0x1f6eae4), 'pointer', [])();
send({
  view: {
    frameW: view.add(OFF_VIEW_FRAME_W).readFloat(),
    frameH: view.add(OFF_VIEW_FRAME_H).readFloat(),
    scaleX: view.add(OFF_VIEW_SCALE_X).readFloat(),
    scaleY: view.add(OFF_VIEW_SCALE_Y).readFloat()
  },
  nodes: found
});
"""


def window_origin() -> tuple[int, int]:
    """Top-left of the game window on the physical screen.

    The GL surface is not the screen: on this device the app window starts
    below the status bar (0,145) while the screen is 1080x2340, and the surface
    only covers frameSize (1080x2063) of it.  `input tap` works in screen
    coordinates, so the offset has to be added back.
    """
    try:
        out = subprocess.run(['adb', 'shell', 'dumpsys', 'window', 'windows'],
                             capture_output=True, text=True, timeout=30).stdout
    except Exception as exc:                       # noqa: BLE001 - best effort
        print('warning: dumpsys window failed: %s' % exc, file=sys.stderr)
        return 0, 0
    marker = 'Window{' 
    # Only the plain activity window carries the bare window title (the
    # SubPanel: prefixed one is a popup with its own frame).
    for chunk in out.split(marker):
        head = chunk.split('\n', 1)[0]
        if WINDOW_TITLE not in head or 'SubPanel' in head:
            continue
        m = re.search(r'Frames: containing=\[(-?\d+),(-?\d+)\]', chunk)
        if m:
            return int(m.group(1)), int(m.group(2))
    print('warning: game window not found, assuming screen origin 0,0',
          file=sys.stderr)
    return 0, 0


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument('--depth', type=int, default=12)
    parser.add_argument('--nodes', action='store_true',
                        help='also list PM_/TK_/CCMenuItem nodes')
    args = parser.parse_args()
    dev = frida.get_usb_device(timeout=15)
    pid = subprocess.run(['adb', 'shell', 'pidof', PACKAGE], capture_output=True,
                         text=True, timeout=30).stdout.strip()
    if not pid:
        print('no pid')
        return 1
    session = dev.attach(int(pid.split()[0]))
    payloads = []
    script = session.create_script(
        SCRIPT.replace('__DEPTH__', str(args.depth))
              .replace('__NODES__', 'true' if args.nodes else 'false'))
    script.on('message',
              lambda m, _d: payloads.append(m.get('payload', m)))
    script.load()
    time.sleep(5)
    if not payloads or not isinstance(payloads[-1], dict):
        print(payloads)
        return 1
    dump = payloads[-1]
    view, nodes = dump['view'], dump['nodes']
    win_x, win_y = window_origin()
    for f in nodes:
        if f['w']:
            ui_x, ui_y = f['w'][0], f['w'][1]
            tap = (round(win_x + ui_x * view['scaleX']),
                   round(win_y + view['frameH'] - ui_y * view['scaleY']))
            pos = ' tap=(%d,%d)' % tap
            if f['w'][2]:
                pos += ' [rotated]'
        else:
            pos = ''
        print('  ' * f['d'] + f['c'] + ('' if f['v'] else ' [hidden]') +
              (' "%s"' % f['t'] if f['t'] else '') + pos, flush=True)
    print('nodes=%d view=%s window=(%d,%d)' %
          (len(nodes), json.dumps(view), win_x, win_y))
    return 0


if __name__ == '__main__':
    sys.exit(main())
