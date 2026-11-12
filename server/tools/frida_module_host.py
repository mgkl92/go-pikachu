"""Module host: a data-driven self-built panel inside the running client.

Batch 4's prerequisite (PLAN_B.md §3). `tools/frida_dev_panel.py` (batch -1) proved
that we can draw, click, scroll, send frames and render replies from inside the
client, but every command was hard-coded in its JS blob. This tool turns that
proof into a host: the panel is built from `tools/modules/<name>.json`, so adding
a self-built screen costs one JSON file, not a rewrite.

Run:
  ~/pkq-venv/bin/python -u tools/frida_module_host.py --module mail
  ~/pkq-venv/bin/python -u tools/frida_module_host.py --module home --press info
  ~/pkq-venv/bin/python -u tools/frida_module_host.py --module home --press info \
      --expect home_info --screenshot /tmp/home.png
  ~/pkq-venv/bin/python -u tools/frida_module_host.py --remove

## Module spec (`tools/modules/<name>.json`)

    name     short id, shown in the logs
    title    panel title
    entry    label of the floating entry button (omit for none)
    note     free text, printed by this tool before it attaches
    buttons  [{label, cmd, reply, payload}]   cmd/reply are hex without 0x,
                                              payload is a hex *byte* string
                                              (empty for a bodyless request)
    replies  [{cmd, name, handler, decode}]   handler is the runtime offset of the
                                              client's handler function, so the host
                                              can peek the payload it is about to
                                              read; `decode` is optional and falls
                                              back to big-endian u16 words

`decode` is a cursor over the payload bytes: `{"t": "u8"|"u16"|"u32"|"u64"|"string",
"k": "key"}` appends a `key=value` pair, `{"t": "skip", "n": N}` advances, and
`{"t": "repeat", "count": "key"|N, "fields": [...]}` walks a nested array.

## The five traps (each one cost a failed attempt; see CLIENT_HARNESS.md §9.2)

1. Node creation must run synchronously inside `Interceptor.onEnter` on the GL
   thread; from Frida's JS thread `CCLabelTTF::create` aborts (JNI `FindClass`).
2. Clicks need no C++ member-function pointer: build the item with a NULL
   target/selector and hook `CCMenuItem::activate()`, matching `this`.
3. A `CCMenu` nested in a plain `CCNode` never receives touches here, so the
   button menus hang off the running scene with absolute design coordinates.
4. Another menu of the same priority can steal the touches, so the host always
   removes its own nodes before building.
5. Frames are built by hand (the managers have no exported `getInstance()`), and
   the wire is big-endian: SerBuffer swaps every integer.
"""
import argparse
import json
import os
import subprocess
import sys
import time

import frida

PACKAGE = 'net.crimoon.pm.quickgame'
TAG = 0x4D4F44          # 'MOD'; the host owns TAG .. TAG+9
MODULE_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'modules')

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;

// --- cocos2d entry points (runtime offsets = Ghidra vaddr - imageBase 0x100000) ---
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
const nodeCreate    = new NativeFunction(base.add(0x1f2b60c), 'pointer', []);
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
const SOCKETREQ_VTABLE = base.add(0x28f78b0);

const SPEC = __SPEC__;
const MODE = '__MODE__';
const TAG_BASE = __TAG__;
const TAGS = [TAG_BASE, TAG_BASE+1, TAG_BASE+2, TAG_BASE+3, TAG_BASE+4,
              TAG_BASE+5, TAG_BASE+6, TAG_BASE+7, TAG_BASE+8, TAG_BASE+9];
const PAGE = 6;
const PANEL_X = 320.0, PANEL_Y = 980.0;

const keep = [];
function cstr(s) { const p = Memory.allocUtf8String(s); keep.push(p); return p; }

let built = false;
let buttons = [];      // [{label, name, cmd, reply, payload}], rebuilt with the panel
let items = {};        // name -> item pointer
let places = {};       // name -> [designX, designY]
let lines = [];        // output label pointers
let log = [];
let page = 0;

function buildLabel(text, x, y, size, parent) {
  const l = labelCreate(cstr(text), cstr('hyxzyj.ttf'), size);
  setPosition(l, x, y);
  addChild(parent, l, 1, 0);
  return l;
}

