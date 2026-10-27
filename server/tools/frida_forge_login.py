#!/usr/bin/env python3
"""Forge a successful channel login inside the running client (no APK patching).

Login chain: QuickSDK (Java, encrypted protocol we cannot answer) ->
`TK_SDKManager::login(cocos2d::CCArray*)` ->
`TK_LayerFirstLogin::onLoginWithPath(path, uid)`.

That last hop is plain native code taking two strings, so the channel login can be
skipped by building the CCArray the callback expects and calling it ourselves.
Everything downstream (account registration, server list, the binary game
protocol on :12380) then runs against the self-hosted server as if the channel
login had succeeded.

Two constraints learned the hard way:
  * The call must run under `Java.perform`, otherwise JNI `FindClass` uses the
    boot class loader and the game dies with
    `ClassNotFoundException: org.cocos2dx.lib.Cocos2dxHelper`.
  * It must not run inside the RPC call itself: `TK_SDKManager::login` tears down
    and replaces the current scene, which blocks until the render thread catches
    up. Dispatching with `setTimeout` keeps the RPC responsive.

Usage:
  /tmp/pkq-venv/bin/python tools/frida_forge_login.py --uid pkqtest001
"""
import argparse
import subprocess
import sys
import time

import frida

JS = r"""
const MODULE = 'libgame.so';

// Offsets resolved with `objdump -T` on the shipped libgame.so.
const OFF = {
  sdkManagerGetInstance: 0x1165820,  // TK_SDKManager::getInstance()
  sdkManagerLogin:       0x116161c,  // TK_SDKManager::login(cocos2d::CCArray*)
  onLoginWithPath:       0x1d040f0,  // TK_LayerFirstLogin::onLoginWithPath(char const*, char const*)
  ccArrayCreate:         0x1f32fe0,  // cocos2d::CCArray::create()
  ccArrayAddObject:      0x1f332ec,  // cocos2d::CCArray::addObject(cocos2d::CCObject*)
  ccArrayObjectAt:       0x1f3313c,  // cocos2d::CCArray::objectAtIndex(unsigned int)
  ccStringCreate:        0x1f32b7c,  // cocos2d::CCString::create(char const*)
  ccStringCString:       0x1f32998,  // cocos2d::CCString::getCString()
};

const module = Process.getModuleByName(MODULE);
const at = (offset) => module.base.add(offset);
const fn = (offset, ret, args) => new NativeFunction(at(offset), ret, args);

const getInstance = fn(OFF.sdkManagerGetInstance, 'pointer', []);
const sdkLogin = fn(OFF.sdkManagerLogin, 'void', ['pointer', 'pointer']);
const arrayCreate = fn(OFF.ccArrayCreate, 'pointer', []);
const addObject = fn(OFF.ccArrayAddObject, 'void', ['pointer', 'pointer']);
const objectAt = fn(OFF.ccArrayObjectAt, 'pointer', ['pointer', 'uint32']);
const stringCreate = fn(OFF.ccStringCreate, 'pointer', ['pointer']);
const cString = fn(OFF.ccStringCString, 'pointer', ['pointer']);

function note(stage, extra) {
  send(Object.assign({ kind: 'stage', stage: stage }, extra || {}));
}

function safeString(pointer) {
  try { return pointer.isNull() ? null : pointer.readUtf8String(); }
  catch (e) { return '<unreadable: ' + e + '>'; }
}

let hookInstalled = false;
let fired = false;

function forge(uid, path) {
  note('enter', { module: module.base.toString(), thread: Process.getCurrentThreadId() });

  if (!hookInstalled) {
    hookInstalled = true;
    Interceptor.attach(at(OFF.onLoginWithPath), {
      // Member function: args[0] is `this`, then the two strings.
      onEnter(args) {
        send({ kind: 'onLoginWithPath', self: args[0].toString(),
               path: safeString(args[1]), uid: safeString(args[2]) });
      }
    });
  }

  const manager = getInstance();
  note('getInstance', { manager: manager.toString() });
  if (manager.isNull()) { note('error', { message: 'getInstance() returned null' }); return; }

  const array = arrayCreate();
  addObject(array, stringCreate(Memory.allocUtf8String(path)));
  addObject(array, stringCreate(Memory.allocUtf8String(uid)));
  const check0 = safeString(cString(objectAt(array, 0)));
  const check1 = safeString(cString(objectAt(array, 1)));
  note('array ready', { array: array.toString(), check0: check0, check1: check1 });

  sdkLogin(manager, array);
  note('forged', { message: 'TK_SDKManager::login() returned' });
}

rpc.exports = {
  // The native login callback does JNI `FindClass` further down (CCUserDefault
  // -> Cocos2dxHelper), which only resolves for threads created by the VM. The
  // game's own SDK callback arrives on the main thread, so hijack the main
  // looper's next message and run from there.
  forge(uid, path) {
    Java.perform(() => {
      const Handler = Java.use('android.os.Handler');
      const original = Handler.dispatchMessage;
      Handler.dispatchMessage.implementation = function (message) {
        if (!fired) {
          fired = true;
          Handler.dispatchMessage.implementation = original;
          try {
            forge(uid, path);
          } catch (e) {
            note('error', { message: '' + e });
          }
        }
        return original.call(this, message);
      };
      note('armed', { message: 'waiting for the next main-thread message' });
    });
    return 'scheduled';
  }
};"""


def resolve_pid(package: str) -> int | None:
    """The packer renames the process, so frida's name lookup fails; ask adb."""
    result = subprocess.run(["adb", "shell", "pidof", package],
                            capture_output=True, text=True)
    first = result.stdout.strip().split()[0] if result.stdout.strip() else ""
    return int(first) if first.isdigit() else None


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--uid", default="pkqtest001")
    parser.add_argument("--path", default="")
    parser.add_argument("--process", default="net.crimoon.pm.quickgame")
    parser.add_argument("--pid", type=int, default=None)
    parser.add_argument("--timeout", type=float, default=20.0)
    args = parser.parse_args()

    pid = args.pid or resolve_pid(args.process)
    if pid is None:
        print(f"process {args.process} not running", file=sys.stderr)
        return 1

    device = frida.get_device("emulator-5554", timeout=10)
    session = device.attach(pid)
    print(f"[forge] attached to pid {pid}")

    script = session.create_script(JS)
    state = {"called": False, "forged": False, "error": None}

    def on_message(message, data):
        payload = message.get("payload") or message
        kind = payload.get("kind")
        if kind == "stage":
            extra = {k: v for k, v in payload.items() if k not in ("kind", "stage")}
            print(f"[client] {payload['stage']} {extra if extra else ''}")
            if payload["stage"] == "forged":
                state["forged"] = True
            if payload["stage"] == "error":
                state["error"] = payload.get("message")
        elif kind == "onLoginWithPath":
            state["called"] = True
            print(f"[client] onLoginWithPath(path={payload['path']!r}, uid={payload['uid']!r})")
        else:
            print(f"[client] {payload}")

    script.on("message", on_message)
    script.load()
    print(f"[forge] uid={args.uid!r} ->", script.exports_sync.forge(args.uid, args.path))

    deadline = time.time() + args.timeout
    while time.time() < deadline:
        if state["called"] or state["error"]:
            break
        time.sleep(0.25)
    time.sleep(1.0)
    session.detach()

    if state["called"]:
        print("[forge] login callback observed")
        return 0
    if state["error"]:
        print(f"[forge] failed: {state['error']}")
        return 2
    if state["forged"]:
        print("[forge] login() returned but the callback never fired")
        return 2
    print("[forge] no usable result")
    return 3


if __name__ == "__main__":
    sys.exit(main())
