"""Prove that the harness can *build* UI at runtime, not just read it.

Every other frida tool here only walks or taps the tree the client built.  This
one answers the question the "no eyes" problem turns on: can we create a
cocos2d node inside the live process and get it rendered?

The test is deliberately the smallest one that cannot pass by accident: create
a CCLabelTTF, tag it, addChild it to CCDirector's running scene at a high
zOrder, read the text back out of the *scene tree* (not out of the pointer we
kept), and take a screenshot.

## The one thing that makes this work

`CCLabelTTF::create` must be called from inside an Interceptor callback, not
from script top level, and the work must happen **synchronously in onEnter**.

Two failed attempts pin this down:

* Called from the top level of the script, it aborts with
  `Pending exception java.lang.ClassNotFoundException:
  org.cocos2dx.lib.Cocos2dxBitmap`.  The Android text path goes
  CCLabelTTF::initWithString -> JNI -> Java bitmap renderer, and `FindClass`
  from a Frida-created thread resolves against the boot classpath, so the app's
  own class is invisible.
* Called from `onEnter` via `setImmediate` it aborts the same way, because
  setImmediate hops back to Frida's JS thread.  The callback body itself is
  already running on the hooked (GL) thread, which is the whole point of
  hooking; the work has to stay inline.

## Symbols

libgame_arm64.so, resolved by line-for-line lookup in artifacts/allsyms.txt
against reverse/work/symbols_demangled.txt (both are the same 91,993-entry
`llvm-nm -D` dump, one mangled-with-address, one demangled):

  CCDirector::sharedDirector()           0x1f35100   running scene at +0xb0
  CCDirector::drawScene()                0x1f36748   hook point, runs on GL
  CCLabelTTF::create(char*,char*,float)  0x1f4b180
  CCNode::addChild(CCNode*,int,int)      0x1f2b9dc
  CCNode::setPosition(float,float)       0x1f2b404
  CCNode::getChildByTag(int)             0x1f2b6cc
  CCNode::removeChild(CCNode*,bool)      0x1f2b918
  CCLabelTTF::getString()                0x1f48c34
  CCEGLView::sharedOpenGLView()          0x1f6eae4   designRes +0x18/+0x1c

`hyxzyj.ttf` is the client's own bundled CJK font (assets/fonts/), so it is on
the search path the client already configured.

## The overlay caveat

The 光环 assistant (`光珠助手`) is an Android system window, not a cocos2d node:
it is composited *above* everything we add and it swallows taps.  Keep the
probe label out of the middle of the screen when that panel is open --
`--y` takes design coordinates, and design y=950 lands in the sky just under
the top bar, which the panel does not cover.

Usage:
  ~/pkq-venv/bin/python -u tools/frida_overlay_probe.py
  ~/pkq-venv/bin/python -u tools/frida_overlay_probe.py --text "HELLO" --y 950
  ~/pkq-venv/bin/python -u tools/frida_overlay_probe.py --remove
"""
import argparse
import subprocess
import sys
import time

import frida

PACKAGE = 'net.crimoon.pm.quickgame'
TAG = 0x504B51          # 'PKQ'

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;

const drawScene      = base.add(0x1f36748);
const sharedDirector = new NativeFunction(base.add(0x1f35100), 'pointer', []);
const labelCreate    = new NativeFunction(base.add(0x1f4b180), 'pointer',
                                          ['pointer', 'pointer', 'float']);
const addChild       = new NativeFunction(base.add(0x1f2b9dc), 'void',
                                          ['pointer', 'pointer', 'int', 'int']);
const setPosition    = new NativeFunction(base.add(0x1f2b404), 'void',
                                          ['pointer', 'float', 'float']);
const getChildByTag  = new NativeFunction(base.add(0x1f2b6cc), 'pointer',
                                          ['pointer', 'int']);
const removeChild    = new NativeFunction(base.add(0x1f2b918), 'void',
                                          ['pointer', 'pointer', 'bool']);
const getString      = new NativeFunction(base.add(0x1f48c34), 'pointer',
                                          ['pointer']);
const sharedView     = new NativeFunction(base.add(0x1f6eae4), 'pointer', []);

const TAG = __TAG__;
const MODE = '__MODE__';
const TEXT = __TEXT__;
const FONT = __FONT__;
const SIZE = __SIZE__;
const POS_X = __POS_X__;
const POS_Y = __POS_Y__;

// cocos2d::CCDirector::m_pRunningScene -- same offset frida_ui_text.py uses.
const OFF_RUNNING_SCENE = 0xb0;
// CCEGLViewProtocol: frameSize +0x10, designResolutionSize +0x18.
const OFF_DESIGN_W = 0x18;
const OFF_DESIGN_H = 0x1c;

// Read the rendered text straight off whatever getString() returns; this is
// the same decode frida_ui_text.py uses and it has been correct across the
// whole project (libc++ std::string with data at +0 in this build).
function readString(p) {
  if (!p || p.isNull()) return '';
  const bytes = [];
  for (let i = 0; i < 64; i++) {
    let b = 0;
    try { b = p.add(i).readU8(); } catch (e) { break; }
    if (b === 0) break;
    bytes.push(b);
  }
  try {
    return decodeURIComponent(bytes.map(function (b) {
      return '%' + ('0' + b.toString(16)).slice(-2); }).join(''));
  } catch (e) { return '<undecodable>'; }
}

