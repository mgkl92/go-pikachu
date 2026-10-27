#!/usr/bin/env python3
"""Log every HTTP request the client makes, with the URL and (for POST) the body.

This is the harvesting tool: instead of guessing which `TK_LayerFirstLogin::cs_*`
function issues a request, hook the single choke point
`cocos2d::extension::CCHttpClient::send(CCHttpRequest*)` and pull the URL out of
the request object.

`CCHttpRequest` keeps its URL in a `std::string` member that is not exported as a
getter, so the object's head is scanned for a libc++ string that starts with
"http". Both the short (inline) and long (heap) layouts are handled.

Optionally the same script can drive the login callback so there is something to
observe; use --no-forge to only watch.

Usage:
  /tmp/pkq-venv/bin/python tools/frida_http_watch.py --seconds 90
"""
import argparse
import subprocess
import sys
import time

import frida

JS = r"""
const MODULE = 'libgame.so';
const at = (o) => Process.getModuleByName(MODULE).base.add(o);

const CCHTTP_SEND = 0x1f0b8a8;
const ON_LOGIN_WITH_PATH = 0x1d040f0;
const SDK_LOGIN = 0x116161c;
const SDK_GET_INSTANCE = 0x1165820;
const ARRAY_CREATE = 0x1f32fe0;
const ARRAY_ADD_OBJECT = 0x1f332ec;
const STRING_CREATE = 0x1f32b7c;
const GET_UNI_STRING = 0x111f690;
const GET_QDEVID = 0x111f820;

function readStdString(base, offset) {
  const inline = base.add(offset);
  const first = inline.readU8();
  try {
    if ((first & 1) === 0) {                       // libc++ short layout
      const length = first >> 1;
      if (length < 2 || length > 200) return null;
      return inline.add(1).readUtf8String(length);
    }
    const size = inline.add(8).readU64().toNumber();  // libc++ long layout
    if (size < 2 || size > 2000) return null;
    return inline.add(16).readPointer().readUtf8String(size);
  } catch (e) {
    return null;
  }
}

function findUrl(request) {
  for (let offset = 0; offset < 128; offset += 8) {
    const text = readStdString(request, offset);
    if (text && /^https?:\/\//.test(text)) return { url: text, offset: offset };
  }
  return null;
}

function watchOnly() {
  Interceptor.attach(at(CCHTTP_SEND), {
    onEnter(args) {
      const found = findUrl(args[1]);
      send({ http: found ? found.url : '<unreadable>',
             offset: found ? found.offset : -1 });
    }
  });
  send({ step: 'watching CCHttpClient::send' });
}

function forge(uid) {
  const fakeUni = Memory.allocUtf8String(uid);
  const fakeDevid = Memory.allocUtf8String('fakedevid0001');
  Interceptor.replace(at(GET_UNI_STRING), new NativeCallback(() => fakeUni, 'pointer', []));
  Interceptor.replace(at(GET_QDEVID), new NativeCallback(() => fakeDevid, 'pointer', []));

  Interceptor.attach(at(ON_LOGIN_WITH_PATH), {
    onEnter(args) {
      const rd = (p) => { try { return p.isNull() ? null : p.readUtf8String(); } catch (e) { return '<bad>'; } };
      send({ step: 'onLoginWithPath', path: rd(args[1]), uid: rd(args[2]) });
    }
  });

  const login = new NativeFunction(at(SDK_LOGIN), 'void', ['pointer', 'pointer']);
  const getInstance = new NativeFunction(at(SDK_GET_INSTANCE), 'pointer', []);
  const arrayCreate = new NativeFunction(at(ARRAY_CREATE), 'pointer', []);
  const addObject = new NativeFunction(at(ARRAY_ADD_OBJECT), 'void', ['pointer', 'pointer']);
  const stringCreate = new NativeFunction(at(STRING_CREATE), 'pointer', ['pointer']);

  Java.perform(() => {
    const Manager = Java.use('com.crimoon.common.CommonSdkManager');
    const original = Manager.getSrcType;
    let fired = false;
    original.implementation = function () {
      if (!fired) {
        fired = true;
        try {
          const array = arrayCreate();
          addObject(array, stringCreate(Memory.allocUtf8String('')));
          addObject(array, stringCreate(Memory.allocUtf8String(uid)));
          login(getInstance(), array);
          send({ step: 'forged login' });
        } catch (e) {
          send({ step: 'forge error', value: '' + e });
        }
      }
      return original.call(this);
    };
    try { Manager.getInsance().getSrcType(); } catch (e) {}
  });
}

rpc.exports = {
  start(uid, forgeLogin) {
    watchOnly();
    if (forgeLogin) forge(uid);
    return 'ok';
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
    parser.add_argument("--uid", default="pkqtest001")
    parser.add_argument("--process", default="net.crimoon.pm.quickgame")
    parser.add_argument("--pid", type=int, default=None)
    parser.add_argument("--seconds", type=float, default=90.0)
    parser.add_argument("--no-forge", action="store_true", help="only watch, do not drive login")
    args = parser.parse_args()

    pid = args.pid or resolve_pid(args.process)
    if pid is None:
        print(f"process {args.process} not running", file=sys.stderr)
        return 1

    device = frida.get_device("emulator-5554", timeout=10)
    session = device.attach(pid)
    print(f"[watch] attached to pid {pid}")

    script = session.create_script(JS)
    seen = []

    def on_message(message, data):
        payload = message.get("payload") or message
        if "http" in payload:
            seen.append(payload["http"])
            print(f"[http] {payload['http']}")
        elif "step" in payload:
            print(f"[client] {payload['step']} {payload.get('value', '')} {payload.get('path', '')} {payload.get('uid', '')}")

    script.on("message", on_message)
    script.load()
    print("[watch] ->", script.exports_sync.start(args.uid, not args.no_forge))

    deadline = time.time() + args.seconds
    while time.time() < deadline:
        time.sleep(0.5)
    session.detach()
    print(f"[watch] captured {len(seen)} request(s)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
