"""A dev panel that lives inside the running client.

Batch -1 of PLAN_B: prove that we can build our own UI at runtime -- draw it,
scroll it, click it, fire real protocol commands from it, and render the replies
-- without touching the game's own panels or the APK.

Everything below was established on device; the comments name the trap, because
each one cost a failed attempt.

Run:
  ~/pkq-venv/bin/python -u tools/frida_dev_panel.py
  ~/pkq-venv/bin/python -u tools/frida_dev_panel.py --remove

## The four things that make it work

1. All node creation must happen **synchronously inside Interceptor.onEnter** on
   the GL thread.  From the script's top level, and also from `setImmediate`
   inside the hook (that hops back to Frida's JS thread), `CCLabelTTF::create`
   aborts: the Android text path goes through JNI and `FindClass` resolves
   against the boot classpath, so `org.cocos2dx.lib.Cocos2dxBitmap` is not
   found.

2. A clickable item needs **no C++ member-function pointer**.  Cocos2d menu
   items are normally built with a target + selector, which we cannot synthesise
   from JS.  Instead build the item with a NULL target/selector -- `activate()`
   then does nothing on its own -- and hook `CCMenuItem::activate()`, matching
   `this` against our item pointer.  A real touch then runs our JS.

3. We send with our own frame rather than calling a manager's `cs_*` method,
   because most of those managers have no exported `getInstance()`; the frame
   layout comes straight out of the decompiled builders:
       req = operator new(0x40); CCObject::CCObject(req);
       *(void**)req          = &SocketRequest_vtable;
       *(SerBuffer**)(req+0x18) = buf;
       *(u16*)(req+0x20)     = <expected reply cmd>;
       SerBuffer::WriteBegin/WriteUINT8(0)/WriteUINT16(cmd)/WriteEnd
       SocketClient::Send(SocketClient::getInstance(), req);
       (*(void(**)(void*))(*(void**)req + 0x18))(req);   // release

4. Reading a reply does not need to understand the handler: `SerBuffer` keeps
   `+0x08` = data start, `+0x10` = data end, `+0x20` = u32 read position
   (`SerBuffer::ReadUINT16` computes `end - start - pos` as "remaining"), so at
   handler entry we can peek the bytes the handler is about to consume.  Note
   the wire is **big-endian**: the client swaps every integer after reading.

## Layout

Design space is 640x1222.5 (CCEGLView frameSize 1080x2063, uniform 1.6875).
The panel sits at (320, 980) so it stays clear of the middle of the screen,
where the 光环 assistant overlay is composited above every cocos2d node and
swallows taps.
"""
import argparse
import re
import subprocess
import sys
import time

import frida

PACKAGE = 'net.crimoon.pm.quickgame'
TAG = 0x504E4C          # 'PNL'

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;

// --- cocos2d entry points (offsets are vaddrs from artifacts/allsyms.txt) ---
const drawScene     = base.add(0x1f36748);   // CCDirector::drawScene, the GL-thread hook
const sharedDir     = new NativeFunction(base.add(0x1f35100), 'pointer', []);
const labelCreate   = new NativeFunction(base.add(0x1f4b180), 'pointer', ['pointer','pointer','float']);
const labelSet      = new NativeFunction(base.add(0x1f4ab28), 'void', ['pointer','pointer']);
const menuCreate    = new NativeFunction(base.add(0x1f55094), 'pointer', []);
const itemCreate    = new NativeFunction(base.add(0x1f56ba0), 'pointer', ['pointer','pointer','pointer']);
const setPosition   = new NativeFunction(base.add(0x1f2b404), 'void', ['pointer','float','float']);
const addChild      = new NativeFunction(base.add(0x1f2b9dc), 'void', ['pointer','pointer','int','int']);
const getChildByTag = new NativeFunction(base.add(0x1f2b6cc), 'pointer', ['pointer','int']);
const removeChild   = new NativeFunction(base.add(0x1f2b918), 'void', ['pointer','pointer','bool']);
const activate      = base.add(0x1f560cc);   // CCMenuItem::activate()

