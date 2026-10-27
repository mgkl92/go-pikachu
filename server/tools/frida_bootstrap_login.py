#!/usr/bin/env python3
"""Drive the real client past its channel login, purely to harvest protocol data.

`TK_LayerFirstLogin::onLoginWithPath(path, uid)` is the native "logged in" entry.
It assembles the account URL out of a handful of `OCandCppHelper::getXxx()`
getters, and every one of those getters goes through JNI into
`org/cocos2dx/lib/Cocos2dxHelper`. On this packed build that JNI lookup returns a
null class, so ART aborts the process.

The getters are plain `const char* ()` accessors, so they can be replaced
wholesale with fixed strings. Once they are, the client builds its real request
against the (already redirected) self-hosted server, which is what we want: the
exact URL, parameter names and order are the data we are missing.

Usage:
  /tmp/pkq-venv/bin/python tools/frida_bootstrap_login.py --uid pkqtest001
"""
import argparse
import subprocess
import sys
import time

import frida

JS = r"""
const MODULE = 'libgame.so';
const at = (o) => Process.getModuleByName(MODULE).base.add(o);

// TK_SDKManager::login(cocos2d::CCArray*) -> TK_LayerFirstLogin::onLoginWithPath
const SDK_LOGIN = 0x116161c;
const ON_LOGIN_WITH_PATH = 0x1d040f0;
const SDK_GET_INSTANCE = 0x1165820;
const ARRAY_CREATE = 0x1f32fe0;
const ARRAY_ADD_OBJECT = 0x1f332ec;
const STRING_CREATE = 0x1f32b7c;

// OCandCppHelper::getXxx() -> const char* (each one is a JNI round trip)
const GETTERS = {
  getUniString: 0x111f690,
  getQDevid:    0x111f820,
};

function send0(payload) { send(payload); }

function safeString(pointer) {
  try { return pointer.isNull() ? null : pointer.readUtf8String(); }
  catch (e) { return '<unreadable>'; }
}

rpc.exports = {
  boot(uid, fakeUni, fakeDevid) {
    let replaced = 0;
    for (const [name, offset] of Object.entries(GETTERS)) {
      let value;
      if (name === 'getUniString') value = fakeUni;
      else if (name === 'getQDevid') value = fakeDevid;
      else value = 'x';
      const pointer = Memory.allocUtf8String(value);
      Interceptor.replace(at(offset), new NativeCallback(function () {
        return pointer;
      }, 'pointer', []));
      replaced++;
    }
    send0({ step: 'getters replaced', count: replaced });

    Interceptor.attach(at(ON_LOGIN_WITH_PATH), {
      onEnter(args) {
        send0({ hook: 'onLoginWithPath', path: safeString(args[1]), uid: safeString(args[2]) });
      }
    });

    // The account URL is assembled with std::string::append right here, so log
    // every literal that gets appended - that is the contract we want.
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
            send0({ step: 'login called' });
          } catch (e) {
            send0({ step: 'error', value: '' + e });
          }
        }
        return original.call(this);
      };
      try { Manager.getInsance().getSrcType(); } catch (e) { send0({ trigger: '' + e }); }
    });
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
    parser.add_argument("--devid", default="fakedevid0001")
    parser.add_argument("--process", default="net.crimoon.pm.quickgame")
    parser.add_argument("--pid", type=int, default=None)
    parser.add_argument("--timeout", type=float, default=15.0)
    args = parser.parse_args()

    pid = args.pid or resolve_pid(args.process)
    if pid is None:
        print(f"process {args.process} not running", file=sys.stderr)
        return 1

    device = frida.get_device("emulator-5554", timeout=10)
    session = device.attach(pid)
    print(f"[harvest] attached to pid {pid}")

    script = session.create_script(JS)
    state = {"called": False}

    def on_message(message, data):
        payload = message.get("payload") or message
        if payload.get("hook") == "onLoginWithPath":
            state["called"] = True
            print(f"[client] onLoginWithPath(path={payload['path']!r}, uid={payload['uid']!r})")
        elif "step" in payload:
            print(f"[client] {payload['step']} {payload.get('value', '')}")
        else:
            print(f"[client] {payload}")

    script.on("message", on_message)
    script.load()
    print("[harvest] ->", script.exports_sync.boot(args.uid, args.uid, args.devid))

    deadline = time.time() + args.timeout
    while time.time() < deadline and not state["called"]:
        time.sleep(0.25)
    time.sleep(2.0)
    session.detach()
    return 0 if state["called"] else 2


if __name__ == "__main__":
    sys.exit(main())