function buildItem(text, x, y, name, parent, size) {
  const l = labelCreate(cstr(text), cstr('hyxzyj.ttf'), size || 28);
  const it = itemCreate(l, ptr(0), ptr(0));   // NULL target/selector on purpose
  setPosition(it, x, y);
  addChild(parent, it, 0, 0);
  items[name] = it;
  return it;
}

function fire(cmd, reply, payloadHex) {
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
  // The payload is written one byte at a time: every integer on the wire is
  // big-endian, so a byte list is the most general form (it can also encode a
  // u32 as two u16 halves and a string's u16 length prefix).
  for (let i = 0; payloadHex && i + 2 <= payloadHex.length; i += 2)
    writeU8(buf, parseInt(payloadHex.substr(i, 2), 16));
  writeEnd(buf);
  req.add(0x20).writeU16(reply);

  sockSend(sockInstance(), req);
  const release = new NativeFunction(req.readPointer().add(0x18).readPointer(),
                                     'void', ['pointer']);
  release(req);
}

function peekBytes(sb, limit) {
  const start = sb.add(0x08).readPointer();
  const end   = sb.add(0x10).readPointer();
  const pos   = sb.add(0x20).readU32();
  const avail = end.sub(start).toInt32() - pos;
  const n = Math.min(avail, limit || 1024);
  const out = [];
  for (let i = 0; i < n; i++) out.push(start.add(pos).add(i).readU8());
  return out;
}

function hexOf(bytes, limit) {
  const n = Math.min(bytes.length, limit === undefined ? 24 : limit);
  return bytes.slice(0, n).map(b => ('0' + b.toString(16)).slice(-2)).join(' ')
         + (bytes.length > n ? ' ...' : '');
}

function words16(bytes) {
  const parts = [];
  for (let i = 0; i + 1 < bytes.length && parts.length < 10; i += 2)
    parts.push((bytes[i] << 8) | bytes[i + 1]);
  return '[' + parts.join(',') + ']';
}

// Cursor decoder for a reply spec: see the module spec section of the docstring.
function decode(bytes, spec) {
  let p = 0;
  const kv = [];
  const rows = [];
  const vars = {};
  function take(t) {
    // A short payload (a failure reply is one byte) must not decode into NaN:
    // past the end the cursor returns 0 and stops advancing.
    if (t === 'u8')  { if (p + 1 > bytes.length) return 0; const v = bytes[p]; p += 1; return v; }
    if (t === 'u16') { if (p + 2 > bytes.length) return 0;
                       const v = (bytes[p] << 8) | bytes[p+1]; p += 2; return v; }
    if (t === 'u32') {
      if (p + 4 > bytes.length) return 0;
      const v = ((bytes[p] << 24) | (bytes[p+1] << 16) | (bytes[p+2] << 8) | bytes[p+3]) >>> 0;
      p += 4;
      return v;
    }
    // u64 exists because several frames carry one (island HP is the first): JS
    // numbers are exact up to 2^53, which covers every value these tables and
    // this server produce.
    if (t === 'u64') {
      if (p + 8 > bytes.length) return 0;
      const hi = ((bytes[p] << 24) | (bytes[p+1] << 16) | (bytes[p+2] << 8) | bytes[p+3]) >>> 0;
      const lo = ((bytes[p+4] << 24) | (bytes[p+5] << 16) | (bytes[p+6] << 8) | bytes[p+7]) >>> 0;
      p += 8;
      return hi * 4294967296 + lo;
    }
    if (t === 'string') {
      const n = (bytes[p] << 8) | bytes[p+1]; p += 2;
      let s = '';
      for (let i = 0; i < n && p < bytes.length; i++, p++) s += String.fromCharCode(bytes[p]);
      return s;
    }
    return 0;
  }
  function walk(fields, obj) {
    for (const f of fields) {
      if (p >= bytes.length) return;
      if (f.t === 'skip') { p += f.n || 0; continue; }
      if (f.t === 'repeat') {
        const count = typeof f.count === 'number' ? f.count : (vars[f.count] || 0);
        for (let i = 0; i < count && p < bytes.length; i++) {
          const row = {};
          walk(f.fields, row);
          rows.push(row);
        }
        continue;
      }
      const v = take(f.t);
      if (obj) obj[f.k] = v; else vars[f.k] = v;
      kv.push(f.k + '=' + v);
    }
  }
  walk(spec, null);
  let text = kv.join(' ');
  if (rows.length) {
    text += ' rows=' + JSON.stringify(rows.slice(0, 4));
    if (rows.length > 4) text += ' +' + (rows.length - 4);
  }
  return text;
}