// --- protocol plumbing ---
const operatorNew   = new NativeFunction(base.add(0x21e6604), 'pointer', ['uint']);
const ccoCtor       = new NativeFunction(base.add(0x1f31c54), 'void', ['pointer']);
const sockInstance  = new NativeFunction(base.add(0x112a268), 'pointer', []);
const sockSend      = new NativeFunction(base.add(0x1129d70), 'void', ['pointer','pointer']);
const writeBegin    = new NativeFunction(base.add(0x11289b0), 'void', ['pointer']);
const writeU8       = new NativeFunction(base.add(0x1128a74), 'void', ['pointer','uint']);
const writeU16      = new NativeFunction(base.add(0x1128b08), 'void', ['pointer','uint']);
const writeEnd      = new NativeFunction(base.add(0x1128a40), 'void', ['pointer']);

// Ghidra address 0x29f78b0 is imageBase(0x100000) + vaddr, so the runtime
// offset is the difference -- hard-coding the Ghidra number would jump into
// unmapped memory.
const SOCKETREQ_VTABLE = base.add(0x28f78b0);

const TAG = __TAG__;          // label panel
const TAG_MENU = __TAG__ + 1; // menus, kept on the scene directly (see below)
const MODE = '__MODE__';
const CMD_MAIL = 0x2C9C, RPY_MAIL = 0x2C9D;
const CMD_TASK = 0x4E87, RPY_TASK = 0x4E88;
const CMD_DEX  = 0x2D59, RPY_DEX  = 0x2D5A;

const keep = [];              // pin C strings; labels borrow the pointers
function cstr(s) { const p = Memory.allocUtf8String(s); keep.push(p); return p; }

let done = false;
let scene = null;
let items = {};               // name -> CCMenuItemLabel*
let lines = [];               // CCLabelTTF* output rows
const log = [];              // rolling reply history
const PAGE = 6;
let page = 0;

function buildLabel(text, x, y, size, parent) {
  const l = labelCreate(cstr(text), cstr('hyxzyj.ttf'), size);
  setPosition(l, x, y);
  addChild(parent, l, 1, 0);
  return l;
}

function buildItem(text, x, y, name, parent) {
  const l = labelCreate(cstr(text), cstr('hyxzyj.ttf'), 30);
  const it = itemCreate(l, ptr(0), ptr(0));   // NULL target/selector on purpose
  setPosition(it, x, y);
  addChild(parent, it, 0, 0);
  items[name] = it;
  return it;
}

// --- build the reply frame and hand it to the client's own socket -----------
function fire(cmd, reply) {
  const req = operatorNew(0x40);
  ccoCtor(req);
  req.writePointer(SOCKETREQ_VTABLE);
  const buf = operatorNew(0x28);
  for (let o = 0; o < 0x28; o += 4) buf.add(o).writeU32(0);
  req.add(0x18).writePointer(buf);
  req.add(0x20).writeU16(0);
  req.add(0x28).writeU64(0);
  req.add(0x30).writeU64(0);
  req.add(0x38).writeU64(0);

  writeBegin(buf);
  writeU8(buf, 0);                 // mode byte
  writeU16(buf, cmd);
  writeEnd(buf);
  req.add(0x20).writeU16(reply);   // expected reply command

  sockSend(sockInstance(), req);
  // The builders release the request themselves through vtable+0x18; skipping
  // it leaks one request per click, which is fine for a dev panel but is also
  // what a long-lived panel would have to fix.
  const release = new NativeFunction(req.readPointer().add(0x18).readPointer(),
                                     'void', ['pointer']);
  release(req);
}

// --- peek the reply bytes the handler is about to consume -------------------
function peek(sb) {
  try {
    const start = sb.add(0x08).readPointer();
    const end   = sb.add(0x10).readPointer();
    const pos   = sb.add(0x20).readU32();
    const n = Math.min(end.sub(start).toInt32() - pos, 32);
    if (n <= 0) return '<empty>';
    const bytes = [];
    for (let i = 0; i < n; i++) bytes.push(start.add(pos).add(i).readU8());
    return n + 'B ' + bytes.map(b => ('0' + b.toString(16)).slice(-2)).join(' ')
           + '  ' + decodeTail(bytes);
  } catch (e) { return '<peek failed: ' + e.message + '>'; }
}

// Every integer on the wire is big-endian (SerBuffer swaps after reading), so a
// payload of N shorts reads as N big-endian pairs; show them to make the panel
// show something semantic instead of only hex.
function decodeTail(bytes) {
  const parts = [];
  for (let i = 0; i + 1 < bytes.length && parts.length < 8; i += 2)
    parts.push((bytes[i] << 8) | bytes[i + 1]);
  return '[' + parts.join(',') + ']';
}

