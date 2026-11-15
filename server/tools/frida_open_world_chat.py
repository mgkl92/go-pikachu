"""Open the client's own world-message panel (PM_LayerMsgPanel) without an entry.

Batch 5 slice 2 left one debt: the 主城 bubble (`1010,1810`) opens
`PM_LayerRoomChatMain` (the voice room), so `PM_TalkDataSource` was never
constructed and 0x3141 had no handler — the client dropped every pushed world
line. `PM_TalkDataSource::createWorldMsgPanel @0x1bf463c` has no static caller in
this build, so the level system cannot reach it by tapping.

This tool drives the client's own code instead of faking a panel:

  1. hook `CCDirector::drawScene` (the GL thread) and wait for the scene;
  2. construct one `PM_TalkDataSource` and keep it alive on an invisible marker
     node, so re-running this tool reuses the same data source;
  3. call `onLoadingScene()` (it sends `cs_talk_recent_list` 0x3140 for the
     世界/公会 channels) when the ring is still empty;
  4. sanitize the row strings, trim the data source to the newest row, call
     `createWorldMsgPanel()` and `addChild` the returned `PM_LayerMsgPanel`;
  5. keep a 0x3141 hook that decodes the pushed rows, sanitizes/trims them and
     rebuilds the panel, so lines that arrive while attached show up live.

Two client bugs force the trim/rebuild (see `M25_CHAT.md` §4):

  * the row strings are single-pointer COW `std::string`s whose `assign` does
    not leave room for a trailing NUL; `PM_NodeMsgUnit::onResetWnd` hands the
    data straight to `CCLabelTTF::setString`, whose `strlen` walks into the next
    heap block and aborts. The tool replaces each string with a malloc'd static
    COW string (refcount -1, leaked on purpose) and forces both title bytes to
    0xFF (`obj_chat_unit1/2.ccbi` has no `m_pTitle`);
  * creating a second `PM_NodeMsgUnit` in the same panel SIGSEGVs on GLThread.
    The panel therefore keeps only `lastObject`: `createWithObject` + `retain`
    replaces the data-source array, and the old panel is retained + removed
    with cleanup=0 (leaked) so the CCB cache never tears a unit down.

## Why the ctor's own registration cannot be used

`PM_TalkDataSource::PM_TalkDataSource @0x1bf3f7c` registers 0x3141/0x313a with a
member-function pointer `{8, 1}` — a virtual slot that is **null** in this build
(`vtable+8` has no relocation), and the handler signature is the old
`(int, SerBuffer*)` while the dispatcher now calls `(CCNode*, SocketResponse*)`.
Letting that registration stand crashes `SocketClient::dispatchResponseCallbacks`
the first time a line arrives (seen as SIGSEGV at pc=0 from GLThread).

So the tool unregisters the two ctor callbacks and installs a tiny ARM64 thunk
(allocated with libc `mmap`, so it survives script unload) that adapts the new
dispatch args to the client's own parser:
`sc_talk_recent_list(this, response->buffer + 5)` for 0x3141 and
`sc_talk_world(this, response->buffer + 5)` for 0x313a. The five skipped bytes are
the `u16 ?, u8 ?, u16 cmd` prefix every current `onServerMsgRecv` resets and
skips. The data source therefore keeps receiving lines after this script exits;
re-running the tool refreshes the panel from its CCArray.

  ~/pkq-venv/bin/python -u tools/frida_open_world_chat.py
  ~/pkq-venv/bin/python -u tools/frida_open_world_chat.py --hold 60
  ~/pkq-venv/bin/python -u tools/frida_open_world_chat.py --fresh   # new ds, empty panel
  ~/pkq-venv/bin/python -u tools/frida_open_world_chat.py --close
"""
import argparse
import subprocess
import sys
import time

import frida

PACKAGE = "net.crimoon.pm.quickgame"
TAG_DS = 0x43485444      # 'CHTD' marker that owns the data source
TAG_PANEL = 0x43485450   # 'CHTP' the PM_LayerMsgPanel node

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
const drawScene     = base.add(0x1f36748);   // CCDirector::drawScene
const sharedDir     = new NativeFunction(base.add(0x1f35100), 'pointer', []);
const addChild      = new NativeFunction(base.add(0x1f2b9dc), 'void',
                                         ['pointer','pointer','int','int']);
const getChildByTag = new NativeFunction(base.add(0x1f2b6cc), 'pointer', ['pointer','int']);
const removeChild   = new NativeFunction(base.add(0x1f2b918), 'void',
                                         ['pointer','pointer','bool']);
