"""Report every protocol frame the client sends, with the code path that sent it.

`frida_record_requests.py` already prints the command id; this adds the part that
answers "which button does that": it walks the backtrace at `SocketClient::Send`
and resolves each return address against the same 91,993-entry symbol table the
decompiler uses, so a click shows up as

    0x28b6  cs_ger_eat <- TK_LayerBerryItemUse::addNum <- ... <- ccTouchEnded

Why this and not a static search: the panel that owns a tab is not derivable
from the command name (the 进化 tab, for one, has no `cs_*` whose caller is a
growth panel), but the runtime call stack is unambiguous.

Symbol resolution happens in Python, not in the Frida script: the script sends
raw module-relative offsets, and `--symbols` builds the offset -> name map from
`artifacts/allsyms.txt` (address + mangled) joined line-for-line with
`reverse/work/symbols_demangled.txt`, the same join `tools/decompile_index.py`
uses.

Usage:
  ~/pkq-venv/bin/python -u tools/frida_send_probe.py
  ~/pkq-venv/bin/python -u tools/frida_send_probe.py --frames 12
  # then tap the button you care about; Ctrl-C stops it

The client's own log line `proto sent NNNN` is the ground truth for the command
id; this probe is what tells you who produced it.
"""
import argparse
import os
import re
import subprocess
import sys
import time

import frida

PACKAGE = 'net.crimoon.pm.quickgame'

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
ALLSYMS = os.path.join(ROOT, 'artifacts', 'allsyms.txt')
DEMANGLED = os.path.join(os.path.dirname(ROOT), 'reverse', 'work', 'symbols_demangled.txt')

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;

// `send` is Frida's own messaging global, so the hooked function needs a
// different name.
const sockSend = base.add(0x1129d70);   // cocos2d::extension::SocketClient::Send

// The SocketRequest carries its SerBuffer at +0x18 and the expected reply id at
// +0x20 (see the decompiled builders); SerBuffer keeps +0x08 data start, +0x10
// data end and +0x20 the u32 *read* position.
//
// The written bytes are [start, end) -- NOT [start, start+pos): the builders
// never read from their own request, so pos stays 0 and gating on it throws away
// every frame.  The header inside those bytes is, measured on a heartbeat:
//
//     u16 totalLength, u8 mode, u16 cmd     all big-endian
//
// which is 5 bytes with no payload ("00 05 00 27 1d" = len 5, mode 0, cmd 0x271d).
// The earlier guess of {u8 mode, u16 cmd} shifted the command id by one byte.
function be16(p, off) { return (p.add(off).readU8() << 8) | p.add(off + 1).readU8(); }

function peekRequest(req) {
  try {
    const sb = req.add(0x18).readPointer();
    if (sb.isNull()) return null;
    const start = sb.add(0x08).readPointer();
    const end = sb.add(0x10).readPointer();
    const span = end.sub(start).toInt32();
    if (span < 5) return null;
    const len = be16(start, 0);
    const mode = start.add(2).readU8();
    const cmd = be16(start, 3);
    const reply = req.add(0x20).readU16();
    const n = Math.min(Math.min(len, span) - 5, 24);
    const bytes = [];
    for (let i = 0; i < n; i++) bytes.push(start.add(5 + i).readU8());
    return { mode: mode, cmd: cmd, reply: reply, len: len, body: bytes };
  } catch (e) { return { error: e.message }; }
}

const framesWanted = __FRAMES__;
let count = 0;
Interceptor.attach(sockSend, { onEnter() {
  const req = this.context.x1;
  const info = peekRequest(req);
  if (!info) return;
  // `this.returnAddress` is inside the *caller* of Send -- for every request
  // builder that is the cs_* function itself, and cs_* symbols are all exported,
  // so nearest-lower lookup lands on it exactly.  A fuzzy stack walk does not
  // work here: most frames land in stripped regions and resolve to a random
  // exported symbol plus a huge offset (e.g. "stopEffectJNI+0x2f958").
  const ret = this.returnAddress.sub(base).toInt32();
  const bt = Thread.backtrace(this.context, Backtracer.FUZZY)
      .slice(0, framesWanted)
      .map(a => a.sub(base).toInt32());
  count++;
  send({ n: count, cmd: info.cmd, reply: info.reply, len: info.len,
         body: info.body, error: info.error, ret: ret, frames: bt });
}});
send({ ready: true });
"""


def load_symbols() -> list:
    """Sorted (offset, demangled name) for nearest-lower lookup."""
    with open(ALLSYMS, 'r', errors='replace') as fh:
        syms = [line.split(None, 1) for line in fh if line.strip()]
    with open(DEMANGLED, 'r', errors='replace') as fh:
        dem = fh.read().splitlines()
    rows = []
    for i, parts in enumerate(syms):
        if len(parts) != 2 or i >= len(dem):
            continue
        try:
            addr = int(parts[0], 16)
        except ValueError:
            continue
        # Ghidra addresses include imageBase 0x100000; the runtime offset the
        # script reports is vaddr, so strip it here once.
        rows.append((addr - 0x100000, dem[i]))
    rows.sort()
    return rows


def symbolize(rows: list, offset: int) -> str:
    lo, hi = 0, len(rows) - 1
    best = None
    while lo <= hi:
        mid = (lo + hi) // 2
        if rows[mid][0] <= offset:
            best = rows[mid]
            lo = mid + 1
        else:
            hi = mid - 1
    if best is None:
        return '0x%x' % offset
    delta = offset - best[0]
    name = best[1]
    return '%s%s' % (name, '' if delta == 0 else '+0x%x' % delta)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument('--frames', type=int, default=8)
    ap.add_argument('--seconds', type=float, default=25.0,
                    help='how long to listen after arming')
    args = ap.parse_args()

    rows = load_symbols()
    print('symbol table: %d entries' % len(rows))

    pid = subprocess.run(['adb', 'shell', 'pidof', PACKAGE],
                         capture_output=True, text=True, timeout=30).stdout.strip()
    if not pid:
        print('no pid: is the client running?')
        return 1

    dev = frida.get_usb_device(timeout=15)
    session = dev.attach(int(pid.split()[0]))
    script = session.create_script(SCRIPT.replace('__FRAMES__', str(args.frames)))

    def on_message(message, _data):
        payload = message.get('payload', message)
        if not isinstance(payload, dict):
            print('script said: %r' % (message,))
            return
        if message.get('type') == 'error':
            print('script error: %s\n%s' % (message.get('description'),
                                            message.get('stack')))
            return
        if 'ready' in payload:
            print('armed -- tap something now')
            return
        if 'cmd' not in payload:
            return
        body = ' '.join('%02x' % b for b in payload.get('body') or [])
        print('\n#%d  cmd=0x%04x reply=0x%04x len=%d  %s'
              % (payload['n'], payload['cmd'], payload['reply'], payload['len'], body))
        if 'ret' in payload:
            print('    caller: %s' % symbolize(rows, payload['ret']))
        for off in payload['frames']:
            name = symbolize(rows, off if off >= 0 else off + 0x100000000)
            if name.startswith(('cocos2d::', 'operator', '0x')) and 'Send' not in name:
                continue
            print('    %s' % name)

    script.on('message', on_message)
    script.load()
    try:
        time.sleep(args.seconds)
    except KeyboardInterrupt:
        pass
    return 0


if __name__ == '__main__':
    sys.exit(main())