function push(line) {
  log.unshift(line);
  if (log.length > 40) log.pop();
  page = 0;
  render();
}

// Exposed so the driver can assert on what the panel is showing instead of
// eyeballing a screenshot: the visible rows must always be
// log.slice(page*PAGE, page*PAGE+PAGE), and the log must contain the replies.
rpc.exports = {
  state: function () {
    return { page: page, log: log.slice(0, 40),
             visible: log.slice(page * PAGE, page * PAGE + PAGE) };
  },
  fire: function (cmdHex, replyHex) {
    fire(parseInt(cmdHex, 16), parseInt(replyHex, 16));
    return true;
  }
};

function render() {
  const slice = log.slice(page * PAGE, page * PAGE + PAGE);
  for (let i = 0; i < lines.length; i++) {
    const text = slice[i] === undefined ? '-' : slice[i];
    labelSet(lines[i], cstr(text.length > 34 ? text.slice(0, 34) : text));
  }
}

function drain(scene, tag) {
  let n = 0;
  for (let i = 0; i < 16; i++) {
    const node = getChildByTag(scene, tag);
    if (node.isNull()) break;
    removeChild(scene, node, 1);
    n++;
  }
  return n;
}

function removeAll() {
  const scene = sharedDir().add(0xb0).readPointer();
  const removed = drain(scene, TAG) + drain(scene, TAG_MENU) + drain(scene, TAG_MENU + 1);
  const gone = getChildByTag(scene, TAG).isNull()
            && getChildByTag(scene, TAG_MENU).isNull()
            && getChildByTag(scene, TAG_MENU + 1).isNull();
  send({ ok: gone, mode: 'remove', removed: removed, lines: log.length });
}