const nodeCreate    = new NativeFunction(base.add(0x1f2b60c), 'pointer', []);
const setPosition   = new NativeFunction(base.add(0x1f2b404), 'void',
                                         ['pointer','float','float']);
const setUserData   = new NativeFunction(base.add(0x1f29a24), 'void',
                                         ['pointer','pointer']);
const setVisible    = new NativeFunction(base.add(0x1f299a8), 'void',
                                         ['pointer','bool']);
const getUserData   = new NativeFunction(base.add(0x1f29a1c), 'pointer', ['pointer']);
const arrayCount    = new NativeFunction(base.add(0x1f3311c), 'uint', ['pointer']);
const getChildren   = new NativeFunction(base.add(0x1f29940), 'pointer', ['pointer']);
const operatorNew   = new NativeFunction(base.add(0x21e6604), 'pointer', ['uint']);

const talkCtor      = new NativeFunction(base.add(0x1bf3f7c), 'void', ['pointer']);
const talkLoading   = new NativeFunction(base.add(0x1bf438c), 'void', ['pointer']);
const createPanel   = new NativeFunction(base.add(0x1bf463c), 'pointer', ['pointer']);
const talkRecent    = base.add(0x1bf4454);   // PM_TalkDataSource::sc_talk_recent_list
const talkWorld     = base.add(0x1bf41c4);   // PM_TalkDataSource::sc_talk_world

const sockInstance  = new NativeFunction(base.add(0x112a268), 'pointer', []);
const unregister    = new NativeFunction(base.add(0x112b37c), 'void',
                                         ['pointer','int','pointer']);
const register      = new NativeFunction(base.add(0x112bcec), 'void',
                                         ['pointer','int','pointer','pointer','pointer']);

const objAtIndex    = new NativeFunction(base.add(0x1f3313c), 'pointer',
                                         ['pointer','uint']);
const arrayWithObj  = new NativeFunction(base.add(0x1f334e8), 'pointer', ['pointer']);
const retainObj     = new NativeFunction(base.add(0x1f31a60), 'pointer', ['pointer']);

const libc = Process.getModuleByName('libc.so');
const mmap = new NativeFunction(libc.getExportByName('mmap'), 'pointer',
                                ['pointer','ulong','int','int','int','long']);
const malloc = new NativeFunction(libc.getExportByName('malloc'), 'pointer',
                                  ['ulong']);
const PROT_RWX = 7, MAP_PRIVATE_ANON = 0x22;

const MODE = '__MODE__';
const TAG_DS = __TAG_DS__;
const TAG_PANEL = __TAG_PANEL__;
const PANEL_X = __PANEL_X__;
const PANEL_Y = __PANEL_Y__;

let frames = 0;
let ds = ptr(0);
let panel = ptr(0);
let dirty = false;
let opened = false;

function peekBytes(sb, limit) {
  const start = sb.add(0x08).readPointer();
  const end   = sb.add(0x10).readPointer();
  const pos   = sb.add(0x20).readU32();
  const avail = end.sub(start).toInt32() - pos;
  const n = Math.min(avail, limit || 2048);
  const out = [];
  for (let i = 0; i < n; i++) out.push(start.add(pos).add(i).readU8());
  return out;
}

function u16(b, i) { return (b[i] << 8) | b[i + 1]; }
function u32(b, i) { return ((b[i] << 24) | (b[i + 1] << 16) | (b[i + 2] << 8) | b[i + 3]) >>> 0; }
function u64(b, i) { return u32(b, i) * 4294967296 + u32(b, i + 4); }
function str(b, i) {
  const n = u16(b, i);
  let s = '';
  for (let k = 0; k < n; k++) s += String.fromCharCode(b[i + 2 + k]);
  return [s, i + 2 + n];
}

// PM_TalkMessage::read 的 11 个字段，和 tools/modules/chat.json 同一张表。
function decodeTalk(b) {
  let i = 0;
  const channel = b[i++];
  const count = u16(b, i); i += 2;
  const rows = [];
  for (let r = 0; r < count && i < b.length; r++) {
    const row = {};
    row.channel = b[i++];
    let p = i;
    [row.roleName, p] = str(b, p);
    i = p;
    [row.text, p] = str(b, p);   // +0x28 getMessage, not familyName
    i = p;
    row.roleTitle = b[i++];      // +0x30
    row.timestamp = u64(b, i); i += 8;
    row.roleID = u32(b, i); i += 4;
    row.familyTitle = b[i++];    // +0x44
    [row.familyName, p] = str(b, i); i = p;
    row.head = u32(b, i); i += 4;
    row.isMail = b[i++];
    row.vip = b[i++];
    rows.push(row);
  }
  return { channel: channel, count: count, rows: rows, consumed: i, total: b.length };
}

