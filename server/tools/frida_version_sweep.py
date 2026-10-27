#!/usr/bin/env python3
"""Sweep login-reply candidates quickly and see which one the client accepts.

`TK_LayerFirstLogin::onLoginWithPath()` builds the account URL and fires the
request itself (its own `CCLog("post:%s")` sits at libgame offset 0x1d042f0), so
re-invoking `TK_SDKManager::login(CCArray*)` re-runs the whole exchange. That is
the fire primitive: each candidate costs a couple of seconds instead of the ~60 s
the client's own timer would need.

The reply schema, read out of the client, is:

    {"type": <int>, "title": ..., "url": ..., "content": ..., "button1": ..., "button2": ...}

Candidate bodies come from `data/client_http/index.html.seq` (one per request).

Usage:
  /tmp/pkq-venv/bin/python tools/frida_version_sweep.py --attempts 6 --gap 4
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
const rel = (a) => a.isNull() ? '-1' : a.sub(base).toString();

const CC_LOG = 0x1f70064;
const GET_UNI_STRING = 0x111f690;
const GET_QDEVID = 0x111f820;
const SDK_LOGIN = 0x116161c;
const SDK_GET_INSTANCE = 0x1165820;
const ARRAY_CREATE = 0x1f32fe0;
const ARRAY_ADD_OBJECT = 0x1f332ec;
const STRING_CREATE = 0x1f32b7c;
const ON_LOGIN_WITH_PATH = 0x1d040f0;

// Every HTTP completion handler there is; whichever fires tells us who owns the reply.
const HANDLERS = {
  'TK_LayerFirstLogin::onHttpMsgRecv': 0x1d08dc0,
  'TK_LayerFirstLogin::onAppHttpMsgRecv': 0x1d01a7c,
  'TK_LayerFirstLogin::onGuestHttpMsgRecv': 0x1d050ec,
  'TK_LayerFirstLogin::onVersionHttpMsgRecv': 0x1d0990c,
  'TK_LayerFirstLogin::onLoginURLHttpMsgRecv': 0x1d08570,
  'TK_LayerFirstLogin::onLoginSuccess': 0x1cfeb84,
  'TK_LayerFirstLogin::onGetList': 0x1cfe7f0,
  'TK_LayerFirstLogin::cs_http_getServerList': 0x1d02814,
  'TK_ServerList::parseServerList': 0x1e5df8c,
  'TK_ServerList::initList_json': 0x1e5e9fc,
  'TK_ServerList::initList_response': 0x1e5ed10,
  'TK_SceneLoginBackground::onHttpMsgRecv': 0x1e4dbf8,
};

let attempt = 0;
let fired = false;

function note(stage, extra) {
  send(Object.assign({ step: stage }, extra || {}));
}

function installLogSpy() {
  Interceptor.attach(at(CC_LOG), {
    onEnter(args) {
      let fmt = '';
      try { fmt = args[0].readUtf8String() || ''; } catch (e) { return; }
      if (!fmt || fmt.length > 120) return;
      let text = fmt;
      if (fmt.indexOf('%') >= 0) {
        const parts = [];
        for (let i = 1; i <= 3; i++) {
          try {
            const str = args[i].readUtf8String();
            if (str && str.length < 200) { parts.push(str); continue; }
          } catch (e) {}
          try { parts.push(String(args[i].toInt32())); } catch (e) { parts.push('?'); }
        }
        text = fmt + '  <- ' + parts.join(' | ');
      }
      send({ log: text.slice(0, 260), from: rel(this.returnAddress) });
    }
  });
}

function installHandlers() {
  for (const [name, offset] of Object.entries(HANDLERS)) {
    try {
      Interceptor.attach(at(offset), {
        onEnter() { send({ handler: name, attempt: attempt }); }
      });
    } catch (e) { send({ handler: name, error: '' + e }); }
  }
  send({ step: 'handlers installed', count: Object.keys(HANDLERS).length });
}

function nativeLogin(uid) {
  const login = new NativeFunction(at(SDK_LOGIN), 'void', ['pointer', 'pointer']);
  const getInstance = new NativeFunction(at(SDK_GET_INSTANCE), 'pointer', []);
  const arrayCreate = new NativeFunction(at(ARRAY_CREATE), 'pointer', []);
  const addObject = new NativeFunction(at(ARRAY_ADD_OBJECT), 'void', ['pointer', 'pointer']);
  const stringCreate = new NativeFunction(at(STRING_CREATE), 'pointer', ['pointer']);

  const manager = getInstance();
  if (manager.isNull()) throw new Error('TK_SDKManager instance is null');
  const array = arrayCreate();
  addObject(array, stringCreate(Memory.allocUtf8String('')));
  addObject(array, stringCreate(Memory.allocUtf8String(uid)));
  login(manager, array);
}

rpc.exports = {
  setup(uid) {
    // Allocate once: allocating inside the callback would hand the game memory it
    // does not own for long enough, and the assembled URL came out garbled.
    const fakeUni = Memory.allocUtf8String(uid);
    const fakeDevid = Memory.allocUtf8String('fakedevid0001');
    Interceptor.replace(at(GET_UNI_STRING), new NativeCallback(() => fakeUni, 'pointer', []));
    Interceptor.replace(at(GET_QDEVID), new NativeCallback(() => fakeDevid, 'pointer', []));
    installLogSpy();
    installHandlers();
    Interceptor.attach(at(ON_LOGIN_WITH_PATH), {
      onEnter() { send({ step: 'onLoginWithPath', attempt: attempt }); }
    });

    // The channel callback normally arrives from Java. A hook on an app-class
    // method is used as the trampoline so the JNI inside resolves.
    Java.perform(() => {
      const Manager = Java.use('com.crimoon.common.CommonSdkManager');
      const original = Manager.getSrcType;
      original.implementation = function () {
        if (!fired) {
          fired = true;
          try { nativeLogin(uid); send({ step: 'forged login' }); }
          catch (e) { send({ step: 'forge error', value: '' + e }); }
        }
        return original.call(this);
      };
      try { Manager.getInsance().getSrcType(); } catch (e) { send({ step: 'trigger error', value: '' + e }); }
    });
    return 'ok';
  },

  fire(n) {
    attempt = n;
    try { nativeLogin('pkqtest001'); return 'ok'; }
    catch (e) { return 'error: ' + e; }
  }
};
"""


