"""Forge the channel login by calling TK_LayerFirstLogin::onLoginWithPath.

frida_forge_once.py goes through TK_SDKManager::login(CCArray*), which builds a
CCArray, runs a dynamic_cast and touches JNI state; with the shipped SDK that
path intermittently aborts the client (see tombstone_28, a JNI
java_class==null abort). login() ends in exactly one call:

    TK_LayerFirstLogin::onLoginWithPath(layer, array[0].c_str(), array[1].c_str())

so calling that directly -- with layer taken from TK_SDKManager+0x18 -- keeps the
same effect and skips the fragile preamble.
"""

import argparse
import subprocess
import sys
import time

import frida

PACKAGE = "net.crimoon.pm.quickgame"


def adb(*args: str) -> str:
    return subprocess.run(["adb", *args], capture_output=True, text=True).stdout


SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
const GET_INSTANCE = 0x1165820;
const ON_LOGIN_WITH_PATH = 0x1d040f0;

const inst = new NativeFunction(base.add(GET_INSTANCE), 'pointer', [])();
let layer = null;
try { layer = inst.add(0x18).readPointer(); } catch (e) {}
if (inst.isNull() || layer === null || layer.isNull()) {
  send({ e: 'layer-not-ready inst=' + inst + ' layer=' + layer });
} else {
  // The two Interceptor.replace hooks in frida_forge_once.js (GET_UNI_STRING /
  // GET_QDEVID) are what make an empty account id resolve to our fake one, so
  // they have to be installed here too.
  const FAKE = Memory.allocUtf8String(__UID__);
  const FAKEDEV = Memory.allocUtf8String('fakedevid0001');
  const GET_UNI_STRING = 0x111f690;
  const GET_QDEVID = 0x111f820;
  Interceptor.replace(base.add(GET_UNI_STRING), new NativeCallback(() => FAKE, 'pointer', []));
  Interceptor.replace(base.add(GET_QDEVID), new NativeCallback(() => FAKEDEV, 'pointer', []));
  const onLoginWithPath = new NativeFunction(base.add(ON_LOGIN_WITH_PATH), 'void',
                                             ['pointer', 'pointer', 'pointer']);
  onLoginWithPath(layer, Memory.allocUtf8String(''), FAKE);
  send({ e: 'fired inst=' + inst + ' layer=' + layer });
}
"""


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--uid", default="pkqtest001",
                        help="account id handed to onLoginWithPath (default: pkqtest001)")
    args = parser.parse_args()

    pid = adb("shell", "pidof", PACKAGE).split()
    if not pid:
        print("[forge2] client not running")
        return 1
    session = frida.get_device("emulator-5554", timeout=10).attach(int(pid[0]))
    script = session.create_script(
        SCRIPT.replace("__UID__", f"'{args.uid}'"))
    script.on("message", lambda m, d: print("  ", (m.get("payload") or m).get("e", m)))
    script.load()
    time.sleep(2)
    session.detach()
    return 0


if __name__ == "__main__":
    sys.exit(main())