function push(line) {
  log.unshift(line);
  if (log.length > 60) log.pop();
  page = 0;
  render();
}

// rpc exports run on Frida's JS thread, where every cocos2d call (labelSet
// included) aborts on the JNI lookup -- trap 1 in the docstring. A manual --fire
// therefore only records the line; the reply hook, which runs on the client's own
// thread, renders it together with the answer.
function pushDeferred(line) {
  log.unshift(line);
  if (log.length > 60) log.pop();
  page = 0;
}

function render() {
  const slice = log.slice(page * PAGE, page * PAGE + PAGE);
  for (let i = 0; i < lines.length; i++) {
    const raw = slice[i] === undefined ? '-' : slice[i];
    labelSet(lines[i], cstr(raw.length > 34 ? raw.slice(0, 34) : raw));
  }
}

function drainTag(scene, tag) {
  let n = 0;
  for (let i = 0; i < 16; i++) {
    const node = getChildByTag(scene, tag);
    if (node.isNull()) break;
    removeChild(scene, node, 1);
    n++;
  }
  return n;
}

// The panel owns TAGS[0..7]; the floating entry button owns TAGS[8] and has to
// survive a panel rebuild, otherwise closing/reopening the panel loses it.
const PANEL_TAGS = TAGS.slice(0, 8);
const ENTRY_TAG = TAGS[8];

function removePanel(scene) {
  let n = 0;
  for (const tag of PANEL_TAGS) n += drainTag(scene, tag);
  // Keep the entry button's pointers: closing the panel must not lose the way
  // back in (its node lives under ENTRY_TAG and is not drained here).
  const entryItem = items['__entry__'];
  const entryPlace = places['__entry__'];
  items = {}; places = {}; lines = []; log = []; page = 0; built = false;
  if (entryItem) { items['__entry__'] = entryItem; places['__entry__'] = entryPlace; }
  return n;
}

function removeAll(scene) {
  const n = removePanel(scene) + drainTag(scene, ENTRY_TAG);
  return n;
}

function menuRow(scene, tag, y, buttons) {
  const menu = menuCreate();
  addChild(scene, menu, 9998, tag);
  setPosition(menu, PANEL_X, y);
  const step = 118, n = buttons.length;
  buttons.forEach(function (b, k) {
    const dx = (k - (n - 1) / 2) * step;
    buildItem(b.label, dx, 0, b.name, menu);
    places[b.name] = [PANEL_X + dx, y];
  });
}

// "[ info ]" -> "info", so --press info addresses the button by what the player
// sees on screen rather than by a coordinate or a command id.
function slug(label) {
  const s = String(label).replace(/[\[\]\s()]/g, '').toLowerCase();
  return s.length ? s : 'x';
}

function buildPanel(scene) {
  removePanel(scene);
  const panel = nodeCreate();
  setPosition(panel, PANEL_X, PANEL_Y);
  addChild(scene, panel, 9999, TAG_BASE);
  buildLabel(SPEC.title || 'PKQ MODULE', 0, 160, 30, panel);
  for (let i = 0; i < PAGE; i++) lines.push(buildLabel('-', 0, -40 - i * 34, 24, panel));

  const seen = {};
  buttons = SPEC.buttons.map(function (b) {
    let name = slug(b.label);
    if (seen[name]) name += '_' + b.cmd;
    seen[name] = true;
    return { label: b.label, name: name, cmd: b.cmd, reply: b.reply,
             payload: b.payload || '' };
  });
  buttons.push({ label: '[ up ]',   name: 'up',   title: '[ up ]' });
  buttons.push({ label: '[ down ]', name: 'down', title: '[ down ]' });

  // At most four per row so a 28pt label still fits the 640pt design width.
  const rows = [];
  for (let i = 0; i < buttons.length; i += 4) rows.push(buttons.slice(i, i + 4));
  rows.forEach(function (row, i) { menuRow(scene, TAGS[1 + i], 1090 - i * 58, row); });

  built = true;
  push('module ' + SPEC.name + ' ready');
  return panel;
}