// PM_TalkMessage 的 std::string 是单指针 COW（data-0x18 / -0x10 / -0x08 =
// capacity / length / refcount）。客户端 PM_NodeMsgUnit::onResetWnd 把 data
// 直接交给 CCLabelTTF::setString，而 assign 在 cap == len 时没有写结尾 0
// 的空间，strlen 会读进相邻堆块，标签纹理生成时 abort。这里把聊天行里的
// 三个字符串换成 malloc 的静态 COW 串（refcount = -1，客户端不会 free），
// 同时把 familyTitle 置 0xFF：CCB 没有 m_pTitle，任何能查到模板的 id 都会
// 让 onResetWnd 解引用空指针。
const kNoTitle = 0xFF;
const kStaticRef = 0xFFFFFFFF;

function staticCString(bytes) {
  const n = bytes.length;
  const mem = malloc(0x18 + n + 1);
  if (mem.isNull()) throw new Error('malloc failed');
  mem.writeU64(n);                 // capacity
  mem.add(0x08).writeU64(n);       // length
  mem.add(0x10).writeU64(kStaticRef);
  const data = mem.add(0x18);
  for (let i = 0; i < n; i++) data.add(i).writeU8(bytes[i]);
  data.add(n).writeU8(0);
  return data;
}

function sanitizeStringField(msg, off) {
  const p = msg.add(off).readPointer();
  if (p.isNull()) return;
  if (p.sub(8).readU32() === kStaticRef) return;   // already replaced
  const len = p.sub(0x10).readU64().toNumber();
  if (len === 0 || len > 4096) return;
  const bytes = [];
  for (let i = 0; i < len; i++) bytes.push(p.add(i).readU8());
  msg.add(off).writePointer(staticCString(bytes));
}

function sanitizeMessage(msg) {
  sanitizeStringField(msg, 0x20);   // roleName
  sanitizeStringField(msg, 0x28);   // familyName
  sanitizeStringField(msg, 0x48);   // message
  msg.add(0x30).writeU8(kNoTitle);  // roleTitle
  msg.add(0x44).writeU8(kNoTitle);  // familyTitle
}

function sanitizeTalkArray(arr) {
  if (arr.isNull()) return 0;
  const n = arrayCount(arr);
  for (let i = 0; i < n; i++) {
    const msg = objAtIndex(arr, i);
    if (!msg.isNull()) sanitizeMessage(msg);
  }
  return n;
}

function sanitizeDataSource() {
  if (ds.isNull()) return;
  sanitizeTalkArray(ds.add(0x20).readPointer());
  sanitizeTalkArray(ds.add(0x28).readPointer());
}

// PM_NodeMsgUnit::create 在这个 build 里**只能安全地建第一行**：面板里已经有
// 一行时，再 removeAllChildren + 建第二行会 SIGSEGV（0xff... 野地址，GLThread）。
// 所以面板永远只放**最新一行**：把数据源数组换成一个只含 lastObject 的新数组
// （retain 住，旧数组/旧面板故意泄漏，避免 CCB 析构把缓存弄脏），然后重建面板。
function trimTalkArray(slot) {
  const arr = slot.readPointer();
  if (arr.isNull()) return 0;
  const n = arrayCount(arr);
  if (n <= 1) return n;
  const last = objAtIndex(arr, n - 1);
  if (last.isNull()) return n;
  const one = arrayWithObj(last);
  if (one.isNull()) return n;
  retainObj(one);
  slot.writePointer(one);
  return 1;
}

function trimTalkSources() {
  if (ds.isNull()) return;
  trimTalkArray(ds.add(0x20));
  trimTalkArray(ds.add(0x28));
}

function rebuildPanel(scene) {
  const old = getChildByTag(scene, TAG_PANEL);
  if (!old.isNull()) {
    retainObj(old);              // leak the old units; do not let CCB tear them down
    removeChild(scene, old, 0);
  }
  const fresh = createPanel(ds);
  if (fresh.isNull()) return { ok: false, why: 'createWorldMsgPanel returned null' };
  setPosition(fresh, PANEL_X, PANEL_Y);
  setVisible(fresh, 1);
  addChild(scene, fresh, 100, TAG_PANEL);
  panel = fresh;
  return { ok: true };
}

