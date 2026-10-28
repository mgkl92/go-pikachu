"""Trace every outbound connect()/getaddrinfo() the client makes.

The account HTTP chain now returns 200 for every call, yet no TCP session
reaches the game port. This hook prints the real destinations so we can tell
which port or host still needs a mapping.
"""

import subprocess
import sys
import time

import frida

PACKAGE = "net.crimoon.pm.quickgame"

SCRIPT = r"""
function sockaddrInfo(ptr) {
  try {
    const family = ptr.readU16();
    if (family === 2) {
      const port = (ptr.add(2).readU8() << 8) | ptr.add(3).readU8();
      const bytes = [];
      for (let i = 0; i < 4; i++) bytes.push(ptr.add(4 + i).readU8());
      return 'inet ' + bytes.join('.') + ':' + port;
    }
    if (family === 10) {
      const port = (ptr.add(2).readU8() << 8) | ptr.add(3).readU8();
      return 'inet6 port ' + port;
    }
    return 'family ' + family;
  } catch (e) { return '<err>'; }
}

const connectPtr = Module.getExportByName(null, 'connect');
Interceptor.attach(connectPtr, {
  onEnter(args) {
    send({ e: 'connect -> ' + sockaddrInfo(args[1]) });
  }
});

try {
  const gai = Module.getExportByName(null, 'getaddrinfo');
  Interceptor.attach(gai, {
    onEnter(args) {
      try { send({ e: 'getaddrinfo ' + args[0].readUtf8String() + ':' + args[1].readUtf8String() }); }
      catch (e) {}
    }
  });
} catch (e) {}
send({ e: 'ready' });
"""


def main() -> int:
    seconds = int(sys.argv[1]) if len(sys.argv) > 1 else 120
    pid = subprocess.run(["adb", "shell", "pidof", PACKAGE],
                         capture_output=True, text=True).stdout.split()
    if not pid:
        print("client not running")
        return 1
    session = frida.get_device("emulator-5554", timeout=10).attach(int(pid[0]))
    script = session.create_script(SCRIPT)
    script.on("message", lambda m, d: print("  ", (m.get("payload") or m).get("e", m)))
    script.load()
    time.sleep(seconds)
    return 0


if __name__ == "__main__":
    sys.exit(main())
