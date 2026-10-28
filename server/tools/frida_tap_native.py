"""Invoke a cocos button callback directly, bypassing the touch layer.

Touch injection into this emulator is broken (see NEXT_STEP.md), but every CCB
button ends in a plain C++ method taking CCObject*. Calling it with a null
sender is enough for handlers that ignore the sender, which lets the flow
advance without any input event.

Usage: frida_tap_native.py <symbol-substring> [arg0-offset]
"""

import subprocess
import sys
import time

import frida

PACKAGE = "net.crimoon.pm.quickgame"
CALLBACKS = {
    # name -> (address, receiver)
    "guest_login": (0x1D06A6C, "first_login_layer"),
    "login_with_path": (0x1D040F0, "first_login_layer"),
}

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
const GET_INSTANCE = 0x1165820;
const ADDR = %(addr)d;

const inst = new NativeFunction(base.add(GET_INSTANCE), 'pointer', [])();
let receiver = null;
if ('%(recv)s' === 'first_login_layer') {
  try { receiver = inst.add(0x18).readPointer(); } catch (e) {}
}
if (receiver === null || receiver.isNull()) {
  send({ e: 'no receiver (inst=' + inst + ')' });
} else {
  const fn = new NativeFunction(base.add(ADDR), 'void', ['pointer', 'pointer']);
  try {
    fn(receiver, ptr(0));
    send({ e: 'called 0x' + ADDR.toString(16) + ' on ' + receiver });
  } catch (e) { send({ e: 'call threw: ' + e.message }); }
}
"""


def main() -> int:
    key = sys.argv[1] if len(sys.argv) > 1 else "guest_login"
    if key not in CALLBACKS:
        print(f"unknown callback '{key}'; known: {', '.join(CALLBACKS)}")
        return 1
    addr, recv = CALLBACKS[key]
    pid = subprocess.run(["adb", "shell", "pidof", PACKAGE],
                         capture_output=True, text=True).stdout.split()
    if not pid:
        print("client not running")
        return 1
    session = frida.get_device("emulator-5554", timeout=10).attach(int(pid[0]))
    script = session.create_script(SCRIPT % {"addr": addr, "recv": recv})
    script.on("message", lambda m, d: print("  ", (m.get("payload") or m).get("e", m)))
    script.load()
    time.sleep(2)
    return 0


if __name__ == "__main__":
    sys.exit(main())
