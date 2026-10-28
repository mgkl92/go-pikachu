"""Find replies that are too short for the handler reading them.

SerBuffer::ReadUINT16 @0x1128d84 computes the remaining bytes as
  (end - data) - offset        // this+0x10, this+0x8, this+0x20
and jumps to a safe branch when there are not enough. So a reply with missing
fields does not crash: the handler silently reads zero and its logic quietly
stops. This probe watches all four readers and reports every short read together
with the buffer's total length, which can be matched against the `out=NB` column
in srv.log to name the offending command.
"""

import subprocess
import sys
import time

import frida

PACKAGE = "net.crimoon.pm.quickgame"

READERS = [
    (0x1128D48, 1, "U8"),
    (0x1128D84, 2, "U16"),
    (0x1128EE0, 4, "U32"),
    (0x1128F40, 8, "U64"),
]

SCRIPT = r"""
const base = Process.getModuleByName('libgame.so').base;
const readers = %(readers)s;
const seen = {};
readers.forEach(function (r) {
  try {
    Interceptor.attach(base.add(r.addr), {
      onEnter(args) {
        const buf = args[0];
        try {
          const data = buf.add(0x8).readPointer();
          const end = buf.add(0x10).readPointer();
          const off = buf.add(0x20).readU32();
          const total = end.sub(data).toInt32();
          const rem = total - off;
          if (rem < r.size) {
            const key = 'total=' + total + ' need=' + r.name;
            if (!seen[key]) {
              seen[key] = 0;
              send({ e: 'SHORT total=' + total + 'B remaining=' + rem + ' need=' + r.name });
            }
          }
        } catch (e) {}
      }
    });
  } catch (e) { send({ e: 'hook ' + r.name + ' failed: ' + e.message }); }
});
send({ e: 'short-read probe ready' });
"""


def main() -> int:
    seconds = int(sys.argv[1]) if len(sys.argv) > 1 else 120
    pid = subprocess.run(["adb", "shell", "pidof", PACKAGE],
                         capture_output=True, text=True).stdout.split()
    if not pid:
        print("client not running")
        return 1
    spec = "[%s]" % ",".join(
        '{"addr":%d,"size":%d,"name":"%s"}' % (a, s, n) for a, s, n in READERS)
    session = frida.get_device("emulator-5554", timeout=10).attach(int(pid[0]))
    script = session.create_script(SCRIPT % {"readers": spec})
    script.on("message", lambda m, d: print("  ", (m.get("payload") or m).get("e", m)))
    script.load()
    time.sleep(seconds)
    return 0


if __name__ == "__main__":
    sys.exit(main())