// A thunk that turns the current dispatcher's
//   func(CCObject* owner, SocketClient*, SocketResponse*)
// into the old data-source call
//   sc_*(owner, response->buffer)  with the buffer at the payload.
// x3 = response->buffer (SerBuffer*); the 5-byte prefix is
// u16 total, u8 kind, u16 cmd (TK_RoleData::onServerMsgRecv resets and skips it).
function makeTalkStub(target) {
  const mem = mmap(ptr(0), 0x1000, PROT_RWX, MAP_PRIVATE_ANON, -1, 0);
  if (mem.isNull() || mem.equals(ptr(-1))) throw new Error('mmap failed');
  const words = [
    0xF9400000 | ((0x18 >> 3) << 10) | (2 << 5) | 3,  // ldr x3, [x2, #0x18]
    0x52800000 | (5 << 5) | 4,                        // mov w4, #5
    0xB9000000 | ((0x20 >> 2) << 10) | (3 << 5) | 4,  // str w4, [x3, #0x20]
    0xAA0303E1,                                       // mov x1, x3
  ];
  const lo = [target.and(0xffff), target.shr(16).and(0xffff),
              target.shr(32).and(0xffff), target.shr(48).and(0xffff)];
  const ops = [0xD2800000, 0xF2A00000, 0xF2C00000, 0xF2E00000];
  for (let i = 0; i < 4; i++) {
    words.push(ops[i] | ((lo[i].toUInt32() & 0xffff) << 5) | 16);
  }
  words.push(0xD61F0200);  // br x16 (tail call, keep LR for the dispatcher)
  Memory.patchCode(mem, words.length * 4, function (code) {
    for (let i = 0; i < words.length; i++) code.add(i * 4).writeU32(words[i] >>> 0);
  });
  return mem;
}

function openOrRefresh(scene) {
  if (MODE === 'fresh') {
    const oldMarker = getChildByTag(scene, TAG_DS);
    if (!oldMarker.isNull()) {
      const old = getUserData(oldMarker);
      if (!old.isNull()) {
        const client = sockInstance();
        unregister(client, 0x3141, old);
        unregister(client, 0x313a, old);
      }
      removeChild(scene, oldMarker, 1);
    }
    const oldPanel = getChildByTag(scene, TAG_PANEL);
    if (!oldPanel.isNull()) { retainObj(oldPanel); removeChild(scene, oldPanel, 0); }
  }
  let marker = getChildByTag(scene, TAG_DS);
  let created = false;
  if (marker.isNull()) {
    const fresh = operatorNew(0x40);
    talkCtor(fresh);
    marker = nodeCreate();
    setUserData(marker, fresh);
    addChild(scene, marker, 0, TAG_DS);
    ds = fresh;
    created = true;
    send({ event: 'ds', action: 'created', ptr: ds.toString() });
  } else {
    ds = getUserData(marker);
    send({ event: 'ds', action: 'reused', ptr: ds.toString() });
  }
  if (ds.isNull()) return { ok: false, why: 'no data source' };

  // Drop the ctor's stale callback (virtual slot 8 is null in this build) and
  // any thunk left by a previous run, then install fresh ones. unregister matches
  // on (cmd, owner), so it also cleans up callbacks whose script is long gone.
  const client = sockInstance();
  unregister(client, 0x3141, ds);
  unregister(client, 0x313a, ds);
  const stubRecent = makeTalkStub(talkRecent);
  const stubWorld = makeTalkStub(talkWorld);
  register(client, 0x3141, stubRecent, ptr(0), ds);
  register(client, 0x313a, stubWorld, ptr(0), ds);
  send({ event: 'hooks', recent: stubRecent.toString(), world: stubWorld.toString() });

  // History only while the ring is empty; a second run must not append the same
  // 20 rows again (sc_talk_recent_list has no dedupe on the client).
  const world = ds.add(0x20).readPointer();
  const count = world.isNull() ? 0 : arrayCount(world);
  if (count === 0 && created && MODE !== 'fresh') {
    talkLoading(ds);   // cs_talk_recent_list 0x3140 for channel 1 and 2
    send({ event: 'history', requested: true });
  } else {
    send({ event: 'history', requested: false, rows: count });
  }

  // 历史回复可能已经在数组里（重跑/0x3140 先到），先把字符串换成安全串，
  // 再裁到最新一行；面板永远从干净状态重建。
  sanitizeDataSource();
  trimTalkSources();
  const built = rebuildPanel(scene);
  if (!built.ok) return built;
  send({ event: 'panel', action: 'created', ptr: panel.toString() });
  return { ok: true };
}