function buildEntry(scene) {
  const menu = menuCreate();
  addChild(scene, menu, 9997, ENTRY_TAG);
  setPosition(menu, 545.0, 900.0);
  buildItem(SPEC.entry, 0, 0, '__entry__', menu, 26);
  places['__entry__'] = [545.0, 900.0];
}

// Reply hooks: the offset is the client handler's entry, which is exactly where
// the dispatcher has consumed the command id, so the peek shows the payload.
const hookFns = [];
function installHooks() {
  for (const r of (SPEC.replies || [])) {
    const off = base.add(parseInt(r.handler, 16));
    hookFns.push(Interceptor.attach(off, { onEnter() {
      try {
        const bytes = peekBytes(this.context.x1, 1024);
        const body = r.decode ? decode(bytes, r.decode) : words16(bytes);
        push('<' + r.name + ' ' + bytes.length + 'B ' + hexOf(bytes) + ' ' + body + '>');
      } catch (e) { push('! ' + r.name + ': ' + e.message); }
    }}));
  }
}

function installClickHook() {
  Interceptor.attach(activate, { onEnter() {
    const self = this.context.x0;
    try {
      if (items['__entry__'] && self.equals(items['__entry__'])) {
        const scene = sharedDir().add(0xb0).readPointer();
        if (built) { removePanel(scene); push('panel closed'); }
        else { buildPanel(scene); }
        return;
      }
      for (const b of buttons) {
        if (items[b.name] && self.equals(items[b.name])) {
          fire(parseInt(b.cmd, 16), parseInt(b.reply, 16), b.payload || '');
          push('> 0x' + b.cmd + ' sent');
          return;
        }
      }
      if (items.up && self.equals(items.up))   { page = Math.max(0, page - 1); render(); }
      if (items.down && self.equals(items.down)) {
        if ((page + 1) * PAGE < log.length) { page++; render(); }
      }
    } catch (e) { push('! ' + e.message); }
  }});
}

rpc.exports = {
  state: function () {
    return { page: page, log: log.slice(0, 60),
             visible: log.slice(page * PAGE, page * PAGE + PAGE),
             places: places, built: built, items: Object.keys(items) };
  },
  fire: function (cmdHex, replyHex, payloadHex) {
    fire(parseInt(cmdHex, 16), parseInt(replyHex, 16), payloadHex || '');
    pushDeferred('> 0x' + cmdHex + ' sent');
    return true;
  }
};

