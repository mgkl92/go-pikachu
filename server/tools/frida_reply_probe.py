#!/usr/bin/env python3
"""Learn what the login reply must say, by watching the Java side handle it.

Chain (measured, not guessed):

    TK_LayerFirstLogin::onLoginWithPath()      builds the URL and sends it
      -> server reply                          (we control this)
      -> TK_SDKManager::onRepostReive(char*)   native, just forwards
      -> CommonSdkManager.onRepostReive(String)   Java: decodes the reply
      -> CommonSdkManager.goCheckRes/goLogin/downfile/goLive   (native methods)

The Java layer is packed, so instead of reading it we watch it: hook
`onRepostReive` to see the reply the client received, and hook the follow-up
command methods to see which branch it takes. That maps reply text -> behaviour
without touching the packer.

Reply candidates come from `data/client_http/index.html.seq` (one per request).

Usage:
  /tmp/pkq-venv/bin/python tools/frida_reply_probe.py --attempts 4 --gap 8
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

let attempt = 0;

function note(stage, extra) { send(Object.assign({ step: stage }, extra || {})); }

function spyLog() {
  Interceptor.attach(at(CC_LOG), {
    onEnter(args) {
      let fmt = '';
      try { fmt = args[0].readUtf8String() || ''; } catch (e) { return; }
      if (fmt.indexOf('%s') < 0) return;
      try {
        const value = args[1].readUtf8String();
        if (value) send({ log: fmt + '  <- ' + value, from: rel(this.returnAddress) });
      } catch (e) {}
    }
  });
}

function hookJava() {
  const reported = {};
  const methods = [
    'onRepostReive', 'goCheckRes', 'gologin', 'gologin2', 'goRegist',
    'downFiles', 'toGetLoginRepost', 'setNotLogin', 'rescheckovergoLogin',
    'check_res_over', 'login', 'enterGame', 'toEnterGame'
  ];
  Java.perform(() => {
    const Manager = Java.use('com.crimoon.common.CommonSdkManager');
    for (const name of methods) {
      try {
        Manager[name].overloads.forEach((overload) => {
          overload.implementation = function () {
            const args = [];
            for (let i = 0; i < arguments.length; i++) {
              try {
                const v = arguments[i];
                args.push(typeof v === 'string' ? JSON.stringify(v).slice(0, 300) : String(v).slice(0, 80));
              } catch (e) { args.push('?'); }
            }
            if (!reported[name]) { reported[name] = 0; }
            if (reported[name] < 6) {
              reported[name]++;
              send({ java: name, args: args.join(', '), attempt: attempt });
            }
            return overload.apply(this, arguments);
          };
        });
      } catch (e) { /* overload missing in this build */ }
    }
    note('java hooks installed');
  });
}

function nativeLogin(uid) {
  const login = new NativeFunction(at(SDK_LOGIN), 'void', ['pointer', 'pointer']);
  const getInstance = new NativeFunction(at(SDK_GET_INSTANCE), 'pointer', []);
  const arrayCreate = new NativeFunction(at(ARRAY_CREATE), 'pointer', []);
  const addObject = new NativeFunction(at(ARRAY_ADD_OBJECT), 'void', ['pointer', 'pointer']);
  const stringCreate = new NativeFunction(at(STRING_CREATE), 'pointer', ['pointer']);
  const manager = getInstance();
  if (manager.isNull()) throw new Error('TK_SDKManager instance null');
  const array = arrayCreate();
  addObject(array, stringCreate(Memory.allocUtf8String('')));
  addObject(array, stringCreate(Memory.allocUtf8String(uid)));
  login(manager, array);
}

let fired = false;

rpc.exports = {
  setup(uid) {
    const fakeUni = Memory.allocUtf8String(uid);
    const fakeDevid = Memory.allocUtf8String('fakedevid0001');
    Interceptor.replace(at(GET_UNI_STRING), new NativeCallback(() => fakeUni, 'pointer', []));
    Interceptor.replace(at(GET_QDEVID), new NativeCallback(() => fakeDevid, 'pointer', []));
    spyLog();
    hookJava();
    Interceptor.attach(at(ON_LOGIN_WITH_PATH), {
      onEnter() { send({ step: 'onLoginWithPath', attempt: attempt }); }
    });
    Java.perform(() => {
      const Manager = Java.use('com.crimoon.common.CommonSdkManager');
      const original = Manager.getSrcType;
      original.implementation = function () {
        if (!fired) {
          fired = true;
          try { nativeLogin(uid); note('forged login'); }
          catch (e) { note('forge error', { value: '' + e }); }
        }
        return original.call(this);
      };
      try { Manager.getInsance().getSrcType(); } catch (e) { note('trigger error', { value: '' + e }); }
    });
    return 'ok';
  },
  fire(n) {
    attempt = n;
    try { nativeLogin('pkqtest001'); return 'ok'; } catch (e) { return 'error: ' + e; }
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
    parser.add_argument("--attempts", type=int, default=4)
    parser.add_argument("--gap", type=float, default=8.0)
    parser.add_argument("--settle", type=float, default=8.0)
    parser.add_argument("--process", default="net.crimoon.pm.quickgame")
    parser.add_argument("--pid", type=int, default=None)
    args = parser.parse_args()

    pid = args.pid or resolve_pid(args.process)
    if pid is None:
        print(f"process {args.process} not running", file=sys.stderr)
        return 1

    device = frida.get_device("emulator-5554", timeout=10)
    session = device.attach(pid)
    print(f"[probe] attached to pid {pid}")

    script = session.create_script(JS)

    def on_message(message, data):
        payload = message.get("payload") or message
        if "java" in payload:
            print(f"[java] attempt#{payload.get('attempt')} {payload['java']}({payload.get('args', '')})")
        elif "log" in payload:
            print(f"[log] +{payload.get('from')} {payload['log']}")
        elif "step" in payload:
            print(f"[client] {payload['step']} {payload.get('value', '')} {payload.get('attempt', '')}")

    script.on("message", on_message)
    script.load()
    print("[probe] ->", script.exports_sync.setup("pkqtest001"))
    time.sleep(args.settle)

    for n in range(1, args.attempts + 1):
        print(f"[probe] --- attempt {n} ---")
        print("[probe] fire ->", script.exports_sync.fire(n))
        time.sleep(args.gap)

    session.detach()
    return 0


if __name__ == "__main__":
    sys.exit(main())