const keep = [];          // pin our strings: the label only borrows the pointers
let done = false;
let reported = false;

function report(o) { reported = true; send(o); }

function work() {
  try {
    const scene = sharedDirector().add(OFF_RUNNING_SCENE).readPointer();
    if (scene.isNull()) return report({ ok: false, why: 'no running scene' });

    if (MODE === 'remove') {
      // getChildByTag only ever returns the first hit, and repeated probe runs
      // stack several nodes under the same tag, so drain the tag in a loop.
      let removed = 0;
      for (let i = 0; i < 16; i++) {
        const node = getChildByTag(scene, TAG);
        if (node.isNull()) break;
        removeChild(scene, node, 1);   // frida wants 0/1 here, not `true`
        removed++;
      }
      const gone = getChildByTag(scene, TAG).isNull();
      return report({ ok: gone, mode: 'remove', removed: removed, gone: gone,
                      why: gone ? '' : 'removeChild returned, tag still resolves' });
    }

    const view = sharedView();
    const dw = view.add(OFF_DESIGN_W).readFloat();
    const dh = view.add(OFF_DESIGN_H).readFloat();

    keep.push(Memory.allocUtf8String(TEXT));
    keep.push(Memory.allocUtf8String(FONT));
    const label = labelCreate(keep[0], keep[1], SIZE);
    if (label.isNull()) return report({ ok: false, mode: 'create',
                                        why: 'CCLabelTTF::create returned NULL' });

    setPosition(label, POS_X, POS_Y);
    addChild(scene, label, 9999, TAG);

    // Verify through the tree, not through `label`: that is the step that
    // separates "the object exists" from "the client adopted it".
    const back = getChildByTag(scene, TAG);
    report({
      ok: !back.isNull(), mode: 'create',
      requested: TEXT,
      seen: back.isNull() ? '' : readString(getString(back)),
      same_object: !back.isNull() && back.equals(label),
      design: [dw, dh], at: [POS_X, POS_Y]
    });
  } catch (e) {
    report({ ok: false, mode: MODE, why: e.message });
  }
}

// drawScene is the cheapest reliable "we are on the GL thread" hook; detach
// immediately so the frame budget is only dented once.
const listener = Interceptor.attach(drawScene, {
  onEnter() {
    if (done) return;
    done = true;
    try { listener.detach(); } catch (e) {}
    work();
  }
});
"""


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument('--text', default='PKQ-DEV OK')
    parser.add_argument('--font', default='hyxzyj.ttf',
                        help='font name; the client ships assets/fonts/hyxzyj.ttf')
    parser.add_argument('--size', type=float, default=48.0)
    parser.add_argument('--x', type=float, default=None,
                        help='design-space x, default = centre')
    parser.add_argument('--y', type=float, default=950.0,
                        help='design-space y, default 950 (sky, above the '
                             'guanghuan overlay panel)')
    parser.add_argument('--remove', action='store_true',
                        help='take the probe label back out again')
    parser.add_argument('--screenshot', default='/tmp/pkq_overlay_probe.png')
    parser.add_argument('--no-screenshot', action='store_true')
    args = parser.parse_args()

    pid = subprocess.run(['adb', 'shell', 'pidof', PACKAGE],
                         capture_output=True, text=True, timeout=30).stdout.strip()
    if not pid:
        print('no pid: is the client running?')
        return 1

    x = args.x if args.x is not None else 320.0        # design width is 640

    def js(value: str) -> str:
        return '"%s"' % value.replace('\\', '\\\\').replace('"', '\\"')

    payload = (SCRIPT.replace('__TAG__', str(TAG))
                     .replace('__MODE__', 'remove' if args.remove else 'create')
                     .replace('__TEXT__', js(args.text))
                     .replace('__FONT__', js(args.font))
                     .replace('__SIZE__', repr(float(args.size)))
                     .replace('__POS_X__', repr(float(x)))
                     .replace('__POS_Y__', repr(float(args.y))))

    dev = frida.get_usb_device(timeout=15)
    session = dev.attach(int(pid.split()[0]))
    messages = []
    script = session.create_script(payload)
    script.on('message', lambda m, _d: messages.append(m.get('payload', m)))
    script.load()
    # The hook fires on the next frame; swiftshader runs ~20 fps, so give the
    # render thread a couple of seconds of slack.
    for _ in range(50):
        if messages:
            break
        time.sleep(0.2)

    if not messages or not isinstance(messages[-1], dict):
        print('no payload from the client: %r' % (messages,))
        return 1
    result = messages[-1]

    for key in ('mode', 'ok', 'why', 'requested', 'seen', 'same_object',
                'design', 'at', 'removed', 'gone'):
        if key in result:
            print('%-12s %s' % (key, result[key]))

    if not args.no_screenshot and result.get('ok') and not args.remove:
        time.sleep(1)
        subprocess.run(['adb', 'exec-out', 'screencap', '-p'],
                       stdout=open(args.screenshot, 'wb'), timeout=60)
        print('screenshot   %s' % args.screenshot)

    return 0 if result.get('ok') else 1


if __name__ == '__main__':
    sys.exit(main())