const listener = Interceptor.attach(drawScene, { onEnter() {
  try { listener.detach(); } catch (e) {}
  try {
    const scene = sharedDir().add(0xb0).readPointer();
    if (MODE === 'remove') {
      const removed = removeAll(scene);
      for (const h of hookFns) { try { h.detach(); } catch (e) {} }
      send({ ok: true, mode: 'remove', removed: removed });
      return;
    }
    if (scene.isNull()) return send({ ok: false, why: 'no running scene' });
    installClickHook();
    installHooks();
    // Panel first: buildPanel resets the panel-side bookkeeping (items/places),
    // so the entry button has to be added afterwards to keep its place.
    const panel = buildPanel(scene);
    if (SPEC.entry) buildEntry(scene);
    send({ ok: true, mode: 'create', scene: scene.toString(), panel: panel.toString(),
           items: Object.keys(items).length, lines: lines.length,
           places: places });
  } catch (e) { send({ ok: false, why: e.message, stack: String(e.stack).slice(0, 300) }); }
}});
"""


def load_spec(name: str) -> dict:
    path = os.path.join(MODULE_DIR, name + '.json')
    if not os.path.exists(path):
        raise SystemExit('no such module: %s (looked for %s)' % (name, path))
    with open(path, encoding='utf-8') as handle:
        spec = json.load(handle)
    spec['name'] = spec.get('name', name)
    for button in spec.get('buttons', []):
        for key in ('label', 'cmd', 'reply'):
            if key not in button:
                raise SystemExit('module %s: button %r lacks %r' % (name, button, key))
        for key in ('cmd', 'reply'):
            int(button[key], 16)
        payload = button.get('payload', '')
        if payload and (len(payload) % 2 or any(c not in '0123456789abcdefABCDEF' for c in payload)):
            raise SystemExit('module %s: payload %r is not a hex byte string' % (name, payload))
    for reply in spec.get('replies', []):
        for key in ('cmd', 'name', 'handler'):
            if key not in reply:
                raise SystemExit('module %s: reply %r lacks %r' % (name, reply, key))
        int(reply['handler'], 16)
    return spec


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument('--module', default='mail', help='module under tools/modules/')
    ap.add_argument('--remove', action='store_true', help='tear the panel down')
    ap.add_argument('--press', default=None,
                    help='comma separated button labels to press, e.g. "info" or '
                         '"unread"; "entry" toggles the floating entry button')
    ap.add_argument('--fire', default=None,
                    help='send a frame by hand: "cmd:reply[:payload]" with hex ids, '
                         'e.g. 5143:5144:00000006 (no button needed)')
    ap.add_argument('--expect', default=None,
                    help='comma separated reply names that must appear in the log')
    ap.add_argument('--screenshot', default=None)
    ap.add_argument('--hold', type=float, default=2.0)
    ap.add_argument('--keep', action='store_true', help='leave the panel in place')
    args = ap.parse_args()

    spec = load_spec(args.module)
    if spec.get('note'):
        print('note     %s' % spec['note'])

    pid = subprocess.run(['adb', 'shell', 'pidof', PACKAGE],
                         capture_output=True, text=True, timeout=30).stdout.strip()
    if not pid:
        print('no pid: is the client running?')
        return 1

    dev = frida.get_usb_device(timeout=15)
    session = dev.attach(int(pid.split()[0]))
    messages = []
    script = session.create_script(
        SCRIPT.replace('__SPEC__', json.dumps(spec, ensure_ascii=False))
              .replace('__MODE__', 'remove' if args.remove else 'create')
              .replace('__TAG__', str(TAG)))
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
    for key in ('mode', 'ok', 'why', 'scene', 'panel', 'items', 'lines', 'removed', 'stack'):
        if key in result:
            print('%-8s %s' % (key, result[key]))
    if not result.get('ok'):
        return 1
    if args.remove:
        return 0

    places = result.get('places', {})

    def tap_design(dx: float, dy: float) -> None:
        # design -> device: x * 1.6875, y = 145 + 2063 - y * 1.6875
        dev_x = round(dx * 1.6875)
        dev_y = round(145 + 2063 - dy * 1.6875)
        print('tap      design=(%.0f,%.0f) -> device=(%d,%d)' % (dx, dy, dev_x, dev_y))
        subprocess.run(['adb', 'shell', 'input', 'tap', str(dev_x), str(dev_y)])
        time.sleep(args.hold)

    if args.fire:
        for want in args.fire.split(','):
            parts = want.split(':')
            if len(parts) < 2:
                print('fire     bad spec %r, want cmd:reply[:payload]' % want)
                return 1
            payload = parts[2] if len(parts) > 2 else ''
            script.exports_sync.fire(parts[0], parts[1], payload)
            print('fire     0x%s -> 0x%s payload=%r' % (parts[0], parts[1], payload))
            time.sleep(args.hold)

    if args.press:
        for want in args.press.split(','):
            want = want.strip()
            if not want:
                continue
            key = '__entry__' if want == 'entry' else want.lower()
            point = places.get(key)
            if point is None:
                print('press    no button named %r; have %s'
                      % (want, sorted(places)))
                return 1
            tap_design(point[0], point[1])

    state = script.exports_sync.state()
    print('page     %d' % state['page'])
    print('built    %s' % state['built'])
    print('items    %s' % ','.join(sorted(state['items'])))
    for row in state['visible']:
        print('   | %s' % row)

    if args.expect:
        wanted = [w.strip() for w in args.expect.split(',') if w.strip()]
        missing = [w for w in wanted
                   if not any(row.startswith('<' + w + ' ') for row in state['log'])]
        print('expect   %s -> %s' % (','.join(wanted), 'PASS' if not missing else
                                     'FAIL missing ' + ','.join(missing)))
        if missing:
            return 1

    if not args.keep:
        script.exports_sync.state()
    if args.screenshot:
        subprocess.run(['adb', 'exec-out', 'screencap', '-p'],
                       stdout=open(args.screenshot, 'wb'), timeout=60)
        print('shot     %s' % args.screenshot)
    return 0


if __name__ == '__main__':
    sys.exit(main())
