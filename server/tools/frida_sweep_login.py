#!/usr/bin/env python3
"""Sweep candidate login responses and watch which one the client actually accepts.

Two things happen at once:

  * the mock server serves a *sequence* of candidate bodies (see
    `data/client_http/index.html.seq`), one per request, so a single client run
    covers several `type` values;
  * the client is driven through its login callback again for each candidate, and
    the server-list parsers are watched so we can see when a reply is good enough
    to reach `TK_ServerList`.

Everything is reported with module-relative offsets; resolve them with
`objdump -T libgame_arm64.so | grep <offset>`.

Usage:
  /tmp/pkq-venv/bin/python tools/frida_sweep_login.py --attempts 4 --gap 15
"""
import argparse
import subprocess
import sys
import time

import frida

JS = r"""
const MODULE = 'libgame.so';
const base = Process.getModuleByName(MODULE).base;
const at = (o) => base.add(o);

const GET_UNI_STRING = 0x111f690;
const GET_QDEVID = 0x111f820;
const ON_LOGIN_WITH_PATH = 0x1d040f0;
const SDK_LOGIN = 0x116161c;
const SDK_GET_INSTANCE = 0x1165820;
const ARRAY_CREATE = 0x1f32fe0;
const ARRAY_ADD_OBJECT = 0x1f332ec;
const STRING_CREATE = 0x1f32b7c;

// Server-list side: whatever fires here means the login reply was accepted.
const WATCH = {
  'TK_ServerList::getInstance': 0x1e5de88,
  'TK_ServerList::parseServerList': 0x1e5df8c,
  'TK_ServerList::parseServerList2': 0x1e5d670,
  'TK_ServerList::parseLatestServerIDs2': 0x1e5d428,
  'TK_ServerList::setIsGuest': 0x1cb3724,
  'TK_ServerList::setSelectInfo': 0x1e5e950,
  'TK_LayerFirstLogin::onLoginSuccess': 0x1cfeb84,
  'TK_LayerFirstLogin::onGetList': 0x1cfe7f0,
  'TK_LayerFirstLogin::cs_http_getServerList': 0x1d02814,
};

function readStdString(basePtr, offset) {
  const inline = basePtr.add(offset);
  try {
    const first = inline.readU8();
    if ((first & 1) === 0) {
      const length = first >> 1;
      if (length < 1 || length > 400) return null;
      return inline.add(1).readUtf8String(length);
    }
    const size = inline.add(8).readU64().toNumber();
    if (size < 1 || size > 4000) return null;
    return inline.add(16).readPointer().readUtf8String(size);
  } catch (e) { return null; }
}

const rel = (addr) => addr.isNull() ? '-1' : addr.sub(base).toString();

let attempt = 0;

function installWatchers() {
  for (const [name, offset] of Object.entries(WATCH)) {
    try {
      Interceptor.attach(at(offset), {
        onEnter(args) {
          const entry = { fire: name, from: rel(this.returnAddress), attempt: attempt };
          const text = readStdString(args[0], 0);
          if (text) entry.sample = text.slice(0, 400);
          send(entry);
        }
      });
    } catch (e) { send({ fire: name, err: '' + e }); }
  }
  send({ step: 'watchers installed', count: Object.keys(WATCH).length });
}

function trigger() {
  const login = new NativeFunction(at(SDK_LOGIN), 'void', ['pointer', 'pointer']);
  const getInstance = new NativeFunction(at(SDK_GET_INSTANCE), 'pointer', []);
  const arrayCreate = new NativeFunction(at(ARRAY_CREATE), 'pointer', []);
  const addObject = new NativeFunction(at(ARRAY_ADD_OBJECT), 'void', ['pointer', 'pointer']);
  const stringCreate = new NativeFunction(at(STRING_CREATE), 'pointer', ['pointer']);
  const fakeUni = Memory.allocUtf8String('pkqtest001');

  Java.perform(() => {
    try {
      const array = arrayCreate();
      addObject(array, stringCreate(Memory.allocUtf8String('')));
      addObject(array, stringCreate(fakeUni));
      login(getInstance(), array);
      send({ step: 'triggered login', attempt: attempt });
    } catch (e) { send({ step: 'trigger failed', value: '' + e }); }
  });
}

rpc.exports = {
  setup(uid) {
    const fakeUni = Memory.allocUtf8String(uid);
    const fakeDevid = Memory.allocUtf8String('fakedevid0001');
    Interceptor.replace(at(GET_UNI_STRING), new NativeCallback(() => fakeUni, 'pointer', []));
    Interceptor.replace(at(GET_QDEVID), new NativeCallback(() => fakeDevid, 'pointer', []));
    Interceptor.attach(at(ON_LOGIN_WITH_PATH), {
      onEnter() { send({ step: 'onLoginWithPath', attempt: attempt }); }
    });
    installWatchers();
    return 'ok';
  },
  fire(n) { attempt = n; trigger(); return 'ok'; }
};
"""


def resolve_pid(package: str) -> int | None:
    result = subprocess.run(["adb", "shell", "pidof", package],
                            capture_output=True, text=True)
    first = result.stdout.strip().split()[0] if result.stdout.strip() else ""
    return int(first) if first.isdigit() else None


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--uid", default="pkqtest001")
    parser.add_argument("--attempts", type=int, default=4)
    parser.add_argument("--gap", type=float, default=15.0)
    parser.add_argument("--process", default="net.crimoon.pm.quickgame")
    parser.add_argument("--pid", type=int, default=None)
    args = parser.parse_args()

    pid = args.pid or resolve_pid(args.process)
    if pid is None:
        print(f"process {args.process} not running", file=sys.stderr)
        return 1

    device = frida.get_device("emulator-5554", timeout=10)
    session = device.attach(pid)
    print(f"[sweep] attached to pid {pid}")

    script = session.create_script(JS)
    hits = []

    def on_message(message, data):
        payload = message.get("payload") or message
        if "fire" in payload:
            hits.append(payload)
            sample = payload.get("sample")
            extra = f" from=+{payload['from']}" if payload.get("from") not in (None, "-1") else ""
            if sample:
                extra += f" arg={sample!r}"
            print(f"[client] attempt#{payload.get('attempt')} {payload['fire']}{extra}")
        elif "step" in payload:
            print(f"[client] {payload['step']} {payload.get('attempt', '')} {payload.get('value', '')}")

    script.on("message", on_message)
    script.load()
    print("[sweep] ->", script.exports_sync.setup(args.uid))

    for n in range(1, args.attempts + 1):
        print(f"[sweep] --- attempt {n} ({args.gap:.0f}s window) ---")
        script.exports_sync.fire(n)
        time.sleep(args.gap)

    session.detach()
    print(f"[sweep] watcher hits: {len(hits)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
