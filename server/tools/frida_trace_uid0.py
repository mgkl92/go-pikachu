#!/usr/bin/env python3
"""Attach to the running client and report getGerDataByUID(0) call sites.

Pair with tools/frida_round.sh: start this while the client walks the login and
load chain, then read the reported backtraces. Each distinct caller is printed
once (plus a running count), so the output stays short even though the client
repeats the lookup.
"""
import argparse
import os
import subprocess
import sys
import time

import frida

SCRIPT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "frida_trace_uid0.js")
PACKAGE = "net.crimoon.pm.quickgame"


def resolve_pid(package: str) -> int | None:
    result = subprocess.run(["adb", "shell", "pidof", package],
                            capture_output=True, text=True)
    first = result.stdout.strip().split()[0] if result.stdout.strip() else ""
    return int(first) if first.isdigit() else None


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--seconds", type=float, default=90.0)
    args = parser.parse_args()

    pid = resolve_pid(PACKAGE)
    if pid is None:
        print(f"{PACKAGE} is not running", file=sys.stderr)
        return 1

    device = frida.get_device("emulator-5554", timeout=10)
    session = device.attach(pid)
    script = session.create_script(open(SCRIPT, encoding="utf-8").read())

    def on_message(message, data):
        payload = message.get("payload") or message
        print("  " + str(payload.get("e", payload)), flush=True)

    script.on("message", on_message)
    script.load()
    print(f"[trace] attached to pid {pid}, watching {args.seconds:.0f}s", flush=True)
    time.sleep(args.seconds)
    script.unload()
    return 0


if __name__ == "__main__":
    sys.exit(main())