const listener = Interceptor.attach(drawScene, { onEnter() {
  if (done) return;
  done = true;
  try { listener.detach(); } catch (e) {}
  try {
    if (MODE === 'remove') { removeAll(); return; }
    scene = sharedDir().add(0xb0).readPointer();
    if (scene.isNull()) return send({ ok: false, why: 'no running scene' });

    // Re-running the tool must not stack panels: drop ours first, then build.
    drain(scene, TAG); drain(scene, TAG_MENU); drain(scene, TAG_MENU + 1);
    const panel = new NativeFunction(base.add(0x1f2b60c), 'pointer', [])();
    setPosition(panel, 320.0, 980.0);
    addChild(scene, panel, 9999, TAG);
    buildLabel('PKQ DEV PANEL', 0, 150, 32, panel);
    for (let i = 0; i < PAGE; i++) lines.push(buildLabel('-', 0, -40 - i * 34, 26, panel));

    // The two menus go straight onto the scene, NOT into the panel: a CCMenu
    // nested inside a plain CCNode never received a touch here (the panel drew
    // fine and every tap was ignored), while a menu added directly to the
    // running scene works.  Root cause was not chased further -- menus on the
    // scene with absolute positions cost nothing.
    const menuA = menuCreate();
    addChild(scene, menuA, 9998, TAG_MENU);
    setPosition(menuA, 320.0, 1070.0);
    buildItem('[ mail ]', -110, 0, 'mail', menuA);
    buildItem('[ task ]', 0, 0, 'task', menuA);
    buildItem('[ dex ]', 110, 0, 'dex', menuA);

    const menuB = menuCreate();
    addChild(scene, menuB, 9998, TAG_MENU + 1);
    setPosition(menuB, 320.0, 1010.0);
    buildItem('[ up ]', -110, 0, 'up', menuB);
    buildItem('[ down ]', 110, 0, 'down', menuB);

    // Dispatch clicks: activate() runs on the touched item, and ours do nothing
    // on their own because the listener is NULL.
    Interceptor.attach(activate, { onEnter() {
      const self = this.context.x0;
      try {
        if (self.equals(items.mail))  { fire(CMD_MAIL, RPY_MAIL); push('> 0x2c9c sent'); }
        else if (self.equals(items.task)) { fire(CMD_TASK, RPY_TASK); push('> 0x4e87 sent'); }
        else if (self.equals(items.dex))  { fire(CMD_DEX,  RPY_DEX);  push('> 0x2d59 sent'); }
        else if (self.equals(items.up))   { page = Math.max(0, page - 1); render(); }
        else if (self.equals(items.down)) {
          if ((page + 1) * PAGE < log.length) { page++; render(); }
        }
      } catch (e) { push('! ' + e.message); }
    }});

    // Reply handlers: entry is right after the dispatcher consumed the command
    // id, so a peek shows exactly the payload.
    const hooks = [
      [0x1d80d2c, '0x2c9d mail_unread'],
      [0x1bfb170, '0x4e88 task_info'],
      [0x1b8e7c8, '0x2d5a pokedex_info'],
    ];
    for (const [off, name] of hooks) {
      Interceptor.attach(base.add(off), { onEnter() {
        const sb = this.context.x1;
        push('<' + name + ' ' + peek(sb) + '>');
      }});
    }

    push('panel ready');
    send({ ok: true, mode: 'create', scene: scene.toString(), panel: panel.toString(),
           items: Object.keys(items).length, lines: lines.length });
  } catch (e) { send({ ok: false, why: e.message, stack: String(e.stack).slice(0, 300) }); }
}});
"""


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument('--remove', action='store_true', help='tear the panel down')
    ap.add_argument('--screenshot', default='/tmp/pkq_dev_panel.png')
    ap.add_argument('--no-screenshot', action='store_true')
    ap.add_argument('--tap', default=None,
                    help='comma separated design-space points to tap after load, '
                         'e.g. "210,1070" (mail button)')
    ap.add_argument('--hold', type=float, default=2.0)
    ap.add_argument('--assert-taps', default=None,
                    help='comma separated command ids expected in the log, '
                         'e.g. 2c9c,4e87,2d59')
    args = ap.parse_args()

    pid = subprocess.run(['adb', 'shell', 'pidof', PACKAGE],
                         capture_output=True, text=True, timeout=30).stdout.strip()
    if not pid:
        print('no pid: is the client running?')
        return 1

    dev = frida.get_usb_device(timeout=15)
    session = dev.attach(int(pid.split()[0]))
    messages = []
    script = session.create_script(
        SCRIPT.replace('__TAG__', str(TAG))
              .replace('__MODE__', 'remove' if args.remove else 'create'))
    script.on('message', lambda m, _d: messages.append(m.get('payload', m)))
    script.load()
    for _ in range(50):
        if messages:
            break
        time.sleep(0.2)

    if not messages or not isinstance(messages[-1], dict):
        print('no payload: %r' % (messages,))
        return 1
    result = messages[-1]
    for k in ('mode', 'ok', 'why', 'scene', 'panel', 'items', 'lines', 'stack'):
        if k in result:
            print('%-8s %s' % (k, result[k]))

    if args.tap and not args.remove:
        # design -> device: x * 1.6875, y = 145 + 2063 - y * 1.6875
        for point in args.tap.split():
            dx, dy = (float(v) for v in point.split(','))
            dev_x = round(dx * 1.6875)
            dev_y = round(145 + 2063 - dy * 1.6875)
            print('tap design=(%.0f,%.0f) -> device=(%d,%d)' % (dx, dy, dev_x, dev_y))
            subprocess.run(['adb', 'shell', 'input', 'tap', str(dev_x), str(dev_y)])
            time.sleep(args.hold)

    if not args.remove:
        state = script.exports_sync.state()
        print('page        %d' % state['page'])
        print('log         %d entries' % len(state['log']))
        for row in state['visible']:
            print('   | %s' % row)
        if args.assert_taps:
            want = [int(v, 16) for v in args.assert_taps.split(',')]
            sent = sum(1 for r in state['log'] if r.startswith('>'))
            got = sum(1 for r in state['log'] if r.startswith('<'))
            ok = sent >= len(want) and got >= len(want)
            print('assert      sent=%d replies=%d want>=%d -> %s'
                  % (sent, got, len(want), 'PASS' if ok else 'FAIL'))
            if not ok:
                return 1

    time.sleep(1)
    if not args.no_screenshot:
        subprocess.run(['adb', 'exec-out', 'screencap', '-p'],
                       stdout=open(args.screenshot, 'wb'), timeout=60)
        print('screenshot  %s' % args.screenshot)
    return 0 if result.get('ok') else 1


if __name__ == '__main__':
    sys.exit(main())