def resolve_pid(package: str) -> int | None:
    result = subprocess.run(["adb", "shell", "pidof", package],
                            capture_output=True, text=True)
    first = result.stdout.strip().split()[0] if result.stdout.strip() else ""
    return int(first) if first.isdigit() else None


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--attempts", type=int, default=6)
    parser.add_argument("--gap", type=float, default=4.0)
    parser.add_argument("--settle", type=float, default=8.0,
                        help="seconds to wait for the first forged login to bubble up")
    parser.add_argument("--verbose-log", action="store_true", help="print every CCLog line")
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
    handlers = []

    def on_message(message, data):
        payload = message.get("payload") or message
        if "handler" in payload:
            handlers.append(payload)
            print(f"[hit] attempt#{payload.get('attempt')} {payload['handler']}")
        elif "log" in payload:
            if args.verbose_log or "post:" in payload["log"] or "updateType" in payload["log"]:
                print(f"[log] +{payload.get('from')} {payload['log']}")
        elif "step" in payload:
            extra = payload.get("value") or payload.get("count") or payload.get("attempt") or ""
            print(f"[client] {payload['step']} {extra}")

    script.on("message", on_message)
    script.load()
    print("[sweep] ->", script.exports_sync.setup("pkqtest001"))
    time.sleep(args.settle)

    for n in range(1, args.attempts + 1):
        print(f"[sweep] --- attempt {n} ---")
        print("[sweep] fire ->", script.exports_sync.fire(n))
        time.sleep(args.gap)

    session.detach()
    print(f"[sweep] handler hits: {len(handlers)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