const listListener = Interceptor.attach(talkRecent, {
  onEnter() {
    try {
      const bytes = peekBytes(this.context.x1, 2048);
      const info = decodeTalk(bytes);
      send({ event: 'talk', channel: info.channel, count: info.count,
             rows: info.rows, bytes: bytes.length, consumed: info.consumed });
      dirty = true;
    } catch (e) {
      send({ event: 'error', where: 'talkRecent', why: e.message });
    }
  },
  onLeave() {
    // sc_talk_recent_list has now appended the rows; fix the strings before the
    // next drawScene trims to the newest row and rebuilds the panel.
    try { sanitizeDataSource(); } catch (e) {
      send({ event: 'error', where: 'sanitize', why: e.message });
    }
  }
});

const listener = Interceptor.attach(drawScene, { onEnter() {
  frames += 1;
  const scene = sharedDir().add(0xb0).readPointer();   // getRunningScene()
  if (scene.isNull()) return;
  if (MODE === 'close') {
    const node = getChildByTag(scene, TAG_PANEL);
    if (!node.isNull()) { retainObj(node); removeChild(scene, node, 0); }
    const marker = getChildByTag(scene, TAG_DS);
    if (!marker.isNull()) {
      const old = getUserData(marker);
      if (!old.isNull()) {
        const client = sockInstance();
        unregister(client, 0x3141, old);
        unregister(client, 0x313a, old);
      }
      removeChild(scene, marker, 1);
    }
    send({ event: 'done', ok: true, mode: 'close' });
    try { listener.detach(); } catch (e) {}
    try { listListener.detach(); } catch (e) {}
    return;
  }
  if (!opened) {
    if (frames < 8) return;
    opened = true;
    try {
      const out = openOrRefresh(scene);
      send(Object.assign({ event: 'done', mode: 'open' }, out));
    } catch (e) {
      send({ event: 'done', ok: false, why: e.message,
             stack: String(e.stack).slice(0, 400) });
    }
    return;
  }
  if (dirty && !panel.isNull()) {
    dirty = false;
    try {
      sanitizeDataSource();
      trimTalkSources();
      const built = rebuildPanel(scene);
      send({ event: 'panel', action: built.ok ? 'rebuilt' : 'rebuild-failed',
             why: built.why });
    } catch (e) {
      send({ event: 'error', where: 'rebuild', why: e.message });
    }
  }
}});

send({ event: 'armed', base: base.toString() });
"""


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--close", action="store_true", help="remove the panel again")
    parser.add_argument("--fresh", action="store_true",
                        help="drop the old marker/data source and open an empty panel")
    parser.add_argument("--hold", type=float, default=0.0,
                        help="keep the 0x3141 hook attached for N seconds")
    parser.add_argument("--wait", type=float, default=20.0)
    parser.add_argument("--x", type=float, default=16.0, help="design x of the panel")
    parser.add_argument("--y", type=float, default=520.0, help="design y of the panel")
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
        SCRIPT.replace("__MODE__",
                       "close" if args.close else ("fresh" if args.fresh else "open"))
        .replace("__TAG_DS__", str(TAG_DS))
        .replace("__TAG_PANEL__", str(TAG_PANEL))
        .replace("__PANEL_X__", str(args.x))
        .replace("__PANEL_Y__", str(args.y)))

    def on_message(message, _data):
        payload = message.get("payload")
        if not isinstance(payload, dict):
            print("frida    %s" % message)
            return
        if payload.get("event") == "talk":
            rows = payload.get("rows") or []
            tail = rows[-1] if rows else {}
            print("talk     channel=%s n=%s %s/%sB tail=%r"
                  % (payload.get("channel"), payload.get("count"),
                     payload.get("consumed"), payload.get("bytes"),
                     tail.get("text")))
        elif payload.get("event") in ("ds", "history", "panel", "hooks", "error"):
            print("%-8s %s" % (payload.get("event"),
                               {k: v for k, v in payload.items() if k != "event"}))
        elif payload.get("event") == "done":
            result.update(payload)

    script.on("message", on_message)
    script.load()
    deadline = time.time() + args.wait
    while time.time() < deadline and not result.get("mode"):
        time.sleep(0.2)
    if not result.get("mode"):
        print("timeout  no done payload (is the client still in a scene?)")
    else:
        print({k: v for k, v in result.items() if k != "event"})
    if args.hold > 0 and result.get("ok") and not args.close:
        end = time.time() + args.hold
        while time.time() < end:
            time.sleep(0.2)
    return 0 if result.get("ok") else 1


if __name__ == "__main__":
    sys.exit(main())
