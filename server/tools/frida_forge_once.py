#!/usr/bin/env python3
"""Forge one channel login, keep the game resumed, print what the client does.

The QuickSDK `LoginActivity` sits in front of the game, which pauses the cocos
main loop; `CCHttpClient::dispatchResponseCallbacks` is driven from that loop, so
no HTTP reply is ever dispatched while the dialog is up. Bringing
`com.crimoon.common.ProjectTK` back to the front fixes it — that is why this
driver launches it right after attaching.

Usage:
  /tmp/pkq-venv/bin/python tools/frida_forge_once.py [--refire N] [--gap 6]
"""
import argparse
import os
import subprocess
import sys
import time

import frida

SCRIPT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "frida_forge_once.js")
PACKAGE = "net.crimoon.pm.quickgame"
GAME_ACTIVITY = f"{PACKAGE}/com.crimoon.common.ProjectTK"


def resolve_pid(package: str) -> int | None:
    result = subprocess.run(["adb", "shell", "pidof", package],
                            capture_output=True, text=True)
    first = result.stdout.strip().split()[0] if result.stdout.strip() else ""
    return int(first) if first.isdigit() else None


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--refire", type=int, default=1, help="extra fires after the first")
    parser.add_argument("--gap", type=float, default=8.0)
    parser.add_argument("--settle", type=float, default=25.0)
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
        if "e" in payload:
            print("  " + payload["e"])
        else:
            print("  " + str(payload))

    script.on("message", on_message)
    script.load()
    print(f"[forge] attached to pid {pid}")

    # SDK initialisation is asynchronous: QuickSDK finishes its own bootstrap
    # (config download, guest account) only after the login dialog appears, and
    # TK_SDKManager::login() dereferences a garbage manager until then -- it fails
    # with an access violation on a pointer that is really string data. Retrying
    # is the documented way to drive this, so the first fire must not be fatal.
    def try_fire(attempt: int) -> bool:
        try:
            print(f"[forge] fire {attempt} ->", script.exports_sync.fire())
            return True
        except frida.core.RPCException as exc:
            print(f"[forge] fire {attempt} failed: {exc}")
            return False

    fired = False
    for attempt in range(1, 6):
        if try_fire(attempt):
            fired = True
            break
        time.sleep(4)
    if not fired:
        print("[forge] SDK never accepted the forged login; leaving the client alone")
        session.detach()
        return 1

    # Resume the game so the main loop (and therefore HTTP dispatch) runs. Must
    # happen after the forge: resuming rebuilds the scene and invalidates the
    # manager state the forge depends on.
    subprocess.run(["adb", "shell", "am", "start", "-n", GAME_ACTIVITY],
                   check=False, capture_output=True)
    for i in range(args.refire):
        time.sleep(args.gap)
        print(f"[forge] fire {i + 2}")
        try:
            print("[forge] ->", script.exports_sync.fire())
        except frida.InvalidOperationError:
            print("[forge] script destroyed (client restarted); stopping")
            break

    time.sleep(args.settle)
    session.detach()
    return 0


if __name__ == "__main__":
    sys.exit(main())
