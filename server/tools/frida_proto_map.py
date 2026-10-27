#!/usr/bin/env python3
"""Dump the client's own proto -> handler table.

The client registers every response handler through
`SocketClient::registerResponseObject(int proto, member-function, CCObject*)`, so
hooking that one function yields the complete map of proto ids to handler
addresses - no guessing which manager owns a command. The handler's module offset
can then be looked up with `objdump -T` to see which parser it is.

Usage:
  /tmp/pkq-venv/bin/python tools/frida_proto_map.py --seconds 30
"""
import argparse
import subprocess
import sys
import time

import frida

JS = r"""
const base = Process.getModuleByName('libgame.so').base;
const at = (o) => base.add(o);
const rel = (a) => { try { return '+' + a.sub(base).toString(); } catch (e) { return '?'; } };

// SocketClient::registerResponseObject(int, member-function, CCObject*)
const REGISTER = 0x112bcec;
const seen = {};

Interceptor.attach(at(REGISTER), {
  onEnter(args) {
    // Signature: (int proto, MNS_CCObject::*selector, CCObject* target). On
    // AArch64 the member-function pointer arrives as {code, adjustment} in
    // x2/x3, so x2 itself is the handler address.
    const proto = args[1].toInt32();
    const code = rel(args[2]);
    const caller = rel(this.returnAddress);
    if (seen[proto] === undefined) {
      seen[proto] = code;
      send({ proto: proto, handler: code, caller: caller });
    }
  }
});
send({ step: 'hooked registerResponseObject' });
"""


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--seconds", type=float, default=30.0)
    parser.add_argument("--process", default="net.crimoon.pm.quickgame")
    args = parser.parse_args()

    result = subprocess.run(["adb", "shell", "pidof", args.process],
                            capture_output=True, text=True)
    pid_text = result.stdout.strip().split()[0] if result.stdout.strip() else ""
    if not pid_text.isdigit():
        print(f"{args.process} is not running", file=sys.stderr)
        return 1

    device = frida.get_device("emulator-5554", timeout=10)
    session = device.attach(int(pid_text))
    script = session.create_script(JS)

    table = {}

    def on_message(message, data):
        payload = message.get("payload") or message
        if "proto" in payload:
            table[payload["proto"]] = (payload["handler"], payload.get("caller", "?"))
        elif "step" in payload:
            print(f"[map] {payload['step']}")

    script.on("message", on_message)
    script.load()
    print(f"[map] attached to pid {pid_text}, collecting for {args.seconds:.0f}s")
    time.sleep(args.seconds)

    # Registrations happen as scenes are built, so the table fills over time.
    print(f"[map] {len(table)} protos registered")
    interesting = {10002, 12302, 15202, 10014, 10013}
    for proto in sorted(table):
        handler, caller = table[proto]
        mark = " *" if proto in interesting else ""
        print(f"  {proto:6d} (0x{proto:04x})  handler={handler}  registered_by={caller}{mark}")
    session.detach()
    return 0


if __name__ == "__main__":
    sys.exit(main())
